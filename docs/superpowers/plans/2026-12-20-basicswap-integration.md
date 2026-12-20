# Rupaya on BasicSwap: integration plan

Date: 2026-12-20. Source: https://basicswapdex.com/docs/user-guides/integrate-coin (v0.19.6, read
2026-12-20). That page is an overview only. It names no RPC methods, config fields or tests, so the
exact interface contract must be read from `basicswap/interface/` and `doc/protocols` in the
BasicSwap repo before step 3 starts (not yet read, no download done).

## The moment

A user opens BasicSwap, picks RUPX against BTC or LTC, and the swap completes with no exchange in
between and no custody.

## What BasicSwap asks of a coin, and where Rupaya stands

| BasicSwap needs | Rupaya today | Gap |
|---|---|---|
| UTXO scripts | `PAY_SCRIPT` + script VM (SPEC §2.7, §3) | none |
| A timelock: CSV for adaptor swaps, CSV or CLTV for secret-hash swaps | `OP_CHECKSEQUENCEVERIFY`, `OP_CHECKLOCKTIMEVERIFY` (§3.5) | none |
| SHA-256 hashlock that matches Bitcoin | HTLC template checks `SIZE 32` + `SHA256` (§7.3) | none |
| Txid that does not change with signatures (needed to pre-sign refunds) | txid excludes witnesses (§2.3) | none |
| Watch-only: follow the other side's lock output | wallet tracks its own arrangements; node RPC has no "find outputs paying X" | **node RPC** |
| Wallet seed from a key BasicSwap supplies | `wallet restore <24 words>` | **restore from raw 32-byte entropy, or BasicSwap turns its key into words** |
| Node RPC the Python interface can call | Unix socket, JSON array of strings, ~20 calls (`src/rupxd/rpc.c`) | **calls listed below** |
| Download + verify node binaries | releases signed with `rupx-sign`, not GPG | **GPG signature, or teach BasicSwap `rupx-sign`** |
| Adaptor-signature swaps (needed for XMR) | BIP340 Schnorr only, no ECDSA | **BasicSwap's adaptor code is ECDSA-based (to confirm); Schnorr adaptor sigs are new crypto** |

No consensus change. Everything below is wallet, node RPC and BasicSwap-side Python. SPEC.md and
the consensus libraries stay untouched.

## Protocol choice

1. **Secret-hash swaps first** (RUPX against BTC, LTC, and any coin BasicSwap runs that way). The
   HTLC template and `rupx-cli swap secret|lock|claim|refund|status` already exist
   (`src/rupx-cli/arrange_cmd.c:507`). The hash is plain SHA-256 of 32 bytes, so it matches BTC's.
2. **Adaptor swaps later** (needed for RUPX against XMR). Needs BIP340 adaptor signatures and a
   2-of-2 (`k-of-n(2, A, B)` plus a CSV refund path). Highest risk; scope only after phase 1 works.

## Phases

### Phase 0. Talk to the maintainers (owner)
- Ask in `#basicswap:matrix.org` whether a non-Bitcoin-Core UTXO coin with Schnorr-only keys fits,
  and whether they accept a coin before mainnet (Rupaya mainnet waits on T132–T134).
- Ask which interface methods the secret-hash path needs at minimum.
- Done when: a yes or no, and the minimum method list.

### Phase 1. Node and wallet gaps (this repo, C, test first)

**Done 2026-12-20.** `rupxd` answers `gettxout <txid> <index>`, `getrawtransaction <txid> <from
height>`, `findoutputs <type> <payload> <from height>` and `estimatefee` (`src/rupxd/rpc.c`), proved
by `tests/integration/test_swap_rpc.sh`. With no transaction index, a call reads at most 10,000 blocks
from the height given, and `findoutputs` refuses a longer range rather than return a short list.
Dropped from the list below, on purpose:
- `wallet restore --entropy`: Rupaya's 24 words are standard BIP39 of the 32-byte entropy, so
  BasicSwap turns its derived key into words and calls `wallet restore`.
