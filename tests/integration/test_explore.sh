#!/usr/bin/env bash
# `rupx-cli explore`: the block explorer over this computer's own node (docs/desktop-wallet.md).
# Blocks are decoded from the node itself; a txid is found in the mempool or the last 10000 blocks.
# Usage: test_explore.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node

wallet phone wallet create >/dev/null
MINE=$(wallet phone wallet mineaddress | field mining_key)
node generate 181 "$MINE" >/dev/null
firstto() { grep -o '"to":"[^"]*"' | head -1 | cut -d'"' -f4; } # the first output's address
KEYADDR=$(node explore 1 | sed -n 2p | firstto)
[ -n "$KEYADDR" ] || fail "block 1's coinbase has no address: $(node explore 1)"

# 1. The newest blocks, newest first, at most 12.
node explore >"$WORK/recent"
[ "$(wc -l <"$WORK/recent")" -eq 12 ] || fail "explore lists $(wc -l <"$WORK/recent") blocks, expected 12"
[ "$(head -1 "$WORK/recent" | field height)" = 181 ] || fail "newest first: $(head -1 "$WORK/recent")"

# 2. A block by height and by hash: the same block, its coinbase paying the miner's key.
node explore 5 >"$WORK/b5"
HASH=$(head -1 "$WORK/b5" | field hash)
[ "$(head -1 "$WORK/b5" | field height)" = 5 ] || fail "height 5: $(head -1 "$WORK/b5")"
node explore "$HASH" | cmp -s - "$WORK/b5" || fail "the block by hash differs from the block by height"
sed -n 2p "$WORK/b5" | grep -q "\"coinbase\":true" || fail "first transaction is not the coinbase"
[ "$(sed -n 2p "$WORK/b5" | firstto)" = "$KEYADDR" ] || fail "coinbase does not pay the miner"

# 3. A transaction: in the mempool first, then in the block that holds it.
ADDR=$(wallet other wallet create >/dev/null; wallet other wallet address | field address)
TX=$(wallet phone send "$ADDR" 3 | field txid)
node explore "$TX" >"$WORK/mp"
head -1 "$WORK/mp" | grep -q '"mempool":true' || fail "a waiting transaction: $(head -1 "$WORK/mp")"
node generate 1 "$MINE" >/dev/null
node explore "$TX" >"$WORK/tx"
[ "$(head -1 "$WORK/tx" | field match)" = "$TX" ] && [ "$(head -1 "$WORK/tx" | field height)" = 182 ] ||
  fail "the transaction's block: $(head -1 "$WORK/tx")"
grep -q "\"txid\":\"$TX\"" "$WORK/tx" || fail "the block does not list the transaction"
grep "\"txid\":\"$TX\"" "$WORK/tx" | grep -q '"amount":"3.00000000"' || fail "the 3 RUPX output is missing"

# 4. Honest errors: past the tip, not a number, unknown hash.
{ node explore 999 || true; } | grep -q '"error":"RANGE"' || fail "a height past the tip must say RANGE"
{ node explore 12x || true; } | grep -q '"error":"RANGE"' || fail "a bad height must say RANGE"
{ node explore "$(printf "%064d" 0)" || true; } | grep -q '"error"' || fail "an unknown hash must fail"
echo "explore OK: newest blocks, block by height and hash, transaction in mempool and block, errors"
