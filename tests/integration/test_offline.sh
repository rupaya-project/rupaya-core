#!/usr/bin/env bash
# T098 / US3: payments signed offline travel as a file, as QR text, and through the node's file
# inbox (USB stick), then confirm. Usage: test_offline.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
mkdir -p "$WORK/usb"
NODE_ARGS="-filedir=$WORK/usb" start_node

wallet a wallet create >/dev/null
MINE=$(wallet a wallet mineaddress | field mining_key)
node generate 183 "$MINE" >/dev/null
wallet b wallet create >/dev/null
ADDR_B=$(wallet b wallet address | field address)

# 1. As a .rupxb file, imported with rupx-cli.
OUT=$(wallet a send "$ADDR_B" 7 --export=file:"$WORK/pay1.rupxb")
TX1=$(echo "$OUT" | head -1 | field txid)
echo "$OUT" | grep -q SIGNED_OFFLINE || fail "file export should be SIGNED_OFFLINE"
[ -s "$WORK/pay1.rupxb" ] || fail "no bundle written"
node import "$WORK/pay1.rupxb" | grep -q "$TX1" || fail "file import not accepted"

# 2. As QR text (what a phone camera app reads off the QR code).
OUT=$(wallet a send "$ADDR_B" 3 --export=qr 2>/dev/null)
TEXT=$(echo "$OUT" | sed -n 's/.*"text":"\(RUPX:[^"]*\)".*/\1/p')
echo "$OUT" | grep -q '"qr_version":\(1\|2\|3\|4\|5\|6\|7\|8\|9\|10\),' || fail "payment does not fit a version-10 QR: $OUT"
node import "$TEXT" | grep -q '"result"' || fail "QR text import not accepted"

# 3. Dropped into the node's file inbox (a USB stick plugged into an offline gateway).
OUT=$(wallet a send "$ADDR_B" 2 --export=file:"$WORK/usb/in/pay3.rupxb")
TX3=$(echo "$OUT" | head -1 | field txid)
for _ in $(seq 1 100); do node getrawmempool | grep -q "$TX3" && break; sleep 0.1; done
node getrawmempool | grep -q "$TX3" || fail "node did not pick up the bundle from its file inbox"
[ -e "$WORK/usb/in/pay3.rupxb.done" ] || fail "bundle not marked done"

node generate 1 "$MINE" >/dev/null
wallet b wallet balance | grep -q '"balance":"12.00000000"' || fail "B should hold 7 + 3 + 2 = 12 RUPX: $(wallet b wallet balance)"
[ "$(wallet a wallet history | grep '"direction":"out"' | grep -c CONFIRMED)" = 3 ] || fail "all three should be CONFIRMED"
echo "offline OK: file, QR text and USB inbox payments confirmed"
