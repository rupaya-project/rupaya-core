# AGENTS.md: picking up work on Rupaya (RUPX)

Rupaya is a cryptocurrency "for the people, by the people" that follows Islamic principles. It
is written from scratch in C99. This file tells a new agent (or person) how the project works
and where things stand. Read it before touching anything.

## Read first, in this order

1. `.specify/memory/constitution.md`: overrides everything else, including this file.
2. `CONTRIBUTING.md`: the non-negotiable rules and quality gates.
3. `SPEC.md`: **spec is law.** Consensus code does what SPEC.md says, nothing more.
4. `specs/001-rupx-protocol-v1/tasks.md`: the master task list and what is still open.

## Rules that are never bent

- **No rulers:** no admin keys, pause, freeze, blacklist, reversal or checkpoints. No consensus
  dependency on DNS, a website, an app store or any one organisation.
- **Shariah by construction:** no coins outside the mint schedule, no yield, no oracles, and no
  randomness in payouts. Every consensus rule has a section in `docs/shariah-rationale.md`
  (the `rationale_complete` test enforces this).
- **Fixed supply:** 100,000,000 RUPX over blocks 1–525,600, then zero forever.
- **Layering:** `rupx-crypto`, `rupx-core` and `rupx-vm` (consensus) do no heap allocation, no
  I/O, no clock and no randomness, and must build for microcontrollers. `check_constitution.py`
  enforces this. Wallet and node code (`src/`) may use the heap and I/O.
- **Test first for consensus:** SPEC text and test vectors come first and must fail before the
  code lands. Every vector file is named in SPEC.md and its count is pinned in a test
  (`spec_coverage` checks `docs/spec-coverage.md`).
- **Crypto:** use the vendored libraries in `vendor/` (secp256k1, RandomX and others). The one
  in-house primitive is SLH-DSA (`lib/rupx-crypto/slhdsa.c`), written clean-room from FIPS 205
  and checked against NIST ACVP vectors. It is in the scope of the outside audit (T133).

## Layout

| Path | What it is |
|---|---|
| `lib/rupx-crypto` | hashes, Schnorr, SLH-DSA, encoding (consensus) |
| `lib/rupx-core` | transactions, blocks, validation, subsidy, difficulty (consensus) |
| `lib/rupx-vm` | the script engine (consensus) |
| `lib/rupx-transport` | P2P, envelopes, QR, SMS codec, bundles |
| `src/rupxd` | the node (full or `-light`), mempool, RPC, SMS gateway |
| `src/rupx-cli` | the command-line wallet, the only wallet today |
| `contrib/` | release signing (`rupx-sign`), Guix builds, genesis tool, Android NDK build script, seeds |
| `tests/` | `unit/`, `vectors/` (hex vectors plus the Python reference in `vectors/gen/`), `integration/` (shell, regtest), `fuzz/`, `mcu/` (QEMU device runs), `sim/`, `docs/` (document checks) |
| `docs/superpowers/` | design specs and implementation plans from AI-assisted work |

The Android wallet lives in `android/` (Kotlin and Compose over `src/rupx-mobile`, design
`docs/superpowers/specs/2026-12-01-android-wallet-design.md`). `contrib/android/build.sh` only
cross-compiles the node and CLI for phones.

## Build and test

```bash
cmake --preset default && cmake --build --preset default && ctest --preset default
```

- **Before any commit:** the normal, `asan` and `ubsan` builds must all pass:
  `cmake --build build && ctest --test-dir build -j6`, then the same for `build-asan` and
  `build-ubsan`. A full UBSan run takes about 10 minutes.
- **Known flakes:** under `-j6`, `test_daemons` and `test_transports` sometimes fail. Re-run them
  alone before you believe a failure.
- **Slow tests:** under UBSan, `test_arrangements` takes about 400 s (limit 900 s) and
  `test_savings` up to about 280 s (limit 600 s). Never raise a timeout silently: add a comment
  saying why, as `tests/CMakeLists.txt` does.
- **Spec-only validator:** `tests/vectors/py/validate_tx.py` is a second implementation written
  from SPEC.md alone. When you add a transaction vector, update its pinned count (currently
  `207/207`) in `tests/CMakeLists.txt`.
