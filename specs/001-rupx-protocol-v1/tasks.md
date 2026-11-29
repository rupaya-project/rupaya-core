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

- [ ] T001 Create directory layout per plan.md: `lib/{rupx-crypto,rupx-vm,rupx-core,rupx-transport}`, `src/{rupxd,rupx-cli}`, `tests/{unit,vectors,fuzz,sim,mcu,integration}`, `vendor/`, `contrib/{guix,seeds}`, `cmake/`, `docs/`
- [ ] T002 Create top-level `CMakeLists.txt`: C99, `-Wall -Wextra -Werror -pedantic`, option `RUPX_MCU` (builds only crypto/VM/core without RandomX or I/O)
- [ ] T003 [P] Vendor pinned libsecp256k1 (schnorrsig + extrakeys + ECDH modules) into `vendor/secp256k1/` and record the commit hash in `vendor/VENDOR.md`
- [ ] T004 [P] Vendor pinned RandomX into `vendor/randomx/` and record the commit hash in `vendor/VENDOR.md`
- [ ] T005 [P] Vendor pinned LMDB into `vendor/lmdb/` and record the commit hash in `vendor/VENDOR.md`
- [ ] T006 [P] Vendor pinned libqrencode into `vendor/qrencode/` and record the commit hash in `vendor/VENDOR.md`
- [ ] T007 [P] Write minimal C test runner `tests/unit/rupx_test.h` and CTest registration in `tests/CMakeLists.txt`
- [ ] T008 [P] Write hex test-vector loader `tests/vectors/vectors.c` (line format: `name | input_hex | expected_hex_or_error`)
- [ ] T009 [P] Add build presets `CMakePresets.json` for `asan`, `ubsan`, `fuzz` (libFuzzer) and `mcu`
- [ ] T010 [P] Add cross toolchain `cmake/arm-none-eabi.cmake` for Cortex-M4 and Cortex-M0+
- [ ] T011 [P] Add CI workflow `.github/workflows/ci.yml` running unit tests, vectors, ASan/UBSan, fuzz smoke runs, MCU cross-compile and the supply-cap test
- [ ] T012 [P] Add `.clang-format` and `CONTRIBUTING.md` restating constitution quality gates (spec + vectors + Shariah rationale updated in the same change; second-developer review)
- [ ] T013 Create `SPEC.md` skeleton with sections §1 Encoding, §2 Transactions, §3 Script VM, §4 Blocks, §5 Consensus, §6 Envelope, §7 Partially-signed transactions, §8 Upgrades

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Normative spec, crypto, VM, consensus core, minimal node and regtest mining — required by every story

**⚠️ CRITICAL**: No user story work can begin until this phase is complete

### Specification and vectors (spec is law — written first)

- [ ] T014 Write `SPEC.md` §1 (LEB128 varint, max 10 bytes, "MUST be minimal (non-minimal ⇒ invalid)"; BIP340-style tagged hashes) and `tests/vectors/encoding.hex`
- [ ] T015 Write `SPEC.md` §2 transaction format, txid/wtxid, sighash (commits spent amounts and output types) per `contracts/wire-format.md`, plus `tests/vectors/tx.hex` and `tests/vectors/sighash.hex`
- [ ] T016 Write `SPEC.md` §3 Script VM per `contracts/vm-opcodes.md`, plus one vector file per opcode group `tests/vectors/script_{push,flow,stack,compare,arith,crypto,time}.hex`
- [ ] T017 Write `SPEC.md` §4 block header (88 B core + pow field), RFC 6962-style tagged Merkle tree, block hash, plus `tests/vectors/block.hex` and `tests/vectors/merkle.hex`
- [ ] T018 Write `SPEC.md` §5 issuance (R-1), LWMA-1 (R-3), standalone RandomX seed schedule (R-2), most-work chain selection, plus `tests/vectors/subsidy.hex` and `tests/vectors/lwma.hex`
- [ ] T019 Write `SPEC.md` §6 envelope (`magic[4] | type u8 | length varint | payload | checksum[4]`, max payload 2 MiB) and network magics/ports, plus `tests/vectors/envelope.hex`

### Crypto (tests first)

