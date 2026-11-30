# Research & Decisions: Rupaya (RUPX) Protocol v1

Format: Decision / Rationale / Alternatives considered.

## R-1 Issuance schedule

- **Decision**: Blocks 1–525,600 pay 19,025,875,190 paisa each; block 525,600 additionally pays
  the 136,000-paisa remainder. Total = 10¹⁶ paisa = 100,000,000 RUPX exactly. Height 0 (genesis)
  pays nothing and its coinbase is unspendable. Height > 525,600: subsidy 0. Coinbase maturity:
  180 blocks (6 h).
- **Rationale**: Flat rate gives no advantage to early miners; exact integer schedule removes all
  rounding ambiguity (verified: 19,025,875,190 × 525,600 + 136,000 = 10¹⁶).
- **Alternatives**: Halvings (reward early adopters — rejected as unfair); decaying curve
  (more complex, same objection).

## R-2 Proof of work and merge-mining

- **Decision**: RandomX. Two valid PoW forms, one shared difficulty:
  1. *Standalone*: RandomX hash of the RUPX header, key = hash of block at
     `h − (h mod 2048) − 64` (Monero-style seed schedule).
  2. *Merge-mined (AuxPoW)*: a Monero block whose coinbase `tx_extra` carries a merge-mining tag
     (tag 0x03: depth + Merkle root) committing to the RUPX header hash; proof carries the Monero
     header blob, coinbase tx, coinbase Merkle branch, tag Merkle branch, and RandomX seed hash.
     Its RandomX hash is compared with the RUPX target. A seed hash may be reused for at most
     2,048 + 64 RUPX blocks (Tari-style cap, preventing miner-chosen stale keys).
- **Rationale**: Same algorithm and hash space ⇒ one difficulty, simple. Merge-mining gives
  Monero-scale CPU hashrate post-issuance at no new-coin cost (FR-018, US-7).
- **Alternatives**: SHA-256 (ASIC-dominated, unfair); separate per-algo difficulty like Tari
  (unnecessary with a single algorithm).

