#!/usr/bin/env bash
# contrib/basicswap/rupx_swap.py (the RUPX side of a BasicSwap module) against a real regtest node.
# Usage: test_swap_python.sh <build dir>
set -euo pipefail
BIN="$1"; . "$(dirname "$0")/common.sh"
command -v python3 >/dev/null || { echo "SKIP: no python3"; exit 77; }
start_node
wallet a wallet create >/dev/null
node generate 190 "$(wallet a wallet mineaddress | field mining_key)" >/dev/null
python3 -I "$(dirname "$0")/swap_python.py" "$BIN" "$WORK" "$(cd "$(dirname "$0")/../.." && pwd)"
