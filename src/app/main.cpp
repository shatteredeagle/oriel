// SPDX-License-Identifier: MIT
// Wiring only: builds the objects through abp::AppContext, exposes them to QML, loads the UI.
// Everything with logic lives in src/api, src/audio, src/downloads and qml/.
#include <cstdio>
#include <cstdlib>
#include <memory>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QLocalSocket>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#ifdef Q_OS_LINUX
#include <unistd.h>
#endif
#include <QWindow>
#include <QtQml>

#include "app_context.h"
#include "app_info.h"
#include "gated_nam_factory.h"
#include "single_instance.h"
#include "platform_services.h"
#include "update_checker.h"
#include "remote/core_process.h"
#include "remote/remote_app_context.h"
#include "reader/reader_image_provider.h"
#include "invite_intake.h"
#ifdef Q_OS_ANDROID
#include "android/core_host.h"
#include <QJniObject>
#include <QCoreApplication>
#endif

namespace {

// Portable mode (Windows zip): an "oriel.portable" file beside the exe, or "portable" in
// the exe name, keeps settings and caches in "oriel-data" next to it. Returns "" if off.
// The directory is also exported as ABP_DATA_DIR so the lane libraries can place caches there.
QString portableDir()
{
    const QDir exeDir(QCoreApplication::applicationDirPath());
    const QString exe = QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
    if (!exeDir.exists("oriel.portable") && !exe.contains("portable", Qt::CaseInsensitive))
        return {};
    return exeDir.filePath("oriel-data");
}

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
// The first instance did not answer the raise request. Ask whether to start another one anyway: a desktop dialog when the
// system has one (kdialog, zenity, osascript), else the terminal when there is one. False: do not start.
bool askStartAnyway()
{
    const QString text = QObject::tr("Oriel seems to be running already but did not answer. Start another window anyway? "
                                     "Two windows can both upload your listening position.");
    const auto run = [](const QString &prog, const QStringList &args, bool *found) {
        QProcess p;
        p.start(prog, args);
        if (!p.waitForStarted(1500)) { *found = false; return false; }
        *found = true;
        p.waitForFinished(-1);
        return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    };
    bool found = false;
#if defined(Q_OS_MACOS)
    const QString script = QStringLiteral("display dialog \"%1\" buttons {\"Cancel\", \"Start anyway\"} default button \"Cancel\"").arg(text);
    return run(QStringLiteral("osascript"), {QStringLiteral("-e"), script}, &found) && found;
#elif defined(Q_OS_LINUX)
    const bool r = run(QStringLiteral("kdialog"), {QStringLiteral("--yesno"), text, QStringLiteral("--title"), QStringLiteral("Oriel")}, &found);
    if (found) return r;
    const bool z = run(QStringLiteral("zenity"), {QStringLiteral("--question"), QStringLiteral("--title=Oriel"), QStringLiteral("--text=") + text}, &found);
    if (found) return z;
    if (isatty(0) && isatty(2)) {
        std::fprintf(stderr, "%s [y/N] ", qPrintable(text));
        char buf[8] = {};
        return std::fgets(buf, sizeof buf, stdin) && (buf[0] == 'y' || buf[0] == 'Y');
    }
    return false;
#else
    Q_UNUSED(run); Q_UNUSED(found); Q_UNUSED(text);
    return false;
#endif
}
#endif

#ifdef ABP_DEV_TOKEN
struct DevTokenStore : abp::ITokenStore {
    QString token;
    void read(const QString &, std::function<void(const QString &, const QString &)> cb) override { cb(token, {}); }
    void write(const QString &, const QString &, std::function<void(const QString &)> cb) override { cb({}); }
    void remove(const QString &, std::function<void(const QString &)> cb) override { cb({}); }
};

// Development driver (ABP_DEV_PLAY=<bookId>): once signed in, plays the book for ABP_DEV_PLAY_SECS seconds
// (default 8), optionally seeking to ABP_DEV_SEEK first, logs the player state once a second, then stops
// (final sync and close) and quits. Used to check the real client against a real server.
// ABP_DEV_SHOT=<dir>: grabs the window to <dir>/library.png after ABP_DEV_SHOT_LIBRARY_S seconds (default 8)
// and <dir>/nowplaying.png after ABP_DEV_SHOT_PLAYING_S (default 13), opening the Now Playing page first.
void devScreenshots(QGuiApplication &app)
{
    const QString dir = qEnvironmentVariable("ABP_DEV_SHOT");
    if (dir.isEmpty()) return;
    QDir().mkpath(dir);
    auto grab = [dir, &app](const QString &name, const QString &page) {
        for (QWindow *w : app.topLevelWindows()) {
            auto *qw = qobject_cast<QQuickWindow *>(w);
            if (!qw || !qw->isVisible()) continue;
            if (!page.isEmpty()) QMetaObject::invokeMethod(qw, "navigate", Q_ARG(QVariant, page));
            QTimer::singleShot(1500, qw, [qw, dir, name] {
                const QImage img = qw->grabWindow();
                std::fprintf(stderr, "DEV shot %s %dx%d ok=%d\n", qPrintable(name), img.width(), img.height(),
                             int(img.save(QDir(dir).filePath(name))));
            });
            return;
        }
        std::fprintf(stderr, "DEV shot %s: no window\n", qPrintable(name));
    };
    QTimer::singleShot(qEnvironmentVariable("ABP_DEV_SHOT_LIBRARY_S", "8").toInt() * 1000, &app, [grab] { grab("library.png", {}); });
    QTimer::singleShot(qEnvironmentVariable("ABP_DEV_SHOT_PLAYING_S", "13").toInt() * 1000, &app, [grab] { grab("nowplaying.png", "nowplaying"); });
    // ABP_DEV_SHOT_PAGES=authors,series,downloads,settings: one more shot each, 3 s apart, after the two above
    int at = qEnvironmentVariable("ABP_DEV_SHOT_PLAYING_S", "13").toInt() + 3;
    for (const QString &page : qEnvironmentVariable("ABP_DEV_SHOT_PAGES").split(',', Qt::SkipEmptyParts)) {
        QTimer::singleShot(at * 1000, &app, [grab, page] { grab(page + ".png", page); });
        at += 3;
    }
}

void devAutoplay(abp::AppContext &ctx, QGuiApplication &app)
{
    const QString book = qEnvironmentVariable("ABP_DEV_PLAY");
    if (book.isEmpty()) return;
    const int secs = qEnvironmentVariable("ABP_DEV_PLAY_SECS", "8").toInt();
    const double seek = qEnvironmentVariable("ABP_DEV_SEEK", "-1").toDouble();
    auto *p = ctx.player();
    QObject::connect(ctx.client(), &abp::AbsClient::sessionSynced, &app, [] { std::fprintf(stderr, "DEV server acknowledged a sync\n"); });
    QObject::connect(ctx.client(), &abp::AbsClient::sessionClosed, &app, [] { std::fprintf(stderr, "DEV server acknowledged the close\n"); });
    QObject::connect(ctx.client(), &abp::AbsClient::requestFailed, &app, [](const QString &op, const QString &e, bool) {
        std::fprintf(stderr, "DEV request failed: %s: %s\n", qPrintable(op), qPrintable(e.left(120)));
    });
    auto started = std::make_shared<bool>(false);
    QObject::connect(ctx.session(), &abp::Session::changed, &app, [&ctx, book, started, secs, seek, &app] {
        auto *p = ctx.player();
        if (!ctx.session()->loggedIn() || *started) return;
        *started = true;
        std::fprintf(stderr, "DEV signed in as %s, %d books\n", qPrintable(ctx.session()->username()), ctx.library()->totalCount());
        p->loadBook(book);
        auto *t = new QTimer(&app);
        auto n = std::make_shared<int>(0);
        QObject::connect(t, &QTimer::timeout, &app, [&ctx, t, n, secs, seek, &app] {
            auto *p = ctx.player();
            ++*n;
            std::fprintf(stderr, "DEV t=%d rate=%.2f vol=%.2f hasBook=%d playing=%d buffering=%d pos=%.1f chapter=%d/%d \"%s\" err=%s\n", *n, p->rate(), p->volume(), p->hasBook(),
                  p->playing(), p->buffering(), p->positionSec(), p->chapterIndex() + 1, p->chapterCount(),
                  qPrintable(p->chapterTitle()), qPrintable(p->error()));
            if (!qEnvironmentVariableIsEmpty("ABP_DEV_BOOKMARK") && p->bookmarks()) {   // add, rename, remove one bookmark
                auto *bm = p->bookmarks();
                if (*n == 4) p->addBookmark();
                if (*n == 6 && bm->rowCount()) p->renameBookmark(0, QStringLiteral("abp dev test"));
                if (*n == 8) std::fprintf(stderr, "DEV bookmarks=%d first=\"%s\"\n", int(bm->rowCount()),
                                          qPrintable(bm->rowCount() ? bm->index(0, 0).data().toString() : QString()));
                if (*n == 9 && bm->rowCount()) p->removeBookmark(0);
                if (*n == 11) std::fprintf(stderr, "DEV bookmarks after remove=%d\n", int(bm->rowCount()));
            }
            if (*n == 12 && !qEnvironmentVariableIsEmpty("ABP_DEV_RATE")) p->setRate(qEnvironmentVariable("ABP_DEV_RATE").toDouble());
            if (*n == 12 && !qEnvironmentVariableIsEmpty("ABP_DEV_VOLUME")) p->setVolume(qEnvironmentVariable("ABP_DEV_VOLUME").toDouble());
            if (*n == 3 && seek >= 0 && p->hasBook()) { std::fprintf(stderr, "DEV seek to %.1f\n", seek); p->seek(seek); }
            if (*n >= secs) {
                t->stop();
                std::fprintf(stderr, "DEV stop\n");
                p->stop();
                QTimer::singleShot(1500, &app, [] { QCoreApplication::quit(); });   // let the close request finish
            }
        });
        t->start(1000);
    });
    Q_UNUSED(p);
}
#endif

#ifdef Q_OS_ANDROID
// UI process only: start (and bind) org.oriel.core.CoreService through Java. The notification permission is asked later (NotificationAsk.qml).
void startCoreServiceAndAskPermissions()
{
    QJniObject ctx(QNativeInterface::QAndroidApplication::context());
    if (!ctx.isValid()) { qWarning("android: no context, cannot start the core service"); return; }
    QJniObject::callStaticMethod<void>("org/oriel/UiLauncher", "start", "(Landroid/content/Context;)V", ctx.object());
}
#endif

#ifndef Q_OS_IOS   // iOS has no child processes (QProcess) and no second process: the core runs in the UI process (docs/ios/PLAN.md 2)
// `oriel --remote`: the same UI against a core in another process (docs/mobile/ipc-protocol.md). A core is started as a
// child (`oriel --core`) when none answers on the socket; `ABP_REMOTE_SOCKET` picks the socket name.
int runRemoteUi(QGuiApplication &app)
{
#ifdef Q_OS_ANDROID
    // Android: the core lives in the playback service's process (":core"), never here. The UI process starts and binds
    // that service (it keeps the core's process priority up while the UI is alive), and
    // connects to the core's socket in the app-private files dir.
    const QString sock = abp::android::coreSocketPath();
    abp::android::installPersistentLog();
    startCoreServiceAndAskPermissions();
    std::unique_ptr<QProcess> child;
    if (false) {
#else
    const QString sock = abp::remote::socketNameFromEnv();
    std::unique_ptr<QProcess> child;
    {
#endif
        QLocalSocket probe;
        probe.connectToServer(sock);
        if (!probe.waitForConnected(300)) {
            child = std::make_unique<QProcess>();
            child->setProcessChannelMode(QProcess::ForwardedChannels);
            child->start(QCoreApplication::applicationFilePath(), {QStringLiteral("--core")});
            if (!child->waitForStarted(3000)) qWarning("remote: cannot start the core process");
        }
    }
    abp::remote::CoreClient::Options co;
    co.socketName = sock;
    abp::remote::RemoteAppContext ctx(co);
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &ctx, [&ctx](Qt::ApplicationState st) {
        ctx.client()->setVisible(st != Qt::ApplicationHidden && st != Qt::ApplicationSuspended);
    });
    abp::PlatformServices platform;
    abp::AppInfo appInfo;
    abp::UpdateChecker updates;        // Settings, Updates: UI process in both modes (the installer intent needs the Activity)
    abp::InviteIntake invites;         // invite links (App Link, oriel://invite) and the paste field; UI process in both modes
    invites.install();
    abp::GatedNamFactory namFactory;   // outlives the engine; covers carry the Access token
    QQmlApplicationEngine engine;
    engine.setNetworkAccessManagerFactory(&namFactory);
    ctx.publish(engine.rootContext());
    engine.rootContext()->setContextProperty(QStringLiteral("platform"), &platform);
    engine.rootContext()->setContextProperty(QStringLiteral("appInfo"), &appInfo);
    engine.rootContext()->setContextProperty(QStringLiteral("updates"), &updates);
    engine.rootContext()->setContextProperty(QStringLiteral("invites"), &invites);
    engine.addImageProvider(QStringLiteral("reader"), new abp::ReaderImageProvider(ctx.reader()));
    qmlRegisterSingletonInstance("Abp", 1, 0, "Session", ctx.client()->session());
    qmlRegisterSingletonInstance("Abp", 1, 0, "Library", ctx.client()->library());
    qmlRegisterSingletonInstance("Abp", 1, 0, "Player", ctx.client()->player());
#ifdef Q_OS_ANDROID
    // A core that stops answering (frozen process, blocked event loop): start/bind its service again, the client reconnects by itself.
    QObject::connect(ctx.client(), &abp::remote::CoreClient::coreUnresponsive, &app, [] { startCoreServiceAndAskPermissions(); });
#endif
    ctx.start();
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
#ifdef ABP_HAVE_QML
    engine.rootContext()->setContextProperty(QStringLiteral("oriel_ui"), qEnvironmentVariable("ORIEL_UI"));   // "mobile": phone shell in a desktop window
    engine.loadFromModule("OrielUi", "Main");
#else
    qCritical("oriel built without qml/: nothing to show");
    return 1;
#endif
    const int rc = app.exec();
    ctx.client()->stop();
    if (child) { child->terminate(); child->waitForFinished(5000); }
    return rc;
}
#endif // !Q_OS_IOS

} // namespace

