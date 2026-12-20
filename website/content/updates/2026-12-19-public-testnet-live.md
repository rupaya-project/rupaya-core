---
title: The public testnet is running
date: 2026-12-19
summary: The Rupaya testnet has its first seed node and its first blocks. Anyone can now join, mine worthless test coins and try to break it.
---
The public testnet started today. It runs exactly the mainnet rules with worthless coins, and its first seed node is at `158.220.94.41:17865`, listed in the source code so new nodes and the Android wallet built from it find it first. After one handshake a node learns other peers and never needs the seed again.

The first blocks are already mined. The [explorer](explorer.html) shows recent blocks and their transactions, from a snapshot of the seed node taken when this site was built; it is not live.

To try it on a phone, the [Android wallet 0.1.0](wallets.html) is out as a test build. It runs a full node inside the app and finds the seed by itself. Check the file's checksum and signing certificate, shown next to the download, before installing.

Mainnet needs at least three months of public testnet first, so that clock starts now. To help, [run a node or a seed](https://github.com/rupaya-project/rupaya-core/blob/main/docs/testnet.md), mine, send test payments and try to break it. Security problems go privately to the contact on the [security page](security.html).
