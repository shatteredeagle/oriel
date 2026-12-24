# A2 core-host harness (S2, throwaway)

A headless Qt service (`org.oriel.core.CoreService` in process `:core`) hosting `abp::android::startCore`, driven by a
Java-only launcher (`CmdReceiver`, `HarnessActivity`). Audio output and media session are stubs (S1 owns the real
Media3 ones); the token store is the real Keystore-backed one. `run-tests.sh` is the on-device test, including the
regression test for the QtService main-thread workaround.

    . /tmp/a0env.sh; unset ANDROID_SERIAL
    ~/Qt/6.12.1/android_arm64_v8a/bin/qt-cmake -S tools/android-harness/a2-harness/core -B /tmp/oriel-build-S2-and -G Ninja \
        -DQT_HOST_PATH=~/Qt/6.12.1/gcc_64 -DANDROID_SDK_ROOT=$ANDROID_SDK_ROOT -DANDROID_NDK_ROOT=$ANDROID_NDK_ROOT
    ninja -C /tmp/oriel-build-S2-and apk
    tools/android-harness/a2-harness/core/run-tests.sh <serial> /tmp/oriel-build-S2-and/android-build/build/outputs/apk/debug/android-build-debug.apk

The Java sources of `org.oriel.core` are copied from `packaging/android/src` at configure time: re-run cmake after
editing them. Log tags: `ORIELA2C` (harness), `OrielCore` (core host), `OrielTokenVault`.
