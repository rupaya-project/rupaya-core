# Feature Specification: Rupaya (RUPX) Protocol v1

**Feature Branch**: `001-rupx-protocol-v1`

**Created**: 2026-11-29

**Status**: Draft

**Input**: User description: "A cryptocurrency for the people, by the people, following Islamic
principles. Name Rupaya, ticker RUPX, domain rupaya.io. Global. Censorship-, takedown- and
war-resilient; resistant to capture by any central power (CBDC regimes, states, cabals); its own
minimal instruction set so it runs on any device." Design decisions agreed in brainstorming:
clean start (no link to the 2018 RUPX chain); fixed supply via a 2-year CPU fair-mint window;
money-only base layer; internet + offline transports at launch with plumbing for radio/satellite;
private identities with public amounts; no Shariah board; 100,000,000 RUPX; clean-room protocol
with C99 reference implementation; Monero merge-mining.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Send and receive money peer-to-peer (Priority: P1)

A person anywhere in the world creates a wallet on an ordinary device, shares one address, and
receives and sends RUPX with no account, identity check, or permission from anyone.

**Why this priority**: This is the currency's core purpose; every other story depends on it.

**Independent Test**: On a test network, two wallets with no prior relationship exchange a payment;
both see it confirmed; an observer of the ledger cannot tell that two payments to the same address
went to the same person.

**Acceptance Scenarios**:

1. **Given** a new wallet, **When** the user creates it, **Then** it works without any personal
   information, registration, or contact with a central service.
2. **Given** a funded wallet, **When** the user pays a published address, **Then** the payment
   confirms and the recipient's wallet detects it.
3. **Given** two payments to the same published address, **When** an observer reads the ledger,
   **Then** nothing on the ledger links the two payments to each other or to the address.
4. **Given** any user, **When** they attempt to spend coins they do not hold or have already
   spent, **Then** the network rejects the spend.

---

### User Story 2 - Fair mint: anyone can earn new coins for two years (Priority: P1)

Anyone with an ordinary computer can mine RUPX from the first block. Nobody — including the
founders — receives coins any other way. After two years, no new coins are ever created.

**Why this priority**: Fair, permissionless distribution is the "by the people" promise and the
only way coins come into existence.

**Independent Test**: Run the network through the full issuance schedule in simulation and confirm
the issued total, per-block amounts, and zero issuance afterwards.

**Acceptance Scenarios**:

1. **Given** the published software, **When** anyone starts mining on a consumer CPU, **Then** they
   can produce valid blocks and earn the block reward.
2. **Given** the genesis block, **When** anyone inspects it, **Then** it pays no spendable coins and
   contains a public commitment proving it was not created before its announced date.
3. **Given** the end of the mint window, **When** any block after it claims a reward above fees,
   **Then** the network rejects that block.
4. **Given** the full chain, **When** anyone totals all issued coins, **Then** the total is exactly
   100,000,000.00000000 RUPX.

---

### User Story 3 - Pay and receive while the internet is down or censored (Priority: P1)

A person in a region under internet shutdown or heavy censorship can still sign a payment, hand
it to the recipient face-to-face or over local links, and have it settle when any connection is
available.

**Why this priority**: Surviving shutdowns, firewalls and war is the defining requirement.

**Independent Test**: With nodes fully disconnected from the internet, move a signed payment by
QR code, SMS, file/USB, and local mesh, then reconnect one node and confirm the payment settles.

**Acceptance Scenarios**:

1. **Given** no internet, **When** the payer signs a payment, **Then** it can be transferred as a
   single QR code, at most two SMS messages, a file, or over Bluetooth/Wi-Fi to a nearby device.
2. **Given** a payment received offline, **When** the recipient views it, **Then** the wallet
   clearly shows it as "signed (offline) — not yet final", distinct from "seen by network" and
   "confirmed".
3. **Given** national-level blocking of known crypto traffic, **When** a node connects through
   anonymity networks or disguised traffic, **Then** it stays in sync with the network.
