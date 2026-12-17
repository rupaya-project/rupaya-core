#!/usr/bin/env bash
# Verify a release before trusting it (FR-031, T118):
#   contrib/release/verify-sigs.sh <release dir> [allowed_signers] [minimum signers, default 3]
# Passes only if every file matches SHA256SUMS, no file is missing from it, and at least the
# minimum number of signers in allowed_signers, with distinct keys, signed that same SHA256SUMS.
set -euo pipefail
DIR="${1:?release dir}"
ALLOWED="$(cd "$(dirname "${2:-$(dirname "$0")/allowed_signers}")" && pwd)/$(basename "${2:-allowed_signers}")"
MIN="${3:-3}"
RUPX_SIGN="${RUPX_SIGN:-rupx-sign}"
command -v "$RUPX_SIGN" >/dev/null || { echo "FAIL: rupx-sign not found; build it from contrib/release (see docs)"; exit 1; }
cd "$DIR"
[ -f SHA256SUMS ] || { echo "FAIL: no SHA256SUMS"; exit 1; }
while read -r hash file; do
  [ -f "$file" ] || { echo "FAIL: missing $file"; exit 1; }
  [ "$(shasum -a 256 "$file" | cut -d' ' -f1)" = "$hash" ] || { echo "FAIL: $file does not match SHA256SUMS"; exit 1; }
done < SHA256SUMS
extra=$(find . -type f ! -name SHA256SUMS ! -path './sigs/*' | sed 's|^\./||' | while read -r f; do
  cut -c67- SHA256SUMS | grep -Fqx -- "$f" || echo "$f"; done) # exact name after "<64 hex>  ", not a regex
[ -z "$extra" ] || { echo "FAIL: files not in SHA256SUMS: $extra"; exit 1; }
good=0; seen_keys=""
for sig in sigs/*.sig; do
  [ -e "$sig" ] || continue
  name=$(basename "$sig" .sig)
  key=$(awk -v n="$name" '!/^#/ && $1 == n { print tolower($2) }' "$ALLOWED" | head -1)
  if [ -z "$key" ]; then echo "  $name: not in allowed_signers, ignored"; continue; fi
  if "$RUPX_SIGN" verify "$key" SHA256SUMS "$sig" >/dev/null 2>&1; then
    case " $seen_keys " in *" $key "*) echo "  $name: same key as another signer, counted once"; continue ;; esac
    seen_keys="$seen_keys $key"; good=$((good + 1)); echo "  $name: good signature"
  else
    echo "  $name: BAD signature"
  fi
done
[ "$good" -ge "$MIN" ] || { echo "FAIL: $good independent signer(s), need $MIN"; exit 1; }
echo "OK: $(wc -l < SHA256SUMS | tr -d ' ') files match, $good independent signers"
