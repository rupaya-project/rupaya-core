#!/usr/bin/env bash
# T119 / FR-032 (US6 acceptance 3): the chain travels without the network or a website. A chain
# bundle exported from one node loads into a fresh, unconnected node; the bundle's torrent
# verifies, and a changed bundle does not. Usage: test_distribution.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
start_node
PAYOUT=$(printf '22%.0s' {1..32})
node generate 25 "$PAYOUT" >/dev/null

node exportchain "$WORK/chain.rupxb" | grep -q '"exported":25' || fail "export"
node exportchain "$WORK/part.rupxb" 1 10 | grep -q '"exported":10,"from":1,"to":10' || fail "partial export"

# A second node, never connected to anything, loads the bundle (a USB stick, a torrent, IPFS).
"$BIN/src/rupxd/rupxd" -regtest -datadir="$WORK/b" -nolisten >"$WORK/b.log" 2>&1 & B=$!
trap 'kill "$B" 2>/dev/null; cleanup' EXIT
nodeb() { "$BIN/src/rupx-cli/rupx-cli" -regtest -datadir="$WORK/b" "$@"; }
for _ in $(seq 1 200); do nodeb getinfo >/dev/null 2>&1 && break; sleep 0.1; done
nodeb import "$WORK/part.rupxb" | grep -q '"blocks_accepted":10,' || fail "first part should load"
nodeb import "$WORK/chain.rupxb" | grep -q '"blocks_accepted":25,"blocks_rejected":0' \
  || fail "the whole chain should load (blocks it already has are accepted again)"
[ "$(nodeb getbestblockhash)" = "$(node getbestblockhash)" ] || fail "tips differ after loading the bundle"

# Its torrent verifies; a changed byte does not.
python3 -I "$ROOT/contrib/distribution/make_torrent.py" make "$WORK/chain.rupxb" "$WORK/chain.torrent" | grep -q '^magnet:?xt=urn:btih:' \
  || fail "no magnet link"
python3 -I "$ROOT/contrib/distribution/make_torrent.py" verify "$WORK/chain.torrent" "$WORK/chain.rupxb" >/dev/null || fail "torrent should verify"
python3 -I -c 'import sys; f = open(sys.argv[1], "r+b"); f.seek(100); b = f.read(1); f.seek(100); f.write(bytes([b[0] ^ 1]))' "$WORK/chain.rupxb"
if python3 -I "$ROOT/contrib/distribution/make_torrent.py" verify "$WORK/chain.torrent" "$WORK/chain.rupxb" >/dev/null; then
  fail "a changed bundle must not verify"
fi
echo "distribution OK: chain bundle export/import between unconnected nodes, torrent verifies, tampering caught"
