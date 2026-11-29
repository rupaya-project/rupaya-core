# Shared helpers for integration tests. Source after setting BIN.
WORK="$(mktemp -d "${TMPDIR:-/tmp}/rupx_it.XXXXXX")"
export RUPX_WALLET_PASSPHRASE="integration-test-passphrase"
cleanup() { [ -n "${NODE:-}" ] && kill "$NODE" 2>/dev/null; wait 2>/dev/null || true; rm -rf "$WORK"; }
trap cleanup EXIT
start_node() {
  "$BIN/src/rupxd/rupxd" -regtest -datadir="$WORK/node" -nolisten ${NODE_ARGS:-} >"$WORK/node.log" 2>&1 & NODE=$!
  for _ in $(seq 1 200); do node getinfo >/dev/null 2>&1 && return 0; sleep 0.1; done
  echo "node did not start"; cat "$WORK/node.log"; exit 1
}
node() { "$BIN/src/rupx-cli/rupx-cli" -regtest -datadir="$WORK/node" "$@"; }
# wallet <name> <command...>: each wallet has its own directory but uses the one node.
wallet() { local n="$1"; shift; mkdir -p "$WORK/$n"; "$BIN/src/rupx-cli/rupx-cli" -regtest -datadir="$WORK/$n" -rpc="$WORK/node/rpc.sock" "$@"; }
field() { sed -n "s/.*\"$1\":\"\{0,1\}\([^\",}]*\).*/\1/p" | head -1; }
fail() { echo "FAIL: $*"; exit 1; }
