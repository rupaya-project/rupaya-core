# Rupaya (RUPX) Protocol Specification

**Status**: Draft skeleton, v1 in progress. This document is normative. Where code and this
document disagree, this document is correct and the code has a bug.

The key words MUST, MUST NOT, SHOULD and MAY are used as in RFC 2119. Every rule is backed by
test vectors in `tests/vectors/`, named in the section that defines the rule. Error names such
as `NONMINIMAL` are diagnostic: consensus depends only on whether data is valid or invalid.
Implementations SHOULD check rules in the order written so error names match the vectors. Every consensus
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

### §2.1 Layout

```text
version   varint
n_in      varint                      1 ≤ n_in ≤ 2,500
inputs    { prev_txid[32], prev_index varint, sequence varint } × n_in
n_out     varint                      1 ≤ n_out ≤ 2,500
outputs   { amount varint, type u8, payload } × n_out
locktime  varint
witnesses { n_items varint, { bytes } × n_items } × n_in   (one per input, no count)
```

The **base** serialization is everything before `witnesses`; the **full** serialization
includes them. A transaction MUST be parsed from exactly its full serialization: leftover bytes
are `TRAILING_DATA`. A full serialization larger than 1,000,000 bytes is `TX_TOO_LARGE`.

Parse rules (each violation names its error):

- `n_in` = 0 → `NO_INPUTS`; `n_out` = 0 → `NO_OUTPUTS`; either > 2,500 → `TOO_MANY`.
- `prev_index`, `sequence` > 2³²−1 → `RANGE`.
- `amount` > 10¹⁶ (the total supply in paisa) → `AMOUNT_RANGE`.
- Output `type` and `payload`:
  - `0x00` `PAY_KEY`: payload = 32 raw bytes, an x-only public key.
  - `0x01` `PAY_SCRIPT`: payload = 32 raw bytes, `H_"RUPX/script"(script)`.
  - `0x02` `NULL_DATA`: payload = `bytes`, length ≤ 80 (`TOO_LONG`); `amount` MUST be 0
    (`NULL_DATA_AMOUNT`). Provably unspendable.
  - any other type → `OUTPUT_TYPE`. (New output types require a hard fork.)
- Witness: `n_items` ≤ 100 (`TOO_MANY`); each item length ≤ 10,000 (`TOO_LONG`).
- `version` and `locktime` are any varint. All versions follow the rules in this document.

### §2.2 Coinbase form

A transaction is a **coinbase** if its first input's `prev_txid` is 32 zero bytes. A coinbase
MUST have exactly one input (`COINBASE_FORM`); its `prev_index` is the block height (checked in
§4), its `sequence` MUST be 0, and its witness MUST have at most 1 item of at most 100 bytes
(miner-chosen extra nonce). A non-coinbase input MUST NOT have an all-zero `prev_txid`
(`COINBASE_FORM`).

### §2.3 Identifiers

- `txid  = H_"RUPX/tx"(base serialization)`
- `wtxid = H_"RUPX/wtx"(full serialization)`

Changing a signature changes the `wtxid` but never the `txid`.

### §2.4 Relative locks (`sequence`, BIP68 style)

- Bit 31 set: no relative lock.
- Otherwise bit 22 selects the unit (0 = blocks, 1 = 512-second units) and bits 0–15 hold the
  value `v`. Other bits MUST be ignored.
- A block-based lock is satisfied when `height − h_spent ≥ v`, where `height` is the height of
  the block that includes the spending transaction and `h_spent` is the height of the block
  that created the spent output.
- A time-based lock is satisfied when `MTP(height − 1) − MTP(h_spent − 1) ≥ v × 512`, where
  `MTP(h)` is the median-time-past at height `h` (§5).

### §2.5 Absolute lock (`locktime`)

`locktime` = 0: no lock. `locktime` < 500,000,000: satisfied when `height ≥ locktime`.
Otherwise it is a Unix time, satisfied when `MTP(height − 1) ≥ locktime`.

### §2.6 Signature hash

For input `i`, with the outputs it spends `spent[0 … n_in−1]`:

```text
sighash_i = H_"RUPX/sig"( 0x00                                  sighash type ALL
                          || base serialization
                          || { amount varint, type u8, payload } for spent[0 … n_in−1]
                          || varint(i) )
```

Only `SIGHASH_ALL` exists in v1: a signature is exactly 64 bytes; any other length is
`INVALID_SIG`. Committing to every spent amount lets an offline signer or hardware wallet
verify the fee without the chain.

### §2.7 Spending rules

- `PAY_KEY`: the witness MUST be exactly one item, a 64-byte BIP340 signature valid for the
  output's key and `sighash_i`.
- `PAY_SCRIPT`: the last witness item is the script; `H_"RUPX/script"(script)` MUST equal the
  payload (`SCRIPT_HASH`); the script runs on the other items per §3.
- `NULL_DATA`: never spendable.

### §2.8 Validation in context

Given the outputs each input spends (from the UTXO set), the block height and MTPs:

- Every input spends an existing unspent output (`MISSING_INPUT`), no output twice in one
  transaction (`DUPLICATE_INPUT`).
- A coinbase output is spendable only at `height ≥ h_spent + 180` (`IMMATURE`).
- Σ spent amounts and Σ output amounts are computed with overflow checks; each MUST be
  ≤ 10¹⁶ (`AMOUNT_RANGE`); Σ outputs ≤ Σ spent (`OUTPUTS_EXCEED_INPUTS`). Fee = the difference.
- §2.4 and §2.5 locks are satisfied (`LOCKED`).
- Every input satisfies §2.7.

Vectors: `tests/vectors/tx.hex` (parse, txid, wtxid), `tests/vectors/sighash.hex`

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