- **Python:** run it with `python3 -I`. Regenerate vectors with `tests/vectors/gen/gen_vectors.py`;
  never edit `.hex` files by hand.
- **Microcontrollers:** use the `mcu`, `mcu-m0`, `mcu-rv32`, `mcu-esp32` and `mcu-esp32s3`
  presets, run under QEMU (see `tests/mcu/run_qemu.sh` for how it finds QEMU and the
  cross-compilers). The RP2040 and ESP32-S3 images leave out the `pay_pq_*` vectors because they
  do not fit in RAM. The other targets run them. On 2026-12-12 this machine no longer had QEMU or
  the cross toolchains (they had lived in a temporary folder), so those quickstart rows fail with
  exit 127. Reinstall them before trusting a device run. The host build
  (`test_mcu_harness`) still runs the same checks and vectors on every ctest run.
- **Fuzzing:** `fuzz` preset. Never let a fuzz run write into `tests/fuzz/corpus/`; restore it
  with `git clean -fq tests/fuzz/corpus`.
- **Full check:** `tests/integration/run_quickstart.sh build` runs everything a release needs.
  Its offline QR step leaves `*.svg` files in the folder it runs from. Delete them and never
  commit them.
- **Unix sockets:** keep socket paths under 104 characters. Make scratch folders with
  `mktemp -d "${TMPDIR:-/tmp}/x.XXXX"`.

## Working conventions

- Commit only after the three builds pass. Commits are authored by the owner's account. Never
  add AI attribution (no `Co-Authored-By` lines for an assistant, no "generated with" notes).
- The public repo is `github.com/rupaya-project/rupaya-core`. Work has been done on `main` with
  the owner's consent. Do not push or open pull requests unless the owner asks.
- Downloads need the owner's explicit approval. Treat downloaded files, such as the NIST ACVP
  JSON, as untrusted.
- The owner writes in short messages and wants plain answers: what is done, what is left, and
  what risk remains.

## Where things stand (2026-12-18)

**Done:** phases 1–9 of the protocol, and phase 11, post-quantum savings (T135–T138):
- SLH-DSA-SHA2-128s (SPEC §1.5);
- the `PAY_PQ` output type 0x03 and version 3 addresses (§2, §7.4);
- savings keys from the same 24 words (§9.5);
- the wallet's savings pocket: `wallet savings`, `savingsaddress`, `tosavings`, `send … --from savings`;
- release signing with `contrib/release/rupx-sign` instead of OpenSSH;
- after the final review (166ba5e): a wallet never hands out more than 20 savings addresses
  past its highest paid one (SPEC §9.5, `test_savings_gap`), and `verify-sigs.sh` matches file
  names exactly.

**BasicSwap integration** (plan: `docs/superpowers/plans/2026-12-20-basicswap-integration.md`):
phase 1 done: `rupxd` swap watcher calls (`findoutputs`, `gettxout`, `getrawtransaction`,
`estimatefee`, `test_swap_rpc`) and per-swap keys (SPEC §7.2, `rupx-cli swap key`). Phase 2: the
RUPX side in Python is done (`contrib/basicswap/rupx_swap.py`, `test_swap_python`), but BasicSwap's
core hard-codes Bitcoin's HASH160 swap script and 20-byte key hashes, so it needs upstream changes
first. Asked in https://github.com/basicswap/basicswap/issues/948; no core work before they answer.

**Integration policy** (spec: `docs/superpowers/specs/2026-12-20-integration-policy-design.md`):
RUPX adapts at the edges, never in consensus. Done: deposit keys (SPEC §7.5,
`m/352'/7865'/0'/5'/i`, version 1 addresses, 1,000-key look-ahead): `rupx-cli wallet
depositaddress`, `wallet deposits [--paid]`, `wallet restore … --deposit-lookahead N`,
`test_deposits`. Next, in the spec's order: BasicSwap adaptor signatures (after
basicswap/basicswap#948 is answered), `rupx-walletd` when a tier-1 exchange is in view, the
TypeScript library when a consumer appears.

