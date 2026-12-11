#!/usr/bin/env bash
# T129: run every specs/001-rupx-protocol-v1/quickstart.md scenario that this machine can run and
# print a Markdown results table (for docs/validation-report.md). Scenarios needing tools or
# hardware that are not here are reported as SKIP with the reason, never as PASS.
#   tests/integration/run_quickstart.sh [build dir, default build]   (run from the repo root)
# QEMU and cross-compilers are found on PATH or in QEMU_DIR / ESP_QEMU_DIR (see tests/mcu/run_qemu.sh).
set -uo pipefail
B="${1:-build}"
LOG="${B}/quickstart-logs"
mkdir -p "$LOG"
ROWS=()

run() { # run <scenario> <label> <command...>: PASS on exit 0
  local sc="$1" label="$2"; shift 2
  local f="$LOG/$(echo "$sc-$label" | tr -c 'A-Za-z0-9_\n-' _).log" t0=$SECONDS st
  if "$@" >"$f" 2>&1; then st=PASS; else st="FAIL (exit $?)"; fi
  ROWS+=("| $sc | $label | $st | $((SECONDS - t0)) s | \`$(tail -n 1 "$f" | cut -c1-90 | tr -d '|`')\` |")
  echo "$sc $label: $st" >&2
}
skip() { ROWS+=("| $1 | $2 | SKIP | — | $3 |"); echo "$1 $2: SKIP" >&2; }

run 0 "ctest (all suites)" ctest --test-dir "$B" -j6
run 1 "supply_cap" "$B/tests/supply_cap"
run 2 "test_payment.sh" tests/integration/test_payment.sh "$B"
run 2 "test_savings.sh" tests/integration/test_savings.sh "$B"
run 2 "test_savings_cap.sh" tests/integration/test_savings_cap.sh "$B"
skip 2 "SC-005 first-time users" "needs ≥ 5 people (T130)"
run 3 "test_offline.sh" tests/integration/test_offline.sh "$B"
run 3 "test_qr / test_sms_codec" sh -c "'$B/tests/test_qr' && '$B/tests/test_sms_codec'"
run 4 "sim_partition_doublespend" "$B/tests/sim/sim_partition_doublespend"
run 4 "test_doublespend.sh" tests/integration/test_doublespend.sh "$B"
run 5 "test_templates" "$B/tests/test_templates"
run 5 "test_arrangements.sh" tests/integration/test_arrangements.sh "$B"
for p in mcu mcu-m0 mcu-rv32 mcu-esp32 mcu-esp32s3; do
  d="build-$p"; [ "$p" = mcu ] && d=build-mcu
  case "$p" in mcu-rv32) img=rupx-mcu-virt.elf ;; mcu-esp32) img=rupx-mcu-esp32.elf ;;
               mcu-esp32s3) img=rupx-mcu-esp32s3.elf ;; *) img=rupx-mcu-stm32f405.elf ;; esac
  if cmake --preset "$p" >"$LOG/6-$p-configure.log" 2>&1 && cmake --build --preset "$p" >"$LOG/6-$p-build.log" 2>&1; then
    run 6 "$p in QEMU" tests/mcu/run_qemu.sh "$d/tests/mcu/$img" 600
  else
    skip 6 "$p" "toolchain not available here (see $LOG/6-$p-*.log)"
  fi
done
run 6 "test_light.sh" tests/integration/test_light.sh "$B"
run 6 "bench_device (this machine)" "$B/tests/bench_device"
skip 6 "pi_bench.sh" "runs on a Raspberry Pi itself"
run 7 "hashrate_drop_90" "$B/tests/hashrate_drop_90"
skip 8 "guix-build" "needs GNU Guix on Linux (T131: an outside party)"
run 8 "repro-check.sh WORKTREE" contrib/release/repro-check.sh WORKTREE
run 8 "test_release_sigs.sh" tests/integration/test_release_sigs.sh "$B"
run 8 "validate_tx.py" python3 -I tests/vectors/py/validate_tx.py tests/vectors
run 8 "test_distribution.sh" tests/integration/test_distribution.sh "$B"

echo "| § | Scenario | Result | Time | Last line of output |"
echo "|---|---|---|---|---|"
printf '%s\n' "${ROWS[@]}"
printf '%s\n' "${ROWS[@]}" | grep -q "| FAIL" && exit 1 || exit 0
