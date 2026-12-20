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

Two schemes, each signing 32-byte messages:

- **Schnorr.** BIP340 Schnorr signatures over secp256k1 with 32-byte x-only public keys and
  64-byte signatures. Verification is exactly BIP340 `Verify`.
- **SLH-DSA.** SLH-DSA-SHA2-128s as specified in FIPS 205 (n = 16, h = 63, d = 7, h′ = 9, a = 12,
  k = 14, lg w = 4, m = 30), used in **pure** mode with an **empty context**: the signed string is
  `M′ = 0x00 || 0x00 || M`. Public keys are 32 bytes (PK.seed ‖ PK.root) and signatures 7,856
  bytes. Verification is exactly FIPS 205 `slh_verify` with those parameters. It rests only on
  SHA-256, so it resists attacks on elliptic curves, including by quantum computers. Signers may
  sign deterministically or with fresh randomness; verifiers cannot tell and need not care.

Vectors: `tests/vectors/encoding.hex` (varint), `tests/vectors/hash.hex` (SHA-256, SHA-256d,
tagged), `tests/vectors/bip340.hex` (official BIP340 vectors), `tests/vectors/slhdsa_nist.hex`
(NIST ACVP SLH-DSA-SHA2-128s cases), `tests/vectors/slhdsa.hex` (keygen, deterministic signing,
and rejection of altered signatures, keys and messages)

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
  - `0x03` `PAY_PQ`: payload = 32 raw bytes, an SLH-DSA-SHA2-128s public key (§1.5).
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

Only `SIGHASH_ALL` exists in v1: a Schnorr signature is exactly 64 bytes and an SLH-DSA signature
exactly 7,856 bytes; any other length is `INVALID_SIG`. (Implementation note, not a rule: everything
before `varint(i)` is identical for every input, so hash it once per transaction and finish per
input. Hashing it afresh for each input makes validation quadratic: a 1 MB transaction with 2,500
inputs would hash about 2.8 GB.) Committing to every spent amount lets an offline signer or hardware
wallet verify the fee without the chain.

### §2.7 Spending rules

- `PAY_KEY`: the witness MUST be exactly one item, a 64-byte BIP340 signature valid for the
  output's key and `sighash_i`.
- `PAY_PQ`: the witness MUST be exactly one item, a 7,856-byte SLH-DSA signature (§1.5) valid
  for the output's key over the 32-byte `sighash_i`.
- `PAY_SCRIPT`: the last witness item is the script; `H_"RUPX/script"(script)` MUST equal the
  payload (`SCRIPT_HASH`); the script runs on the other items per §3.
- `NULL_DATA`: never spendable.

### §2.8 Validation in context

A non-coinbase transaction (a coinbase here is `COINBASE_FORM`; coinbases are checked in §4) is
valid for inclusion in a block at `height` if, checked in this order:

1. No output is spent twice by its inputs (`DUPLICATE_INPUT`).
2. Every input's output exists in the UTXO set (`MISSING_INPUT`). Unspendable `NULL_DATA`
   outputs never enter the UTXO set; one presented as spent is `OUTPUT_TYPE`. A coinbase
   output created at height 0 (genesis) is never spendable (`MISSING_INPUT`), even if presented.
3. A coinbase output is spent only at `height ≥ h_spent + 180` (`IMMATURE`).
4. Σ spent amounts ≤ 10¹⁶ and Σ output amounts ≤ 10¹⁶, computed without overflow
   (`AMOUNT_RANGE`); Σ outputs ≤ Σ spent (`OUTPUTS_EXCEED_INPUTS`). Fee = the difference.
5. The §2.5 absolute lock is satisfied (`LOCKED`).
6. For each input in order: its §2.4 relative lock is satisfied (`LOCKED`), then its §2.7
   spending rule holds (`INVALID_SIG`, `SCRIPT_HASH`, or a §3 error).

Vectors: `tests/vectors/tx.hex` (parse, txid, wtxid), `tests/vectors/sighash.hex`,
`tests/vectors/tx_validate.hex` (§2.4, §2.5, §2.7, §2.8)

## §3 Script VM

The VM runs once per `PAY_SCRIPT` input. It has no loops or jumps, so every script finishes in
time bounded by its length. It cannot read the chain, the clock, other outputs, randomness or
any outside data, and nothing in it can create coins.

### §3.1 Context

The VM receives only: the input's `sighash_i` (§2.6), the transaction's `locktime`, the input's
`sequence`, and the input's witness (§2.1). The last witness item is the **script**; the others
form the initial stack, in order, so the second-to-last item is on top. A witness with no items
has no script and is `SCRIPT_SIZE`.

### §3.2 Limits

| Limit | Value | Error |
|---|---|---|
| Script size | ≤ 10,000 bytes | `SCRIPT_SIZE` |
| Any stack item (initial or pushed) | ≤ 520 bytes | `PUSH_SIZE` |
| Stack + alt-stack items | ≤ 1,000 after every opcode | `STACK_SIZE` |
| IF nesting | ≤ 32 | `IF_DEPTH` |
| Budget | 50 + byte length of the input's serialized witness | `BUDGET` |

