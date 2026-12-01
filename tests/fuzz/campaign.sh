#!/usr/bin/env bash
# T126 / SC-009: long coverage-guided campaigns with libFuzzer + ASan + UBSan (UB aborts), one
# harness at a time on all workers, and a results table for docs/fuzzing.md.
#   tests/fuzz/campaign.sh [runs per harness, default 1000000000] [workers, default 10] [harness...]
# Needs a clang with libFuzzer: CC/CXX, or Homebrew's /usr/local/opt/llvm (Apple clang has none).
set -euo pipefail
RUNS="${1:-1000000000}"; W="${2:-10}"; shift $(( $# > 2 ? 2 : $# ))
if [ $# -gt 0 ]; then HARNESSES=("$@"); else
  HARNESSES=(fuzz_tx fuzz_block fuzz_script fuzz_envelope fuzz_auxpow fuzz_pst fuzz_address); fi
LLVM="${LLVM:-/usr/local/opt/llvm}"
CC="${CC:-$LLVM/bin/clang}"; CXX="${CXX:-$LLVM/bin/clang++}"
cmake --preset fuzz -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" >/dev/null
cmake --build build-fuzz -j"$W" --target "${HARNESSES[@]}" >/dev/null  # unit tests do not link under -fsanitize=fuzzer
ROOT="$PWD"; OUT="$ROOT/build-fuzz/campaign"
echo "| Harness | Inputs run | Corpus | Coverage (features) | Time | Crashes |"
echo "|---|---|---|---|---|---|"
for h in "${HARNESSES[@]}"; do
  d="$OUT/$h"; rm -rf "$d"; mkdir -p "$d/corpus"
  cp "$ROOT/tests/fuzz/corpus/$h/"* "$d/corpus/" 2>/dev/null || true
  t0=$SECONDS
  (cd "$d" && "$ROOT/build-fuzz/tests/fuzz/$h" -jobs="$W" -workers="$W" -runs=$((RUNS / W)) \
      -print_final_stats=1 corpus >/dev/null 2>&1) || true
  runs=$(cat "$d"/fuzz-*.log | sed -n 's/^Done \([0-9]*\) runs.*/\1/p' | awk '{s+=$1} END {print s+0}')
  ft=$(cat "$d"/fuzz-*.log | sed -n 's/.* ft: \([0-9]*\).*/\1/p' | sort -n | tail -1)
  crashes=$(ls "$d" | grep -cE '^(crash|leak|timeout|oom)-' || true)
  echo "| \`$h\` | $runs | $(ls "$d/corpus" | wc -l | tr -d ' ') | ${ft:-?} | $(( (SECONDS - t0) / 60 )) min | $crashes |"
  [ "$crashes" = 0 ] || ls "$d" | grep -E '^(crash|leak|timeout|oom)-' >&2
done