- [ ] T020 [P] Write failing tests `tests/unit/test_encoding.c` against `tests/vectors/encoding.hex`
- [ ] T021 [P] Write failing tests `tests/unit/test_hash.c` (SHA-256, double SHA-256, tagged hashes)
- [ ] T022 [P] Write failing tests `tests/unit/test_schnorr.c` using the official BIP340 vectors
- [ ] T023 Implement `lib/rupx-crypto/encoding.c` (varint, fixed ints, bounded readers that never read past buffer end)
- [ ] T024 Implement `lib/rupx-crypto/hash.c` (portable SHA-256, tagged hash; no heap)
- [ ] T025 Implement `lib/rupx-crypto/schnorr.c` wrapping libsecp256k1 BIP340 sign/verify

### Script VM (tests first)

- [ ] T026 Write failing tests `tests/unit/test_vm.c` running all `tests/vectors/script_*.hex`
- [ ] T027 Implement checked minimally-encoded signed 64-bit numbers in `lib/rupx-vm/num.c` ("≤ 8 bytes; any overflow … ⇒ failure")
- [ ] T028 Implement interpreter `lib/rupx-vm/vm.c` with limits "script ≤ 10,000 B; push ≤ 520 B; stack + alt-stack ≤ 1,000 items; IF depth ≤ 32; budget = 50 + witness_bytes units per input", `OP_SUCCESSx` for `0xc0–0xfe`, caller-supplied memory only

### Consensus core (tests first)

- [ ] T029 [P] Write failing tests `tests/unit/test_tx.c` (parse/serialize round-trip, txid, wtxid, rejection of non-minimal varints and trailing bytes)
- [ ] T030 Implement `lib/rupx-core/tx.c` parse/serialize/txid/wtxid; output types `0x00 PAY_KEY` (32 B), `0x01 PAY_SCRIPT` (32 B), `0x02 NULL_DATA` (≤ 80 B, amount must be 0)
- [ ] T031 [P] Write failing tests `tests/unit/test_sighash.c` against `tests/vectors/sighash.hex`
- [ ] T032 Implement `lib/rupx-core/sighash.c`
- [ ] T033 [P] Write failing tests `tests/unit/test_tx_validate.c` (duplicate inputs, Σinputs ≥ Σoutputs, amount range 0…10¹⁶ with overflow checks, coinbase maturity 180 blocks, locktime/sequence rules)
- [ ] T034 Implement `lib/rupx-core/tx_validate.c` with a caller-supplied UTXO lookup interface `lib/rupx-core/include/rupx/utxo_view.h` (no I/O in core)
- [ ] T035 [P] Write failing tests `tests/unit/test_block.c` (header encoding, Merkle root, wtxid commitment in coinbase `NULL_DATA`, block ≤ 1,000,000 bytes, coinbase height)
- [ ] T036 Implement `lib/rupx-core/merkle.c` and `lib/rupx-core/block.c`
- [ ] T037 [P] Write failing tests `tests/unit/test_subsidy.c` (19,025,875,190 paisa for heights 1–525,600; +136,000 at 525,600; 0 at height 0 and > 525,600)
- [ ] T038 Implement `lib/rupx-core/subsidy.c`
- [ ] T039 [P] Write failing tests `tests/unit/test_lwma.c` against `tests/vectors/lwma.hex`
- [ ] T040 Implement `lib/rupx-core/difficulty.c` (LWMA-1, N = 72, T = 120 s, median-time-past of 11, future-time limit 360 s)
- [ ] T041 [P] Write failing tests `tests/unit/test_pow.c` (standalone RandomX verify, seed key at `h − (h mod 2048) − 64`)
- [ ] T042 Implement `lib/rupx-crypto/pow.c` RandomX light-mode verification (excluded when `RUPX_MCU`)
- [ ] T043 [P] Write failing tests `tests/unit/test_chain.c` (cumulative work, tie → first seen, reorg depth handling)
- [ ] T044 Implement `lib/rupx-core/chain.c` most-work selection and reorg plan computation

### Minimal node

