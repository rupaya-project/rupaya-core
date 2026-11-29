# Contributing to Rupaya (RUPX)

Read [the constitution](.specify/memory/constitution.md) first. It overrides everything here.

## Non-negotiable rules

- **No rulers.** Never add an admin key, alert key, pause/freeze, blacklist, reversal,
  checkpoint, or any privileged party. Never add a consensus dependency on DNS, rupaya.io,
  an app store, a cloud provider, or one organisation.
- **Shariah by construction.** Nothing may create coins outside the mint schedule, pay yield,
  read external data (oracles), or depend on randomness for payouts.
- **Fixed supply.** 100,000,000.00000000 RUPX, issued over blocks 1–525,600, then zero forever.
- **No home-grown cryptography.** Use the vendored, pinned, audited libraries in `vendor/`.

## Quality gates for every change

1. **Spec first.** Any change to consensus or VM rules updates, in the same change:
   - `SPEC.md`,
   - its test vectors in `tests/vectors/`,
   - `docs/shariah-rationale.md`.
2. **Test first.** Consensus and VM code is written test-first: the test or vector exists and
   fails before the implementation lands.
3. **Second-developer review.** Every change is reviewed by at least one developer other than
   the author before merge.
4. **CI must pass:** unit tests, spec vectors, ASan/UBSan, fuzz smoke runs, the microcontroller
   cross-compile, and the supply-cap test.
5. **Layering.** `rupx-core` and `rupx-vm` link only `rupx-crypto`. They do no I/O and no heap
   allocation beyond caller-supplied buffers. `rupx-transport` and `rupxd` may evolve freely
   but must never be required by core or VM.

## Build

```bash
cmake --preset default && cmake --build --preset default && ctest --preset default
```

Sanitizers: use the `asan` and `ubsan` presets. Microcontroller: use the `mcu` preset (needs
`arm-none-eabi-gcc`).

## Style

C99, formatted with `.clang-format`. Code is warning-free under `-Wall -Wextra -Werror -pedantic`.