- **Findings (T122, checked 2026-11-30 against Monero `master` and P2Pool `master`, then against
  Monero mainnet block 3,000,000).**
  - *Merge-mining tag* (`src/cryptonote_basic/tx_extra.h`, `add_mm_merkle_root_to_tx_extra`):
    tx_extra field `0x03`, a length byte (= varint size + 32), a varint `depth`, a 32-byte
    `merkle_root`. `depth` is not a tree depth: bits 0–2 hold `n_bits − 1`, the next `n_bits` bits
    `n_aux_chains − 1`, then a 32-bit `nonce` (`encode_mm_depth` / `decode_mm_depth` in
    `merge_mining.cpp`; P2Pool's MERGE_MINING.MD adds: higher bits reserved, zero).
  - *Aux-chain slot*: `SHA256(unique_id[32] || nonce u32 LE || 'm') `, first 4 bytes as u32 LE, mod
    `n_aux_chains` (`get_aux_slot`; `HASH_KEY_MM_SLOT = 'm'` in `cryptonote_config.h`). Pools brute-
    force the nonce so every chain has its own slot (P2Pool `find_aux_nonce`), so no slot is empty.
  - *Trees*: Monero's `tree_hash` (`src/crypto/tree-hash.c`) and P2Pool's `merkle_hash` build the
    same shape: raw leaves; with `cnt` the largest power of two ≤ n, the first `2·cnt − n` leaves
    stay, the rest are paired; then a binary tree. Nodes are `keccak(left || right)`. The aux-chain
    root sits in the tag; the block's transaction root covers the miner tx (first leaf) then the
    block's tx hashes.
  - *Keccak*: `cn_fast_hash` is original Keccak-256 (padding byte 0x01, `src/crypto/keccak.c`), not
    SHA3-256.
  - *Hashes*: miner tx (v2, RingCT type null) id = `keccak(keccak(prefix) || keccak(0x00) || 0³²)`
    (`calculate_transaction_hash`). Hashing blob = header (`major`, `minor`, `timestamp` varints,
    `prev_id[32]`, `nonce` u32 LE) || tx tree root || varint(tx count incl. miner tx)
    (`get_block_hashing_blob`). Block id = `keccak(varint(len(blob)) || blob)`.
  - *Seed*: `rx_seedheight(h) = h ≤ 2112 ? 0 : (h − 65) & ~2047`; the RandomX key is the block id at
    that height (`rx-slow-hash.c`).
  - *Ground truth*: from block 3,000,000's decoded fields, the reference reproduces its miner tx id
    `7f88a52a…dd1127f6` and block id `d29c51c4…8a92c69c`, and RandomX over the rebuilt hashing
    blob with seed `3c512c1a…0ba7d448` (block 2,998,272) meets its difficulty 308,739,704,685.
  - *Not available*: a public raw merge-mined block (p2pool.observer was down), so tagged vectors
    are built on block 3,000,000 with a tag added; the hashing they rely on is the part checked
    against the live chain above.

## R-3 Difficulty adjustment

- **Decision**: LWMA-1 (zawy12), window N = 72 blocks, T = 120 s. Timestamps must exceed
  median-time-past of the last 11 blocks; future-time limit 360 s (3 × T).
- **Rationale**: Per-block response handles merge-mining hashrate swings (SC-008); small FTL
  limits timestamp manipulation of LWMA. Recommended N ≈ 45·(600/T)^0.3 ≈ 73.
- **Alternatives**: Bitcoin 2016-block retarget (stalls small chains); EMA/ASERT (comparable;
  LWMA chosen for wide deployment track record on small RandomX/CryptoNote chains).

## R-4 Ledger, signatures, hashing

- **Decision**: UTXO model. BIP340 Schnorr over secp256k1 with x-only 32-byte keys. Tagged
  SHA-256 (BIP340-style tags `RUPX/tx`, `RUPX/wtx`, `RUPX/leaf`, `RUPX/node`, …). txid excludes
  witnesses. Merkle trees use RFC 6962-style domain separation (distinct leaf/node tags) and
  commit to leaf count, avoiding the duplicate-leaf ambiguity (CVE-2012-2459).
- **Rationale**: Proven, audited primitives; malleability-free txids (FR-015).
- **Alternatives**: Ed25519 (fine, but silent payments and HTLC interop are better trodden on
  secp256k1); account model (worse for offline verification).

## R-5 Stealth addresses

- **Decision**: Silent payments (BIP352 construction adapted to RUPX tagged hashes): address =
  (scan pubkey, spend pubkey); sender derives one-time output key from ECDH of its input keys and
  the scan key. Nodes optionally maintain a per-tx tweak index (33 B/tx) to serve light wallets.
- **Rationale**: Single reusable address, unlinkable outputs, no interaction, no extra on-chain
  data (FR-016).
- **Trade-off**: Light wallets must download tweaks (~33 B per eligible tx) or reveal their scan
  key to a server; the reference wallet downloads tweaks. Over tiny links, a wallet can be given
  its payments out-of-band (QR/file) by the payer.
- **Alternatives**: Monero-style per-tx public keys (+32 B/tx); BIP47 payment codes (needs a
  notification tx, linkable).

## R-6 Script VM

- **Decision**: Bitcoin-script-derived, loop-free, ≈40 opcodes (contracts/vm-opcodes.md).
  Checked signed 64-bit arithmetic (operands ≤ 8 bytes; overflow ⇒ fail). Budget: each input has
  50 + (witness bytes) units; opcode costs fixed; a signature check costs 50 when the signature is
  non-empty and 1 when empty (a 1-of-15 multisig — ~600 witness bytes, 1 real check + 14 empty —
  costs ~70 of a ~650 budget). Stack ≤ 1,000 items.
  Output templates: `PAY_KEY` (x-only key) and `PAY_SCRIPT` (32-byte tagged hash of a script
  revealed at spend time).
- **Rationale**: Well understood semantics, bounded execution (FR-012), tiny interpreter.
- **Inheritance note**: "Inactivity" is a relative timelock (CSV) from the output's creation. The
  owner proves activity by spending the output to a fresh inheritance output before the period
  ends; the reference wallet schedules this refresh. This is stated plainly in the wallet UI.

## R-7 Fees and spam

- **Decision**: Consensus: fee ≥ 0. Relay policy (default): ≥ 10 paisa per byte; mempool cap
  300 MB with lowest-feerate eviction. Max block 1,000,000 bytes.
- **Rationale**: Consensus-level fee floors cannot track price; policy floors are adjustable per
  node without a fork, and no central party sets them.

## R-8 Upgrades

- **Decision**: Version-bits soft forks: 5,040-block (7-day) signalling windows, 90% threshold,
  each deployment has a timeout after which it fails. Nodes always choose whether to run it.
- **Rationale**: FR-021; no key or body can force activation.

## R-9 Transports

- **Decision**:
  - TCP: default P2P, port 7865 (mainnet), 17865 (testnet).
  - Tor: SOCKS5 to a local tor daemon; onion services advertised via peer exchange.
  - I2P: SAM v3 to a local router.
  - Disguised traffic: launch external Tor pluggable-transport binaries (obfs4, webtunnel) via the
    PT 1.0 managed-proxy protocol.
  - QR: single QR (≤ version 10, 8-bit, ECC-M: 213 B capacity) for a tx; animated QR with fountain-coded frames for
    larger payloads.
  - SMS: binary concatenated SMS (134 B/segment with UDH) to gateway nodes; gateway nodes use a
    GSM modem via AT commands. Gateways are untrusted (they can drop, never alter — all
    payloads are signed).
  - File/USB: `.rupxb` bundle = sequence of envelopes + index.
  - Wi-Fi/LAN: UDP multicast discovery + TCP on local networks, hotspots, and ad-hoc mesh.
  - Bluetooth: RFCOMM via BlueZ on Linux; mobile Bluetooth/Wi-Fi-Direct mesh lives in mobile
    wallets (separate feature) using the same envelope.
- **Rationale**: Reuse proven anti-censorship tools rather than reimplementing them.

## R-10 Peer discovery

- **Decision**: Seeds compiled in (clearnet, onion, I2P), peer-exchange messages, importable
  peer-list files/QR, optional DNS seeds. No component requires DNS.

## R-11 Light clients and microcontrollers

- **Decision**: Light clients sync headers (+ AuxPoW proofs ≈ 600 B per block), verify PoW in
  RandomX light mode (256 MiB), and verify payments via Merkle proofs. MCU builds include
  `rupx-crypto` (without RandomX), `rupx-vm`, and the transaction-validation part of `rupx-core`;
  they validate transactions and scripts, not PoW.
- **Initial sync**: No checkpoints are allowed (constitution I), so every node verifies every
  header's PoW. Full nodes and light clients verify headers in parallel across all cores in light
  mode, persist progress, and resume after interruption; target SC-011. A sampling scheme
  (FlyClient-style) is a possible later, non-consensus optimisation for very weak devices.
- **Rationale**: RandomX needs ≥256 MiB, impossible on MCUs; tx/script validation is the part
  that matters for hardware wallets and offline verifiers.

## R-12 Reproducible builds and releases

- **Decision**: GNU Guix manifests (as used by Bitcoin Core); releases require ≥3 independent
  signers attesting identical hashes; distributed via torrent, IPFS, onion, and file bundles.

## R-13 Wallet keys

- **Decision**: BIP39 24-word mnemonic; hierarchical derivation of scan/spend keys under a
  RUPX-specific purpose path. Wordlists in BIP39's published languages initially; additional
  languages (e.g. Arabic, Urdu, Bahasa) are a later wallet feature.
