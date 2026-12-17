# Shariah Rationale

This document explains how the Rupaya protocol follows Islamic principles. It is not a fatwa
and Rupaya has no Shariah board. It is a public, checkable account of what the rules do, so
scholars and the community can judge for themselves.

Every consensus rule in [SPEC.md](../SPEC.md) MUST appear in the table at the end, in the same
change that adds or alters it (constitution, Principle II).

## 1. No riba (interest)

**Principle:** No return may be paid simply for lending or holding money.

**How the protocol enforces it:** No rule, opcode or reward pays anything for holding, lending or
locking coins. A transaction's outputs can never exceed its inputs (§2.8), so no transaction can
grow money; the VM has no opcode that creates, multiplies or divides value (§3.5), so no script
can promise a return; coins are created only by the coinbase, for mining work (§4.4, §5.1).
Locked coins (time locks, inheritance, escrow) earn nothing while locked. What people agree
between themselves, outside the protocol, is for them and their scholars; the protocol itself
offers no interest-bearing instrument.

## 2. No maysir (gambling)

**Principle:** No gain that depends on chance at another's expense.

**How the protocol enforces it:** The VM sees only its own input's signature hash, lock fields and
witness (§3.1): no randomness, no oracles, no prices, no other outputs, no outside events. So no
contract can pay out on chance. Time conditions use only block height and median time (§2.4,
§2.5, §3.5), which everyone sees in advance. Mining is open work for a fixed reward (§5.1), not a
wager against other users: a miner who finds no block loses only their own electricity.

## 3. No gharar (excessive uncertainty)

**Principle:** The terms of an exchange must be clear and knowable.

**How the protocol enforces it:** Every rule and byte format is published in SPEC.md with test
vectors, and a second implementation written from the text alone agrees with all of them
(`tests/vectors/py/validate_tx.py`). Every value has one encoding (§1.2); a signer commits to
every amount spent and so knows the exact fee (§2.6); scripts have bounded, known cost (§3.2);
amounts are public, so anyone can audit the whole supply (§5.1); and one public rule, most
work, decides the chain, with no authority to override it (§5.6). Releases can be rebuilt
byte for byte and are trusted only when several independent people sign them (FR-031).

## 4. Coins created only by work

**Principle:** New money comes into existence only through real effort, never by decree or
allocation.

**How the protocol enforces it:** Coins are created only as block rewards, the same for every
block from 1 to 525,600, and never after (§5.1); only one coinbase per block, first, can create
them (§4.3), and it may claim no more than the reward plus fees (§4.4). The genesis block's
outputs can never be spent (§2.8), and it commits to a launch-day headline so it could not have
been made early: there is no pre-mine, founder allocation or sale (docs/mining.md).

## 5. Post-quantum savings (hifz al-mal)

**Principle:** Property must be protected. Offering a safer way to keep it is good; changing who
owns it, or how much it earns, is not.

**How the protocol enforces it:** A large enough quantum computer, or a new attack on elliptic
curves, could one day forge ordinary signatures and take coins from their owners. So there is a
second kind of output, `PAY_PQ` (§2.1, §2.7, §7.4), whose coins are guarded by SLH-DSA, a
signature built only from hashing (§1.5). The wallet's savings pocket (§9.5) uses it: a person
moves coins into savings and, if they wish, keeps them there. This protects owners' own
property. It pays nothing for holding, so it is no riba; it adds no chance and reads no outside
data, so it is no maysir.

*No confiscation.* Ordinary (Schnorr) coins stay spendable exactly as before. This change freezes
and retires nothing. Any future rule that limited old coins would be a separate soft fork, with
its own rationale and its own debate (§8), and is no part of this one.

*Clarity.* The algorithm is fixed by reference to FIPS 205 with exact parameters (§1.5). The
costs and limits are known in advance: about 8 KB for each savings input, so higher fees; no
offline payment by QR code or SMS; and no payment to a silent-payment address. The per-input cost
is stated in advance, and the wallet reports the size and fee in the result of each savings
spend. It refuses offline or silent-payment use with an explanation. Nothing is hidden, so there is no gharar.

*Principle VI.* A standard payment still fits one QR code and two SMS. Savings spends are larger
by design and are never the only way to pay.

