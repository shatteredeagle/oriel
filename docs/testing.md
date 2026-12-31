# Testing debt

A short, honest list of what the test suite still waits on and skips. Counted on this branch (after the round-3 test fixes; the count at `de20749` was 82); recount with
`grep -rn 'QTest::qWait(\|QTest::qSleep' tests | wc -l` and `grep -rc QSKIP tests`. Round-1 review item T1 (see
`docs/review-fable-round2-2026-12-24.md`) replaced fixed sleeps in `ui_page` and `perf` with condition waits; this file
records what is left.

## Fixed waits that remain (94 calls)

Most are `QTest::qWait(n)` after the thing under test has already been driven. A fixed wait is the right tool when the
test asserts that nothing happens: no condition can become true, so the test lets time pass and then checks that no
request was made, no state changed, or no redirect was followed.

Kept on purpose, because they assert absence or depend on real time:

- Redirect not followed: `tests/qa/tst_net.cpp:69`, `tests/qa/tst_downloads.cpp:78` (700 ms, long enough for a wrongly followed redirect to arrive).
- Request gate and gateway backoff produce no extra requests: `tests/app/tst_remote_access.cpp:462`, `tests/api/tst_gateway.cpp:452,461` (1.2 s against a 2 s backoff start), `tests/app/tst_core_sync.cpp:503,524` ("every trigger has had its chance").
- Late replies must not set shared state: `tests/remote/tst_remote.cpp:165`; a stopped process reads nothing: `tests/remote/tst_remote.cpp:496-497` (`qSleep`).
- Real-time timers in the code under test: autosave pause (`tests/reader/tst_continue.cpp:202`, `tests/reader/tst_ebook.cpp:228`), 30 s "same time" window in the live continue tests (`tests/app/tst_continue_live.cpp`, 32 s, live servers only), distinct file mtimes (`tests/api/tst_extras.cpp:430`, 1.1 s for filesystem timestamp granularity).
- Cast: `tests/cast/tst_cast_player.cpp` waits 1.2 to 1.7 s so a status arrives after the 1.5 s command grace period (a pause from outside is told apart from our own), and the session tests run short heartbeat and reconnect windows against a fake TLS receiver on 127.0.0.1 (`tests/cast/fake_cast_receiver.h`, built from the C0 spike's notes, not from a real device).
- Audio backend settles before the position is read: `tests/audio/tst_qtoutput.cpp` and `tst_avplayeroutput.cpp` (1.2 to 1.5 s; skipped without an audio device).

Not audited one by one: the short settle waits (50 to 500 ms) in `tests/downloads/tst_manager.cpp`,
`tests/app/tst_downloads_policy.cpp`, `tests/app/tst_core_continue.cpp`, `tests/api/tst_audio_sync.cpp`,
`tests/e2e/tst_e2e.cpp`, `tests/reader/tst_ui_page.cpp`, `tests/reader/tst_modes.cpp` and the rest of `tests/remote/tst_remote.cpp`.
Some of these may be absence checks and some may be sleeps that could become a condition wait. They are the place to
look if a test turns flaky. Loops of the form `while (!cond && t.elapsed() < N) QTest::qWait(5)` are condition waits,
not fixed waits.

## Skipped tests (22 QSKIP call sites)

None of them is a hidden failure: each is gated on something the test machine may not have. The count is per call site.

| Reason | Count | Where |
|---|---|---|
| Live server variables not set (`ABP_LIVE_URL`, `ABP_LIVE_TOKEN_FILE`, `ABP_LIVE_SERVER`, ...) or sample files not given (`ABP_EPUB_FILE`) | 9 | `downloads/tst_live`, `api/tst_live`, `api/tst_audio_live`, `reader/tst_ebook_live`, `reader/tst_real`, `app/tst_continue_live` (2), `app/tst_core_sync_live`, `app/tst_gateway_live` (`ABP_GATEWAY_DIR`) |
| The live server has no suitable data (no unstarted book, no ebook-only epub, no throwaway item without progress) | 3 | `api/tst_audio_live`, `reader/tst_ebook_live`, `app/tst_core_sync_live` |
| Gateway rig tooling missing or not starting (`node`, rig process, `wrangler dev`) | 3 | `app/tst_gateway_live` |
| No audio output device or no ffmpeg (decided once in `initTestCase`; the binary then exits 77 and ctest prints "Skipped"). With a device and media, a player error or a position that never moves is a failure, not a skip | 4 | `audio/tst_qtoutput` (2), `audio/tst_avplayeroutput` (2) |
| No Qt TextToSpeech mock back end, or TTS compiled in (the compiled-out case needs an `ABP_TTS=OFF` build) | 2 | `reader/tst_tts` |
| No D-Bus session bus (MPRIS); exits 77 like the audio tests | 1 | `audio/tst_mpris` |

How skips show up in ctest: the audio binaries exit 77 when everything was skipped (`SKIP_RETURN_CODE 77`), and the live
tests carry `SKIP_REGULAR_EXPRESSION "SKIP *:[^\n]*set ABP_"`, so a run that did nothing prints "Skipped" instead of
"Passed". `tst_android_java_logic` runs through `src/audio/android_java_logic.cmake`: it needs `run.sh` to exit 0 and a
completion line from each of the eleven suites, and it prints "Skipped" when only `LogTest` could not run (no `android.jar`).

Clock skew: `AbsClient::noteServerDate` estimates the server clock from the `Date` header (whole seconds) with the middle of
the second and of the round trip, keeps the sample with the shortest round trip and reports anything under 2 s as zero.
Tests that depend on which side is "later" use margins of 6 s or more (the estimate is good to about 1 s plus half a round
trip), never the 1 to 2 s that made `api_extras` flake under load.

Consequence: on CI and on a bare machine nothing runs against a real Audiobookshelf server, a real audio device or the
real gateway. Those paths are listed as unverified in `docs/known-gaps.md`.