int main(int argc, char *argv[])
{
#ifdef Q_OS_MACOS
    // macOS plays through AVFoundation (Qt's darwin media plugin): the path that is tested and that Info.plist.in describes. Qt's official
    // macOS binaries also ship the FFmpeg backend and prefer it; Homebrew's have only darwin. Pin it so both behave the same.
    if (qEnvironmentVariableIsEmpty("QT_MEDIA_BACKEND")) qputenv("QT_MEDIA_BACKEND", "darwin");
#endif
#ifdef Q_OS_ANDROID
    // The ":core" process (CoreService, started with "-service"): headless core + IPC server, no GUI at all.
    for (int i = 1; i < argc; ++i)
        if (QByteArray(argv[i]) == "-service") return abp::android::runServiceMain(argc, argv);
#endif
#ifndef Q_OS_IOS
    for (int i = 1; i < argc; ++i)
        if (QByteArray(argv[i]) == "--core") return abp::remote::runCoreProcess(argc, argv);
#endif
#ifdef ABP_DEV_TOKEN
    // Development only: ABP_DEV_LOG=<file> sends stderr (qInfo and the DEV lines) to a file; used by the iOS simulator smoke run.
    if (const char *lf = std::getenv("ABP_DEV_LOG")) std::freopen(lf, "w", stderr);
#endif
    QGuiApplication app(argc, argv);
    abp::installRedactingLogHandler();   // the Cloudflare Access secret never reaches a log
    QGuiApplication::setApplicationName("oriel");
    QGuiApplication::setApplicationDisplayName("Oriel");
    QGuiApplication::setOrganizationName("oriel");
    QGuiApplication::setApplicationVersion(abp::AppInfo::fullVersion());
    qInfo().noquote() << abp::AppInfo::logHeader();   // first line of every log, so a bug report names the build
    QGuiApplication::setWindowIcon(QIcon(":/icons/oriel.svg"));

    const QString portable = portableDir();
    if (!portable.isEmpty()) {
        QDir().mkpath(portable);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, portable);
        qputenv("ABP_DATA_DIR", QDir::toNativeSeparators(portable).toUtf8());
    }

    // Native look: let Qt choose the platform style (macOS, Windows, KDE/Fusion), which follows
    // the system palette. QT_QUICK_CONTROLS_STYLE still overrides it for debugging.
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    // the phone UI draws every control itself: always Basic, whatever an environment variable says
    QQuickStyle::setStyle("Basic");
