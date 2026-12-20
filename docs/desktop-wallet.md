# The desktop wallet ("strong box")

A wallet for Mac, Linux and Windows that runs a full node and watches your post-quantum savings.
It never holds your 24 words, so it cannot spend. The phone (or any `rupx-cli` wallet with the
words) approves every payment out of savings.

Status: developer preview (0.2.0). Installers for macOS, Windows and Linux are built by GitHub
Actions (below). Tried by hand on regtest on a Mac; on Linux and Windows only the release
workflow's self-test has run it. It has not been run against the phone app on a real device.

## Desktop wallet downloads

Each GitHub release from 0.2.0 on carries:

| File | For |
|---|---|
| `rupaya-desktop-<version>-macos-arm64.dmg` | Mac with Apple silicon (M1 and later) |
| `rupaya-desktop-<version>-macos-x86_64.dmg` | Mac with an Intel processor |
| `rupaya-desktop-<version>-windows-x86_64.msi` | Windows 10 (1803 or later) and 11, 64-bit |
| `rupaya-desktop-<version>-linux-x86_64.deb` | Debian, Ubuntu 24.04 and later, 64-bit |
| `SHA256SUMS` | the SHA-256 of every file above |

Each installer holds its own Java runtime; nothing else needs installing. GitHub Actions builds
them from the tagged source (`.github/workflows/release.yml`) and starts each app once with
`--selftest` (load the C core, run a regtest node, make and reopen a wallet) before packaging it.

**Not signed by Apple or Microsoft yet.** That needs paid developer accounts. Until then:

- macOS: Gatekeeper says the app "cannot be opened". In Finder, right-click (or Control-click)
  Rupaya, choose Open, then Open again. Once is enough.
- Windows: SmartScreen says "Windows protected your PC". Click "More info", then "Run anyway".

**Check what you downloaded.** Every file has a build-provenance attestation, signed through
Sigstore, that says which workflow run built it from which commit. With the GitHub CLI:

```bash
gh attestation verify rupaya-desktop-0.2.0-macos-arm64.dmg -R rupaya-project/rupaya-core
```

Or compare checksums: `shasum -a 256 -c SHA256SUMS --ignore-missing` (macOS),
`sha256sum -c SHA256SUMS --ignore-missing` (Linux), or `Get-FileHash <file>` in PowerShell
(Windows) against the line in `SHA256SUMS`.

What Windows cannot do yet: the SMS modem gateway (`-sms`) and pluggable transports (`-pt`). The
wallet does not use either.

## How it is built

- `android/desktop/` is a Compose Multiplatform (desktop JVM) app. It reuses the phone app's
  `Wallet.kt`, `Amount.kt`, `Bridge.kt`, `Rupx.kt` and `ui/Art.kt` straight from `android/app`.
- It calls the same C core through the same JNI entry points (`src/rupx-mobile/rupx_jni.c`). For
  the desktop, `-DRUPX_DESKTOP_JNI=ON` builds them as `librupx.dylib` / `.so` / `.dll`.
- The node runs in the app's own process as a full node, not `-light`.

## Security model

- **Watch-only file.** `rupx-cli wallet watch '<pairing code>'` makes a wallet file with its own
  magic, `RPXWAT01`, so an older `rupx-cli` refuses it. Its seed field is all zero, and the loader
  rejects a watch file whose seed field is not zero. After loading, the keys are wiped from memory.
- **Refuses to sign.** A watch-only wallet runs only `sync`, `balance`, `savings`,
  `savingsaddress`, `history` and `coins`. Every other command, including `send` and `arrange`,
  fails with `{"error":"WATCH_ONLY",...}` (`RUPX_CLI_WATCH_ONLY`, -1000).
- **Fixed key list.** The pairing code carries a fixed number of savings public keys (1 to 1024).
  Once every key has been handed out, the desktop asks you to pair again. It cannot derive more.
