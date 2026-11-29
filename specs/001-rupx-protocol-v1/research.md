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
