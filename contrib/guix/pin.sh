#!/usr/bin/env bash
# Pin the Guix used for releases (run once per release cycle by the release manager, on Linux):
#   contrib/guix/pin.sh     -> writes contrib/guix/channels.scm from your current `guix describe`
# Commit channels.scm; every signer then builds with exactly that Guix (guix time-machine).
set -euo pipefail
command -v guix >/dev/null || { echo "needs GNU Guix (Linux): https://guix.gnu.org"; exit 1; }
guix describe -f channels > "$(dirname "$0")/channels.scm"
echo "pinned: $(grep -o 'commit "[0-9a-f]*"' "$(dirname "$0")/channels.scm" | head -1)"
