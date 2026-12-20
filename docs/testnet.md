# Running the Rupaya testnet

The testnet is a public practice network. Its coins are worthless, and it runs **exactly the
mainnet rules**: the same block size, difficulty algorithm, issuance schedule, scripts and
transports. Only the network's name differs: its magic bytes, port, address prefix and genesis
block. Mainnet launches only after the testnet has run for at least 3 months and an independent
security audit has closed with no unresolved critical findings (SC-010, constitution
Principle V). This guide is for anyone who wants to help: run a node, mine, break things, or keep
a seed node up.

Nobody runs the testnet. There is no operator, no faucet and no reset switch. Like mainnet, it
exists for as long as people run nodes.

## Parameters

| | Testnet | Mainnet |
|---|---|---|
| Network magic | `72 75 70 74` ("rupt") | `52 55 50 58` ("RUPX") |
| P2P port | 17865 | 7865 |
| Address prefix | `trupx1…` | `rupx1…` |
| Genesis | 2026-12-01, headline "Rupaya testnet genesis: for the people, by the people" | mined on launch day (T134) |
| Easiest target | `0x1f00ffff` (about 65,536 hashes per block) | the same |
| Block time, difficulty, issuance, maturity | 120 s, LWMA-1, 190.25875190 RUPX per block for 525,600 blocks (SPEC.md §5.1), 180 blocks | the same |
| Data directory | `~/.rupaya/testnet` | `~/.rupaya/mainnet` |

## Run a node

Build as in the [quickstart](../specs/001-rupx-protocol-v1/quickstart.md#build-and-unit-test) (or use a
signed release), then:

```bash
rupxd -testnet
```

