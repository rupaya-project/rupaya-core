---

description: "Task list for Rupaya (RUPX) Protocol v1"
---

# Tasks: Rupaya (RUPX) Protocol v1

**Input**: Design documents from `/specs/001-rupx-protocol-v1/`

**Prerequisites**: plan.md, spec.md, research.md, data-model.md, contracts/, quickstart.md

**Tests**: Included and mandatory. Constitution Principle V (Test-First Consensus) requires
tests and spec vectors to be written and failing before implementation.

**Organization**: Tasks are grouped by user story so each story can be implemented and tested
independently.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependencies)
- **[Story]**: Which user story this task belongs to (US1–US7)

## Path Conventions

- Libraries: `lib/<unit>/include/rupx/*.h`, `lib/<unit>/*.c`
- Executables: `src/rupxd/`, `src/rupx-cli/`
- Tests: `tests/unit/`, `tests/vectors/`, `tests/fuzz/`, `tests/sim/`, `tests/mcu/`, `tests/integration/`

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Repository layout, build, vendored dependencies, test harness

- [X] T001 Create directory layout per plan.md: `lib/{rupx-crypto,rupx-vm,rupx-core,rupx-transport}`, `src/{rupxd,rupx-cli}`, `tests/{unit,vectors,fuzz,sim,mcu,integration}`, `vendor/`, `contrib/{guix,seeds}`, `cmake/`, `docs/`
- [X] T002 Create top-level `CMakeLists.txt`: C99, `-Wall -Wextra -Werror -pedantic`, option `RUPX_MCU` (builds only crypto/VM/core without RandomX or I/O)
- [X] T003 [P] Vendor pinned libsecp256k1 (schnorrsig + extrakeys + ECDH modules) and a pinned, audited standalone SHA-256 (Bitcoin Core `crypto/sha256.cpp`-derived C or equivalent audited source) into `vendor/secp256k1/` and `vendor/sha256/`, recording commit hashes in `vendor/VENDOR.md`
- [X] T004 [P] Vendor pinned RandomX into `vendor/randomx/` and record the commit hash in `vendor/VENDOR.md`
- [X] T005 [P] Vendor pinned LMDB into `vendor/lmdb/` and record the commit hash in `vendor/VENDOR.md`
- [X] T006 [P] Vendor pinned libqrencode into `vendor/qrencode/` and record the commit hash in `vendor/VENDOR.md`
- [X] T007 [P] Write minimal C test runner `tests/unit/rupx_test.h` and CTest registration in `tests/CMakeLists.txt`
- [X] T008 [P] Write hex test-vector loader `tests/vectors/vectors.c` (line format: `name | input_hex | expected_hex_or_error`)
- [X] T009 [P] Add build presets `CMakePresets.json` for `asan`, `ubsan`, `fuzz` (libFuzzer) and `mcu`
- [X] T010 [P] Add cross toolchain `cmake/arm-none-eabi.cmake` for Cortex-M4 and Cortex-M0+
- [X] T011 [P] Add CI workflow `.github/workflows/ci.yml` running unit tests, vectors, ASan/UBSan, fuzz smoke runs, MCU cross-compile and the supply-cap test
- [X] T012 [P] Add `.clang-format` and `CONTRIBUTING.md` restating constitution quality gates (spec + vectors + Shariah rationale updated in the same change; second-developer review)
- [X] T013 Create `SPEC.md` skeleton with sections §1 Encoding, §2 Transactions, §3 Script VM, §4 Blocks, §5 Consensus, §6 Envelope, §7 Partially-signed transactions, §8 Upgrades
- [X] T014 Create `docs/shariah-rationale.md` skeleton with one section per principle (no riba, no maysir, no gharar, mining-only issuance) and an empty rule → principle table, so every later consensus task can update it in the same change

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Normative spec, crypto, VM, consensus core, minimal node and regtest mining — required by every story

**⚠️ CRITICAL**: No user story work can begin until this phase is complete

### Specification and vectors (spec is law — written first)

Each SPEC.md task below MUST also add its rules to `docs/shariah-rationale.md` in the same
change (constitution, Development Workflow & Quality Gates).

