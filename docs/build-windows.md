# Building for Windows

Status: the scripts were written on Linux and are built and packaged in CI on `windows-latest` (see "First CI results" below). Nobody has started the resulting installer, zip or app on a Windows desktop.

## Needs (on the Windows machine)

- Qt 6.10 or newer MSVC kit (CI uses 6.10.3, e.g. `C:\Qt\6.10.3\msvc2022_64`) including Multimedia; set `QT_ROOT` or pass `-QtRoot`.
- Visual Studio Build Tools with the Windows 10/11 SDK (the SDK carries the C++/WinRT headers used for SMTC), CMake, Ninja.
- QtKeychain built for that Qt (the api lane needs it).
- NSIS (`makensis`) for the installer. Without it only the portable zip is produced.

## Build and package

```
pwsh packaging\windows\build-windows.ps1 -Version 0.2.0
```

Outputs in `dist\`: `oriel-<v>-windows-x64-setup.exe` (per-user NSIS, installs to `%LOCALAPPDATA%\Programs\oriel`, no admin prompt, uninstaller under HKCU) and `oriel-<v>-windows-x64-portable.zip`. This follows the usual installer + portable convention. The portable zip holds `oriel.portable`; `main.cpp` then keeps settings and caches in `oriel-data\` beside the exe. Both are unsigned (SmartScreen says "unknown publisher": More info, Run anyway).

`cmake --install build\release --prefix <dir>` is an alternative: it installs the exe and runs Qt's deploy script (windeployqt). The ps1 does not depend on it.

## Media keys and the overlay (SMTC)

`src/audio/platform/win/smtc.{h,cpp}`: `SmtcMediaSession` implements `IPlatformMediaSession` with `SystemMediaTransportControls` through C++/WinRT (header-only, from the SDK; links `WindowsApp`). MSVC only (`ABP_HAVE_SMTC`); MinGW builds get no media session.

- Window: SMTC needs an HWND, so the class owns a hidden tool window. `GetForWindow` is called through `ISystemMediaTransportControlsInterop`.
- Metadata: title = book, artist = author, album slot = chapter (the overlay has no chapter line), cover thumbnail. Local cover files are decoded, shrunk to 512 px and passed as an in-memory PNG; token-free http(s) urls (the bridge already filters unsafe ones) go through `RandomAccessStreamReference::CreateFromUri`.
- Buttons: play, pause, stop, next/previous (chapter), rewind 15 s, fast-forward 30 s, seek bar (`PlaybackPositionChangeRequested`).
- Timeline: pushed on state change, seek and metadata change, and resynced every 5 s while playing (Windows moves the bar itself).
- WinRT callbacks arrive on a pool thread and are queued to the Qt thread before any signal is emitted.
- `SetCurrentProcessExplicitAppUserModelID("org.oriel.client")` is set so the overlay names the app. The NSIS shortcut does not carry that ID (stock NSIS cannot set it), so the overlay may still show the exe name until that is checked on a real machine.

## Not verified (all of it)

- Compile of `smtc.cpp` with MSVC (WinRT header names and the `array_view` call are from memory of the API; first compile may need small fixes).
- That the SMTC overlay appears for an unpackaged exe with a hidden host window, that the buttons arrive, and that the thumbnail renders.
- `build-windows.ps1` (vcvars handling, windeployqt flags incl. `--compiler-runtime`, `Compress-Archive`).
- `installer.nsi` (never passed through makensis; `FileFunc` GetSize / EstimatedSize added this round).
- The `install(SCRIPT)` deploy rule in the top-level `CMakeLists.txt` (`qt_generate_deploy_qml_app_script`).
- The Linux configure and the `abp_audio` target still build with these changes (checked on a Linux machine), which proves only that the Windows-only blocks do not break other platforms.

## First CI results (GitHub Actions, `windows-latest`, `.github/workflows/windows.yml`)

`windows.yml` is the first thing that ever built Oriel on Windows. It is `continue-on-error`, so it reports without blocking; the run page is the current truth, this section records what the first runs found (2026-12-21).

- **Qt 6.12.1 cannot be installed with `jurplel/install-qt-action` on Windows.** aqtinstall 3.3.0 looks for `qt6_6121/qt6_6121/Updates.xml`, but the Windows repository for 6.11 and newer uses `qt6_6121/qt6_6121_msvc2022_64/` (checked on download.qt.io). 6.10.3 installs fine, so the workflow uses `win64_msvc2022_64` 6.10.3 until aqtinstall catches up. Linux, macOS and Android are not affected.
- **QtKeychain** is built from source by `scripts/ci/build-qtkeychain.sh` (Ninja, MSVC, installed to `C:\qtkeychain`); that part worked and is cached. Add `C:\qtkeychain\bin` to `PATH` to run the executables.
- **Fixed: `smtc.cpp` did not compile.** MSVC 14.52 rejects `<experimental/coroutine>` with `STL1011`, which C++/WinRT pulls in under `/std:c++17`. `src/audio/CMakeLists.txt` now compiles that one file with `/std:c++20`.
- **Fixed: `NowPlayingSheet.qml` did not compile with Qt 6.10** (`readonly property bool short`, a reserved word: "Expected token identifier" in qmlcachegen). Renamed to `lowHeight`. This was a latent bug on every platform that builds with an older Qt.
- **Fixed: tests hung.** The test executables link `qt6keychain.dll`, which was not next to the Qt DLLs; Windows then waits on a hidden missing-DLL dialog and 46 of 51 tests ran into their timeout. Copying `qt6keychain.dll` into Qt's `bin` before ctest fixed it.
- **Result with that fixed: 49 of 51 ctest tests pass on Windows** (`windows-latest`, MSVC 14.52, Qt 6.10.3). Failing: `api_realtime` and `api_extras` (the log of the failing assertions is uploaded as the `windows-ctest-log` artifact by the next run; look there). `tst_android_java_logic` is excluded (needs `sh`).
- **Packaging works**: `build-windows.ps1` produced the portable zip and (with NSIS on the runner) the installer; 73 MB artifact. `windeployqt` needs `qt6keychain.dll` in Qt's `bin` too (it treats the name as a Qt module). Both are CI workarounds in `windows.yml` and `release.yml`; a proper fix is for the script to copy the DLL next to the exe and tell windeployqt not to resolve it. The result was never run on a real Windows desktop: SMTC, the installer and the SmartScreen behaviour are still unverified.
- A full `windows.yml` run takes 25 to 40 minutes (no compiler cache for MSVC; the test targets dominate the build). Billed at 2x.

## Windows test status (2026-12-24, from the CI logs)

- `api_realtime` failed in runs up to 2026-12-21 because a refused connect to a closed local port takes 1 to 2 s on Windows (SYN retries); the test now waits for the retries (`24252cd`). It passes since.
- `core_host` (about 0.7 s) and `remote_contract` (about 15 s) failed in every run up to `746560b`; the run on `de20749` passes both. The ctest log carried no Qt Test output for any test (every "Output:" is empty, passing tests too), so the failing assertion was never seen and which later commit fixed them was not established. `api_gateway` and `api_extras` passed in all runs inspected.
- `core_headless` failed in the run on `de20749` (31 s). Suspect: `aLongHeldWriterLockIsNotTakenOver` opened `writer.lock` for writing, which QLockFile's `FILE_SHARE_READ` handle refuses on Windows (the backdating is now skipped there). Not confirmed from a log.
- The workflow now reruns failed tests with `-o file,txt` and uploads `windows-test-output/` with the log, so the next failure has its assertion text.