4. **Given** two network halves that were separated and then rejoin, **When** they reconnect,
   **Then** all nodes converge on one chain and every still-valid transaction from the losing
   side is re-offered for inclusion.
5. **Given** someone spends the same coins on both sides of a split, **When** the halves rejoin,
   **Then** exactly one spend survives and affected wallets flag the other as failed.

---

### User Story 4 - Protect savings and family wealth (Priority: P2)

A family holds funds jointly (multi-signature), uses an arbiter-backed escrow for trade, and sets
up an inheritance path so that if the owner is inactive for a chosen period, an executor or
heirs can recover the funds and distribute them by Islamic inheritance shares.

**Why this priority**: Core Islamic-finance-adjacent needs that require no interest or speculation.

**Independent Test**: On a test network, create each arrangement, then exercise every spend path
(normal, joint, arbiter, inactivity recovery) and confirm only authorised paths succeed.

**Acceptance Scenarios**:

1. **Given** a 2-of-3 joint account, **When** only one key signs, **Then** the spend is rejected;
   **When** two sign, **Then** it succeeds.
2. **Given** an inheritance arrangement with an N-month inactivity period, **When** heirs try to
   spend before N months, **Then** it is rejected; after N months with no owner activity, it succeeds.
3. **Given** the owner is active, **When** the owner moves the funds at any time, **Then** it succeeds.
4. **Given** two parties on different chains, **When** they perform an atomic swap, **Then**
   either both receive their coins or neither does, with no exchange involved.

---

### User Story 5 - Run a node on almost any device (Priority: P2)

A volunteer runs a full or light node on a Raspberry Pi, an old phone, or an old laptop. A
hardware developer can verify transactions on a small microcontroller.

**Why this priority**: The more devices that can participate, the harder the network is to stop.

**Independent Test**: Build and run the validation component on each target class and pass the
published test vectors.

**Acceptance Scenarios**:

1. **Given** a low-cost single-board computer, **When** it runs a full node, **Then** it keeps up
   with the chain.
2. **Given** a phone with intermittent connectivity, **When** it runs a light wallet, **Then** it
   can verify its own payments using block headers and proofs only.
3. **Given** a 32-bit microcontroller, **When** it runs the validation core, **Then** it passes
   all published transaction and script test vectors.

---

### User Story 6 - Verify everything, trust no one (Priority: P2)

Any person, scholar, or developer can read the full rules, reproduce the official software
from source, check the supply, and read the Shariah rationale — and judge it themselves.

**Why this priority**: Transparency (avoiding gharar) and resistance to capture both require it.

**Independent Test**: An independent party rebuilds the release from source, gets byte-identical
binaries, and reimplements a validation rule from the specification alone, passing test vectors.

**Acceptance Scenarios**:

1. **Given** the published source, **When** anyone builds it, **Then** the result is
   byte-identical to the signed release.
2. **Given** only the specification, **When** a developer implements transaction validation,
   **Then** their implementation agrees with the reference on all test vectors.
3. **Given** the project website is taken down, **When** a user looks for software, chain data, or
   the spec, **Then** they are available through torrents, IPFS, onion services, and file bundles.
4. **Given** the Shariah rationale document, **When** a reader reviews it, **Then** each Islamic
   principle (no riba, no maysir, no gharar, mining-only issuance) is mapped to the rule enforcing it.

---

### User Story 7 - Long-term security without new coins (Priority: P3)

After issuance ends, the network stays secure through fees and through Monero miners who can
merge-mine RUPX at negligible extra cost.

**Why this priority**: Matters most after year two, but the mechanism must exist at launch.

**Independent Test**: On a test network, produce valid blocks both by standalone mining and by
merge-mining, and confirm difficulty adapts to large, sudden hashrate swings.

**Acceptance Scenarios**:

1. **Given** a Monero miner, **When** they include a RUPX commitment in their work, **Then** valid
   RUPX blocks can be produced from it.
2. **Given** hashrate drops by 90% suddenly, **When** subsequent blocks are mined, **Then** block
   times return to target within a bounded number of blocks.

---

