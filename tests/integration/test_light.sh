#!/usr/bin/env bash
# T107 / US5 acceptance 2: a light node (headers only, no blocks, no UTXO set) proves its own
# payments with Merkle proofs from a FULL peer, relays its own transactions, and keeps its headers
# across a restart. Usage: test_light.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
PORT=$(( 30000 + RANDOM % 20000 ))
"$BIN/src/rupxd/rupxd" -regtest -datadir="$WORK/node" -listen=127.0.0.1:$PORT >"$WORK/node.log" 2>&1 & NODE=$!
for _ in $(seq 1 200); do node getinfo >/dev/null 2>&1 && break; sleep 0.1; done
light() { "$BIN/src/rupx-cli/rupx-cli" -regtest -datadir="$WORK/light" "$@"; }
start_light() {
  "$BIN/src/rupxd/rupxd" -regtest -light -datadir="$WORK/light" -nolisten -connect=127.0.0.1:$PORT >>"$WORK/light.log" 2>&1 & LIGHT=$!
  for _ in $(seq 1 200); do light getinfo >/dev/null 2>&1 && return 0; sleep 0.1; done
  cat "$WORK/light.log"; fail "light node did not start"
}
trap 'kill "${LIGHT:-}" 2>/dev/null; cleanup' EXIT
wait_for() { for _ in $(seq 1 "$2"); do eval "$1" >/dev/null 2>&1 && return 0; sleep 0.1; done; return 1; }

wallet a wallet create >/dev/null
MINE=$(wallet a wallet mineaddress | field mining_key)
node generate 185 "$MINE" >/dev/null
wallet b wallet create >/dev/null
H0=$(node getinfo | field height)
TX=$(wallet a send "$(wallet b wallet address | field address)" 12 | field txid)
node generate 3 "$MINE" >/dev/null                       # the payment is at H0 + 1, three blocks deep

start_light
wait_for "light getinfo | grep -q '\"headers\":188'" 300 || { light getinfo; fail "light node did not sync headers"; }
light getinfo | grep -q '"light":true' || fail "not in light mode"
light getinfo | grep -q '"utxos":0' || fail "a light node must hold no UTXO set"
if light getblockhash 1 >/dev/null 2>&1 && light getblock "$(light getblockhash 1 | field result)" | grep -q '"result"'; then
  fail "a light node must not hold blocks"
fi

# Its own payment: proved against its own headers, with the right depth.
light verifytx "$TX" "$H0" >/dev/null
wait_for "light verifytx $TX $H0 | grep -q '\"verified\":true'" 100 || { light verifytx "$TX" "$H0"; fail "payment not proved"; }
light verifytx "$TX" "$H0" | grep -q "\"height\":$((H0 + 1)),\"confirmations\":3" || fail "wrong height/depth: $(light verifytx "$TX" "$H0")"
node getmerkleproof "$TX" "$H0" | grep -q '"result":"' || fail "full node should serve the proof by RPC too"

# A transaction that does not exist is never "verified".
FAKE=$(printf 'ab%.0s' {1..32})
light verifytx "$FAKE" "$H0" >/dev/null
wait_for "light verifytx $FAKE $H0 | grep -q '\"not_found\":1'" 100 || fail "the full peer should report not found"
light verifytx "$FAKE" "$H0" | grep -q '"verified":false' || fail "an unknown tx must not verify"

# The light node relays a payment it cannot check itself; the full node mines it; the light node proves it.
RAW=$(wallet a send "$(wallet b wallet address | field address)" 3 --offline | field raw)
TX2=$(light sendrawtransaction "$RAW" | field result)
wait_for "node getrawmempool | grep -q $TX2" 100 || fail "light node did not relay the transaction"
H1=$(node getinfo | field height)
node generate 1 "$MINE" >/dev/null
light verifytx "$TX2" "$H1" >/dev/null
wait_for "light verifytx $TX2 $H1 | grep -q '\"verified\":true'" 150 || fail "relayed payment not proved"

# Headers persist: after a restart (and before any peer answers) they are all still there.
light stop >/dev/null; wait "$LIGHT" || true
"$BIN/src/rupxd/rupxd" -regtest -light -datadir="$WORK/light" -nolisten >>"$WORK/light.log" 2>&1 & LIGHT=$!
wait_for "light getinfo" 200 || fail "light node did not restart"
light getinfo | grep -q '"headers":189' || fail "headers were not kept: $(light getinfo)"
echo "light OK: headers-only sync, own payments proved (depth 3), unknown tx refused, relay, headers kept on restart"
