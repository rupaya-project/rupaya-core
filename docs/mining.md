# Mining Rupaya

Every RUPX that will ever exist is created by mining during the first 525,600 blocks (about two
years at one block every two minutes). There is no pre-mine, no founder or developer allocation
and no sale: the founders mine on the same terms as everyone else. After block 525,600 no new
coins are created and miners earn transaction fees only.

| | |
|---|---|
| Total supply | 100,000,000.00000000 RUPX (10¹⁶ paisa), fixed |
| Reward | 190.25875190 RUPX per block, the same for every block 1–525,600 (block 525,600 also gets the 0.00136000 RUPX rounding remainder) |
| Block time | 2 minutes, difficulty adjusted every block (LWMA-1) |
| Proof of work | RandomX: designed for ordinary CPUs, not specialised hardware |
| Coinbase maturity | 180 blocks (about 6 hours) before a reward can be spent |

The flat reward is deliberate. Schedules that halve over time pay early miners far more than later
ones; Rupaya pays the block found on the last day exactly what it pays the block found on the first.

## Mine on your own computer

1. Start a node (regtest shown; use `-testnet` for the public test network):

   ```bash
   rupxd -regtest
   ```

2. Create a wallet and get its mining key. Rewards pay this key directly, because a coinbase has no
   inputs to derive a silent-payment output from:

   ```bash
   rupx-cli -regtest wallet create
   rupx-cli -regtest wallet mineaddress
   ```

3. Mine. The last two arguments are optional: the number of threads (0 = every core) and `--fast`,
   which uses RandomX fast mode (about 2 GiB of memory, several times faster than the default light
   mode; it falls back to light mode if the memory is not available):

   ```bash
   rupx-cli -regtest generate 10 <mining key> 0 --fast
   ```

   The miner fetches a block template, grinds nonces on all threads and submits the block. If
   someone else finds a block first, it drops the stale template within about two seconds and
   starts on the new tip.

4. Check your balance. Rewards become spendable after 180 blocks:

   ```bash
   rupx-cli -regtest wallet balance
   ```

Regtest never adjusts difficulty, so a local test network can mine many blocks per second.
Testnet and mainnet adjust every block.

## Merge mining with Monero (pools)

A Monero miner can secure RUPX with the same work it already does for Monero: the Monero coinbase
commits to a RUPX block, and that Monero block's RandomX work, if it meets RUPX's (lower) target,
makes the RUPX block valid too. Nothing extra is computed, so after issuance ends RUPX can stay as
secure as the CPU work Monero miners are willing to point at it. The format is Monero's own
merge-mining tag (as used by P2Pool and Tari); SPEC.md §5.5 has the exact rules.

1. Ask the node for a template:

   ```bash
   rupx-cli createauxblock <payout key>
   ```

   It returns `aux_hash` (what to commit to), `chain_id` (RUPX's genesis hash, which picks its slot
   in the merge-mining tree), the target and the height.
2. Put `aux_hash` in the merge-mining tag of your Monero coinbase (alone, or in the tree with
   other chains) and mine Monero as usual.
3. When a Monero block (or share) meets the RUPX target, submit it:

   ```bash
   rupx-cli submitauxblock <aux_hash> <Monero block blob hex> <aux path hex, or -> <seed hash>
   ```

   The node builds the proof from the whole Monero block, checks it like any other block and
   relays it. Templates are kept for the last 8 requests.

A RandomX seed may be used for at most 2,112 RUPX blocks after its first use (Monero itself
changes seed every 2,048 blocks), so pools must follow Monero's seed schedule.

## Verify there was no pre-mine

Anyone can check the genesis block for themselves.

1. **Its only output is a commitment.** The genesis coinbase has no spendable outputs: just a
   `NULL_DATA` record and the witness commitment. Genesis outputs are also unspendable by rule
   (SPEC.md §2.8, §5.1).
2. **It could not have been made early.** On launch day the genesis block commits to the SHA-256
   of a public news headline from that day, so it cannot have been created before the headline
   existed. With the published genesis block and the headline:

   ```bash
   make_genesis --verify <genesis block hex> --headline "<the headline, exactly>"
   ```

   This reports `"valid":true` only if the block commits to that headline, has zero spendable
   outputs and contains no other transactions. You can also check the headline hash yourself with
   any SHA-256 tool, for example `printf '%s' "<headline>" | shasum -a 256`.
3. **The total is exact.** The test `supply_cap` sums the reward for every height and requires
   exactly 10¹⁶ paisa. The test `full_schedule` builds a block at every height from 1 to 526,600,
   checks that the maximum reward is accepted and one paisa more is rejected, and confirms the same
   total. Both run in CI on every change.

Code, binaries and the genesis time are published at least 30 days before mainnet launch
(constitution, Principle III), so everyone can be ready to mine from block 1.