- [X] T015 Write `SPEC.md` §1 (LEB128 varint, max 10 bytes, "MUST be minimal (non-minimal ⇒ invalid)"; BIP340-style tagged hashes) and `tests/vectors/encoding.hex`
- [X] T016 Write `SPEC.md` §2 transaction format, txid/wtxid, BIP68-style relative-lock `sequence` encoding, sighash (`SIGHASH_ALL` only in v1; commits spent amounts and output types) per `contracts/wire-format.md`, plus `tests/vectors/tx.hex` and `tests/vectors/sighash.hex`
- [X] T017 Write `SPEC.md` §3 Script VM per `contracts/vm-opcodes.md`, plus one vector file per opcode group `tests/vectors/script_{push,flow,stack,compare,arith,crypto,time}.hex`
- [X] T018 Write `SPEC.md` §4 block header (88 B core + pow field), RFC 6962-style tagged Merkle tree, block hash, plus `tests/vectors/block.hex` and `tests/vectors/merkle.hex`
- [X] T019 Write `SPEC.md` §5 issuance (R-1), LWMA-1 (R-3), standalone RandomX seed schedule (R-2), most-work chain selection, plus `tests/vectors/subsidy.hex` and `tests/vectors/lwma.hex`
- [X] T020 Write `SPEC.md` §6 envelope (`magic[4] | type u8 | length varint | payload | checksum[4]`, max payload 2 MiB) and network magics/ports, plus `tests/vectors/envelope.hex`

### Crypto (tests first)

- [X] T021 [P] Write failing tests `tests/unit/test_encoding.c` against `tests/vectors/encoding.hex`
- [X] T022 [P] Write failing tests `tests/unit/test_hash.c` (SHA-256, double SHA-256, tagged hashes)
- [X] T023 [P] Write failing tests `tests/unit/test_schnorr.c` using the official BIP340 vectors
- [X] T024 Implement `lib/rupx-crypto/encoding.c` (varint, fixed ints, bounded readers that never read past buffer end)
- [X] T025 Implement `lib/rupx-crypto/hash.c` as a thin wrapper over vendored, audited code only: `secp256k1_tagged_sha256` for tagged hashes and the pinned SHA-256 vendored in T003 for plain/double SHA-256 (constitution: "No home-grown cryptographic primitives"); no heap
- [X] T026 Implement `lib/rupx-crypto/schnorr.c` wrapping libsecp256k1 BIP340 sign/verify

### Script VM (tests first)

- [X] T027 Write failing tests `tests/unit/test_vm.c` running all `tests/vectors/script_*.hex`
- [X] T028 Implement checked minimally-encoded signed 64-bit numbers in `lib/rupx-vm/num.c` ("≤ 8 bytes; any overflow … ⇒ failure")
- [X] T029 Implement interpreter `lib/rupx-vm/vm.c` with limits "script ≤ 10,000 B; push ≤ 520 B; stack + alt-stack ≤ 1,000 items; IF depth ≤ 32; budget = 50 + witness_bytes units per input", `OP_SUCCESSx` for `0xc0–0xfe`, caller-supplied memory only

### Consensus core (tests first)

- [X] T030 [P] Write failing tests `tests/unit/test_tx.c` (parse/serialize round-trip, txid, wtxid, rejection of non-minimal varints and trailing bytes)
- [X] T031 Implement `lib/rupx-core/tx.c` parse/serialize/txid/wtxid; output types `0x00 PAY_KEY` (32 B), `0x01 PAY_SCRIPT` (32 B), `0x02 NULL_DATA` (≤ 80 B, amount must be 0)
- [X] T032 [P] Write failing tests `tests/unit/test_sighash.c` against `tests/vectors/sighash.hex`
- [X] T033 Implement `lib/rupx-core/sighash.c`
- [X] T034 [P] Write failing tests `tests/unit/test_tx_validate.c` (duplicate inputs, Σinputs ≥ Σoutputs, amount range 0…10¹⁶ with overflow checks, coinbase maturity 180 blocks, locktime/sequence rules)
- [X] T035 Implement `lib/rupx-core/tx_validate.c` with a caller-supplied UTXO lookup interface `lib/rupx-core/include/rupx/utxo_view.h` (no I/O in core)
- [X] T036 [P] Write failing tests `tests/unit/test_block.c` (header encoding, Merkle root, wtxid commitment in coinbase `NULL_DATA`, block ≤ 1,000,000 bytes, coinbase height)
- [X] T037 Implement `lib/rupx-core/merkle.c` and `lib/rupx-core/block.c`
- [X] T038 [P] Write failing tests `tests/unit/test_subsidy.c` (19,025,875,190 paisa for heights 1–525,600; +136,000 at 525,600; 0 at height 0 and > 525,600)
- [X] T039 Implement `lib/rupx-core/subsidy.c`
- [X] T040 [P] Write failing tests `tests/unit/test_lwma.c` against `tests/vectors/lwma.hex`
- [X] T041 Implement `lib/rupx-core/difficulty.c` (LWMA-1, N = 72, T = 120 s, median-time-past of 11, future-time limit 360 s)
- [X] T042 [P] Write failing tests `tests/unit/test_pow.c` (standalone RandomX verify, seed key at `h − (h mod 2048) − 64`)
- [X] T043 Implement `lib/rupx-crypto/pow.c` RandomX light-mode verification (excluded when `RUPX_MCU`)
- [X] T044 [P] Write failing tests `tests/unit/test_chain.c` (cumulative work, tie → first seen, reorg depth handling)
- [X] T045 Implement `lib/rupx-core/chain.c` most-work selection and reorg plan computation

