// SPDX-License-Identifier: MIT
#include "core_host.h"
#include "auto_bridge.h"
#include "api/request_gate.h"
#include "app_info.h"
#include "download_notifier.h"
#include "audio/audiooutput.h"
#include "audio/platform/mediasession.h"
#include "remote/core_server.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <memory>
#ifdef Q_OS_ANDROID
#include "api/platform/android/token_store_android.h"
#include "cast/android/android_cast_discovery.h"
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

#ifdef Q_OS_ANDROID
namespace {
QtMessageHandler g_prevHandler = nullptr;
void persistentHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &rawMsg)
{
    const QString msg = abp::redactLogText(rawMsg);      // before any sink, whatever the handler order
    if (g_prevHandler) g_prevHandler(type, ctx, msg);   // logcat as before
    static thread_local bool inHandler = false;           // JNI itself may log
    if (inHandler || type == QtDebugMsg) return;
    // Qt prints these for every locale-aware sort on Android; they say nothing and flooded the persistent log.
    if (msg.contains(QLatin1String("posix collation implementation")) || msg.contains(QLatin1String("Numeric mode unsupported"))) return;
    inHandler = true;
    const int level = type == QtInfoMsg ? 1 : type == QtWarningMsg ? 2 : type == QtCriticalMsg ? 3 : 4;
    QJniObject::callStaticMethod<void>("org/oriel/OrielLog", "fromNative", "(ILjava/lang/String;)V", jint(level),
                                       QJniObject::fromString(msg.left(2000)).object<jstring>());
    QJniEnvironment env;
    env.checkAndClearExceptions();
    inHandler = false;
}
} // namespace

void installPersistentLog()
{
    const QJniObject ctx(QNativeInterface::QAndroidApplication::context());
    if (!ctx.isValid() || g_prevHandler) return;
    QJniObject::callStaticMethod<void>("org/oriel/OrielLog", "init", "(Landroid/content/Context;)V", ctx.object());
    g_prevHandler = qInstallMessageHandler(persistentHandler);
    abp::installRedactingLogHandler();   // chained in front: the Cloudflare Access secret never reaches the log file
    qInfo().noquote() << "persistent log attached:" << AppInfo::logHeader();
}
#else
void installPersistentLog() {}
#endif

CoreOptions serviceCoreOptions(const QString &dataDir, const CoreParts &parts, QSettings *appSettings, QSettings *sessionSettings)
{
    CoreOptions o;
    o.output = parts.output;
    o.tokenStore = parts.tokenStore;
    o.mediaSessionImpl = parts.mediaSession;
    o.cast = parts.cast;
    o.castDiscovery = parts.castDiscovery;
    o.mediaSession = parts.mediaSession != nullptr;
    o.settings = appSettings;
    o.sessionSettings = sessionSettings;
    o.dataDir = dataDir;
    o.downloadsDir = QDir(dataDir).filePath(QStringLiteral("downloads"));
    o.coversDir = QDir(dataDir).filePath(QStringLiteral("covers"));
    o.writerMode = CoreOptions::WriterMode::Enforce;
    o.browseSnapshot = true;
    o.persistCatalog = true;
    o.player.headsetMode = QStringLiteral("skip");   // headset / car next and previous skip by seconds until the settings say otherwise (design 4.7)
    o.minFreeBytes = 500LL * 1024 * 1024;   // a phone keeps 500 MB free (design 6); a book that would eat into it fails with a clear message
    o.idleDisconnectMs = 10 * 60 * 1000;   // the realtime socket closes after 10 min with no playback and no visible UI (battery); a car, the UI or the network brings it back
    o.uiVisible = false;                    // the service starts with no UI; CoreServer reports the UI's visibility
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

QString coreSocketPath() { return QDir(defaultDataDir()).filePath(QStringLiteral("core.sock")); }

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
    QObject::connect(h->core.get(), &OrielCore::accountChanged, h->tracker, [t = h->tracker] { t->reload(); });
    g_host = h;
    // Restores the signed-in state from the token store; no network use beyond validating the token and loading the
    // library, and no playback.
    h->core->session()->restore();
    return 0;
}

