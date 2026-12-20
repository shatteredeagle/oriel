# Building for Windows

Status: everything here was written on Linux. Attempts to build on a Windows machine were refused, and WSL Ubuntu cannot produce a native exe anyway. Nothing on this page has been run on Windows.

## Needs (on the Windows machine)

- Qt 6.5+ MSVC kit (e.g. `C:\Qt\6.8.0\msvc2022_64`) including Multimedia; set `QT_ROOT` or pass `-QtRoot`.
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
