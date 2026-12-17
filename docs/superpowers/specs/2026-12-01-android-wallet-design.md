# Android wallet: design

**Status:** approved in design review, 2026-12-01. Next: implementation plan.
**Goal:** the first wallet ordinary people can use. Everything today is command-line.

## Decisions

| Question | Decision | Why |
|---|---|---|
| First platform | Android phone | Most of the target users own an Android phone, not a computer |
| Weakest phone | Android 8+, 1–2 GB RAM | ~$50 phones common in South Asia and Africa |
| Toolkit | Native Kotlin + Jetpack Compose over the existing C core (NDK/JNI) | Smallest app and best performance on weak phones; native right-to-left support |
| Node | Light node inside the app, no server | Constitution Principle I: no central service to seize |
| First sync | Cheap checks on every header, RandomX on a sample at once, full pass in the background | Usable in minutes on a weak phone; never claims more than it has checked |
| Languages at launch | English, Urdu, Arabic, Bahasa, Turkish, Bengali, Hausa, Swahili | Broad reach from day one |
| First-version features | Create/restore, receive, send, history with payment states, **offline payments** (show / scan a signed payment QR) | "Works when the network is down" is the core promise; the protocol already supports it |
| Later | SMS sending, arrangements (joint, inheritance, escrow), merchant mode, iOS, desktop; full support for capable Android and iOS phones, with an opt-in mining option (owner request 2026-12-17) | Keep the first version small |

## 1. Architecture

Three layers. Only the top layer and a thin bridge are new.

1. **Native core (C, built by the NDK into `librupx.so`).** The existing light node (`rupxd-lib`
   in `-light` mode) and wallet library (`rupx-wallet`), unchanged, on a background thread in
   the app process.
2. **One bridge function: `rupx_call(argv) → JSON`** (`src/rupx-mobile/`). It accepts the same
   commands as `rupx-cli` and returns the same JSON, so the app is an interface over behaviour the
   integration tests already cover. Targeted refactor: CLI command handlers write their JSON into
   a caller's buffer instead of stdout; `rupx-cli` becomes a thin caller of the same code.
   On Android a ~30-line JNI wrapper exposes `Rupx.call(String[]): String`.
3. **Kotlin + Jetpack Compose interface**, seven screens:
   - **Welcome**: create, or restore from 24 words.
   - **Backup**: show the words, then ask for three of them back.
   - **Home**: balance, sync state ("Verifying history (43%)" until it reads "Fully verified"),
     Savings (the post-quantum pocket, with "Move to savings"), recent payments.
   - **Receive**: the address as a QR code, with copy and share.
   - **Send**: scan or paste an address, amount, fee preview, confirm. With no internet,
     "Pay offline" shows the signed payment as a QR code.
   - **Relay**: scan someone's offline payment and pass it to the network.
   - **Settings**: language, peers (add by QR), Tor through Orbot (optional), testnet.

The wallet file stays encrypted with the user's passphrase, as today. The passphrase may
optionally be held in the Android Keystore behind fingerprint or PIN unlock.

## 2. Sync, data and safety

**First sync.** The app connects to at least 3 peers, on different transports where it can
(compiled seeds, Orbot, LAN, peers added by QR), and downloads headers.

- Every header: links to its parent, LWMA target exactly right, timestamp rules (SPEC.md §4.4).
- RandomX checked immediately on the newest 2,048 headers and on 256 older headers chosen at
  random by the phone (not by any peer).
- The rest are checked by a background pass: while the app is open, or on Wi-Fi while charging
  (Android WorkManager). A header that fails marks its branch invalid, exactly as a full check
  would, and the node re-selects the chain.
- The home screen shows the pass's progress and says "Fully verified" only when it finishes.

**Why this is safe for payments.** A payment is proven by a Merkle proof in a recent block, and
recent blocks are always fully checked, so faking a payment still takes real hashing at current
difficulty for every confirmation. Sampling weakens only the check on old history: a forged
history escapes all 256 random checks only if almost none of its headers are forged.

This is light-client policy, not consensus: full nodes are unchanged, and SPEC.md gains a
non-normative note describing it.