#else
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE"))
        QQuickStyle::setStyle(
#if defined(Q_OS_MACOS)
            "macOS"
#elif defined(Q_OS_WIN)
            "Windows"
#else
            "Fusion"
#endif
        );
#endif

    qRegisterMetaType<abp::PlaybackSession>();

#ifdef Q_OS_ANDROID
    return runRemoteUi(app);   // the Android UI is always a client of the core service, never a core of its own
#elif !defined(Q_OS_IOS)
    for (const QString &a : app.arguments())
        if (a == QLatin1String("--remote")) return runRemoteUi(app);
#endif

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
    // One window per data directory: a second launch raises the first and exits (two writers would both queue and upload
    // positions). ORIEL_MULTI_INSTANCE=1 turns it off (development).
    std::unique_ptr<abp::SingleInstance> single;
    if (qEnvironmentVariableIsEmpty("ORIEL_MULTI_INSTANCE")) {
        const QString dir = !portable.isEmpty() ? portable : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        single = std::make_unique<abp::SingleInstance>(dir, QStringLiteral("oriel-instance"));
        // started by the updater's "Restart now": the old process is still closing, so wait (up to 10 s) for its lock instead of
        // mistaking it for a running instance and exiting
        const bool afterUpdate = qEnvironmentVariableIntValue("ORIEL_UPDATED_RESTART") == 1;
        qunsetenv("ORIEL_UPDATED_RESTART");
        switch (afterUpdate ? single->tryAcquireWaiting(10000) : single->tryAcquire()) {
        case abp::SingleInstance::Outcome::Owner:
            break;
        case abp::SingleInstance::Outcome::Raised:
            qInfo("oriel is already running: asked it to come to the front");
            return 0;
        case abp::SingleInstance::Outcome::NoAnswer:
            // Another process holds the lock but did not answer: hung, still starting, or not Oriel. Say so; starting a second
            // one is the user's call (two writers would both upload positions), never silent.
            if (!askStartAnyway()) {
                std::fprintf(stderr, "oriel: another instance holds the lock in %s but did not answer. "
                                     "Close it, or set ORIEL_MULTI_INSTANCE=1 to start anyway.\n", qPrintable(dir));
                return 1;
            }
            single.reset();   // run without the guard
            break;
        }
        if (single) QObject::connect(single.get(), &abp::SingleInstance::raiseRequested, &app, [](const QString &token) {
            // Wayland ignores requestActivate() from a window that was not just used unless it carries an activation token:
            // use the one the second launch got from its launcher, and when the window still is not in front flash its
            // taskbar entry (QWindow::alert) so the click is visibly answered.
            if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toLatin1());
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (w->windowStates() & Qt::WindowMinimized) w->showNormal();
                w->show();
                w->raise();
                w->requestActivate();
            }
            QTimer::singleShot(400, qApp, [] {
                qunsetenv("XDG_ACTIVATION_TOKEN");
                for (QWindow *w : QGuiApplication::topLevelWindows())
                    if (w->isVisible() && !w->isActive()) w->alert(0);
            });
        });
    }
