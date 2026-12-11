#!/usr/bin/env bash
# T118 / FR-031: a release is trusted only when at least 3 independent signers attest the same
# SHA256SUMS and every file matches it. Usage: test_release_sigs.sh <build dir>
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/rupx_rel.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
fail() { echo "FAIL: $*"; exit 1; }
ATTEST="$ROOT/contrib/release/attest.sh"; VERIFY="$ROOT/contrib/release/verify-sigs.sh"

# Four signers; dave's key is not listed; "eve" is listed with alice's key under a second name.
SIGN="$(cd "${1:-$ROOT/build}" && pwd)/contrib/release/rupx-sign"; export RUPX_SIGN="$SIGN"
[ -x "$SIGN" ] || fail "$SIGN is not built"
for n in alice bob carol dave; do "$SIGN" keygen "$WORK/$n" > "$WORK/$n.pub"; done
for n in alice bob carol; do echo "$n $(cat "$WORK/$n.pub")"; done > "$WORK/allowed"
echo "eve $(cat "$WORK/alice.pub")" >> "$WORK/allowed"

release() { rm -rf "$WORK/rel"; mkdir -p "$WORK/rel/bin"; printf 'rupxd binary' > "$WORK/rel/bin/rupxd"
  printf 'rupx-cli binary' > "$WORK/rel/bin/rupx-cli"; cp "$ROOT/SPEC.md" "$WORK/rel/SPEC.md"; }
verify() { "$VERIFY" "$WORK/rel" "$WORK/allowed" "${1:-3}"; }

release
"$ATTEST" "$WORK/rel" "$WORK/alice" alice >/dev/null
"$ATTEST" "$WORK/rel" "$WORK/bob" bob >/dev/null
if verify >"$WORK/out"; then cat "$WORK/out"; fail "two signers must not be enough"; fi
grep -q "2 independent signer" "$WORK/out" || fail "expected a count of 2: $(cat "$WORK/out")"
"$ATTEST" "$WORK/rel" "$WORK/carol" carol >/dev/null
verify | tee "$WORK/out" | grep -q "OK: 3 files match, 3 independent signers" || { cat "$WORK/out"; fail "three honest signers"; }

# The same key under a second name counts once; an unlisted key does not count at all.
"$ATTEST" "$WORK/rel" "$WORK/alice" eve >/dev/null
"$ATTEST" "$WORK/rel" "$WORK/dave" dave >/dev/null
verify 4 >"$WORK/out" && fail "eve (alice's key) and dave (unlisted) must not make 4"
grep -q "eve: same key as another signer" "$WORK/out" || fail "duplicate key not detected"
grep -q "dave: not in allowed_signers" "$WORK/out" || fail "unlisted signer not reported"

# A forged signature file (another key's signature renamed) is BAD, not counted.
cp "$WORK/rel/sigs/dave.sig" "$WORK/rel/sigs/carol.sig"
verify >"$WORK/out" && fail "a forged signature must not count"
grep -q "carol: BAD signature" "$WORK/out" || fail "forged signature not reported"

# A signer whose build differs refuses to sign.
release
"$ATTEST" "$WORK/rel" "$WORK/alice" alice >/dev/null
printf 'different build' > "$WORK/rel/bin/rupxd"
"$ATTEST" "$WORK/rel" "$WORK/bob" bob >/dev/null 2>&1 && fail "attest must refuse a different build"

# A tampered binary or an extra file fails verification even with enough signatures.
release
for n in alice bob carol; do "$ATTEST" "$WORK/rel" "$WORK/$n" "$n" >/dev/null; done
verify >/dev/null || fail "clean release should verify"
printf 'tampered' > "$WORK/rel/bin/rupx-cli"
verify >"$WORK/out" && fail "a tampered binary must fail"
grep -q "bin/rupx-cli does not match" "$WORK/out" || fail "tampering not named: $(cat "$WORK/out")"
printf 'rupx-cli binary' > "$WORK/rel/bin/rupx-cli"; printf 'x' > "$WORK/rel/bin/extra"
verify >"$WORK/out" && fail "an unlisted file must fail"
grep -q "not in SHA256SUMS: bin/extra" "$WORK/out" || fail "extra file not named"
echo "release signatures OK: 3 independent signers required; duplicates, unlisted keys, forgeries, tampering refused"
