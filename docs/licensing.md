<!-- SPDX-License-Identifier: MIT -->
# Licensing: contributors and packagers

This is a plain-language working summary, not legal advice and not a legal conclusion.

## The short version

* Oriel's own code is **MIT** (`LICENSE`). Every first-party source file carries
  `SPDX-License-Identifier: MIT` (`scripts/add-spdx-headers.py` adds it to new files; run it with
  `--write` before committing a new source file, or just add the line yourself; it covers `src`, `qml`, `tests`, `scripts`, `packaging`, `cmake`, `tools` and `mockups/tests`, and its dry run lists what is missing). The QML suites in `mockups/tests/` were still without the line when this was written.
* Oriel uses **Qt 6 under the LGPL-3.0** and loads **FFmpeg (LGPL)** through Qt Multimedia. Both are
  separate shared libraries that we do not modify. Keeping it that way is what keeps MIT-plus-LGPL
  workable on desktop.
* Everything third-party is listed in `THIRD-PARTY-NOTICES.md`; full texts are in `LICENSES/`.
  Both ship in every package and the notices show in Settings > About > Licences.

## Rules for contributors

1. **Link Qt dynamically.** Do not add a static Qt build, `-static`, or `QT_STATIC` anywhere.
2. **Only LGPL-capable Qt modules.** Check a new module in the Qt docs (https://doc.qt.io/qt-6/licensing.html)
   or its headers' `SPDX-License-Identifier` line before using it. Some Qt add-on modules are
   GPL-only or commercial-only (Qt's licensing page lists them; which ones is UNVERIFIED here, we
   did not re-check the 6.12 list). Those must not be added. Today's modules are all LGPL-capable
   (see below).
3. **No new dependency without a row in `THIRD-PARTY-NOTICES.md`** and its licence text in
   `LICENSES/`. Prefer MIT/BSD/Apache/LGPL; no GPL/AGPL libraries (they would force the app to GPL).
4. **Don't copy code or assets** from GPL projects (including the official Audiobookshelf apps,
   which are GPL-3.0) into Oriel. Reading their API behaviour is fine; copying source is not.
   Audiobookshelf's server API is described in `docs/api-notes.md`.
5. **No fonts or images** with unclear licences. If you add one, add it to the notices.

## What was checked (2026-12-17, Linux dev build, Qt 6.12.1)

* Direct CMake dependencies (`find_package`): Qt6 Core, Gui, Network, Qml, Quick, QuickControls2,
  Multimedia, Test (tests only), DBus (Linux, optional), and Qt6Keychain (QtKeychain 0.18.0 on the
  dev box). Windows links `WindowsApp`; macOS the system `MediaPlayer` and `AppKit` frameworks
  (operating-system libraries).
* The SPDX line in the installed Qt 6.12.1 headers for Core, Gui, Network, Qml, Quick,
  QuickControls2, Multimedia, DBus, OpenGL, QmlMeta is
  `LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`, so each can be used
  under the LGPL-3.0. (`QtQuickTemplates2` and `QtQmlModels` headers have no SPDX line in their
  top-level include; they are part of qtdeclarative, which Arch's package metadata lists as
  `GPL-3.0-only LGPL-3.0-only LicenseRef-Qt-Commercial Qt-GPL-exception-1.0`.)
