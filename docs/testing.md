# Testing debt

A short, honest list of what the test suite still waits on and skips. Counted on master at `de20749`; recount with
`grep -rn 'QTest::qWait(\|QTest::qSleep' tests | wc -l` and `grep -rc QSKIP tests`. Round-1 review item T1 (see
`docs/review-fable-round2-2026-12-24.md`) replaced fixed sleeps in `ui_page` and `perf` with condition waits; this file
records what is left.

## Fixed waits that remain (82 calls)

Most are `QTest::qWait(n)` after the thing under test has already been driven. A fixed wait is the right tool when the
test asserts that nothing happens: no condition can become true, so the test lets time pass and then checks that no
request was made, no state changed, or no redirect was followed.

Kept on purpose, because they assert absence or depend on real time:

- Redirect not followed: `tests/qa/tst_net.cpp:69`, `tests/qa/tst_downloads.cpp:78` (700 ms, long enough for a wrongly followed redirect to arrive).
- Request gate and gateway backoff produce no extra requests: `tests/app/tst_remote_access.cpp:462`, `tests/api/tst_gateway.cpp:452,461` (1.2 s against a 2 s backoff start), `tests/app/tst_core_sync.cpp:503,524` ("every trigger has had its chance").
- Late replies must not set shared state: `tests/remote/tst_remote.cpp:165`; a stopped process reads nothing: `tests/remote/tst_remote.cpp:496-497` (`qSleep`).
- Real-time timers in the code under test: autosave pause (`tests/reader/tst_continue.cpp:202`, `tests/reader/tst_ebook.cpp:228`), 30 s "same time" window in the live continue tests (`tests/app/tst_continue_live.cpp`, 32 s, live servers only), distinct file mtimes (`tests/api/tst_extras.cpp:430`, 1.1 s for filesystem timestamp granularity).
- Audio backend settles before the position is read: `tests/audio/tst_qtoutput.cpp` and `tst_avplayeroutput.cpp` (1.2 to 1.5 s; skipped without an audio device).

Not audited one by one: the short settle waits (50 to 500 ms) in `tests/downloads/tst_manager.cpp`,
`tests/app/tst_downloads_policy.cpp`, `tests/app/tst_core_continue.cpp`, `tests/api/tst_audio_sync.cpp`,
`tests/e2e/tst_e2e.cpp`, `tests/reader/tst_ui_page.cpp`, `tests/reader/tst_modes.cpp` and the rest of `tests/remote/tst_remote.cpp`.
Some of these may be absence checks and some may be sleeps that could become a condition wait. They are the place to
look if a test turns flaky. Loops of the form `while (!cond && t.elapsed() < N) QTest::qWait(5)` are condition waits,
not fixed waits.

## Skipped tests (28 QSKIP)

None of them is a hidden failure: each is gated on something the test machine may not have. The count is per call site.

| Reason | Count | Where |
|---|---|---|
| Live server variables not set (`ABP_LIVE_URL`, `ABP_LIVE_TOKEN_FILE`, `ABP_LIVE_SERVER`, ...) or sample files not given (`ABP_EPUB_FILE`) | 9 | `downloads/tst_live`, `api/tst_live`, `api/tst_audio_live`, `reader/tst_ebook_live`, `reader/tst_real`, `app/tst_continue_live` (2), `app/tst_core_sync_live`, `app/tst_gateway_live` (`ABP_GATEWAY_DIR`) |
| The live server has no suitable data (no unstarted book, no ebook-only epub, no throwaway item without progress) | 3 | `api/tst_audio_live`, `reader/tst_ebook_live`, `app/tst_core_sync_live` |
| Gateway rig tooling missing or not starting (`node`, rig process, `wrangler dev`) | 3 | `app/tst_gateway_live` |
| No audio output device, no sample media, or the audio backend is unusable | 10 | `audio/tst_qtoutput` (5), `audio/tst_avplayeroutput` (5) |
| No Qt TextToSpeech mock back end, or TTS compiled in (the compiled-out case needs an `ABP_TTS=OFF` build) | 2 | `reader/tst_tts` |
| No D-Bus session bus (MPRIS) | 1 | `audio/tst_mpris` |

Consequence: on CI and on a bare machine nothing runs against a real Audiobookshelf server, a real audio device or the
real gateway. Those paths are listed as unverified in `docs/known-gaps.md`.
