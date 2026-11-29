# Vendored dependencies

All third-party code Rupaya builds against lives here, pinned to an exact upstream commit.
Builds never fetch code from the network. Upgrading a dependency is a reviewed change that
updates this file (constitution: vendored, pinned, audited libraries only).

| Directory | Project | Upstream | Tag | Commit | License | Used for |
|---|---|---|---|---|---|---|
| `secp256k1/` | libsecp256k1 | https://github.com/bitcoin-core/secp256k1 | v0.6.0 | `0cdc758a56360bf58a851fe91085a327ec97685a` | MIT | BIP340 Schnorr, ECDH (silent payments), `secp256k1_tagged_sha256`, SHA-256 |
| `randomx/` | RandomX | https://github.com/tevador/RandomX | v1.2.1 | `102f8acf90a7649ada410de5499a7ec62e49e1da` | BSD-3-Clause | Proof of work (node only, never in MCU builds) |
| `lmdb/` | LMDB (`libraries/liblmdb` only) | https://github.com/LMDB/lmdb | LMDB_0.9.33 | `3a29a24777c82a0165de813ae696a5068b5add30` | OpenLDAP Public License 2.8 | UTXO set and block index (node only) |
| `trezor-crypto/` | trezor-firmware `crypto/` (subset) | https://github.com/trezor/trezor-firmware | core/v2.13.1 | `4289e23b317e98ab6a5e8237723e0cd57f44934c` | MIT | BIP39 + English wordlist, SHA-512, HMAC, PBKDF2, ChaCha20-Poly1305 (wallet only) |
| `qrencode/` | libqrencode | https://github.com/fukuchi/libqrencode | v4.1.1 | `715e29fd4cd71b6e452ae0f4e36d917b43122ce8` | LGPL-2.1-or-later | QR encoding (wallet only) |

## SHA-256 source (task T003)

Plain and double SHA-256 come from libsecp256k1's own implementation, `secp256k1/src/hash_impl.h`,
rather than a separate download, via `secp256k1_sha256_initialize`, `_initialize_tagged`, `_write`,
`_finalize` and `_clear`. It is audited as part of libsecp256k1. It is an **internal**
file, not public API, so `lib/rupx-crypto/hash.c` includes it from this pinned commit only, and
any secp256k1 upgrade must re-check it. The bridge is `lib/rupx-crypto/sha256_vendor.c`, compiled
with vendor flags. Tagged hashes use the streaming internal function rather than the one-shot
public `secp256k1_tagged_sha256`, because the signature hash must be computed incrementally.

The ASan and fuzz presets build libsecp256k1 with `SECP256K1_ASM=OFF` (its x86-64 inline assembly
cannot be register-allocated under ASan at -O0); the portable C implementation is used there.

## Fetch and verification record (2026-11-29)

- Fetched by shallow `git clone --branch <tag>`; commit hashes above are `git rev-parse HEAD` of
  each clone. `.git` and `.github` directories were not copied.
- **Tag signatures were not verified** (no `gpg` on the fetching machine). Before testnet, a
  second developer MUST verify each tag signature or compare the commit hashes against an
  independent clone, and record the result here.
- libsecp256k1 built with schnorrsig, extrakeys and ECDH enabled and passed its own test suite;
  RandomX built (`randomx` target). LMDB and libqrencode are not yet built (first used in
  Phase 2 storage and US3 QR tasks).

## trezor-crypto subset (Phase 3)

Fetched by sparse checkout of `crypto/` only. Copied: `bip39.[ch]`, `bip39_english.c`, `sha2.[ch]`,
`hmac.[ch]`, `pbkdf2.[ch]`, `memzero.[ch]`, `consteq.[ch]`, `fault_handler.h`,
`fault_handler_noop.c`, `options.h`, `rand.h` (header only; nothing we call uses it),
`byte_order.h`, `chacha20poly1305/`, `LICENSE`, `AUTHORS`, and the test sources
`tests/test_check.c` and `tests/test_check_segwit.h` (only as the source of extracted vectors:
`tests/vectors/gen/extract_trezor.py`). Built with `USE_BIP39_CACHE=0` and vendor flags.

Not used: trezor's `segwit_addr.c`, because it enforces the 90-character segwit limit and RUPX
silent-payment addresses are ~119 characters (as BIP352 addresses are). bech32m is a checksum
encoding, not a cryptographic primitive, so `lib/rupx-crypto/bech32m.c` implements it directly and
is tested against the official BIP173/BIP350 checksum vectors extracted from trezor's tests.

## Licensing notes

- MIT, BSD-3-Clause and OpenLDAP 2.8 are permissive.
- **libqrencode is LGPL-2.1.** It is built as a shared library (`libqrencode`), so users can
  replace it with a modified build without relinking our code. Its CMakeLists predates CMake 4's
  minimum, so the build sets `CMAKE_POLICY_VERSION_MINIMUM=3.5`; no vendor file is changed. It is
  used only for QR output, never by consensus code.
