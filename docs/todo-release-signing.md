# To do: sign the release APK and publish 0.5 to testers

Written 2026-11-29. Parked until you are ready.

## Where things stand

- The 0.5 builds exist: `android/app/build/outputs/apk/release/app-release.apk` and `ios/xtool/NarSil.ipa`.
- Nothing is published for testers. No APK or IPA is in git (`*.ipa` is gitignored), and the repo has no GitHub releases.
- The release APK is signed with the **debug key** (`~/.android/debug.keystore`). `android/app/build.gradle.kts`
  falls back to it when `android/keystore.properties` is missing, and that file does not exist.
- `keystore.properties`, `*.jks` and `*.keystore` are all in `.gitignore`.

## Why sign before sending

- Android only installs an update over an app signed with the same key. If testers install a debug-signed build and you
  later ship a properly signed one, they must uninstall first, which wipes their saves.
- Play Store rejects debug-signed uploads.
- The debug key lives in one home directory. Losing it means nobody can update from builds signed with it.

## Steps

1. **Make a release key.** Keep it outside the repo.
   ```
   keytool -genkeypair -v -keystore ~/narsil-release.jks -alias narsil \
     -keyalg RSA -keysize 4096 -validity 10000
   ```
   Pick strong passwords. Claude should not see them, so run this yourself (`! keytool ...` in the session works).
2. **Back it up in two places**: a password manager and an offline copy. The key and its passwords cannot be recovered.
3. **Create `android/keystore.properties`** (gitignored):
   ```
   storeFile=/home/immir/narsil-release.jks
   storePassword=...
   keyAlias=narsil
   keyPassword=...
   ```
   `storeFile` is resolved with `rootProject.file(...)`, so an absolute path is safest.
4. **Rebuild and check the certificate:**
   ```
   cd android && ./gradlew -q assembleRelease
   apksigner verify --print-certs app/build/outputs/apk/release/app-release.apk
   ```
   The certificate owner must not say "Android Debug".
5. **Smoke-test the release build** (R8 and signing) on the phone. Do a fresh install and an upgrade over a previous
   release-signed build. This is still on the open list.
6. **Make a GitHub pre-release** (publishing is outward-facing, so decide first):
   ```
   gh release create v0.5 --prerelease --title "NarSil 0.5" --notes-file <notes> \
     android/app/build/outputs/apk/release/app-release.apk ios/xtool/NarSil.ipa
   ```
   Reuse the "New in 0.5" section of `docs/beta-ios.md` for the notes. Say in the notes that the IPA needs
   Sideloadly and a re-sign every 7 days.

## Decisions to make

- **Play App Signing** when you publish: Google holds the real distribution key and yours is only the upload key,
  which Google can reset if lost. Sideloaded testers still need the key you sign with today for upgrades.
- **CI signing**: keep it local for now. Move the key into encrypted GitHub secrets only when there is a reason.
- **Public builds**: the repo is already public, but a public release lets anyone download the build.