- `swap participate`: `arrange add <script>` checks the other side's script and `swap lock` locks
  ours; BasicSwap picks the earlier refund height itself.
- Per-swap keys: **done 2026-12-20** (SPEC §7.2). Swap key `i` is at `m/352'/7865'/0'/4'/i`;
  `swap key` hands one out for the other side, `swap lock` takes a fresh refund key, and a claim or
  refund pays the same swap key, which the wallet scans for and can spend (coin kind `swap`). A
  restored wallet looks 20 keys ahead, so re-adding a swap's script finds it again. Swaps made
  before this keep working on the arrangement key.
- Exact refund height: **done 2026-12-20**. `swap lock <hash> <key> @<height> <amount>` locks to the
  height BasicSwap agreed on (refused if already reached or more than 100,000 blocks away).

Original list:
1. `rupxd` RPC, all read-only except `sendrawtransaction` (exists):
   - `getrawtransaction <txid>` (hex + block height, mempool or chain);
   - `gettxout <txid> <index>` (amount, type, payload, confirmations, or null if spent);
   - `findoutputs <type> <payload hex> [from height]` (every output paying that key or script hash,
     spent or not, with the spending txid). This is BasicSwap's "watch the other side's lock".
   - `estimatefee` (fixed table is fine until mempool data exists) and a `getblockchaininfo`-shaped
     reply (`getinfo` may already cover it).
2. `rupx-cli`:
   - `wallet restore --entropy <hex>` so BasicSwap can hand down a seed it derives;
   - `swap lock` with a per-swap refund key and an absolute `--locktime`, not only the wallet's
     single arrangement key (today every swap links to the same key, SPEC §7.2);
   - `swap participate <script hex>`: check the other side's script byte for byte, then lock ours
     with an earlier refund;
   - JSON output already exists; keep it stable and document it as the BasicSwap contract.
3. Tests: one unit test per RPC call, and `tests/integration/test_swap_basicswap.sh` on regtest:
   lock, participate, claim, see the preimage on chain, claim the other side, and the refund path
   after the locktime.
- Done when: all three builds pass and the regtest script proves both the claim and the refund path.

### Phase 2. BasicSwap interface (their repo, Python)

**Read 2026-12-20** (BasicSwap commit `ba9db2e`, cloned to read, nothing run). RUPX cannot be a
drop-in coin module: the secret-hash swap is Bitcoin script inside BasicSwap's core.
- `basicswap/protocols/atomic_swap_1.py` `buildContractScript` writes `OP_DUP OP_HASH160 <20-byte
  pkh> … OP_EQUALVERIFY OP_CHECKSIG`; RUPX has no `OP_HASH160` and no ECDSA, its HTLC names 32-byte
  x-only keys (SPEC §7.3). The core calls it directly: `basicswap.py` lines 6811, 6826, 8374, 8409
  (build), 8357, 10972 (secret hash), 8509, 8513, 8557 (lock value), 13578 (verify).
- Bid and accept messages require 20-byte key hashes: `basicswap.py:13436`
  (`len(bid_data.pkhash_buyer) == 20`) and `:13639`.
- BasicSwap holds the swap keys and builds and signs claims and refunds itself; for coins other
  than Decred it decodes them through Particl's `decoderawtransaction` (`:8862`) and finds coins
  with `scantxoutset` (`:9336`). Decred, the one non-Bitcoin-Core coin, has 19
  `Coins.DCR` special cases in the core.
