# Cheap integration at the edges: design

Date: 2026-12-20. Status: **decided** (owner, 2026-12-20; see "Decisions" at the end). Piece 1
(deposit keys) is being built first; the other pieces wait for the triggers in "Order of work".

**Base.** This spec assumes this week's swap work on branch `100x/desktop-wallet` is merged:
2f017e1 and a851c2b (per-swap keys, SPEC §7.2; already on this branch), and ea38ffe (`swap lock
@<height>`), 990d3f5 (`docs/basicswap.md`), 878afbf (`contrib/basicswap/rupx_swap.py`,
`test_swap_python.sh`) and 0747948 (basicswap/basicswap#948), which are not. SPEC.md and the code
cited below are identical on both branches; the four missing commits add only the files named.

## The policy

The owner adopted it on 2026-12-20: **"RUPX adapts at the edges, never in consensus."**

What counts as an edge: wallet features, wallet-protocol sections of SPEC.md (§7, §9), node RPC
calls, separate services that talk to `rupxd`, libraries in other languages, and documentation.
What never moves for an integrator: anything in `lib/rupx-crypto`, `lib/rupx-core` or `lib/rupx-vm`,
and SPEC.md §1–§6 and §8.

The test for any integrator's request: *can it be met by an edge piece?* If yes, we build or
document that piece once, for every integrator. If no, we decline it and say why (see "Tier 3"
below). BasicSwap was the first case and set the pattern: four node calls, per-swap keys and a
Python library, with SPEC.md §1–§6 untouched (`docs/superpowers/plans/2026-12-20-basicswap-integration.md`).

## Why integration costs anything today

Three facts make RUPX cost more to list than a Bitcoin Core fork:

1. **The transaction format is our own** (SPEC §2): varints, typed outputs (`PAY_KEY`,
   `PAY_SCRIPT`, `PAY_PQ`) instead of `scriptPubKey`, BIP340 Schnorr keys only, txid shown in byte
   order. Bitcoin libraries cannot build or parse it.
2. **The default address is a silent-payment address** (§9.1), about 119 characters, with no labels
   in v1. An exchange cannot hand each customer their own address, so it cannot tell deposits apart.
   The only other address the wallet has is the single arrangement key address (§7.2).
3. **The node's RPC is not Bitcoin Core's.** It is a Unix socket taking a JSON array of strings
   (`src/rupxd/rpc.c`), with no wallet in the node. Exchange software that talks to "a coin daemon"
   expects HTTP JSON-RPC with `getnewaddress`, `sendtoaddress`, `listsinceblock` and friends.

The four pieces below remove each cost at the edge.

## Integrator tiers

| Tier | Who | They do | We give them |
|---|---|---|---|
| **1. Wallet RPC only** | Exchanges and payment processors whose coin layer only calls a node wallet over Bitcoin Core-style JSON-RPC | Run `rupxd` and `rupx-walletd`, call ~25 familiar methods | Piece 1 (deposit addresses) and piece 2 (`rupx-walletd`), the guide (piece 4) |
| **2. Build and sign** | DEXes, custody platforms, hardware and multi-coin wallets, payment processors that hold keys in their own systems | Build, sign and broadcast RUPX transactions in their own code | SPEC.md, test vectors, the Python reference and `rupx_swap.py`, the TypeScript library (piece 3), the `rupxd` socket RPC, the guide. First case: BasicSwap (`docs/basicswap.md`) |
| **3. Consensus-shaped** | Anyone who asks RUPX to change its transactions, keys or scripts to look like Bitcoin's | — | Declined. We point them to tier 1 or 2 |

---

## Piece 1. Deposit addresses in the wallet

### Scope

Many version 1 key addresses (§7.4) from one wallet, one per customer or per invoice, each
recognised by the scanner and spendable by `send`, and all found again by a restore from the 24
words. Used by `rupx-walletd` (`getnewaddress`) and by `rupx-cli wallet depositaddress`. The
person-to-person wallets (Android, desktop) do not need it and keep silent payments as the default.

### Choice: deposit keys, not silent-payment labels

| | Deposit keys (version 1, recommended) | Silent-payment labels (BIP352 style) |
|---|---|---|
| Who can pay it | Anything that can write a `PAY_KEY` output: every RUPX wallet, the TS and Python libraries, an HSM-signed hot wallet, a multisig cold wallet | Only a payer that does silent-payment sending: ECDH with the sum of its input secret keys (§9.3) |
| Paying from `PAY_SCRIPT` / `PAY_PQ` only | Works | **Impossible** (§7.4): a payer's 2-of-3 cold wallet or savings pocket cannot pay it |
| Payer with keys in an HSM | Needs only a signature | Needs the HSM to do ECDH, which most cannot |
| Address length | 64 characters on mainnet | ~119 characters; some exchange address fields are shorter (inferred, not measured) |
| On-chain privacy | Same as Bitcoin deposit addresses: the key is visible, payments to it can be followed | Better: outputs are fresh keys, deposits unlinkable to the address |
| Receiving cost | One lookup per `PAY_KEY` output in a sorted table | One extra point addition per output per `k` for every eligible transaction; needs the tweak index |
| SPEC change | New §7.5, wallet protocol, same pattern as §7.2 swap keys | Rework §9.4 (it stops at the first `k` with no match), new tag and vectors |
| Code reused | `rupx_keys_swap`, `rupx_wallet_swap_find`, the `RUPX_COIN_SWAP` scan and spend paths | `silentpay.c` plus new label scanning |

**Recommendation: deposit keys.** The deciding fact is the first two rows: a deposit address must
accept money from *anyone*, including other exchanges' cold wallets, and a silent-payment address
cannot be paid from a script or savings output at all. Labels stay possible later for
person-to-person use; nothing here rules them out.

### Derivation and gap rule

- Deposit key `i` is at `m/352'/7865'/0'/5'/i`, hardened at every level like every other RUPX path
  (the C `derive` only does hardened steps, and swap keys already work this way), x-only.
- Address: version 1 (§7.4): bech32m(hrp, `0x01 || x-only key`).
- The wallet keeps two counters in its file: `deposit_next` (next index never handed out) and
  `deposit_used` (highest paid index + 1).
- **Look-ahead 1,000, not 20.** An exchange hands out an address at sign-up, and many customers
  never deposit. A gap of 20 would either block new sign-ups (as savings do at the limit) or lose
  deposits on restore. 1,000 keys cost 32 KB of memory and, by estimate (not measured), well under a second to derive:
  five HMAC-SHA512 steps and one point multiplication per key.
- **Handing out is never blocked.** Unlike savings (§9.5), the wallet does not stop at the gap: a
  business keeps its own record of which index went to which customer. Instead, a wallet that hands
  out an index more than 1,000 past `deposit_used` says so in its reply (`"beyond_lookahead": true`)
  and the guide tells operators to note their highest index.
- **Restore:** the scanner watches `0 … max(deposit_next, deposit_used + 1000) − 1` and grows the
  window as payments are found, so a restore finds every deposit unless more than 1,000 unpaid
  addresses in a row sit below a paid one. `wallet restore --deposit-lookahead N` raises the window
  for an operator who knows its highest index.

### Interface

- `rupx-cli wallet depositaddress` → `{"address": "...", "key": "<x hex>", "index": 7}`.
- `rupx-cli wallet deposits [--paid]` → every handed-out index with its address and amount received.
- `rupx-cli wallet restore "<24 words>" [--deposit-lookahead N]`.
- Library: `rupx_wallet_deposit_issue(w, &i, x)`, `rupx_wallet_deposit_find(w, x, &i)` and
  `rupx_wallet_deposit_secret(w, i, sk)`, the same shape as the swap-key functions in
  `src/rupx-cli/wallet.h`.

### What it reuses

- `rupx_keys_swap` (`src/rupx-cli/keys.c:169`) becomes `rupx_keys_branch(k, branch, i, sk, x)`,
  called with branch 4 for swaps and 5 for deposits.
- Coin kind `RUPX_COIN_DEPOSIT = 6`, index in `tweak[0..3]`, exactly as `RUPX_COIN_SWAP`
  (`wallet.h:14`). `scan.c` step 2a gets one more branch beside the swap one (`scan.c:122`);
  `send.c` `coin_secret` gets one more case beside swaps (`send.c:49`). Deposit coins are `PAY_KEY`
  inputs, so a send from them can still pay silent-payment addresses.
- Lookup: `rupx_wallet_swap_find` is a linear scan over at most `swap_next + 20` keys. 1,000+ deposit
  keys need a sorted array and binary search; swap keys move onto the same table.
- Wallet file: two more `u32` fields; files without them load as 0, 0.

### Proposed SPEC.md text (new §7.5, wallet protocol)

> ### §7.5 Deposit keys
>
> A wallet that must tell payments apart (a shop's invoices, an exchange's customers) hands out
> **deposit keys**. Deposit key `i` is at `m/352'/7865'/0'/5'/i` (derived like §9.1), x-only, and is
> paid through a version 1 address (§7.4). Each request for a deposit address uses the next unused
> `i`. A payment to deposit key `i` is a `PAY_KEY` output with that key, spent like any key output
> (§2.7).
>
> A wallet MUST recognise payments to every deposit key it has handed out and to at least the
> 1,000 keys after its highest paid one. A restoring wallet derives keys in order, starting with
> that window, and widens it as payments are found; it SHOULD let its operator widen it further. A
> wallet MAY hand out keys past the window, but a restore then finds them only if told to look that
> far.
>
> Deposit keys are reused if a payer pays the same address twice, and anyone who sees the address
> can follow its payments; silent-payment addresses (§9) remain the private default for people.
>
> Vectors: `tests/vectors/wallet_addrs.hex` (`deposit_i` rows)

Plus one line in §7.4: "Version 1 addresses are also how a wallet hands out deposit keys (§7.5)."

### Test-vector plan

- `tests/vectors/gen/gen_vectors.py`: add `deposit_i` rows to `wallet_addrs.hex` in the existing
  `swap_i` shape: `entropy[32] u32le(i) | deposit_sk[32] deposit_x[32] || version 1 address utf-8`,
  for `i` ∈ {0, 1, 999, 1000, 2³¹−1} on the existing test entropies. `rupx_ref.py` already has
  `derive` and `key_address`; it needs no new code.
- Bump the pinned count for `wallet_addrs.hex` in its unit test; `spec_coverage` then passes.
- Write the vectors first and watch the unit test fail before `rupx_keys_branch` exists.

### Tests that would prove it

- **Unit** `test_deposit_keys`: derivation matches every `deposit_i` vector; `deposit_find` finds
  issued keys and keys inside the window and nothing past it; `deposit_used` never goes down.
- **Unit** scan and spend: a block paying deposit keys 0 and 7 adds two `RUPX_COIN_DEPOSIT` coins;
  `rupx_wallet_send` spends them with valid signatures (checked by `rupx_tx_validate`).
- **Integration** `tests/integration/test_deposits.sh` (regtest): hand out 3 addresses, pay index 0
  and 2, pay index 900; restore the words into a fresh data dir; the balance matches and the next
  address handed out is index 901 or later, never a paid one. Then pay index 1,950; a default restore
  misses it, and `--deposit-lookahead 2000` finds it.
- **Property** for the ledger: no index is ever handed out twice, before or after a restore.

### Risks

- An operator who hands out more than 1,000 unpaid addresses in a row and loses the wallet file
  needs to know `--deposit-lookahead`. Mitigation: the `beyond_lookahead` flag, `getwalletinfo`,
  and the guide.
- Deposit addresses are public keys on chain; they are as private as Bitcoin deposit addresses,
  not as private as silent payments. Stated in §7.5 and the guide.
- The known scanner debt (a payment to a high index seen before a lower one in the same block is
  missed until a rescan, `scan.c:133`) must not carry over: deposit scanning widens the window
  before it looks at a block's outputs.

---

## Piece 2. `rupx-walletd`: Bitcoin Core-style JSON-RPC over HTTP

### Scope

A separate program, `rupx-walletd`, that holds one wallet and answers the subset of Bitcoin Core's
wallet and chain JSON-RPC that tier-1 exchanges call. It talks to `rupxd` only through the existing
Unix socket (`src/rupxd/rpc.c`) and links the existing wallet library (`rupx-wallet`,
`src/rupx-cli/CMakeLists.txt:2`).

**Why a separate process:** `rupxd` stays small and wallet-free; a crash or bug in the wallet
service cannot stop the node or touch consensus; the node needs no HTTP stack. Layering holds:
`rupx-walletd` lives in `src/`, which may use the heap and I/O; the consensus libraries are not
touched.

### Shape

- C99, `src/rupx-walletd/`, single-threaded `poll` loop like `rupxd`: one HTTP listener and a sync
  timer. Sync runs in steps of at most 50 blocks between requests, so the service always answers;
  while more than 50 blocks behind, wallet calls reply error `-28` "Loading wallet" as Core does.
- HTTP/1.1, `POST /` and `POST /wallet/<name>` (one wallet; any name maps to it), JSON-RPC 1.0 and
  2.0 bodies, batches (a JSON array of requests), `Connection: close` after each reply. Request body
  at most 4 MB (a raw transaction is up to 1 MB, 2 MB in hex).
- A small hand-written JSON parser (objects, arrays, strings, numbers, true/false/null) with a fuzz
  target. No new vendored library, so no download.
- Amounts are JSON numbers in RUPX with up to 8 decimals, as Core does for BTC. They are parsed
  from the decimal text, never through a float; more than 8 decimals, negative or above the supply
  is error `-3` "Invalid amount".

### Auth and exposure

- **Cookie**, as Core: at start it writes `<datadir>/walletd.cookie` (mode 0600) holding
  `__cookie__:<64 hex random>`, and accepts HTTP Basic auth with it.
- **Hashed credentials**, as Core's `rpcauth`: `-rpcauth=<user>:<salt>$<HMAC-SHA256(salt, password)>`
  in the config file, for software that cannot read a cookie. No plain-text password option.
- **Localhost by default.** It binds `127.0.0.1` and `::1`. It listens on another address only when
  **both** `-rpcbind=<addr>` and `-rpcallowip=<range>` are given and at least one `-rpcauth` is set;
  any one alone is refused at start. Connections from outside the allowed ranges are closed before
  any byte is read. A remote bind prints a warning at start and in `getnetworkinfo` `warnings`.
- **No TLS in the C code.** The guide recommends an SSH or WireGuard tunnel in front of any remote
  use.
- Default ports: 7866 mainnet, 17866 testnet, 27866 regtest (P2P port + 1).

### Keys in memory: locked and unlocked

The wallet file is encrypted as a whole (`walletdb.c`), so the service needs the passphrase at start
(`-passphrasefile`, or `RUPX_WALLET_PASSPHRASE` as `rupx-cli` uses). After loading it keeps only
what scanning needs: the scan key `b_scan`, public keys, and a pre-derived window of deposit and swap
public keys (the "keypool"). It wipes the seed and spend keys. This matches Core's encrypted wallet:

- `walletpassphrase <pass> <seconds>` re-reads the file, re-derives the secrets, refills the keypool
  and allows sends until the timeout; `walletlock` wipes them again. `-unlocked` starts unlocked
  for operators who want Core's unencrypted behaviour.
- `getnewaddress` while locked takes from the keypool; when it is empty, error `-12`
  "Keypool ran out", as Core.

### Methods

Reply shapes follow Core v27 field names. Fields Core has that RUPX cannot fill are **left out**,
not faked. Unknown methods: `-32601` "Method not found".

| Method | Params | Result (RUPX notes) |
|---|---|---|
| `getblockchaininfo` | — | `chain` (`main`/`test`/`regtest`), `blocks`, `headers`, `bestblockhash`, `difficulty`, `mediantime`, `verificationprogress`, `initialblockdownload`, `pruned:false`, `warnings:""`. No `chainwork`, `size_on_disk`, `softforks` |
| `getblockcount` | — | tip height |
| `getbestblockhash` | — | tip hash |
| `getblockhash` | height | hash |
| `getnetworkinfo` | — | `version`, `subversion`, `connections`, `relayfee` (RUPX/kB), `warnings` |
| `getwalletinfo` | — | `walletname`, `balance`, `unconfirmed_balance`, `immature_balance`, `txcount`, `keypoolsize` (deposit keys pre-derived and unused), `unlocked_until`, `deposit_next`, `deposit_used` |
| `getnewaddress` | label?, type? | a fresh deposit address (§7.5). `type` other than omitted or `"bech32m"` is `-5`. A label is stored by the service |
| `getaddressinfo` / `validateaddress` | address | `isvalid`, `address`, `ismine`, `iswatchonly:false`, `isscript`, `iswitness:false`, `labels`, and RUPX fields `rupx_version` (0 silent payment, 1 key, 2 script, 3 savings) and `rupx_payload` (hex). No `scriptPubKey` |
| `getbalance` | "*", minconf, include_watchonly | everyday pocket: deposit, silent-payment, key, mining and swap coins, mature, with at least `minconf`. Savings (`PAY_PQ`) excluded |
| `getreceivedbyaddress` | address, minconf | total paid to that deposit address |
| `listreceivedbyaddress` | minconf, include_empty | per deposit address: `address`, `amount`, `confirmations`, `label`, `txids` |
| `listunspent` | minconf, maxconf, addresses | `txid`, `vout`, `address`, `label`, `amount`, `confirmations`, `spendable`, `solvable`, `safe`. No `scriptPubKey`, `desc` |
| `listtransactions` | "*", count, skip | entries `address`, `category` (`receive`/`send`/`generate`/`immature`), `amount`, `vout`, `fee` (sends), `confirmations`, `blockhash`, `blockheight`, `blocktime`, `txid`, `time`, `timereceived`, `label`. No `bip125-replaceable`, `wtxid` |
| `listsinceblock` | blockhash, target_confirmations | `transactions`, `removed` (wallet entries in blocks a reorg took away), `lastblock` |
| `gettransaction` | txid | `amount`, `fee`, `confirmations`, `blockhash`, `blockheight`, `blocktime`, `txid`, `time`, `details[]`, `hex` |
| `sendtoaddress` | address, amount, comment, comment_to, subtractfeefromamount | txid. Any address version; a silent-payment address works because everyday coins are key inputs |
| `sendmany` | "", {address: amount}, minconf, comment, [subtractfeefrom] | txid. At most 16 recipients (`send.c:76`) |
| `estimatesmartfee` | conf_target | `feerate` in RUPX per kB of plain bytes (no weight units), `blocks` |
| `getrawtransaction` | txid, verbose=false | hex, from the node (`rupxd getrawtransaction`); verbose `true` is `-8` |
| `sendrawtransaction` | hex | txid, from the node |
| `walletpassphrase`, `walletlock` | as Core | see above |
| `help`, `uptime`, `stop` | — | as Core |

Not offered, with `-32601`: PSBT calls, `importprivkey`, `importaddress`, `importdescriptors`,
`dumpprivkey`, `signrawtransactionwithkey`, `createrawtransaction`, `fundrawtransaction`, `bumpfee`
(no replace-by-fee in RUPX), `abandontransaction`, `settxfee`, `lockunspent`. Tier-2 tools cover
building and signing.

**Notifications**, as Core: `-walletnotify=<cmd>` runs when a wallet transaction is first seen in the
pool and again when it confirms; `-blocknotify=<cmd>` runs on each new tip. `%s` is replaced by the
txid or block hash. Commands run through `/bin/sh -c` like Core; the replacement is always 64 hex
characters, so nothing from the network reaches the shell.

**Error codes** as Core: `-1` misc, `-3` amount, `-5` invalid address, `-6` insufficient funds,
`-8` invalid parameter, `-12` keypool ran out, `-13` unlock needed, `-14` wrong passphrase, `-25`/`-26`
rejected by the node, `-28` warming up, `-32601` unknown method, `-32700` parse error.

### Where it differs from Bitcoin Core (stated in the guide)

- **Txid byte order.** A RUPX txid is shown as its hash bytes in order (§2.3); Bitcoin shows them
  reversed. Tier-1 code treats txids as opaque strings, so it is unaffected. Explorers use the same
  order.
- **Addresses**: bech32m with hrp `rupx`/`trupx`/`rrupx`, version byte first (§7.4). `getnewaddress`
  always returns version 1. Silent-payment addresses (version 0) are valid destinations.
- **2-minute blocks**: confirmation counts mean five times less wall time than Bitcoin's.
  Coinbase outputs mature after 180 blocks (6 hours).
- **No segwit, no weight, no RBF**: fee rate is per plain byte; the signature is not malleable into
  a new txid; a stuck payment is not bumped, it waits or is replaced by a double-spend the wallet
  builds itself (not offered in v1).
- **Two pockets**: savings (`PAY_PQ`) are outside every balance call.

### Changes outside the new program (all non-consensus)

1. `rupxd getinfo` adds `mediantime` and `bits` (for `getblockchaininfo` without reading 11 headers).
2. **Reorg handling in the wallet.** Today a reorg rewinds the wallet to its birth height and
   rescans everything (`scan.c:246`). For a busy wallet a year old that is ~260,000 blocks.
   The wallet keeps the last 100 block hashes it scanned and rewinds to the fork point instead,
   recording what it removed for `listsinceblock`.
3. **One writer.** `rupx-walletd` takes an exclusive `flock` on the wallet file; `rupx-cli` takes
   the same lock and refuses to open a wallet the service holds.
4. A locked in-memory state for `rupx_wallet` (secrets wiped, public windows kept), distinct from
   `watch_only`, which today turns swap and deposit scanning off.

### Tests that would prove it

- **Unit**: JSON parser (valid, invalid, deep nesting, huge numbers), amount parsing (exact for all
  8-decimal values, `-3` on 9 decimals), HTTP request parsing, cookie auth (missing, wrong, right).
- **Fuzz**: `fuzz_walletd_request` over the HTTP + JSON path. Added to the T126 campaign list.
- **Integration** `tests/integration/test_walletd.sh` on regtest, driven by `curl` only, as an
  exchange would: `getnewaddress` ×3, pay two of them from a second wallet, `walletnotify` fires for
  each (pool, then block), `listsinceblock` returns them, `getreceivedbyaddress` per address,
  `sendtoaddress` to a version 1 and a silent-payment address, `gettransaction` on it. Then a forced
  reorg (competing regtest chains, as `test_doublespend.sh` builds them) and `listsinceblock` lists the removed entry.
- **Compatibility smoke**: run the methods above through `python-bitcoinrpc`'s `AuthServiceProxy`
  (or `bitcoin-cli -rpcconnect -rpcport -rpccookiefile`) against the service, to prove
  off-the-shelf Bitcoin client code works unchanged. Needs a download, so owner approval first.
- **Locked mode**: with the service locked, `sendtoaddress` is `-13`, `getnewaddress` works until
  the keypool is empty, then `-12`; a memory dump of the locked process has no seed (checked by
  searching the process memory for the known regtest seed bytes in the test).

### Risks

- **New network-facing code holding a hot wallet.** Localhost by default, cookie or hashed
  credentials, fuzzing and locked mode reduce it. It is in the outside-audit scope (T133), but there
  is no audit budget now, so the guide and every release note call it **unaudited** until it is
  audited. (Whether mainnet may launch without T133 at all is an owner decision about mainnet, outside
  this spec.)
- **Remote binding.** Plain HTTP across a network leaks credentials and amounts; the two-flag rule,
  the start warning and the tunnel advice are the mitigation.
- **A hand-written HTTP and JSON stack in C.** Kept to one request per connection and a 4 MB cap;
  fuzzed. A vendored parser (e.g. jsmn) would need a download and owner approval.
- **Behaviour drift from Core.** Exchanges test against Core's exact behaviour in edge cases
  (`minconf` 0, immature coins, `listsinceblock` with a reorged block hash). The guide lists every
  known difference; the smoke test catches field-name mistakes.
- **Sync latency.** The service polls `rupxd` (every 2 s) because the node has no push. Notifications
  can lag a block by up to 2 s; acceptable at 2-minute blocks.

---

## Piece 3. TypeScript library for tier 2

### Scope

In `contrib/js/`; the package name is chosen when it is published (not before testnet has run). Same scope as `contrib/basicswap/rupx_swap.py`,
plus what a withdrawal service needs: build payments to any address type and sign them, with the
signing passed in or done by the library.

| Module | Functions | Mirrors |
|---|---|---|
| encoding | `varint`, `Reader`, hex helpers | `rupx_swap.py` `varint`, `Reader` |
| tx | `parseTx`, `serializeBase`, `serializeFull`, `txid`, `wtxid`, `sighash(tx, spent, i)`, `sizeBound` | `parse_tx`, `ser_base`, `txid`, `sighash`; `send.c` `rupx_send_size_bound` |
| address | `decodeAddress` → `{net, version, payload}` or `{net, version:0, bScan, bSpend}`; `keyAddress`, `scriptAddress`, `pqAddress`, `spAddress`; checks a version 1 key is on the curve | `key_address`, `script_address`, §7.4, §9.1 |
| script | `htlcScript`, `parseHtlc`, `jointScript(k, keys)`, `scriptHash` | `htlc_script`, `parse_htlc`, §7.3 |
| build | `buildPayment({inputs, outputs, change, feeRate})` → unsigned tx + spent list; `signInputs(tx, spent, signer)` | `rupx_wallet_send` |
| silent payments | sending only: `spOutputs(inputSecrets, outpoints, recipients)` (§9.2, §9.3) | `rupx_ref.py` `sp_send` |
| swap | `spendHtlc` (claim or refund), `findPreimage` | `spend_htlc`, `find_preimage` |
| node (Node.js only) | `rpc(socketPath, ...args)` over the `rupxd` Unix socket | `rpc` |

- **Signing passed in:** `signer(msg32, inputIndex) → sig64` for HSMs and remote signers, and a
  default signer from a secret key. **Silent-payment recipients are the exception**: §9.3 needs the
  sum of the input secret keys, so a payment to a version 0 address needs the secrets in process (or
  an HSM that does ECDH). The library says so in its error, and the guide says it.
- **Out of scope:** receiving silent payments (tier-2 receivers use their own version 1 keys or
  §7.5 deposit keys), SLH-DSA signing (a TS library can pay a version 3 address but not spend one),
  wallet storage, key derivation from 24 words (integrators manage their own keys; a `derive`
  helper can come later if asked).
- **Dependencies:** `@noble/curves` and `@noble/hashes`, pinned to exact versions with a lockfile
  and integrity hashes. They are zero-dependency and externally audited; the Python library could
  use stdlib only, but JavaScript has no synchronous SHA-256 in browsers and no secp256k1. Approved
  by the owner (2026-12-20).
- ESM, TypeScript, Node 20+ and browsers, BigInt for amounts.

### Tests that would prove it

- **Vectors**, read straight from `tests/vectors/*.hex`, never copied: `encoding.hex`, `hash.hex`,
  `bip340.hex`, `tx.hex` (parse, txid, wtxid, every `ERR:` case rejected with the same name),
  `sighash.hex`, `bech32m.hex`, `wallet_addrs.hex` (versions 1–3, and the §7.5 rows once they exist),
  `silentpay.hex` (sending side).
- **Differential** `ts_differential` (CTest): a Python script using `rupx_ref.py` writes 10,000 random
  transactions, scripts and addresses; the TS library must reproduce every byte and every
  rejection.
- **Regtest** `tests/integration/test_swap_ts.sh`, mirroring `test_swap_python.sh`: claim and refund
  real HTLC locks, then pay a version 1 address, a deposit address (§7.5) and a silent-payment address
  from TS-signed transactions; `rupx-cli` sees each payment.
- CTest runs these when `node` is on the path and reports them as **skipped** (not passed) when it
  is not.

### Risks

- **A second implementation can drift.** The vectors and the differential test are what keep it
  honest; it has no other authority. SPEC.md stays the source.
- **Node.js in CI.** A new toolchain on CI and on the owner's machine.
- **Supply chain.** Two npm packages, pinned and integrity-checked. Not published to npm until the
  testnet has run; account and name are settled then.
- **Silent-payment sending with HSM keys** is not possible; the error and the guide must make that
  plain so nobody builds a payment that cannot be paid.

---

## Piece 4. The integrator guide

### Scope

`docs/integrators.md`, linked from the README and the website's developer page. It sorts the reader
into a tier in its first screen and then gives each tier exactly what it needs.

### Contents

1. **Which tier are you?** Three questions: does your system only call a node wallet? Do you build
   and sign transactions yourself? Do you need RUPX transactions to be Bitcoin transactions? Each
   answer links to its section.
2. **Network facts** in one table: decimals 8 (1 RUPX = 10⁸ paisa), 2-minute blocks, coinbase
   maturity 180, address hrps and versions, ports (P2P 7865/17865/27865, `rupx-walletd`
   7866/17866/27866), fee per plain byte, minimum relay fee 10 paisa/byte, txid byte order,
   recommended deposit confirmations (**30**, one hour, for now), supply and end of issuance.
3. **Tier 1.** Run `rupxd` and `rupx-walletd`; the method table above; every difference from Core;
   deposit addresses and the look-ahead rule; backup (24 words plus your highest deposit index);
   notifications; locked mode; remote access (both `-rpcbind` and `-rpcallowip`, hashed credentials,
   behind an SSH or WireGuard tunnel); `rupx-walletd` is **unaudited** until audited.
4. **Tier 2.** SPEC.md (§2, §7, §9), the vectors and how to run them, `rupx_ref.py`, the TS library,
   `rupx_swap.py`, the `rupxd` socket RPC (`findoutputs`, `gettxout`, `getrawtransaction`,
   `sendrawtransaction`, `estimatefee`). Pitfalls: do not reverse txids; sighash commits to every
   spent amount; silent-payment sending needs input secrets; `PAY_SCRIPT`/`PAY_PQ`-only spends cannot
   pay silent-payment addresses. **First case: BasicSwap**, `docs/basicswap.md`.
5. **Tier 3, declined**, with the reasons below and the way to get the same result in tier 1 or 2.
6. **How to ask.** An integrator's request that an edge piece can meet is welcome as an issue; one
   that needs a consensus change gets this page as the answer.

### Tests that would prove it

- `tests/docs/`: a check that every method in the guide's tier-1 table is answered by
  `rupx-walletd help`, and every file the guide names exists (the same style as `spec_coverage`).
- The website build picks it up like the other docs pages.
- T130-style check: one person from outside the project follows tier 1 to a working regtest deposit
  and withdrawal without help (time it).

### Risks

- It goes stale as pieces land. The doc check above catches missing methods and files, not wrong
  prose.

---

## Why tier 3 is declined

"Make RUPX transactions Bitcoin-shaped before mainnet" means: `scriptPubKey` outputs, Bitcoin's
script and sighash, ECDSA or P2WPKH-style 20-byte key hashes, `OP_HASH160`. We decline it because:

1. **It is the opposite of the policy.** It changes consensus for integrators. Once done for one,
   every later integrator's habits become a reason to change consensus again.
2. **It resets the launch clock.** Consensus changes now reopen the audit scope (T133), restart the
   3-month public testnet (T132), and need new SPEC text, vectors, fuzzing (T126) and Shariah
   rationale entries. Months, for a cost the edge pieces remove in weeks.
3. **It does not buy real compatibility.** RUPX headers carry RandomX and merge-mining proofs (§4,
   §5.4–5.5), its blocks and network messages are its own (§4, §6), and its addresses carry their
   own hrp. A Bitcoin-shaped transaction would still need a RUPX node, RUPX chain parameters and
   RUPX address handling in every integrator. The only way to be "just Bitcoin" is to be a Bitcoin
   Core fork, which is a different project.
4. **It costs things RUPX chose on purpose.** Silent payments by default (§9), post-quantum savings
   outputs (§2.1 `PAY_PQ`), Schnorr-only keys with no signature malleability, typed outputs that a
   microcontroller can check (§2.1), and a sighash that lets an offline signer verify the fee (§2.6).
   Adding ECDSA and hash-of-key outputs adds attack surface and code that must build for MCUs.
5. **BasicSwap needed no consensus change.** The RUPX side (four node calls, per-swap keys and a
   Python library) is built and tested on regtest. No BasicSwap swap has run yet: the rest is a change
   in BasicSwap's core, which hard-codes Bitcoin script (basicswap/basicswap#948, unanswered).

What we offer instead: tier 1 for software that only calls a wallet, tier 2 libraries and vectors
for software that builds transactions.

---

## Order of work and rough size

BasicSwap is the first DEX, so it comes before any tier-1 work (owner, 2026-12-20).

| # | Work | Starts when | Size (agent days, rough) |
|---|---|---|---|
| 1 | §7.5 deposit keys: SPEC text, vectors, wallet, `rupx-cli` commands, tests | now | 2–3 |
| 2 | BasicSwap adaptor-signature route: BIP340 Schnorr adaptor signatures behind BasicSwap's `signTxOtVES` / `verifyTxOtVES` / `decryptOtVES` / `recoverEncKey` coin-interface methods (its core treats those signatures as opaque); the lock is a RUPX 2-of-2 (`k-of-n(2, A, B)`) with a CSV refund path. Own spec first; new crypto, so it joins the audit scope | the maintainers answer basicswap/basicswap#948 | to be sized in its spec |
| 3 | `rupx-walletd` (piece 2), with its wallet groundwork (fork-point reorg rewind, file lock, locked state, `rupxd getinfo` fields, unconfirmed incoming payments) | a tier-1 exchange or processor is in view | 10–13 |
| 4 | TypeScript library (piece 3) | a consumer appears | 5–7 |
| 5 | Integrator guide (piece 4) | drafted after 1; each tier's section when its piece lands | 1 |

The Python library (`contrib/basicswap/rupx_swap.py`) already covers BasicSwap's language, so the
TypeScript library is not on the BasicSwap path. None of this touches consensus, so none of it moves
T132–T134.

## Facts this spec relies on (checked 2026-12-20)

- Swap keys: `src/rupx-cli/keys.c:169` (hardened only), `walletdb.c:150–200`, `scan.c:122–127`,
  `send.c:46–52`, gap 20 (`wallet.h:107`).
- Wallet library already separate: `rupx-wallet` in `src/rupx-cli/CMakeLists.txt:2`.
- Reorg handling rescans from birth: `scan.c:238–250`.
- `rupxd` RPC methods: `getinfo`, `getblockhash`, `getblock`, `gettweaks`, `getrawmempool`,
  `getmempooltweaks`, `gettxout`, `getrawtransaction`, `findoutputs`, `sendrawtransaction`,
  `estimatefee` (fixed at `RUPX_MIN_RELAY_FEERATE` = 10 paisa/byte), and others (`rpc.c`).
- `contrib/basicswap/rupx_swap.py` and `docs/basicswap.md`: read from `100x/desktop-wallet`
  (878afbf, 990d3f5); see "Base" above.
- BasicSwap's core builds the swap script as Bitcoin script with 20-byte key hashes
  (`atomic_swap_1.buildContractScript`, `basicswap.py:13436`), read at their commit `ba9db2e` and
  recorded in the BasicSwap plan on `100x/desktop-wallet`. This is the tier-3 pressure in practice.

## Decisions (owner, 2026-12-20)

1. **Deposit keys, not silent-payment labels**, with a 1,000-key look-ahead past the highest paid
   deposit key. The owner delegated the call. Reason: exchanges hand out addresses in bulk before
   deposits arrive, and Bitcoin Core keeps a 1,000-key pool.
2. **`rupx-walletd` listens on localhost by default.** Remote access only when both `-rpcbind=<addr>`
   and `-rpcallowip=<range>` are given, with hashed credentials (Core `rpcauth` style), and a warning
   at start. No TLS in C; the guide recommends an SSH or WireGuard tunnel in front.
3. **`rupx-walletd` is in the outside-audit scope**, but there is no audit budget now: the guide and
   release notes label it "unaudited" until it is audited. Skipping T133 entirely would be an owner
   decision about mainnet, outside this spec.
4. **TypeScript library:** use `@noble/curves` and `@noble/hashes`; do not publish to npm until the
   testnet has run; choose the package name then.
5. **Deposits:** the guide recommends 30 confirmations for now.
6. **BasicSwap is the first DEX.** Order of work: deposit keys (§7.5); then the BasicSwap
   adaptor-signature route, after the maintainers answer basicswap/basicswap#948; then
   `rupx-walletd` when a tier-1 exchange is in view; then the TypeScript library when a consumer
   appears.