* `ldd build/oriel` on the dev build shows Qt libraries, QtKeychain, D-Bus and a long list of
  system libraries (ICU, HarfBuzz, FreeType, libpng, PCRE2, libcurl and others pulled in by Qt and
  the distribution; none are linked by Oriel's own CMake files).
* Qt Multimedia's plugin `plugins/multimedia/libffmpegmediaplugin.so` links `libavcodec`,
  `libavformat`, `libswresample`, `libswscale`, `libavutil` and, **on this Arch box, `libx264`,
  `libx265`, `libvpx`**. The system FFmpeg 9.1 here reports `--enable-gpl --enable-version3` and
  `libavcodec license: GPL version 3 or later`. **An AppImage built from this machine's Qt would
  therefore be GPL-tainted**, which is why the FFmpeg check below exists.
* Qt's own statement (https://doc.qt.io/qt-6/qtmultimedia-attribution-ffmpeg.html, Qt 6.12.1):
  FFmpeg is LGPL-2.1-or-later and "the binaries that ship with Qt in the online installer do not
  contain" the GPL or LGPLv3 optional components.
* No font files and no image assets other than Oriel's own icon exist under `qml/` or `packaging/`.

## What was checked for the Android APK (2026-12-24, Qt 6.12.1 arm64-v8a build)

* `packaging/android/build.gradle` declares `androidx.core:core:1.17.0` and Media3 `media3-exoplayer`,
  `media3-session`, `media3-datasource` at 1.11.1. `./gradlew --offline dependencies --configuration
  releaseRuntimeClasspath` in the Android build directory resolves 40 artifacts: AndroidX (Annotation, Collection,
  Concurrent, Core, Lifecycle, Arch Core, Media, ExifInterface, Startup, Tracing, Profile Installer and others),
  Media3 (8 modules), Guava 33.3.1-android with failureaccess, Kotlin stdlib 2.2.10, kotlinx.coroutines 1.8.1,
  JetBrains annotations 23.0.0 and JSpecify 1.0.0. All are Apache-2.0. Re-run the report and update
  `THIRD-PARTY-NOTICES.md` whenever `build.gradle` or a Qt upgrade changes this list (Qt's Gradle template also pulls
  AndroidX pieces).
* The APK also carries `libssl_3.so` and `libcrypto_3.so` (OpenSSL 3.5.10, built by `scripts/ci/build-android-openssl.sh`
  from the official source tarball, Apache-2.0), Qt (LGPL, as shared libraries inside the APK), and the same static micro-ecc code
  as the desktop builds. FFmpeg is not used on Android (Media3 plays the audio).
* Texts: `LICENSES/Apache-2.0.txt` and `LICENSES/BSD-2-Clause-micro-ecc.txt` were added. The APK carries
  `THIRD-PARTY-NOTICES.md` and every `LICENSES/*.txt` inside the app (`qrc:/legal/`, see `CMakeLists.txt`) and the
  release page and repository carry them too. The in-app Licences view shows the notices file, read in C++ (`AppInfo::thirdPartyNotices()`; Qt 6 blocks `XMLHttpRequest` GET on `qrc:` files, so QML cannot read it); the texts are in the resource for the record. Not verified: the opened content of the APK on a device, any per-library
  NOTICE files, and whether Qt's Android Gradle template adds dependencies not seen in the release report.
* LGPL on Android: Qt stays as separate `.so` files in the APK, but relinking an APK needs re-signing with the user's own key;
  the replace steps in `THIRD-PARTY-NOTICES.md` do not cover Android yet (open item).

## Qt and the LGPL: how Oriel meets it

LGPL-3.0 section 4 (combined works) asks for: a notice that Qt is used and covered by the LGPL,
the licence texts, and a way for the user to replace Qt and still run the app.

| Requirement | How |
|---|---|
| Notice and texts | `THIRD-PARTY-NOTICES.md`, `LICENSES/LGPL-3.0-only.txt`, `LICENSES/GPL-3.0-only.txt`, shipped in every package and in the app (Settings > About > Licences) |
| Dynamic linking | `CMakeLists.txt` links `Qt6::*` imported (shared) targets; AppImage, `.app` and Windows packages carry Qt as separate shared libraries (`linuxdeploy-plugin-qt`, `macdeployqt`, `windeployqt`) |
| User can replace Qt | steps in `THIRD-PARTY-NOTICES.md` ("Replacing the Qt libraries"); Oriel's source is public so a relink or rebuild is possible |
| Source for Qt | links to download.qt.io (exact version) plus a written offer in `THIRD-PARTY-NOTICES.md` |
| No restrictions | the MIT licence on Oriel does not forbid reverse engineering for debugging Qt modifications |

**Release builds must state the exact Qt version of each package** in the release notes so the source
link points to the right tarball. The Qt version differs by package (Linux AppImage and Android 6.12.1,
Windows 6.10.3, macOS 6.12.1 from Qt's official binaries), so the 0.2.0 notes in `CHANGELOG.md` list it per file;
do the same in every release (`docs/releasing.md`, step 1).

## FFmpeg

Qt Multimedia's FFmpeg backend loads whichever `libav*` it was linked against. Rules:

* Release packages must contain an **LGPL-only** FFmpeg: use **Qt's official binaries** (online
  installer, or `aqt install-qt`), not the distribution's Qt or FFmpeg (Arch, Fedora, Homebrew
  and others enable GPL codecs).
* `packaging/check-ffmpeg-license.sh <dir>` (Windows: `packaging\check-ffmpeg-license.ps1`) scans
  every `libavcodec`, `libavformat`, `libavutil`, `libswresample`, `libswscale`, `libpostproc`,
  `libavfilter`, `libavdevice` under `<dir>` for `--enable-gpl`, `--enable-nonfree` and a
  "license: GPL" banner, and fails on bundled GPL-only codec libraries (`libx264`, `libx265`,
  `libxvidcore`, `libfdk-aac`, ...). `--enable-version3` only warns (LGPL-3.0-or-later is allowed,
  but the notices must then say LGPL-3.0 for FFmpeg).
* It is wired into `packaging/linux/build-appimage.sh` (after the AppDir is populated and before the
  AppImage is made), `packaging/macos/build-dmg.sh` (before signing) and
  `packaging/windows/build-windows.ps1`. On Linux it fails when no bundled FFmpeg is found
  (`REQUIRE_FFMPEG=1` is the default there, because then the app would use a system FFmpeg we cannot
  vouch for). On macOS the default is not to require one: the app pins Qt's AVFoundation (darwin) backend, which uses the
  system's media framework and no FFmpeg, and `build-dmg.sh` drops the FFmpeg plugin that Qt's official macOS binaries add. Set `REQUIRE_FFMPEG=0`
  or `1` explicitly only if you know why.
