// SPDX-License-Identifier: MIT
// The headless core host for the Android playback service (docs/mobile/android-design.md section 15): ONE OrielCore on a
// plain QCoreApplication (no QGuiApplication, no QtQuick), living in the service process next to the Media3 service.
//
// Lifecycle
//   Java  CoreHost.ensureStarted(ctx) -> CoreService (own thread runs QtServiceBase.onCreate) -> native main()
//   main  returns runServiceMain(argc, argv) when argv holds "-service": QCoreApplication, startCore(dataDir),
//         JNI CoreHost.onNativeReady(true) once the event loop runs, app.exec(), stopCore().
// startCore may also be called by a host that already owns a QCoreApplication (tests, other entry points).
#pragma once
#include "app/android/last_played.h"
#include "app/oriel_core.h"
#include "cast/cast_discovery.h"
#include <QString>
#include <functional>

class QCoreApplication;

namespace abp {
class IAudioOutput;
class IPlatformMediaSession;
class ITokenStore;
}

namespace abp::android {

// The pieces the platform supplies. startCore uses the Android ones (createMedia3AudioOutput,
// createAndroidMediaSession, createAndroidTokenStore); tests pass fakes.
struct CoreParts {
    IAudioOutput *output = nullptr;
    ITokenStore *tokenStore = nullptr;
    IPlatformMediaSession *mediaSession = nullptr;   // may be null (no session published)
    bool cast = false;                               // route playback to Cast devices (docs/cast-design.md)
    cast::ICastDiscovery *castDiscovery = nullptr;   // null: add by IP only; the core does not own it
};

// The options of the service core, given the parts and settings. Pure: used by startCore and by the desktop test.
//   writerMode Enforce, browseSnapshot true, persistCatalog true; state files live in `dataDir` (catalog.json, browse.json,
//   lastplayed.json, writer.lock) and downloads in <dataDir>/downloads.
CoreOptions serviceCoreOptions(const QString &dataDir, const CoreParts &parts, QSettings *appSettings, QSettings *sessionSettings);

// The app-private directory for the core's state: Context.getFilesDir() on a device.
QString defaultDataDir();

// The IPC socket of the core: <defaultDataDir()>/core.sock. App-private (filesDir is mode 0700 for the app's uid), reachable from
// both processes of the app (same uid, same path), well below the 108 byte sun_path limit. The core process listens on it
// (runServiceMain), the UI process connects to it (main.cpp).
QString coreSocketPath();

// Persistent log: routes qInfo/qWarning/qCritical of this process into the org.oriel.OrielLog day file (filesDir/logs, shared with
// the Java side, kept 7 days) next to the default Android logcat output. Call once after the QCoreApplication exists. No-op off Android.
void installPersistentLog();

// Creates the one OrielCore (and its LastPlayedTracker) on the current QCoreApplication, restores the session from the
// token store and starts it. Must be called on the application's main thread, once. `dataDir` empty: defaultDataDir().
// Returns 0 on success, or a non-zero error code (2: no QCoreApplication, 3: already started, 4: data dir not writable).
int startCore(const QString &dataDir);
// Same with explicit parts (the form startCore uses; the desktop test calls this one).
int startCoreWith(const QString &dataDir, const CoreParts &parts);

OrielCore *core();                       // null before startCore and after stopCore
LastPlayedTracker *lastPlayedTracker();
// The last book played (from disk). Valid even before startCore.
LastPlayedInfo lastPlayed();
// Loads `bookId` into the player. The service core never autoplays on load; `thenPlay` plays once it has loaded
// (a user "play this book"). Plays nothing when the load fails.
bool loadBook(const QString &bookId, bool thenPlay);
// Loads the last book into the player (parked, NOT playing) so that a play command can start it at once. False when
// there is none or the core is not running. Never starts playback.
bool loadLastPlayed();
// After a core (re)start: parks the last book once, when the session is signed in AND the first library load has finished
// (loaded or failed). The park opens a server session (POST /play), so it never races the library fetch. Skipped when a book
// is loaded or loading by then. runServiceMain calls it; the desktop test drives it with startCoreWith.
void parkLastPlayedAfterStart();

// Final sync and teardown. Safe to call twice.
void stopCore();

#ifdef Q_OS_ANDROID
// main() of the headless process: returns the exit code. Call when argv contains "-service".
// `onStarted` (optional) runs once on the Qt thread after the core exists; test harnesses use it to add command hooks.
int runServiceMain(int argc, char **argv, const std::function<void(QCoreApplication &)> &onStarted = {});
#endif

} // namespace abp::android