### Edge Cases

- A block claims a reward one paisa above the schedule → rejected.
- A transaction's outputs exceed its inputs, or any amount arithmetic would overflow → rejected.
- A script exceeds its execution budget or size limit → rejected; no script can run forever.
- A malformed or truncated message arrives over any transport → discarded; the sending peer is
  penalised; the node does not crash.
- Power loss mid-write → on restart, the node recovers a consistent state without manual repair.
- A wallet receives an offline payment whose inputs were already spent → shown as failed once the
  network is reachable.
- Clock skew on an offline device → block timestamps outside allowed bounds are rejected; offline
  payment signing does not depend on accurate time.
- The founding developers stop all work → the network continues unchanged.
- An SMS gateway node is malicious → it can only delay or drop payments, never alter them.

## Requirements *(mandatory)*

### Functional Requirements

**Capture resistance**

- **FR-001**: The system MUST NOT contain any privileged key, administrator, pause, freeze,
  blacklist, reversal, alert, or checkpoint mechanism.
- **FR-002**: The system MUST NOT require or record personal identity for any operation.
- **FR-003**: The system MUST operate with no dependency on DNS, the project website, app stores,
  cloud providers, or any single organisation.

**Money and supply**

- **FR-004**: Total supply MUST be exactly 100,000,000.00000000 RUPX; the smallest unit (paisa)
  MUST be 10⁻⁸ RUPX.
- **FR-005**: Coins MUST be issued only as block rewards in blocks 1 through 525,600, at an equal
  amount per block, with the rounding remainder added to block 525,600; all later blocks MUST
  carry zero issuance.
- **FR-006**: The genesis block MUST be unspendable and MUST commit to a verifiable public
  reference from its launch day.
- **FR-007**: There MUST be no pre-mine, developer fee, founder allocation, or sale.
- **FR-008**: Fees MUST equal inputs minus outputs and go entirely to the block producer.
  Consensus requires only a fee ≥ 0; each node MUST enforce a configurable minimum fee rate as
  relay policy to deter spam (no central party sets it).

**Islamic principles**

- **FR-009**: No rule or instruction MUST be able to create coins, pay yield on held or locked
  coins, depend on external data feeds, or produce randomness-dependent payouts.
- **FR-010**: A Shariah rationale document MUST be published with the specification, mapping each
  principle to the enforcing rule; there is no Shariah authority within the system.

**Transactions and spending rules**

- **FR-011**: The system MUST support payments, k-of-n multi-signature, absolute and relative time
  locks, hash locks, 2-of-3 escrow, inactivity-based inheritance recovery, and atomic swaps.
- **FR-012**: Every spending rule MUST complete within a fixed, bounded cost; unbounded
  computation MUST be impossible.
- **FR-013**: The system MUST NOT support general-purpose programs, user-issued tokens, or
  covenants in v1.
- **FR-014**: A standard payment (1 input, 2 outputs) MUST be no larger than 200 bytes so it fits
  a single QR code and at most two binary SMS.
- **FR-015**: Transaction identifiers MUST NOT change if signatures are altered (no malleability).

**Privacy**

- **FR-016**: Recipients MUST be able to publish one reusable address while every received payment
  lands at a distinct, unlinkable on-ledger destination.
- **FR-017**: Amounts MUST be public so anyone can audit total supply.

**Consensus and security**

- **FR-018**: Blocks MUST be produced by CPU-friendly proof of work, either standalone or merged
  with Monero mining, with a 2-minute target interval.
- **FR-019**: Difficulty MUST adjust every block and recover from sudden hashrate changes.
- **FR-020**: Nodes MUST follow the valid chain with the most cumulative work.
- **FR-021**: Rule upgrades MUST only activate through miner signalling and voluntary node adoption.

**Networking and resilience**

- **FR-022**: All network data MUST use a single transport-independent message format.
- **FR-023**: At launch, nodes MUST be able to exchange data over direct internet connections,
  anonymity networks, disguised traffic, QR codes, SMS via gateways, files/USB, and local
  Bluetooth/Wi-Fi mesh.
