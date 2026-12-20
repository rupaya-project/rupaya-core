#!/usr/bin/env bash
# T100 / US4 acceptance: on regtest, three wallets set up a 2-of-3 joint account, an escrow, an
# inheritance and an atomic-swap HTLC, then try every spend path through the real node: only the
# authorised ones confirm. Usage: test_arrangements.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node

wallet a wallet create >/dev/null
MINE=$(wallet a wallet mineaddress | field mining_key)
node generate 190 "$MINE" >/dev/null
wallet b wallet create >/dev/null
wallet c wallet create >/dev/null
KA=$(wallet a wallet keyaddress | field key); AA=$(wallet a wallet keyaddress | field address)
KB=$(wallet b wallet keyaddress | field key); AB=$(wallet b wallet keyaddress | field address)
KC=$(wallet c wallet keyaddress | field key); AC=$(wallet c wallet keyaddress | field address)
mined() { node generate "${1:-1}" "$MINE" >/dev/null; }
balance() { wallet "$1" wallet balance | field balance; }
# expect_fail <what> <command...>: the command must be refused
expect_fail() { local what="$1"; shift; if "$@" >"$WORK/out" 2>&1; then cat "$WORK/out"; fail "$what should have been refused"; fi; }

# --- 1. Joint 2-of-3 (acceptance 1): one signature is refused, two succeed. -----------------------
# (Key order matters: the escrow below over a, b, c in that order is the very same script.)
J=$(wallet a arrange joint 2 "$KB,$KA,$KC")
JID=$(echo "$J" | field id); JADDR=$(echo "$J" | field address)
[ "$(wallet b arrange joint 2 "$KB,$KA,$KC" | field id)" = "$JID" ] || fail "co-signers must derive the same arrangement"
wallet c arrange joint 2 "$KB,$KA,$KC" >/dev/null
wallet a send "$JADDR" 10 >/dev/null; mined
wallet b arrange list | grep "$JID" | grep -q '"amount":"10.00000000"' || fail "joint account should hold 10"

wallet a pst create "$JID" "$AC:4" --out="$WORK/j.rupxpst" >/dev/null
wallet a pst sign "$WORK/j.rupxpst" | grep -q '"signatures_missing":1' || fail "one signature should leave one missing"
expect_fail "a 1-of-3 joint spend" wallet a pst finalize "$WORK/j.rupxpst"
# The PST travels to b as QR text; b checks where the money goes, then signs.
TEXT=$(wallet a pst show "$WORK/j.rupxpst" | sed -n 's/.*"text":"\([^"]*\)".*/\1/p')
wallet b pst show "$TEXT" | grep -q "\"address\":\"$AC\",\"amount\":\"4.00000000\"" || fail "b should see 4 RUPX to c"
wallet b pst sign "$TEXT" --out="$WORK/j2.rupxpst" | grep -q '"signatures_missing":0' || fail "two signatures should be enough"
wallet b pst finalize "$WORK/j2.rupxpst" | grep -q SEEN_BY_NETWORK || fail "2-of-3 spend not accepted"
mined
[ "$(balance c)" = "4.00000000" ] || fail "c should have received 4 from the joint account, has $(balance c)"
wallet a arrange list | grep "$JID" | grep -q '"amount":"5\.9' || fail "change should stay in the joint account"

# --- 2. Escrow: buyer a, seller b, arbiter c. The arbiter alone cannot release; seller + arbiter can.
E=$(wallet a arrange escrow "$KA" "$KB" "$KC"); EID=$(echo "$E" | field id)
wallet b arrange escrow "$KA" "$KB" "$KC" >/dev/null; wallet c arrange escrow "$KA" "$KB" "$KC" >/dev/null
wallet a send "$(echo "$E" | field address)" 5 >/dev/null; mined
wallet c pst create "$EID" "$AC:rest" --out="$WORK/e_c.rupxpst" >/dev/null
wallet c pst sign "$WORK/e_c.rupxpst" >/dev/null
expect_fail "the arbiter alone" wallet c pst finalize "$WORK/e_c.rupxpst"
B0=$(balance b)
wallet b pst create "$EID" "$AB:rest" --out="$WORK/e.rupxpst" >/dev/null
cp "$WORK/e.rupxpst" "$WORK/e_arb.rupxpst"
wallet b pst sign "$WORK/e.rupxpst" >/dev/null
wallet c pst sign "$WORK/e_arb.rupxpst" >/dev/null            # signed separately, then combined
wallet b pst combine "$WORK/e_all.rupxpst" "$WORK/e.rupxpst" "$WORK/e_arb.rupxpst" | grep -q '"signatures_missing":0' \
  || fail "combined PST should be complete"
