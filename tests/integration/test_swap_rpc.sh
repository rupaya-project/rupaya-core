#!/usr/bin/env bash
# The node calls a swap app such as BasicSwap uses to follow a swap it holds no wallet for
# (docs/superpowers/plans/2026-12-20-basicswap-integration.md, phase 1): findoutputs, gettxout,
# getrawtransaction and estimatefee. A locks an HTLC to B; an outside watcher sees the lock, sees
# B's claim reveal the preimage, and sees a second lock refunded. Usage: test_swap_rpc.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node

wallet a wallet create >/dev/null
MINE=$(wallet a wallet mineaddress | field mining_key)
node generate 190 "$MINE" >/dev/null
WORDS_B=$(wallet b wallet create | field words)
KA=$(wallet a wallet keyaddress | field key); KB_ARR=$(wallet b wallet keyaddress | field key)
# Per-swap keys (SPEC §7.2): B hands A a fresh key for each swap, never its arrangement key.
KB=$(wallet b swap key | field key); KB2=$(wallet b swap key | field key)
[ -n "$KB" ] && [ "$KB" != "$KB_ARR" ] && [ "$KB" != "$KB2" ] || fail "swap keys must be fresh: $KB $KB2 $KB_ARR"
mined() { node generate "${1:-1}" "$MINE" >/dev/null; }
height() { node getinfo | sed -n 's/.*"height":\([0-9]*\).*/\1/p'; }
expect_err() { local what="$1"; shift; { "$@" || true; } | grep -q '"error"' || fail "$what should be an error: $("$@")"; }

H0=$(height)
SECRET=$(wallet b swap secret); PRE=$(echo "$SECRET" | field preimage); HASH=$(echo "$SECRET" | field hash)
S=$(wallet a swap lock "$HASH" "$KB" 20 2)
FUND=$(echo "$S" | head -1 | field funding_txid); SID=$(echo "$S" | tail -1 | field id)
SCRIPT1=$(echo "$S" | tail -1 | field script)
case "$SCRIPT1" in *"$KA"*) fail "A's refund key must not be its arrangement key";; esac

# --- Unconfirmed: the watcher sees the lock in the mempool. --------------------------------------
node findoutputs 1 "$SID" "$H0" | grep -q "\"txid\":\"$FUND\".*\"amount\":200000000,\"confirmations\":0" ||
  fail "the unconfirmed lock should be found: $(node findoutputs 1 "$SID" "$H0")"
node getrawtransaction "$FUND" "$H0" | grep -q '"confirmations":0' || fail "a mempool tx should have 0 confirmations"
mined 2

# --- Confirmed: amount, depth, and the output still unspent. -------------------------------------
OUT=$(node findoutputs 1 "$SID" "$H0")
echo "$OUT" | grep -q "\"txid\":\"$FUND\"" || fail "lock not found: $OUT"
echo "$OUT" | grep -q "\"height\":$((H0 + 1)),\"confirmations\":2" || fail "wrong lock height or depth: $OUT"
echo "$OUT" | grep -q '"spent_by":null' || fail "the lock should be unspent: $OUT"
IDX=$(echo "$OUT" | sed -n 's/.*"index":\([0-9]*\).*/\1/p' | head -1)
node gettxout "$FUND" "$IDX" | grep -q "\"amount\":200000000,\"type\":1,\"payload\":\"$SID\",\"height\":$((H0 + 1)),\"confirmations\":2" ||
  fail "gettxout should describe the lock: $(node gettxout "$FUND" "$IDX")"
RAW=$(node getrawtransaction "$FUND" "$H0")
echo "$RAW" | grep -q "\"height\":$((H0 + 1)),\"confirmations\":2" || fail "getrawtransaction height: $RAW"
echo "$RAW" | grep -q '"hex":"[0-9a-f]\{100,\}"' || fail "getrawtransaction should return the hex: $RAW"
[ "$(node findoutputs 1 "$SID" "$((H0 + 2))")" = '{"result":[]}' ] || fail "a scan that starts after the lock finds nothing"