#if defined(Q_OS_ANDROID) && defined(ABP_DEV_TOKEN)
// DEBUG BUILDS ONLY (cmake -DABP_DEV_TOKEN=ON; never in a release build): lets a test sign in without typing a password. When
// <dataDir>/dev-seed.json {"server","user","token"} exists (pushed with `adb shell run-as ... `), the token goes into the real
// Keystore-backed store under the account Session uses, server and user go to core-session.ini, and the file is deleted.
void seedDevToken(ITokenStore *store, const QString &dir)
{
    const QString path = QDir(dir).filePath(QStringLiteral("dev-seed.json"));
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QFile::remove(path);
    const QString server = o.value("server").toString(), user = o.value("user").toString(), token = o.value("token").toString();
    const QString refresh = o.value("refresh").toString();   // optional: that account's refresh token (a token-rotation test without typing a password)
    if (server.isEmpty() || user.isEmpty() || token.isEmpty()) { logi(QStringLiteral("dev seed: incomplete, ignored")); return; }
    QSettings ss(QDir(dir).filePath(QStringLiteral("core-session.ini")), QSettings::IniFormat);
    ss.setValue("server/url", server);
    ss.setValue("server/username", user);
    ss.sync();
    store->write(user + QLatin1Char('@') + server, token, [](const QString &err) {
        logi(err.isEmpty() ? QStringLiteral("dev seed: token stored") : QStringLiteral("dev seed: store failed"));
    });
    if (!refresh.isEmpty())
        store->write(user + QLatin1Char('@') + server + QStringLiteral("#refresh"), refresh, [](const QString &err) {
            logi(err.isEmpty() ? QStringLiteral("dev seed: refresh token stored") : QStringLiteral("dev seed: refresh store failed"));
        });
}
#endif

#ifdef Q_OS_ANDROID
int startCore(const QString &dataDir)
{
    CoreParts p;
    p.output = createMedia3AudioOutput(QCoreApplication::instance());
    p.tokenStore = createAndroidTokenStore(QCoreApplication::instance());
#ifdef ABP_DEV_TOKEN
    seedDevToken(p.tokenStore, dataDir.isEmpty() ? defaultDataDir() : dataDir);
#endif
    p.mediaSession = createAndroidMediaSession(QCoreApplication::instance());
    p.cast = true;
    p.castDiscovery = new cast::AndroidCastDiscovery(QCoreApplication::instance());   // NsdManager, no Google Play services
    const int rc = startCoreWith(dataDir, p);
    if (rc == 0) { installDownloadNotifier(core()); registerAutoBridge(); }   // org.oriel.auto.CoreBridge natives (search, load book) for the car browse side
    return rc;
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
    static QPointer<QObject> oneShot;   // the newest request wins, a plain load included
    if (oneShot) oneShot->deleteLater();
    oneShot = nullptr;
    PlayerController *p = g_host->core->player();
    // The same book is already loaded (a car or the Assistant asks for what was just stopped or parked): loading it again
    // emits no hasBookChanged, so the one-shot below would never fire. Play it where it stands.
    if (p->hasBook() && p->bookId() == bookId) {
        if (thenPlay) g_host->core->playWithContinuity();   // where you stopped reading, when that is newer (docs/sync.md)
        return true;
    }
    // R3P-9: a request that arrives before the session is restored (gateway mode first waits for its own session) would hit an
    // empty server address and fail in milliseconds. Hold it until the session has settled, then run it as if it had just come.
    if (!g_host->core->session()->ready()) {
        static QPointer<QObject> waiting;
        if (waiting) waiting->deleteLater();   // the newest request wins
        Session *s = g_host->core->session();
        auto *ctx = new QObject(s);
        waiting = ctx;
        QObject::connect(s, &Session::changed, ctx, [s, ctx, bookId, thenPlay] {
            if (!s->ready()) return;
            ctx->deleteLater();
            if (s->loggedIn()) QTimer::singleShot(0, s, [bookId, thenPlay] { loadBook(bookId, thenPlay); });
        });
        QTimer::singleShot(60000, ctx, [ctx] { ctx->deleteLater(); });
        return true;
    }
    if (thenPlay) {
        // One shot: play when this book has loaded (a failed load simply never fires). A newer request replaces an older one
        // and it expires after 60 s, so a superseded request cannot start playback when the book is loaded later for another reason.
        auto *ctx = new QObject(p);
        oneShot = ctx;
        OrielCore *core = g_host->core.get();
        QObject::connect(p, &PlayerController::hasBookChanged, ctx, [p, ctx, bookId, core] {
            if (!p->hasBook() || p->bookId() != bookId) return;
            ctx->deleteLater();
            // hasBookChanged is emitted inside onSessionStarted, before the first file reaches the output: playing from in here
            // sent "play, setSource, play" (the Android bridge answered "nothing to play" to the first). Let the load finish
            // first, as CoreServer::playWhenLoaded does (R3P-1).
            QTimer::singleShot(0, p, [p, bookId, core] { if (p->hasBook() && p->bookId() == bookId) core->playWithContinuity(); });
        });
        QObject::connect(p, &PlayerController::errorChanged, ctx, [p, ctx] { if (!p->error().isEmpty()) ctx->deleteLater(); });
        QTimer::singleShot(60000, ctx, [ctx] { ctx->deleteLater(); });
    }
    p->loadBook(bookId);
    return true;
}

