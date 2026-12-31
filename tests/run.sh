#!/bin/bash
# All tests, without a printer. The drawings are left in build/
cd "$(dirname "$0")/.." || exit 1
F=build/failures; rm -f $F
[ -f build/sample.pdf ] || swift tests/sample.swift build/sample.pdf || exit 1
exact() { tests/chain.sh build/sample.pdf "exact$1" "Resolution=$1dpi IWShading=Text IWStart=Edge" && python3 tests/compare.py "build/exact$1.ras" "build/exact$1.iw2" || echo "exact$1" >> $F; }
draw() { tests/chain.sh build/sample.pdf "$1" "IWStart=Edge $2" || echo "$1" >> $F; }
for r in 160x144 160x72 80x72; do exact $r & done
draw best "" & draw color ColorModel=RGB & draw draft Resolution=80x72dpi & draw a4 PageSize=A4 & draw photo IWShading=Photo & draw inch IWStart=Inch &
wait
cp build/draft.iw2 build/tdraft.iw2
tests/backend.sh || echo backend >> $F
if [ -e $F ]; then echo "FAILED: $(tr '\n' ' ' < $F)"; exit 1; fi
echo "All passed"