Each **executed** opcode costs 1, except a signature check (`CHECKSIG`, `CHECKSIGVERIFY`,
`CHECKSIGADD`) costs 50 with a non-empty signature and 1 with an empty one. Opcodes skipped in
an unexecuted IF branch cost nothing.

### §3.3 Pre-scan

Before execution, in this order:

1. Script size is checked (§3.2), then the whole script is decoded from start to end into
   opcodes and push data. A push that runs past the end of the script is `TRUNCATED`; a push
   longer than 520 bytes is `PUSH_SIZE`.
2. If any opcode is in `0xc0`–`0xfe` (`OP_SUCCESSx`), the input is valid immediately, whatever
   else the script contains. This reserves those opcodes for future soft forks.
3. Any opcode not listed in §3.5 (including `0xff`) is `BAD_OPCODE`, even in a branch that would
   not run.
4. Each initial stack item is checked against the 520-byte limit (`PUSH_SIZE`) and the item
   count against the stack limit (`STACK_SIZE`).

### §3.4 Values

- **Numbers** are little-endian sign-magnitude, at most 8 bytes, minimally encoded: the empty
  item is 0; the last byte's high bit is the sign; there is no trailing `0x00` (or `0x80`)
  byte unless it is needed to hold the sign bit. Range: −(2⁶³−1) … 2⁶³−1. An item consumed as
  a number that breaks these rules is `NUM_ENCODING`; a result outside the range is
  `NUM_OVERFLOW`.
- **Truth** (for `VERIFY`, `NOTIF`/`IF` excluded, and the final result): an item is false if
  every byte is `0x00`, except that the last byte may be `0x80`; otherwise true.
- `IF`/`NOTIF` require exactly the empty item (false) or `0x01` (true), else `MINIMALIF`.

### §3.5 Opcodes

Pops and pushes refer to the main stack; "top" is the last item. Popping from an empty stack is
`STACK_UNDERFLOW`.

| Hex | Name | Effect |
|---|---|---|
| `00` | `OP_0` | push empty |
| `01`–`4b` | push n | push the next n bytes |
| `4c` | `OP_PUSHDATA1` | next u8 = n; push the next n bytes |
| `4d` | `OP_PUSHDATA2` | next u16 = n; push the next n bytes |
| `4f` | `OP_1NEGATE` | push −1 |
| `51`–`60` | `OP_1`…`OP_16` | push 1…16 |
| `63` | `OP_IF` | pop; run the branch if true |
| `64` | `OP_NOTIF` | pop; run the branch if false |
| `67` | `OP_ELSE` | toggle the innermost branch (no IF open: `UNBALANCED_IF`) |
| `68` | `OP_ENDIF` | close the innermost branch (no IF open: `UNBALANCED_IF`) |
| `69` | `OP_VERIFY` | pop; false → `VERIFY` |
| `6a` | `OP_RETURN` | fail with `RETURN` |
| `6b` | `OP_TOALTSTACK` | pop; push to alt-stack |
| `6c` | `OP_FROMALTSTACK` | pop alt-stack (empty: `STACK_UNDERFLOW`); push |
| `74` | `OP_DEPTH` | push the number of main-stack items |
| `75` | `OP_DROP` | pop |
| `76` | `OP_DUP` | push a copy of top |
| `77` | `OP_NIP` | remove the second-from-top |
| `78` | `OP_OVER` | push a copy of second-from-top |
| `79` | `OP_PICK` | pop n; push a copy of the item n below the new top (n < 0 or ≥ depth: `STACK_UNDERFLOW`) |
| `7b` | `OP_ROT` | move the third-from-top to the top |
| `7c` | `OP_SWAP` | swap the top two |
| `82` | `OP_SIZE` | push the byte length of top (top stays) |
| `87` | `OP_EQUAL` | pop b, a; push 1 if bytewise equal else empty |
| `88` | `OP_EQUALVERIFY` | `EQUAL` then `VERIFY` (fails with `EQUALVERIFY`) |
| `91` | `OP_NOT` | pop n; push 1 if n = 0 else 0 |
| `92` | `OP_0NOTEQUAL` | pop n; push 0 if n = 0 else 1 |
| `93` | `OP_ADD` | pop b, a; push a + b |
| `94` | `OP_SUB` | pop b, a; push a − b |
| `9a` | `OP_BOOLAND` | pop b, a; push 1 if both ≠ 0 else 0 |
| `9b` | `OP_BOOLOR` | pop b, a; push 1 if either ≠ 0 else 0 |
| `9c` | `OP_NUMEQUAL` | pop b, a; push 1 if a = b else 0 |
| `9d` | `OP_NUMEQUALVERIFY` | `NUMEQUAL` then `VERIFY` (fails with `NUMEQUALVERIFY`) |
| `9f` | `OP_LESSTHAN` | pop b, a; push 1 if a < b else 0 |
| `a0` | `OP_GREATERTHAN` | pop b, a; push 1 if a > b else 0 |
| `a3` | `OP_MIN` | pop b, a; push the smaller |
| `a4` | `OP_MAX` | pop b, a; push the larger |
| `a5` | `OP_WITHIN` | pop max, min, x; push 1 if min ≤ x < max else 0 |
| `a8` | `OP_SHA256` | pop x; push SHA256(x) |
| `aa` | `OP_HASH256` | pop x; push SHA256d(x) |
| `ac` | `OP_CHECKSIG` | pop pk, sig; see below; push 1 or empty |
| `ad` | `OP_CHECKSIGVERIFY` | pop pk, sig; see below; empty sig → `CHECKSIGVERIFY` |
| `ba` | `OP_CHECKSIGADD` | pop pk, n, sig; see below; push n + 1 if signed, else n |
| `b1` | `OP_CHECKLOCKTIMEVERIFY` | see below; top stays |
| `b2` | `OP_CHECKSEQUENCEVERIFY` | see below; top stays |

