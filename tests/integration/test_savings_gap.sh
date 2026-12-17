#!/usr/bin/env bash
# T137 / Ruling 11: the savings gap limit. A wallet never hands out a savings key 20 or more past
# its highest paid key, so a wallet restored from the 24 words finds every savings coin, change
# included. Usage: test_savings_gap.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node

WORDS=$(wallet a wallet create | field words)
MINE=$(wallet a wallet mineaddress | field mining_key)
node generate 200 "$MINE" >/dev/null

# 1. Nothing paid yet: 20 addresses, then a plain refusal that changes nothing.
for i in $(seq 1 20); do wallet a wallet savingsaddress >/dev/null || fail "savings address $i refused too early"; done
if wallet a wallet savingsaddress >"$WORK/out" 2>&1; then fail "a 21st unpaid savings address must be refused"; fi
grep -q "20 savings addresses are waiting for their first payment; use one of them or wait until one is paid" "$WORK/out" ||
  fail "refusal must say why: $(cat "$WORK/out")"

# 2. Moving money into savings is never blocked: at the limit it reuses an unpaid key.
wallet a wallet tosavings 50 >/dev/null
node generate 1 "$MINE" >/dev/null
# 3. A savings spend with change (the change key must stay inside the restore window).
wallet b wallet create >/dev/null
wallet a send "$(wallet b wallet keyaddress | field address)" 10 --from savings >/dev/null
node generate 1 "$MINE" >/dev/null
S=$(wallet a wallet savings | field savings)
awk -v s="$S" 'BEGIN { exit !(s > 39.9 && s < 40) }' || fail "A savings should be 40 minus the fee, got $S"

# 4. Restore from the words: the same savings, to the paisa.
wallet r wallet restore "$WORDS" >/dev/null
R=$(wallet r wallet savings | field savings)
[ "$R" = "$S" ] || fail "restored savings $R, original $S"
echo "savings gap OK: 20 unpaid addresses then refusal, tosavings and change inside the window, restore matches"
