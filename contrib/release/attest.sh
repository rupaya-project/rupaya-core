#!/usr/bin/env bash
# Attest a release you built yourself (T118):
#   contrib/release/attest.sh <release dir> <your rupx-sign secret key file> <your name in allowed_signers>
# Writes <release dir>/SHA256SUMS if it is missing (every file, sorted), otherwise checks that your
# build matches it exactly; then signs it to <release dir>/sigs/<name>.sig with rupx-sign (SLH-DSA).
set -euo pipefail
RUPX_SIGN="${RUPX_SIGN:-rupx-sign}"
DIR="${1:?release dir}"; KEY="${2:?rupx-sign secret key file}"; NAME="${3:?signer name}"
case "$NAME" in *[!A-Za-z0-9._-]*|"") echo "name may use letters, digits, . _ - only"; exit 2 ;; esac
cd "$DIR"
sums() { find . -type f ! -name SHA256SUMS ! -path './sigs/*' | LC_ALL=C sort | sed 's|^\./||' | while read -r f; do
  printf '%s  %s\n' "$(shasum -a 256 "$f" | cut -d' ' -f1)" "$f"; done; }
if [ -f SHA256SUMS ]; then
  sums | diff -u SHA256SUMS - || { echo "your build differs from SHA256SUMS: do not sign"; exit 1; }
else
  sums > SHA256SUMS
fi
mkdir -p sigs
"$RUPX_SIGN" sign "$KEY" SHA256SUMS "sigs/$NAME.sig"
echo "signed SHA256SUMS as $NAME: sigs/$NAME.sig"
