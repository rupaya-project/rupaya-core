#!/usr/bin/env bash
# Prepare a release (or SPEC.md, or a chain bundle) for distribution that survives the website
# being taken down (T119, FR-032). Run by a release signer after verify-sigs.sh passes.
#   contrib/distribution/publish.sh <release dir> [out dir]
# Writes <out>/<name>.torrent and <out>/PUBLISHED.txt (magnet link, IPFS CID if `ipfs` is
# installed, the SHA256SUMS hash). Nothing is uploaded: seeding the torrent, pinning the CID and
# copying to an onion mirror (onion-mirror.md) are separate, deliberate steps.
set -euo pipefail
SRC="${1:?release dir or file}"; OUT="${2:-$(dirname "$SRC")}"
HERE="$(cd "$(dirname "$0")" && pwd)"
NAME="$(basename "$SRC")"
mkdir -p "$OUT"
MAGNET=$(python3 -I "$HERE/make_torrent.py" make "$SRC" "$OUT/$NAME.torrent")
python3 -I "$HERE/make_torrent.py" verify "$OUT/$NAME.torrent" "$SRC" >/dev/null
{
  echo "name:      $NAME"
  echo "magnet:    $MAGNET"
  if [ -f "$SRC/SHA256SUMS" ]; then echo "SHA256SUMS sha256: $(shasum -a 256 "$SRC/SHA256SUMS" | cut -d' ' -f1)"; fi
  if command -v ipfs >/dev/null; then
    echo "ipfs cid:  $(ipfs add -r -Q --cid-version=1 --only-hash "$SRC")  (only hashed; run 'ipfs add -r --cid-version=1' to pin)"
  else
    echo "ipfs cid:  (install IPFS / kubo to compute it)"
  fi
} > "$OUT/PUBLISHED.txt"
cat "$OUT/PUBLISHED.txt"
