#!/usr/bin/env bash
# T137: `tosavings all` with more mature coins than one send can carry (64) moves the 64 largest, says so,
# and a second run takes the rest. Own script: 245 blocks make every wallet command slow under a sanitizer.
# Usage: test_savings_cap.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node
wallet a wallet create >/dev/null
MINE=$(wallet a wallet mineaddress | field mining_key)
node generate 245 "$MINE" >/dev/null # 66 mature coins on regtest (maturity 180)
wallet a wallet tosavings all >"$WORK/out" 2>&1 || fail "tosavings all with over 64 coins: $(cat "$WORK/out")"
grep -q "run tosavings all again" "$WORK/out" || fail "must say coins were left behind: $(cat "$WORK/out")"
node generate 1 "$MINE" >/dev/null
S=$(wallet a wallet savings | field savings)
awk -v s="$S" 'BEGIN { exit !(s > 3000) }' || fail "savings should hold 64 coinbases, got $S"
wallet a wallet tosavings all >/dev/null || fail "second tosavings all must take the rest"
echo "savings cap OK"
