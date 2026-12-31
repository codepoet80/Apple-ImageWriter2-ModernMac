// SPDX-License-Identifier: GPL-2.0-or-later
/*
	CUPS backend: an ImageWriter II on a serial port.

	imagewriter:/dev/cu.usbserial-10			a serial port of macOS
	imagewriter:/Keyspan%20USA-28X%20Port%201	a link in /Users/Shared/Serial Ports, where Keyspan Serial puts its ports
	Options, after a "?" and joined with "&": baud=9600 (also 300, 1200, 2400), reply=no if the printer can't be heard

	The printer holds up the data with its DTR line while its 2K buffer is full, or it is out of paper or not selected.
	It answers ESC ? with its name, in turn with the rest of the data: an answer means that it has read all before it.
	The last lines may still be waiting in the printer to be printed.

	Installed with mode 0700, so CUPS runs it as root: the ports of Keyspan Serial can be opened only by their user.
*/
#include <cups/cups.h>
#include <cups/backend.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define SHARED "/Users/Shared/Serial Ports"
#define DEVICE_ID "MFG:Apple;MDL:ImageWriter II;CMD:IW2;CLS:PRINTER;"

static volatile sig_atomic_t gCanceled;
static void onTerm(int s) { (void)s; gCanceled = 1; }

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static int gWaiting;
static void waitingFor(const char *what) {		// NULL when it is over
	if (what) { fprintf(stderr, "STATE: +offline-report\nINFO: %s\n", what); gWaiting = 1; }
	else if (gWaiting) { fprintf(stderr, "STATE: -offline-report\nINFO: Printing.\n"); gWaiting = 0; }
}

/* ---- finding the port ---- */

// A link in the shared folder counts only if it leads to a terminal device of the user who made the link:
// this runs as root, and must not write to someone else's
static int resolve(const char *name, char *device, size_t size, uid_t *owner) {
	char path[1024];
	struct stat s;
	snprintf(path, sizeof path, SHARED "/%s", name);
	if (lstat(path, &s) || !S_ISLNK(s.st_mode)) return -1;
	ssize_t n = readlink(path, device, size - 1);
	if (n < 1) return -1;
	device[n] = 0;
	*owner = s.st_uid;
	return strncmp(device, "/dev/tty", 8) == 0 && !strchr(device + 5, '/') ? 0 : -1;
}

static int openPort(const char *resource) {
	char device[1024];
	uid_t owner = 0;
	int linked = strncmp(resource, "/dev/", 5) != 0;
	struct stat s;
	if (linked) { if (resolve(resource + 1, device, sizeof device, &owner)) { errno = ENOENT; return -1; } }
	else snprintf(device, sizeof device, "%s", resource);
	int fd = open(device, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0) return -1;
	if (fstat(fd, &s) || !S_ISCHR(s.st_mode) || !isatty(fd) || (linked && s.st_uid != owner)) { close(fd); errno = ENODEV; return -1; }
	return fd;
}

static void encode(const char *s) {
	for ( ; *s; ++s)
		if (isalnum((unsigned char)*s) || strchr("-_.()/", *s)) putchar(*s); else printf("%%%02X", (unsigned char)*s);
}

// The adapter's socket comes first: the list may cut off the end of a long name
static void offer(const char *resource, const char *name) {
	const char *socket = strstr(name, " Port ");
	printf("direct imagewriter:"); encode(resource);
	if (socket) printf(" \"Apple ImageWriter II\" \"%s: ImageWriter II (%.*s)\"", socket + 1, (int)(socket - name), name);
	else printf(" \"Apple ImageWriter II\" \"ImageWriter II (%s)\"", name);
	printf(" \"" DEVICE_ID "\" \"\"\n");
}

static int isVisible(const struct dirent *e) { return e->d_name[0] != '.' && !strpbrk(e->d_name, "\"\n"); }

static int isAdapter(const struct dirent *e) {		// how the drivers of USB serial adapters name their ports
	static const char *const kNames[] = { "cu.usb", "cu.wch", "cu.PL2303", "cu.SLAB_USB", "cu.Repleo", "cu.UC-232", "cu.KeySerial" };
	for (size_t i = 0; i < sizeof kNames / sizeof *kNames; ++i)
		if (strncmp(e->d_name, kNames[i], strlen(kNames[i])) == 0) return isVisible(e);
	return 0;
}

