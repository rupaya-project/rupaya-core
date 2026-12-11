#!/usr/bin/env bash
# T137: post-quantum savings end to end on regtest. Mine to spending, move to savings, spend from
# savings to a key address, refuse a silent-payment address and an offline export from savings,
# and find the savings again after restoring from the 24 words. Usage: test_savings.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node

WORDS=$(wallet a wallet create | field words)
MINE=$(wallet a wallet mineaddress | field mining_key)
node generate 200 "$MINE" >/dev/null
SADDR=$(wallet a wallet savingsaddress | field address)
case "$SADDR" in rrupx1*) ;; *) fail "bad savings address $SADDR";; esac
[ "$(wallet a wallet savingsaddress | field address)" != "$SADDR" ] || fail "each savings address must be fresh"

wallet a wallet tosavings 50 >/dev/null
node generate 1 "$MINE" >/dev/null
wallet a wallet savings | grep -q '"savings":"50.00000000"' || fail "A savings should be 50: $(wallet a wallet savings)"

wallet b wallet create >/dev/null
KADDR=$(wallet b wallet keyaddress | field address)
wallet a send "$KADDR" 10 --from savings >/dev/null
node generate 1 "$MINE" >/dev/null
wallet b wallet balance | grep -q '"balance":"10.00000000"' || fail "B should hold 10: $(wallet b wallet balance)"
S=$(wallet a wallet savings | field savings)
awk -v s="$S" 'BEGIN { exit !(s > 39.9 && s < 40) }' || fail "A savings should be 40 minus the fee, got $S"

wallet a send "$KADDR" 1 >/dev/null; node generate 1 "$MINE" >/dev/null
[ "$(wallet a wallet savings | field savings)" = "$S" ] || fail "a plain send must leave savings alone"

SP=$(wallet b wallet address | field address)
if wallet a send "$SP" 1 --from savings >"$WORK/out" 2>&1; then fail "savings to a silent-payment address must be refused"; fi
grep -q "silent-payment" "$WORK/out" || fail "refusal must say why: $(cat "$WORK/out")"
if wallet a send "$KADDR" 1 --from savings --offline >"$WORK/out" 2>&1; then fail "offline savings must be refused"; fi
grep -q "too big for offline" "$WORK/out" || fail "offline refusal must say why: $(cat "$WORK/out")"

wallet r wallet restore "$WORDS" >/dev/null
wallet r wallet savings | grep -q "\"savings\":\"$S\"" || fail "restored wallet must find savings $S: $(wallet r wallet savings)"
echo "savings OK: mine, move to savings, spend from savings, refusals, restore from words"
