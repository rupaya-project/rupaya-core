#!/usr/bin/env bash
# T086 / US3 acceptance 3: two daemons connect and sync with no -connect and no seeds, over each
# censorship-resistant transport available here. LAN multicast always runs; Tor runs only with
# RUPX_IT_NETWORK=1 and a `tor` binary (it needs the internet to publish an onion service), and is
# reported as skipped otherwise. I2P SAM and obfs4 are covered by mock servers in test_proxy.
# Exits 77 (skipped) only if no transport could be exercised at all. Usage: test_transports.sh <build dir>
set -euo pipefail
BIN="$1"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/rupx_tr.XXXXXX")"
PAYOUT=$(printf '11%.0s' {1..32})
PIDS=()
cleanup() { for p in "${PIDS[@]:-}"; do kill "$p" 2>/dev/null || true; done; wait 2>/dev/null || true; rm -rf "$WORK"; }
trap cleanup EXIT
cli() { local d="$1"; shift; "$BIN/src/rupx-cli/rupx-cli" -regtest -datadir="$d" "$@"; }
wait_for() { local n="$2"; for _ in $(seq 1 "$n"); do eval "$1" >/dev/null 2>&1 && return 0; sleep 0.1; done; echo "timeout: $1"; return 1; }
daemon() {
  local name="$1"; shift
  "$BIN/src/rupxd/rupxd" -regtest -datadir="$WORK/$name" "$@" >"$WORK/$name.log" 2>&1 & PIDS+=($!)
  wait_for "cli '$WORK/$name' getinfo" 600 || { echo "--- $name.log"; cat "$WORK/$name.log"; exit 1; }
}
ran=0

# LAN: both nodes have plain TCP switched off; they can only find each other by multicast beacon.
# shortcut: GitHub's macOS VMs open the socket but never deliver multicast; CI sets this there.
if [ -n "${RUPX_TEST_NO_MULTICAST:-}" ]; then
  echo "lan skipped: RUPX_TEST_NO_MULTICAST is set"
else
  daemon lan_a -nolisten -lan
  cli "$WORK/lan_a" generate 7 "$PAYOUT" >/dev/null
  daemon lan_b -nolisten -lan
  if wait_for "cli '$WORK/lan_b' getinfo | grep -q '\"height\":7'" 250; then  # beacons every 10 s
    cli "$WORK/lan_a" generate 2 "$PAYOUT" >/dev/null
    wait_for "cli '$WORK/lan_b' getinfo | grep -q '\"height\":9'" 100 || { cat "$WORK"/lan_*.log; exit 1; }
    echo "lan OK: found by multicast, synced 9 blocks"
    ran=1
  elif grep -q "cannot open the listen transport" "$WORK"/lan_*.log; then
    echo "lan skipped: no multicast on this host"
  else
    cat "$WORK"/lan_*.log; echo "FAIL: lan nodes never synced"; exit 1
  fi
fi

# Tor: node B is an onion service; node A reaches it only through Tor's SOCKS port.
if [ "${RUPX_IT_NETWORK:-0}" = 1 ] && command -v tor >/dev/null; then
  PORT=$(( 30000 + RANDOM % 20000 )); SOCKS=$(( PORT + 1 ))
  mkdir -p "$WORK/tor/hs" && chmod 700 "$WORK/tor/hs"
  tor --SocksPort "127.0.0.1:$SOCKS" --DataDirectory "$WORK/tor/data" --HiddenServiceDir "$WORK/tor/hs" \
      --HiddenServicePort "7865 127.0.0.1:$PORT" >"$WORK/tor.log" 2>&1 & PIDS+=($!)
  wait_for "[ -s '$WORK/tor/hs/hostname' ] && grep -q 'Bootstrapped 100' '$WORK/tor.log'" 1800
  ONION="$(cat "$WORK/tor/hs/hostname"):7865"
  daemon tor_b -listen=127.0.0.1:$PORT
  cli "$WORK/tor_b" generate 4 "$PAYOUT" >/dev/null
  daemon tor_a -nolisten -proxy=127.0.0.1:$SOCKS -connect="$ONION"
  wait_for "cli '$WORK/tor_a' getinfo | grep -q '\"height\":4'" 1800 || { cat "$WORK"/tor_*.log; exit 1; }
  echo "tor OK: synced 4 blocks via $ONION"
  ran=1
else
  echo "tor skipped: set RUPX_IT_NETWORK=1 and install tor to run it"
fi

[ "$ran" = 1 ] || exit 77
