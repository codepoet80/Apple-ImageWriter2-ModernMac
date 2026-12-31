"""compare.py FILE.ras FILE.iw2: are the dots printed exactly the raster's black pixels? For black pages with IWShading=Text."""
import struct, sys, os
sys.path.insert(0, os.path.dirname(__file__))
import iw2

def pages(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'3SaR', 'expected an uncompressed raster'
    p = 4
    while p < len(d):
        h = d[p:p+1796]; p += 1796
        xdpi, ydpi = struct.unpack_from('<II', h, 276)
        w, n = struct.unpack_from('<II', h, 372); line = struct.unpack_from('<I', h, 392)[0]
        top = struct.unpack_from('<f', h, 428 + 0)[0]
        yield xdpi, ydpi, w, [d[p+i*line:p+(i+1)*line] for i in range(n)]
        p += n * line

p = iw2.Printer(); p.feed(open(sys.argv[2], 'rb').read())
sheets = list(pages(sys.argv[1]))
assert len(sheets) == len(p.pages), f'{len(sheets)} pages in, {len(p.pages)} out'
for (xdpi, ydpi, w, rows), (dots, form) in zip(sheets, p.pages):
    want = {(x, 36 + y * 144 // ydpi) for y, r in enumerate(rows) for x in range(min(w, xdpi * 8)) if 255 - r[x] >= 112}
    got = {(round(x * xdpi), y + 2 * wire) for x, y, b, _ in dots for wire in range(8) if b >> wire & 1}
    print(f'{xdpi}x{ydpi}: {len(want)} dots wanted, {len(want - got)} missing, {len(got - want)} extra')
    if want != got: sys.exit(1)