#endif
    abp::AppOptions opts;
#ifdef ABP_DEV_TOKEN
    // Development only (cmake -DABP_DEV_TOKEN=ON; not part of release builds): sign in with an API key
    // read from a file instead of the keychain. ABP_DEV_SERVER is the server url, ABP_DEV_TOKEN_FILE the
    // file. The key stays in memory; the server url goes to a scratch settings file, not the user's.
    DevTokenStore devStore;
    std::unique_ptr<QSettings> devSession;
    if (!qEnvironmentVariableIsEmpty("ABP_DEV_TOKEN_FILE") && !qEnvironmentVariableIsEmpty("ABP_DEV_SERVER")) {
        QFile f(qEnvironmentVariable("ABP_DEV_TOKEN_FILE"));
        if (f.open(QIODevice::ReadOnly)) {
            devStore.token = QString::fromUtf8(f.readAll()).trimmed();
            const QString scratch = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath("oriel-dev-session.ini");
            QFile::remove(scratch);
            devSession = std::make_unique<QSettings>(scratch, QSettings::IniFormat);
            devSession->setValue("server/url", qEnvironmentVariable("ABP_DEV_SERVER"));
            devSession->setValue("server/username", "dev");
            opts.tokenStore = &devStore;
            opts.sessionSettings = devSession.get();
            qInfo("dev sign-in with the key from ABP_DEV_TOKEN_FILE");
        } else {
            qWarning("ABP_DEV_TOKEN_FILE cannot be read");
        }
    }
