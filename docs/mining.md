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