Number results push their minimal encoding (0 is the empty item).

**Signature checks.** `pk` MUST be 32 bytes (`BAD_PUBKEY`). An empty `sig` means "not signed".
A non-empty `sig` MUST be a 64-byte BIP340 signature valid for `pk` and `sighash_i`, otherwise
the script fails with `INVALID_SIG` (an invalid signature never just pushes false).

**`CHECKLOCKTIMEVERIFY`.** Top is a number `t` (not popped). Fails with `LOCKTIME` unless
`t ≥ 0`, `t` and the transaction's `locktime` are both heights (< 500,000,000) or both times,
and `t ≤ locktime`. With §2.5 this proves the chain has passed `t`.

**`CHECKSEQUENCEVERIFY`.** Top is a number `n` (not popped). If `n < 0`: `SEQUENCE`. If bit 31
of `n` is set: no effect. Otherwise fails with `SEQUENCE` unless the input's `sequence` has
bit 31 clear, the same bit 22 (unit) as `n`, and `sequence & 0xffff ≥ n & 0xffff`. With §2.4
this proves the spent output is at least that old.

### §3.6 Result

After the last opcode: an open IF is `UNBALANCED_IF`; the main stack MUST hold exactly one item
(`CLEANSTACK`) and it MUST be true (`EVAL_FALSE`).

Vectors: `tests/vectors/script_{push,flow,stack,compare,arith,crypto,time}.hex`. Input layout:
`varint(locktime) || varint(sequence) || sighash[32] || witness` (the §2.1 per-input witness,
script last); expected `01` (valid) or `ERR:<code>`.

## §4 Blocks

### §4.1 Header

```text
version     u32       soft-fork signalling (§8)
prev_hash   [32]      hash of the previous block header
merkle_root [32]      §4.2 root over txids
timestamp   u64       Unix seconds
target      u32       compact target (§5.2)
nonce       u64       free for standalone miners
pow_type    u8        0 = standalone RandomX, 1 = merge-mined (§5.5)
```

The first 88 bytes (`version` … `nonce`) are the **header core**. (With `pow_type` 1 the `nonce`
is unused: the work is in the AuxPoW proof, §5.5.)
Block hash = `H_"RUPX/block"(header core)`. Any `pow_type` other than 0 or 1 is `POW_TYPE`.

### §4.2 Merkle tree

For a list `D = d₀ … dₙ₋₁` (n ≥ 1) of 32-byte hashes, as in RFC 6962 with RUPX tags:

- `MTH([d]) = H_"RUPX/leaf"(d)`
- `MTH(D) = H_"RUPX/node"(MTH(D[0:k]) || MTH(D[k:n]))`, where `k` is the largest power of two
  smaller than `n`.

Leaves are never duplicated, and leaf and node hashes use different tags, so a list of
hashes has exactly one root and no other list shares it (short of a SHA-256 collision).

An inclusion path for leaf `i` is the RFC 9162 audit path, with these hashes; light clients use it
(§6.4 `PROOF`). Vectors: `tests/vectors/merkle_proof.hex`.

### §4.3 Block

`block = header || [bytes auxpow (≤ 4,000), only if pow_type = 1] || varint(n_tx) || transaction × n_tx`
(full serializations, §2.1; the AuxPoW proof is §5.5).

Context-free checks, in order:

1. Serialized size ≤ 1,000,000 bytes (`BLOCK_TOO_LARGE`).
2. Header parses; `n_tx` ≥ 1 (`NO_TXS`); every transaction parses (§2.1, §2.2); no bytes
   remain (`TRAILING_DATA`).
3. The first transaction is a coinbase and no other is (`BAD_COINBASE`).
4. `merkle_root` = `MTH(txids)` (`BAD_MERKLE`).
5. The coinbase has exactly one `NULL_DATA` output whose payload is 36 bytes:
   `"RPXW" || MTH(wtxids)`, where the coinbase's own wtxid is replaced by 32 zero bytes
   (`BAD_WITNESS_COMMITMENT`). This commits every signature in the block.

### §4.4 Block in context

A block extends the block named by `prev_hash` (`BAD_PREV` if unknown) at
`height = prev height + 1`, and, in order:

1. `timestamp` > MTP(height − 1) (`TIME_TOO_OLD`) and ≤ the node's clock + 360 s
   (`TIME_TOO_NEW`; a block rejected only for this may be retried later).
2. `target` equals the §5.3 value for this height exactly (`BAD_TARGET`).
3. The proof of work is valid (§5.4 / §5.5, `BAD_POW`).
4. The coinbase's input `prev_index` = `height` (`BAD_COINBASE`).
5. Transactions are applied in order; each is valid per §2.8 against the UTXO set as updated by
   the transactions before it (outputs created earlier in the block may be spent later in it).
