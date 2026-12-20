# Proposed SPEC patch: IPv6 addresses in PEERS (§6.4)

Status: proposal, not applied. SPEC.md is unchanged; the owner applies this after review, and the
vectors below come first (they must fail before the code lands). §6.4 is peer protocol, not
consensus: nodes that parse addresses differently still agree on the chain.

## Why

Most phones on mobile data, and many homes, have a public IPv6 address and no IPv4 one of their
own (carrier NAT). Over IPv6 there is no NAT to open, so such a node can often be reached without
NAT-PMP or PCP. Today §6.4 shows only `1.2.3.4:7865` and `xyz.onion:7865`, and rupxd dials only
IPv4 literals, onions and I2P.

## Text to add to §6.4, after the PEERS row

> **Addresses.** Each PEERS address is ASCII, at most 99 bytes, one of:
>
> | Form | Example | Rule |
> |---|---|---|
> | IPv4 | `203.0.113.7:7865` | four decimal octets 0–255 with no leading zeros, `:`, port |
> | IPv6 | `[2001:db8::7]:7865` | `[`, an address in the RFC 5952 text form (lower case, longest run of zero groups as `::`, no leading zeros in a group), `]`, `:`, port |
> | Tor | `<56 base32 chars>.onion:7865` | v3 onion name, port |
> | I2P | `<52 base32 chars>.b32.i2p` | no port |
>
> A port is decimal 1–65535 without leading zeros. An IPv6 address carries no zone (`%eth0`) and is
> not an IPv4-mapped address (`::ffff:a.b.c.d`; send the IPv4 form instead). A node skips an address
> it cannot parse; it does not penalise the sender for it (a newer node may know more forms).
> Which addresses a node keeps or passes on is its own policy (for example, not private ranges).

The RFC 5952 form makes one address one string, so the duplicate check (a byte comparison, as
rupxd does today) works.

## Vectors needed

One new file, `tests/vectors/peers_addr.hex`, each case `address-as-hex | expected`, where
expected is `ok:<kind>` or `skip`. Pinned count: **20**, checked by a new `test_peers_addr` unit test
and by the Python reference (`tests/vectors/gen/gen_vectors.py`), and listed in
`docs/spec-coverage.md` under §6.4.

Valid (8):

1. `203.0.113.7:7865` → ok:ipv4
2. `[2001:db8::7]:7865` → ok:ipv6
3. `[2001:db8:0:1:1:1:1:1]:17865` → ok:ipv6 (a single zero group is not `::`)
4. `[::1]:7865` → ok:ipv6 (parsed; a node's policy drops loopback)
5. `[2001:db8::1:0:0:1]:7865` → ok:ipv6 (the first of two equal zero runs is the one shortened)
6. `[fe80::1]:65535` → ok:ipv6 (largest port)
7. a v3 onion with port → ok:onion
8. a `.b32.i2p` name → ok:i2p

Skipped (12):

9. `2001:db8::7:7865` (no brackets)
10. `[2001:db8::7]` (no port)
11. `[2001:DB8::7]:7865` (upper case)
12. `[2001:0db8::7]:7865` (leading zero in a group)
13. `[2001:db8:0:0:0:0:0:7]:7865` (zero run not shortened)
14. `[fe80::1%eth0]:7865` (zone)
15. `[::ffff:203.0.113.7]:7865` (IPv4-mapped)
16. `[2001:db8::7]:0` (port 0)
17. `[2001:db8::7]:65536` (port too large)
18. `[2001:db8::7]:07865` (leading zero in the port)
19. `203.0.113.07:7865` (leading zero in an IPv4 octet)
20. `[2001:db8::7]:7865x` (trailing bytes)

## Code it would touch (later, not in this patch)

- `src/rupxd/discovery.c` `rupx_discovery_transport_for`: an IPv6 literal goes to TCP.
- `lib/rupx-transport/tcp.c`: dial and listen on IPv6 (`[::]:<port>` beside `0.0.0.0`).
- `src/rupxd/natpmp.c`: nothing (PCP can also open IPv6 firewalls, a later step).
- `src/rupxd/peers.c` reachability: a public IPv6 inbound peer proves an IPv6 address.
