#!/usr/bin/env bash
# A regtest network on this computer for the Android wallet to join (the emulator reaches it at
# 10.0.2.2:27865), with a funded wallet that pays the phone.
#   android/demo-regtest.sh start          start the node, fund a wallet (once), leave it running
#   android/demo-regtest.sh pay <address> [amount RUPX, default 12]   pay the phone, mine a block
#   android/demo-regtest.sh mine [n]       mine n blocks (default 1)
#   android/demo-regtest.sh stop
# Data lives in $RUPX_DEMO_DIR (default ${TMPDIR:-/tmp}/rupx-demo); nothing touches ~/.rupaya.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${RUPX_BUILD:-$ROOT/build}/src"
DIR="${RUPX_DEMO_DIR:-${TMPDIR:-/tmp}/rupx-demo}"
export RUPX_WALLET_PASSPHRASE="demo-host-wallet"
node() { "$BIN/rupx-cli/rupx-cli" -regtest -datadir="$DIR/node" "$@"; }
host() { "$BIN/rupx-cli/rupx-cli" -regtest -datadir="$DIR/host" -rpc="$DIR/node/rpc.sock" "$@"; }
field() { sed -n "s/.*\"$1\":\"\{0,1\}\([^\",}]*\).*/\1/p" | head -1; }
mine() { node generate "${1:-1}" "$(host wallet mineaddress | field mining_key)" >/dev/null; }

case "${1:-}" in
  start)
    [ -x "$BIN/rupxd/rupxd" ] || { echo "build first: cmake --preset default && cmake --build build"; exit 1; }
    mkdir -p "$DIR"
    if ! node getinfo >/dev/null 2>&1; then
      "$BIN/rupxd/rupxd" -regtest -datadir="$DIR/node" -listen=0.0.0.0:27865 >>"$DIR/node.log" 2>&1 &
      echo $! >"$DIR/node.pid"
      for _ in $(seq 1 100); do node getinfo >/dev/null 2>&1 && break; sleep 0.1; done
    fi
    [ -f "$DIR/host/wallet.dat" ] || host wallet create >/dev/null
    H=$(node getinfo | field height)
    if [ "${H:-0}" -lt 185 ]; then echo "mining $((185 - H)) blocks so the host wallet has coins to spend..."; mine $((185 - H)); fi
    echo "node up at 0.0.0.0:27865, height $(node getinfo | field height); host wallet holds $(host wallet balance | field spendable) RUPX spendable"
    ;;
  pay)
    [ -n "${2:-}" ] || { echo "usage: $0 pay <address> [amount]"; exit 2; }
    host send "$2" "${3:-12}"
    mine 1
    echo "paid ${3:-12} RUPX and mined a block"
    ;;
  mine) mine "${2:-1}"; echo "height $(node getinfo | field height)" ;;
  stop) node stop >/dev/null 2>&1 || true; echo "stopped" ;;
  *) sed -n '2,8p' "$0"; exit 2 ;;
esac
