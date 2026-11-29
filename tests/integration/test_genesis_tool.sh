#!/usr/bin/env bash
# T074: make_genesis commits to the headline, has zero spendable outputs, and --verify catches
# a wrong headline. Usage: test_genesis_tool.sh <build dir>
set -euo pipefail
T="$1/contrib/genesis/make_genesis"
H="The Daily Example, 1 March 2027: an example headline"
OUT=$("$T" --headline "$H" --time 1803945600)
BLOCK=$(echo "$OUT" | sed -n 's/.*"block":"\([0-9a-f]*\)".*/\1/p')
[ "$(echo "$OUT" | sed -n 's/.*"headline_sha256":"\([0-9a-f]*\)".*/\1/p')" = "$(printf '%s' "$H" | shasum -a 256 | cut -d' ' -f1)" ] \
  || { echo "headline hash does not match an independent sha256"; exit 1; }
"$T" --verify "$BLOCK" --headline "$H" | grep -q '"valid":true,.*"spendable_outputs":0' || { echo "verify failed"; exit 1; }
if "$T" --verify "$BLOCK" --headline "A different headline" >/dev/null; then echo "wrong headline accepted"; exit 1; fi
echo "genesis tool OK: commits to the headline (checked with shasum), zero spendable outputs, verify rejects other headlines"
