"""A pretend ImageWriter II: follows the commands and draws the dots.
   iw2.py FILE OUT.png            draw a file of printer data, pages one below the other
   iw2.py --port LINK OUT.png     be a printer on a pseudo-terminal, until SIGTERM (options: --slow, --mute)
Anything the driver shouldn't send stops it with an error."""
import os, signal, struct, sys, time, zlib

class Bad(Exception): pass
DPI = {ord(c): d for c, d in zip('nNEeqQpP', (72, 80, 96, 107, 120, 136, 144, 160))}
INK = [(40, 40, 45), (240, 215, 30), (205, 40, 90), (20, 110, 190)]
X, Y = 320, 288                     # pixels per inch of the drawing: 2 per 1/160 inch, 2 per 1/144 inch

class Printer:
    def __init__(self, answer=lambda b: None):
        self.answer, self.gen, self.dpi, self.lf, self.form = answer, self.run(), 96, 24, 1584
        self.x, self.y, self.reverse, self.color, self.dots, self.pages, self.data = 0, 0, False, 0, [], [], 0
        self.passes = 0; self.lineused = False; self.deaf = 0; self.resets = 0
        next(self.gen)
    def feed(self, data):
        if time.time() < self.deaf: raise Bad(f'{len(data)} bytes lost during the reset')
        for b in data: self.gen.send(b)
    def digits(self, n):
        v = 0
        for _ in range(n):
            c = yield
            if c == 32: c = 48
            if not 48 <= c <= 57: raise Bad(f'digit expected, got {c}')
            v = v * 10 + c - 48
        return v
    def column(self, b):
        if self.x >= self.dpi * 8: raise Bad(f'column {self.x} is past the end of the line')
        if b: self.dots.append((self.x / self.dpi, self.y, b, self.color)); self.lineused = True
        self.x += 1
    def cr(self):
        if self.lineused: self.passes += 1
        self.x, self.lineused = 0, False
    def eject(self):
        self.cr(); self.pages.append((self.dots, self.form)); self.dots, self.y = [], 0
    def run(self):
        while True:
            c = yield
            if c == 13: self.cr()
            elif c == 10:
                self.cr(); self.y += -self.lf if self.reverse else self.lf
                if self.y >= self.form: raise Bad('ran over the end of the page')
            elif c == 12: self.eject()
            elif c == 24: self.x = 0; self.canceled = True
            elif c in (0, 15): pass
            elif c != 27: raise Bad(f'text character {c:#x}')
            else:
                c = yield
                k = chr(c)
                if c in DPI: self.dpi = DPI[c]
                elif k == 'G' or k == 'S':
                    for _ in range((yield from self.digits(4))): self.column((yield))
                elif k == 'g':
                    for _ in range((yield from self.digits(3)) * 8): self.column((yield))
                elif k == 'V':
                    n = yield from self.digits(4); b = yield
                    for _ in range(n): self.column(b)
                elif k == 'F':
                    x = yield from self.digits(4)
                    if x < self.x: raise Bad('head moved back')
                    self.x = x
                elif k == 'T':
                    self.lf = yield from self.digits(2)
                    if not self.lf: raise Bad('ESC T 00')
                elif k == 'H': self.form = yield from self.digits(4)
                elif k == 'L':
                    if (yield from self.digits(3)): raise Bad('left margin')
                elif k == 'K': self.color = (yield) - 48
                elif k == 'l': yield
                elif k in 'ZD':
                    a, b = (yield), (yield)
                    if (k, a, b) not in (('Z', 0xA0, 0), ('D', 0, 4)): raise Bad(f'switches {k} {a} {b}')
                elif k == 'f': self.reverse = False
                elif k == 'r': self.reverse = True
                elif k == 'c': self.deaf = time.time() + 3; self.resets += 1; self.x = 0
                elif k == '?': self.answer(b'IW10\r')
                elif k in '<>"YWz': pass
                else: raise Bad(f'ESC {k!r}')
    def draw(self, path):
        pages = self.pages + ([(self.dots, self.form)] if self.dots else [])
        w, h = int(8.5 * X), sum(p[1] * 2 for p in pages) or 2
        img = bytearray(b'\xfc' * (w * h * 3)); top = 0
        import math
        r = 2.05        # radius of a dot in pixels: 1/72 inch across
        disc = [(dx, dy) for dx in range(-3, 4) for dy in range(-3, 4) if (dx * 0.9) ** 2 + dy ** 2 <= r * r]
        for dots, form in pages:
            for x, y, b, color in dots:
                cx = int((0.25 + x) * X)
                for wire in range(8):
                    if b >> wire & 1:
                        cy = top + (y + wire * 2) * 2
                        for dx, dy in disc:
                            px, py = cx + dx, cy + dy
                            if 0 <= px < w and 0 <= py < h:
                                i = (py * w + px) * 3
                                for k in range(3): img[i+k] = min(img[i+k], INK[color][k]) if color < 4 else 0
            for x in range(w * 3): img[(top * w * 3) + x] = 150
            top += form * 2
        raw = b''.join(b'\0' + bytes(img[i:i+w*3]) for i in range(0, len(img), w * 3))
        def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
        open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 3)) + chunk(b'IEND', b''))
    def report(self):
        return f'{len(self.pages)} pages, {self.passes} passes of the head, {self.data} bytes ({self.data / 960:.0f} s at 9600 baud)' + (f', page left in: {len(self.dots)} columns' if self.dots else '')

if __name__ == '__main__':
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    if '--port' not in sys.argv:
        p = Printer(); d = open(args[0], 'rb').read(); p.data = len(d)
        p.feed(d); p.draw(args[1]); print(p.report())
    else:
        import pty, select, tty
        m, s = pty.openpty(); tty.setraw(s)
        if os.path.lexists(args[0]): os.unlink(args[0])
        os.symlink(os.ttyname(s), args[0]); os.close(s)
        def stop(*a): raise SystemExit
        signal.signal(signal.SIGTERM, stop)
        p = Printer((lambda b: None) if '--mute' in sys.argv else (lambda b: os.write(m, b)))
        raw = open(args[1] + '.raw', 'wb')
        try:
            while True:
                f = select.poll(); f.register(m, select.POLLIN)
                f.poll(200)
                try: d = os.read(m, 200)
                except OSError: d = b''
                if not d: time.sleep(.02); continue
                p.data += len(d); raw.write(d); raw.flush(); p.feed(d)
                if '--slow' in sys.argv: time.sleep(len(d) / 960)
        finally:
            os.unlink(args[0]); print(p.report(), 'canceled' if hasattr(p, 'canceled') else '', flush=True)
            if '--slow' not in sys.argv and '--mute' not in sys.argv: p.draw(args[1])
