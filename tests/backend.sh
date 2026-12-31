#!/bin/bash
# Tests build/imagewriter against the pretend printer. Needs build/best.iw2 from tests/chain.sh
cd "$(dirname "$0")/.." || exit 1
B=build/backend; mkdir -p $B
printer() { python3 -u tests/iw2.py --port "$PWD/$B/$1.port" "$B/$1.png" "${@:2}" > "$B/$1.txt" 2>&1 & P=$!; for i in {1..50}; do [ -L "$B/$1.port" ] && return; sleep .1; done; }
uri() { echo "imagewriter:$(readlink "$PWD/$B/$1.port")"; }
finish() { kill $P; wait $P 2>/dev/null; }
result() { if [ "$2" = ok ]; then echo "passed: $1"; else echo "FAILED: $1 ($2)"; touch $B/failed; fi; }
rm -f $B/failed

normal() {
	printer normal
	DEVICE_URI=$(uri normal) build/imagewriter 1 u t 1 "" < build/best.iw2 2> $B/normal.log; r=$?
	finish
	# the same data, but for the questions
	python3 - <<X && [ $r = 0 ] && result "a job arrives complete" ok || result "a job arrives complete" "exit $r, $(cat $B/normal.txt)"
got, want = open('$B/normal.png.raw','rb').read(), open('build/best.iw2','rb').read()
assert got == b'\x1b?\r\x1bc\x1b?' + want[:-1] + b'\x1b?\f', (len(got), len(want))
X
}
twocopies() {
	printer copies
	DEVICE_URI=$(uri copies) build/imagewriter 1 u t 2 "" build/tdraft.iw2 2> $B/copies.log; r=$?
	finish; grep -q '^2 pages' $B/copies.txt && [ $r = 0 ] && result "two copies of a file" ok || result "two copies of a file" "exit $r, $(cat $B/copies.txt)"
}
mute() {
	printer mute --mute
	DEVICE_URI=$(uri mute) build/imagewriter 1 u t 1 "" < build/best.iw2 2> $B/mute.log & J=$!
	sleep 8; grep -q "+offline-report" $B/mute.log && s=ok || s="no message"
	kill $J; wait $J; r=$?; finish
	[ "$(cat $B/mute.png.raw | xxd -p)" = 1b3f ] || s="sent $(wc -c < $B/mute.png.raw) bytes"
	result "a silent printer: says so, sends no data, can be canceled" "$([ $r = 0 ] && echo "$s" || echo "exit $r")"
}
cancel() {
	printer cancel --slow
	DEVICE_URI=$(uri cancel) build/imagewriter 1 u t 1 "" < build/best.iw2 2> $B/cancel.log & J=$!
	sleep 15; kill $J; s=$SECONDS; wait $J; r=$?; s=$((SECONDS - s)); sleep 3; finish
	grep -q '^1 pages.*canceled' $B/cancel.txt && [ $r = 0 ] && [ $s -lt 25 ] && result "cancel in the middle ejects the page (${s}s)" ok || result "cancel in the middle" "exit $r after ${s}s: $(tail -3 $B/cancel.txt)"
}
missing() {
	DEVICE_URI="imagewriter:/dev/cu.nothing" build/imagewriter 1 u t 1 "" < build/best.iw2 2> $B/missing.log & J=$!
	sleep 4; grep -q "isn't there" $B/missing.log && s=ok || s="no message"; kill $J; wait $J; result "a missing port: waits and says so" "$s"
}
refused() {
	s=ok
	for u in "imagewriter:/../../etc/passwd" "imagewriter:/a/b" "imagewriter:/dev/cu.x?baud=1" "http"; do
		DEVICE_URI="$u" build/imagewriter 1 u t 1 "" < /dev/null 2> /dev/null; [ $? = 4 ] || s="$u accepted"; done
	result "bad addresses are refused" "$s"
}
cp build/draft.iw2 build/tdraft.iw2
normal & twocopies & mute & cancel & missing & refused & wait
[ ! -e $B/failed ]
