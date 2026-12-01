# Validation report

End-to-end runs of every scenario in
[quickstart.md](../specs/001-rupx-protocol-v1/quickstart.md) (task T129), and later the SC-005
first-time-user check (T130). Rerun everything with:

```bash
tests/integration/run_quickstart.sh build
```

## Run 1: 2026-12-01, commit 3c1bdcf (Phase 10)

Machine: macOS 15.6.1, Intel Core i7-9750H (6 cores, 12 threads), Apple clang. Device images
built with arm-none-eabi-gcc, riscv64-elf-gcc and Espressif's xtensa GCC, run in QEMU (and
Espressif's QEMU for ESP32 and ESP32-S3).

**Result: 21 passed, 0 failed, 3 skipped.** The full CTest suite (66 tests: unit, vectors,
simulations, integration, fuzz smoke runs and the doc checkers) passed inside step 0.

| § | Scenario | Result | Time | Last line of output |
|---|---|---|---|---|
| 0 | ctest (all suites) | PASS | 760 s | `Total Test time (real) = 759.56 sec` |
| 1 | supply_cap | PASS | 0 s | `600009 checks, 0 failures` |
| 2 | test_payment.sh | PASS | 113 s | `payment OK: 2 payments to one address, 2 distinct output keys, SEEN_BY_NETWORK -> CONFIRME` |
| 2 | SC-005 first-time users | SKIP | — | needs ≥ 5 people (T130) |
| 3 | test_offline.sh | PASS | 88 s | `offline OK: file, QR text and USB inbox payments confirmed` |
| 3 | test_qr / test_sms_codec | PASS | 0 s | `10 checks, 0 failures` |
| 4 | sim_partition_doublespend | PASS | 87 s | `partition scenario OK` |
| 4 | test_doublespend.sh | PASS | 105 s | `double spend OK: rejected by the node, offline copy FAILED, coins released` |
| 5 | test_templates | PASS | 0 s | `306 checks, 0 failures` |
| 5 | test_arrangements.sh | PASS | 469 s | `arrangements OK: joint 2-of-3, escrow, inheritance (early heirs refused, owner refresh, wa` |
| 6 | mcu in QEMU | PASS | 1 s | `ALL VECTORS PASS (271)` |
| 6 | mcu-m0 in QEMU | PASS | 8 s | `ALL VECTORS PASS (271)` |
| 6 | mcu-rv32 in QEMU | PASS | 1 s | `ALL VECTORS PASS (271)` |
| 6 | mcu-esp32 in QEMU | PASS | 3 s | `ALL VECTORS PASS (271)` |
| 6 | mcu-esp32s3 in QEMU | PASS | 2 s | `ALL VECTORS PASS (271)` |
| 6 | test_light.sh | PASS | 125 s | `light OK: headers-only sync, own payments proved (depth 3), unknown tx refused, relay, hea` |
| 6 | bench_device (this machine) | PASS | 36 s | `{"threads":12,"schnorr_verify_per_s":1245,"sha256d_mb_per_s":34.2,"randomx_light_per_s_1":` |
| 6 | pi_bench.sh | SKIP | — | runs on a Raspberry Pi itself |
| 7 | hashrate_drop_90 | PASS | 22 s | `SC-008 met: back within 20% of 120 s by block 100, and stays` |
| 8 | guix-build | SKIP | — | needs GNU Guix on Linux (T131: an outside party) |
| 8 | repro-check.sh WORKTREE | PASS | 173 s | `reproducible: identical binaries from two build folders (WORKTREE)` |
| 8 | test_release_sigs.sh | PASS | 6 s | `release signatures OK: 3 independent signers required; duplicates, unlisted keys, forgerie` |
| 8 | validate_tx.py | PASS | 31 s | `195/195 vectors agree` |
| 8 | test_distribution.sh | PASS | 45 s | `distribution OK: chain bundle export/import between unconnected nodes, torrent verifies, t` |

Times are wall-clock with the other scenarios and an LLVM install running alongside, so
`bench_device` figures from this run are not representative; use a quiet machine for SC-006
and SC-011 numbers.

### Skipped, and what closes them

| Scenario | Why skipped | Closed by |
|---|---|---|
| SC-005 first-time users | needs at least 5 people new to RUPX | T130 |
| `pi_bench.sh` | runs on a Raspberry Pi | a run on a Pi 4 / Pi Zero 2 W; the RP2040 core runs above in QEMU only |
| Guix build | needs GNU Guix on Linux | T131 (an outside party rebuilds and publishes matching hashes) |

Not covered by any scenario here: Bluetooth RFCOMM, the Android NDK build, real Tor / I2P /
obfs4 daemons (`test_transports.sh` ran LAN multicast only, as no `tor` is installed; I2P SAM and obfs4 are tested against mock servers in `test_proxy`), and real microcontroller boards.

### Found while validating, and fixed in 3c1bdcf

- Quickstart §2–§4 listed commands that never existed (`./build/rupxd`, `--offline`,
  `tests/sim --scenario=...`). They now match the real programs; the §2 and §3 commands were
  run by hand as written: `SEEN_BY_NETWORK`, then `SIGNED_OFFLINE` and import accepted, with
  a 180-byte payment.
- A data directory whose RPC socket path exceeds the OS limit (103 characters on macOS)
  failed with a bare `BAD_CONFIG`, and `rupx-cli` silently truncated the path. Both now say
  what is wrong and what to do.

### Sanitizers

The same commit under AddressSanitizer and UndefinedBehaviorSanitizer: 66/66 tests pass in each.
In the first parallel run, seven integration tests (1 ASan, 6 UBSan) hit their time limits
while a from-source LLVM build used most of the CPU; rerun on a quiet machine, all seven passed
well inside their limits (slowest: `test_arrangements` under UBSan, 332 s of 900 s).

## SC-005 onboarding (T130)

Not yet run. Record each participant's time from opening the release to a received payment,
without personal information entered, here.
