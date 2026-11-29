# Joint accounts, escrow, inheritance and swaps

Rupaya can lock coins so that they move only when the right people agree. No bank, notary or
exchange is involved, and no interest or speculation: these are simple rules that the network
enforces for everyone. The exact rules are in [SPEC.md §7](../SPEC.md).

Every participant first shares their **key address**:

```bash
rupx-cli wallet keyaddress
```

Payments *out of* an arrangement go to a key address, not to a normal (silent-payment) address.

## Joint account (k of n)

A family account that needs, for example, any 2 of 3 members to spend:

```bash
rupx-cli arrange joint 2 <key1>,<key2>,<key3>      # each member runs the same command
rupx-cli send <arrangement address> 100            # anyone can pay into it
```

To spend, one member creates the payment, and each co-signer checks it and signs it. A payment
can travel as a file or as the `RUPX:` text in a QR code:

```bash
rupx-cli pst create <id> <recipient key address>:25 --out=pay.rupxpst
rupx-cli pst sign pay.rupxpst          # first member
rupx-cli pst show pay.rupxpst          # second member: check the recipient, amount and fee
rupx-cli pst sign pay.rupxpst          # second member
rupx-cli pst finalize pay.rupxpst      # anyone: sends it to the network
```

The change stays in the joint account. If co-signers signed separate copies, `pst combine` merges
them.

## Escrow

A buyer, a seller and a trusted arbiter, where any two can release the money:

```bash
rupx-cli arrange escrow <buyer> <seller> <arbiter>
```

If the trade goes well, the buyer and seller sign the payment to the seller. If they disagree, the
arbiter signs with whichever side is right. The arbiter can never take the money alone.

## Inheritance

The owner keeps full control. If the owner is inactive for a chosen period, the heirs (or an
executor) can recover the coins together:

```bash
rupx-cli arrange inherit <owner> 180d 2 <heir1>,<heir2>,<heir3>   # 2 of 3 heirs after 180 days
```

The period can be days (up to about 388) or a number of blocks (`21600` is about 30 days).

**How "inactive" works, plainly.** The period is counted from the day the coins went into the
arrangement, not from the owner's last login. To stay in control, the owner **refreshes** the
arrangement before the period ends. This moves the coins back into the same arrangement, which
starts the period again:

```bash
rupx-cli arrange refresh <id>      # or: rupx-cli arrange refresh due
```

The wallet warns the owner on every command once a quarter of the period or less remains. Running
`rupx-cli arrange refresh due` from a weekly scheduled task (cron) keeps everything refreshed
automatically. The owner can also spend the coins normally at any time.

When the period has passed, the heirs create one payment that divides the coins. They choose the
amounts, for example according to the Islamic shares agreed in the family:

```bash
rupx-cli pst create <id> <heir1>:12.5 <heir2>:12.5 <heir3>:rest --out=estate.rupxpst
```

Then enough heirs sign it and one of them finalises it.

## Atomic swap with another chain

Two people exchange coins on two chains with no exchange in the middle. Either both get paid or
neither does.

1. The person who will claim the Rupaya creates a secret and shares only its hash:
   `rupx-cli swap secret`.
2. The other person locks Rupaya to that hash: `rupx-cli swap lock <hash> <their key> 144 10`.
   This locks 10 RUPX, and they get a refund after 144 blocks if nothing happens. They send the
   printed script to the claimer, who checks it with `rupx-cli arrange add <script>`.
3. The claimer locks their coins on the other chain with the same hash, in an HTLC that checks
   `SIZE 32` and `SHA256`. It must have a **longer** refund time than the Rupaya side.
4. The claimer takes the Rupaya with `rupx-cli swap claim <id> <secret>`. This reveals the secret
   on the Rupaya chain.
5. The other person reads the secret with `rupx-cli swap status <id>` and uses it to claim on the
   other chain.

If anyone stops halfway, each side gets their coins back after their refund time
(`rupx-cli swap refund <id>`).
