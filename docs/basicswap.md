# Swapping RUPX with BasicSwap: the node and wallet interface

What a BasicSwap coin module (`basicswap/interface/rupx/`) calls. Plan and status:
`docs/superpowers/plans/2026-12-20-basicswap-integration.md`. Swaps are hash-locked (SPEC §7.3
HTLC): SHA-256 of a 32-byte secret, the same hash Bitcoin-family HTLCs use.

## Node RPC (`rupxd`, full node only)

A Unix socket (`<datadir>/rpc.sock`, mode 0600). One request per connection: a JSON array of
strings, newline-terminated. Reply `{"result":...}` or `{"error":"NAME"}`. `rupx-cli <method> <args>`
sends the same request. Amounts are paisa (10⁸ per RUPX). There is no transaction index: calls that
search take the height to start from and read at most 10,000 blocks (about 14 days).

| Call | Reply |
|---|---|
| `getinfo` | `network`, `height`, `tip`, `peers`, `mempool`, … |
| `findoutputs <type> <payload hex> <from height>` | every output paying that key (type 0), script hash (1) or savings key (3) from that height on, pool included: `txid`, `index`, `amount`, `height` (absent in the pool), `confirmations`, `spent_by` (`null`, or `txid`, `input`, `height`, `confirmations`, `witness` items as hex). Error `RANGE` if the start is past the tip or more than 10,000 blocks back; `BUFFER_FULL` past 100 outputs |
| `gettxout <txid> <index>` | `amount`, `type`, `payload`, `height`, `confirmations`, `coinbase`; `null` once spent in a block (a pool spend does not hide it) |
| `getrawtransaction <txid> <from height>` | `hex`, `height`, `confirmations`, `block`; from the pool: `hex`, `confirmations` 0. `MISSING_INPUT` if not found |
| `sendrawtransaction <hex>` | the txid |
| `estimatefee` | `{"feerate":10}`, paisa per byte |

## Following a swap

- The lock: `findoutputs 1 <script hash> <height when the swap began>`. The script hash is the `id`
  that `swap lock` prints, and the payload of the `PAY_SCRIPT` output.
- The claim reveals the secret: in `spent_by.witness`, item 0 is the signature, item 1 the 32-byte
  preimage, item 2 `01`, item 3 the script. A refund has an empty item 1.
- Confirmations come with every output and spend.

## Wallet (`rupx-cli`, one wallet per BasicSwap data dir)

| Command | What it does |
|---|---|
| `wallet restore "<24 words>"` | the wallet from BasicSwap's seed: the words are standard BIP39 of 32 bytes of entropy |
| `swap key` | a fresh key (SPEC §7.2) to give the other side for one swap: `key`, `address`, `index` |
| `swap secret` | a new preimage and its hash |
| `swap lock <hash> <their key> <blocks or @height> <amount>` | locks `amount` RUPX to them with the hash, refundable to a fresh key of ours from that height; prints `funding_txid`, then the arrangement (`id`, `script`, `refund_from_height`) |
| `arrange add <script hex>` | checks the other side's script and watches it (`role` says ours: `recipient` or `refund`) |
| `swap claim <id> <preimage>` | spends it with the secret, to our swap key |
| `swap refund <id>` | spends it back after the refund height, to our swap key |
| `swap status <id>` | its coins, and the preimage once a claim is seen |

Every command prints JSON; the passphrase comes from `RUPX_WALLET_PASSPHRASE`. The side that
locks first must refund later than the other.

The calls and commands are proved end to end by `tests/integration/test_swap_rpc.sh`.

## In Python

BasicSwap holds swap keys itself and signs claims and refunds in Python. `contrib/basicswap/rupx_swap.py`
does the RUPX side with the standard library only: `htlc_script` / `parse_htlc`, `spend_htlc`
(claim or refund, signed by a function you pass, e.g. coincurve's `sign_schnorr`), `find_preimage`,
`script_address`, `txid`, `sighash` and `rpc` (the socket above). Proved against a regtest node by
`tests/integration/test_swap_python.sh`. What BasicSwap's core still needs is in the plan, phase 2.