**Data use.** About 23 MB a year of standalone-mined headers. **Known risk:** merge-mined
headers carry a 1–4 KB proof each, so if merge-mining dominates, a year of headers could reach
several hundred MB. The fix (fetch headers without proofs, then proofs for sampled headers only)
is a protocol addition, deferred until testnet shows merge-mining is common.

**Safety.**
- The 24 words are shown on a screen that blocks screenshots (`FLAG_SECURE`); the wallet cannot
  receive until the backup quiz passes.
- The send confirmation shows amount, fee, total, and the first and last characters of the
  address. Bech32m catches typos; another network's address is refused.
- Offline payments show "Signed offline" and their coins are set aside; if another copy spends
  them first, the payment shows "Failed" and the coins return (existing `paystate`).
- No analytics, no crash reporting, no network traffic except to Rupaya peers. Crash logs stay on
  the phone and are shared only by the user.

## 3. Languages and the user experience

- Android string resources, one file per language. Every English string has a translator note
  (where it appears, what must not change, such as `RUPX` or `%1$s`).
- Translations arrive by pull request or as a filled-in file; no third-party platform is required.
- A language ships only when complete. Money-critical strings (backup warnings, the send
  confirmation, offline payment states) must be checked by a second native speaker; until then
  the language is marked "beta" in the picker.
- The language is chosen in the app, separately from the phone's setting.
- Layouts use start/end, never left/right, so Urdu and Arabic mirror correctly. Addresses,
  amounts and the 24 words are always left-to-right, in a monospace font.
- A subset of Noto Nastaliq Urdu (about 0.5 MB) is bundled.
- Amounts are shown in RUPX with only the digits needed (`10.5 RUPX`); full precision is a tap
  away. The number format follows the chosen language; addresses never do.
- Short words, icons beside text, one action per screen, large touch targets, TalkBack labels,
  and support for large system text.
- Target: SC-005, a first-time user receives a payment within 5 minutes without entering
  personal information.

## 4. Code layout, testing and build

**Layout.**
- `src/rupx-mobile/`: the C bridge, built and tested on the host like the rest of the code.
- `android/`: the Gradle project (Kotlin app plus the JNI wrapper). The NDK builds the C
  libraries from the root CMake files; nothing is copied.

**Tests.**
- CTest (also under ASan/UBSan):
  - the bridge drives a light node against a full regtest node through receive, send, offline
    payment and relay;
  - fast sync: a forged sampled header is caught at once, a forged unsampled header is caught by
    the background pass, and the progress figure is accurate.
- Kotlin unit tests: amount formatting in every language, right-to-left handling of addresses,
  screen logic against a fake bridge.
- CI on an Android emulator: create, restore, receive, send and offline relay against a regtest
  node on the host. Pseudo-locale builds (`en-XA`, `ar-XB`) catch hard-coded strings and broken
  mirroring.
- By hand on real phones (Android 8 with 1 GB, Android 10 with 2 GB): record `bench_device`
  and first-sync times; the T130 onboarding check uses this app.

**Build and release.** The APK is built in a pinned container (fixed Gradle, SDK, NDK and JDK
versions) and must be byte-identical across two builds. It is signed through the existing
`contrib/release` multi-signer process and published as a direct download, through F-Droid,
and on the torrent, IPFS and onion channels. The Play Store is optional, never required
(constitution Principle I).

## Milestones

Each is usable and committed on its own.

1. C bridge and fast first sync, tested on the host.
2. App skeleton: create/restore with backup quiz, home, receive.
3. Send, offline payment, relay, and the savings pocket (post-quantum savings design, 2026-12-05): a savings card, a "Move to savings" button and an optional amount above which it suggests moving.
4. Eight languages, right-to-left layout, Nastaliq font.
5. Reproducible APK, real-phone testing, F-Droid metadata.

Milestone 2 onward needs the Android SDK, NDK, a JDK and Gradle (several GB), downloaded only
with approval.

## Out of scope for this version

SMS sending, arrangements, merchant mode, iOS, desktop, header-without-proof sync, and a hosted
service of any kind.
