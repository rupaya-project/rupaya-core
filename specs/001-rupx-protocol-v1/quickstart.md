# Quickstart Validation Guide: Rupaya (RUPX) Protocol v1

These scenarios prove the feature works end to end once implemented. Commands are the intended
interface; they become runnable as the corresponding tasks land.

## Prerequisites

- C99 compiler (gcc or clang), CMake ≥ 3.16, Python 3 (vector tooling only)
- For transports: `tor`, an I2P router, `obfs4proxy` (optional)
- For MCU: `arm-none-eabi-gcc`, QEMU (`qemu-system-arm`)

## Build and unit-test

```bash
cmake -B build && cmake --build build && ctest --test-dir build
```

Expected: all unit tests and every vector in `tests/vectors/` pass.

## 1. Supply is exact (US-2, SC-001)

```bash
./build/tests/supply_cap
```

Expected: sums subsidy over heights 0…600,000 → `10000000000000000` paisa; height 525,601 → 0.

## 2. Local network payment (US-1)

```bash
./build/rupxd -regtest -datadir=/tmp/a &
./build/rupx-cli -regtest wallet create
./build/rupx-cli -regtest generate 200        # mature coinbase
./build/rupx-cli -regtest wallet address      # silent-payment address
./build/rupx-cli -regtest send <address> 10
```

Expected: recipient wallet shows `SEEN_BY_NETWORK`, then `CONFIRMED(1)` after one block; the
output key on chain differs for two sends to the same address. Usability check (SC-005): a
first-time user, given only the release and `docs/`, creates a wallet and receives a payment in
under 5 minutes without entering personal information.

## 3. Offline payment by QR / file / SMS (US-3, SC-002, SC-003)

```bash
./build/rupx-cli -regtest send <address> 5 --offline --export=qr   # writes tx.png
./build/rupx-cli -regtest send <address> 5 --offline --export=file # writes tx.rupxb
./build/rupx-cli -regtest import tx.rupxb                          # on a connected node
```

Expected: QR decodes to ≤ 198 bytes; recipient sees `SIGNED_OFFLINE` before import and
`CONFIRMED` after.

## 4. Partition and rejoin (US-3, SC-004)

```bash
./build/tests/sim --scenario=partition-7d-doublespend
```

Expected: all nodes converge on the most-work chain; exactly one double-spend survives; losing
side's valid txs re-enter mempools.

## 5. Spending arrangements (US-4)

```bash
./build/tests/test_templates                         # every path of every template, from the vectors
tests/integration/test_arrangements.sh build         # the same, end to end through rupxd and rupx-cli
```

Expected: multisig, escrow, inheritance (before/after CSV, owner refresh), and HTLC paths behave
per [data-model.md](data-model.md) and SPEC.md §7.

## 6. Microcontroller (US-5, FR-033)

```bash
cmake -B build-mcu -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake -DRUPX_MCU=ON
cmake --build build-mcu && qemu-system-arm -M netduinoplus2 -kernel build-mcu/tests/mcu/vectors.elf -nographic
```

Expected: `ALL VECTORS PASS` over semihosting.

## 7. Difficulty shock (US-7, SC-008)

```bash
./build/tests/sim --scenario=hashrate-drop-90
```

Expected: mean block time within 20% of 120 s within 100 blocks.

## 8. Reproducible build (US-6, SC-007)

```bash
contrib/guix/guix-build && sha256sum guix-build-*/output/*
```

Expected: hashes match those published by other signers.