#endif
    abp::AppContext ctx(opts);       // declared before the engine: QML goes away first
    abp::PlatformServices platform;
    abp::AppInfo appInfo;
    abp::UpdateChecker updates;        // Settings, Updates: UI process in both modes (the installer intent needs the Activity)
    abp::InviteIntake invites;         // invite links (App Link, oriel://invite) and the paste field; UI process in both modes
    invites.install();
    abp::GatedNamFactory namFactory;   // outlives the engine; covers carry the Access token
    QQmlApplicationEngine engine;
    engine.setNetworkAccessManagerFactory(&namFactory);
    ctx.publish(engine.rootContext());
    engine.rootContext()->setContextProperty(QStringLiteral("platform"), &platform);
    engine.rootContext()->setContextProperty(QStringLiteral("appInfo"), &appInfo);
    engine.rootContext()->setContextProperty(QStringLiteral("updates"), &updates);
    engine.rootContext()->setContextProperty(QStringLiteral("invites"), &invites);
    engine.addImageProvider(QStringLiteral("reader"), new abp::ReaderImageProvider(ctx.reader()));   // engine owns it
    qmlRegisterSingletonInstance("Abp", 1, 0, "Session", ctx.session());
    qmlRegisterSingletonInstance("Abp", 1, 0, "Library", ctx.library());
    qmlRegisterSingletonInstance("Abp", 1, 0, "Player", ctx.player());
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &ctx, &abp::AppContext::shutdown);
    ctx.session()->restore(); // reads the OS keychain; never a plain-text file
