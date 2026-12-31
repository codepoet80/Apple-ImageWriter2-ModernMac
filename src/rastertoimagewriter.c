// SPDX-License-Identifier: GPL-2.0-or-later
/*
	CUPS filter: raster pages to Apple ImageWriter II graphics.
	The commands are from the ImageWriter II Technical Reference Manual (Apple, 1985); the tables named below are in it.

	The print head has 8 wires for graphics, 1/72 inch apart, and paper moves in steps of 1/144 inch. A line of
	graphics is one byte per column, the top wire in bit 0. 144 dpi takes two passes, half a wire apart.
*/
#include <cups/cups.h>
#include <cups/raster.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
enum { SHADE_AUTO, SHADE_TEXT, SHADE_PHOTO };
enum { HEAD_AUTO, HEAD_BOTH, HEAD_ONE };
enum { CYAN, MAGENTA, YELLOW, BLACK };

static volatile sig_atomic_t gCanceled;
static void onTerm(int s) { (void)s; gCanceled = 1; }

/* ---- shading ---- */

static float gLinear[256];		// sRGB value to the light it stands for

// The dots are about 1/72 inch across, wider than their spacing, so they overlap and grays come out too dark.
// Gives the share of dots to print for a wanted ink coverage, for dots placed evenly at random.
static float dotShare(float coverage, float overlap) {
	return coverage >= 0.999f ? 1 : coverage <= 0.001f ? 0 : 1 - powf(1 - coverage, 1 / overlap);
}

// Turns one plane (0 white ... 255 full ink) into dots (0 or 1). Text and lines are cut at a threshold and stay sharp;
// the rest gets error diffusion (Floyd-Steinberg, alternating direction).
static int shade(const u8 *ink, u8 *dots, int width, int height, int mode, float overlap) {
	float share[256], *now = calloc(width + 2, sizeof(float)), *next = calloc(width + 2, sizeof(float));
	if (!now || !next) { free(now); free(next); return -1; }
	for (int i = 0; i < 256; ++i) share[i] = dotShare(1 - gLinear[255 - i], overlap);
	for (int y = 0; y < height; ++y) {
		const u8 *row = ink + (size_t)y * width, *up = y ? row - width : row, *down = y + 1 < height ? row + width : row;
		u8 *out = dots + (size_t)y * width;
		int step = y & 1 ? -1 : 1;
		for (int i = 0, x = y & 1 ? width - 1 : 0; i < width; ++i, x += step) {
			int sharp = mode == SHADE_TEXT;
			if (mode == SHADE_AUTO) {
				int low = 255, high = 0;
				for (int k = x ? x - 1 : 0; k <= x + 1 && k < width; ++k) {
					int a = up[k], b = row[k], c = down[k];
					if (a < low) low = a;
					if (b < low) low = b;
					if (c < low) low = c;
					if (a > high) high = a;
					if (b > high) high = b;
					if (c > high) high = c;
				}
				sharp = high - low > 128;
			}
			if (sharp) { out[x] = row[x] >= 112; continue; }
			if (row[x] == 0) continue;		// white stays white, and drops what the neighbors passed on
			float want = share[row[x]] + now[x+1];
			out[x] = want >= 0.5f;
			float error = want - out[x];
			now[x+1+step] += error * 7 / 16;
			next[x+1-step] += error * 3 / 16;
			next[x+1] += error * 5 / 16;
			next[x+1+step] += error * 1 / 16;
		}
		float *t = now; now = next; next = t;
		memset(next, 0, (width + 2) * sizeof(float));
	}
	free(now); free(next);
	return 0;
}

/* ---- printer ---- */

static void command(const char *s) { fputs(s, stdout); }

static int gFeed;		// paper motion that is still to be sent, in 1/144 inch
static void feed(void) {
	for ( ; gFeed > 0; gFeed -= gFeed > 99 ? 99 : gFeed)
		printf("\033T%02d\n", gFeed > 99 ? 99 : gFeed);		// Table 5-11
}

