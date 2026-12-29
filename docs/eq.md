# Audiobook EQ

A small equalizer for spoken word, with a few presets. It is meant for listening in the car (Android Auto plays through the phone's own player, so the phone's EQ covers it), on noisy trains, and for recordings that are dull or boxy. Part 1 ships the shared model and the Android implementation. iOS follows; desktop is out of scope and unchanged.

## Model

`src/audio/eq/eqprofile.{h,cpp}` (Qt Core only, no Qt Multimedia, builds on every target):

- An `EqProfile` has an `id`, a `name`, a one-line `description`, a `preGainDb` and an ordered list of biquad `Filter`s.
- A filter is a type (`HighPass`, `LowShelf`, `HighShelf`, `Peaking`), a frequency in Hz, a gain in dB (ignored by the high-pass) and a Q.
- `designBiquad` computes normalised coefficients with the RBJ "Audio EQ Cookbook" formulas. Frequency is clamped to 1 Hz..0.45 x sample rate and Q to 0.1..20, so any input gives a stable filter.
- `toJson`/`fromJson` and `toWire`/`fromWire` (de)serialise a profile. The wire form is what crosses JNI: `1|<preGainDb>|<type>,<freqHz>,<gainDb>,<q>|...` with type `hp`, `ls`, `hs` or `pk`.
- `IAudioOutput::setEqProfile(const EqProfile&)` is a defaulted no-op, plus `supportsEq()` (false by default). `QtAudioOutput` (desktop) and the test fake use the defaults.
- `PlayerController` exposes `eqPreset` (the id, remembered as `player/eqPreset` like rate and volume), `eqPresets` (id, name, description for the pickers) and `eqSupported`. It pushes the profile to the output when the setting is loaded, on every change and when a book is loaded. An unknown id means Off.

## Presets

Pre-gain is chosen so the highest point of the summed response is at or just under 0 dB, so a full-scale input cannot clip. Every summed boost is at most +4 dB. These numbers are blog-sourced starting points for spoken word (high-pass near 80 Hz, a wide cut around 250 to 350 Hz for mud, a wide lift at 2 to 4 kHz for clarity, care with 5 to 8 kHz sibilance). They have not been tuned by ear and are expected to change after listening tests. `tst_eq` fails if a preset ever goes above +4 dB or above 0 dB after its pre-gain, at 16, 22.05, 44.1, 48 and 96 kHz.

Order in the UI: Off, Car, then the rest.

| Id | Name | Pre-gain | Filters (type, Hz, dB, Q) | Summed peak (before pre-gain) |
|---|---|---|---|---|
| `off` | Off | 0 | none | 0 dB |
| `car` | Car | -3.0 dB | high-pass 110 Q 0.707; peaking 2800 +2.5 Q 0.8; peaking 5000 +1.0 Q 1.0 | +2.9 dB |
| `voice` | Voice clarity | -2.5 dB | high-pass 80 Q 0.707; peaking 300 -3.0 Q 0.8; peaking 3000 +2.5 Q 0.8 | +2.5 dB |
| `muffled` | Muffled recording | -3.0 dB | high-pass 80 Q 0.707; peaking 300 -4.0 Q 0.7; peaking 3000 +3.0 Q 0.7; high shelf 6500 +1.0 Q 0.707 | +3.0 dB |
| `warm` | Warm narrator | -2.0 dB | high-pass 70 Q 0.707; low shelf 180 +2.5 Q 0.707; peaking 3500 -1.5 Q 1.0; high shelf 8000 -2.0 Q 0.707 | +1.6 dB |
| `fast` | Fast listening | -3.0 dB | high-pass 90 Q 0.707; peaking 250 -2.0 Q 0.8; peaking 3000 +2.5 Q 0.8; high shelf 5500 +1.5 Q 0.707 | +2.6 dB |

Car cuts road rumble (the high-pass at 110 Hz is about 14 dB down at 50 Hz) and lifts the speech band above the noise. Fast listening keeps consonants crisp at 2x and above, where time-stretching dulls them.

## Android

The EQ is a Media3 `AudioProcessor` in ExoPlayer's audio sink, so the phone's own player is the only place it has to live. Android Auto, the notification and the lock screen do not own a player: the media session wraps `BookPlayer`, which forwards every command to the core, and the core plays through `PlayerBridge`. `ExoPlayer.Builder` appears once in the sources (`PlayerBridge`), so there is one ExoPlayer and one audio sink for the phone, the car and the notification, and the EQ is on that path. This is read from the code, not tried with a head unit or the Desktop Head Unit.

