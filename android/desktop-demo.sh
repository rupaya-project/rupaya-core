#!/usr/bin/env bash
# The desktop wallet on a regtest chain on this computer (docs/desktop-wallet.md).
#   android/desktop-demo.sh              build, start the chain, put 30 RUPX into the "phone" wallet's
#                                        savings, print its pairing code, open the desktop wallet
#   android/desktop-demo.sh approve '<request>'   the phone's side: pay a spend request out of savings, mine a block
#   android/desktop-demo.sh pay <address> [RUPX]  someone pays the desktop's savings address, mine a block
#   android/desktop-demo.sh stop
# The "phone" is a rupx-cli wallet holding the 24 words (made here), so this runs
# without a phone. Data lives in $RUPX_DEMO_DIR (default ${TMPDIR:-/tmp}/rupx-desktop-demo); the desktop's
# own data in $RUPX_DEMO_DIR/desktop. The chain listens on 127.0.0.1:$RUPX_DEMO_PORT (default 27875, so it
# does not meet the phone demo on 27865). Needs a JDK 17 (JAVA_HOME) and the Android SDK (ANDROID_HOME) for Gradle.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DIR="${RUPX_DEMO_DIR:-${TMPDIR:-/tmp}/rupx-desktop-demo}"
PORT="${RUPX_DEMO_PORT:-27875}"
export RUPX_WALLET_PASSPHRASE="demo-host-wallet"
BIN="${RUPX_BUILD:-$ROOT/build}/src"
phone() { "$BIN/rupx-cli/rupx-cli" -regtest -datadir="$DIR/host" -rpc="$DIR/node/rpc.sock" "$@"; }
node() { "$BIN/rupx-cli/rupx-cli" -regtest -datadir="$DIR/node" "$@"; }
field() { sed -n "s/.*\"$1\":\"\{0,1\}\([^\",}]*\).*/\1/p" | head -1; }
mine() { node generate "${1:-1}" "$(phone wallet mineaddress | field mining_key)" >/dev/null; }

case "${1:-run}" in
  run)
    cmake --build "${RUPX_BUILD:-$ROOT/build}" --target rupxd rupx-cli -j8 >/dev/null
    cmake -S "$ROOT" -B "$ROOT/build-desktop" -DCMAKE_BUILD_TYPE=Release -DRUPX_DESKTOP_JNI=ON >/dev/null
    cmake --build "$ROOT/build-desktop" --target rupx -j8 >/dev/null
    mkdir -p "$DIR"
    if ! node getinfo >/dev/null 2>&1; then
      "$BIN/rupxd/rupxd" -regtest -datadir="$DIR/node" -listen=127.0.0.1:"$PORT" >>"$DIR/node.log" 2>&1 &
      for _ in $(seq 1 100); do node getinfo >/dev/null 2>&1 && break; sleep 0.1; done
      node getinfo >/dev/null 2>&1 || { echo "the chain did not start:"; tail -3 "$DIR/node.log"; exit 1; }
    fi
    [ -f "$DIR/host/wallet.dat" ] || phone wallet create >/dev/null
    H=$(node getinfo | field height)
    if [ "${H:-0}" -lt 185 ]; then echo "mining $((185 - H)) blocks..."; mine $((185 - H)); fi
    S=$(phone wallet savings | field savings)
    if [ "${S%%.*}" -lt 30 ]; then phone wallet tosavings 30 >/dev/null; mine 1; fi
    echo "phone savings: $(phone wallet savings | field savings) RUPX"
    echo "pairing code (paste into the desktop wallet):"
    phone wallet savingskeys | field pairing | tee "$DIR/pairing.txt"
    cd "$ROOT/android"
    exec gradle :desktop:run --console=plain -q --args="--datadir=$DIR/desktop --network=regtest --connect=127.0.0.1:$PORT"
    ;;
  approve)
    R="${2:?usage: $0 approve '<rupx:...&from=savings>'}"
    ADDR=$(printf '%s' "$R" | sed -n 's/^rupx:\([a-z0-9]*\)?amount=\([0-9.]*\)&from=savings$/\1/p')
    AMT=$(printf '%s' "$R" | sed -n 's/^rupx:\([a-z0-9]*\)?amount=\([0-9.]*\)&from=savings$/\2/p')
    [ -n "$ADDR" ] && [ -n "$AMT" ] || { echo "not a savings spend request: $R"; exit 2; }
    echo "the phone shows: pay $AMT RUPX to $ADDR from savings"
    phone send "$ADDR" "$AMT" --from savings
    mine 1
    ;;
  pay) phone send "${2:?usage: $0 pay <address> [RUPX]}" "${3:-12}"; mine 1 ;;
  mine) mine "${2:-1}"; echo "height $(node getinfo | field height)" ;;
  stop) node stop >/dev/null 2>&1 || true; echo "stopped" ;;
  *) sed -n '2,11p' "$0"; exit 2 ;;
esac