- [ ] T045 [P] Write failing tests `tests/unit/test_envelope.c` against `tests/vectors/envelope.hex` (bad magic/checksum/length rejected)
- [ ] T046 Implement `lib/rupx-transport/envelope.c`
- [ ] T047 Define transport interface `lib/rupx-transport/include/rupx/transport.h` exactly per `contracts/transport-plugin.md`
- [ ] T048 Implement TCP plugin `lib/rupx-transport/tcp.c` (ports 7865 mainnet / 17865 testnet)
- [ ] T049 Implement append-only block store with fsync `src/rupxd/blockstore.c` and tests `tests/unit/test_blockstore.c`
- [ ] T050 Implement LMDB UTXO set and block index `src/rupxd/utxodb.c` and tests `tests/unit/test_utxodb.c`
- [ ] T051 Write crash-recovery test `tests/unit/test_recovery.c` (kill during write; restart yields consistent state; rebuild-from-blocks path)
- [ ] T052 Implement mempool `src/rupxd/mempool.c` (relay floor 10 paisa/byte, 300 MB cap, lowest-feerate eviction)
- [ ] T053 Implement peer protocol `src/rupxd/peers.c` (VERSION, PING/PONG, INV, GETDATA, GETHEADERS, HEADERS, TX, BLOCK; misbehaviour scoring and bans)
- [ ] T054 Implement headers-first sync `src/rupxd/sync.c`
- [ ] T055 Implement local RPC (Unix socket, JSON lines) `src/rupxd/rpc.c`
- [ ] T056 Implement daemon entry `src/rupxd/main.c` with `-mainnet/-testnet/-regtest`, magics per `contracts/wire-format.md`
- [ ] T057 Implement single-thread regtest miner and `generate` command in `src/rupx-cli/mine.c` and `src/rupx-cli/main.c`
- [ ] T058 [P] Write fuzz harnesses `tests/fuzz/fuzz_tx.c`, `tests/fuzz/fuzz_block.c`, `tests/fuzz/fuzz_script.c`, `tests/fuzz/fuzz_envelope.c`

**Checkpoint**: A regtest node mines, validates, stores and relays blocks over TCP; all vectors pass.

---

## Phase 3: User Story 1 - Send and receive money peer-to-peer (Priority: P1) 🎯 MVP

**Goal**: Wallet with no identity, one reusable silent-payment address, unlinkable outputs.

**Independent Test**: Two regtest wallets exchange payments; two payments to one address land at unrelated on-chain keys; double-spends are rejected (quickstart §2).

### Tests for User Story 1 ⚠️ (write first, must fail)

- [ ] T059 [P] [US1] Write `tests/unit/test_mnemonic.c` using official BIP39 vectors
- [ ] T060 [P] [US1] Write silent-payment vectors `tests/vectors/silentpay.hex` and `tests/unit/test_silentpay.c` (send derivation, scan, multiple inputs, label-less v1)
- [ ] T061 [P] [US1] Write integration test `tests/integration/test_payment.sh` (two wallets, two sends to one address, distinct output keys, `SEEN_BY_NETWORK` → `CONFIRMED(1)`)
- [ ] T062 [P] [US1] Write integration test `tests/integration/test_doublespend.sh` (spend same coin twice → second rejected)

### Implementation for User Story 1

- [ ] T063 [US1] Implement silent payments `lib/rupx-crypto/silentpay.c` (ECDH via libsecp256k1, RUPX tagged hashes, research.md R-5)
- [ ] T064 [US1] Implement BIP39 mnemonic and scan/spend key derivation `src/rupx-cli/keys.c` (R-13)
- [ ] T065 [US1] Implement passphrase-encrypted wallet store `src/rupx-cli/walletdb.c`
- [ ] T066 [US1] Implement silent-payment tweak index (33 B per eligible tx) and `gettweaks` RPC in `src/rupxd/tweakidx.c`
- [ ] T067 [US1] Implement coin selection, tx build and signing `src/rupx-cli/send.c`
- [ ] T068 [US1] Implement wallet scanning `src/rupx-cli/scan.c`
- [ ] T069 [US1] Implement payment state machine `src/rupx-cli/paystate.c` (`SIGNED_OFFLINE` → `SEEN_BY_NETWORK` → `CONFIRMED(n)` / `FAILED`, per data-model.md)
- [ ] T070 [US1] Add CLI commands `wallet create|address|balance|history`, `send` in `src/rupx-cli/main.c`

**Checkpoint**: US1 passes quickstart §2 independently.

---

## Phase 4: User Story 2 - Fair mint (Priority: P1)

**Goal**: Anyone mines from block 1; exact 100,000,000 RUPX; zero issuance after 525,600; provably fresh, unspendable genesis.

**Independent Test**: Supply-cap test and full-schedule simulation (quickstart §1).

