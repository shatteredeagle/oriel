# audio lane

- `PlayerController` (QML-facing) drives an `IAudioOutput` and an `IPlaybackBackend`. All public positions are absolute book seconds.
- `QtAudioOutput`: QMediaPlayer pair, next file preloaded for gapless-ish switching; rate keeps pitch.
- `platform/`: `IPlatformMediaSession` + `MediaSessionBridge`. Linux MPRIS2 (tested), macOS (`mac/`), Windows SMTC (`win/smtc.cpp`, written on Linux, never built on Windows). See `platform/mediasession.h`.
- timeListened = wall-clock seconds spent playing since the last sync, never scaled by rate, excluding pause and buffering.

Build and test alone: `cmake -S tests/audio/standalone -B build-audio -G Ninja && nice -n 19 ionice -c3 cmake --build build-audio -j2 && ctest --test-dir build-audio --output-on-failure`
