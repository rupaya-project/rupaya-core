<p align="center">
  <img src="android/fastlane/metadata/android/en-US/images/icon.png" width="96" alt="Rupaya">
</p>

<h1 align="center">Rupaya (RUPX)</h1>

<p align="center">
  <b>Money for the people, by the people.</b><br>
  A proof-of-work cryptocurrency that follows Islamic finance principles by construction,
  written from scratch in portable C99.
</p>

<p align="center">
  <a href="https://github.com/rupaya-project/rupaya-core/actions/workflows/ci.yml"><img src="https://github.com/rupaya-project/rupaya-core/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MITNC--1.0-red.svg" alt="MITNC-1.0 license"></a>
  <img src="https://img.shields.io/badge/status-pre--mainnet-orange.svg" alt="Status: pre-mainnet">
</p>

---

> [!IMPORTANT]
> **Mainnet has not launched and no RUPX exist yet.** Before launch come a public testnet of at
> least three months, an independent security audit, and publication of the genesis time at
> least 30 days ahead. The code has **not been audited yet**. Do not use it to hold anything of
> value.

## Why Rupaya

Rupaya is built on six principles that the code enforces and the tests check
([constitution](.specify/memory/constitution.md)):

- **No rulers.** No admin keys, alert keys, pause, freeze, blacklist, reversal or checkpoints.
  No consensus dependency on DNS, a website, an app store or any one organisation. The network
  keeps running if every founding developer disappears.
- **Shariah by construction.** No coins outside the mint schedule, no interest or yield, no
  oracles, no randomness in payouts. Every consensus rule is justified in
  [docs/shariah-rationale.md](docs/shariah-rationale.md), and a test fails if one is missing.
- **Fixed supply, fair mint.** Exactly 100,000,000 RUPX, mined at the same flat reward on every
  block. No pre-mine, no founder allocation, no sale.
- **Spec is law.** [SPEC.md](SPEC.md) is normative. Where code and spec disagree, the code has a
  bug. A second validator in Python, written from the spec alone, checks the C one.
- **Test-first consensus.** Spec text and test vectors land before the code that implements them.
- **Resilience over convenience.** Payments can travel over TCP, Tor, I2P, pluggable transports,
  the local network, files, QR codes and SMS, so the network survives censorship and outages.

## At a glance

| | |
|---|---|
| Supply | 100,000,000 RUPX (10¹⁶ paisa), fixed forever |
| Issuance | 190.25875190 RUPX per block for blocks 1–525,600 (about two years), then zero |
| Block time | 120 s, difficulty retargeted every block (LWMA-1) |
| Proof of work | RandomX, CPU-friendly; optionally merge-mined with Monero |
| Signatures | BIP340 Schnorr over secp256k1, and SLH-DSA-SHA2-128s (FIPS 205) for post-quantum savings |
| Addresses | Silent payments: one reusable address, a fresh key on chain for every payment |
| Coinbase maturity | 180 blocks |
| Ports | mainnet 7865, testnet 17865, regtest 27865 |

## What is in this repository

- **`rupxd`**: the full node, or a headers-only light node with `-light`. It also hosts the
  mempool, the miner, a local RPC socket and an optional SMS gateway.
- **`rupx-cli`**: the command-line wallet and RPC client: 24-word wallets, silent payments,
  offline payments by file, QR or SMS, joint accounts, escrow, inheritance and swaps
  ([docs/arrangements.md](docs/arrangements.md)), and a post-quantum savings pocket.
- **Android wallet**: Kotlin and Jetpack Compose over the same C core, with a full node inside
  the app. Create, restore, receive, send, payment details, and mining on test networks while
  the phone charges. Ready for F-Droid ([contrib/fdroid](contrib/fdroid/README.md)).
- **Consensus libraries** (`rupx-crypto`, `rupx-core`, `rupx-vm`): no heap, no I/O, no clock and
  no randomness. They build and pass their vectors on Cortex-M, RISC-V and ESP32 targets.