static int listPorts(void) {
	struct dirent **list;
	char resource[1100], device[1024];
	uid_t owner;
	int n = scandir(SHARED, &list, isVisible, alphasort);
	for (int i = 0; i < n; ++i) {
		snprintf(resource, sizeof resource, "/%s", list[i]->d_name);
		if (resolve(list[i]->d_name, device, sizeof device, &owner) == 0) offer(resource, list[i]->d_name);
	}
	n = scandir("/dev", &list, isAdapter, alphasort);
	for (int i = 0; i < n; ++i) {
		snprintf(resource, sizeof resource, "/dev/%s", list[i]->d_name);
		offer(resource, list[i]->d_name + 3);
	}
	return 0;
}

/* ---- talking to the printer ---- */

static int gPort = -1, gAnswers;	// how many times it gave its name

static int lookForName(void) {
	static char last[3];
	char b[256];
	ssize_t n = read(gPort, b, sizeof b);
	if (n == 0) return -1;
	if (n < 0) return errno == EAGAIN || errno == EINTR ? 0 : -1;
	for (ssize_t i = 0; i < n; ++i) {
		last[0] = last[1]; last[1] = b[i] & 0x7f;
		if (last[0] == 'I' && last[1] == 'W') ++gAnswers;
	}
	return 0;
}

// Sends it all, however long the printer holds it up, unless the job is canceled
static int sendAll(const char *data, size_t length, double limit) {
	double since = now(), start = since;
	while (length) {
		if (gCanceled && limit == 0) return -1;
		if (limit > 0 && now() - start > limit) return -1;
		struct pollfd f = { gPort, POLLIN | POLLOUT, 0 };
		if (poll(&f, 1, 500) < 0 && errno != EINTR) return -1;
		if ((f.revents & POLLIN) && lookForName()) return -1;
		if (f.revents & (POLLERR | POLLHUP | POLLNVAL)) { errno = ENXIO; return -1; }
		if (f.revents & POLLOUT) {
			ssize_t n = write(gPort, data, length);
			if (n > 0) { data += n; length -= n; since = now(); waitingFor(NULL); continue; }
			if (n < 0 && errno != EAGAIN && errno != EINTR) return -1;
			usleep(20000);
		} else if (f.revents & POLLIN) usleep(5000);
		if (!gWaiting && limit == 0 && now() - since > 45) waitingFor("The ImageWriter isn't taking data. Load paper, or press Select.");
	}
	return 0;
}

static int askName(const char *complaint, double patience) {
	int had = gAnswers;
	for (;;) {
		double start = now();
		if (sendAll("\033?", 2, 0)) return -1;
		while (now() - start < 20) {
			struct pollfd f = { gPort, POLLIN, 0 };
			if (gCanceled) return -1;
			if (poll(&f, 1, 250) > 0) {
				if (f.revents & (POLLERR | POLLHUP | POLLNVAL)) { errno = ENXIO; return -1; }
				if (lookForName()) return -1;
			}
			if (gAnswers > had) { waitingFor(NULL); return 0; }
			if (!gWaiting && now() - start > patience) waitingFor(complaint);
		}
	}
}

// Resets the printer, which sends the head to the left stop to find its place. It loses what it receives during the
// reset, up to 3 seconds: send nothing for longer than that, then make sure that it listens again
static int resetPrinter(int replies) {
	if (sendAll("\r\033c", 3, 0)) return -1;
	for (double start = now(); now() - start < 5; usleep(100000)) if (gCanceled) return -1;
	return replies ? askName("The ImageWriter doesn't answer after its reset. Turn it off and on.", 10) : 0;
}

static void drain(double limit) {
	int left = 0;
	for (double end = now() + limit; ioctl(gPort, TIOCOUTQ, &left) == 0 && left > 0 && now() < end; ) usleep(20000);
	usleep(1000000);	// what the adapter still holds
}