# --- B claims: the watcher reads the preimage from the spending witness. -------------------------
wallet b arrange add "$(echo "$S" | tail -1 | field script)" >/dev/null
wallet b swap claim "$SID" "$PRE" | grep -q SEEN_BY_NETWORK || fail "claim refused"
node findoutputs 1 "$SID" "$H0" | grep -q "\"spent_by\":{\"txid\":\"[0-9a-f]\{64\}\",\"input\":0,\"confirmations\":0,\"witness\":\[\"[0-9a-f]\{128\}\",\"$PRE\"" ||
  fail "the mempool claim should reveal the preimage: $(node findoutputs 1 "$SID" "$H0")"
mined
OUT=$(node findoutputs 1 "$SID" "$H0")
echo "$OUT" | grep -q "\"spent_by\":{\"txid\":\"[0-9a-f]\{64\}\",\"input\":0,\"height\":$((H0 + 3)),\"confirmations\":1,\"witness\":\[\"[0-9a-f]\{128\}\",\"$PRE\"" ||
  fail "the confirmed claim should reveal the preimage: $OUT"
[ "$(node gettxout "$FUND" "$IDX")" = '{"result":null}' ] || fail "a spent output is gone: $(node gettxout "$FUND" "$IDX")"
# The claim pays B's swap key, not its arrangement key, and B can spend it.
node findoutputs 0 "$KB" "$H0" | grep -q '"amount":19999' || fail "the claim should pay B's swap key: $(node findoutputs 0 "$KB" "$H0")"
[ "$(node findoutputs 0 "$KB_ARR" "$H0")" = '{"result":[]}' ] || fail "nothing should pay B's arrangement key"
awk -v x="$(wallet b wallet balance | field balance)" 'BEGIN { exit !(x > 1.99 && x < 2) }' ||
  fail "B should hold the claimed ~2 RUPX: $(wallet b wallet balance)"
wallet b send "$(wallet a wallet keyaddress | field address)" 1 >/dev/null || fail "B should spend coins on its swap key"
mined
# A wallet restored from B's words recognises the swap again once the script is added.
wallet b2 wallet restore "$WORDS_B" >/dev/null
wallet b2 arrange add "$SCRIPT1" | grep -q '"role":"recipient"' || fail "a restored wallet should find its swap key"

# --- A second lock times out and is refunded: the watcher sees a spend with no preimage. ---------
H1=$(height)
expect_err "a refund height already reached" wallet a swap lock "$HASH" "$KB2" "@$H1" 1
S2=$(wallet a swap lock "$(wallet b swap secret | field hash)" "$KB2" "@$((H1 + 3))" 1 | tail -1); S2ID=$(echo "$S2" | field id)
echo "$S2" | grep -q "\"refund_from_height\":$((H1 + 3))," || fail "the lock should refund at exactly $((H1 + 3)): $S2"
REF1=$(echo "$SCRIPT1" | sed 's/.*b17520\([0-9a-f]\{64\}\)ac68$/\1/'); REF2=$(echo "$S2" | field script | sed 's/.*b17520\([0-9a-f]\{64\}\)ac68$/\1/')
[ ${#REF1} = 64 ] && [ "$REF1" != "$REF2" ] || fail "each lock needs its own refund key: $REF1 $REF2"
mined 3
wallet a swap refund "$S2ID" | grep -q SEEN_BY_NETWORK || fail "refund after the timeout refused"
mined
node findoutputs 1 "$S2ID" "$H1" | grep -q '"witness":\["[0-9a-f]\{128\}","",' ||
  fail "a refund spends with an empty item where the preimage would be: $(node findoutputs 1 "$S2ID" "$H1")"
node findoutputs 0 "$REF2" "$H1" | grep -q '"amount":9999' || fail "the refund should pay A's swap key"

# --- Fees and bad input. -------------------------------------------------------------------------
node estimatefee | grep -q '"result":{"feerate":10}' || fail "estimatefee: $(node estimatefee)"
expect_err "an unknown tx" node getrawtransaction "$(printf '0%.0s' $(seq 64))" "$H0"
expect_err "a bad output type" node findoutputs 7 "$SID" "$H0"
expect_err "a short payload" node findoutputs 1 abcd "$H0"
expect_err "a start past the tip" node findoutputs 1 "$SID" 999999
expect_err "a bad txid" node gettxout xyz 0
echo "OK: swap watcher calls"
