# Signing the Android release

Nothing secret is in the repository. The build reads the upload key from outside the tree; `*.jks`, `*.keystore` and `keystore.properties` are in `.gitignore`.

## Play App Signing, in one paragraph

Enrol the app in Play App Signing (the default for new apps, and required for AABs). Google holds the **app signing key** that signs what users install. You hold an **upload key** and sign each AAB with it. If the upload key is lost or leaked, Play support can reset it; the app signing key cannot be lost. Sideloaded APKs from a release page need their own signature: use the same upload key for those, but know that an APK signed with it is **not** the same signature as the Play install (a user cannot update one with the other without uninstalling). Say so on the release page.

## Create the upload keystore (owner, once)

    keytool -genkeypair -v -keystore ~/.oriel/oriel-upload.jks -alias oriel-upload \
        -keyalg RSA -keysize 4096 -validity 10000

Pick a long password, store the keystore file and the password in the password manager and back the file up outside the machine. Never commit it, never put it in a CI log. `-validity 10000` days (about 27 years) is above the 25 years Play asks for a key that signs the app itself.

Then create `~/.oriel/keystore.properties` (mode 600):

    storeFile=/home/<you>/.oriel/oriel-upload.jks
    storePassword=...
    keyAlias=oriel-upload
    keyPassword=...

`build.gradle` looks for the properties in this order: the file named by `$ORIEL_KEYSTORE_PROPERTIES`, `~/.oriel/keystore.properties`, `packaging/android/keystore.properties`. The environment overrides single values: `ORIEL_KEYSTORE_FILE`, `ORIEL_KEYSTORE_PASSWORD`, `ORIEL_KEY_ALIAS`, `ORIEL_KEY_PASSWORD` (use these in CI from secrets). With none of them the release builds are **unsigned** and the build prints "no release keystore configured".

## Build

    scripts/build-android-release.sh /tmp/oriel-release       # APK and AAB, arm64-v8a, ORIEL_RELEASE=ON

Outputs under `<build>/android-build/build/outputs/`: `apk/release/` and `bundle/release/android-build-release.aab`. `ORIEL_MINIFY=1` turns on R8 with `packaging/android/proguard-rules.pro` (off until it has been exercised on a device; see `release-readiness.md`).

Check the signature of what you built:

    $ANDROID_HOME/build-tools/36.1.0/apksigner verify --print-certs -v oriel.apk
    jarsigner -verify -verbose -certs android-build-release.aab | head
    keytool -list -printcert -jarfile android-build-release.aab          # SHA-256 to compare with Play Console, App integrity

For an AAB Play checks the upload certificate fingerprint against the one registered in Play Console, App integrity.

## A throwaway AAB (no real key)

`ORIEL_DEBUG_SIGN_AAB=1 scripts/build-android-release.sh /tmp/oriel-test` creates a 30-day key in the build directory and signs with it. Good for proving that `bundleRelease` works and for `bundletool`; Play will refuse it once a real upload key is registered.

## When the key is compromised or lost

Play Console, Test and release, App integrity, "Request upload key reset". Generate a new keystore as above, send the new certificate (PEM, `keytool -export -rfc`), wait for the date Play gives.