### Tests for User Story 2 ⚠️

- [ ] T071 [P] [US2] Write `tests/unit/supply_cap.c` (Σ subsidy over heights 0…600,000 = 10,000,000,000,000,000 paisa; height 525,601 → 0) and register it as a required CI check
- [ ] T072 [P] [US2] Write `tests/unit/test_coinbase_limits.c` (reward +1 paisa rejected; any subsidy after 525,600 rejected; genesis output spend rejected)

### Implementation for User Story 2

- [ ] T073 [US2] Implement genesis builder `contrib/genesis/make_genesis.c` (coinbase `NULL_DATA` commits to SHA-256 of a launch-day public headline; zero spendable outputs)
- [ ] T074 [US2] Enforce coinbase ≤ subsidy(height) + Σfees and genesis unspendability in `lib/rupx-core/block.c` and `lib/rupx-core/tx_validate.c`
- [ ] T075 [US2] Implement multi-thread RandomX fast-mode CPU miner in `src/rupx-cli/mine.c` and `getblocktemplate`/`submitblock` RPC in `src/rupxd/rpc.c`
- [ ] T076 [US2] Add simulator scenario `tests/sim/scenarios/full-schedule.c` mining all 525,600 + 1,000 blocks at trivial difficulty and auditing total issuance (SC-001)
- [ ] T077 [P] [US2] Write `docs/mining.md` (solo CPU mining, no pre-mine, how to verify genesis commitment)

**Checkpoint**: US2 passes quickstart §1 independently.

---

## Phase 5: User Story 3 - Pay and receive while offline or censored (Priority: P1)

**Goal**: Payments move by QR, SMS, file/USB, LAN/Bluetooth; nodes connect through Tor, I2P and disguised traffic; partitions converge.

**Independent Test**: quickstart §3 and §4.

### Tests for User Story 3 ⚠️

