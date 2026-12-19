---
title: The source code is public
date: 2026-12-19
summary: Rupaya's code, specification and tests are now public under the MIT license, together with a first Android wallet that runs on test networks.
---
The full source of Rupaya is now public at [github.com/rupaya-project/rupaya-core](https://github.com/rupaya-project/rupaya-core), under the MIT license.

It holds everything the network needs: the node, the command-line wallet, the consensus libraries, the [specification](learn.html) and every test vector. Anyone can now read the rules, build the software and check that the code does what the specification says. That is what the launch plan asks for before mainnet: the code is out well ahead of block 1, so nobody starts with knowledge others lack.

The repository also holds the first **Android wallet**. It runs a full node inside the app, with no server in between, and can create and restore a wallet, receive by QR code, send with a check screen before every payment, and show each payment's details. It runs on test networks only for now, and is being prepared for F-Droid.

Nothing is for sale and no RUPX exist yet. What is still open before mainnet is on the [roadmap](roadmap.html): the public testnet, the independent audit, and the genesis time. To help, build the code, run it, and try to break it. Security problems go privately to the contact on the [security page](security.html).