#ifdef ABP_DEV_TOKEN
    // Development only: ABP_DEV_LOGIN_URL + ABP_DEV_LOGIN_USER + ABP_DEV_LOGIN_PASS_FILE sign in through the real login path
    // (so the credential store, the Keychain on iOS, is exercised) when nothing was restored. Used by the iOS simulator smoke run.
    if (!qEnvironmentVariableIsEmpty("ABP_DEV_LOGIN_URL")) {
        QTimer::singleShot(2000, &app, [&ctx] {
            if (ctx.session()->loggedIn()) { std::fprintf(stderr, "DEV restored a session from the credential store\n"); return; }
            QFile f(qEnvironmentVariable("ABP_DEV_LOGIN_PASS_FILE"));
            if (!f.open(QIODevice::ReadOnly)) { std::fprintf(stderr, "DEV login: cannot read the password file\n"); return; }
            std::fprintf(stderr, "DEV logging in\n");
            ctx.session()->login(qEnvironmentVariable("ABP_DEV_LOGIN_URL"), qEnvironmentVariable("ABP_DEV_LOGIN_USER"), QString::fromUtf8(f.readAll()).trimmed());
        });
    }
    devAutoplay(ctx, app);
    devScreenshots(app);
#endif

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
#ifdef ABP_HAVE_QML
    engine.rootContext()->setContextProperty(QStringLiteral("oriel_ui"), qEnvironmentVariable("ORIEL_UI"));   // "mobile": phone shell in a desktop window
    engine.loadFromModule("OrielUi", "Main");
#else
    qCritical("oriel built without qml/: nothing to show");
    return 1;
#endif
    return app.exec();
}
