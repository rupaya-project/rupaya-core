# Implementation Plan: Rupaya (RUPX) Protocol v1

**Branch**: `001-rupx-protocol-v1` | **Date**: 2026-11-29 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `/specs/001-rupx-protocol-v1/spec.md`

## Summary

Build a clean-room, money-only, fixed-supply proof-of-work cryptocurrency. A written protocol
specification (`SPEC.md`) with test vectors is the authority; a portable C99 reference
implementation follows it. Five units: `rupx-crypto`, `rupx-vm` (≈40-opcode loop-free script VM),
`rupx-core` (pure consensus), `rupx-transport` (capability-declaring transport plugins), and
`rupxd` (the node daemon: storage, mempool, peers, RPC; called "rupx-node" in early design), plus a reference CLI wallet. RandomX PoW, standalone or
merge-mined with Monero; 2-minute blocks; flat 2-year fair mint to exactly 100,000,000 RUPX;
silent-payment stealth addresses; internet + offline transports at launch.

## Technical Context

**Language/Version**: C99 (core, VM, crypto wrappers — freestanding-capable); C99 + POSIX for
node, transport, wallet. A second implementation (Rust) is a later, separate feature.

**Primary Dependencies** (vendored, pinned, no network fetch at build):
- libsecp256k1 (BIP340 Schnorr, ECDH for silent payments, `secp256k1_tagged_sha256`)
- A pinned, audited standalone SHA-256 (plain and double SHA-256); no home-grown primitives
- RandomX reference library (PoW; node-side only — not built for microcontrollers)
- LMDB (UTXO set and indexes; crash-safe copy-on-write)
- libqrencode (QR encode, wallet only); QR decode delegated to platform camera apps / zbar
- Tor and I2P used as external daemons (SOCKS5 / SAM); obfuscation via external Tor
  pluggable-transport binaries (obfs4, webtunnel) — never reimplemented

**Storage**: Append-only block files (fsync on write) + LMDB for UTXO set, block index, and
silent-payment tweak index. State is rebuildable by re-validating block files.

**Testing**: Minimal in-tree C test runner; hex test-vector files under `tests/vectors/`;
libFuzzer + AFL++ harnesses; ASan/UBSan; deterministic network simulator with virtual clock;
QEMU + real-hardware runs for the microcontroller target.

**Target Platform**: Linux (x86_64, ARM64, ARMv7), macOS, Android (NDK, light wallet);
core+VM also on bare-metal Cortex-M4 (e.g. STM32F4) and RP2040. Windows is deferred to after v1
(needs a socket/RPC portability shim); core+VM already build anywhere with a C99 compiler.

**Project Type**: Protocol specification + C library set + daemon + CLI wallet.

**Performance Goals**: Full node keeps pace on a Raspberry Pi 4 (4 GB); block validation
< 2 s on that device; PoW verify in RandomX light mode; standard tx ≤ 200 bytes.

**Constraints**: Deterministic consensus; no heap use in core/VM beyond caller-supplied buffers;
max block 1 MB serialized; max script 520 bytes per push / 10,000 bytes per script; VM budget
fixed per input; works fully offline for signing.

**Scale/Scope**: ≈525,600 blocks in the mint window; v1 targets up to ~10 tx/s sustained.

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Check | Status |
|---|---|---|
| I. No Rulers | No admin/alert keys, no checkpoints, no blacklist; seeds are hints only; merge-mining optional | PASS |
| II. Shariah by Construction | VM has no value-creating, oracle, or randomness opcodes; issuance only in coinbase | PASS |
| III. Fixed Supply, Fair Mint | Schedule in research.md R-1; supply-cap test in CI; unspendable genesis | PASS |
| IV. Spec Is Law, Minimal & Portable | `SPEC.md` + vectors precede code; core/VM C99 freestanding; MCU build in CI | PASS |
| V. Test-First Consensus | TDD order in phases; fuzzing, sim, testnet ≥3 months, audit gates | PASS |
| VI. Resilience Over Convenience | Single envelope; capability-declaring plugins; ≤200 B tx fits QR + 2 SMS | PASS |

Post-design re-check (after Phase 1): PASS — no violations; Complexity Tracking empty.

## Project Structure

### Documentation (this feature)

```text
specs/001-rupx-protocol-v1/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/
│   ├── wire-format.md
│   ├── vm-opcodes.md
│   └── transport-plugin.md
└── tasks.md             # produced by /speckit-tasks
```

### Source Code (repository root)

```text
SPEC.md                      # normative protocol specification
docs/shariah-rationale.md    # principle → enforcing rule mapping
lib/
├── rupx-crypto/             # hashes, Schnorr, silent payments, RandomX + AuxPoW checks
├── rupx-vm/                 # script interpreter
├── rupx-core/               # tx/block validation, issuance, difficulty, chain selection
└── rupx-transport/          # envelope codec + plugins (tcp, socks5, pt, qr, sms, file, lan, bt)
src/
├── rupxd/                   # node daemon (storage, mempool, peers, RPC)
└── rupx-cli/                # reference wallet + node control
vendor/                      # secp256k1, randomx, lmdb, qrencode (pinned)
tests/
├── vectors/                 # normative test vectors (referenced by SPEC.md)
├── unit/
├── fuzz/
├── sim/                     # deterministic multi-node network simulator
└── mcu/                     # bare-metal harness running vectors on Cortex-M / RP2040
contrib/
├── guix/                    # reproducible build manifests
└── seeds/                   # seed peer lists (clearnet, onion, i2p)
```

**Structure Decision**: Libraries under `lib/` keep each unit independently buildable and
testable; `rupx-core` and `rupx-vm` link only `rupx-crypto` (and never RandomX on MCU builds).
Executables under `src/` are the only code doing I/O.

## Delivery Phases (input to /speckit-tasks)

1. **Spec & vectors** — `SPEC.md` sections for encoding, tx, script, block, issuance,
   difficulty, envelope; hex test vectors; Shariah rationale draft.
2. **Crypto + VM** — wrappers and interpreter, test-first against vectors; fuzz harnesses; MCU build.
3. **Core** — tx/block validation, issuance schedule + supply-cap test, LWMA, chain selection,
   AuxPoW verification.
4. **Node** — storage, mempool, TCP peers, peer exchange, RPC; crash-recovery tests.
5. **Transports** — SOCKS5 (Tor), SAM (I2P), PT launcher, file bundle, LAN discovery, QR, SMS
   gateway, Bluetooth (BlueZ).
6. **Wallet** — keys/mnemonic, silent payments send/scan, multisig, escrow, inheritance, HTLC,
   three-state payment display.
7. **Simulation & hardening** — partition/rejoin/double-spend scenarios, fuzz campaigns ≥10⁹
   inputs per parser, hashrate-shock difficulty tests.
8. **Launch** — reproducible builds, multi-signer releases, public testnet ≥3 months, audit,
   30-day mainnet announcement, genesis.

## Complexity Tracking

No constitution violations to justify.