- Usable as is: `coincurve` (BasicSwap's fork) signs BIP340 (`sign_schnorr`), which RUPX uses.

So the core needs, upstream: (1) contract script build / verify / extract-secret-hash /
extract-lock-value through the coin interface, defaulting to today's functions; (2) a 32-byte key
in place of the 20-byte hash for coins that say so (a message field or version); (3) claim,
refund and spend-watching through the coin interface (Decred's special cases point the way).

**Done here, 2026-12-20:** the RUPX side any such design needs, `contrib/basicswap/rupx_swap.py`
(standard library only, written from SPEC.md): transactions, txid, sighash, the HTLC script build
and exact-template parse, bech32m addresses, claim and refund building (signing passed in, so
coincurve plugs in), reading the secret from a spend, and the `rupxd` socket client. Proved by
`tests/integration/test_swap_python.sh`: byte-for-byte against the independent reference
(`tests/vectors/gen/rupx_ref.py`), then on a regtest node it claims a lock `rupx-cli` made,
refunds a lock it made (refused before the lock height with `LOCKED`), and reads the secret back.

**Asked upstream 2026-12-20:** https://github.com/basicswap/basicswap/issues/948 (the question below, as an issue).

> Hi, I work on Rupaya (RUPX), a UTXO coin written from scratch in C (not a Bitcoin Core fork).
> It has scripts, CLTV/CSV, SHA-256 hashlocks that match Bitcoin's, and BIP340 Schnorr keys only
> (32-byte x-only, no ECDSA, no OP_HASH160). We'd like to add it with the secret-hash protocol.
> Reading the code, the contract script is built in the core (atomic_swap_1.buildContractScript,
> 20-byte pkhash in bids). Would you take a PR that routes contract script build/verify/extract
> and claim/refund building through the coin interface (defaults unchanged), and lets a coin use a
> 32-byte key in place of pkhash? We have the RUPX side written and tested against our node.
> Mainnet is not launched yet; testnet first.

Original plan:
- `basicswap/interface/rupx/core.py`: download, verify and start `rupxd`; data dir; network flags.
- `basicswap/interface/rupx/rupx.py`: the wallet calls, over the Unix socket plus `rupx-cli`.
  Reuse `tests/vectors/gen/rupx_ref.py` for Rupaya tx serialization and script building in Python
  so BasicSwap can check scripts without trusting the CLI.
- Register the coin (coin id, ticker, decimals 8, `rupx1`/`trupx1`/regtest hrps, block time, CSV
  and confirmation defaults) wherever BasicSwap keeps chainparams.
- Their test harness: a RUPX vs BTC secret-hash swap on regtest, both success and refund.
- Done when: their test passes locally against a `rupxd -regtest`.

### Phase 3. Release path
- Signed release binaries for Linux x86_64/arm64, macOS and Windows at a stable URL.
- Either add a GPG signature beside `rupx-sign` (simplest for BasicSwap) or contribute
  `rupx-sign` verification to their prepare script.
- Public testnet with seed peers (`contrib/seeds/testnet.txt`, still empty; also T132).
- PR to https://github.com/basicswap/basicswap with testnet first; mainnet when T134 lands.

### Phase 4. Adaptor swaps (optional, for XMR)
- BIP340 adaptor signatures and the cross-group DLEQ BasicSwap already uses for XMR.
- New crypto outside `slhdsa.c`: belongs in the outside audit (T133) before mainnet use.

## Risks

- **Unknown interface size.** BasicSwap's Bitcoin interface assumes Bitcoin Core RPC. A coin with
  its own tx format may need many methods rewritten. Read `basicswap/interface/` before Phase 2;
  Phase 0 answers part of this.
- **Maintainer acceptance before mainnet.** They may want a live chain and real liquidity.
- **Shariah.** A swap is an immediate exchange of one coin for another, which fits. The refund path
  and timelocks add no interest. Add a section to `docs/shariah-rationale.md` for any new wallet
  rule that touches swaps, as the rationale test requires for consensus rules.
- **Privacy.** Swaps on the fixed arrangement key link to each other; per-swap keys (Phase 1) fix it.
- **Light node.** `findoutputs` needs a full node; BasicSwap runs a full node, so `-light` is out of
  scope.

## Order of work

Phase 0 (owner) and Phase 1 can start together. Phase 2 waits for Phase 1 and the method list.
Phase 3 waits for testnet. Phase 4 only if XMR pairs are wanted.