6. Σ coinbase outputs ≤ subsidy(height) + Σ fees (`BAD_COINBASE_AMOUNT`).

Vectors: `tests/vectors/block.hex`, `tests/vectors/merkle.hex`

## §5 Consensus

### §5.1 Issuance

`subsidy(h)` in paisa:

- `h = 0` (genesis): 0, and the genesis coinbase is never spendable.
- `1 ≤ h ≤ 525,600`: 19,025,875,190, plus 136,000 more at `h = 525,600`.
- `h > 525,600`: 0, forever.

Σ subsidy over all heights is exactly 10¹⁶ paisa = 100,000,000 RUPX.

### §5.2 Compact target

A `u32` compact value `c` (as in Bitcoin): exponent `e = c >> 24`, mantissa
`m = c & 0x007fffff`. If `c & 0x00800000` is set, or the value would exceed 2²⁵⁶−1, or the
target is 0, it is invalid (`BAD_TARGET`). Otherwise `target = m >> 8(3−e)` if `e ≤ 3`, else
`m << 8(e−3)`. Encoding a target gives the shortest such form with the high mantissa bit clear.

| Network | pow_limit (compact) |
|---|---|
| mainnet, testnet | `0x1f00ffff` (≈ 2²⁴⁰: about 65,536 hashes per block) |
| regtest | `0x207fffff` (≈ 2²⁵⁵: about 2 hashes per block) |

### §5.3 Difficulty: LWMA-1

`T = 120`, `N = 72`, `k = N(N+1)T/2`. The target for a block at height `H`, with `L = H − 1` the
previous block:

- If `L < N`: `pow_limit`.
- Otherwise, with `prev = timestamp(L − N)`, `t = 0`, `sum = 0`, for `j = 1 … N` and
  `i = L − N + j`:
  `this = max(timestamp(i), prev + 1)`; `t += j · min(6T, this − prev)`; `prev = this`;
  `sum += target(i) / (k · N)` (integer division per block).
- `next = t · sum`; if that exceeds `pow_limit` (or 2²⁵⁶−1), `next = pow_limit`. The header
  carries `encode(next)` (§5.2).
- **Regtest only:** every block's target is `pow_limit` (no retargeting), so local test networks
  can mine many blocks per second without difficulty running away.

**Median-time-past** `MTP(h)` = the median (element `⌊len/2⌋` of the sorted list) of the
timestamps of blocks `max(0, h−10) … h`.

### §5.4 Standalone proof of work (`pow_type` 0)

`hash = RandomX(key, header core)`, interpreted as a little-endian 256-bit integer, MUST be ≤
`target` (`BAD_POW`). The key is the block hash at height
`seed(H) = 0` if `H ≤ 2,112`, else `(H − 65) & ~2047` — Monero's seed schedule, with a new key
every 2,048 blocks taking effect 64 blocks after it is mined.

### §5.5 Merge-mined proof of work (`pow_type` 1)