## Rule → principle table

| SPEC.md rule | Principles served | Enforced by (code) | Tested by (vectors / tests) |
|---|---|---|---|
| §1.1 Fixed-width integers: unsigned, little-endian, one meaning per byte | No gharar | `lib/rupx-crypto/encoding.c` | `tests/vectors/encoding.hex`, `tests/unit/test_encoding.c` |
| §1.2 Varint: one valid encoding per value; non-minimal, truncated, overflowing encodings rejected | No gharar (every byte has one meaning) | `lib/rupx-crypto/encoding.c` | `tests/vectors/encoding.hex`, `tests/unit/test_encoding.c` |
| §1.3 Byte strings: every length bounded by its context | No gharar | `lib/rupx-crypto/encoding.c` | `tests/unit/test_encoding.c` |
| §1.4 Hashes: SHA-256, SHA-256d, domain-separated tagged hashes | No gharar (data in one context cannot be passed off as another) | `lib/rupx-crypto/hash.c`, `sha256_vendor.c` | `tests/vectors/hash.hex`, `tests/unit/test_hash.c` |
| §1.5 Signatures: BIP340 Schnorr and SLH-DSA-SHA2-128s, exact verification | No gharar (ownership is provable by anyone); hifz al-mal (a hash-based signature gives a way to hold coins that elliptic-curve attacks cannot take) | `lib/rupx-crypto/schnorr.c`, `lib/rupx-crypto/slhdsa.c` | `tests/vectors/bip340.hex`, `tests/unit/test_schnorr.c`, `tests/vectors/slhdsa.hex`, `tests/vectors/slhdsa_nist.hex`, `tests/unit/test_slhdsa.c` |
| §2.1 Amounts never exceed total supply (10¹⁶ paisa) | No gharar; coins created only by work (no output can claim more than can exist) | `lib/rupx-core/tx.c` | `tests/vectors/tx.hex` (`amount_over_supply`) |
| §2.1 `NULL_DATA` outputs carry 0 coins and are unspendable | No gharar (no hidden value) | `lib/rupx-core/tx.c` | `tests/vectors/tx.hex` (`null_data_*`) |
| §2.1 Unknown output types rejected | No gharar (every output has a defined meaning) | `lib/rupx-core/tx.c` | `tests/vectors/tx.hex` (`unknown_output_type`) |
| §2.2 Coinbase form: one input, height as index, bounded extra nonce | Coins created only by work (only the block's miner creates coins, once per block) | `lib/rupx-core/tx.c` | `tests/vectors/tx.hex` (`coinbase_*`) |
| §2.3 txid excludes signatures | No gharar (a payment's identity cannot be altered after signing) | `lib/rupx-core/tx.c` | `tests/unit/test_tx.c` (`test_txid_ignores_signature`) |
| §2.4–§2.5 Time locks compare against block height and median time only | No maysir (no external data or chance; locks are deterministic) | `lib/rupx-core/tx_validate.c` | `tests/vectors/tx_validate.hex` |
| §2.6 Signature commits to every spent amount | No gharar (the signer knows exactly what is spent and the fee paid) | `lib/rupx-core/sighash.c` | `tests/vectors/sighash.hex` (`spent_amount_committed`) |
| §2.7 Spending rules: a key output needs exactly one valid signature, a post-quantum output exactly one valid SLH-DSA signature; a script output needs the script whose hash it names, run on the rest of the witness | No gharar (only the owner's provable consent moves coins) | `lib/rupx-core/tx_validate.c` (`rupx_tx_check_input`) | `tests/vectors/tx_validate.hex` (`wrong_signer`, `unsigned`, `pay_script_wrong_script`, `pay_script_vm_failure`, `pay_pq_ok`, `pay_pq_wrong_key`, `pay_pq_bit_flip`) |
| §2.8 No output spent twice in one transaction; spent outputs must exist | No gharar; coins created only by work (a coin is spent once, and only if it exists) | `lib/rupx-core/tx_validate.c` | `tests/vectors/tx_validate.hex` (`duplicate_input`, `missing_input`, `spend_null_data`) |
| §2.8 A coinbase's coins wait 180 blocks before they can be spent | No gharar (newly mined coins cannot vanish in a reorganisation after being spent) | `lib/rupx-core/tx_validate.c` | `tests/vectors/tx_validate.hex` (`coinbase_immature`, `coinbase_mature`) |
| §2.8 Outputs never exceed inputs; sums overflow-checked | No riba; coins created only by work (a transaction cannot create value) | `lib/rupx-core/tx_validate.c` | `tests/vectors/tx_validate.hex` |
| §3.1 VM sees only its own input's sighash, locktime, sequence and witness | No maysir (no oracle, no randomness, no outside events can decide a payout) | `lib/rupx-vm/vm.c` (`rupx_vm_ctx`) | `tests/unit/test_vm.c` |
| §3.2 Loop-free scripts with a fixed budget per witness byte | No gharar (every script's cost and termination are known before it runs) | `lib/rupx-vm/vm.c` | `tests/vectors/script_crypto.hex` (`budget_*`), `script_flow.hex` (`if_depth_*`) |
| §3.3 Pre-scan: the whole script is decoded before it runs; unknown opcodes fail even where not executed; `OP_SUCCESSx` is reserved for future, opt-in soft forks | No gharar (a script's meaning is fixed and known before any part of it runs) | `lib/rupx-vm/vm.c` | `tests/vectors/script_flow.hex` (`bad_opcode_in_skipped_branch`, `op_success_anywhere`, `truncated_beats_op_success`) |
| §3.4 Numbers at most 8 bytes, one encoding, overflow is an error | No gharar (arithmetic never wraps silently) | `lib/rupx-vm/num.c` | `tests/vectors/script_arith.hex` (`add_max_overflow`, `nonminimal_number`, `nine_byte_number`) |
| §3.5 No opcode creates coins, multiplies, divides, or reads other outputs | No riba; coins created only by work (scripts can only restrict spending, never create or grow value) | `lib/rupx-vm/vm.c` | `tests/vectors/script_*.hex` |
| §3.5 Invalid signatures fail the script (never silently false) | No gharar (a spend either carries valid consent or is rejected) | `lib/rupx-vm/vm.c` (`check_sig`) | `tests/vectors/script_crypto.hex` (`checksig_wrong_key`) |
| §3.5 CLTV/CSV compare only against the transaction's own lock fields | No maysir (time conditions are deterministic and visible in advance) | `lib/rupx-vm/vm.c` | `tests/vectors/script_time.hex` |
| §3.6 A script succeeds only with exactly one true item left | No gharar (no ambiguous leftovers decide a spend) | `lib/rupx-vm/vm.c` | `tests/vectors/script_stack.hex` (`cleanstack_two_items`), `script_push.hex` (`op0_false`) |
| §4.1 Header: fixed layout, block hash over the core, unknown `pow_type` rejected | No gharar (every header has one meaning and one identity) | `lib/rupx-core/block.c` | `tests/vectors/block.hex` (`truncated_header`), `tests/unit/test_block.c` |
| §4.2 Merkle tree with domain-separated leaves and nodes, no duplication | No gharar (a block's contents have exactly one commitment) | `lib/rupx-core/block.c` | `tests/vectors/merkle.hex` |
| §4.3 Witness commitment in the coinbase | No gharar (every signature in a block is fixed by its header) | `lib/rupx-core/block.c` | `tests/vectors/block.hex` (`signature_swapped_after_commit`) |
| §4.3 Exactly one coinbase, first in the block | Coins created only by work (new coins enter only through the miner's single coinbase) | `lib/rupx-core/block.c` | `tests/vectors/block.hex` (`two_coinbases`, `coinbase_not_first`) |
| §4.4 Block in context: time after the median of the past and not far in the future, exact target, valid work, coinbase names its height, transactions valid in order | No maysir; no gharar (whether a block is valid depends only on the chain and the block itself) | `src/rupxd/chainstate.c` (`rupx_cs_accept_header`, `connect_block`) | `tests/unit/test_sync.c`, `tests/unit/test_headers_parallel.c`, `tests/unit/test_block_sigs.c` |
| §4.4 Coinbase outputs ≤ subsidy + fees | No riba; coins created only by work | `lib/rupx-core/assemble.c` (`rupx_block_check_coinbase_amount`), applied in `src/rupxd/chainstate.c` | `tests/unit/test_coinbase_limits.c`, `tests/sim/scenarios/full_schedule.c`, `tests/unit/test_utxodb.c` |
| §5.1 Flat issuance for 525,600 blocks, then zero; total exactly 10¹⁶ paisa | Coins created only by work; no gharar (the entire supply is known in advance) | `lib/rupx-core/consensus.c` | `tests/vectors/subsidy.hex`, `tests/unit/supply_cap.c` (required CI check), `tests/sim/scenarios/full_schedule.c` |
| §5.2 Compact target: one encoding, invalid forms rejected, a fixed easiest target per network | No gharar (the difficulty a block claims has one meaning) | `lib/rupx-core/consensus.c` | `tests/vectors/compact.hex` |
| §5.3 Difficulty recovers from a sudden 90% loss of hashrate within 100 blocks | No gharar (payments keep confirming at a known pace even if most miners leave) | `lib/rupx-core/consensus.c` (`rupx_lwma_next`) | `tests/sim/scenarios/hashrate_drop_90.c` |
| §5.3 LWMA-1 difficulty from on-chain timestamps only | No maysir (difficulty is a deterministic function of the chain) | `lib/rupx-core/consensus.c` | `tests/vectors/lwma.hex` |
| §5.4 RandomX proof of work, CPU-friendly | Coins created only by work (real computational effort, open to ordinary computers) | `lib/rupx-crypto/pow.c` | `tests/vectors/randomx.hex` |
| §5.5 Merge-mined proof of work: a Monero block that commits to the RUPX block in its coinbase, with real RandomX work at the RUPX target; a seed may serve at most 2,112 blocks | Coins created only by work (the same real work, done once, secures both chains: no new coins and no extra energy after issuance ends); no gharar (the proof is checked from public data only) | `lib/rupx-crypto/auxpow.c` (`rupx_auxpow_check`), `src/rupxd/chainstate.c` (`pow_input`) | `tests/vectors/auxpow.hex` (`tag_one_chain`, `tag_three_chains`, `tag_for_another_block`, `tx_path_too_short`), `tests/unit/test_auxpow.c` (`test_monero_block_3000000`), `tests/unit/test_merge_mining.c` (`test_seed_cap`) |
| §5.6 Most cumulative work wins, no checkpoints | No gharar (one public rule decides the chain; no authority can override it) | `lib/rupx-core/chain.c` | `tests/unit/test_chain.c` |
| §8 Upgrades only by soft fork, activated by 90% of miners signalling over 5,040 blocks, with a timeout; v1 defines no deployments | No gharar (every rule change is announced in the chain, locked in a full period before it applies, and can only narrow what is valid); no authority (no key or body can force or block an upgrade, and each node chooses its software) | `lib/rupx-core/versionbits.c` | `tests/vectors/versionbits.hex` (`activates`, `threshold_beats_timeout`, `one_short_then_times_out`, `other_top_bits_do_not_count`), `tests/unit/test_versionbits.c` |
| §2.8 / §5.1 Genesis outputs are never spendable; genesis commits to a launch-day headline | Coins created only by work (no pre-mine); no gharar (anyone can verify the launch was not early) | `lib/rupx-core/tx_validate.c`, `src/rupxd/genesis.c`, `contrib/genesis/make_genesis.c` | `tests/vectors/tx_validate.hex` (`spend_genesis_coinbase`), `tests/unit/test_coinbase_limits.c`, `tests/integration/test_genesis_tool.sh` |

### Not consensus

SPEC.md §6 (peer protocol and messages), §7 (arrangement templates and partially-signed
transactions) and §9 (silent payments) are wallet and network conventions: nodes that differ on
them still agree on every coin. They serve the same principles (for example, §7's inheritance
template keeps the owner in control and pays heirs only by an agreed, visible rule), but they are
not in this table because no block is accepted or rejected by them. §8 (upgrades) will be added
here when it is written (task T125), since it governs how consensus rules may change.

`tests/docs/check_rationale.py` (run by CTest) fails if a consensus section of SPEC.md is missing
from the table above, or if the table names a code file, test file or vector that does not exist.
