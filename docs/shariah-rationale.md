# Shariah Rationale

This document explains how the Rupaya protocol follows Islamic principles. It is not a fatwa
and Rupaya has no Shariah board. It is a public, checkable account of what the rules do, so
scholars and the community can judge for themselves.

Every consensus rule in [SPEC.md](../SPEC.md) MUST appear in the table at the end, in the same
change that adds or alters it (constitution, Principle II).

## 1. No riba (interest)

**Principle:** No return may be paid simply for lending or holding money.

**How the protocol enforces it:** _Filled in as rules are specified._ No opcode, rule or reward
pays yield on held or locked coins. Block rewards pay for mining work, not for holding coins.

## 2. No maysir (gambling)

**Principle:** No gain that depends on chance at another's expense.

**How the protocol enforces it:** _Filled in as rules are specified._ The VM has no randomness,
no oracles and no external data, so no contract can pay out based on chance or outside events.

## 3. No gharar (excessive uncertainty)

**Principle:** The terms of an exchange must be clear and knowable.

**How the protocol enforces it:** _Filled in as rules are specified._ Every rule, byte format
and the full supply are public and specified, and anyone can check them. Amounts are visible
on the ledger so the total supply can be audited.

## 4. Coins created only by work

**Principle:** New money comes into existence only through real effort, never by decree or
allocation.

**How the protocol enforces it:** _Filled in as rules are specified._ Coins are created only
as block rewards in the fair-mint window (blocks 1–525,600). There is no pre-mine, founder
allocation or sale.

## Rule → principle table