wallet b pst finalize "$WORK/e_all.rupxpst" | grep -q SEEN_BY_NETWORK || fail "seller + arbiter release refused"
mined
awk -v a="$(balance b)" -v b="$B0" 'BEGIN { exit !(a - b > 4.99 && a - b < 5) }' || fail "seller should get ~5 RUPX"

# --- 3. Inheritance (acceptance 2, 3): owner a; heirs b and c (2-of-2) after 10 blocks. -----------
I=$(wallet a arrange inherit "$KA" 10 2 "$KB,$KC"); IID=$(echo "$I" | field id)
wallet b arrange inherit "$KA" 10 2 "$KB,$KC" >/dev/null; wallet c arrange inherit "$KA" 10 2 "$KB,$KC" >/dev/null
wallet a send "$(echo "$I" | field address)" 3 >/dev/null; mined
wallet b pst create "$IID" "$AB:rest" --out="$WORK/i.rupxpst" | grep -q '"path":"heirs"' || fail "b's default path is heirs"
wallet b pst sign "$WORK/i.rupxpst" >/dev/null; wallet c pst sign "$WORK/i.rupxpst" >/dev/null
expect_fail "heirs before the period" wallet b pst finalize "$WORK/i.rupxpst"
grep -q LOCKED "$WORK/out" || fail "the early heirs' claim should fail as LOCKED: $(cat "$WORK/out")"
# The owner is active: moving the coins back in restarts the clock (any time, by the owner alone).
wallet a arrange refresh "$IID" | grep -q SEEN_BY_NETWORK || fail "owner refresh refused"
mined
mined 7                                                         # 8 of 10 blocks gone: refresh is due
wallet a wallet balance 2>"$WORK/warn" >/dev/null
grep -q "your heirs will be able to take" "$WORK/warn" || fail "owner should be warned in plain words: $(cat "$WORK/warn")"
wallet a arrange list | grep "$IID" | grep -q '"refresh_due":true' || fail "list should show refresh due"
mined 2                                                         # the period has passed with no owner activity
wallet b pst create "$IID" "$AB:2" "$AC:rest" --out="$WORK/i2.rupxpst" >/dev/null   # shares chosen by the heirs
wallet b pst sign "$WORK/i2.rupxpst" >/dev/null; wallet c pst sign "$WORK/i2.rupxpst" >/dev/null
wallet c pst finalize "$WORK/i2.rupxpst" | grep -q SEEN_BY_NETWORK || fail "heirs after the period refused"
mined
awk -v x="$(balance c)" 'BEGIN { exit !(x > 4.99 && x < 5) }' || fail "c should now hold 4 + ~1 RUPX, has $(balance c)"

# --- 4. Atomic swap HTLC (acceptance 4): claim with the secret; refund only after the timeout. ----
SECRET=$(wallet b swap secret); PRE=$(echo "$SECRET" | field preimage); HASH=$(echo "$SECRET" | field hash)
S=$(wallet a swap lock "$HASH" "$KB" 20 2 | tail -1); SID=$(echo "$S" | field id); SSCRIPT=$(echo "$S" | field script)
mined
wallet b arrange add "$SSCRIPT" | grep -q '"role":"recipient"' || fail "b should see itself as the recipient"
expect_fail "a claim with the wrong secret" wallet b swap claim "$SID" "$HASH"
expect_fail "the refund before the timeout" wallet a swap refund "$SID"
wallet b swap claim "$SID" "$PRE" | grep -q SEEN_BY_NETWORK || fail "claim with the secret refused"
mined
# a learns the secret from the chain: what it needs to claim its side on the other chain.
wallet a swap status "$SID" | grep -q "\"preimage\":\"$PRE\"" || fail "a should learn the preimage from b's claim"

S2=$(wallet a swap lock "$(wallet c swap secret | field hash)" "$KC" 5 1 | tail -1); S2ID=$(echo "$S2" | field id)
mined
expect_fail "an early refund" wallet a swap refund "$S2ID"
mined 5
wallet a swap refund "$S2ID" | grep -q SEEN_BY_NETWORK || fail "refund after the timeout refused"
mined
wallet a wallet coins | grep -q '"kind":"swap"' || fail "the refund should pay a's swap key (SPEC §7.2)"

echo "arrangements OK: joint 2-of-3, escrow, inheritance (early heirs refused, owner refresh, warning, heirs after), HTLC claim/refund"
