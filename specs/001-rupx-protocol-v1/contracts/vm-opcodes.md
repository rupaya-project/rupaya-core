# Contract: Rupaya VM ("RUPX assembly") v1

Stack machine, executed once per `PAY_SCRIPT` input over the witness stack. No loops, no jumps;
only nested IF/ELSE. Execution succeeds iff it ends with exactly one item that is true (non-zero).

**Limits**: script ≤ 10,000 B; push ≤ 520 B; stack + alt-stack ≤ 1,000 items; IF depth ≤ 32;
budget = 50 + witness_bytes units per input; numbers are signed 64-bit, minimally encoded,
≤ 8 bytes; any overflow, limit breach, or unknown opcode ⇒ failure (except `OP_SUCCESSx`, below).

| Hex | Opcode | Cost | Effect |
|---|---|---|---|
| 00 | OP_0 | 1 | push empty (false) |
| 01–4b | OP_PUSHBYTES_n | 1 | push next n bytes |
| 4c | OP_PUSHDATA1 | 1 | push next (u8) bytes |
| 4d | OP_PUSHDATA2 | 1 | push next (u16) bytes |
| 4f | OP_1NEGATE | 1 | push −1 |
| 51–60 | OP_1 … OP_16 | 1 | push 1 … 16 |
| 63 | OP_IF | 1 | branch on top item (minimal true/false required) |
| 64 | OP_NOTIF | 1 | inverse branch |
| 67 | OP_ELSE | 1 | |
| 68 | OP_ENDIF | 1 | |
| 69 | OP_VERIFY | 1 | fail if top is false |
| 6a | OP_RETURN | 1 | fail |
| 6b | OP_TOALTSTACK | 1 | |
| 6c | OP_FROMALTSTACK | 1 | |
| 74 | OP_DEPTH | 1 | |
| 75 | OP_DROP | 1 | |
| 76 | OP_DUP | 1 | |
| 77 | OP_NIP | 1 | |
| 78 | OP_OVER | 1 | |
| 79 | OP_PICK | 1 | copy n-th item (n < depth) |
| 7b | OP_ROT | 1 | |
| 7c | OP_SWAP | 1 | |
| 82 | OP_SIZE | 1 | push byte length of top |
| 87 | OP_EQUAL | 1 | bytewise equality |
| 88 | OP_EQUALVERIFY | 1 | |
| 91 | OP_NOT | 1 | |
| 92 | OP_0NOTEQUAL | 1 | |
| 93 | OP_ADD | 1 | checked |
| 94 | OP_SUB | 1 | checked |
| 9a | OP_BOOLAND | 1 | |
| 9b | OP_BOOLOR | 1 | |
| 9c | OP_NUMEQUAL | 1 | |
| 9d | OP_NUMEQUALVERIFY | 1 | |
| 9f | OP_LESSTHAN | 1 | |
| a0 | OP_GREATERTHAN | 1 | |
| a3 | OP_MIN | 1 | |
| a4 | OP_MAX | 1 | |
| a5 | OP_WITHIN | 1 | |
| a8 | OP_SHA256 | 10 | |
| aa | OP_HASH256 | 10 | double SHA-256 |
| ac | OP_CHECKSIG | 50 / 1 | BIP340 verify against sighash; empty sig ⇒ push false |
| ad | OP_CHECKSIGVERIFY | 50 / 1 | |
| ba | OP_CHECKSIGADD | 50 / 1 | k-of-n accumulation (tapscript semantics) |

Signature-check cost is 50 when the signature is non-empty and 1 when it is empty (no
verification performed). This keeps large k-of-n scripts with few signers within budget.
| b1 | OP_CHECKLOCKTIMEVERIFY | 1 | absolute lock vs tx locktime |
| b2 | OP_CHECKSEQUENCEVERIFY | 1 | relative lock vs input sequence |

**Soft-fork room**: undefined opcodes in `0xc0–0xfe` are `OP_SUCCESSx` (spend succeeds) so future
soft forks can assign them meaning. `0xff` is reserved invalid.

**Deliberately absent**: loops/jumps, multiplication/division, any opcode reading block data,
time-of-day, randomness, external data, other outputs (covenants), or creating value.
