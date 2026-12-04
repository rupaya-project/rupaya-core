# Post-quantum savings: design

**Status:** approved section by section in design review, 2026-12-05. Next: implementation plan.
**Goal:** before genesis, give every user a way to hold coins that a quantum computer (or a new
classical attack on elliptic curves) cannot steal.

## Why now

On 2026-12-02 the NSA advised operators of national security systems to move to post-quantum
cryptography immediately, after frontier AI labs disclosed findings affecting some current
cryptographic systems. The public statements do not say which systems. Rupaya signs with BIP340
Schnorr on secp256k1, and every `PAY_KEY` output shows its public key from the moment it is
received, so a break of elliptic-curve cryptography would expose every coin at rest. Mainnet has
not launched, so adding a new output type now is a code change, not a fork.

## Decisions

| Question | Decision | Why |
|---|---|---|
| Algorithm | SLH-DSA-SHA2-128s (FIPS 205) only | Secure as long as SHA-256 is, which Rupaya already relies on. Lattice schemes rest on newer mathematics that the undisclosed findings might touch |
| How it enters consensus | New output type `PAY_PQ` (`0x03`) | The public key is 32 bytes, like a Schnorr key, so it fits the existing output format. The 7,856-byte signature is too big for the script engine's 520-byte items; lifting that limit would raise worst-case script memory from ~0.5 MB to ~10 MB and break the microcontroller builds |
| Wallet use | A post-quantum **savings** pocket next to the Schnorr **spending** pocket | Spending stays small enough for one QR code and two SMS; savings get the protection |
| Code | Clean-room C99 from FIPS 205 | Same rules as the rest of `rupx-crypto`: no heap, no I/O, runs on microcontrollers |
| Release signing | SLH-DSA-128s with our own tool instead of OpenSSH keys | The guidance puts software signing first; no new dependency |

**Out of scope:** post-quantum silent payments (no mature scheme exists), post-quantum
arrangements (joint, inheritance, escrow) and a post-quantum script opcode (later, by soft fork
through the reserved `OP_SUCCESSx` range), and any retirement of Schnorr coins.

## 1. Consensus (SPEC.md)

- **§1.5 Signatures (extended): SLH-DSA.** SLH-DSA-SHA2-128s as in FIPS 205 (n = 16, h = 63, d = 7, h′ = 9,
  a = 12, k = 14, lg w = 4, m = 30), **pure** mode with an **empty context**. Public key 32
  bytes, signature 7,856 bytes. Vectors: `tests/vectors/slhdsa.hex`, with a sample of NIST's
  ACVP vectors and our own.
- **§2.1 output types.** `0x03` `PAY_PQ`: payload = 32 raw bytes, an SLH-DSA-128s public key.
  Any other unknown type is still `OUTPUT_TYPE`.
- **§2.6 signature hash.** Unchanged in form; spent outputs of type `0x03` are committed like any
  other. The "exactly 64 bytes" rule becomes a rule of `PAY_KEY` and the script engine only.
- **§2.7 spending rule.** `PAY_PQ`: the witness MUST be exactly one item, a 7,856-byte SLH-DSA
  signature valid for the output's key over the 32-byte `sighash_i`; anything else is
  `INVALID_SIG`.
- **Coinbase.** Coinbase outputs may be `PAY_PQ`, so miners can be post-quantum from block 1.
- **§7.4 addresses.** Version 3: bech32m(hrp, `0x03 || key[32]`) → `PAY_PQ`, with the §9.1 hrps.
  Same length as a version 1 address.
- **Limits.** None change. The witness-item limit (10,000 bytes) and the 1 MB block hold; a block
  fits about 125 post-quantum spends.
- **Opcodes.** Unchanged, so `check_constitution.py` C1 passes untouched.
- Vectors for whole transactions go into `tests/vectors/tx_validate.hex` (valid spend, wrong key,
  one bit flipped, short and long signatures, wrong witness count), so the MCU jobs run them too.

## 2. The library

- `lib/rupx-crypto/slhdsa.c` with `include/rupx/slhdsa.h`, three calls:
  - `rupx_slhdsa_keygen(seed[48], pk[32], sk[64])`: seed = SK.seed ‖ SK.prf ‖ PK.seed;
  - `rupx_slhdsa_sign(sk, msg, len, sig[7856])`: deterministic (`opt_rand` = PK.seed);
  - `rupx_slhdsa_verify(pk, msg, len, sig)` → 0 or `RUPX_ERR_INVALID_SIG`.
