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
wallet b wallet create >/dev/null
KB=$(wallet b wallet keyaddress | field key)
mined() { node generate "${1:-1}" "$MINE" >/dev/null; }
height() { node getinfo | sed -n 's/.*"height":\([0-9]*\).*/\1/p'; }
expect_err() { local what="$1"; shift; { "$@" || true; } | grep -q '"error"' || fail "$what should be an error: $("$@")"; }

H0=$(height)
SECRET=$(wallet b swap secret); PRE=$(echo "$SECRET" | field preimage); HASH=$(echo "$SECRET" | field hash)
S=$(wallet a swap lock "$HASH" "$KB" 20 2)
FUND=$(echo "$S" | head -1 | field funding_txid); SID=$(echo "$S" | tail -1 | field id)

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

# --- A second lock times out and is refunded: the watcher sees a spend with no preimage. ---------
H1=$(height)
S2=$(wallet a swap lock "$(wallet b swap secret | field hash)" "$KB" 3 1 | tail -1); S2ID=$(echo "$S2" | field id)
mined 3
wallet a swap refund "$S2ID" | grep -q SEEN_BY_NETWORK || fail "refund after the timeout refused"
mined
node findoutputs 1 "$S2ID" "$H1" | grep -q '"witness":\["[0-9a-f]\{128\}","",' ||
  fail "a refund spends with an empty item where the preimage would be: $(node findoutputs 1 "$S2ID" "$H1")"

# --- Fees and bad input. -------------------------------------------------------------------------
node estimatefee | grep -q '"result":{"feerate":10}' || fail "estimatefee: $(node estimatefee)"
expect_err "an unknown tx" node getrawtransaction "$(printf '0%.0s' $(seq 64))" "$H0"
expect_err "a bad output type" node findoutputs 7 "$SID" "$H0"
expect_err "a short payload" node findoutputs 1 abcd "$H0"
expect_err "a start past the tip" node findoutputs 1 "$SID" 999999
expect_err "a bad txid" node gettxout xyz 0
echo "OK: swap watcher calls"
