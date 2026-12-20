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