// One pass of the head: positions the head past gaps, repeats runs, and sends the rest as it is
static void line(const u8 *b, int length) {
	while (length > 0 && b[length-1] == 0) --length;
	for (int x = 0; x < length; ) {
		int run = 1;
		while (x + run < length && b[x+run] == b[x]) ++run;
		if (b[x] == 0 && (run > 24 || x == 0)) { x += run; printf("\033F%04d", x); continue; }		// Table 8-5
		if (run > 16) { printf("\033V%04d", run); putchar(b[x]); x += run; continue; }				// Table 8-4
		int end = x;
		while (end < length) {
			run = 1;
			while (end + run < length && b[end+run] == b[end]) ++run;
			if (run > (b[end] ? 16 : 24)) break;
			end += run;
		}
		printf("\033G%04d", end - x);		// Table 8-1
		fwrite(b + x, 1, end - x, stdout);
		x = end;
	}
	putchar('\r');
}

static void setUp(int xdpi, int oneWay, int pageLength) {
	// The backend has reset the printer (ESC c). Not here: the printer loses what it receives during the reset
	static const char switches[] = "\033Z\xA0\0"	// no line feed after a carriage return or a full line (Table 3-2)
		"\033D\0\x04";								// no skipping over the perforation (Table 5-12)
	fwrite(switches, 1, sizeof switches - 1, stdout);
	command("\x0F\033\"\033Y\033W\033z");			// no double width, bold, underline, half height, superscript
	command("\033l0\033f\033K0");					// line feeds return the head and go forward; black
	command(xdpi == 160 ? "\033P" : "\033N");		// 160 or 80 dots per inch (Table 8-2)
	command("\033L000");							// left margin, in characters of the size just chosen
	command(oneWay ? "\033>" : "\033<");
	printf("\033H%04d", pageLength);				// Table 5-3
}