| SPEC.md rule | Principles served | Enforced by (code) | Tested by (vectors / tests) |
|---|---|---|---|
| §1.2 Varint: one valid encoding per value; non-minimal, truncated, overflowing encodings rejected | No gharar (every byte has one meaning) | `lib/rupx-crypto/encoding.c` | `tests/vectors/encoding.hex`, `tests/unit/test_encoding.c` |
| §1.3 Byte strings: every length bounded by its context | No gharar | `lib/rupx-crypto/encoding.c` | `tests/unit/test_encoding.c` |
| §1.4 Hashes: SHA-256, SHA-256d, domain-separated tagged hashes | No gharar (data in one context cannot be passed off as another) | `lib/rupx-crypto/hash.c`, `sha256_vendor.c` | `tests/vectors/hash.hex`, `tests/unit/test_hash.c` |
| §1.5 Signatures: BIP340 Schnorr, exact verification | No gharar (ownership is provable by anyone) | `lib/rupx-crypto/schnorr.c` | `tests/vectors/bip340.hex`, `tests/unit/test_schnorr.c` |
| §2.1 Amounts never exceed total supply (10¹⁶ paisa) | No gharar; coins created only by work (no output can claim more than can exist) | `lib/rupx-core/tx.c` | `tests/vectors/tx.hex` (`amount_over_supply`) |
| §2.1 `NULL_DATA` outputs carry 0 coins and are unspendable | No gharar (no hidden value) | `lib/rupx-core/tx.c` | `tests/vectors/tx.hex` (`null_data_*`) |
| §2.1 Unknown output types rejected | No gharar (every output has a defined meaning) | `lib/rupx-core/tx.c` | `tests/vectors/tx.hex` (`unknown_output_type`) |
| §2.2 Coinbase form: one input, height as index, bounded extra nonce | Coins created only by work (only the block's miner creates coins, once per block) | `lib/rupx-core/tx.c` | `tests/vectors/tx.hex` (`coinbase_*`) |
| §2.3 txid excludes signatures | No gharar (a payment's identity cannot be altered after signing) | `lib/rupx-core/tx.c` | `tests/unit/test_tx.c` (`test_txid_ignores_signature`) |
| §2.4–§2.5 Time locks compare against block height and median time only | No maysir (no external data or chance; locks are deterministic) | `lib/rupx-core/tx_validate.c` | `tests/vectors/tx_validate.hex` |
| §2.6 Signature commits to every spent amount | No gharar (the signer knows exactly what is spent and the fee paid) | `lib/rupx-core/sighash.c` | `tests/vectors/sighash.hex` (`spent_amount_committed`) |
| §2.8 Outputs never exceed inputs; sums overflow-checked | No riba; coins created only by work (a transaction cannot create value) | `lib/rupx-core/tx_validate.c` | `tests/vectors/tx_validate.hex` |
| §3.1 VM sees only its own input's sighash, locktime, sequence and witness | No maysir (no oracle, no randomness, no outside events can decide a payout) | `lib/rupx-vm/vm.c` (`rupx_vm_ctx`) | `tests/unit/test_vm.c` |
| §3.2 Loop-free scripts with a fixed budget per witness byte | No gharar (every script's cost and termination are known before it runs) | `lib/rupx-vm/vm.c` | `tests/vectors/script_crypto.hex` (`budget_*`), `script_flow.hex` (`if_depth_*`) |
| §3.5 No opcode creates coins, multiplies, divides, or reads other outputs | No riba; coins created only by work (scripts can only restrict spending, never create or grow value) | `lib/rupx-vm/vm.c` | `tests/vectors/script_*.hex` |
| §3.5 Invalid signatures fail the script (never silently false) | No gharar (a spend either carries valid consent or is rejected) | `lib/rupx-vm/vm.c` (`check_sig`) | `tests/vectors/script_crypto.hex` (`checksig_wrong_key`) |
| §3.5 CLTV/CSV compare only against the transaction's own lock fields | No maysir (time conditions are deterministic and visible in advance) | `lib/rupx-vm/vm.c` | `tests/vectors/script_time.hex` |
| §4.2 Merkle tree with domain-separated leaves and nodes, no duplication | No gharar (a block's contents have exactly one commitment) | `lib/rupx-core/block.c` | `tests/vectors/merkle.hex` |
| §4.3 Witness commitment in the coinbase | No gharar (every signature in a block is fixed by its header) | `lib/rupx-core/block.c` | `tests/vectors/block.hex` (`signature_swapped_after_commit`) |
| §4.3 Exactly one coinbase, first in the block | Coins created only by work (new coins enter only through the miner's single coinbase) | `lib/rupx-core/block.c` | `tests/vectors/block.hex` (`two_coinbases`, `coinbase_not_first`) |
| §4.4 Coinbase outputs ≤ subsidy + fees | No riba; coins created only by work | `lib/rupx-core/assemble.c` (`rupx_block_check_coinbase_amount`), applied in `src/rupxd/chainstate.c` | `tests/unit/test_coinbase_limits.c`, `tests/sim/scenarios/full_schedule.c`, `tests/unit/test_utxodb.c` |
| §5.1 Flat issuance for 525,600 blocks, then zero; total exactly 10¹⁶ paisa | Coins created only by work; no gharar (the entire supply is known in advance) | `lib/rupx-core/consensus.c` | `tests/vectors/subsidy.hex`, `tests/unit/supply_cap.c` (required CI check), `tests/sim/scenarios/full_schedule.c` |
| §5.3 LWMA-1 difficulty from on-chain timestamps only | No maysir (difficulty is a deterministic function of the chain) | `lib/rupx-core/consensus.c` | `tests/vectors/lwma.hex` |
| §5.4 RandomX proof of work, CPU-friendly | Coins created only by work (real computational effort, open to ordinary computers) | `lib/rupx-crypto/pow.c` | `tests/vectors/randomx.hex` |
| §5.6 Most cumulative work wins, no checkpoints | No gharar (one public rule decides the chain; no authority can override it) | `lib/rupx-core/chain.c` | `tests/unit/test_chain.c` |
| §2.8 / §5.1 Genesis outputs are never spendable; genesis commits to a launch-day headline | Coins created only by work (no pre-mine); no gharar (anyone can verify the launch was not early) | `lib/rupx-core/tx_validate.c`, `src/rupxd/genesis.c`, `contrib/genesis/make_genesis.c` | `tests/vectors/tx_validate.hex` (`spend_genesis_coinbase`), `tests/unit/test_coinbase_limits.c`, `tests/integration/test_genesis_tool.sh` |