* If it fails: install Qt from the official installer, point the build at it (`QMAKE=`,
  `CMAKE_PREFIX_PATH`, `QT_ROOT`), and rebuild. Do not "fix" it by deleting the libraries.
* A distro package (not an AppImage) may use the system FFmpeg; then the packager's distribution
  is responsible for the licence combination.

## Packaging map

| Package | Notices go to | Mechanism |
|---|---|---|
| Linux install / AppImage | `usr/share/doc/oriel/` | `install(FILES ...)` in `CMakeLists.txt` (`CMAKE_INSTALL_DOCDIR`), copied into the AppDir by `cmake --install` |
| macOS `.app` | `Contents/Resources/licenses/` | `MACOSX_PACKAGE_LOCATION` in `CMakeLists.txt`; `build-dmg.sh` checks the folder and puts `LICENSE` and the notices next to the app in the dmg |
| Windows installer | `licenses\` in the install dir; installer licence page shows MIT plus a pointer | `build-windows.ps1` stages the files and generates the page text, `installer.nsi` shows it when `/DLICENSEFILE` is given |
| Windows portable zip | `licenses\` | same staging folder |
| Android APK / AAB | inside the app | the notices and every `LICENSES/*.txt` compiled in as `qrc:/legal/...` (`CMakeLists.txt`); no separate files are written into `assets/` |
| In the app | Settings > About > Licences | `THIRD-PARTY-NOTICES.md` compiled in as `qrc:/legal/THIRD-PARTY-NOTICES.md`, read by `AppInfo::thirdPartyNotices()` |

## iOS and the App Store (caveat from `docs/mobile-plan.md`)

Android and desktop are not affected by the following. For iOS there is no authoritative answer that
we found for "an MIT app that uses open-source (LGPL) Qt, distributed through the App Store". The Qt
Company's own obligations page says LGPLv3 needs the user to be able to relink, that static linking
may bring the application under the LGPL, and that some means of distribution "such as online
application stores, may have rules that are in conflict with LGPL". Qt's commercial licences are
the supported route for store distribution. Separately, GPL-family licences and Apple's terms have
been in conflict before (VLC for iOS, 2011). `docs/mobile-plan.md` section 2 lists the options and
sources. We make no claim about which option is legal; the maintainer decides before any iOS store
submission, and asking The Qt Company in writing is the first step. Until then iOS means "build from
source yourself".

## Unverified

Things this document could not confirm. Treat them as open items before the first public release.

* **Windows and macOS dependency lists.** The Windows package is built and packaged in CI (the `Package`
  step of `windows.yml`) and the macOS dmg script has been run, but no package was opened and inspected on
  those systems, and nobody has started the Windows files. In particular:
  `MACOSX_PACKAGE_LOCATION` for the licence files, the NSIS licence page, and
  `check-ffmpeg-license.ps1`.
* **What the official Qt binaries bundle.** Which libav* file names Qt's installer ships on each
  platform (the scripts assume `libav*.so*`, `libav*.dylib`, `avcodec-NN.dll`), and the full list of
  third-party libraries inside Qt's binaries, which Qt documents at
  https://doc.qt.io/qt-6/licenses-used-in-qt.html but we did not audit.
* **The contents of the AppImage.** The Forgejo release job builds it on a host that has a system Qt, and
  linuxdeploy can then bundle that host's Qt and libraries instead of the official ones (round 3 review
  R3B-2); until that is fixed and the inventory is redone, the notices do not cover those host libraries.
  `linuxdeploy` copies the dependency closure of the binary and
  plugins (ICU, HarfBuzz, FreeType, libpng, libcurl, Kerberos, ...). The notices list only the Qt-level
  families; a full per-library inventory of a built AppImage was not done. Run the check script and
  `find build/AppDir -name '*.so*'` on a real build and extend the notices if a library is not covered.
  Libraries that linuxdeploy excludes (glibc, libGL, ...) come from the user's system.
* **Qt Multimedia GStreamer fallback.** If a build enables the GStreamer backend, its licences
  (LGPL plus plugin licences, some GPL) are not covered here.
* **Qt Quick Controls styles.** Only the `Basic` style and the system palette are used; other
  styles (Material, Universal, Fluent) were not reviewed.
* **Authorship of `packaging/icons/`.** Assumed to be Oriel's own artwork (the repository history
  shows it added in the first commits); no external source was found, but this was not confirmed
  with the author.
* **The legal conclusions.** Whether the LGPL relink requirement is met for each package by
  "replace the shared libraries" instructions, and whether MIT-plus-Qt can go on the iOS App Store,
  are not legal advice.
* **QtKeychain on the AppImage.** The Linux dev build links D-Bus only (no libsecret); a different
  build of QtKeychain may link libsecret (LGPL-2.1-or-later) and the notices would need a row.