**Open, needing people or time** (tasks.md phase 10):
- **T126 fuzz campaign:** `fuzz_script`, `fuzz_tx`, `fuzz_block` and `fuzz_envelope` each ran
  10⁹ inputs with 0 crashes. `fuzz_address`, `fuzz_auxpow` and `fuzz_pst` never ran. Results
  are in `build-fuzz/campaign-table.md`; `docs/fuzzing.md` is not written yet.
- **T130:** onboarding check with at least 5 first-time users.
- **T131:** an outside party rebuilds the release with Guix and publishes matching hashes.
- **T132:** public testnet for at least 3 months.
- **T133:** independent security audit, including `slhdsa.c`.
- **T134:** publish the code 30 days or more before mainnet; mine genesis on launch day.

**Android wallet** (`android/`, merged 2026-12-19): create with a backup quiz, restore,
unlock, home, receive, send with a check screen, payment details, a choice of network
(mainnet stays off until genesis), and mining on test networks that pauses when unplugged,
hot, low on battery or without peers. A full node runs inside the app.
`android/demo-regtest.sh` runs a test chain on this computer for it. Build with system Gradle
8.14 (no wrapper) on **Java 17**: Homebrew's default Java (26) is too new for Gradle 8.14 and
fails with only the Java version as the error.

```bash
export JAVA_HOME=/usr/local/Cellar/openjdk@17/17.0.14/libexec/openjdk.jdk/Contents/Home
export ANDROID_HOME=$HOME/Library/Android/sdk
cd android && gradle :app:installDebug      # or :app:assembleRelease for the signed download
```

Release builds are signed with the owner's key in `~/.rupaya-release/` (backup: `~/Backups/rupaya-release-key/`,
password in the login Keychain as "Rupaya release keystore"). Without that folder they build
unsigned, as F-Droid wants. Every direct-download update must use the same key. Never commit
the key or its password. Android wallet 0.1.0 is GitHub release `v0.1.0` (pre-release,
testnet only), linked from the website's Wallets page. F-Droid is prepared
(`contrib/fdroid/README.md`); the testnet seed and the release tag are now in place.

**Testnet** (since 2026-12-19): the first seed node is the owner's VPS `ssh suaveleather`
(158.220.94.41:17865, in `contrib/seeds/testnet.txt`). It runs systemd services `rupxd-testnet`,
`rupx-miner-testnet` (4 threads, idle priority), and the explorer's live feed:
`rupx-feed-snapshot.timer` writes `/var/lib/rupx-feed/*.json` every minute and `rupx-feed`
serves it on 127.0.0.1:8787, published as `https://testnet.rupaya.io/explorer.json` by
the Cloudflare Tunnel `rupx-testnet-feed`. The VPS is shared with other services: keep the
node's CPU capped. The website is Cloudflare Pages project `rupaya`, deployed by hand with
`npx wrangler pages deploy website/dist --project-name rupaya --branch main`.

**Release 0.2.0** (2026-12-20): the Android app runs its node and miner in a foreground service
(`NodeService.kt`) with notifications for coins arriving, confirmed, sent and blocks found
(`Notes.kt`); nodes open their port with PCP/NAT-PMP (`src/rupxd/natpmp.c`, no UPnP) and advertise
their address only after a public peer has connected in; the desktop wallet builds for macOS,
Windows (MinGW, `lib/rupx-transport/include/rupx/os.h`) and Linux in `.github/workflows/release.yml`
(tag `v*` makes a draft release with SHA256SUMS and build-provenance attestations; the APK is signed
locally with the key above and uploaded by hand). Windows: LMDB map fixed at 2 GiB (shortcut in
`utxodb.c`, fix before mainnet); macOS/Windows builds are not Apple/Microsoft code-signed.

**Next piece of product work:** the savings pocket, QR scanning and payment
dates in the app.

**Known small debts** (logged, not urgent):
- The RPC socket write loop has no overall deadline. On Linux, accepted sockets are blocking.
- The QR export writes into the current folder.
- The scanner can miss a savings payment to a high key index that comes earlier in the same
  block than a lower one, until a rescan.
- `rupx_dest_output_type` maps unknown destinations to `PAY_SCRIPT`.
- After a chain switch the wallet can skip a payment in a block height it already scanned,
  until a rescan (seen on regtest with the Android app).
