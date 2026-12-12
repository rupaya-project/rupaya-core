# Constitution review checklist

The constitution (`.specify/memory/constitution.md`) says every review MUST check compliance
with it. This is that check. Items marked **auto** are enforced by
`tests/docs/check_constitution.py`, which CTest runs as `constitution` on every build; the rest
need a person. Copy the manual items into each pull request that touches `lib/`, `src/rupxd/`
or `SPEC.md`, and tick them.

## I. No rulers

- [ ] **A1 auto**: no checkpoints, assume-valid hashes, alert/admin/master keys, freezes,
      blacklists, transaction reversal or kill switches in `lib/` or `src/`.
- [ ] **A2 auto**: no DNS lookups anywhere (discovery is DNS-free: seeds by IP, onion, I2P,
      LAN, bundles).
- [ ] **A3 auto**: no 32-byte constants (keys, hashes) in `rupx-core`, `rupx-vm` or `rupxd`.
- [ ] Manual: the change adds no identity, registration or account requirement, and no step
      that needs rupaya.io, an app store, a cloud provider or any one jurisdiction.
- [ ] Manual: the network would keep running unchanged if every founding developer vanished
      (no signer, server or decision only they hold).

## II. Shariah by construction

- [ ] **C1 auto**: the opcode set equals the reviewed list. A new opcode fails the check until a
      reviewer confirms it creates no value, pays no yield, reads no oracle and uses no
      randomness, then adds it to `REVIEWED_OPCODES`.
- [ ] **C1 auto**: the VM can only answer pass or fail; its API cannot write outputs or amounts.
- [ ] Manual: no rule rewards holding or locking coins (riba); no payout depends on chance or
      outside data (maysir); every new byte format and rule is in SPEC.md (gharar).
- [ ] Manual: a consensus change updates `docs/shariah-rationale.md` in the same change
      (the `rationale_complete` test catches a missing section, not a wrong argument).

## III. Fixed supply, fair mint

- [ ] **D1 auto**: `supply_cap` exists, is registered, and CI requires it.
- [ ] **D2 auto**: a vector proves genesis outputs are unspendable.
- [ ] Manual: no pre-mine, developer fee, founder allocation or sale, in code, genesis tool or
      release scripts.

## IV. Spec is law, code is minimal and portable

- [ ] **B1 auto**: `rupx-core` and `rupx-vm` use no I/O, clock, randomness, environment or heap
      (except `assemble.c`, block assembly for miners, which is left out of the MCU build).
- [ ] **B2 auto**: `rupx-core` and `rupx-vm` never link or include transport, node or wallet code.
- [ ] Auto (other tests): `spec_coverage` (every vector file named and pinned, every SPEC error
      tested), the MCU QEMU jobs (core and VM build and pass on 32-bit ARM, RISC-V and ESP32).
- [ ] Manual: the feature is needed now (YAGNI); the base layer stays money-only.

## V. Test-first consensus

- [ ] **E1 auto**: every untrusted parser has a fuzz harness (tx, block, script, envelope,
      merge-mining proof, PST, address, SLH-DSA verify); CI has fuzz, MCU and sanitizer jobs.
- [ ] **E2 auto**: partition and double-spend simulations exist.
- [ ] Manual: consensus tests and vectors were written, and failed, before the code.
- [ ] Manual: reviewed by at least one developer other than the author.

## VI. Resilience over convenience

- [ ] Manual: new data travels in the §6.1 envelope; new transports are plugins and need no
      core change.
- [ ] Manual: a standard payment still fits one QR code and two binary SMS (≤ 200 bytes;
      `test_standard_payment_size`; savings spends are larger by design; see the post-quantum
      section of the Shariah rationale).

## Review run: 2026-12-01, whole codebase at Phase 10

Automated: `check_constitution.py` reported **0 problems**. To prove it can fail, a probe file
in `lib/rupx-core/` with a `checkpoint_height` variable, `#include <stdio.h>`, a `rand()` call and
a 64-hex-digit string, plus an `OP_RANDOM` line in SPEC.md, produced 5 problems (A1, A3, B1 ×2,
C1); the probe was then removed.

Manual items, checked by reading the code:

| Item | Result |
|---|---|
| Identity / registration / central services | None. Addresses are keys; seeds are IPs, onions and I2P names in `contrib/seeds/`; no code names rupaya.io. |
| Founders vanish | Nothing depends on them at run time. Release signing (hash-based, SLH-DSA) needs ≥ 3 signers (`contrib/release/allowed_signers`), but nodes never check release signatures. |
| Riba / maysir / gharar | No yield or interest rule; no randomness or oracle in consensus (the VM reads only the transaction and its lock fields); every format is in SPEC.md. |
| Rationale updated with consensus changes | Yes, through §8 (this phase). |
| No pre-mine / fees / allocation | `contrib/genesis/make_genesis.c` pays an unspendable output; no address is hard-coded anywhere. |
| YAGNI / money-only | Yes. v1 has no deployments, so `rupxd` has no deployment table yet. |
| Test-first | Vectors came before code for every consensus section (git history per phase). |
| Second-developer review | Met for this change: the code was written with an AI assistant and reviewed by the project owner on 2026-12-01 before commit. Earlier phases had no separate review on record. Consensus code still needs review by outside developers before testnet (T132), as well as the independent audit (T133). |
| Envelope / plugins | All messages use §6.1; transports are plugins (`tests/sim/scenarios/new_transport.c`). |
| ≤ 200-byte payment | `test_standard_payment_size` passes. |

2026-12-11 Phase 11: automated 0 problems; manual items unchanged; SLH-DSA added to the T133 audit scope.