- Built on the existing SHA-256. MGF1-SHA-256 (verify and sign) and HMAC-SHA-256 (sign only) are
  a few lines inside `slhdsa.c`, so consensus code does not depend on the wallet-only trezor
  subset.
- Verification uses under 4 KB of stack and runs in the MCU QEMU jobs (ARM Cortex-M4/M0, RISC-V,
  ESP32, ESP32-S3). Signing is measured on microcontrollers but not required there.
- Python reference in `tests/vectors/gen/rupx_ref.py`, checked against NIST ACVP vectors
  (download, approval needed at plan time), and used to generate our vectors.
- Tests: NIST and our vectors; a one-bit flip in signature, key or message is rejected; the
  vector counts are pinned (`spec_coverage`). A new `fuzz_slhdsa` harness. ASan and UBSan.
- `bench_device` records sign and verify times. Targets: verify under 10 ms on a Raspberry Pi,
  sign under 10 s on a low-end phone.

## 3. Wallet and keys

- **Keys from the same 24 words**, no new backup. For index i (u32 LE):
  `seed48 = first 48 bytes of ( H_"RUPX/pq-key"(seed ‖ i) ‖ H_"RUPX/pq-key2"(seed ‖ i) )`, then
  `keygen(seed48)`, where `seed` is the 64-byte BIP39 seed. Defined in SPEC §9 (wallet, not
  consensus), vectors in `tests/vectors/pq_keys.hex`.
- Each savings receive uses a fresh index. Restore scans indexes in order and stops after 20
  unused.
- `rupx-cli` commands:
  - `wallet savings`: savings balance;
  - `wallet savingsaddress`: a fresh version 3 address;
  - `wallet tosavings <amount|all>`: move from spending to savings;
  - `wallet send … --from savings`: spend post-quantum coins; change returns to savings. A
    savings-only spend has no Schnorr input, so (like arrangements, §7.4) it can pay version 1, 2
    and 3 addresses but not a silent-payment address; the wallet says so.
  - Plain `wallet send` spends only the spending pocket.
- Savings cannot pay offline: the signature is too big for QR or SMS. The wallet says so in
  words rather than failing.
- The fee preview shows the real cost: about 7.9 KB per savings input against about 100 bytes per
  Schnorr input.
- The Android wallet adds this in its milestone 3: a savings card, a "Move to savings" button,
  and an optional amount above which it suggests moving. Recorded in
  `2026-12-01-android-wallet-design.md`.

## 4. Releases, documents and rollout

- **Release signing.** `contrib/release/rupx-sign` (C, links `rupx-crypto`) signs and verifies
  `SHA256SUMS` with SLH-DSA-128s. `allowed_signers` holds `name hex-key` lines; a release still
  needs 3 or more signers. `attest.sh`, `verify-sigs.sh` and `test_release_sigs.sh` move off
  `ssh-keygen`. No release has been made, so nothing needs migrating.
- **`docs/shariah-rationale.md`** gains a section: protecting people's property (hifz al-mal)
  justifies offering the option. This change never freezes or retires Schnorr coins; any future
  retirement would need its own soft fork and its own rationale.
- **Constitution.** Unchanged. Principle VI's 200-byte limit still applies to a standard
  (Schnorr) payment; savings spends are bigger by design, and the rationale says so.
- **`tasks.md`** gains Phase 11 "Post-quantum savings", which must finish before the testnet
  (T132). The audit (T133) scope adds `slhdsa.c`. `docs/spec-coverage.md` and
  `docs/review-checklist.md` are updated.

## Milestones

One commit each, after normal + ASan + UBSan pass.

1. SPEC §1.5, Python reference, vectors and `slhdsa.c` with its tests, fuzz harness and MCU runs.
2. `PAY_PQ` in consensus: SPEC §2, §7.4, `tx_validate.hex` cases, validation code and tests.
3. Wallet and CLI: key derivation, savings pocket, integration test (mine to savings, move,
   spend from savings, restore from words).
4. Release signing, Shariah rationale, tasks, coverage, checklist and wallet-design update.

## Risks

- **Throughput.** A block of nothing but savings spends carries about 125 transactions (about 1
  per second). Acceptable for savings; everyday payments stay Schnorr.
- **Signing time on weak phones** could exceed the target; `bench_device` on real phones decides
  whether the app needs a progress screen.
- **A new primitive in consensus** must pass outside review and the T133 audit before testnet.
- **If SHA-256 itself were broken,** this design would not help, and neither would anything else
  in Rupaya; proof of work, Merkle trees and txids all rest on it.