bool loadLastPlayed()
{
    const LastPlayedInfo l = lastPlayed();
    return l.isValid() && loadBook(l.bookId, false);   // parks at the saved position; play() is the caller's decision
}

void parkLastPlayedAfterStart()
{
    OrielCore *c = core();
    if (!c) return;
    auto *ctx = new QObject(c);
    auto done = std::make_shared<bool>(false);
    auto tryPark = [ctx, done] {
        OrielCore *c = core();
        if (*done || !c || !c->session()->loggedIn()) return;
        // The library load goes first: the park opens a server session (POST /play), and the first screen needs the books more
        // than the notification needs a parked book. Wait while it runs; a failed load does not hold the park back (offline,
        // the cached library and the downloads are what the parked book is for), its retries run on their own.
        if (c->catalog()->loading()) return;
        *done = true;   // once per start, as before
        ctx->deleteLater();
        PlayerController *p = c->player();
        if (!p->hasBook() && p->bookId().isEmpty() && !p->loading() && loadLastPlayed())   // the user or the car may have chosen meanwhile
            logi(QStringLiteral("parked the last played book after start"));
    };
    // Queued: OrielCore's own Session::changed handler (it starts the library load) has run by then, whatever the connection order.
    QObject::connect(c->session(), &Session::changed, ctx, tryPark, Qt::QueuedConnection);
    QObject::connect(c->catalog(), &LibraryCatalog::loadingChanged, ctx, tryPark, Qt::QueuedConnection);
    QTimer::singleShot(0, ctx, tryPark);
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

#if defined(Q_OS_ANDROID) && defined(ABP_DEV_TOKEN)
// DEBUG BUILDS ONLY: a command file for on-device tests when the phone screen is locked. The core polls <dataDir>/dev-cmd.txt once
// a second (one command per file, deleted when read) and answers in logcat, tag ORIELDEV. Commands:
//   status | books <maxMinutes> | play <bookId> | pause | resume | seek <sec> | rate <x> | sleep <min> | sleepch | cancelsleep
//   | next | prev | stop | dl <id> | dlebook <itemId> | dlpause | dlresume | dlcancel <id> | dlremove <id> | dlwifi on|off
//   | dlmetered on|off|real | dlstatus | catchup | exit
void installDevCommands(QCoreApplication &app)
{
    auto L = [](const QString &s) { __android_log_print(ANDROID_LOG_INFO, "ORIELDEV", "%s", qPrintable(s)); };
    auto *poll = new QTimer(&app);
    QObject::connect(poll, &QTimer::timeout, &app, [L] {
        QFile f(QDir(defaultDataDir()).filePath(QStringLiteral("dev-cmd.txt")));
        if (!f.exists() || !f.open(QIODevice::ReadOnly)) return;
        const QStringList a = QString::fromUtf8(f.readAll()).trimmed().split(' ');
        f.close();
        f.remove();
        OrielCore *c = core();
        if (!c) return;
        PlayerController *p = c->player();
        const QString cmd = a.value(0), arg = a.value(1);
        if (cmd == "status") {
            L(QString("status pos=%1 dur=%2 playing=%3 buffering=%4 hasBook=%5 book=%6 chapter=%7/%8 rate=%9 sleep=%10 loggedIn=%11 books=%12 serverPos=%13 err=%14")
                  .arg(p->positionSec(), 0, 'f', 1).arg(p->durationSec(), 0, 'f', 0).arg(p->playing()).arg(p->buffering()).arg(p->hasBook())
                  .arg(p->bookId()).arg(p->chapterIndex() + 1).arg(p->chapterCount()).arg(p->rate()).arg(p->sleepRemainingSec())
                  .arg(c->session()->loggedIn()).arg(c->library()->totalCount()).arg(p->serverPositionSec(), 0, 'f', 1).arg(p->error()));
        } else if (cmd == "catchup") {   // the pull a foreground / network-regained does (docs/sync.md); `status` shows serverPos
            c->catchUp("dev"); L("catchup");
        } else if (cmd == "books") {
            LibraryModel *m = c->library();
            const double maxSec = arg.toDouble() * 60;
            int n = 0;
            for (int i = 0; i < m->rowCount() && n < 15; ++i) {
                const QModelIndex ix = m->index(i, 0);
                const double d = m->data(ix, LibraryModel::DurationSecRole).toDouble();
                if (d <= 0 || d > maxSec || !m->data(ix, LibraryModel::HasAudioRole).toBool()) continue;
                ++n;
                L(QString("book %1 | %2 | %3 min | progress %4").arg(m->data(ix, LibraryModel::BookIdRole).toString(),
                      m->data(ix, LibraryModel::TitleRole).toString()).arg(d / 60, 0, 'f', 1).arg(m->data(ix, LibraryModel::ProgressRole).toDouble(), 0, 'f', 3));
            }
        } else if (cmd == "play") { loadBook(arg, true); L("play " + arg);
        } else if (cmd == "pause") { p->pause();
        } else if (cmd == "resume") { if (!p->atEnd()) p->play();
        } else if (cmd == "seek") { p->seek(arg.toDouble());
        } else if (cmd == "rate") { p->setRate(arg.toDouble());
        } else if (cmd == "sleep") { p->startSleep(arg.toInt());
        } else if (cmd == "sleepch") { p->startSleepEndOfChapter();
        } else if (cmd == "cancelsleep") { p->cancelSleep();
        } else if (cmd == "next") { p->nextChapter();
        } else if (cmd == "prev") { p->prevChapter();
        } else if (cmd == "stop") { p->stop();
        } else if (cmd == "offline") {
            // Simulates a network that is gone for the core's own API calls: every Qt request goes to a dead proxy (Media3's
            // stream is a different HTTP stack and keeps playing from its buffer, as it would on a short drop).
            QNetworkProxy::setApplicationProxy(arg == "on" ? QNetworkProxy(QNetworkProxy::HttpProxy, "127.0.0.1", 9) : QNetworkProxy(QNetworkProxy::DefaultProxy));
            L("offline " + arg);
        } else if (cmd == "dl") { c->downloads()->download(arg); L("dl " + arg);
        } else if (cmd == "dlebook") { c->downloads()->download(c->downloads()->ebookKey(arg)); L("dlebook " + arg);
        } else if (cmd == "dlpause") { c->downloads()->pauseAll(); L("dlpause");
        } else if (cmd == "dlresume") { for (const QString &id : c->downloadManager()->bookIds()) c->downloads()->resume(id); L("dlresume");
        } else if (cmd == "dlcancel") { c->downloads()->cancel(arg); L("dlcancel " + arg);
        } else if (cmd == "dlremove") { c->downloads()->remove(arg); L("dlremove " + arg);
        } else if (cmd == "dlwifi") { c->downloads()->setWifiOnly(arg == "on"); L("dlwifi " + arg);
        } else if (cmd == "dlmetered") {
            // "on"/"off" swaps in a fake monitor (the real one cannot be made metered without changing the phone's settings);
            // "real" puts the platform monitor back and logs what it reads.
            static QPointer<INetworkMonitor> real;
            static UnmeteredNetworkMonitor *fake = nullptr;
            DownloadsController *d = c->downloads();
            if (!real) real = d->networkMonitor();
            if (arg == "real") { d->setNetworkMonitor(real); L(QString("dlmetered real: metered=%1").arg(real ? real->metered() : -1)); }
            else {
                if (!fake) fake = new UnmeteredNetworkMonitor(c);
                fake->setMetered(arg == "on");
                d->setNetworkMonitor(fake);
                L("dlmetered fake " + arg);
            }
        } else if (cmd == "dlstatus" || cmd == "dllist") {
            DownloadsController *d = c->downloads();
            L(QString("downloads count=%1 active=%2 total=%3 free=%4 device=%5 wifiOnly=%6 waiting=%7 realMetered=%8 held=%9")
                  .arg(d->count()).arg(d->activeCount()).arg(d->totalBytes(), 0, 'f', 0).arg(d->freeBytes(), 0, 'f', 0).arg(d->deviceBytes(), 0, 'f', 0)
                  .arg(d->wifiOnly()).arg(d->waitingForWifi()).arg(d->networkMonitor() ? d->networkMonitor()->metered() : -1).arg(c->downloadManager()->held()));
            for (const QString &id : c->downloadManager()->bookIds()) {
                const DownloadInfo i = c->downloadManager()->info(id);
                L(QString("  dl %1 | %2 | state=%3 %4/%5 (%6) err=%7 chapters=%8").arg(id, i.title).arg(int(i.state)).arg(i.bytesDone).arg(i.bytesTotal)
                      .arg(i.progress, 0, 'f', 3).arg(i.error).arg(c->downloadManager()->chapters(id).size()));
            }
        } else if (cmd == "pendplay") {
            // R3P-9, as the service sees it when it starts before the core: the Java side is "not ready" (markGone), a Play (or a Play
            // then a Pause: arg "cancel") arrives and is remembered, then the core announces itself again (markReady) and the media
            // session starts listening (replayPendingPlay). A kept Play must then play the parked book; a cancelled one must not.
            const char *nb = "org/oriel/NativeBridge";
            QJniObject::callStaticMethod<void>(nb, "markGone", "()V");
            QJniObject::callStaticMethod<void>(nb, "command", "(ID)V", jint(0), jdouble(0));
            if (arg == "cancel") QJniObject::callStaticMethod<void>(nb, "command", "(ID)V", jint(1), jdouble(0));
            QJniObject::callStaticMethod<void>(nb, "markReady", "()V");
            QJniObject::callStaticMethod<void>(nb, "replayPendingPlay", "()V");
            QJniEnvironment env;
            env.checkAndClearExceptions();
            L("pendplay " + arg);
        } else if (cmd == "pkgverify") {
            // R3S-15: what AccessPolicy's package check says about <package> on this device (system app or known signing cert).
            const QJniObject ctx(QNativeInterface::QAndroidApplication::context());
            const jboolean ok = QJniObject::callStaticMethod<jboolean>("org/oriel/PackageVerifier", "isVerifiedAllowed",
                "(Landroid/content/Context;Ljava/lang/String;)Z", ctx.object(), QJniObject::fromString(arg).object<jstring>());
            QJniEnvironment env;
            env.checkAndClearExceptions();
            L(QString("pkgverify %1 = %2").arg(arg, ok ? "allowed" : "refused"));
        } else if (cmd == "exit") { QCoreApplication::quit();
        } else { L("unknown command " + a.join(' ')); }
    });
    poll->start(1000);
}
#endif

int runServiceMain(int argc, char **argv, const std::function<void(QCoreApplication &)> &onStarted)
{
    QElapsedTimer boot;
    boot.start();
    QCoreApplication app(argc, argv);   // plain core application: no QGuiApplication, no QtQuick
    installPersistentLog();
    QCoreApplication::setApplicationName(QStringLiteral("oriel"));
    const int rc = startCore(QString());
    logi(QStringLiteral("startCore rc=%1 after %2 ms (pid %3)").arg(rc).arg(boot.elapsed()).arg(QCoreApplication::applicationPid()));
    if (rc != 0) {
        notifyJava(false, QStringLiteral("startCore failed with code %1").arg(rc));
        return rc;
    }
    if (onStarted) onStarted(app);
#ifdef ABP_DEV_TOKEN
    installDevCommands(app);
#endif
    // Ready means: constructed and the event loop is running.
    QTimer::singleShot(0, &app, [&boot] {
        logi(QStringLiteral("core ready, %1 ms since main()").arg(boot.elapsed()));
        notifyJava(true, QString());
    });
    // After a core restart (the system killed the process, a reboot) park the last book once the session is back, so the media
    // session, the notification and a media button "play" have something to act on. Never plays by itself; waits for the library.
    parkLastPlayedAfterStart();
    // The IPC server for the UI process. The core is the single writer; the UI is a client that may come and go.
    abp::remote::CoreServer server(core());
    if (!server.listen(coreSocketPath())) {
        logi(QStringLiteral("core socket: cannot listen on %1: %2").arg(coreSocketPath(), server.errorString()));
    } else {
        logi(QStringLiteral("core socket listening on %1").arg(server.serverName()));
        // A visible UI gets 4 Hz position from the Media3 side too (1 s otherwise); the vote is the server's aggregate of its clients.
        QObject::connect(&server, &abp::remote::CoreServer::visibilityChanged, &app, [](bool v) {
            setUiClientVisible(v);
            logi(QStringLiteral("ui visible: %1").arg(v));
            if (core()) core()->noteForeground(v);   // a visible UI: socket on, one catch-up pull
        });
        QObject::connect(&server, &abp::remote::CoreServer::clientConnected, &app, [&server] { logi(QStringLiteral("ui client connected (%1)").arg(server.clientCount())); });
        QObject::connect(&server, &abp::remote::CoreServer::clientDisconnected, &app, [&server] { logi(QStringLiteral("ui client gone (%1)").arg(server.clientCount())); });
    }
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [] { stopCore(); });
    const int exitCode = app.exec();
    server.close();
    return exitCode;
}
#endif

} // namespace abp::android
