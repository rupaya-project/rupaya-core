#!/usr/bin/env bash
# SPEC §7.5 deposit keys on regtest: one address per payer, each payment found and spendable, a
# restore from the 24 words finds every deposit inside the 1,000-key look-ahead and, with
# --deposit-lookahead, one past it. Usage: test_deposits.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node

WORDS=$(wallet a wallet create | field words)
wallet b wallet create >/dev/null
MINE=$(wallet b wallet mineaddress | field mining_key)
node generate 200 "$MINE" >/dev/null

# 1. Three deposit addresses, in order, all different.
D0=$(wallet a wallet depositaddress | field address)
D1=$(wallet a wallet depositaddress | field address)
OUT=$(wallet a wallet depositaddress)
D2=$(echo "$OUT" | field address)
[ "$(echo "$OUT" | field index)" = 2 ] || fail "third deposit address should be index 2: $OUT"
[ "$(echo "$OUT" | field beyond_lookahead)" = false ] || fail "index 2 is inside the look-ahead: $OUT"
[ "$D0" != "$D1" ] && [ "$D1" != "$D2" ] || fail "deposit addresses repeat"

# Addresses of keys never handed out (900 and 1950), from a copy restored with a wide look-ahead.
wallet x wallet restore "$WORDS" --deposit-lookahead 2000 >/dev/null
wallet x wallet deposits >"$WORK/x.txt"
D900=$(grep '"index":900,' "$WORK/x.txt" | field address)
D1950=$(grep '"index":1950,' "$WORK/x.txt" | field address)
[ "$(grep '"index":2,' "$WORK/x.txt" | field address)" = "$D2" ] || fail "restored copy derives other addresses"

# 2. Payments to 0, 2 and 900 are each found; 1 stays unpaid.
wallet b send "$D0" 1 >/dev/null
wallet b send "$D2" 2 >/dev/null
wallet b send "$D900" 3 >/dev/null
node generate 1 "$MINE" >/dev/null
[ "$(wallet a wallet balance | field balance)" = 6.00000000 ] || fail "A should hold the three deposits: $(wallet a wallet balance)"
PAID=$(wallet a wallet deposits --paid | grep -c '"payments":1') || true
[ "$PAID" = 3 ] || fail "three paid deposit addresses expected: $(wallet a wallet deposits --paid)"
I=$(wallet a wallet depositaddress | field index)
[ "$I" -ge 901 ] || fail "a paid index must never be handed out again, got $I"

# 3. A payment past the window (used 901 + 1000) is not seen by A nor by a default restore ...
wallet b send "$D1950" 4 >/dev/null
node generate 1 "$MINE" >/dev/null
[ "$(wallet a wallet balance | field balance)" = 6.00000000 ] || fail "1950 is past A's window"
wallet r wallet restore "$WORDS" >/dev/null
[ "$(wallet r wallet balance | field balance)" = 6.00000000 ] || fail "default restore: $(wallet r wallet balance)"
I=$(wallet r wallet depositaddress | field index)
[ "$I" -ge 901 ] || fail "a restored wallet must skip paid indices, got $I"
# ... but is with --deposit-lookahead.
wallet s wallet restore "$WORDS" --deposit-lookahead 2000 >/dev/null
[ "$(wallet s wallet balance | field balance)" = 10.00000000 ] || fail "wide restore: $(wallet s wallet balance)"

# 4. Deposits are spendable: A pays B 5 RUPX out of them.
wallet a send "$(wallet b wallet keyaddress | field address)" 5 >/dev/null
node generate 1 "$MINE" >/dev/null
BAL=$(wallet a wallet balance | field balance)
awk -v s="$BAL" 'BEGIN { exit !(s > 0.99 && s < 1) }' || fail "A should hold 1 RUPX minus the fee, got $BAL"
echo "deposits OK: addresses in order, payments found, paid keys never reissued, restore inside and past the window, spendable"