### Minimal node

- [X] T046 [P] Write failing tests `tests/unit/test_envelope.c` against `tests/vectors/envelope.hex` (bad magic/checksum/length rejected)
- [X] T047 Implement `lib/rupx-transport/envelope.c`
- [X] T048 Define transport interface `lib/rupx-transport/include/rupx/transport.h` exactly per `contracts/transport-plugin.md`
- [X] T049 Implement TCP plugin `lib/rupx-transport/tcp.c` (ports 7865 mainnet / 17865 testnet)
- [X] T050 Implement append-only block store with fsync `src/rupxd/blockstore.c` and tests `tests/unit/test_blockstore.c`
- [X] T051 Implement LMDB UTXO set and block index `src/rupxd/utxodb.c` and tests `tests/unit/test_utxodb.c`
- [X] T052 Write crash-recovery test `tests/unit/test_recovery.c` (kill during write; restart yields consistent state; rebuild-from-blocks path)
- [X] T053 Implement mempool `src/rupxd/mempool.c` (relay floor 10 paisa/byte, 300 MB cap, lowest-feerate eviction)
- [X] T054 Implement peer protocol `src/rupxd/peers.c` (VERSION, PING/PONG, INV, GETDATA, GETHEADERS, HEADERS, TX, BLOCK; misbehaviour scoring and bans)
- [X] T055 Implement headers-first sync `src/rupxd/sync.c`
- [X] T056 Implement local RPC (Unix socket, JSON lines) `src/rupxd/rpc.c`
- [X] T057 Implement daemon entry `src/rupxd/main.c` with `-mainnet/-testnet/-regtest`, magics per `contracts/wire-format.md`
- [X] T058 Implement single-thread regtest miner and `generate` command in `src/rupx-cli/mine.c` and `src/rupx-cli/main.c`
- [X] T059 [P] Write fuzz harnesses `tests/fuzz/fuzz_tx.c`, `tests/fuzz/fuzz_block.c`, `tests/fuzz/fuzz_script.c`, `tests/fuzz/fuzz_envelope.c`

**Checkpoint**: A regtest node mines, validates, stores and relays blocks over TCP; all vectors pass.

---

## Phase 3: User Story 1 - Send and receive money peer-to-peer (Priority: P1) 🎯 MVP

**Goal**: Wallet with no identity, one reusable silent-payment address, unlinkable outputs.

**Independent Test**: Two regtest wallets exchange payments; two payments to one address land at unrelated on-chain keys; double-spends are rejected (quickstart §2).

### Tests for User Story 1 ⚠️ (write first, must fail)

- [X] T060 [P] [US1] Write `tests/unit/test_mnemonic.c` using official BIP39 vectors
- [X] T061 [P] [US1] Write silent-payment vectors `tests/vectors/silentpay.hex` and `tests/unit/test_silentpay.c` (send derivation, scan, multiple inputs, label-less v1)
- [X] T062 [P] [US1] Write integration test `tests/integration/test_payment.sh` (two wallets, two sends to one address, distinct output keys, `SEEN_BY_NETWORK` → `CONFIRMED(1)`)
- [X] T063 [P] [US1] Write integration test `tests/integration/test_doublespend.sh` (spend same coin twice → second rejected)

### Implementation for User Story 1