static int printPage(cups_raster_t *raster, const cups_page_header2_t *h) {
	static const char *const kColor[] = { "\033K3", "\033K2", "\033K1", "\033K0" };
	static const int kOrder[] = { YELLOW, MAGENTA, CYAN, BLACK };	// light to dark, to keep the ribbon clean
	int xdpi = h->HWResolution[0], ydpi = h->HWResolution[1], width = h->cupsWidth, height = h->cupsHeight;
	int color = h->cupsColorSpace == CUPS_CSPACE_SRGB || h->cupsColorSpace == CUPS_CSPACE_RGB;
	int gray = h->cupsColorSpace == CUPS_CSPACE_SW || h->cupsColorSpace == CUPS_CSPACE_W;
	int channels = color ? 3 : 1;
	if ((!color && !gray) || h->cupsBitsPerColor != 8 || h->cupsBitsPerPixel != 8u * channels
		|| (xdpi != 160 && xdpi != 80) || (ydpi != 144 && ydpi != 72) || width < 1 || height < 1 || width > 20000 || height > 20000
		|| h->cupsBytesPerLine < (unsigned)width * channels) {
		fprintf(stderr, "ERROR: Unexpected page: color space %d, %d bits, %dx%d dpi, %dx%d\n", h->cupsColorSpace, h->cupsBitsPerPixel, xdpi, ydpi, width, height);
		return -1;
	}
	size_t size = (size_t)width * height;
	u8 *ink[4] = {0}, *dots[4] = {0}, *in = malloc(h->cupsBytesPerLine);
	int failed = in == NULL;
	for (int c = color ? 0 : BLACK; c < 4; ++c)
		if (!(ink[c] = calloc(size, 1)) || !(dots[c] = calloc(size, 1))) failed = 1;
	for (int y = 0; y < height && !failed && !gCanceled; ++y) {
		if (cupsRasterReadPixels(raster, in, h->cupsBytesPerLine) < 1) { fputs("ERROR: The page is incomplete.\n", stderr); failed = 1; break; }
		size_t at = (size_t)y * width;
		for (int x = 0; x < width; ++x) {
			if (!color) { ink[BLACK][at+x] = 255 - in[x]; continue; }
			int c = 255 - in[3*x], m = 255 - in[3*x+1], ye = 255 - in[3*x+2], k = c < m ? c : m;
			if (ye < k) k = ye;
			ink[CYAN][at+x] = c - k; ink[MAGENTA][at+x] = m - k; ink[YELLOW][at+x] = ye - k; ink[BLACK][at+x] = k;
		}
	}
	// how many dots cover a point: the area of a dot over the area it has to itself
	float overlap = 3.14159f / 4 / (72 * 72) * xdpi * ydpi;
	if (overlap < 1) overlap = 1;
	for (int c = 0; c < 4 && !failed; ++c)
		if (ink[c] && shade(ink[c], dots[c], width, height, h->cupsInteger[0], overlap)) failed = 1;
	if (failed) fputs("DEBUG: page not printed\n", stderr);

	int unit = 144 / ydpi, passes = ydpi / 72, columns = width < xdpi * 8 ? width : xdpi * 8;
	int length = h->cupsPageSize[1] > 0 ? (int)lroundf(h->cupsPageSize[1] * 2) : (int)h->PageSize[1] * 2;
	int top = (int)lroundf((h->cupsPageSize[1] - h->cupsImagingBBox[3]) * 2);
	if (top < 0 || h->cupsImagingBBox[3] <= 0) top = h->Margins[1] * 2;
	int start = h->cupsInteger[2], head = h->cupsInteger[1];
	int y = 0, at = start, lost = 0;		// at: where the head is, from the top of the sheet
	if (!failed && !gCanceled) setUp(xdpi, head == HEAD_ONE || (head == HEAD_AUTO && ydpi == 144), length);
	gFeed = 0;

	while (y < height && !failed && !gCanceled) {
		int empty = 1;
		for (int c = 0; c < 4 && empty; ++c)
			if (dots[c] && memchr(dots[c] + (size_t)y * width, 1, columns)) empty = 0;
		int where = top + y * unit;
		if (empty) { ++y; continue; }
		if (where < at) { ++lost; ++y; continue; }		// above the head
		gFeed += where - at;
		at = where;
		for (int pass = 0; pass < passes; ++pass) {
			for (int i = 0; i < 4; ++i) {
				int c = kOrder[i], any = 0;
				u8 b[1280] = {0};
				if (!dots[c]) continue;
				for (int wire = 0; wire < 8; ++wire) {
					int row = y + pass + wire * passes;
					if (row >= height) break;
					const u8 *d = dots[c] + (size_t)row * width;
					for (int x = 0; x < columns; ++x) if (d[x]) { b[x] |= 1 << wire; any = 1; }
				}
				if (!any) continue;
				feed();
				if (color) command(kColor[c]);
				line(b, columns);
			}
			if (pass + 1 < passes) { ++gFeed; ++at; }
		}
		y += 8 * passes;
	}
	if (lost) fprintf(stderr, "WARNING: The top of the page was left out: it is above where the paper starts.\n");
	if (!failed && !gCanceled) { if (color) command("\033K0"); putchar('\f'); }
	fflush(stdout);
	for (int c = 0; c < 4; ++c) { free(ink[c]); free(dots[c]); }
	free(in);
	return failed || ferror(stdout) ? -1 : 0;
}

int main(int argc, char *argv[]) {
	if (argc != 6 && argc != 7) { fprintf(stderr, "Usage: %s job user title copies options [file]\n", argv[0]); return 1; }
	int fd = argc == 7 ? open(argv[6], O_RDONLY) : 0, page = 0, failed = 0;
	if (fd < 0) { perror("ERROR: Unable to open the raster file"); return 1; }
	struct sigaction a = { .sa_handler = onTerm };
	sigaction(SIGTERM, &a, NULL);
	signal(SIGPIPE, SIG_IGN);
	for (int i = 0; i < 256; ++i) gLinear[i] = i <= 10 ? i / 255.0f / 12.92f : powf((i / 255.0f + 0.055f) / 1.055f, 2.4f);
	cups_raster_t *raster = cupsRasterOpen(fd, CUPS_RASTER_READ);
	cups_page_header2_t h;
	while (!gCanceled && !failed && raster && cupsRasterReadHeader2(raster, &h)) {
		++page;
		fprintf(stderr, "INFO: Printing page %d.\n", page);
		failed = printPage(raster, &h) != 0;
		if (!failed && !gCanceled) fprintf(stderr, "PAGE: %d 1\n", page);
	}
	if (raster) cupsRasterClose(raster);
	if (page == 0 && !gCanceled) { fputs("ERROR: No pages were found.\n", stderr); return 1; }
	return failed;
}
