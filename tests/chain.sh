#!/bin/bash
# chain.sh FILE.pdf NAME [options]: print to a drawing. Makes build/NAME.iw2 and build/NAME.png
cd "$(dirname "$0")/.." || exit 1
export PPD="$PWD/build/Apple ImageWriter II.ppd" CONTENT_TYPE=application/pdf FINAL_CONTENT_TYPE=application/vnd.cups-raster PRINTER=test
/usr/libexec/cups/filter/cgpdftoraster 1 test test 1 "$3" "$1" > "build/$2.ras" 2> "build/$2.log" || { echo "$2: rasterizer failed"; tail -5 "build/$2.log"; exit 1; }
build/rastertoimagewriter 1 test test 1 "$3" "build/$2.ras" > "build/$2.iw2" 2>> "build/$2.log" || { echo "$2: filter failed"; tail -5 "build/$2.log"; exit 1; }
grep -E 'WARNING|ERROR' "build/$2.log"
echo "$2: $(python3 tests/iw2.py "build/$2.iw2" "build/$2.png")"