A Monero miner can secure a RUPX block with the same RandomX work it does for Monero, by
committing to the RUPX block hash in its coinbase. The block then carries the proof; its header
`nonce` is unused. Formats follow Monero and P2Pool exactly (research.md R-2). `K(m)` is original
Keccak-256 (Monero's `cn_fast_hash`, padding byte `0x01`); Monero varints are the §1.2 varint.

```text
auxpow = bytes monero_header (≤ 64)   major varint | minor varint | timestamp varint | prev_id[32] | nonce u32
       | bytes miner_tx (≤ 2,000)     a version-2 Monero coinbase (below)
       | varint n_tx                  transactions in the Monero block, miner tx included (≥ 1)
       | varint n (≤ 32) | hash[32] × n         tx path: the miner tx, leaf 0 of n_tx
       | varint m (≤ 8)  | hash[32] × m         aux path: the RUPX block hash in the merge-mining tree
       | seed_hash[32]                          the RandomX key
```

`miner_tx` = `varint 2 | varint unlock_time | varint 1 | 0xff | varint height | varint n_out (≥ 1) |
{ varint amount | 0x02 key[32] or 0x03 key[32] view_tag[1] } × n_out | bytes extra | 0x00` (RingCT
type null). Its id is `K(K(prefix) || K(0x00) || 0³²)`, where `prefix` is everything before the
final `0x00`.

**Monero tree path.** For leaf `x` at `index` among `n` leaves: if `n = 1` the path is empty and
the root is `x`. Otherwise let `cnt` be the largest power of two ≤ `n` and `k = 2·cnt − n`. If
`index < k`, start at position `index` with node `x`; else at position `k + (index − k) / 2` with
node `K(x || p₀)` if `index − k` is even, `K(p₀ || x)` if odd, consuming `p₀`. Then while
`cnt > 1`: `node = K(p || node)` if the position is odd, else `K(node || p)`, consuming the next
`p`; halve the position and `cnt`. The path must be used up exactly.

A `pow_type` 1 block is valid, checked in place of §5.4 and in this order, if:

1. `auxpow`, `monero_header` and `miner_tx` parse exactly as above (`AUXPOW_FORMAT`).
2. `extra` parses as Monero fields to its end (`0x00` padding: zeros to the end; `0x01`: 32 bytes;
   `0x02`, `0x03`, `0xde`: `varint len | len bytes`; `0x04`: `varint c | 32·c bytes`), with exactly
   one `0x03` field whose body is exactly `varint depth | root[32]`. From `depth`: `b = (depth & 7) + 1`
   bits, `chains = ((depth >> 3) & (2ᵇ − 1)) + 1`, `nonce = depth >> (3 + b)` < 2³²; higher bits
   zero (`AUXPOW_TAG`).
3. The aux path takes the RUPX block hash (§4.1), as leaf `slot` of `chains`, to `root`, where
   `slot = 0` if `chains = 1`, else the first 4 bytes of
   `SHA256(chain_id || u32 LE nonce || 0x6d)` as a u32 LE, mod `chains`; `chain_id` is the network's
   genesis block hash (`AUXPOW_COMMIT`).
4. The tx path has exactly the length leaf 0 of `n_tx` needs (`AUXPOW_BRANCH`); it takes the miner
   tx id to `tx_root`. (A wrong sibling cannot be detected here: it yields another `tx_root`, so a
   Monero header nobody mined, which fails step 5.)
5. `RandomX(seed_hash, monero_header || tx_root || varint(n_tx))` read little-endian ≤ the target
   (`BAD_POW`).
6. In context (§4.4 step 3): a seed's first use is the height of this block, unless one of the
   2,112 blocks before it is `pow_type` 1 with the same `seed_hash`, in which case it is that
   nearest block's first use. The block's height minus its seed's first use must be ≤ 2,112
   (`AUXPOW_SEED`): a miner cannot keep a RandomX key for longer than Monero itself would.

Vectors: `tests/vectors/auxpow.hex`
### §5.6 Chain selection

`work(target) = ⌊2²⁵⁶ / (target + 1)⌋`. A node follows the valid chain with the greatest
cumulative work; between equal-work tips it keeps the one it saw first. There are no
checkpoints and no limit on reorganisation depth (constitution, Principle I).

Vectors: `tests/vectors/subsidy.hex` (issuance and seed heights), `tests/vectors/compact.hex` (targets and work),
`tests/vectors/lwma.hex`, `tests/vectors/randomx.hex` (official RandomX vectors)

## §6 Envelope

Every message, over every transport, travels in one envelope. Transports move envelopes and
never interpret payloads.

### §6.1 Envelope

```text
magic[4] | type u8 | length varint | payload[length] | checksum[4]
```

- `checksum` = the first 4 bytes of `SHA256(payload)`.
- `length` ≤ 2,097,152 (2 MiB), else `TOO_LONG` (checked before any payload is read).
- A wrong magic is `BAD_MAGIC`; a wrong checksum is `BAD_CHECKSUM`; a non-minimal `length` is
  `NONMINIMAL`.
- A decoder given a prefix of a valid envelope reports `TRUNCATED` ("need more bytes"), so
  stream transports can frame incrementally.
- An unknown `type` is not an error: the receiver ignores the message. New message types
  therefore never split the network.

### §6.2 Networks

| Network | Magic | Default TCP port |
|---|---|---|
| mainnet | `52 55 50 58` ("RUPX") | 7865 |
| testnet | `72 75 70 74` ("rupt") | 17865 |
| regtest | `72 75 70 72` ("rupr") | 27865 |

### §6.3 Message types

| Type | Name | | Type | Name |
|---|---|---|---|---|
| `0x01` | VERSION | | `0x07` | HEADERS |
| `0x02` | PING | | `0x08` | TX |
| `0x03` | PONG | | `0x09` | BLOCK |
| `0x04` | INV | | `0x0a` | CMPCT_BLOCK |
| `0x05` | GETDATA | | `0x0b` | PEERS |
| `0x06` | GETHEADERS | | `0x0c` | GETPROOF |
| | | | `0x0d` | PROOF |

### §6.4 Payloads

Peer-protocol rules are not consensus: nodes that disagree here still agree on the chain.

| Type | Payload |
|---|---|
| VERSION | `u32 protocol (=1) \| u64 services \| u64 time \| varint height \| bytes user_agent (≤ 64) \| u64 nonce` |
| PING, PONG | `u64 nonce` (PONG echoes PING's nonce) |
| INV, GETDATA | `varint n (≤ 1,000) \| { u8 kind (1 = tx, 2 = block) \| hash[32] } × n` (tx: txid) |
| GETHEADERS | `varint n (≤ 32) \| locator hash[32] × n \| stop hash[32]` (zero stop = no limit) |
| HEADERS | `varint n (≤ 2,000) \| { header (89 bytes, §4.1) \| bytes auxpow (only if pow_type = 1, §5.5) } × n` |
| TX | a §2.1 transaction |
| BLOCK | a §4.3 block |
| CMPCT_BLOCK | reserved (task T091); ignored for now |
| PEERS | `varint n (≤ 1,000) \| bytes address (≤ 99) × n`, e.g. `1.2.3.4:7865`, `xyz.onion:7865` |
| GETPROOF | `txid[32] \| varint from_height` |
| PROOF | `txid[32] \| block_hash[32] \| varint index \| varint n_tx \| varint n_path (≤ 32) \| hash[32] × n_path \| bytes tx (≤ 1,000,000)` |

**Services.** Bit 0 of VERSION `services` (FULL) means the node holds every block and the UTXO
set: it serves blocks and proofs. A light node sends 0 and is never asked for blocks. Other bits
are reserved and ignored.

**Proofs (light clients).** A FULL node answers GETPROOF by looking for `txid` in its active
chain at heights `from_height` … `from_height + 143` (about 4.8 hours; it stops at its tip). If it
finds it, PROOF carries the block's hash, the transaction's position `index` among the block's
`n_tx` transactions, the §4.2 inclusion path for leaf `txid`, and the transaction itself. If not,
PROOF has an all-zero `block_hash`, `index` = `n_tx` = `n_path` = 0 and an empty `tx`. The light
client accepts a proof only if `tx` parses (§2.1), its txid is `txid`, `block_hash` is in its best
header chain (every header's proof of work checked), and the path verifies `txid` at `index`
against that header's `merkle_root`. It then knows the payment is buried under
`best height − block height` further blocks of work, without the block or the UTXO set.

**Handshake.** Each side sends VERSION first; a peer is ready once its VERSION arrives. A
VERSION carrying our own nonce is a connection to ourselves and is closed.

**Locator.** Hashes of the active chain at heights tip, tip−1, … tip−9, then steps doubling
(tip−11, tip−15, …), always ending with genesis. The responder replies with up to 2,000 headers
following the first locator hash it knows.

**Misbehaviour.** A peer's score rises by 100 for an invalid block, transaction or header, and by
20 for a malformed message. At 100 it is disconnected and ignored for 24 hours.

Vectors: `tests/vectors/envelope.hex`

## §7 Arrangements and partially-signed transactions (wallet protocol, not consensus)

Nodes never need this section: arrangements are ordinary `PAY_SCRIPT` outputs (§2.7) and their
spends are ordinary transactions. Wallets need it to build the same scripts, to recognise them, and
to pass a payment between co-signers until it has enough signatures.

### §7.1 Partially-signed transaction (PST)

A PST spends one or more outputs of one arrangement by one spend path (§7.3).

```text
magic      "RPST" (4 bytes)
version    u8 = 1
tx         bytes   the unsigned transaction: its full serialization with every witness empty
                   (n_items = 0); inputs' sequence and the locktime already set for the path
per input (one for each input of tx, in order):
  spent    amount varint, type u8 (= PAY_SCRIPT), payload[32]   the output being spent (§2.6)
  script   bytes   the arrangement script; H_"RUPX/script"(script) MUST equal the payload
  path     u8      §7.3
  preimage bytes   empty, or 32 bytes (HTLC claim)
  n_sigs   varint  ≤ 16
  sigs     { pubkey[32], signature[64] } × n_sigs
```

A reader MUST reject a PST with trailing bytes, a script that is not exactly a §7.3 template, a
path the template does not have, an input `sequence` other than the path's, or a signature whose
key may not sign on that path or that is not valid for that input's `sighash_i` (computed from
`tx` and every input's `spent`). So every signature in an accepted PST is genuine. Because the
sighash commits to every spent amount, a co-signer can check the fee from the PST alone; a PST
that lies about an amount yields signatures the chain rejects.

Co-signers each add their signatures to a copy; copies of the same `tx` are **combined** by taking
the union of their signatures. A PST is **final** when each input has the signatures its path
needs; the signed transaction is `tx` with each witness replaced as §7.3 describes.

Transport: the PST bytes as a file (`.rupxpst`), or as `"RUPX:" || base45(PST)` text (§6, R-9),
which fits a QR code for small arrangements.

### §7.2 Arrangement key

Each wallet has one key for arrangements, at `m/352'/7865'/0'/3'/0` (derived like §9.1), x-only.
It is what the wallet contributes to joint accounts, escrows, inheritances and swaps, and where
payments out of arrangements are sent to it (§7.4). It is reused across arrangements, so those
arrangements can be linked to each other; silent payments (§9) are unaffected.

**Swap keys.** Swaps do not use the arrangement key. Swap key `i` is at `m/352'/7865'/0'/4'/i`, x-only,
and each HTLC (§7.3) gets a fresh one: as its refund key when this wallet locks the coins, or as its
recipient key when it hands a key to the other side. A claim or refund pays to the same swap key
(`PAY_KEY`), so one swap cannot be linked to another or to the arrangement key. A wallet keeps the
next unused index; when it checks a script or a payment it also looks 20 keys past that index, so a
wallet restored from its words recognises its swaps again once their scripts are added.

### §7.3 Templates

`k-of-n(k, K₁…Kₙ)` = `<K₁> CHECKSIG <K₂> CHECKSIGADD … <Kₙ> CHECKSIGADD OP_k NUMEQUAL`, with
1 ≤ k ≤ n ≤ 16. Its witness items are one slot per key, **last key first** (so K₁'s slot is on top):
a 64-byte signature, or empty. Exactly k slots hold signatures, because `CHECKSIGADD` counts every
one and `NUMEQUAL` requires exactly k.

`<n>` below is a data push of the minimal number encoding (§3.4); keys are 32-byte pushes.

| Template | Script | Path (u8) | Witness items before the script | sequence / locktime |
|---|---|---|---|---|
| Joint (escrow: 2-of-3 buyer, seller, arbiter) | `k-of-n` | 0 joint | k-of-n slots | 0 / 0 |
| Inheritance | `IF <owner> CHECKSIG ELSE <csv> CHECKSEQUENCEVERIFY DROP k-of-n(heirs) ENDIF` | 1 owner | `sig`, `01` | 0 / 0 |
| | | 2 heirs | k-of-n slots, empty | `csv` / 0 |
| HTLC | `IF SIZE <32> EQUALVERIFY SHA256 <h> EQUALVERIFY <recipient> CHECKSIG ELSE <t> CHECKLOCKTIMEVERIFY DROP <refund> CHECKSIG ENDIF` | 3 claim | `sig`, preimage[32], `01` | 0 / 0 |
| | | 4 refund | `sig`, empty | 0 / `t` |

- Inheritance `csv` is a §2.4 relative lock (blocks, or 512-second units with bit 22), not 0, with
  no bits other than 0–15 and 22. "Inactivity" is counted from when the coins entered the
  arrangement: the owner keeps control by spending them back into the same script before the
  period ends (a **refresh**), which starts the period again (research.md R-6).
- HTLC `h` = SHA-256 of a 32-byte preimage and `t` (not 0) is a §2.5 height or time. The `SIZE 32`
  check matches Bitcoin-family HTLCs, so one preimage unlocks both sides of a cross-chain swap.
  The side that locks first must refund later than the other.
- A wallet recognises a script only if it is byte-for-byte what these rules produce.

### §7.4 Key and script addresses

Version 0 is the silent-payment address (§9.1). Version 1 pays a key and version 2 an arrangement:
bech32m(hrp, `0x01 || x-only key[32]`) → `PAY_KEY`, and bech32m(hrp,
`0x02 || H_"RUPX/script"(script)`) → `PAY_SCRIPT`, with the §9.1 hrps. Version 3 pays a
post-quantum key: bech32m(hrp, `0x03 || SLH-DSA key[32]`) → `PAY_PQ`. A version 1 key MUST be a
valid x-only key.

A transaction that spends only `PAY_SCRIPT` and `PAY_PQ` outputs has no key input, so it cannot pay a
silent-payment address (§9.2): payments out of arrangements go to version 1, 2 or 3 addresses.

Version 1 addresses are also how a wallet hands out deposit keys (§7.5).

Vectors: `tests/vectors/scripts_arrangements.hex` (every path of every template through the VM,
in the §3 script-vector format), `tests/vectors/wallet_addrs.hex` (arrangement key, version 1,
2 and 3 addresses)

### §7.5 Deposit keys

A wallet that must tell payments apart (a shop's invoices, an exchange's customers) hands out
**deposit keys**. Deposit key `i` is at `m/352'/7865'/0'/5'/i` (derived like §9.1), x-only, and is
paid through a version 1 address (§7.4). Each request for a deposit address uses the next unused
`i`. A payment to deposit key `i` is a `PAY_KEY` output with that key, spent like any key output
(§2.7).

A wallet MUST recognise payments to every deposit key it has handed out and to at least the 1,000
keys after its highest paid one. A restoring wallet derives keys in order, starting with that
window, and widens it as payments are found; it SHOULD let its operator widen it further. A wallet
MAY hand out keys past the window, but a restore then finds them only if told to look that far.

Deposit keys are reused if a payer pays the same address twice, and anyone who sees the address
can follow its payments; silent-payment addresses (§9) remain the private default for people.

Vectors: `tests/vectors/wallet_addrs.hex` (`deposit_i` rows)

## §8 Upgrades

After launch the rules in this document change only by **soft fork**: a change that makes some
previously valid blocks or transactions invalid and never the reverse, so a node that does not
upgrade still follows the chain. A soft fork is proposed as a **deployment** and activated only
by miners signalling for it in block headers. No key, body or checkpoint can activate, block or
cancel one, and each node operator alone decides whether to run software that contains it.
Rules that would need a hard fork (more coins, value-creating opcodes, admin keys) are out of
scope for this mechanism and for the protocol.

A deployment is `(name, bit, start, timeout)`: `bit` in 0–28, and block heights `start` <
`timeout`. **v1 defines no deployments.** Two deployments MUST NOT use the same `bit` while
either is `STARTED` or `LOCKED_IN`.

A block **signals** for a deployment when its header `version` (§4.1) has top three bits `001`
and the deployment's bit set: `version >> 29 = 1` and `(version >> bit) & 1 = 1`. Every `u32`
`version` is valid; signalling never makes a block invalid.

Heights are grouped into **periods** of 5,040 blocks (7 days): period *k* holds heights
`5040k … 5040k + 5039`. Every block in a period has the same **state** for a deployment. Period 0
is `DEFINED`. The state of period *k* ≥ 1, which starts at height `p = 5040k`, follows from the
state of period *k* − 1:

| Previous state | Next state |
|---|---|
| `DEFINED` | `FAILED` if `p ≥ timeout`; else `STARTED` if `p ≥ start`; else `DEFINED` |
| `STARTED` | `LOCKED_IN` if at least **4,536** (90%) blocks of period *k* − 1 signal; else `FAILED` if `p ≥ timeout`; else `STARTED` |
| `LOCKED_IN` | `ACTIVE` |
| `ACTIVE` | `ACTIVE` |
| `FAILED` | `FAILED` |

Reaching the threshold wins over the timeout in the same period. `LOCKED_IN` lasts exactly one
period, giving nodes 7 days' notice. A deployment's rules apply to every block whose state is
`ACTIVE`, and only to those. `ACTIVE` and `FAILED` are final: a failed proposal needs a new
deployment, with a new `start`, to be tried again.

Miners SHOULD signal (version `0x20000000` with the bits of deployments they support) while a
deployment is `STARTED` or `LOCKED_IN`. Nodes SHOULD warn their operator when blocks signal
bits for deployments the node does not know.

Vectors: `tests/vectors/versionbits.hex` (each gives a deployment and, per period, how many
blocks signal, how many set the bit with other top bits, and how many signal another bit; the
expected state of every period).

## §9 Silent payments (wallet protocol, not consensus)

Adapted from BIP352 with RUPX tags and output types. Nodes never need this to validate blocks;
wallets need it to interoperate. A recipient publishes one address; every payment to it lands on
a fresh, unlinkable `PAY_KEY` output.

### §9.1 Keys and address

- Scan key pair `(b_scan, B_scan)` and spend key pair `(b_spend, B_spend)`; public keys are
  33-byte compressed points.
- Address = bech32m(hrp, `0x00 || B_scan || B_spend`) with hrp `rupx` (mainnet), `trupx`
  (testnet), `rrupx` (regtest). Version `0x00` is the only silent-payment version in v1 (§7.4 defines versions 1 and 2 for keys and
  arrangements). No labels in v1.
  Addresses are ~119 characters; as in BIP352, bech32m's 90-character limit is raised to 1,023.
- Key derivation: a BIP39 24-word phrase (256-bit entropy, empty BIP39 passphrase in v1) gives
  the seed; standard BIP32 hardened derivation (master key "Bitcoin seed") gives
  `b_spend` at `m/352'/7865'/0'/0'/0`, `b_scan` at `m/352'/7865'/0'/1'/0`, and a mining key at
  `m/352'/7865'/0'/2'/0` (coinbase outputs cannot be silent payments: they have no inputs).
  7865 is an unregistered SLIP-44 coin type.

### §9.2 Eligible inputs and the input hash

- A transaction is **eligible** if at least one input spends a `PAY_KEY` output. Each such input
  contributes `P_i = lift_x(payload)` (the BIP340 point with even y). `PAY_SCRIPT` and `PAY_PQ`
  inputs contribute no key, but their outpoints still count toward `outpoint_L`.
- `A = Σ P_i`. If `A` is the point at infinity the transaction is not eligible.
- `outpoint_L` = the lexicographically smallest `prev_txid || u32 LE prev_index` over **all** the
  transaction's inputs.
- `input_hash = int(H_"RUPX/sp-inputs"(outpoint_L || ser33(A))) mod n`; if it is 0 the
  transaction is not eligible.

### §9.3 Sending

- `a = Σ a_i` over the eligible inputs, where `a_i` is negated if `a_i·G` has odd y.
- For each recipient address (grouped by `B_scan`): `S = (input_hash · a) · B_scan`.
- For that recipient's k-th output (k = 0, 1, …, in output order):
  `t_k = int(H_"RUPX/sp-shared"(ser33(S) || u32 BE k))` (must be < n),
  `P_k = B_spend + t_k·G`, and the output is `PAY_KEY` with payload `x(P_k)`.

### §9.4 Receiving

- The **tweak** of an eligible transaction is `T = input_hash · A` (33 bytes). Nodes may index it
  per block and serve it to light wallets (`gettweaks` RPC).
- The recipient computes `S = b_scan · T`, then for k = 0, 1, … derives `P_k` as in §9.3 and checks
  whether some `PAY_KEY` output equals `x(P_k)`; it stops at the first k with no match.
- The spending key of a found output is `d = b_spend + t_k mod n` (BIP340 signing handles odd y).

Vectors: `tests/vectors/silentpay.hex`, `tests/vectors/wallet_keys.hex`, `tests/vectors/bip39.hex`,
`tests/vectors/bech32m.hex`

### §9.5 Post-quantum savings keys

A wallet's post-quantum keys come from the same BIP39 seed (64 bytes, empty passphrase) as its
other keys, so the 24 words back them up too. Key `i` (u32, from 0):

    seed48 = first 48 bytes of ( H_"RUPX/pq-key"(seed || u32 LE i) || H_"RUPX/pq-key2"(seed || u32 LE i) )
    (pk, sk) = SLH-DSA keygen(seed48)    (§1.5; seed48 = SK.seed || SK.prf || PK.seed)

Each receive into savings uses the next unused `i` and pays a version 3 address (§7.4). A
restoring wallet derives keys in order and stops after 20 consecutive keys with no payment.
A wallet never gives out a key more than 20 past its highest paid key, so a restore finds every
key it used; at the limit it reuses an unpaid key.

Vectors: `tests/vectors/pq_keys.hex` (name | seed[64] u32 LE i | pk[32] sk[64])
