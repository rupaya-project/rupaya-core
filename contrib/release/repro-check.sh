#!/usr/bin/env bash
# Build one commit twice, from two different folders, and require identical binaries (T117,
# FR-031, SC-007). This catches anything that leaks the build machine's paths or the time into
# the output. Release builds proper use Guix (contrib/guix), which also pins the whole toolchain
# so builds on different machines match; this check needs only the local compiler.
#   contrib/release/repro-check.sh [commit, default HEAD | WORKTREE for uncommitted changes]
set -euo pipefail
REV="${1:-HEAD}"
SRC="$(cd "$(dirname "$0")/../.." && pwd)"
W="$(mktemp -d "${TMPDIR:-/tmp}/rupx_repro.XXXXXX")"
trap 'rm -rf "$W"' EXIT
export SOURCE_DATE_EPOCH="$(git -C "$SRC" log -1 --format=%ct)"
for side in a long/path/b; do
  mkdir -p "$W/$side/src"
  if [ "$REV" = WORKTREE ]; then (cd "$SRC" && git ls-files -z | tar --null -T - -cf -) | tar -x -C "$W/$side/src"
  else git -C "$SRC" archive "$REV" | tar -x -C "$W/$side/src"; fi
  # Vendored sources are tracked too; nothing is fetched during the build.
  cmake -S "$W/$side/src" -B "$W/$side/build" -DCMAKE_BUILD_TYPE=Release >"$W/$side.log" 2>&1
  cmake --build "$W/$side/build" -j"$(getconf _NPROCESSORS_ONLN)" --target rupxd rupx-cli >>"$W/$side.log" 2>&1 \
    || { tail -20 "$W/$side.log"; exit 1; }
done
rc=0
for bin in src/rupxd/rupxd src/rupx-cli/rupx-cli; do
  a=$(shasum -a 256 "$W/a/build/$bin" | cut -d' ' -f1); b=$(shasum -a 256 "$W/long/path/b/build/$bin" | cut -d' ' -f1)
  if [ "$a" = "$b" ]; then echo "same  $a  $(basename "$bin")"; else echo "DIFF  $a / $b  $(basename "$bin")"; rc=1; fi
done
[ "$rc" = 0 ] && echo "reproducible: identical binaries from two build folders ($REV)"
exit "$rc"
