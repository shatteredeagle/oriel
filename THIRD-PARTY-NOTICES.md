# Third-party notices

Oriel itself is free software under the **MIT License** (`LICENSE`, `LICENSES/MIT.txt`). It is
built on the components below. Nothing is copied into Oriel's own source tree; each is linked as a
shared library or loaded as a plugin, and ships unmodified. Contributors and packagers: see
`docs/licensing.md`.

Full licence texts are in the `LICENSES/` folder, installed with every package:

| Package | Where the texts are |
|---|---|
| Linux AppImage / install | `usr/share/doc/oriel/` (`LICENSE`, `THIRD-PARTY-NOTICES.md`, `LICENSES/`) |
| macOS | `Oriel.app/Contents/Resources/licenses/`, and `LICENSE` + this file at the top of the dmg |
| Windows installer and portable zip | `licenses\` next to `oriel.exe` |
| Source repository | the repository root |

## Components

| Component | Licence (SPDX) | How Oriel uses it | Upstream |
|---|---|---|---|
| Qt Core, Gui, Network, Qml, Quick, Quick Controls 2 (and Qt Quick Templates 2, Qt Quick Shapes, QmlModels, QmlMeta, QmlWorkerScript, OpenGL, which these load) | LGPL-3.0-only (Qt also offers GPL-2.0/GPL-3.0 and a commercial licence; Oriel uses the LGPL option) | Shared libraries, unmodified | https://code.qt.io/cgit/qt/qtbase.git/ and https://code.qt.io/cgit/qt/qtdeclarative.git/ |
| Qt Multimedia (FFmpeg media backend plugin) | LGPL-3.0-only (same options as above) | Shared library plus plugin, unmodified | https://code.qt.io/cgit/qt/qtmultimedia.git/ |
| Qt DBus (Linux only: MPRIS / media keys) | LGPL-3.0-only | Shared library, unmodified | https://code.qt.io/cgit/qt/qtbase.git/ |
| FFmpeg (libavcodec, libavformat, libavutil, libswresample, libswscale), loaded by the Qt Multimedia FFmpeg backend | LGPL-2.1-or-later in Qt's official builds (no GPL or non-free parts) | Shared libraries, unmodified, decode audio | https://ffmpeg.org/legal.html and https://doc.qt.io/qt-6/qtmultimedia-attribution-ffmpeg.html |
| Third-party code inside Qt Multimedia: dr_libs (Unlicense or MIT-0), Signalsmith Stretch (MIT) | permissive | Part of the Qt Multimedia library | https://doc.qt.io/qt-6/qtmultimedia-index.html |
| Qt TextToSpeech (optional, "Listen" in the ebook reader; speech engines are the OS's, or speechd/flite plugins on Linux) | LGPL-3.0-only (same options as above) | Shared library plus plugins, unmodified | https://code.qt.io/cgit/qt/qtspeech.git/ |
| QtKeychain | BSD-3-Clause ("modified BSD") | Shared library; stores the sign-in token in the OS keychain | https://github.com/frankosterfeld/qtkeychain |
| micro-ecc (vendored, `third_party/micro-ecc`, v1.1 commit 24c60e2) | BSD-2-Clause, Copyright (c) 2014 Kenneth MacKay | Static, compiled in; ECDSA P-256 for the pairing gateway device key | https://github.com/kmackay/micro-ecc |
| QR Code generator library by Project Nayuki (vendored, `third_party/qrcodegen`) | MIT | Static, compiled in; draws the pairing QR code | https://www.nayuki.io/page/qr-code-generator-library |
| Libraries that Qt itself bundles or depends on (ICU, HarfBuzz, FreeType, libpng, PCRE2, zlib, double-conversion, md4c and others) | mixed permissive and LGPL; see Qt's list | Shipped with the Qt libraries | https://doc.qt.io/qt-6/licenses-used-in-qt.html |

The EPUB reader (`src/reader`) adds **no third-party code or library**. EPUBs are zip files and Qt only offers
its zip reader as private API, so `src/reader/inflate.cpp` is a small DEFLATE decoder written for Oriel from RFC 1951
(the canonical-Huffman decoding idea is the one described in zlib's `contrib/puff`, no code was copied) and
`src/reader/zip_reader.cpp` reads the zip directory. Both are MIT like the rest of Oriel. Book text is laid out with
Qt's own rich text (`QTextDocument`); there is no web engine.

Qt version these notes were checked against: **Qt 6.12.1** (the version the development builds use).
Release builds state their exact Qt version in the release notes.

QtKeychain talks to the platform's secret store: macOS Keychain, the Windows Credential Store, and on
Linux the Secret Service / KWallet over D-Bus (it can also use libsecret if it was built with it;
the Linux build checked here links D-Bus only). Those are operating-system services, not bundled.

Oriel's repository contains no font files and no third-party images (checked: no `.ttf`/`.otf` under
`qml/` or `packaging/`; the UI uses system fonts). The application icon in `packaging/icons/` is
treated as Oriel's own artwork under the MIT License (see `docs/licensing.md`, "Unverified").

## What each licence requires of you when you redistribute Oriel

**Qt (LGPL-3.0).** Oriel keeps Qt as shared libraries so you can replace them:

* Qt is linked dynamically on every desktop platform (checked in `CMakeLists.txt` and the packaging
  scripts: no `-static`, no static Qt kit; the AppImage, `.app` and Windows folder all carry Qt as
  separate `.so` / framework / `.dll` files).
* Oriel is MIT licensed and is not a modified version of Qt; the Qt libraries it ships are
  unmodified binaries.
* You may replace the Qt libraries with your own build of the same Qt version and run Oriel with
  them (steps below). Reverse engineering for debugging such modifications is permitted.
* This notice, the LGPL-3.0 text (`LICENSES/LGPL-3.0-only.txt`, which incorporates the GPL-3.0 text
  in `LICENSES/GPL-3.0-only.txt`) and the statement that Oriel uses Qt under the LGPL travel with
  every package.

**FFmpeg (LGPL-2.1-or-later).** Same shape: shared libraries, unmodified, licence text included.
It must be an LGPL-only build. A distribution FFmpeg built with `--enable-gpl` (x264, x265 and so
on) would make the combined package GPL; the packaging scripts refuse to build one (see
`docs/licensing.md`).

**QtKeychain (BSD-3-Clause).** Keep the copyright notice, the conditions and the disclaimer
(`LICENSES/BSD-3-Clause-QtKeychain.txt`) with binary redistributions. The author's name may not be
used to endorse derived products.

## Written offer and source for Qt and FFmpeg

Qt and FFmpeg are not modified by Oriel. Their complete corresponding source code is available from
their projects:

* Qt 6.12.1 source (all modules): https://download.qt.io/official_releases/qt/6.12/6.12.1/single/
  (one tarball) or https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/ (per module),
  and https://code.qt.io/cgit/qt/ (git).
* The FFmpeg that Qt ships, and the scripts that build it:
  the build scripts are in Qt's git repository at https://code.qt.io/cgit/qt/qt5.git/tree/coin/provisioning
  (as linked from Qt's FFmpeg attribution page), and the FFmpeg 9.0.2 source Qt 6.12.1 lists is
  https://ffmpeg.org/releases/ffmpeg-9.0.2.tar.gz
* QtKeychain: https://github.com/frankosterfeld/qtkeychain

Written offer: for at least three years after you received a copy of Oriel, the Oriel project will
give you, on request, a copy of the source code of the Qt and FFmpeg libraries contained in that
copy, on a medium customarily used for software interchange, for a charge no more than the cost of
physically performing the distribution. Ask by opening an issue in the Oriel repository and name the Oriel version and the package you have. Because the source
for these libraries is published at the addresses above, this offer is normally satisfied by those
links.

## Replacing the Qt libraries

1. Build or obtain Qt **of the same minor version** the package was built with (see Settings >
   About or the release notes), configured as shared libraries. Qt's own installer builds work.
2. **Linux AppImage:** run `./oriel-<version>-x86_64.AppImage --appimage-extract`, copy your
   `libQt6*.so.6` over the ones in `squashfs-root/usr/lib/` (and plugins/QML modules in
   `squashfs-root/usr/plugins` and `squashfs-root/usr/qml` if you changed them), then start
   `squashfs-root/AppRun`. Or point the loader at your own build:
   `LD_LIBRARY_PATH=/path/to/Qt/lib QML_IMPORT_PATH=/path/to/Qt/qml QT_PLUGIN_PATH=/path/to/Qt/plugins squashfs-root/AppRun`.
3. **Windows:** in the install folder (or the portable folder) replace the `Qt6*.dll` files, the
   `plugins\` and `qml\` folders with your build's, and run `oriel.exe`.
4. **macOS:** replace the frameworks in `Oriel.app/Contents/Frameworks/`, and `PlugIns/` and
   `Resources/qml/`, then re-sign: `codesign --force --deep --sign - Oriel.app` (ad-hoc is enough
   to run it locally).
5. Or build Oriel from source against your own Qt: see `docs/build.md`. Oriel's source is the
   complete corresponding application code.

## Trademarks

"Audiobookshelf" is a trademark of its owners. Oriel is an independent, unofficial client and is not
affiliated with or endorsed by the Audiobookshelf project. "Qt" is a trademark of The Qt Company Ltd.

## Not verified

The Windows and macOS dependency lists, and the exact contents of Qt's official binaries (which
third-party libraries they bundle and their versions), were not inspected when this file was written;
the Qt link above is the authoritative list. See `docs/licensing.md`, section "Unverified".