- **Reproducible releases**: Guix builds and signed release manifests (`contrib/`).

## Quick start

You need a C99 compiler (gcc or clang), CMake 3.16 or newer, and Python 3 for the vector tools.

```bash
git clone https://github.com/rupaya-project/rupaya-core.git
cd rupaya-core
cmake --preset default && cmake --build --preset default && ctest --preset default
```

### Make a payment on a private test network

```bash
./build/src/rupxd/rupxd -regtest -datadir=/tmp/a &
node() { ./build/src/rupx-cli/rupx-cli -regtest -datadir=/tmp/a "$@"; }                        # the node
cli()  { ./build/src/rupx-cli/rupx-cli -regtest -datadir=/tmp/w -rpc=/tmp/a/rpc.sock "$@"; }  # a wallet

cli wallet create
node generate 181 "$(cli wallet mineaddress | sed -n 's/.*"mining_key":"\([^"]*\)".*/\1/p')"
cli wallet address           # your reusable address (rrupx1…)
cli send <address> 10        # pay someone
```

More: [mining](docs/mining.md), [the testnet](docs/testnet.md), and the full
[validation guide](specs/001-rupx-protocol-v1/quickstart.md), which walks through offline
payments, network partitions, arrangements, microcontrollers and reproducible builds.

### Android wallet

```bash
android/demo-regtest.sh start               # optional: a local test chain the emulator can join
(cd android && gradle :app:installDebug)    # needs the Android SDK, NDK r27c and Gradle 8.14
```

## Repository layout

| Path | Contents |
|---|---|
| `lib/rupx-crypto` | hashes, Schnorr, SLH-DSA, encodings (consensus) |
| `lib/rupx-core` | transactions, blocks, validation, subsidy, difficulty (consensus) |
| `lib/rupx-vm` | the script engine (consensus) |
| `lib/rupx-transport` | P2P envelopes, TCP, Tor and I2P proxies, pluggable transports, LAN, files, QR, SMS |
| `src/rupxd`, `src/rupx-cli`, `src/rupx-mobile` | the node, the CLI wallet, the bridge for mobile apps |
| `android/` | the Android wallet |
| `tests/` | unit tests, hex vectors and their Python reference, integration, fuzzing, microcontroller and simulation runs |
| `contrib/` | release signing, Guix builds, genesis tool, seeds, F-Droid recipe |
| `vendor/` | pinned third-party libraries: libsecp256k1, RandomX, LMDB, libqrencode, trezor-crypto |
| `website/` | the static project website, built from facts in this repository |

## Quality gates

Every change passes the normal, AddressSanitizer and UndefinedBehaviorSanitizer builds. Consensus
code is also fuzzed (`fuzz` preset) and run on microcontrollers under QEMU (`mcu*` presets).
Transaction vectors are checked by two independent implementations, and the SLH-DSA code is
checked against the NIST ACVP vectors.

## Contributing

Read [CONTRIBUTING.md](CONTRIBUTING.md) and the [constitution](.specify/memory/constitution.md)
first. Consensus changes start as spec text and failing test vectors. Open tasks are listed in
[specs/001-rupx-protocol-v1/tasks.md](specs/001-rupx-protocol-v1/tasks.md). The most useful help
right now is running a testnet node, fuzzing, and trying to break things.

## Security

Please report vulnerabilities privately to **hello@rupaya.io**, not in a public issue. The
protocol and the in-house SLH-DSA implementation (`lib/rupx-crypto/slhdsa.c`) are in scope for
the independent audit that must close before mainnet.

## License

Rupaya is released under the [MIT + NO CLAUDE license (MITNC-1.0)](LICENSE): MIT terms for
everyone except Anthropic, PBC and its affiliates. It is source-available, not OSI open source.
Copies published before this change stay under MIT. Vendored libraries in `vendor/` keep their
own licenses ([vendor/VENDOR.md](vendor/VENDOR.md)); the app's fonts are under the SIL Open Font
License ([android/FONTS.md](android/FONTS.md)).
