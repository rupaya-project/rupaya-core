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
# File names are matched exactly, not as patterns: an unlisted a.b must fail when SHA256SUMS lists axb.
release; printf 'x' > "$WORK/rel/axb"
for n in alice bob carol; do "$ATTEST" "$WORK/rel" "$WORK/$n" "$n" >/dev/null; done
printf 'y' > "$WORK/rel/a.b"
verify >"$WORK/out" && fail "an unlisted a.b must fail when axb is listed"
grep -q "not in SHA256SUMS: a.b" "$WORK/out" || fail "a.b not named: $(cat "$WORK/out")"
# A missing rupx-sign is reported as such, not as bad signatures.
rm "$WORK/rel/a.b"
RUPX_SIGN="$WORK/no-such-rupx-sign" verify >"$WORK/out" && fail "verify without rupx-sign must fail"
grep -q "rupx-sign not found" "$WORK/out" || fail "missing rupx-sign not named: $(cat "$WORK/out")"
# The same key listed twice, once in upper case, signed once: still one signer.
release
"$ATTEST" "$WORK/rel" "$WORK/alice" alice >/dev/null
{ cat "$WORK/allowed" | grep -v '^eve '; echo "eve $(tr a-f A-F < "$WORK/alice.pub")"; } > "$WORK/allowed_case"
cp "$WORK/rel/sigs/alice.sig" "$WORK/rel/sigs/eve.sig"
"$VERIFY" "$WORK/rel" "$WORK/allowed_case" 2 >"$WORK/out" && fail "an upper-case copy of a key must not make 2 signers"
grep -q "eve: same key as another signer" "$WORK/out" || fail "case-variant duplicate not detected: $(cat "$WORK/out")"

# A SHA256SUMS changed after signing, a signature file with trailing junk, and keygen over an existing file.
release
for n in alice bob carol; do "$ATTEST" "$WORK/rel" "$WORK/$n" "$n" >/dev/null; done
cp "$WORK/rel/SHA256SUMS" "$WORK/sums.orig"
# A new file with its correct hash line keeps every file check green, so only the signatures can catch this.
printf 'late addition' > "$WORK/rel/bin/late"
printf '%s  %s\n' "$(shasum -a 256 "$WORK/rel/bin/late" | cut -d' ' -f1)" bin/late >> "$WORK/rel/SHA256SUMS"
verify >"$WORK/out" && fail "a SHA256SUMS changed after signing must fail"
grep -q "alice: BAD signature" "$WORK/out" || fail "signature check did not catch the changed SHA256SUMS: $(cat "$WORK/out")"
rm "$WORK/rel/bin/late"
cp "$WORK/sums.orig" "$WORK/rel/SHA256SUMS"
verify >/dev/null || fail "restored SHA256SUMS should verify"
echo junk >> "$WORK/rel/sigs/carol.sig"
[ "$("$SIGN" verify "$(cat "$WORK/carol.pub")" "$WORK/rel/SHA256SUMS" "$WORK/rel/sigs/carol.sig")" = BAD ] || fail "trailing junk in a signature file must be BAD"
cp "$WORK/alice" "$WORK/alice.before"
"$SIGN" keygen "$WORK/alice" >/dev/null 2>&1 && fail "keygen must refuse to overwrite"
cmp -s "$WORK/alice" "$WORK/alice.before" || fail "keygen changed an existing key file"
echo "release signatures OK: 3 independent signers required; duplicates, unlisted keys, forgeries, tampering refused"