- **Mining for the phone.** The pairing code also carries the phone's mining *public* key. The
  desktop can mine on test networks with it as the payout ("Mine for your phone" on the "This
  computer" page). The rewards land in the phone's wallet, and only the phone can spend them. A
  watch-only wallet answers `wallet mineaddress` only when its code carried that key. Otherwise it
  answers `WATCH_ONLY`, and the page asks you to pair again.
- **Passphrase.** The passphrase encrypts the wallet file (PBKDF2-HMAC-SHA512 and
  ChaCha20-Poly1305, as for every wallet). It protects your privacy, not your money.
- **Honest status.** The app says "Checked by this computer" only when its node has checked
  every block it has headers for and it has at least one peer.

## Explorer

The Explorer page reads blocks from this computer's own node, and `rupx-cli explore` decodes
them. No website is asked, so no one learns what you looked up. Search by block height, block
hash or transaction id. Without an index, a transaction id is found only in the node's mempool
or in the last 10,000 blocks. There is no search by address.

`rupx-cli explore` with no argument lists the newest 12 blocks. With a height or block hash it
prints the block, then one line per transaction with its outputs: amount, address and kind
(`key`, `savings`, `script`, `data`). With a transaction id it prints the block that holds that
transaction, marked with `"match"`.

## Formats

- Pairing code: `rupxwatch1:<network>:<birth height>:<next index>:<savings public keys in hex>[:<mining public key in hex>]`.
  Make one on the device that holds the words:
  `rupx-cli wallet savingskeys [n]`. By default `n` is the number of keys used plus 40, and at
  least the next index. The maximum is 1024.
- Spend request (QR code or text): `rupx:<address>?amount=<RUPX, 8 decimals>&from=savings`. The
  phone pays it with the existing `send <address> <amount> --from savings`.

## Try it on this computer

You need a JDK 17 (`JAVA_HOME`) and the Android SDK (`ANDROID_HOME`), because the Gradle build
shares the Android project (`-PdesktopOnly` leaves the phone app out, and with it the SDK).
Gradle 8.14 must be on the path.

An installer for this computer, once `desktop-demo.sh` (or `cmake -S . -B build-desktop
-DCMAKE_BUILD_TYPE=Release -DRUPX_DESKTOP_JNI=ON && cmake --build build-desktop --target rupx`) has
built `librupx`: `cd android && gradle -PdesktopOnly :desktop:packageDmg` (or `packageDeb`,
`packageMsi`). The app's `--selftest` flag checks the bundled C core without opening a window.

```bash
android/desktop-demo.sh
```

This builds the node, starts a regtest chain on 127.0.0.1:27875, puts 30 RUPX into the savings of a
stand-in "phone" wallet, prints its pairing code and opens the desktop app. Paste the code and
choose a passphrase. Then:

```bash
android/desktop-demo.sh approve 'rupx:...&from=savings'
```

This approves a spend request on the "phone" and mines a block. The desktop then shows the payment
out of savings.

```bash
android/desktop-demo.sh pay <savings address> 5
```

Someone pays into your savings.

```bash
android/desktop-demo.sh stop
```

Screenshots of every page, made without a window:
`cd android && gradle :desktop:shots --args="--datadir=... --connect=127.0.0.1:27875 --pairing=<file> --out=<folder> [--look=brass|parchment]"`.

## Tests

- `tests/integration/test_watch.sh` (ctest `test_watch`) checks pairing, the same savings to the
  paisa as the phone, a payment seen, signing refused, the key limit, and a block mined with the
  desktop's key paying the phone.
- `tests/unit/test_walletdb.c` (`test_watch_holds_no_secret`) checks the watch file.
- `tests/integration/test_explore.sh` (`test_explore`) checks the explorer command.
- `gradle :desktop:test` checks the trust states and the spend request format.

## Not done yet

- Apple and Microsoft code signing of the installers, and a Guix check that the JVM bundle
  builds the same every time.
- Locally, Compose's packaging refuses Homebrew's JDK: use a Temurin JDK 17, or pass
  `-Pcompose.desktop.packaging.checkJdkVendor=false`.
- QR scanning in the phone app. Today the phone pairs and approves by copy and paste:
  Settings, Pair a computer, Copy code; and a spend request pasted into Send pays from savings.
- LAN pairing and animated QR codes for long requests.
- Linux and Windows runs on real machines, by people.