- [X] T064 [US1] Implement silent payments `lib/rupx-crypto/silentpay.c` (ECDH via libsecp256k1, RUPX tagged hashes, research.md R-5)
- [X] T065 [US1] Implement BIP39 mnemonic and scan/spend key derivation `src/rupx-cli/keys.c` (R-13)
- [X] T066 [US1] Implement passphrase-encrypted wallet store `src/rupx-cli/walletdb.c`
- [X] T067 [US1] Implement silent-payment tweak index (33 B per eligible tx) and `gettweaks` RPC in `src/rupxd/tweakidx.c`
- [X] T068 [US1] Implement coin selection, tx build and signing `src/rupx-cli/send.c`
- [X] T069 [US1] Implement wallet scanning `src/rupx-cli/scan.c`
- [X] T070 [US1] Implement payment state machine `src/rupx-cli/paystate.c` (`SIGNED_OFFLINE` → `SEEN_BY_NETWORK` → `CONFIRMED(n)` / `FAILED`, per data-model.md)
- [X] T071 [US1] Add CLI commands `wallet create|address|balance|history`, `send` in `src/rupx-cli/main.c`

**Checkpoint**: US1 passes quickstart §2 independently.

---

## Phase 4: User Story 2 - Fair mint (Priority: P1)

**Goal**: Anyone mines from block 1; exact 100,000,000 RUPX; zero issuance after 525,600; provably fresh, unspendable genesis.

**Independent Test**: Supply-cap test and full-schedule simulation (quickstart §1).

### Tests for User Story 2 ⚠️

- [X] T072 [P] [US2] Write `tests/unit/supply_cap.c` (Σ subsidy over heights 0…600,000 = 10,000,000,000,000,000 paisa; height 525,601 → 0) and register it as a required CI check
- [X] T073 [P] [US2] Write `tests/unit/test_coinbase_limits.c` (reward +1 paisa rejected; any subsidy after 525,600 rejected; genesis output spend rejected)

### Implementation for User Story 2

- [X] T074 [US2] Implement genesis builder `contrib/genesis/make_genesis.c` (coinbase `NULL_DATA` commits to SHA-256 of a launch-day public headline; zero spendable outputs)
- [X] T075 [US2] Enforce coinbase ≤ subsidy(height) + Σfees and genesis unspendability in `lib/rupx-core/block.c` and `lib/rupx-core/tx_validate.c`
- [X] T076 [US2] Implement multi-thread RandomX fast-mode CPU miner in `src/rupx-cli/mine.c` and `getblocktemplate`/`submitblock` RPC in `src/rupxd/rpc.c`
- [X] T077 [US2] Add simulator scenario `tests/sim/scenarios/full-schedule.c` mining all 525,600 + 1,000 blocks at trivial difficulty and auditing total issuance (SC-001)
- [X] T078 [P] [US2] Write `docs/mining.md` (solo CPU mining, no pre-mine, how to verify genesis commitment)

**Checkpoint**: US2 passes quickstart §1 independently.

---

## Phase 5: User Story 3 - Pay and receive while offline or censored (Priority: P1)

**Goal**: Payments move by QR, SMS, file/USB, LAN/Bluetooth; nodes connect through Tor, I2P and disguised traffic; partitions converge.

**Independent Test**: quickstart §3 and §4.

### Tests for User Story 3 ⚠️

