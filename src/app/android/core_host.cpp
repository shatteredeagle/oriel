// SPDX-License-Identifier: MIT
#include "core_host.h"
#include "audio/audiooutput.h"
#include "audio/platform/mediasession.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <memory>
#ifdef Q_OS_ANDROID
#include "api/platform/android/token_store_android.h"
#include "audio/platform/android/platform_android.h"
#include <QJniEnvironment>
#include <QJniObject>
#include <android/log.h>
#endif

namespace abp::android {

namespace {
struct Host {
    QSettings *appSettings = nullptr;
    QSettings *sessionSettings = nullptr;
    std::unique_ptr<OrielCore> core;
    LastPlayedTracker *tracker = nullptr;
};
Host *g_host = nullptr;

#ifdef Q_OS_ANDROID
void logi(const QString &s) { __android_log_print(ANDROID_LOG_INFO, "OrielCore", "%s", qPrintable(s)); }
#else
void logi(const QString &) {}
#endif
} // namespace

CoreOptions serviceCoreOptions(const QString &dataDir, const CoreParts &parts, QSettings *appSettings, QSettings *sessionSettings)
{
    CoreOptions o;
    o.output = parts.output;
    o.tokenStore = parts.tokenStore;
    o.mediaSessionImpl = parts.mediaSession;
    o.mediaSession = parts.mediaSession != nullptr;
    o.settings = appSettings;
    o.sessionSettings = sessionSettings;
    o.dataDir = dataDir;
    o.downloadsDir = QDir(dataDir).filePath(QStringLiteral("downloads"));
    o.coversDir = QDir(dataDir).filePath(QStringLiteral("covers"));
    o.writerMode = CoreOptions::WriterMode::Enforce;
    o.browseSnapshot = true;
    o.persistCatalog = true;
    o.player.autoPlayOnLoad = false;   // nothing starts by itself: a restart or a resume parks the book, play() is explicit
    return o;
}

QString defaultDataDir()
{
#ifdef Q_OS_ANDROID
    QJniObject ctx(QNativeInterface::QAndroidApplication::context());
    if (ctx.isValid()) {
        QJniObject f = ctx.callObjectMethod("getFilesDir", "()Ljava/io/File;");
        if (f.isValid()) {
            const QString p = f.callObjectMethod("getAbsolutePath", "()Ljava/lang/String;").toString();
            if (!p.isEmpty()) return p;
        }
    }
#endif
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

int startCoreWith(const QString &dataDirIn, const CoreParts &parts)
{
    if (!QCoreApplication::instance()) return 2;
    if (g_host) return 3;
    const QString dir = dataDirIn.isEmpty() ? defaultDataDir() : dataDirIn;
    if (!QDir().mkpath(dir) || !QFileInfo(dir).isWritable()) return 4;
    auto *h = new Host;
    QCoreApplication *app = QCoreApplication::instance();
    // Plain ini files in the data dir: the settings are the core's, not shared with the UI process's own store.
    h->appSettings = new QSettings(QDir(dir).filePath(QStringLiteral("core-settings.ini")), QSettings::IniFormat, app);
    h->sessionSettings = new QSettings(QDir(dir).filePath(QStringLiteral("core-session.ini")), QSettings::IniFormat, app);
    h->core = std::make_unique<OrielCore>(serviceCoreOptions(dir, parts, h->appSettings, h->sessionSettings));
    h->tracker = new LastPlayedTracker(h->core->player(), dir, h->core->isWriter(), h->core.get());
    g_host = h;
    // Restores the signed-in state from the token store; no network use beyond validating the token and loading the
    // library, and no playback.
    h->core->session()->restore();
    return 0;
}

#ifdef Q_OS_ANDROID
int startCore(const QString &dataDir)
{
    CoreParts p;
    p.output = createMedia3AudioOutput(QCoreApplication::instance());
    p.tokenStore = createAndroidTokenStore(QCoreApplication::instance());
    p.mediaSession = createAndroidMediaSession(QCoreApplication::instance());
    return startCoreWith(dataDir, p);
}
#else
int startCore(const QString &) { return 1; }   // Android only; desktop code uses startCoreWith
#endif

OrielCore *core() { return g_host ? g_host->core.get() : nullptr; }
LastPlayedTracker *lastPlayedTracker() { return g_host ? g_host->tracker : nullptr; }

LastPlayedInfo lastPlayed()
{
    if (g_host && g_host->tracker && g_host->tracker->current().isValid()) return g_host->tracker->current();
    return LastPlayedTracker::load(g_host ? g_host->core->dataDir() : defaultDataDir());
}

bool loadBook(const QString &bookId, bool thenPlay)
{
    if (!g_host || bookId.isEmpty()) return false;
    PlayerController *p = g_host->core->player();
    if (thenPlay) {
        // One shot: play when this book has loaded (a failed load simply never fires).
        auto *ctx = new QObject(p);
        QObject::connect(p, &PlayerController::hasBookChanged, ctx, [p, ctx, bookId] {
            if (!p->hasBook() || p->bookId() != bookId) return;
            ctx->deleteLater();
            p->play();
        });
        QObject::connect(p, &PlayerController::errorChanged, ctx, [p, ctx] { if (!p->error().isEmpty()) ctx->deleteLater(); });
    }
    p->loadBook(bookId);
    return true;
}

bool loadLastPlayed()
{
    const LastPlayedInfo l = lastPlayed();
    return l.isValid() && loadBook(l.bookId, false);   // parks at the saved position; play() is the caller's decision
}

void stopCore()
{
    if (!g_host) return;
    Host *h = g_host;
    g_host = nullptr;
    if (h->tracker) h->tracker->flush();
    h->core->shutdown();
    h->core.reset();
    delete h;
}

#ifdef Q_OS_ANDROID
static void notifyJava(bool ok, const QString &msg)
{
    QJniObject::callStaticMethod<void>("org/oriel/core/CoreHost", "onNativeReady", "(ZLjava/lang/String;)V",
                                       jboolean(ok), QJniObject::fromString(msg).object<jstring>());
    QJniEnvironment env;
    env.checkAndClearExceptions();
}

int runServiceMain(int argc, char **argv, const std::function<void(QCoreApplication &)> &onStarted)
{
    QElapsedTimer boot;
    boot.start();
    QCoreApplication app(argc, argv);   // plain core application: no QGuiApplication, no QtQuick
    QCoreApplication::setApplicationName(QStringLiteral("oriel"));
    const int rc = startCore(QString());
    logi(QStringLiteral("startCore rc=%1 after %2 ms (pid %3)").arg(rc).arg(boot.elapsed()).arg(QCoreApplication::applicationPid()));
    if (rc != 0) {
        notifyJava(false, QStringLiteral("startCore failed with code %1").arg(rc));
        return rc;
    }
    if (onStarted) onStarted(app);
    // Ready means: constructed and the event loop is running.
    QTimer::singleShot(0, &app, [&boot] {
        logi(QStringLiteral("core ready, %1 ms since main()").arg(boot.elapsed()));
        notifyJava(true, QString());
    });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [] { stopCore(); });
    return app.exec();
}
#endif

} // namespace abp::android