- `EqRenderersFactory` (a `DefaultRenderersFactory`) builds the `DefaultAudioSink` with `setAudioProcessors({EqAudioProcessor})`. DefaultAudioSink runs custom processors before its speed stage, so the EQ hears the book at recorded speed, not the sped-up one. Verified against the Media3 1.11.1 API (the classes compile against the 1.11.1 jars).
- `EqAudioProcessor` (a `BaseAudioProcessor`) handles 16-bit and float PCM, mono through 8 channels. Other encodings (24 or 32-bit integer) leave it inactive and the audio unchanged. It is active even for Off (a copy), so a preset change never reconfigures the sink.
- `EqDsp` holds the maths (cascade of transposed direct form II biquads, doubles internally). `configure` rebuilds the coefficients for the stream's sample rate and clears state; `flush` (seek, new stream) clears state. 16-bit output is rounded and clipped, never wrapped.
- Live changes: `PlayerBridge.setEq(wire)` stores the spec and hands it to the processor. The next buffer starts a 20 ms linear crossfade between the cascade that is playing and a fresh one for the new spec, so there is no click and no player rebuild. While nothing changes, Off costs a memory copy.
- The service can be destroyed while the core lives on. The spec is kept in `PlayerBridge` (like volume and rate) and applied when the next player is built; `PlayerController` also pushes it on every book load.
- Audio offload stays off. ExoPlayer's default is off and nothing in Oriel enables it; offloaded audio would bypass every `AudioProcessor`. `EqDspTest` fails if a source file enables offload.
- `Media3AudioOutput::setEqProfile` sends `toWire(profile)` through `PlayerBridge.setEq` over JNI (a plain string, like the other setters).

## UI (phone)

- Settings > Playback > Sound: a radio list of the presets, each with a one-line description. It is the default for every book. Hidden when the output has no EQ.
- Now Playing: a Sound tile (sliders glyph, shows the preset name while one is active) opens a bottom sheet with the same list. With the ebook and Finished tiles both shown the action row has no room for a seventh 48 dp tile, so the Speed sheet also has a "Sound: <preset>" row that opens it. There is no per-book override yet.
- All rows are at least 48 dp tall, are radio buttons for a screen reader, and read "<name>, <description>".

## Testing

- `tests/audio/tst_eq.cpp`: coefficients against closed-form RBJ values (peak gain at centre, shelf far-end gain, Butterworth corner), a time-domain run of the difference equation against the analytic response, stability for out-of-range inputs, preset order and sanity (boost cap and no clipping after pre-gain at five sample rates), JSON and wire round trips, malformed input.
- `tests/audio/tst_player.cpp`: the preset reaches the output, is persisted and restored, unknown ids mean Off.
- `packaging/android/test/EqDspTest.java` (run by `run.sh` and the `tst_android_java_logic` ctest): wire parsing (including the exact string C++ produces for Car), response against RBJ values at 44.1 and 48 kHz for 16-bit and float, stereo channel independence, clip-not-wrap, flush, sample-rate change, chunk size independence, click-free live switching, no offload in the sources.
- `mockups/tests/tst_mobile_nowplaying.qml`: the tile, the sheet, the speed-sheet route, the hidden state.

## Not verified

- Nothing was listened to. The presets are untuned, and no one has heard the processor on a device or in an emulator. Whether Car actually helps in a car is unknown.
- `EqAudioProcessor` and `EqRenderersFactory` compile against Media3 1.11.1 but their glue has no unit test (they need Media3 and an Android runtime). The processing they delegate to `EqDsp` is tested on a desktop JDK.
- Whether `DefaultAudioSink` accepts a processor that stays active while the preset is Off on every device and decoder, and how it behaves with 24-bit and float decoder output, is untested on real hardware.
- CPU use of a 6-stage double-precision cascade on a low-end phone is unmeasured (it is a few hundred multiplications per frame; not expected to matter).
- The crossfade length (20 ms) and the zero initial state of the incoming cascade are reasonable but unheard.

## Follow-ups

- A dynamic range compressor or loudness leveling would help in cars more than any EQ curve: quiet narration under road noise and sudden loud passages are both dynamic-range problems. Not built now.
- iOS: implement `IAudioOutput::setEqProfile` in `AvPlayerAudioOutput` from the same profile (an `MTAudioProcessingTap` or AVAudioEngine `AVAudioUnitEQ`), then set `supportsEq()`. The UI already follows `eqSupported`.
- Per-book override, user-editable curves and a spectrum preview.
- Retune the presets after listening tests.
