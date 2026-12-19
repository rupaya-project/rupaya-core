#!/usr/bin/env bash
# The desktop wallet's watch-only savings (docs/desktop-wallet.md): a wallet made from the phone's
# pairing code sees the savings coins and hands out savings addresses, holds no secret, and refuses
# everything that signs. Usage: test_watch.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
start_node

wallet phone wallet create >/dev/null
MINE=$(wallet phone wallet mineaddress | field mining_key)
node generate 185 "$MINE" >/dev/null
wallet phone wallet tosavings 30 >/dev/null
node generate 1 "$MINE" >/dev/null

# 1. Pairing: the phone prints its savings public keys; the desktop makes a watch-only wallet.
wallet phone wallet savingskeys >"$WORK/pair" || fail "savingskeys: $(cat "$WORK/pair")"
CODE=$(field pairing <"$WORK/pair")
case "$CODE" in rupxwatch1:regtest:*) ;; *) fail "pairing code: $CODE" ;; esac
wallet desk wallet watch "$CODE" >"$WORK/out" || fail "watch: $(cat "$WORK/out")"
grep -q '"watch_only":true' "$WORK/out" || fail "watch output: $(cat "$WORK/out")"
if wallet desk wallet watch "$CODE" >/dev/null 2>&1; then fail "a second watch must not overwrite the wallet"; fi
if wallet bad wallet watch "rupxwatch1:testnet:0:$(printf '%064d' 0)" >/dev/null 2>&1; then fail "another network's code must be refused"; fi

# 2. Postcondition: after the same blocks, the same savings, to the paisa.
P=$(wallet phone wallet savings | field savings); D=$(wallet desk wallet savings | field savings)
[ "$P" = "$D" ] && [ "$D" != "0.00000000" ] || fail "desktop savings $D, phone savings $P"
wallet desk wallet history | grep -q '"direction":"in"' || fail "the savings payment is missing from the desktop history"

# 3. Liveness: a payment to a savings address the desktop handed out shows up after one sync.
ADDR=$(wallet desk wallet savingsaddress | field address)
wallet phone send "$ADDR" 5 >/dev/null
node generate 1 "$MINE" >/dev/null
D2=$(wallet desk wallet savings | field savings); P2=$(wallet phone wallet savings | field savings)
[ "$D2" = "$P2" ] || fail "after paying the desktop's address: desktop $D2, phone $P2"
awk -v a="$D" -v b="$D2" 'BEGIN { exit !(b - a > 4.99 && b - a < 5.01) }' || fail "desktop savings went $D -> $D2, expected +5"

# 4. Invariant: everything that signs or shows a pocket key refuses, and says why.
for c in "wallet address" "wallet keyaddress" "wallet tosavings 1" "send $ADDR 1" "send $ADDR 1 --from savings" "arrange list"; do
  # shellcheck disable=SC2086
  if wallet desk $c >"$WORK/out" 2>&1; then fail "watch-only must refuse: $c"; fi
  grep -q '"error":"WATCH_ONLY"' "$WORK/out" || fail "$c: $(cat "$WORK/out")"
done

# 5. Honest limit: no savings address past the imported keys (the phone must pair again).
CODE3=$(wallet phone wallet savingskeys 3 | field pairing)
wallet desk3 wallet watch "$CODE3" >/dev/null
NEXT=$(wallet desk3 wallet savings >/dev/null; for i in 1 2 3 4; do wallet desk3 wallet savingsaddress >"$WORK/out" 2>&1 || break; done; echo "$i")
grep -q "pair again" "$WORK/out" || fail "past its 3 keys the desktop must refuse and say to pair again: $(cat "$WORK/out")"
[ "$NEXT" -le 3 ] || fail "the desktop handed out more savings addresses than it has keys"

# 6. Mining for the phone: the pairing code carries the phone's mining public key, so blocks the
# desktop mines pay the phone, which alone can spend them. A code without it (older rupx-cli) cannot mine.
DMINE=$(wallet desk wallet mineaddress | field mining_key)
[ "$DMINE" = "$MINE" ] || fail "desktop mining key $DMINE, phone's $MINE"
B1=$(wallet phone wallet balance | field balance)
node generate 1 "$DMINE" >/dev/null
B2=$(wallet phone wallet balance | field balance)
awk -v a="$B1" -v b="$B2" 'BEGIN { exit !(b > a) }' || fail "a block mined to the desktop's key did not reach the phone: $B1 -> $B2"
wallet desk4 wallet watch "${CODE3%:*}" >/dev/null || fail "a code without a mining key must still pair"
if wallet desk4 wallet mineaddress >"$WORK/out" 2>&1; then fail "without a mining key the desktop must not mine"; fi
grep -q '"error":"WATCH_ONLY"' "$WORK/out" || fail "mineaddress without a key: $(cat "$WORK/out")"

# 7. The file holds no secret: test_walletdb (test_watch_holds_no_secret) saves a watch-only
# wallet made from a real one and loads it back; the loader refuses a watch file with a non-zero seed.
echo "watch OK: pairing, same savings, payment seen, signing refused, key limit, mining pays the phone"