- [ ] T078 [P] [US3] Write `tests/unit/test_qr.c` (standard payment envelope ≤ 198 B encodes in one QR version ≤ 10, 8-bit, ECC-M; animated fountain frames round-trip a 1 MB block)
- [ ] T079 [P] [US3] Write `tests/unit/test_bundle.c` (`.rupxb` bundle round-trip, truncated bundle rejected safely)
- [ ] T080 [P] [US3] Write `tests/unit/test_sms_codec.c` (134 B segments with UDH; standard payment ≤ 2 segments; altered segment rejected by checksum)
- [ ] T081 [US3] Build deterministic network simulator `tests/sim/sim.c` (virtual clock, in-memory transport, N nodes, link cut/restore)
- [ ] T082 [US3] Write simulator scenario `tests/sim/scenarios/partition-7d-doublespend.c` (SC-004: converge within 30 min after reconnection; exactly one double-spend survives; losing side's valid txs re-enter mempool)

### Implementation for User Story 3

- [ ] T083 [P] [US3] Implement QR plugin `lib/rupx-transport/qr.c` (single QR + fountain-coded animated QR; capability TINY / STORE_FORWARD)
- [ ] T084 [P] [US3] Implement file/USB bundle plugin `lib/rupx-transport/file.c`
- [ ] T085 [P] [US3] Implement SMS codec `lib/rupx-transport/sms.c` and GSM-modem gateway (AT commands) `src/rupxd/smsgw.c`; gateways untrusted
- [ ] T086 [P] [US3] Implement SOCKS5 plugin for Tor `lib/rupx-transport/socks5.c` and onion address advertisement in `src/rupxd/peers.c`
- [ ] T087 [P] [US3] Implement I2P SAM v3 plugin `lib/rupx-transport/sam.c`
- [ ] T088 [P] [US3] Implement Tor pluggable-transport launcher (PT 1.0 managed proxy for obfs4/webtunnel) `lib/rupx-transport/pt.c`
- [ ] T089 [P] [US3] Implement LAN UDP-multicast discovery + TCP `lib/rupx-transport/lan.c`
- [ ] T090 [P] [US3] Implement Bluetooth RFCOMM plugin (BlueZ, Linux, optional build) `lib/rupx-transport/bt.c`
- [ ] T091 [US3] Implement capability-aware send scheduler `src/rupxd/sched.c` (priority HEADERS > TX > CMPCT_BLOCK > BLOCK; respects `max_payload` and `BCAST_RX`)
- [ ] T092 [US3] Implement DNS-free discovery `src/rupxd/discovery.c` (compiled seeds from `contrib/seeds/`, PEERS messages, peer-list import from file/QR; DNS seeds optional)
- [ ] T093 [US3] Re-inject still-valid transactions from disconnected blocks on reorg in `src/rupxd/mempool.c` and flag conflicted payments `FAILED` in `src/rupx-cli/paystate.c`
- [ ] T094 [US3] Add CLI `send --offline --export=qr|file|sms` and `import <file|qr>` in `src/rupx-cli/main.c`

**Checkpoint**: US3 passes quickstart §3 and §4 independently.

---

## Phase 6: User Story 4 - Protect savings and family wealth (Priority: P2)

**Goal**: Joint (k-of-n), 2-of-3 escrow, inactivity inheritance, HTLC atomic swaps.

**Independent Test**: quickstart §5.

### Tests for User Story 4 ⚠️

- [ ] T095 [P] [US4] Write `tests/vectors/scripts_arrangements.hex` covering every spend path of the templates in data-model.md (owner, k-of-n, before/after CSV, HTLC claim/refund)
- [ ] T096 [P] [US4] Write integration test `tests/integration/test_arrangements.sh`

### Implementation for User Story 4

- [ ] T097 [US4] Write `SPEC.md` §7 partially-signed transaction format for multi-party signing over QR/file
- [ ] T098 [US4] Implement partially-signed transactions `src/rupx-cli/pst.c`
- [ ] T099 [US4] Implement arrangement templates `src/rupx-cli/templates.c` (joint, escrow, inheritance, HTLC)
- [ ] T100 [US4] Implement inheritance refresh scheduler and plain-language UI warning `src/rupx-cli/inherit.c` (R-6)
- [ ] T101 [US4] Implement atomic-swap commands (SHA-256 hash locks compatible with Bitcoin-family HTLCs) `src/rupx-cli/swap.c`

**Checkpoint**: US4 passes quickstart §5 independently.

---

## Phase 7: User Story 5 - Run a node on almost any device (Priority: P2)

**Goal**: Pi full node, phone light client, MCU tx/script validation.

**Independent Test**: quickstart §6 plus Pi benchmark.

### Tests for User Story 5 ⚠️

- [ ] T102 [P] [US5] Write bare-metal harness `tests/mcu/main.c` running tx/sighash/script vectors over semihosting, printing `ALL VECTORS PASS`
- [ ] T103 [P] [US5] Write light-client integration test `tests/integration/test_light.sh` (headers + Merkle proof verifies own payment)

### Implementation for User Story 5

- [ ] T104 [US5] Make crypto/VM/core freestanding under `RUPX_MCU` (no malloc, no stdio, no RandomX) in `lib/*/CMakeLists.txt`
- [ ] T105 [US5] Run MCU harness on QEMU `netduinoplus2` in `.github/workflows/ci.yml`
- [ ] T106 [P] [US5] Add RP2040 build `tests/mcu/rp2040/CMakeLists.txt`
- [ ] T107 [US5] Implement light mode `src/rupxd/light.c` (headers + AuxPoW proofs, RandomX light-mode PoW, `getmerkleproof` RPC)
- [ ] T108 [P] [US5] Add Android NDK build of light client `contrib/android/build.sh`
- [ ] T109 [P] [US5] Add Raspberry Pi 4 benchmark `tests/bench/pi_bench.sh` (block validation < 2 s; keeps pace — SC-006)

**Checkpoint**: US5 passes quickstart §6 independently.

---

## Phase 8: User Story 6 - Verify everything, trust no one (Priority: P2)

**Goal**: Reproducible signed releases, takedown-proof distribution, spec sufficient for reimplementation, Shariah rationale.

**Independent Test**: quickstart §8; second implementation agrees on all tx vectors.

### Tests for User Story 6 ⚠️

- [ ] T110 [P] [US6] Write independent Python validator `tests/vectors/py/validate_tx.py` written from `SPEC.md` only; must agree with C on all tx/sighash/script vectors

### Implementation for User Story 6

- [ ] T111 [P] [US6] Write `docs/shariah-rationale.md` mapping no riba, no maysir, no gharar, and mining-only issuance to the enforcing rules and tests
- [ ] T112 [US6] Add Guix reproducible build `contrib/guix/` (`guix-build` script and manifests)
- [ ] T113 [US6] Add release attestation tooling `contrib/release/verify-sigs.sh` (≥ 3 independent signers, matching hashes)
- [ ] T114 [P] [US6] Add distribution tooling `contrib/distribution/` (torrent + IPFS publishing of binaries, `SPEC.md` and chain bundles; onion mirror instructions)

**Checkpoint**: US6 passes quickstart §8 independently.

---

## Phase 9: User Story 7 - Long-term security without new coins (Priority: P3)

**Goal**: Monero merge-mining and difficulty resilience to hashrate shocks.

**Independent Test**: quickstart §7; AuxPoW vectors from real Monero stagenet blocks.

### Tests for User Story 7 ⚠️

- [ ] T115 [P] [US7] Build AuxPoW vectors `tests/vectors/auxpow.hex` from Monero stagenet blocks carrying merge-mining tag 0x03 (valid, wrong commitment, stale seed beyond 2,112-block reuse cap)
- [ ] T116 [P] [US7] Write simulator scenario `tests/sim/scenarios/hashrate-drop-90.c` (SC-008: mean block time within 20% of 120 s within 100 blocks)

### Implementation for User Story 7

- [ ] T117 [US7] Verify merge-mining tag format and seed-hash handling against current Monero source before implementing; record findings in `specs/001-rupx-protocol-v1/research.md` R-2
- [ ] T118 [US7] Implement AuxPoW verification `lib/rupx-crypto/auxpow.c` (Monero header blob, coinbase tx, coinbase branch, tag branch, seed hash, reuse cap)
- [ ] T119 [US7] Implement merge-mining RPC (`createauxblock`/`submitauxblock`) for pools/P2Pool in `src/rupxd/auxrpc.c`

**Checkpoint**: US7 passes quickstart §7 independently.

---

## Phase 10: Polish & Cross-Cutting Concerns

- [ ] T120 Write `SPEC.md` §8 and implement version-bits soft-fork deployments `lib/rupx-core/versionbits.c` with tests `tests/unit/test_versionbits.c` (5,040-block windows, 90% threshold, timeout)
- [ ] T121 [P] Run fuzz campaigns ≥ 10⁹ inputs per parser with zero crashes and record results in `docs/fuzzing.md` (SC-009)
- [ ] T122 [P] Audit `SPEC.md` against implementation: every rule has a vector, every vector is referenced, in `docs/spec-coverage.md`
- [ ] T123 [P] Write constitution compliance review checklist `docs/review-checklist.md` and run it over the codebase (no admin keys, checkpoints, oracles, value-creating opcodes)
- [ ] T124 Run all quickstart.md scenarios end to end and record results in `docs/validation-report.md`
- [ ] T125 Launch public testnet ≥ 3 months with seeds in `contrib/seeds/testnet.txt` and operator guide `docs/testnet.md` (SC-010)
- [ ] T126 Commission independent security audit and resolve all critical findings, tracked in `docs/audit.md` (SC-010)
- [ ] T127 Publish code, reproducible binaries and genesis time ≥ 30 days before mainnet; mine genesis with `contrib/genesis/make_genesis.c` on launch day (human-run step)

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: none.
- **Foundational (Phase 2)**: depends on Setup; blocks all stories. Within it: spec + vectors (T014–T019) → tests → implementation.
- **US1, US2, US3 (P1)**: after Foundational; independent of each other. US3's `FAILED` flagging (T093) touches `paystate.c` from US1 (T069) — do US1 first or coordinate.
- **US4, US5, US6 (P2)**: after Foundational. US4 builds on US1 wallet (T064–T070). US5 light mode (T107) reuses US7 AuxPoW proofs when present but works with standalone PoW alone.
- **US7 (P3)**: after Foundational; independent.
- **Polish (Phase 10)**: after all desired stories; T125–T127 are strictly last and ordered.

### Within Each User Story

- Vectors and tests first, confirmed failing.
- Library code before daemon/CLI wiring.
- Story checkpoint must pass before marking the story done.

### Parallel Opportunities

- Setup: T003–T012 in parallel.
- Foundational: test-writing tasks marked [P] in parallel once their SPEC.md section exists.
- US3 transport plugins T083–T090 are fully parallel (separate files).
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
