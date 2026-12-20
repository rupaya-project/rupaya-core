#!/usr/bin/env bash
# T062: two wallets, two payments to one address land on distinct one-time keys;
# the sender sees SEEN_BY_NETWORK then CONFIRMED(1). Usage: test_payment.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node

wallet a wallet create >/dev/null
MINE=$(wallet a wallet mineaddress | field mining_key)
node generate 181 "$MINE" >/dev/null
wallet a wallet balance | grep -q '"balance":"34436.83409390","spendable":"380.51750380"' || fail "A: 181 coinbases, 2 mature for block 182"
[ "$(wallet a wallet history | grep -c '"direction":"in","mined":true')" = 181 ] || fail "A: 181 block rewards should be marked mined"
wallet b wallet create >/dev/null
ADDR_B=$(wallet b wallet address | field address)
case "$ADDR_B" in rrupx1*) ;; *) fail "bad address $ADDR_B";; esac

OUT=$(wallet a send "$ADDR_B" 10)
TX1=$(echo "$OUT" | field txid)
echo "$OUT" | grep -q '"state":"SEEN_BY_NETWORK"' || fail "first send not seen: $OUT"
wallet a wallet history | grep "$TX1" | grep -q SEEN_BY_NETWORK || fail "history should show SEEN_BY_NETWORK"

node generate 1 "$MINE" >/dev/null
wallet a wallet history | grep "$TX1" | grep -q '"state":"CONFIRMED","confirmations":1' || fail "not CONFIRMED(1)"
wallet b wallet balance | grep -q '"balance":"10.00000000"' || fail "B should hold 10 RUPX: $(wallet b wallet balance)"
wallet b wallet history | grep -q mined && fail "B: a payment received is not a block found"

wallet a send "$ADDR_B" 5 >/dev/null
node generate 1 "$MINE" >/dev/null
wallet b wallet balance | grep -q '"balance":"15.00000000"' || fail "B should hold 15 RUPX"
KEYS=$(wallet b wallet coins | sed -n 's/.*"key":"\([0-9a-f]*\)".*/\1/p' | sort -u | wc -l | tr -d ' ')
N=$(wallet b wallet coins | wc -l | tr -d ' ')
[ "$N" = 2 ] && [ "$KEYS" = 2 ] || fail "expected 2 coins on 2 distinct keys, got $N coins / $KEYS keys"
echo "payment OK: 2 payments to one address, 2 distinct output keys, SEEN_BY_NETWORK -> CONFIRMED(1)"
