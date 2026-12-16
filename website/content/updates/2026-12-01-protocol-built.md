---
title: The protocol is built, and the testnet guide is written
date: 2026-12-01
summary: Payments, the fair mint, offline transports, savings arrangements, small devices and signed releases all work and pass their tests. Next is the public testnet.
---
The first nine phases of the plan are complete. In short, Rupaya can now:

- **Send and receive** with private silent-payment addresses, from a 24-word wallet.
- **Mint fairly**: the same reward for every block for about two years, then none. A test fails any build that could create more than 100,000,000 RUPX.
- **Pay offline**: a signed payment can travel by QR code, SMS, file or local mesh and settle later. Nodes reach each other over Tor and I2P and find peers without DNS.
- **Protect savings and family wealth**: joint accounts, escrow, inheritance and atomic swaps.
- **Run almost anywhere**: the core runs every published test vector on ARM, RISC-V and ESP32 microcontrollers, and a light node runs on a phone.
- **Be checked by anyone**: a second implementation written only from the specification agrees with every vector, and releases are built reproducibly and signed by several developers.
- **Merge-mine with Monero**, with a difficulty algorithm that adjusts every block.

Every scenario in the quickstart was run end to end: 21 passed, none failed, and 3 were skipped because they need people, a Raspberry Pi or a Guix machine.

The [testnet guide](library/testnet.html) is written. The public testnet starts when volunteer seed nodes are ready.
