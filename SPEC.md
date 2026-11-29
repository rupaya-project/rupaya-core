# Rupaya (RUPX) Protocol Specification

**Status**: Draft skeleton, v1 in progress. This document is normative. Where code and this
document disagree, this document is correct and the code has a bug.

The key words MUST, MUST NOT, SHOULD and MAY are used as in RFC 2119. Every rule is backed by
test vectors in `tests/vectors/`, named in the section that defines the rule. Every consensus
rule is also listed in [docs/shariah-rationale.md](docs/shariah-rationale.md).

Design inputs: `specs/001-rupx-protocol-v1/` (spec, research, data model, contracts).

## §1 Encoding

### §1.1 Fixed-width integers

`u8`, `u32`, `u64` are unsigned and little-endian.

### §1.2 Varint

A `varint` is an unsigned integer in 0 … 2⁶⁴−1, encoded as unsigned LEB128: seven value bits per
byte, least-significant group first, high bit set on every byte except the last.

A decoder MUST reject:

- `TRUNCATED`: input ends while the high bit of the last byte read is set.
- `NONMINIMAL`: the encoding is longer than necessary, i.e. it has more than one byte and its
  last byte is `0x00`.
- `OVERFLOW`: the value does not fit in 64 bits, i.e. a 10th byte other than `0x00` or `0x01`
  (so `0x00` there is caught as `NONMINIMAL`), or more than 10 bytes.

Every valid value therefore has exactly one encoding. Encoders MUST produce it.

### §1.3 Byte strings

`bytes` = `varint length || data[length]`. Each context that uses `bytes` sets a maximum length;
a longer length is invalid before any data is read.

### §1.4 Hashes

- `SHA256(m)`: FIPS 180-4 SHA-256.
- `SHA256d(m)` = `SHA256(SHA256(m))`.
- Tagged hash (BIP340 style), for an ASCII tag string `tag`:
  `H_tag(m) = SHA256(SHA256(tag) || SHA256(tag) || m)`.

Tags used by this protocol all begin `RUPX/` and are listed where they are used. Distinct tags
keep hashes from one context from being valid in another.

### §1.5 Signatures

BIP340 Schnorr signatures over secp256k1 with 32-byte x-only public keys and 64-byte
signatures, signing 32-byte messages. Verification is exactly BIP340 `Verify`.

Vectors: `tests/vectors/encoding.hex` (varint), `tests/vectors/hash.hex` (SHA-256, SHA-256d,
tagged), `tests/vectors/bip340.hex` (official BIP340 vectors)

## §2 Transactions

_To be written in T016._ Layout, txid/wtxid, output types, relative locks, signature hash,
validation rules.

Vectors: `tests/vectors/tx.hex`, `tests/vectors/sighash.hex`

## §3 Script VM

_To be written in T017._ Opcodes, costs, limits, success conditions.

Vectors: `tests/vectors/script_*.hex`

## §4 Blocks

_To be written in T018._ Header, Merkle tree, block hash, size limit, coinbase rules.

Vectors: `tests/vectors/block.hex`, `tests/vectors/merkle.hex`

## §5 Consensus

_To be written in T019._ Issuance schedule, proof of work (standalone and merge-mined),
difficulty adjustment, timestamps, chain selection.

Vectors: `tests/vectors/subsidy.hex`, `tests/vectors/lwma.hex`, `tests/vectors/auxpow.hex`

## §6 Envelope

_To be written in T020._ Message envelope, message types, network magics and ports.

Vectors: `tests/vectors/envelope.hex`

## §7 Partially-signed transactions

_To be written in T101._ Format for passing transactions between co-signers over QR or file.

## §8 Upgrades

_To be written in T125._ Version-bits soft-fork deployment.
