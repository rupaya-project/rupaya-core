#!/usr/bin/env bash
# T113: run on the single-board computer itself (a Raspberry Pi 4 with 4 GB is the SC-006 device).
#   tests/bench/pi_bench.sh [build dir]
# Builds if needed, measures this device (bench_device), and fails unless both hold:
#   SC-006  a worst-case full block validates in under 2 s, so the node keeps pace;
#   SC-011  initial sync of one year (262,800 blocks), every proof of work checked, under 24 h.
# The sync itself shows progress ("rupxd: headers N verified (x/s on T threads)") and resumes after
# an interruption: every header is saved as it is accepted.
set -euo pipefail
B="${1:-build}"
[ -x "$B/tests/bench_device" ] || { cmake -S "$(dirname "$0")/../.." -B "$B" -DCMAKE_BUILD_TYPE=Release && cmake --build "$B" -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)" --target bench_device; }
echo "device: $(uname -m), $(nproc 2>/dev/null || sysctl -n hw.ncpu) cores, $(free -h 2>/dev/null | awk '/Mem:/{print $2}' || echo '?') RAM"
OUT=$("$B/tests/bench_device")
echo "$OUT"
echo "$OUT" | grep -q '"sc006_pass":true' || { echo "FAIL SC-006: a full block takes 2 s or more"; exit 1; }
echo "$OUT" | grep -q '"sc011_pass":true' || { echo "FAIL SC-011: initial sync projected over 24 h"; exit 1; }
echo "PASS: keeps pace (SC-006) and syncs a year within a day (SC-011) on this device"
