# Data Model: Rupaya (RUPX) Protocol v1

All integers little-endian. `varint` = unsigned LEB128, canonical (minimal) encoding required.
Byte-exact layouts are in [contracts/wire-format.md](contracts/wire-format.md).

## Amount

- `uint64` paisa; valid range 0 … 10¹⁶. Every sum is overflow-checked and range-checked.

## Transaction

| Field | Type | Rules |
|---|---|---|
| version | varint | 1 in v1; unknown versions valid but non-standard (soft-fork room) |
| inputs | varint count + Input[] | ≥1 (except coinbase: exactly 1 null input) |
| outputs | varint count + Output[] | ≥1 |
| locktime | varint | 0, or block height (< 500,000,000) / unix time (≥ 500,000,000) |
| witnesses | Witness[] (one per input) | excluded from txid, included in wtxid |

- **Input**: `prev_txid` (32 B), `prev_index` (varint), `sequence` (varint; relative lock).
- **Output**: `amount` (varint), `type` (u8), `payload` (`PAY_KEY`: 32-B x-only key;
  `PAY_SCRIPT`: 32-B script hash; `NULL_DATA`: ≤ 80 B, unspendable, amount must be 0).
- **Witness**: `PAY_KEY` → 64-B Schnorr signature; `PAY_SCRIPT` → stack items + revealed script.
- Validation: no duplicate inputs; Σinputs ≥ Σoutputs; fee = difference; all referenced outputs
  unspent and mature; every witness passes the VM within budget.
- Standard size target: 1-in/2-out PAY_KEY ≈ 188 B.

## Block Header

| Field | Type |
|---|---|
| version | u32 (version bits) |
| prev_hash | 32 B |
| merkle_root | 32 B (txid tree; the wtxid-tree root is committed in a coinbase `NULL_DATA` output) |
| timestamp | u64 (unix seconds) |
| target | u32 (compact) |
| nonce | u64 (standalone) |
| pow | u8 type (0 = standalone, 1 = AuxPoW) + AuxPoW proof if type 1 |

Block hash = tagged SHA-256 of `version … nonce` (excludes the `pow` field). Standalone PoW =
RandomX(block hash preimage); AuxPoW commits to the block hash inside a Monero coinbase.

## Block

- Header + varint tx count + Transaction[]; first tx is coinbase.
- Coinbase outputs ≤ subsidy(height) + Σfees; coinbase input carries height (varint).
- Serialized size ≤ 1,000,000 bytes.

## Chain State

- **UTXO entry**: key `(txid, index)` → `{amount, type, payload, height, is_coinbase}`.
- **Block index**: hash → `{height, header, cumulative_work, status, file_offset}`.
- **Tweak index** (optional): txid → 33-B silent-payment tweak.
- Chain tip = valid block with greatest `cumulative_work`; ties → first seen.

## Message Envelope

`magic (4 B) | type (u8) | length (varint) | payload | checksum (4 B)`. Types: `TX`, `BLOCK`,
`HEADERS`, `CMPCT_BLOCK`, `INV`, `GETDATA`, `GETHEADERS`, `PEERS`, `PING`, `PONG`, `VERSION`.

## Transport Capability

`{bandwidth: HIGH|LOW|TINY, direction: DUPLEX|BROADCAST_TX|BROADCAST_RX, latency: LIVE|STORE_FORWARD,
max_payload: bytes}` — used by the node to choose what to send (priority: HEADERS > TX >
CMPCT_BLOCK > BLOCK).

## Wallet Payment State

```text
SIGNED_OFFLINE ──(seen in any mempool/peer)──► SEEN_BY_NETWORK ──(in block)──► CONFIRMED(n)
      │                                              │                            │
      └──────────(input spent elsewhere)─────────────┴──────► FAILED ◄─(reorg + conflict)┘
```

## Spending Arrangements (wallet templates over the VM)

- **Joint (k-of-n)**: `<pk1> CHECKSIG <pk2> CHECKSIGADD … <k> NUMEQUAL`.
- **Escrow (2-of-3)**: buyer, seller, arbiter keys in a k-of-n with k = 2.
- **Inheritance**: `IF <owner> CHECKSIG ELSE <N> CHECKSEQUENCEVERIFY DROP <heirs k-of-n> ENDIF`;
  owner refreshes before N elapses (research.md R-6).
- **HTLC**: `IF SIZE <32> EQUALVERIFY SHA256 <h> EQUALVERIFY <recipient> CHECKSIG ELSE <t>
  CHECKLOCKTIMEVERIFY DROP <refund> CHECKSIG ENDIF` (the preimage-size check matches
  Bitcoin-family HTLCs).
- Exact byte layout, witnesses and the PST format: SPEC.md §7.
