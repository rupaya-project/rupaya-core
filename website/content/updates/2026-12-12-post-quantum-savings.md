---
title: Savings that stay safe against quantum computers
date: 2026-12-12
summary: Wallets now have a second pocket protected by hash-based, post-quantum signatures, made from the same 24 words. Releases are signed the same way.
---
A large enough quantum computer could one day forge the signatures most cryptocurrencies use today. Money kept for years should not depend on that day being far away.

So every Rupaya wallet now has two pockets:

- **Spending**, for everyday payments, with private silent-payment addresses and offline payments.
- **Savings**, protected by SLH-DSA, a hash-based signature standardised by NIST (FIPS 205) whose security rests only on hash functions. Its keys come from the same 24 words, so there is nothing new to back up.

Savings have honest costs: a savings spend is about 8 KB per input, so fees are higher, and savings cannot be paid offline or to a silent-payment address. They are for money you keep, not money you spend.

The same signatures now sign releases, replacing OpenSSH keys. SLH-DSA is the one cryptographic primitive written inside the project, clean-room from the standard and checked against NIST's official test vectors. Because of that, it is in the scope of the independent audit.

This completes phase 11. The [Shariah rationale](library/shariah-rationale.html) has been updated to cover it.