int main(int argc, char *argv[]) {
	if (argc == 1) return listPorts();
	if (argc != 6 && argc != 7) { fprintf(stderr, "Usage: %s job user title copies options [file]\n", argv[0]); return CUPS_BACKEND_FAILED; }
	struct sigaction a = { .sa_handler = onTerm };
	sigaction(SIGTERM, &a, NULL);
	signal(SIGPIPE, SIG_IGN);

	const char *uri = cupsBackendDeviceURI(argv);
	char scheme[32], user[64], host[256], resource[1024];
	int unused, in = argc == 7 ? open(argv[6], O_RDONLY) : 0, copies = argc == 7 ? atoi(argv[4]) : 1, baud = 9600, replies = 1;
	if (!uri || httpSeparateURI(HTTP_URI_CODING_ALL, uri, scheme, sizeof scheme, user, sizeof user, host, sizeof host, &unused, resource, sizeof resource) < HTTP_URI_STATUS_OK || resource[0] != '/') {
		fputs("ERROR: The address of the printer is not valid.\n", stderr);
		return CUPS_BACKEND_STOP;
	}
	if (in < 0) { perror("ERROR: Unable to open the print file"); return CUPS_BACKEND_FAILED; }
	char *options = strchr(resource, '?');
	if (options) {
		*options++ = 0;
		for (char *o; (o = strsep(&options, "&")); ) {
			if (!strncmp(o, "baud=", 5)) baud = atoi(o + 5);
			else if (!strcmp(o, "reply=no")) replies = 0;
		}
	}
	if ((strncmp(resource, "/dev/", 5) && strchr(resource + 1, '/')) || (baud != 300 && baud != 1200 && baud != 2400 && baud != 9600)) {
		fputs("ERROR: The address of the printer is not valid.\n", stderr);
		return CUPS_BACKEND_STOP;
	}

	for (double start = now(); (gPort = openPort(resource)) < 0; usleep(500000)) {
		if (gCanceled) return CUPS_BACKEND_OK;
		if (!gWaiting && now() - start > 2) {
			fprintf(stderr, "DEBUG: %s: %s\n", resource, strerror(errno));
			waitingFor(strncmp(resource, "/dev/", 5) ? "The serial port isn't there. Open Keyspan Serial and plug in the adapter." : "The serial port isn't there. Plug in the adapter.");
		}
	}
	struct termios t;
	tcgetattr(gPort, &t);
	cfmakeraw(&t);
	t.c_cflag = CS8 | CREAD | CLOCAL | CCTS_OFLOW;
	t.c_iflag = t.c_oflag = t.c_lflag = 0;
	cfsetspeed(&t, baud);
	if (tcsetattr(gPort, TCSANOW, &t)) { perror("ERROR: Unable to set up the serial port"); return CUPS_BACKEND_FAILED; }
	usleep(500000);				// Keyspan Serial looks at the settings now and then
	tcflush(gPort, TCIFLUSH);
	fputs("STATE: +connecting-to-device\n", stderr);
	char complaint[1200];
	snprintf(complaint, sizeof complaint, "No answer from an ImageWriter on %s. Check that it is on, has paper, its Select light is lit, and it is plugged in there.",
		strncmp(resource, "/dev/", 5) ? resource + 1 : resource + 5);
	int failed = replies && askName(complaint, 5);
	if (!failed && !gCanceled) failed = resetPrinter(replies);
	fputs("STATE: -connecting-to-device\n", stderr);

	// The last form feed waits until the printer has read all else: a single sheet leaves the printer without paper, and it stops listening
	char b[1024];
	int held = 0;
	unsigned long total = 0;
	for ( ; copies > 0 && !failed && !gCanceled; --copies) {
		ssize_t n;
		if (argc == 7) lseek(in, 0, SEEK_SET);
		while (!failed && !gCanceled && ((n = read(in, b, sizeof b)) > 0 || (n < 0 && errno == EINTR))) {
			if (n < 0) continue;
			if (held) failed = sendAll("\f", 1, 0);
			held = b[n-1] == '\f';
			total += n;
			if (!failed) failed = sendAll(b, n - held, 0);
		}
	}
	if (!failed && !gCanceled && replies) failed = askName("Waiting for the ImageWriter. Load paper, or press Select.", 90);
	if (!failed && !gCanceled && held) failed = sendAll("\f", 1, 0);
	if (gCanceled) {
		// The printer may be in the middle of a line of graphics: fill it up, forget the line, eject the page
		static char end[1280 + 5];
		memcpy(end + 1280, "\x18\033K0\f", 5);
		tcflush(gPort, TCOFLUSH);
		if (total) sendAll(end, sizeof end, 15);
		drain(5);
		close(gPort);
		return CUPS_BACKEND_OK;
	}
	if (failed) {
		fprintf(stderr, "ERROR: Lost the connection to the ImageWriter: %s\n", strerror(errno));
		close(gPort);
		return CUPS_BACKEND_FAILED;
	}
	drain(60);
	close(gPort);
	waitingFor(NULL);
	fprintf(stderr, "INFO: Sent to the ImageWriter.\nDEBUG: %lu bytes\n", total);
	return CUPS_BACKEND_OK;
}
