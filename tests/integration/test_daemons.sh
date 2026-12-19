#!/usr/bin/env bash
# End to end on regtest with the real binaries: mine via RPC, sync a second daemon over TCP,
# query RPC, shut down cleanly. Usage: test_daemons.sh <build dir>
set -euo pipefail
BIN="$1"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/rupx_daemons.XXXXXX")"
PORT=$(( 30000 + RANDOM % 20000 ))
PAYOUT=$(printf '11%.0s' {1..32})
cleanup() { kill "${P1:-}" "${P2:-}" 2>/dev/null || true; wait 2>/dev/null || true; rm -rf "$WORK"; }
trap cleanup EXIT
cli() { local d="$1"; shift; "$BIN/src/rupx-cli/rupx-cli" -regtest -datadir="$d" "$@"; }
wait_for() { for _ in $(seq 1 200); do eval "$1" >/dev/null 2>&1 && return 0; sleep 0.1; done; echo "timeout: $1"; return 1; }

"$BIN/src/rupxd/rupxd" -regtest -datadir="$WORK/a" -listen=127.0.0.1:$PORT >"$WORK/a.log" 2>&1 & P1=$!
wait_for "cli '$WORK/a' getinfo"
cli "$WORK/a" generate 10 "$PAYOUT" >/dev/null
cli "$WORK/a" getinfo | grep -q '"height":10' || { echo "node a did not reach height 10"; exit 1; }

"$BIN/src/rupxd/rupxd" -regtest -datadir="$WORK/b" -nolisten -connect=127.0.0.1:$PORT >"$WORK/b.log" 2>&1 & P2=$!
wait_for "cli '$WORK/b' getinfo | grep -q '\"height\":10'"
[ "$(cli "$WORK/a" getbestblockhash)" = "$(cli "$WORK/b" getbestblockhash)" ] || { echo "tips differ"; exit 1; }

cli "$WORK/a" generate 3 "$PAYOUT" >/dev/null       # relayed to b as INV -> headers -> block
wait_for "cli '$WORK/b' getinfo | grep -q '\"height\":13'"
cli "$WORK/b" getblockhash 13 | grep -q '"result"'
cli "$WORK/b" getpeerinfo | grep -q '"ready":1'
if cli "$WORK/a" sendrawtransaction 00 >/dev/null; then echo "garbage tx accepted"; exit 1; fi
if cli "$WORK/a" nosuchmethod >/dev/null; then echo "unknown method accepted"; exit 1; fi

# GNU first: on Linux `stat -f` means filesystem status and prints before it fails.
PERM=$(stat -c '%a' "$WORK/a/rpc.sock" 2>/dev/null || stat -f '%Lp' "$WORK/a/rpc.sock")
[ "$PERM" = "600" ] || { echo "rpc socket mode is $PERM, expected 600"; exit 1; }

cli "$WORK/a" stop >/dev/null
cli "$WORK/b" stop >/dev/null
wait "$P1" "$P2"
grep -q "shutting down at height 13" "$WORK/a.log"
grep -q "shutting down at height 13" "$WORK/b.log"
echo "daemons OK: mined 13 blocks, synced, relayed, clean shutdown"
