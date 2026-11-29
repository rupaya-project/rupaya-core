# Contract: Wire Format (v1)

Normative text moves into `SPEC.md`; this contract fixes the shapes the implementation and test
vectors must agree on.

## Primitives

- `u8`, `u32`, `u64`: little-endian fixed width.
- `varint`: unsigned LEB128, max 10 bytes, MUST be minimal (non-minimal ⇒ invalid).
- `bytes`: `varint length || data`.
- Tagged hash: `H_tag(m) = SHA256(SHA256(tag) || SHA256(tag) || m)` (BIP340 style).

## Network magic

| Network | Magic (hex) |
|---|---|
| mainnet | `52 55 50 58` ("RUPX") |
| testnet | `72 75 70 74` ("rupt") |
| regtest | `72 75 70 72` ("rupr") |

## Envelope

```text
magic[4] | type u8 | length varint | payload[length] | checksum[4] = SHA256(payload)[0..4]
```

Max payload: 2 MiB (blocks); transports may declare smaller `max_payload`.

## Transaction (txid preimage = everything except witnesses)

```text
version varint
n_in varint, { prev_txid[32], prev_index varint, sequence varint } × n_in
n_out varint, { amount varint, type u8, payload } × n_out
locktime varint
-- witness section (wtxid only) --
{ n_items varint, { bytes } × n_items } × n_in
```

- `txid  = H_"RUPX/tx"(preimage)`; `wtxid = H_"RUPX/wtx"(full tx)`.
- Output `type`: `0x00 PAY_KEY` (32 B), `0x01 PAY_SCRIPT` (32 B), `0x02 NULL_DATA` (bytes ≤ 80).

## Size budget (standard payment, 1 in / 2 out, PAY_KEY)

| Part | Bytes |
|---|---|
| version, n_in, n_out, locktime | 4 |
| input (32 + index 1 + sequence 1) | 34 |
| outputs 2 × (amount ≤ 9 + type 1 + key 32) | ≤ 84 |
| witness (n_items 1 + len 1 + sig 64) | 66 |
| **Total** | **≤ 188** (190 with a 5-byte sequence; wallets use sequence 0) |

Envelope overhead 10 B ⇒ ≤ 198 B: one QR (version ≤ 10, 8-bit, ECC-M) and 2 concatenated
binary SMS (2 × 134 B).

## Block header

```text
version u32 | prev_hash[32] | merkle_root[32] | timestamp u64 | target u32 | nonce u64   (88 B)
pow_type u8 | auxpow (if pow_type = 1)
```

`auxpow = monero_header bytes | coinbase_tx bytes | coinbase_branch | mm_tag_branch | seed_hash[32]`

## Relative locks (input `sequence`)

BIP68-style: if bit 31 is set, no relative lock. Otherwise bit 22 selects the unit (0 = blocks,
1 = 512-second units) and bits 0–15 hold the value. `OP_CHECKSEQUENCEVERIFY` compares against
these fields with matching units only.

## Signature hash

Only `SIGHASH_ALL` (0x00) is valid in v1; any other type ⇒ invalid signature. Other types may be
added by soft fork.

`sighash = H_"RUPX/sig"(sighash_type u8 || txid-preimage fields || spent amounts || spent output
types+payloads || input index)`; default type `ALL` (0x00). Committing to spent amounts lets
offline signers and hardware wallets verify fees without the full chain.
