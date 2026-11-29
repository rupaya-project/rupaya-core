#!/usr/bin/env bash
# T063: the same coin spent twice. A copy of the wallet (restored from the same words) tries to
# spend a coin the original already spent: the node rejects the broadcast, and an offline copy
# becomes FAILED once the first spend confirms. Usage: test_doublespend.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node

WORDS=$(wallet a wallet create | field words)
wallet a2 wallet restore "$WORDS" 1 >/dev/null
MINE=$(wallet a wallet mineaddress | field mining_key)
[ "$MINE" = "$(wallet a2 wallet mineaddress | field mining_key)" ] || fail "restored wallet has different keys"
node generate 181 "$MINE" >/dev/null
wallet b wallet create >/dev/null
ADDR_B=$(wallet b wallet address | field address)

wallet a send "$ADDR_B" 10 | grep -q SEEN_BY_NETWORK || fail "first spend not accepted"
if OUT=$(wallet a2 send "$ADDR_B" 20); then fail "second spend of the same coin was accepted: $OUT"; fi
echo "$OUT" | grep -q MEMPOOL_CONFLICT || fail "expected MEMPOOL_CONFLICT, got: $OUT"

TX2=$(wallet a2 send "$ADDR_B" 20 --offline | field txid)
wallet a2 wallet history | grep "$TX2" | grep -q SIGNED_OFFLINE || fail "offline spend should be SIGNED_OFFLINE"
node generate 1 "$MINE" >/dev/null
wallet a2 wallet history | grep "$TX2" | grep -q '"state":"FAILED"' || fail "conflicting spend should be FAILED"
wallet a2 wallet balance | grep -q '"pending_out":"0.00000000"' || fail "failed spend must release its coins"
echo "double spend OK: rejected by the node, offline copy FAILED, coins released"
