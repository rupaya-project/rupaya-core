# Publishing the Android wallet on F-Droid

F-Droid builds the app itself from the public source and signs it with its own key. The draft
recipe is `org.rupaya.wallet.yml`; the store text and icon are in `android/fastlane/`.

## Ready
- No proprietary libraries: AndroidX and Compose from Google Maven, the C core from `vendor/`,
  no Play Services, no analytics, no crash reporting. Only permission: INTERNET.
- No prebuilt binaries in the repo. The native library is built from source by Gradle and CMake
  (NDK r27c, pinned in `android/app/build.gradle.kts`).
- Gradle 8.14.2 is pinned in `android/gradle/wrapper/gradle-wrapper.properties` (no wrapper jar).
- Store listing: title, short and full description, changelog for versionCode 1, 512 px icon.

## Still to do, in order
1. ~~**License.**~~ Done: MIT, in `LICENSE` at the root (the vendored libraries keep their
   own licenses, listed in `vendor/VENDOR.md`).
2. ~~**Font license text.**~~ Done: already in `android/app/src/main/assets/licenses/`.
3. **Public repo.** Push the code (with this branch merged) to a public git host and fill in
   the URLs. AGENTS.md T134 already plans publishing the code before mainnet.
4. **A network to join.** The app defaults to testnet, and `contrib/seeds/testnet.txt` is
   empty: put the testnet node's address there first, or the app finds no peers.
5. ~~**Screenshots.**~~ Done: four in `phoneScreenshots/`, taken on the emulator on regtest.
   Retake them on testnet once it runs (the screens look the same).
6. **Tag** `v0.1.0`, put the tag in the recipe, and test the recipe with
   `fdroid build -v -l org.rupaya.wallet` in a clone of fdroiddata.
7. **Open the merge request** on gitlab.com/fdroid/fdroiddata.

## Optional later
- Reproducible builds: F-Droid can ship our own signed APK when its build matches ours byte for
  byte (`Binaries:` and `AllowedAPKSigningKeys:` in the recipe). This suits the Guix work (T131).
- Each release: raise `versionCode` and `versionName` in `android/app/build.gradle.kts`, add
  `changelogs/<versionCode>.txt`, and tag `v<versionName>`.