- **FR-024**: New transports (long-range radio, HF, satellite broadcast) MUST be addable without
  changing consensus or validation.
- **FR-025**: Peer discovery MUST work without DNS, using built-in seeds (including anonymity-network
  addresses), peer exchange, and shareable peer lists.
- **FR-026**: Light wallets MUST verify their own payments using block headers and proofs only.
- **FR-027**: Wallets MUST show three distinct payment states: signed-offline, seen-by-network,
  and confirmed (with confirmation count).

**Robustness and verifiability**

- **FR-028**: Malformed input from any source MUST be rejected without crashing the node.
- **FR-029**: Nodes MUST recover a consistent state after abrupt power loss.
- **FR-030**: The complete rules, byte formats, and test vectors MUST be published as a
  specification sufficient for independent reimplementation.
- **FR-031**: Releases MUST be reproducible from source and signed by multiple independent developers.
- **FR-032**: Software, chain data, and specification MUST be distributed through channels that
  survive takedown of the project website (torrent, IPFS, onion, file bundles).
- **FR-033**: The validation core MUST run on a 32-bit microcontroller.

### Key Entities

- **RUPX / paisa**: The unit of account; 1 RUPX = 100,000,000 paisa.
- **Address**: A reusable public identifier a recipient shares; reveals nothing on the ledger.
- **Output**: A discrete amount of coins locked by a spending rule; either unspent or spent.
- **Transaction**: Consumes outputs and creates new ones; carries signatures separately from its identity.
- **Spending rule**: A bounded program defining who can spend an output and when.
- **Block / header**: An ordered batch of transactions; the header alone proves work and links the chain.
- **Message envelope**: The single wire format carried by every transport.
- **Transport**: A medium (internet, Tor, QR, SMS, file, mesh, future radio) declaring its capabilities.
- **Wallet payment state**: signed-offline → seen-by-network → confirmed(N) / failed.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: An independent audit of the full simulated chain finds total issuance exactly equal
  to 100,000,000.00000000 RUPX and zero issuance after block 525,600.
- **SC-002**: A standard payment encodes in one QR code and ≤2 SMS in 100% of test cases.
- **SC-003**: A payment signed fully offline settles within 10 minutes of any one participant
  regaining connectivity.
- **SC-004**: After a simulated network split of up to 7 days, 100% of nodes converge on one chain
  within 30 minutes of reconnection.
- **SC-005**: A new user can create a wallet and receive a first payment in under 5 minutes with
  no personal information.
- **SC-006**: A full node keeps pace with the chain on a single-board computer costing under US$100.
- **SC-007**: At least one independent party reproduces release binaries byte-for-byte before mainnet.
- **SC-008**: After a 90% sudden drop in hashrate, average block time returns to within 20% of
  target within 100 blocks.
- **SC-009**: Zero crashes across ≥1 billion fuzzed inputs to every parser before mainnet.
- **SC-010**: Public testnet runs ≥3 months and an independent security audit closes with no
  unresolved critical findings before mainnet.
- **SC-011**: On the SC-006 device, initial sync of one year of chain (262,800 blocks), with
  every header's proof of work verified, completes within 24 hours, shows progress, and resumes
  after interruption without restarting.

## Assumptions

- Clean start: no relationship with the 2018 Rupaya chain, its holders, or its code.
- Monero continues to support merge-mining tags in its coinbase; standalone mining remains valid
  if it does not.
- SMS relay depends on volunteer gateway nodes; the protocol treats them as untrusted.
- Islamic finance contracts (murabaha, musharakah, mudarabah, qard hasan, waqf, zakat tools) are
  out of scope for v1 and will be built as layers above the base protocol.
- Long-range radio, HF, and satellite transports are out of scope for v1 beyond the plug-in interface.
- Optional full amount privacy is out of scope for v1.
- Wallet apps beyond a reference command-line wallet, and the rupaya.io site content, are separate
  features with their own specs.
- Legal and regulatory status varies by country; the protocol does not adapt to any jurisdiction.
