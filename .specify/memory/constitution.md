# Rupaya (RUPX) Constitution

## Core Principles

### I. No Rulers (NON-NEGOTIABLE)
The protocol MUST NOT contain any privileged key, party or switch. Specifically:
- No admin keys, alert keys, pause/freeze functions, blacklists, or transaction reversal.
- No hard-coded checkpoints that let any party override the most-work chain.
- No protocol-level identity, KYC, or account registration; an address is a key, not a person.
- No consensus-critical dependency on DNS, app stores, cloud providers, a single codebase,
  a single jurisdiction, or rupaya.io.
- The network MUST keep operating if every founding developer disappears.

Rationale: Rupaya must resist capture by any concentrated power — state, CBDC regime,
corporation, or cabal. Any control point is eventually pressured or captured.

### II. Shariah by Construction
The base layer MUST make prohibited mechanics impossible, not merely discouraged:
- No riba: no opcode, rule, or reward pays yield on held or locked coins.
- No maysir: no randomness-dependent payouts, oracles, or gambling primitives in the VM.
- No gharar: every rule, byte format, and the total supply MUST be fully specified, public,
  and independently verifiable.
- Coins are created only by mining work during the fair-mint window.
- A public Shariah rationale document MUST accompany the spec and be updated with every
  consensus change. There is no Shariah board; the community judges.

Rationale: Compliance enforced by construction cannot be revoked by a council or a fork of opinion.

### III. Fixed Supply, Fair Mint
- Total supply is exactly 100,000,000.00000000 RUPX (10^16 paisa). A consensus test MUST
  fail any build that can create more.
- Issuance is flat per block over exactly 525,600 blocks (2 years at 2-minute blocks), then zero
  forever; miners earn fees only thereafter.
- No pre-mine, developer fee, founder allocation, or token sale. Genesis is unspendable.
- Code, binaries, and genesis time MUST be published at least 30 days before launch.

Rationale: "For the people, by the people" requires that nobody starts ahead.

### IV. Spec Is Law, Code Is Minimal and Portable
- `SPEC.md` is the authority. Every byte format, opcode, and consensus rule MUST be defined
  there with test vectors before it is implemented.
- `rupx-core` and `rupx-vm` MUST be pure, deterministic C99 with no I/O, no heap growth
  beyond declared bounds, and no undefined behaviour; they MUST build for a 32-bit ARM
  microcontroller.
- The VM has no loops or jumps, a fixed per-opcode cost, and a hard per-script budget.
- New features are added only when needed (YAGNI). The base layer is money-only.

Rationale: Small, specified code can be audited, ported, and independently reimplemented.

### V. Test-First Consensus (NON-NEGOTIABLE)
- Consensus and VM code follows TDD: tests and spec test vectors are written and failing
  before implementation.
- All parsers (transaction, block, script, envelope) MUST be fuzzed continuously.
- Partition, rejoin, and cross-partition double-spend scenarios MUST pass deterministic
  network simulation before any release.
- Mainnet requires: ≥3 months public testnet and an independent security audit.

Rationale: Consensus bugs are irreversible once value is at stake.

### VI. Resilience Over Convenience
- All data travels in one transport-neutral envelope; transports are plugins that declare
  bandwidth, direction, and latency capabilities.
- Launch transports: TCP, Tor/I2P, obfuscated HTTPS/WebSocket, QR, SMS, USB/file bundle,
  Bluetooth/Wi-Fi mesh. LoRa, HF and satellite MUST be addable without core changes.
- A standard payment MUST fit one QR code and two binary SMS (≤200 bytes).
- Wallets MUST distinguish signed-offline, seen-by-network, and confirmed states.

Rationale: Rupaya must keep working through firewalls, shutdowns, and war.

## Technical Constraints

- Consensus: CPU-friendly RandomX proof of work, standalone or merge-mined with Monero;
  per-block LWMA difficulty; most-cumulative-work chain selection; 2-minute target blocks.
- Ledger: UTXO model; witness data excluded from txid; all amounts uint64 paisa with checked
  arithmetic.
- Privacy: stealth (silent-payment style) addresses by default; amounts public.
- Crypto: secp256k1 Schnorr, SHA-256, RandomX — vendored, pinned, audited upstream libraries only.
  No home-grown cryptographic primitives.
- Units: 1 RUPX = 10^8 paisa.
- Distribution: releases are reproducible builds, signed by multiple independent developers,
  and mirrored via torrent, IPFS, and onion services.

## Development Workflow & Quality Gates

- Every change to consensus or VM rules MUST update `SPEC.md`, its test vectors, and the
  Shariah rationale in the same change.
- Every change MUST be reviewed by at least one developer other than the author.
- CI MUST run: unit tests, spec test vectors, fuzz smoke runs, sanitizers (ASan/UBSan),
  microcontroller cross-compile of core+VM, and the supply-cap test.
- Non-consensus units (`rupx-transport`, `rupx-node`) MAY evolve freely but MUST NOT be
  required by `rupx-core` or `rupx-vm`.

## Governance

This constitution supersedes all other project practices. Amendments require a written
proposal, public review, and a version bump (MAJOR: principle removed or redefined;
MINOR: principle or section added or materially expanded; PATCH: clarifications).
Principles I, II and III MUST NOT be weakened by amendment. Protocol upgrades after launch
are soft forks activated by miner version-bit signalling and voluntary node adoption; no
person or body holds authority to force or block them. All reviews MUST check compliance
with this constitution.

**Version**: 1.0.0 | **Ratified**: 2026-11-29 | **Last Amended**: 2026-11-29