The node listens on port 17865. Nodes that accept connections are what keep the network
together; see [Becoming reachable](#becoming-reachable). A node that cannot be reached still
works. It just only makes outgoing connections.

Check on it:

```bash
rupx-cli -testnet getinfo        # height, tip, number of peers
rupx-cli -testnet getpeerinfo    # who you are connected to
```

### Finding peers without DNS

Rupaya never looks up a domain name, so no DNS seed can be seized or poisoned. A new node finds
its first peer in one of these ways, then learns the rest from its peers:

- **Compiled-in seeds**: the addresses in [`contrib/seeds/testnet.txt`](../contrib/seeds/testnet.txt),
  built into `rupxd`.
- **Someone you know**: `rupxd -testnet -connect=203.0.113.7:17865`, or at run time
  `rupx-cli -testnet addnode 203.0.113.7:17865`. Onion (`….onion:17865`) and I2P (`….b32.i2p`)
  addresses work too, with `-proxy` or `-i2psam` (below).
- **A list on paper, a QR code or a USB stick**: `rupxd -testnet -peerfile=peers.txt`, one
  address per line.
- **The same network**: `rupxd -testnet -lan` finds nodes on your local network by multicast.

### Becoming reachable

Other nodes can connect to yours only if your router lets them in. Rupaya does this without UPnP:

- **Desktops and servers, automatically.** On the testnet `rupxd` asks the router to open its
  port with PCP (RFC 6887) and, if the router does not speak that, NAT-PMP (RFC 6886). The router
  is found by itself on Linux and macOS; elsewhere, or to pick another, name it:
  `-natgw=192.168.1.1`. Turn it off with `-natpmp=0`. Nothing is asked when listening only on
  `127.0.0.1`, and on regtest only with `-natpmp=1`. The mapping (2 hours, or `-natlifetime=`)
  is renewed at half its lifetime. When the node stops it asks the router once to remove it; if
  that message is lost, or the node is killed, the router keeps the port open until the lifetime
  ends.
- **By hand.** Forward TCP 17865 on your router to this computer, then tell peers where you are:
  `-externaladdr=203.0.113.7:17865` (your public address). That address is always shared.
- **Phones.** The Android app listens and asks the router only while the phone is on Wi-Fi that is
  not metered and charging, with "Let other nodes connect to this phone" on (Settings, on by
  default). Otherwise it only connects out. It asks for 20-minute mappings, because Android can
  kill the app without warning.

The router saying yes is not proof. Your node shares its own address with others only after a peer
with a public address has connected in while the mapping holds, and stops when the mapping ends.
Check with:

```bash
rupx-cli -testnet getreachability   # mapping, external address, "reachable": true once proved
```

What cannot work: on **mobile data**, and on any connection behind **carrier NAT** (an outside
address in 100.64.0.0/10 or a private range), no one can connect in, whatever the phone does. Nor
behind a router with **NAT-PMP and PCP turned off** (many have them off by default; look for
"NAT-PMP", "PCP" or "port mapping" in its settings), or behind two routers. **IPv6**, which often
needs no port opening, is not supported yet (`docs/spec-patches/peers-ipv6.md`).

### The Android app: what to know

- **The passphrase stays in memory while the app runs.** To notify you of payments with the screen
  off, the unlocked wallet's passphrase stays in the app's memory as long as the node service
  runs (there is no idle lock yet). Press Stop in the notification, or swipe the app away and stop
  it, to clear it. It is never written to disk; after Android kills the app for memory you must
  unlock again.
- **"Block found" and "coins arriving" are not taken back.** If a block your phone found is
  orphaned (another block wins at the same height), or a payment seen in the pool is replaced, the
  notification already shown stays. The balance and history are always right; trust them over a
  notification.

## Get test coins

There is no faucet; that would be a privileged party. Mine them, or ask another tester to send
you some.

```bash
rupx-cli -testnet wallet create              # write the 24 words down, even for testnet
rupx-cli -testnet wallet mineaddress         # the key mining rewards pay to
rupx-cli -testnet generate 10 <mining key> 0 --fast
rupx-cli -testnet wallet balance             # rewards are spendable after 180 blocks
rupx-cli -testnet wallet address             # your trupx1… address, for others to pay you
```

Savings are a second pocket, protected by post-quantum keys from the same 24 words. Savings
spends are about 8 KB per input, so fees are higher, and they cannot go offline or to a
silent-payment address.

```bash
rupx-cli -testnet wallet tosavings 10        # move 10 RUPX (or `all`) from spending to savings
rupx-cli -testnet wallet savings             # the savings balance
rupx-cli -testnet wallet savingsaddress      # a savings address (trupx1…) for others to pay into
rupx-cli -testnet send <address> 5 --from savings   # pay from savings to a key or savings address
```

A wallet gives out at most 20 savings addresses that have not been paid yet, so a restore from
the words finds them all.

`0` uses every core; `--fast` uses RandomX fast mode (about 2 GiB of memory). While the testnet
is small, a laptop finds a block in about a minute. As more people mine, difficulty rises to keep
blocks two minutes apart. To merge-mine with Monero, see [mining.md](mining.md); `createauxblock`
and `submitauxblock` work on testnet exactly as on mainnet.

## Run a seed node

A seed node is an ordinary node that stays up, at an address that doesn't change, so new nodes
have somewhere to start. Seeds get no special power: after its first handshake a node learns
other peers and never needs the seed again. The more seed operators there are, in more countries
and on more kinds of network, the harder the network is to shut out.

What a seed needs:

- `rupxd -testnet` running under a supervisor (systemd, launchd, a `while` loop) so it restarts
  after a crash or a reboot;
- an address that doesn't change: a static IPv4 address with TCP 17865 open, an onion service, an
  I2P destination, or more than one of these;
- disk for the chain: small while the testnet is quiet, but blocks may be up to 1 MB, so a busy
  year could reach about 260 GB (`-light` is not for seeds: they must serve whole blocks);
- ideally, uptime of months.

### As an onion service (no open port, no public IP)

Add to your `torrc` and restart Tor:

```text
HiddenServiceDir /var/lib/tor/rupx-testnet/
HiddenServicePort 17865 127.0.0.1:17865
```

Then run the node so it reaches other onions through Tor and tells peers its own:

```bash
rupxd -testnet -listen=127.0.0.1:17865 -proxy=127.0.0.1:9050 \
      -externaladdr=$(cat /var/lib/tor/rupx-testnet/hostname):17865
```

For I2P, use `-i2psam=127.0.0.1:7656` with a running I2P router.

### Adding your seed to the list

Open a pull request adding one line to [`contrib/seeds/testnet.txt`](../contrib/seeds/testnet.txt),
in the format at the top of that file. In the description, say roughly where the node is (country,
and whether it runs at home or in a data centre) and how long you mean to run it. Reviewers check
that the address answers on testnet, and they prefer seeds that add diversity: a new country, a
new hosting provider, Tor or I2P. Seeds that stay unreachable for a month are removed in a later
release. Removing a seed takes nothing from its operator, because seeds hold no power.

## What to look for, and report

The point of the 3 months is to find what breaks before real money depends on it. Please report,
on the project's issue tracker, with your `rupxd` version, operating system and the node's log:

- **A chain split**: two nodes at the same height with different `tip` in `getinfo`, that stays
  split for more than a few blocks. This is the most important kind of report.
- **A crash or hang** of `rupxd` or `rupx-cli`.
- **A node that stops syncing**, or a reorganisation deeper than 6 blocks.
- **A payment in the wrong state**: a wallet showing `CONFIRMED` for something not in a block, or
  missing a payment that is.
- **Anything you can make a node accept that SPEC.md says is invalid.** Security problems that
  could cost mainnet users money should be reported privately to the maintainers first.

Rough edges in the command-line interface, documentation or error messages are worth reporting
too: the SC-005 goal is that someone new can receive a payment in under five minutes.

## Resets

The testnet is never reset by decision. It changes only the way mainnet will: a soft fork
signalled by miners (SPEC.md §8), or a new release with a new testnet genesis that people choose
to run. If the testnet chain becomes unusable (for example, if one party out-mines everyone and
stalls it), the fix is published as a new release, and node operators decide whether to run it.