- [X] T079 [P] [US3] Write `tests/unit/test_qr.c` (standard payment envelope ≤ 198 B encodes in one QR version ≤ 10, 8-bit, ECC-M; animated fountain frames round-trip a 1 MB block)
- [X] T080 [P] [US3] Write `tests/unit/test_bundle.c` (`.rupxb` bundle round-trip, truncated bundle rejected safely)
- [X] T081 [P] [US3] Write `tests/unit/test_sms_codec.c` (134 B segments with UDH; standard payment ≤ 2 segments; altered segment rejected by checksum)
- [X] T082 [US3] Build deterministic network simulator `tests/sim/sim.c` (virtual clock, in-memory transport, N nodes, link cut/restore)
- [X] T083 [US3] Write simulator scenario `tests/sim/scenarios/partition-7d-doublespend.c` (SC-004: converge within 30 min after reconnection; exactly one double-spend survives; losing side's valid txs re-enter mempool)
- [X] T084 [US3] Write simulator scenario `tests/sim/scenarios/offline-settle.c` (SC-003: payment signed with all nodes offline confirms within 10 min of one participant reconnecting)
- [X] T085 [US3] Write mock TINY / BCAST_RX transport `tests/sim/mock_tiny.c` and scenario `tests/sim/scenarios/new-transport.c` proving a new transport syncs headers and txs with `rupx-core`/`rupx-vm` unmodified (FR-024)
- [X] T086 [P] [US3] Write integration tests `tests/integration/test_transports.sh` (connect-and-sync over Tor, I2P, obfs4 PT, LAN multicast, and Bluetooth where hardware exists; US3 acceptance 3) — LAN always runs; Tor leg needs `RUPX_IT_NETWORK=1` + `tor`; I2P and obfs4 run against mock servers in `tests/unit/test_proxy.c`

### Implementation for User Story 3

- [X] T087 [P] [US3] Implement QR plugin `lib/rupx-transport/qr.c` (single QR + fountain-coded animated QR; capability TINY / STORE_FORWARD)
- [X] T088 [P] [US3] Implement file/USB bundle plugin `lib/rupx-transport/file.c`
- [X] T089 [P] [US3] Implement SMS codec `lib/rupx-transport/sms.c` and GSM-modem gateway (AT commands) `src/rupxd/smsgw.c`; gateways untrusted
- [X] T090 [P] [US3] Implement SOCKS5 plugin for Tor `lib/rupx-transport/socks5.c` and onion address advertisement in `src/rupxd/peers.c` — as `lib/rupx-transport/proxy.c` + the TCP plugin's `proxy=` mode; onion advertised with `rupxd -externaladdr`
- [X] T091 [P] [US3] Implement I2P SAM v3 plugin `lib/rupx-transport/sam.c` — as `lib/rupx-transport/proxy.c` + the TCP plugin's `sam=` mode
- [X] T092 [P] [US3] Implement Tor pluggable-transport launcher (PT 1.0 managed proxy for obfs4/webtunnel) `lib/rupx-transport/pt.c`
- [X] T093 [P] [US3] Implement LAN UDP-multicast discovery + TCP `lib/rupx-transport/lan.c`
- [X] T094 [P] [US3] Implement Bluetooth RFCOMM plugin (BlueZ, Linux, optional build) `lib/rupx-transport/bt.c` — as the TCP plugin's `bt=` mode, built when BlueZ headers exist; not yet run on Linux hardware
- [X] T095 [US3] Implement capability-aware send scheduler `src/rupxd/sched.c` (priority HEADERS > TX > CMPCT_BLOCK > BLOCK; respects `max_payload` and `BCAST_RX`)
- [X] T096 [US3] Implement DNS-free discovery `src/rupxd/discovery.c` (compiled seeds from `contrib/seeds/`, PEERS messages, peer-list import from file/QR; DNS seeds optional) — no DNS seeds at all (FR-025); also peer liveness: ping 2 min, re-handshake after 10 min silent, drop 2 min later
- [X] T097 [US3] Re-inject still-valid transactions from disconnected blocks on reorg in `src/rupxd/mempool.c` and flag conflicted payments `FAILED` in `src/rupx-cli/paystate.c`
- [X] T098 [US3] Add CLI `send --offline --export=qr|file|sms` and `import <file|qr>` in `src/rupx-cli/main.c`

**Checkpoint**: US3 passes quickstart §3 and §4 independently.

---

## Phase 6: User Story 4 - Protect savings and family wealth (Priority: P2)

**Goal**: Joint (k-of-n), 2-of-3 escrow, inactivity inheritance, HTLC atomic swaps.

**Independent Test**: quickstart §5.

### Tests for User Story 4 ⚠️

- [X] T099 [P] [US4] Write `tests/vectors/scripts_arrangements.hex` covering every spend path of the templates in data-model.md (owner, k-of-n, before/after CSV, HTLC claim/refund) — 31 vectors from the Python reference, checked by `tests/unit/test_templates.c`
- [X] T100 [P] [US4] Write integration test `tests/integration/test_arrangements.sh`

### Implementation for User Story 4

- [X] T101 [US4] Write `SPEC.md` §7 partially-signed transaction format for multi-party signing over QR/file — also the templates, arrangement key and v1/v2 addresses
- [X] T102 [US4] Implement partially-signed transactions `src/rupx-cli/pst.c`
- [X] T103 [US4] Implement arrangement templates `src/rupx-cli/templates.c` (joint, escrow, inheritance, HTLC)
- [X] T104 [US4] Implement inheritance refresh scheduler and plain-language UI warning `src/rupx-cli/inherit.c` (R-6) — `arrange refresh due` for a scheduled task (cron); warning on every wallet command
- [X] T105 [US4] Implement atomic-swap commands (SHA-256 hash locks compatible with Bitcoin-family HTLCs) `src/rupx-cli/swap.c` — in `src/rupx-cli/arrange_cmd.c` with the other US4 commands

**Checkpoint**: US4 passes quickstart §5 independently.

---

## Phase 7: User Story 5 - Run a node on almost any device (Priority: P2)

**Goal**: Pi full node, phone light client, MCU tx/script validation.

**Independent Test**: quickstart §6 plus Pi benchmark.

### Tests for User Story 5 ⚠️

- [X] T106 [P] [US5] Write bare-metal harness `tests/mcu/main.c` running tx/sighash/script vectors over semihosting, printing `ALL VECTORS PASS` — 271 vectors (also hashes, BIP340 verify, tx_validate, arrangements, Merkle proofs); same checks run on the host as `test_mcu_harness`
- [X] T107 [P] [US5] Write light-client integration test `tests/integration/test_light.sh` (headers + Merkle proof verifies own payment)

### Implementation for User Story 5

- [X] T108 [US5] Make crypto/VM/core freestanding under `RUPX_MCU` (no malloc, no stdio, no RandomX) in `lib/*/CMakeLists.txt` — proved by linking `-nostdlib` with only `tests/mcu/libc_min.c`
- [X] T109 [US5] Run MCU harness on QEMU `netduinoplus2` in `.github/workflows/ci.yml` — plus RISC-V (QEMU virt) and ESP32/ESP32-S3 (Espressif QEMU); the workflow itself has not run yet
- [X] T110 [P] [US5] Add RP2040 build `tests/mcu/rp2040/CMakeLists.txt` — as preset `mcu-m0` (`tests/mcu/arm/rp2040.ld`); its ARMv6-M code runs in QEMU, the RP2040 image itself not yet on a board
- [X] T111 [US5] Implement light mode `src/rupxd/light.c` (headers + AuxPoW proofs, RandomX light-mode PoW, `getmerkleproof` RPC) — GETPROOF/PROOF (SPEC §6.4) and `verifytx`; AuxPoW waits for merge mining (T122–T123)
- [X] T112 [P] [US5] Add Android NDK build of light client `contrib/android/build.sh` — not yet run (no NDK here)
- [X] T113 [P] [US5] Add Raspberry Pi 4 benchmark `tests/bench/pi_bench.sh` (block validation < 2 s; keeps pace — SC-006; initial sync of 262,800 blocks with full PoW verification < 24 h, progress shown, resumable — SC-011) — projections from `tests/bench/bench_device.c`; not yet run on a Pi
- [X] T114 [US5] Implement multi-core parallel header PoW verification with persisted, resumable progress in `src/rupxd/sync.c` and `src/rupxd/light.c` (research.md R-11) — `rupx_cs_accept_headers` in `src/rupxd/chainstate.c`, `-par=N`

**Checkpoint**: US5 passes quickstart §6 independently.

---

## Phase 8: User Story 6 - Verify everything, trust no one (Priority: P2)

**Goal**: Reproducible signed releases, takedown-proof distribution, spec sufficient for reimplementation, Shariah rationale.

**Independent Test**: quickstart §8; second implementation agrees on all tx vectors.

### Tests for User Story 6 ⚠️

- [X] T115 [P] [US6] Write independent Python validator `tests/vectors/py/validate_tx.py` written from `SPEC.md` only; must agree with C on all tx/sighash/script vectors — 195/195 (tx, sighash, tx_validate, all script groups, arrangements); written by the same author as the C code, so a truly independent reimplementation is still SC-worthy

### Implementation for User Story 6

- [X] T116 [P] [US6] Final review of `docs/shariah-rationale.md`: every principle maps to an enforcing rule and a test, every consensus rule in `SPEC.md` appears in the table — enforced by `tests/docs/check_rationale.py` in CTest
- [X] T117 [US6] Add Guix reproducible build `contrib/guix/` (`guix-build` script and manifests) — not yet run (needs Linux + Guix; `pin.sh` pins Guix at release time); `contrib/release/repro-check.sh` verified here
- [X] T118 [US6] Add release attestation tooling `contrib/release/verify-sigs.sh` (≥ 3 independent signers, matching hashes) — hash-based signatures (`rupx-sign`, SLH-DSA; was OpenSSH until T138), `attest.sh`, `allowed_signers`
- [X] T119 [P] [US6] Add distribution tooling `contrib/distribution/` (torrent + IPFS publishing of binaries, `SPEC.md` and chain bundles; onion mirror instructions) — plus `rupx-cli exportchain`; IPFS step unrun here (no `ipfs`)

**Checkpoint**: US6 passes quickstart §8 independently.

---

## Phase 9: User Story 7 - Long-term security without new coins (Priority: P3)

**Goal**: Monero merge-mining and difficulty resilience to hashrate shocks.

**Independent Test**: quickstart §7; AuxPoW vectors from real Monero stagenet blocks.

### Tests for User Story 7 ⚠️

- [X] T120 [P] [US7] Build AuxPoW vectors `tests/vectors/auxpow.hex` from Monero stagenet blocks carrying merge-mining tag 0x03 (valid, wrong commitment, stale seed beyond 2,112-block reuse cap) — built on Monero **mainnet** block 3,000,000 (its ids and RandomX work reproduced exactly) with tags added; no raw tagged block was obtainable; the seed cap is tested in `tests/unit/test_merge_mining.c` (needs a chain)
- [X] T121 [P] [US7] Write simulator scenario `tests/sim/scenarios/hashrate-drop-90.c` (SC-008: mean block time within 20% of 120 s within 100 blocks) — `hashrate_drop_90.c`: 139.5 s at blocks 81-100 (limit 144), 400 seeds

### Implementation for User Story 7

- [X] T122 [US7] Verify merge-mining tag format and seed-hash handling against current Monero source before implementing; record findings in `specs/001-rupx-protocol-v1/research.md` R-2
- [X] T123 [US7] Implement AuxPoW verification `lib/rupx-crypto/auxpow.c` (Monero header blob, coinbase tx, coinbase branch, tag branch, seed hash, reuse cap) — reuse cap in `src/rupxd/chainstate.c`; headers and blocks carry the proof (SPEC §4.3, §6.4)
- [X] T124 [US7] Implement merge-mining RPC (`createauxblock`/`submitauxblock`) for pools/P2Pool in `src/rupxd/auxrpc.c` — fields as P2Pool's merge_mining_submit_solution; P2Pool talks HTTP JSON-RPC, so it still needs a small HTTP bridge to the node's socket

**Checkpoint**: US7 passes quickstart §7 independently.

---

## Phase 11: Post-quantum savings (before T132) — complete

Design: docs/superpowers/specs/2026-12-05-post-quantum-savings-design.md

- [X] T135 SLH-DSA-SHA2-128s library (SPEC §1.5): Python reference checked against NIST ACVP, `slhdsa.c`, vectors, fuzz harness, MCU runs, benchmark
- [X] T136 `PAY_PQ` output type and version 3 addresses (SPEC §2, §7.4)
- [x] T137 Wallet savings pocket and post-quantum keys from the 24 words (SPEC §9.5)
- [X] T138 Hash-based release signing; Shariah rationale; review checklist

---

## Phase 10: Polish & Cross-Cutting Concerns

- [X] T125 Write `SPEC.md` §8 and implement version-bits soft-fork deployments `lib/rupx-core/versionbits.c` with tests `tests/unit/test_versionbits.c` (5,040-block windows, 90% threshold, timeout)
  - Done: §8 + Python reference + 13 vectors (`versionbits.hex`). v1 defines no deployments, so `rupxd` has no deployment table and miners keep version 1; the first soft fork adds its entry and a per-period state cache via `rupx_vb_next`.
- [ ] T126 [P] Run fuzz campaigns ≥ 10⁹ inputs per parser with zero crashes and record results in `docs/fuzzing.md` (SC-009)
- [X] T127 [P] Audit `SPEC.md` against implementation: every rule has a vector, every vector is referenced, in `docs/spec-coverage.md`
  - Done: `tests/docs/check_spec_coverage.py` (CTest `spec_coverage`) + `docs/spec-coverage.md`. Found and fixed: 4 untested SPEC errors (TX_TOO_LARGE, BAD_PREV, TIME_TOO_OLD, TIME_TOO_NEW), 9 unpinned vector counts, `merkle_proof.hex` unnamed in SPEC.
- [X] T128 [P] Write constitution compliance review checklist `docs/review-checklist.md` and run it over the codebase (no admin keys, checkpoints, oracles, value-creating opcodes)
  - Done: `tests/docs/check_constitution.py` (CTest `constitution`, verified against planted violations). Phase 10 changes reviewed by the project owner; outside review of consensus code still needed before T132.
- [X] T129 Run all quickstart.md scenarios end to end and record results in `docs/validation-report.md`
  - Done: `tests/integration/run_quickstart.sh`; run 1 (3c1bdcf): 21 pass, 0 fail, 3 skipped (people, Pi, Guix). Quickstart commands corrected.
- [ ] T130 Run the SC-005 onboarding check with at least 5 first-time users and record timings in `docs/validation-report.md`
- [ ] T131 Have at least one party outside the core team rebuild release binaries with `contrib/guix/` and publish matching hashes; record in `docs/reproducibility.md` (SC-007)
- [ ] T132 Launch public testnet ≥ 3 months with seeds in `contrib/seeds/testnet.txt` and operator guide `docs/testnet.md` (SC-010)
  - Ready: operator guide `docs/testnet.md`; live two-node testnet check (real difficulty, mined and synced). Waiting on: Phase 11 complete; volunteer seed operators in `contrib/seeds/testnet.txt`, then the 3-month run.
- [ ] T133 Commission independent security audit and resolve all critical findings, tracked in `docs/audit.md` (SC-010); scope includes `lib/rupx-crypto/slhdsa.c`
- [ ] T134a Before mainnet: at least 3 seeds in `contrib/seeds/mainnet.txt`, run by different people (different operators, ideally different countries and hosting providers), each answering on mainnet's port. The testnet's first seed (158.220.94.41:17865) is one operator; T132 needs two more.
- [ ] T134 Publish code, reproducible binaries and genesis time ≥ 30 days before mainnet; mine genesis with `contrib/genesis/make_genesis.c` on launch day (human-run step)

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: none.
- **Foundational (Phase 2)**: depends on Setup; blocks all stories. Within it: spec + vectors (T015–T020) → tests → implementation.
- **US1, US2, US3 (P1)**: after Foundational; independent of each other. US3's `FAILED` flagging (T097) touches `paystate.c` from US1 (T070) — do US1 first or coordinate.
- **US4, US5, US6 (P2)**: after Foundational. US4 builds on US1 wallet (T065–T071). US5 light mode (T111) reuses US7 AuxPoW proofs when present but works with standalone PoW alone.
- **US7 (P3)**: after Foundational; independent.
- **Polish (Phase 10)**: after all desired stories; T132–T134 are strictly last and ordered.

### Within Each User Story

- Vectors and tests first, confirmed failing.
- Library code before daemon/CLI wiring.
- Story checkpoint must pass before marking the story done.

### Parallel Opportunities

- Setup: T003–T012 in parallel.
- Foundational: test-writing tasks marked [P] in parallel once their SPEC.md section exists.
- US3 transport plugins T087–T094 are fully parallel (separate files).
- After Foundational, US1, US2, US3 and US7 can be staffed in parallel.

## Parallel Example: User Story 3

```bash
Task: "Implement QR plugin lib/rupx-transport/qr.c"
Task: "Implement file/USB bundle plugin lib/rupx-transport/file.c"
Task: "Implement SOCKS5 plugin for Tor lib/rupx-transport/socks5.c"
Task: "Implement I2P SAM v3 plugin lib/rupx-transport/sam.c"
Task: "Implement LAN discovery lib/rupx-transport/lan.c"
```

## Implementation Strategy

### MVP First

1. Phase 1 Setup → Phase 2 Foundational.
2. Phase 3 (US1) → validate quickstart §2 on regtest.
3. Phase 4 (US2) → validate supply cap. US1 + US2 is a working fair-mint currency on regtest.

### Incremental Delivery

1. Add US3 (offline/censorship) → the defining resilience milestone.
2. Add US4, US5, US6 in any order.
3. Add US7 before public testnet.
4. Polish phase → testnet ≥ 3 months → audit → 30-day notice → genesis.

## Notes

- Every consensus change updates `SPEC.md`, its vectors and `docs/shariah-rationale.md` together (constitution).
- Commit after each task or logical group; stop at any checkpoint to validate a story.
