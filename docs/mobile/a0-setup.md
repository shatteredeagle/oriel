# Android toolchain setup (A0, reproducible)

Written 2026-12-18 on Orion (EndeavourOS, x86_64, 16 cores). No secrets in this file. Versions are what was actually installed and used.

| Piece | Version | Where |
|---|---|---|
| Qt | 6.12.1 (6.12.0, 6.12.1 and 6.13.0 were on offer in aqt; 6.12.1 is the newest patch of the documented 6.12 line) | `~/Qt/6.12.1/{android_arm64_v8a,android_x86_64,gcc_64}` |
| Qt modules | Android kits: base, `qtmultimedia`, `qtspeech`, `qtremoteobjects`. Host `gcc_64`: base, `qtshadertools`, `qtremoteobjects`, `qttasktree` (host tools only) | same |
| NDK | r30, `30.0.16248370` (the version in the design doc) | `~/Android/Sdk/ndk/30.0.16248370` |
| SDK platform | `android-37.0` added next to the existing `android-36`; build-tools 36.1.0 | `~/Android/Sdk` |
| JDK with `javac` | Temurin 21.0.7 from `~/.gradle/jdks`. The system `/usr/lib/jvm/java-21-openjdk` is a JRE only (no `javac`), and Qt's Gradle build fails on it with "does not provide the required capabilities: [JAVA_COMPILER]" | `JAVA_HOME` below |
| Gradle / AGP | 9.5.1 / 9.2.1, both from Qt's template, downloaded on first build | `~/.gradle` |
| OpenSSL 3 for Android | prebuilt `libssl_3.so` and `libcrypto_3.so` from the KDAB `android_openssl` repo (`ssl_3`, commit b71f147), arm64-v8a and x86_64 only | `~/Android/openssl3/<abi>/` |
| Emulator | AVD `oriel_a0`, Pixel 6 profile, system image `android-34;google_apis;x86_64` (the one already installed), 3 GB RAM | `~/.android/avd` |

## Commands

```sh
# 1. aqtinstall in a venv (Qt's own installer would also work)
python3 -m venv ~/.cache/aqtvenv && ~/.cache/aqtvenv/bin/pip install aqtinstall
A=~/.cache/aqtvenv/bin/aqt
# Qt 6.8 and later Android kits are listed under host "all_os", not "linux"
$A list-qt all_os android --arch 6.12.1          # android_x86_64 android_arm64_v8a android_x86 android_armv7
nice -n 19 $A install-qt linux desktop 6.12.1 linux_gcc_64 -m qtshadertools qtremoteobjects qttasktree -O ~/Qt
nice -n 19 $A install-qt all_os android 6.12.1 android_arm64_v8a -m qtmultimedia qtspeech qtremoteobjects -O ~/Qt
nice -n 19 $A install-qt all_os android 6.12.1 android_x86_64    -m qtmultimedia qtspeech qtremoteobjects -O ~/Qt

# 2. NDK and platform
yes | ~/Android/Sdk/cmdline-tools/latest/bin/sdkmanager "ndk;30.0.16248370" "platforms;android-37.0"

# 3. OpenSSL 3 (clone, copy the four .so files, delete the clone: it is 209 MB)
git clone --depth 1 https://github.com/KDAB/android_openssl.git /tmp/ossl
mkdir -p ~/Android/openssl3/{arm64-v8a,x86_64}
cp /tmp/ossl/ssl_3/arm64-v8a/lib{ssl,crypto}_3.so ~/Android/openssl3/arm64-v8a/
cp /tmp/ossl/ssl_3/x86_64/lib{ssl,crypto}_3.so    ~/Android/openssl3/x86_64/
rm -rf /tmp/ossl

# 4. environment (source before building)
export ANDROID_SDK_ROOT=$HOME/Android/Sdk ANDROID_HOME=$ANDROID_SDK_ROOT
export ANDROID_NDK_ROOT=$ANDROID_SDK_ROOT/ndk/30.0.16248370
export JAVA_HOME=$HOME/.gradle/jdks/eclipse_adoptium-21-amd64-linux.2
export PATH=$JAVA_HOME/bin:$ANDROID_SDK_ROOT/platform-tools:$PATH

# 5. configure and build Oriel (x86_64 for the emulator; use android_arm64_v8a for a phone)
Q=~/Qt/6.12.1
$Q/android_x86_64/bin/qt-cmake -S . -B /tmp/oriel-build-x86 -G Ninja \
    -DQT_HOST_PATH=$Q/gcc_64 -DANDROID_SDK_ROOT=$ANDROID_SDK_ROOT -DANDROID_NDK_ROOT=$ANDROID_NDK_ROOT \
    -DCMAKE_BUILD_TYPE=Debug -DABP_BUILD_TESTS=OFF -DABP_ANDROID_OPENSSL_DIR=$HOME/Android/openssl3
nice -n 19 ninja -C /tmp/oriel-build-x86 -j3 apk
# APK: /tmp/oriel-build-x86/android-build/build/outputs/apk/debug/android-build-debug.apk

# 6. emulator
echo no | avdmanager create avd -n oriel_a0 -k "system-images;android-34;google_apis;x86_64" -d pixel_6
emulator -avd oriel_a0 -no-window -no-audio -no-snapshot -gpu swiftshader_indirect -memory 3072 -cores 4
```

Notes

- Several devices may be attached; always pass `adb -s <serial>` or set `ANDROID_SERIAL`.
- Passing environment variables to a debug build: `adb shell "am start -n <pkg>/org.qtproject.qt.android.bindings.QtActivity --es extraenvvars '<base64>'"` where the base64 text is `NAME=value` pairs separated by TAB characters. Plain text makes `QtActivityLoader` throw `IllegalArgumentException: bad base-64` and the process exits (Qt 6.12).
- Signing in on a test build without typing a password: configure with `-DABP_DEV_TOKEN=ON`, copy the token file into the app's private files with `adb shell run-as <pkg> ...`, and launch with `ABP_DEV_SERVER` and `ABP_DEV_TOKEN_FILE` as above. Never log or commit the token.
- Disk: Qt 6.12.1 (three kits) about 3 GB, NDK 1.5 GB, platform 37 about 0.1 GB, OpenSSL 10 MB. Build trees are in `/tmp`.
