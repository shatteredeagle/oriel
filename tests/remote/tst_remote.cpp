// SPDX-License-Identifier: MIT
// The core IPC contract (docs/mobile/ipc-protocol.md): an OrielCore hosted by CoreServer and the UI-side CoreClient proxies
// over a real local socket, with the mock ABS server and the fake audio output. Core and client share this test's event
// loop (the contract is the socket, not the thread), which keeps the mock server and the fake output single-threaded.
#include "core_client.h"
#include "core_server.h"
#include "cross_format_service.h"
#include "fakes.h"
#include "mock_server.h"
#include "remote_app_context.h"
#include "request_gate.h"
#include "sync_now.h"
#include <QCoreApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace abp;
using namespace abp::remote;

namespace {
struct MemoryStore : ITokenStore {
    QHash<QString, QString> tokens;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(tokens.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { tokens.insert(a, t); cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { tokens.remove(a); cb({}); }
};

// A download source with one book ("dl1") whose file is never fetched in the tests that hold it back.
class OneBookSource : public IDownloadSource {
public:
    void requestPlan(const QString &id) override
    {
        QTimer::singleShot(0, this, [this, id] {
            if (id != QLatin1String("dl1")) { emit planFailed(id, "no such book"); return; }
            DownloadPlan p;
            p.bookId = id; p.title = "Dl One"; p.author = "A";
            PlanTrack t;
            t.track.index = 1; t.track.durationSec = 10; t.track.mime = "audio/mpeg";
            t.track.url = QUrl("http://127.0.0.1:9/never.mp3");
            t.sizeBytes = 1000; t.fileName = "p.mp3";
            p.tracks.push_back(t);
            emit planReady(p);
        });
    }
    void authorize(QNetworkRequest &) const override {}
};

// A bare protocol peer: sees exactly what goes over the wire.
class RawPeer : public QObject {
public:
    explicit RawPeer(const QString &name, QObject *parent = nullptr) : QObject(parent)
    {
        sock.connectToServer(name);
        connect(&sock, &QLocalSocket::readyRead, this, [this] {
            const QByteArray d = sock.readAll();
            bytes.append(d);
            dec.feed(d);
            QJsonObject m;
            while (dec.next(m)) msgs.append(m);
        });
    }
    void send(const QJsonObject &m) { sock.write(encodeFrame(m)); sock.flush(); }
    int count(const QString &t) const { int n = 0; for (const auto &m : msgs) n += m["t"].toString() == t; return n; }
    int positionFrames() const { int n = 0; for (const auto &m : msgs) n += m["t"].toString() == QLatin1String("props") && m["p"].toObject().contains("positionSec"); return n; }
    QLocalSocket sock;
    FrameDecoder dec;
    QByteArray bytes;
    QVector<QJsonObject> msgs;
};
} // namespace

class TstRemote : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    MemoryStore store;
    int serial = 0;
    bool castHosts = false;        // the core is built with casting (CoreOptions::cast)
    bool parkHosts = false;        // the Android service core: autoPlayOnLoad off

    struct Host {                 // one core plus its server
        abptest::FakeOutput out;
        QSettings *settings = nullptr, *sessionSettings = nullptr;
        OneBookSource source;
        UnmeteredNetworkMonitor net;     // the test decides whether the network is metered
        std::unique_ptr<OrielCore> core;
        std::unique_ptr<CoreServer> server;
    };
    QString sockName;

    std::unique_ptr<Host> makeHost(const QString &tag)
    {
        auto h = std::make_unique<Host>();
        h->settings = new QSettings(dir.filePath(tag + "-app.ini"), QSettings::IniFormat, this);
        h->sessionSettings = new QSettings(dir.filePath(tag + "-session.ini"), QSettings::IniFormat, this);
        CoreOptions o;
        o.output = &h->out;
        o.networkMonitor = &h->net;
        o.downloadSource = &h->source;
        o.tokenStore = &store;
        o.settings = h->settings;
        o.sessionSettings = h->sessionSettings;
        o.downloadsDir = dir.filePath(tag + "-data");
        o.coversDir = dir.filePath(tag + "-covers");
        o.mediaSession = false;
        o.player.tickIntervalMs = 0;
        o.player.autoPlayOnLoad = !parkHosts;
        o.cast = castHosts;
        h->core = std::make_unique<OrielCore>(o);
        h->server = std::make_unique<CoreServer>(h->core.get());
        return h;
    }
    std::unique_ptr<Host> startHost(const QString &tag)
    {
        auto h = makeHost(tag);
        if (!h->server->listen(sockName)) QTest::qFail(qPrintable(h->server->errorString()), __FILE__, __LINE__);
        return h;
    }
    std::unique_ptr<CoreClient> makeClient(bool visible = true, int proto = kProtocol, int minProto = kMinProtocol)
    {
        CoreClient::Options o;
        o.socketName = sockName;
        o.visible = visible;
        o.protocol = proto;
        o.minProtocol = minProto;
        o.retryMs = 50;
        o.maxRetryMs = 100;
        return std::make_unique<CoreClient>(o);
    }
    void signIn(Host &h, MockAbs &mock)
    {
        h.core->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY2(h.core->session()->loggedIn(), qPrintable(h.core->session()->error()));
        QTRY_VERIFY(h.core->library()->totalCount() > 0);
    }

private slots:
    void init() { QVERIFY(dir.isValid()); sockName = QStringLiteral("oriel-remote-test-%1-%2").arg(QCoreApplication::applicationPid()).arg(++serial); }
    void cleanup() { QLocalServer::removeServer(sockName); store.tokens.clear(); RequestGate::instance().resetForTest(); }

    // The Cloudflare Access token is set from the UI, kept by the core (secure store) and mirrored back as plain status.
    void remoteAccessIsSetThroughTheUiAndStoredByTheCore()
    {
        RequestGate::instance().resetForTest();
        auto host = startHost("ra");
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        QVERIFY(!ui->session()->remoteAccessConfigured());
        QSignalSpy changed(ui->session(), &RemoteSession::accessChanged);
        ui->session()->setRemoteAccess(QStringLiteral("just-an-id"));
        QTRY_VERIFY(!ui->session()->remoteAccessError().isEmpty());
        ui->session()->setRemoteAccess(QStringLiteral("0a1b2c3d4e5f.access:the-secret-value"));
        QTRY_VERIFY(ui->session()->remoteAccessConfigured());
        QCOMPARE(ui->session()->remoteAccessHint(), QStringLiteral("4e5f"));
        QVERIFY(ui->session()->remoteAccessError().isEmpty());
        QVERIFY(changed.count() > 0);
        QVERIFY(host->core->session()->remoteAccessConfigured());
        QCOMPARE(store.tokens.value(QStringLiteral("oriel:cf-access")), QStringLiteral("0a1b2c3d4e5f.access:the-secret-value"));
        // the UI process needs the token for covers: it comes with the auth token answer, never in the mirrored properties
        QTRY_VERIFY(ui->isConnected());
        ui->requestToken();
        QTRY_COMPARE(RequestGate::instance().access().id, QStringLiteral("0a1b2c3d4e5f.access"));
        QTest::qWait(300);   // replies still in flight would set the (shared, in this test) gate again
        ui->session()->clearRemoteAccess();
        QTRY_VERIFY(!ui->session()->remoteAccessConfigured());
        QVERIFY(store.tokens.value(QStringLiteral("oriel:cf-access")).isEmpty());
    }

    void signInAndLibraryReplica()
    {
        MockAbs mock;
        auto host = startHost("a");
        auto ui = makeClient();
        QVERIFY(!ui->isConnected());
        QVERIFY(!ui->session()->ready());          // loggedIn is only the empty default until the core has answered
        QSignalSpy readyChanged(ui->session(), &RemoteSession::changed);
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        // connected is not enough: ready is the core's own answer (its restore has decided), so a sign-in form does not take
        // the empty address of a core that is still restoring for the saved one
        QVERIFY(!ui->session()->ready());
        host->core->session()->restore();
        QTRY_VERIFY(ui->session()->ready());
        QVERIFY(readyChanged.count() >= 1);
        QCOMPARE(ui->negotiatedProtocol(), kProtocol);
        QVERIFY(!ui->session()->loggedIn());

        // sign in from the UI: the core does it, the state comes back as notifications
        QSignalSpy changed(ui->session(), &RemoteSession::changed);
        ui->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY2(ui->session()->loggedIn(), qPrintable(ui->session()->error()));
        QVERIFY(changed.count() > 0);
        QCOMPARE(ui->session()->username(), QStringLiteral("alice"));
        QCOMPARE(ui->session()->serverUrl(), host->core->session()->serverUrl());
        QTRY_VERIFY(host->core->library()->totalCount() > 0);
        LibraryModel *core = host->core->library(), *rep = ui->library();
        QTRY_COMPARE(rep->totalCount(), core->totalCount());
        QTRY_VERIFY(!ui->authToken().isEmpty());
        QTRY_COMPARE(rep->data(rep->index(0), LibraryModel::CoverUrlRole), core->data(core->index(0), LibraryModel::CoverUrlRole));

        // same rows, same role names, same values
        QCOMPARE(rep->roleNames(), core->roleNames());
        QCOMPARE(rep->rowCount(), core->rowCount());
        const QList<int> roles = core->roleNames().keys();
        for (int r = 0; r < core->rowCount(); ++r)
            for (int role : roles)
                QCOMPARE(rep->data(rep->index(r), role), core->data(core->index(r), role));
        // the QML-facing helpers work on the replica
        const QString id = core->allBooks().first().bookId;
        QCOMPARE(rep->indexOfBook(id), core->indexOfBook(id));
        QCOMPARE(rep->isEbookOnly(id), core->isEbookOnly(id));
        // the library list and search
        QTRY_COMPARE(ui->session()->libraries()->rowCount(), host->core->session()->libraries()->rowCount());
        QCOMPARE(ui->session()->currentLibraryId(), host->core->session()->currentLibraryId());
        const QString title = core->allBooks().first().title;
        QCOMPARE(ui->catalog()->search(title).size(), host->core->catalog()->search(title).size());
        QVERIFY(!ui->catalog()->search(title).isEmpty());
        // local search/sort on the replica (view state is the UI's own)
        rep->setSearchText(title);
        QVERIFY(rep->rowCount() >= 1 && rep->rowCount() <= core->totalCount());
        rep->setSearchText({});

        // sign out from the UI
        ui->session()->logout();
        QTRY_VERIFY(!ui->session()->loggedIn());
        QTRY_VERIFY(!host->core->session()->loggedIn());
        QTRY_VERIFY(ui->authToken().isEmpty());
    }

    void tokenOnlyOnRequestAndNeverInPushedState()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        RawPeer raw(sockName);
        QTRY_VERIFY(raw.sock.state() == QLocalSocket::ConnectedState);
        raw.send({{"t", "hello"}, {"proto", kProtocol}, {"minProto", kMinProtocol}, {"visible", true}});
        QTRY_COMPARE(raw.count("synced"), 1);
        QVERIFY(raw.count("props") > 0);
        QVERIFY(!raw.bytes.contains(MockAbs::kToken));            // not in covers, not in state
        QVERIFY(!raw.bytes.contains("token="));
        raw.send({{"t", "getToken"}, {"id", "x"}});
        QTRY_COMPARE(raw.count("token"), 1);
        QVERIFY(raw.bytes.contains(MockAbs::kToken));              // only in the answer
        // a client that never says hello gets nothing and cannot command
        RawPeer rude(sockName);
        QTRY_VERIFY(rude.sock.state() == QLocalSocket::ConnectedState);
        rude.send({{"t", "getToken"}, {"id", "x"}});
        QTRY_VERIFY(rude.sock.state() != QLocalSocket::ConnectedState);
        QVERIFY(!rude.bytes.contains(MockAbs::kToken));
    }

    void commandsReachThePlayer()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        RemotePlayer *p = ui->player();
        QVERIFY(!p->hasBook());

        p->loadBook("li_fixture_threefile");
        QTRY_VERIFY2(host->core->player()->hasBook(), qPrintable(host->core->player()->error()));
        QTRY_VERIFY(p->hasBook());
        QCOMPARE(p->bookId(), QStringLiteral("li_fixture_threefile"));
        QCOMPARE(p->title(), host->core->player()->title());
        QCOMPARE(p->durationSec(), host->core->player()->durationSec());
        QCOMPARE(p->chapterCount(), host->core->player()->chapterCount());
        QTRY_COMPARE(p->chapters()->rowCount(), host->core->player()->chapters()->rowCount());
        QVERIFY(p->chapters()->roleNames().values().contains("title"));
        QVERIFY(!p->coverUrl().isEmpty() || host->core->player()->coverUrl().isEmpty());

        // play / pause
        p->pause();
        QTRY_VERIFY(!host->core->player()->playing());
        p->play();
        QTRY_VERIFY(host->core->player()->playing());
        QTRY_VERIFY(p->playing());
        QVERIFY(host->out.playing);
        p->togglePlay();
        QTRY_VERIFY(!p->playing());
        QVERIFY(!host->out.playing);
        // seek, skip, speed
        p->seek(30);
        QTRY_COMPARE(host->core->player()->positionSec(), 30.0);
        p->skip(10);
        QTRY_COMPARE(host->core->player()->positionSec(), 40.0);
        p->setRate(1.5);
        QTRY_COMPARE(host->core->player()->rate(), 1.5);
        QTRY_COMPARE(p->rate(), 1.5);
        QCOMPARE(host->out.rate, 1.5);
        // writable properties
        p->setVolume(0.4);
        QTRY_COMPARE(host->core->player()->volume(), 0.4);
        p->setMuted(true);
        QTRY_VERIFY(host->core->player()->muted());
        p->setMuted(false);
        QTRY_VERIFY(!host->core->player()->muted());
        // chapters
        const int ch = host->core->player()->chapterIndex();
        p->nextChapter();
        QTRY_COMPARE(host->core->player()->chapterIndex(), ch + 1);
        QTRY_COMPARE(p->chapterIndex(), ch + 1);
        p->prevChapter();
        p->seekToChapter(0);
        QTRY_COMPARE(host->core->player()->chapterIndex(), 0);
        // sleep timer
        p->startSleep(5);
        QTRY_VERIFY(host->core->player()->sleepRemainingSec() > 0);
        QTRY_VERIFY(p->sleepRemainingSec() > 0);
        p->cancelSleep();
        QTRY_COMPARE(host->core->player()->sleepRemainingSec(), 0);
        QTRY_COMPARE(p->sleepRemainingSec(), 0);
        // bookmarks
        p->seek(100);
        QTRY_COMPARE(host->core->player()->positionSec(), 100.0);
        p->addBookmark();
        QTRY_COMPARE(host->core->player()->bookmarks()->rowCount(), 1);
        QTRY_COMPARE(p->bookmarks()->rowCount(), 1);
        QCOMPARE(qobject_cast<RowsModel *>(p->bookmarks())->get(0).value("timeSec").toDouble(), 100.0);
        p->removeBookmark(0);
        QTRY_COMPARE(p->bookmarks()->rowCount(), 0);
        // library switch and refresh commands
        const int loads = mock.count("GET", "/api/libraries");
        ui->catalog()->refresh();
        QTRY_VERIFY(mock.count("GET", "/api/libraries") > loads);
        // stop
        p->stop();
        QTRY_VERIFY(!host->core->player()->hasBook());
        QTRY_VERIFY(!p->hasBook());
    }

    // A UI "listen" (loadBook then play) on a core that never autoplays: the output must get its source BEFORE the play.
    // Played from inside hasBookChanged, play() reached the Android bridge while its player was empty; the bridge reported
    // "nothing to play", the core paused, and the book then started anyway (audio running, UI paused, progress not synced).
    // The server marker reaches the UI process (docs/sync.md): the value, the device, the signal, and the jump back through seek().
    void theServerMarkerReplicatesAndAJumpToItReachesTheCore()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        RemotePlayer *p = ui->player();
        p->loadBook("li_fixture_threefile");
        QTRY_VERIFY(p->hasBook());
        QCOMPARE(p->serverPositionSec(), -1.0);
        QSignalSpy spy(p, &RemotePlayer::serverPositionChanged);
        host->core->player()->setServerPosition(QStringLiteral("li_fixture_threefile"), 1200, QStringLiteral("Pixel"));
        QTRY_COMPARE(p->serverPositionSec(), 1200.0);
        QCOMPARE(p->serverDevice(), QStringLiteral("Pixel"));
        QVERIFY(spy.count() >= 1);
        p->seek(p->serverPositionSec());                                   // what a tap on the marker does
        QTRY_COMPARE(host->core->player()->positionSec(), 1200.0);
        QTRY_COMPARE(p->serverPositionSec(), -1.0);                        // now there: the marker is gone, in the core and in the UI
        QTRY_COMPARE(host->core->player()->serverPositionSec(), -1.0);
    }

    // Casting over the IPC (docs/cast-design.md 5.6): the `cast` object and the device model are replicated, commands are a whitelist,
    // and a core without casting reports it as unavailable.
    void castIsReplicatedAndItsCommandsAreWhitelisted()
    {
        castHosts = true;
        auto host = startHost("a");
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        QVERIFY(host->core->cast());
        QTRY_VERIFY(ui->cast()->available());
        QCOMPARE(ui->cast()->state(), QStringLiteral("idle"));
        QVERIFY(ui->cast()->devices());
        QCOMPARE(ui->cast()->devices()->rowCount(), 0);
        // a bad address is answered with an error text, nothing is connected
        ui->cast()->connectHost(QStringLiteral("not an address"));
        QTRY_VERIFY(!ui->cast()->error().isEmpty());
        QCOMPARE(ui->cast()->state(), QStringLiteral("idle"));
        ui->cast()->connectHost(QStringLiteral("127.0.0.1"));      // loopback is refused too
        QTRY_VERIFY(!ui->cast()->error().isEmpty());
        // nothing that takes a URL exists, and unknown commands are refused
        const int rejected = host->server->rejectedCommands();
        QVERIFY(ui->sendRaw({{"t", "call"}, {"o", "cast"}, {"m", "loadUrl"}, {"a", QJsonArray{QStringLiteral("http://x.invalid/a.mp3")}}}));
        QVERIFY(ui->sendRaw({{"t", "set"}, {"o", "cast"}, {"p", "state"}, {"v", "connected"}}));
        QTRY_COMPARE(host->server->rejectedCommands() - rejected, 2);
        QCOMPARE(host->core->cast()->state(), QStringLiteral("idle"));
        castHosts = false;
    }
    void aCoreWithoutCastingReportsItUnavailable()
    {
        auto host = startHost("a");
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        QVERIFY(!host->core->cast());
        QVERIFY(!ui->cast()->available());
    }

    void uiListenPlaysAfterTheSourceIsSet()
    {
        MockAbs mock;
        parkHosts = true;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        ui->player()->loadBook("li_fixture_threefile");
        QTRY_VERIFY(host->core->player()->playing());
        QVERIFY(!host->out.trace.isEmpty());
        QCOMPARE(host->out.trace.first(), QStringLiteral("setSource"));
        QCOMPARE(host->out.trace.count(QStringLiteral("play")), 1);
        QVERIFY(host->out.playing);
        parkHosts = false;
    }

    void positionIsPushedOnlyWhileVisible()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient(/*visible=*/false);
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        QSignalSpy server(host->server.get(), &CoreServer::visibilityChanged);
        QVERIFY(!host->server->anyClientVisible());
        ui->player()->loadBook("li_fixture_threefile");
        QTRY_VERIFY(ui->player()->hasBook());
        ui->player()->play();
        QTRY_VERIFY(ui->player()->playing());
        const int before = host->server->positionFrames();
        for (int i = 0; i < 20; ++i) { host->out.advance(250); host->core->player()->tick(); QTest::qWait(5); }
        QVERIFY(host->core->player()->positionSec() > 4);
        QCOMPARE(host->server->positionFrames(), before);            // nothing pushed while hidden
        QCOMPARE(ui->player()->positionSec(), 0.0);

        ui->setVisible(true);
        QTRY_VERIFY(host->server->anyClientVisible());
        QTRY_COMPARE(ui->player()->positionSec(), host->core->player()->positionSec());   // immediate catch-up
        // while visible: pushed, and at most 4 per second
        const int f0 = host->server->positionFrames();
        QElapsedTimer t; t.start();
        while (t.elapsed() < 1000) { host->out.advance(20); host->core->player()->tick(); QTest::qWait(10); }
        const int pushed = host->server->positionFrames() - f0;
        QVERIFY2(pushed >= 2 && pushed <= 6, qPrintable(QString::number(pushed)));
        // Pushes are throttled (at most 4 a second) and the last tick of the loop can fall inside the window with
        // nothing after it to push it, so the UI may lag the core by up to a window: compare with a tolerance.
        QTRY_VERIFY(qAbs(ui->player()->positionSec() - host->core->player()->positionSec()) < 1.0);

        ui->setVisible(false);
        QTRY_VERIFY(!host->server->anyClientVisible());
        const int f1 = host->server->positionFrames();
        for (int i = 0; i < 10; ++i) { host->out.advance(250); host->core->player()->tick(); QTest::qWait(5); }
        QCOMPARE(host->server->positionFrames(), f1);
        QVERIFY(server.count() >= 2);
    }

    // R3S-11: the default endpoint is a path in a private directory, and a connection is checked for its peer's uid
    void defaultSocketIsInAPrivateDirectoryAndPeerIsChecked()
    {
#if defined(Q_OS_UNIX) && !defined(Q_OS_ANDROID)
        const QString name = defaultSocketName();
        QVERIFY(!name.isEmpty());
        QVERIFY2(QDir::isAbsolutePath(name), qPrintable(name));
        QVERIFY2(!name.startsWith(QStringLiteral("/tmp/oriel-core")), "the shared temporary directory");
        const QFileInfo dirInfo(QFileInfo(name).absolutePath());
        QVERIFY(dirInfo.isDir());
        QCOMPARE(int(dirInfo.permissions() & (QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther)), 0);
#endif
        QLocalServer srv;
        QVERIFY(srv.listen(sockName));
        QLocalSocket cl;
        cl.connectToServer(sockName);
        QVERIFY(cl.waitForConnected(2000));
        QVERIFY(srv.waitForNewConnection(2000));
        QLocalSocket *accepted = srv.nextPendingConnection();
        QVERIFY(accepted);
        QVERIFY(peerIsCurrentUser(accepted));   // same account on both ends
        QVERIFY(peerIsCurrentUser(&cl));
        QLocalSocket closed;
        QVERIFY(!peerIsCurrentUser(&closed));   // not connected: no descriptor, no trust
    }

    // The macOS case: no usable runtime dir, and TMPDIR (/var/folders/..) sits behind a symlinked parent (/var -> /private/var)
    void defaultSocketNameSurvivesASymlinkedTempParent()
    {
#if defined(Q_OS_UNIX) && !defined(Q_OS_ANDROID)
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString real = root.path() + QStringLiteral("/private/var/folders/xx/T");
        QVERIFY(QDir().mkpath(real));
        QVERIFY(QFile::link(root.path() + QStringLiteral("/private/var"), root.path() + QStringLiteral("/var")));
        const QByteArray oldTmp = qgetenv("TMPDIR"), oldRun = qgetenv("XDG_RUNTIME_DIR");
        qputenv("TMPDIR", QFile::encodeName(root.path() + QStringLiteral("/var/folders/xx/T/")));
        qunsetenv("XDG_RUNTIME_DIR");
        const QString name = defaultSocketName();
        if (oldTmp.isNull()) qunsetenv("TMPDIR"); else qputenv("TMPDIR", oldTmp);
        if (!oldRun.isNull()) qputenv("XDG_RUNTIME_DIR", oldRun);
        QVERIFY2(!name.isEmpty(), "no endpoint behind a symlinked temp parent");
        QVERIFY2(QDir::isAbsolutePath(name), qPrintable(name));
        QVERIFY2(!QFileInfo(QFileInfo(name).absolutePath()).isSymLink(), qPrintable(name));
#endif
    }

    void coreRestartKeepsProxiesAndResetsState()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        RemotePlayer *player = ui->player();
        RemoteSession *session = ui->session();
        LibraryModel *library = ui->library();
        QSignalSpy restarted(ui.get(), &CoreClient::coreRestarted);
        QSignalSpy synced(ui.get(), &CoreClient::synced);
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        QTRY_VERIFY(session->loggedIn());
        QTRY_VERIFY(library->totalCount() > 0);
        player->loadBook("li_fixture_threefile");
        QTRY_VERIFY(player->hasBook());
        const QString epoch = ui->coreEpoch();

        host.reset();                                                   // the core process dies
        QTRY_VERIFY(!ui->isConnected());
        player->play();                                                 // dropped, not queued, no crash
        QCOMPARE(ui->negotiatedProtocol(), kProtocol);

        host = startHost("b");                                          // a new core (fresh settings: signed out, no book)
        QTRY_VERIFY(ui->isConnected());
        QCOMPARE(restarted.count(), 1);
        QVERIFY(ui->coreEpoch() != epoch);
        QCOMPARE(synced.count(), 2);
        QCOMPARE(ui->player(), player);                                // same proxy objects
        QCOMPARE(ui->session(), session);
        QCOMPARE(ui->library(), library);
        QVERIFY(!player->hasBook());
        QVERIFY(!session->loggedIn());
        QCOMPARE(library->totalCount(), 0);
        QVERIFY(!player->playing());
        // and the proxies work against the new core
        signIn(*host, mock);
        QTRY_VERIFY(session->loggedIn());
        QTRY_VERIFY(library->totalCount() > 0);
        player->loadBook("li_fixture_threefile");
        QTRY_VERIFY(player->hasBook());
    }

    void uiMayStartBeforeTheCoreAndStopIndependently()
    {
        auto ui = makeClient();
        ui->start();                                                    // nobody listens yet
        QTest::qWait(200);
        QVERIFY(!ui->isConnected());
        MockAbs mock;
        auto host = startHost("a");
        QTRY_VERIFY(ui->isConnected());
        ui->stop();                                                     // the UI goes away: the core carries on
        QTRY_COMPARE(host->server->clientCount(), 0);
        host->core->session()->login(mock.url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(host->core->session()->loggedIn());
        ui->start();                                                    // and a new UI process finds the current state
        QTRY_VERIFY(ui->isConnected());
        QTRY_VERIFY(ui->session()->loggedIn());
        QTRY_VERIFY(ui->library()->totalCount() > 0);
    }

    void watchdogDropsASilentCore()
    {
        // A frozen core process still accepts the connection (the kernel does) but never answers: the client must give up
        // and reconnect instead of waiting for ever.
        QLocalServer silent;
        QVERIFY(silent.listen(sockName));
        QList<QLocalSocket *> accepted;
        QObject::connect(&silent, &QLocalServer::newConnection, &silent, [&] { accepted.append(silent.nextPendingConnection()); });
        CoreClient::Options o;
        o.socketName = sockName;
        o.retryMs = 50;
        o.maxRetryMs = 100;
        o.pingMs = 50;
        o.watchdogMs = 300;
        CoreClient ui(o);
        QSignalSpy hung(&ui, &CoreClient::coreUnresponsive);
        ui.start();
        QTRY_VERIFY_WITH_TIMEOUT(hung.count() >= 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(accepted.size() >= 2, 5000);          // and it came back for another try
        QVERIFY(!ui.isConnected());
        ui.stop();
    }

    void watchdogDoesNotBlameTheCoreForOurOwnFreeze()
    {
        // The UI process is the frozen one (backgrounded, Doze): its timers and its socket reads stop together. On thaw the
        // silence is the UI's own, so a healthy core must not be dropped and reconnected.
        MockAbs mock;
        auto host = startHost("a");
        CoreClient::Options o;
        o.socketName = sockName;
        o.pingMs = 50;
        o.watchdogMs = 300;
        CoreClient ui(o);
        QSignalSpy hung(&ui, &CoreClient::coreUnresponsive);
        ui.start();
        QTRY_VERIFY(ui.isConnected());
        QTest::qWait(150);
        QTest::qSleep(1500);                    // the whole process is stopped: nothing runs, nothing is read
        QTest::qWait(400);
        QCOMPARE(hung.count(), 0);
        QVERIFY(ui.isConnected());
        ui.stop();
    }

    void versionMismatchIsRefusedCleanly()
    {
        MockAbs mock;
        auto host = startHost("a");
        QSignalSpy refused(host->server.get(), &CoreServer::versionRejected);
        auto newer = makeClient(true, kProtocol + 5, kProtocol + 5);    // a UI from the future that cannot speak ours
        QSignalSpy mismatch(newer.get(), &CoreClient::versionMismatch);
        newer->start();
        QTRY_COMPARE(mismatch.count(), 1);
        QCOMPARE(mismatch.first().at(0).toInt(), kProtocol);
        QVERIFY(newer->isIncompatible());
        QVERIFY(!newer->isConnected());
        QCOMPARE(refused.count(), 1);
        QTest::qWait(300);
        QCOMPARE(refused.count(), 1);                                   // no reconnect loop
        QCOMPARE(host->server->clientCount(), 0);
        // an older-minimum client that overlaps our range still works, at our version
        auto compatible = makeClient(true, kProtocol + 5, kProtocol);
        compatible->start();
        QTRY_VERIFY(compatible->isConnected());
        QCOMPARE(compatible->negotiatedProtocol(), kProtocol);
        // garbage on the wire drops the connection and nothing else
        RawPeer junk(sockName);
        QTRY_VERIFY(junk.sock.state() == QLocalSocket::ConnectedState);
        junk.sock.write(QByteArray("\x00\x00\x00\x05zzzzz", 9));
        junk.sock.flush();
        QTRY_VERIFY(junk.sock.state() != QLocalSocket::ConnectedState);
        QVERIFY(compatible->isConnected());
    }

    void uiCannotWriteAudioProgress()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        ui->player()->loadBook("li_fixture_threefile");
        QTRY_VERIFY(ui->player()->hasBook());
        const int syncs = mock.count("POST", "/api/session/"), patches = mock.count("PATCH", "/api/me/progress");

        RawPeer raw(sockName);
        QTRY_VERIFY(raw.sock.state() == QLocalSocket::ConnectedState);
        raw.send({{"t", "hello"}, {"proto", kProtocol}, {"minProto", kMinProtocol}, {"visible", true}});
        QTRY_COMPARE(raw.count("synced"), 1);
        const int rejected = host->server->rejectedCommands();
        const double posBefore = host->core->player()->positionSec();
        const QVector<QPair<QString, QString>> evil = {
            {"library", "updateProgress"}, {"player", "shutdown"}, {"player", "tick"}, {"player", "sync"}, {"player", "setBookmarkClient"},
            {"catalog", "saveNow"}, {"session", "client"}, {"nothing", "play"}, {"downloads", "manager"}};
        for (const auto &e : evil) raw.send({{"t", "call"}, {"id", e.second}, {"o", e.first}, {"m", e.second}, {"a", QJsonArray{"li_fixture_threefile", 0.9, true}}});
        raw.send({{"t", "set"}, {"id", "s1"}, {"o", "player"}, {"p", "positionSec"}, {"v", 999}});
        raw.send({{"t", "set"}, {"id", "s2"}, {"o", "player"}, {"p", "bookId"}, {"v", "x"}});
        QTRY_COMPARE(raw.count("result"), evil.size() + 2);
        QCOMPARE(host->server->rejectedCommands() - rejected, evil.size() + 2);
        for (const auto &m : raw.msgs) if (m["t"].toString() == QLatin1String("result")) QVERIFY(!m["ok"].toBool());
        QCOMPARE(host->core->player()->positionSec(), posBefore);
        QTest::qWait(100);
        QCOMPARE(mock.count("POST", "/api/session/"), syncs);
        QCOMPARE(mock.count("PATCH", "/api/me/progress"), patches);
        QCOMPARE(host->server->rejectedCommands() - rejected, evil.size() + 2);
        // the client API has no way to name a writer-only call either
        QVERIFY(ui->player()->metaObject()->indexOfMethod("shutdown()") < 0);
    }

    void unauthorizedReportGoesToTheCore()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        QTRY_VERIFY(!ui->authToken().isEmpty());
        QSignalSpy reported(host->server.get(), &CoreServer::unauthorizedReported);
        const int me = mock.count("GET", "/api/me");
        ui->reportUnauthorized();
        QTRY_COMPARE(reported.count(), 1);
        QTRY_VERIFY(mock.count("GET", "/api/me") > me);          // the core re-checked with the server itself
    }

    // Android UI process: its own AbsClient holds the access token the core handed over and cannot refresh it. When that token has
    // expired, opening an ebook must wait for the core to renew it and ask again, not show "Cannot download the book" (the reader
    // would otherwise need a manual Retry after every idle hour).
    void ebookOpenSurvivesAnExpiredAccessToken()
    {
        MockAbs mock;
        mock.loginReturnsTokens = true;
        mock.refreshTokenValue = "REFRESH-1";
        mock.nextAccess = "ACCESS-2";
        auto host = startHost("a");
        signIn(*host, mock);
        CoreClient::Options o;
        o.socketName = sockName;
        o.retryMs = 50;
        o.maxRetryMs = 100;
        RemoteAppContext ctx(o);
        ctx.start();
        QTRY_VERIFY(ctx.client()->isConnected());
        QTRY_VERIFY(!ctx.client()->authToken().isEmpty());
        QTRY_VERIFY(ctx.abs()->serverUrl().isValid());
        mock.validToken = "ACCESS-2";                  // the server now accepts only a renewed token: the UI's copy is stale
        ctx.reader()->openEbookItem(QStringLiteral("li_ebook"), QStringLiteral("epub"));
        // (the mock's bytes are not an EPUB: the book is fetched, and only then does the reader refuse it, in its own words)
        QTRY_VERIFY(mock.count("GET", "/api/items/li_ebook/ebook") >= 2);   // refused once, then served to the renewed token
        QTRY_VERIFY(!ctx.reader()->busy());
        QVERIFY2(!ctx.reader()->status().startsWith(QLatin1String("Cannot download")), qPrintable(ctx.reader()->status()));
        QVERIFY(mock.count("POST", "/auth/refresh") >= 1);        // the core renewed it
    }

    // A 404 for the ebook is the server saying it has no file for the item: the reader says so in words.
    void ebookNotFoundSaysTheServerHasNoFile()
    {
        MockAbs mock;
        mock.failOnce["/api/items/li_gone/ebook"] = 404;
        auto host = startHost("a");
        signIn(*host, mock);
        CoreClient::Options o;
        o.socketName = sockName;
        o.retryMs = 50;
        o.maxRetryMs = 100;
        RemoteAppContext ctx(o);
        ctx.start();
        QTRY_VERIFY(ctx.client()->isConnected());
        QTRY_VERIFY(!ctx.client()->authToken().isEmpty());
        QTRY_VERIFY(ctx.abs()->serverUrl().isValid());
        ctx.reader()->openEbookItem(QStringLiteral("li_gone"), QStringLiteral("epub"));
        QTRY_VERIFY(ctx.reader()->failed());
        QVERIFY2(ctx.reader()->status().contains(QLatin1String("no ebook file")), qPrintable(ctx.reader()->status()));
    }

    // The `library` object's extras (item detail, loading/error/refresh, lastUpdate) behave the same in the core and in the UI process.
    // "Mark as finished" from the phone UI: its replica shows it at once, the core owns the queue and the PATCH, and the state
    // comes back through the books stream
    void markFinishedFromTheUiIsQueuedAndSentByTheCore()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        LibraryModel *core = host->core->library(), *rep = ui->library();
        QTRY_COMPARE(rep->totalCount(), core->totalCount());
        const QString id = QStringLiteral("dc203264-9cec-5164-95fb-ee1df9462ecd");   // 25 % in me.json
        QVERIFY(!rep->isFinishedBook(id));
        rep->markFinished(id, true);
        QVERIFY(rep->isFinishedBook(id));                                  // optimistic in the UI process
        QTRY_VERIFY(core->isFinishedBook(id));                             // the core applied the command
        QTRY_VERIFY(mock.count("PATCH", QByteArray("/api/me/progress/") + id.toLatin1()) >= 1);
        QCOMPARE(mock.last().json().value("isFinished").toBool(), true);
        QTRY_VERIFY(host->core->finishedMarks()->dirtyIds().isEmpty());
        rep->markFinished(id, false);                                      // the Undo
        QTRY_VERIFY(!core->isFinishedBook(id));
        QTRY_VERIFY(!rep->isFinishedBook(id));
        QTRY_COMPARE(mock.last().json().value("isFinished").toBool(), false);
    }

    void libraryExtrasReplicate()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        LibraryModel *core = host->core->library(), *rep = ui->library();
        QTRY_COMPARE(rep->totalCount(), core->totalCount());
        const auto isNull = [](const QVariant &v) { return v.metaType() == QMetaType::fromType<std::nullptr_t>(); };

        // item detail: null first, then itemDetailReady, then the same map as the core's; the second ask is served from the cache
        const QString id = QStringLiteral("li_fixture_threefile");
        QSignalSpy ready(rep, &LibraryModel::itemDetailReady);
        QVERIFY(isNull(rep->itemDetail(id)));
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(ready.first().at(0).toString(), id);
        const QVariantMap d = rep->itemDetail(id).toMap();
        QVERIFY(!d.value("description").toString().isEmpty());
        const QVariantList chs = d.value("chapters").toList();
        QVERIFY(chs.size() > 1);
        QVERIFY(chs.first().toMap().contains("title") && chs.first().toMap().contains("startSec") && chs.first().toMap().contains("endSec"));
        QCOMPARE(d, core->cachedItemDetail(id));
        const int gets = mock.count("GET", "/api/items/li_fixture_threefile");
        QVERIFY(!isNull(rep->itemDetail(id)));
        // a second UI asks for a title the core already holds: answered at once, no new server request
        auto ui2 = makeClient();
        ui2->start();
        QTRY_VERIFY(ui2->isConnected());
        QSignalSpy ready2(ui2->library(), &LibraryModel::itemDetailReady);
        QVERIFY(isNull(ui2->library()->itemDetail(id)));
        QTRY_COMPARE(ready2.count(), 1);
        QCOMPARE(mock.count("GET", "/api/items/li_fixture_threefile"), gets);
        // an unknown item fails and may be asked again
        QSignalSpy failed(rep, &LibraryModel::itemDetailFailed);
        QVERIFY(isNull(rep->itemDetail("li_nope")));
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(isNull(rep->itemDetail("li_nope")));
        QTRY_COMPARE(failed.count(), 2);

        // loading, error and refresh
        QSignalSpy loading(rep, &LibraryModel::loadingChanged);
        const int lists = mock.count("GET", "/api/libraries/");
        rep->refresh();
        QTRY_VERIFY(mock.count("GET", "/api/libraries/") > lists);
        QTRY_VERIFY(loading.count() >= 2);                         // true, then false
        QTRY_VERIFY(!rep->loading() && !core->loading());
        QVERIFY(rep->error().isEmpty());
        QVERIFY(isNull(rep->itemDetail(id)));                      // refresh dropped the cached detail
        mock.validToken = "other";                                 // the server turns the token down: the next load fails
        QSignalSpy err(rep, &LibraryModel::errorChanged);
        host->core->catalog()->reloadItems();
        QTRY_VERIFY(err.count() >= 1);
        QCOMPARE(rep->error(), core->error());
        QVERIFY(!rep->error().isEmpty());
    }

    // lastUpdate ("most recent first" on Home): the core stamps the entry when listening starts, pauses and ends, and the UI's
    // replica gets it through the progress-only `books` message (its row order does not reset).
    void listeningMovesLastUpdate()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        LibraryModel *core = host->core->library(), *rep = ui->library();
        const QString id = QStringLiteral("li_fixture_threefile");
        BookSummary mine;                                          // the mock's playable item is not in its library list: add it
        mine.bookId = id; mine.title = "Three Files"; mine.durationSec = 900;
        QVector<BookSummary> all = core->allBooks();
        all.push_back(mine);
        core->setBooks(all);
        QTRY_COMPARE(rep->totalCount(), core->totalCount());
        const auto stamp = [&](LibraryModel *m) { return m->data(m->index(m->indexOfBook(id)), LibraryModel::LastUpdateRole).toLongLong(); };
        // Diagnostics for the one flake that could not be reproduced (40 runs at load ~60): when a wait runs out, say what the
        // two models, the player and the library looked like at that moment, so the next failure explains itself.
        const auto diag = [&](const char *where) {
            return QStringLiteral("%1: core has book %2 (count %3), replica has book %4 (count %5), stamp core %6 / replica %7, "
                                             "player hasBook %8 playing %9 error '%10', ui connected %11, books reloaded since start: %12")
                                  .arg(QLatin1String(where)).arg(core->indexOfBook(id) >= 0).arg(core->totalCount()).arg(rep->indexOfBook(id) >= 0)
                                  .arg(rep->totalCount()).arg(core->indexOfBook(id) >= 0 ? stamp(core) : -1)
                                  .arg(rep->indexOfBook(id) >= 0 ? stamp(rep) : -1).arg(host->core->player()->hasBook()).arg(host->core->player()->playing())
                                  .arg(host->core->player()->error()).arg(ui->isConnected()).arg(core->totalCount() != all.size()).toLocal8Bit();
        };
        QVERIFY2(m_hasBook(core, id), diag("added book is gone from the core's library").constData());
        const qint64 before = stamp(core);
        QCOMPARE(stamp(rep), before);
        QSignalSpy resets(rep, &QAbstractItemModel::modelReset);
        ui->player()->loadBook(id);
        QTRY_VERIFY2(host->core->player()->hasBook(), diag("core never loaded the book").constData());
        host->core->player()->play();
        QTRY_VERIFY2(host->core->player()->playing(), diag("core never started playing").constData());
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QTRY_VERIFY2(stamp(core) >= now - 5000, diag("core did not stamp lastUpdate when listening started").constData());
        QTRY_VERIFY2(stamp(rep) == stamp(core), diag("replica did not receive the new stamp").constData());
        host->core->player()->seek(60);
        host->core->player()->pause();
        QTRY_VERIFY(core->data(core->index(core->indexOfBook(id)), LibraryModel::ProgressRole).toDouble() > 0);
        QTRY_COMPARE(rep->data(rep->index(rep->indexOfBook(id)), LibraryModel::ProgressRole), core->data(core->index(core->indexOfBook(id)), LibraryModel::ProgressRole));
        QCOMPARE(stamp(rep), stamp(core));
        QCOMPARE(resets.count(), 0);                               // progress-only updates never reset the replica
    }
    static bool m_hasBook(LibraryModel *m, const QString &id) { return m->indexOfBook(id) >= 0; }

    // Playback settings and the Wi-Fi-only policy: written by the UI, applied and remembered by the core, shown back to every UI.
    void settingsAreAppliedByTheCore()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        ui->player()->setHeadsetMode("skip");                       // written before the core is reachable: kept and sent on connect
        ui->downloads()->setWifiOnly(false);
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        PlayerController *core = host->core->player();
        QTRY_COMPARE(core->headsetMode(), QStringLiteral("skip"));
        QTRY_VERIFY(!host->core->downloads()->wifiOnly());
        // defaults the UI sees before it writes anything
        auto fresh = makeClient();
        fresh->start();
        QTRY_VERIFY(fresh->isConnected());
        QCOMPARE(fresh->player()->headsetMode(), QStringLiteral("skip"));
        QVERIFY(fresh->player()->pauseOnUnplug());
        QCOMPARE(fresh->player()->skipBackSec(), 15);
        QCOMPARE(fresh->player()->skipForwardSec(), 30);
        QCOMPARE(fresh->player()->defaultRate(), 0.0);

        RemotePlayer *p = ui->player();
        p->setSkipBackSec(20); p->setSkipForwardSec(45); p->setPauseOnUnplug(false); p->setDefaultRate(1.5);
        QTRY_COMPARE(core->skipBackSec(), 20);
        QTRY_COMPARE(core->skipForwardSec(), 45);
        QTRY_VERIFY(!core->pauseOnUnplug());
        QTRY_COMPARE(core->defaultRate(), 1.5);
        QTRY_COMPARE(fresh->player()->skipForwardSec(), 45);          // the other UI follows
        QTRY_COMPARE(fresh->player()->defaultRate(), 1.5);
        p->setHeadsetMode("bogus");                                   // the core refuses it and the echo corrects the optimistic value
        QTRY_COMPARE(p->headsetMode(), QStringLiteral("skip"));
        host->settings->sync();
        QCOMPARE(host->settings->value("player/headsetMode").toString(), QStringLiteral("skip"));   // documented keys
        QCOMPARE(host->settings->value("player/skipForwardSec").toInt(), 45);
        QCOMPARE(host->settings->value("player/pauseOnUnplug").toBool(), false);
        QCOMPARE(host->settings->value("downloads/wifiOnly").toBool(), false);

        // downloads: storage numbers and the policy
        RemoteDownloads *d = ui->downloads();
        QTRY_VERIFY(d->deviceBytes() > 0);
        QCOMPARE(d->deviceBytes(), host->core->downloads()->deviceBytes());
        QVERIFY(d->freeBytes() > 0 && d->freeBytes() <= d->deviceBytes());
        QVERIFY(!d->waitingForWifi());
        d->setWifiOnly(true);
        host->net.setMetered(true);
        QTRY_VERIFY(host->core->downloads()->wifiOnly());
        d->download("dl1");
        QTRY_VERIFY(host->core->downloads()->waitingForWifi());
        QTRY_VERIFY(d->waitingForWifi());
        QTRY_VERIFY(fresh->downloads()->waitingForWifi());
        QCOMPARE(d->stateOf("dl1"), QStringLiteral("queued"));
        d->setWifiOnly(false);                                        // release: no longer waiting
        QTRY_VERIFY(!d->waitingForWifi());
        // read-only for UIs, like the other derived values
        RawPeer raw(sockName);
        QTRY_VERIFY(raw.sock.state() == QLocalSocket::ConnectedState);
        raw.send({{"t", "hello"}, {"proto", kProtocol}, {"minProto", kMinProtocol}, {"visible", true}});
        QTRY_COMPARE(raw.count("synced"), 1);
        const int rejected = host->server->rejectedCommands();
        raw.send({{"t", "set"}, {"id", "1"}, {"o", "downloads"}, {"p", "waitingForWifi"}, {"v", false}});
        raw.send({{"t", "set"}, {"id", "2"}, {"o", "downloads"}, {"p", "freeBytes"}, {"v", 1}});
        raw.send({{"t", "call"}, {"id", "3"}, {"o", "player"}, {"m", "audioBecomingNoisy"}, {"a", QJsonArray{}}});
        raw.send({{"t", "call"}, {"id", "4"}, {"o", "player"}, {"m", "mediaNext"}, {"a", QJsonArray{}}});
        QTRY_COMPARE(raw.count("result"), 4);
        QCOMPARE(host->server->rejectedCommands() - rejected, 4);
    }

    // Continue between listening and reading across the socket: the setting, the "which format moved last" answer (an event), a parked
    // load that does not start playing, a silent adoption and its Undo.
    void continueBetweenListeningAndReading()
    {
        MockAbs mock;
        auto host = startHost("cx");
        signIn(*host, mock);
        QVector<BookSummary> all = host->core->library()->allBooks();
        BookSummary b;
        b.bookId = "li_fixture_threefile"; b.title = "Fixture"; b.author = "A"; b.durationSec = 10000; b.hasAudio = true;
        b.ebookItemId = "ebk-x"; b.ebookFormat = "epub";
        all.push_back(b);
        host->core->library()->setBooks(all);
        const qint64 now = QDateTime::currentMSecsSinceEpoch() + host->core->client()->skewMs();
        BookProgress audio, ebook;
        audio.currentSec = 4200.5; audio.lastUpdate = now - 3600 * 1000; audio.progress = 0.4;
        ebook.ebookLocation = "epubcfi(/6/10!/4/2/1:5)"; ebook.ebookProgress = 0.3; ebook.lastUpdate = now - 60 * 1000;
        host->core->applyRemoteProgress("li_fixture_threefile", audio, "pull", {}, true);
        host->core->applyRemoteProgress("ebk-x", ebook, "pull", {}, true);

        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        RemoteCross *x = ui->cross();
        QVERIFY(x->enabled());
        QSignalSpy res(x, &RemoteCross::resolved);
        x->resolve("li_fixture_threefile", "t1");
        QTRY_COMPARE(res.count(), 1);
        QCOMPARE(res.at(0).at(0).toString(), QStringLiteral("t1"));
        const QVariantMap r = res.at(0).at(1).toMap();
        QCOMPARE(r.value("winner").toString(), QStringLiteral("ebook"));
        QCOMPARE(r.value("convert").toBool(), true);
        QCOMPARE(r.value("ebookLocation").toString(), QStringLiteral("epubcfi(/6/10!/4/2/1:5)"));
        QCOMPARE(r.value("audioSec").toDouble(), 4200.5);

        // the player: parked load stays paused (loadBook from a UI would start playing), adoption and Undo are core commands
        RemotePlayer *p = ui->player();
        p->loadBookParked("li_fixture_threefile");
        QTRY_VERIFY(host->core->player()->hasBook());
        QTest::qWait(200);
        QVERIFY(!host->core->player()->playing());
        const double own = host->core->player()->positionSec();
        p->adoptPosition(1234);
        QTRY_COMPARE(host->core->player()->positionSec(), 1234.0);
        QVERIFY(host->core->player()->positionAdopted());
        p->undoAdoption(own);
        QTRY_COMPARE(host->core->player()->positionSec(), own);
        QVERIFY(!host->core->player()->positionAdopted());
        QTest::qWait(150);
        QCOMPARE(mock.count("POST", "/api/session/li_fixture_threefile"), 0);   // none of it reached the server

        x->decline("li_fixture_threefile", "ebook");
        QTRY_VERIFY(!host->core->cross()->resolveNow("li_fixture_threefile").convert);

        // the setting is written through and mirrored to another UI; the core stores it
        auto other = makeClient();
        other->start();
        QTRY_VERIFY(other->isConnected());
        x->setEnabled(false);
        QTRY_VERIFY(!host->core->cross()->enabled());
        QTRY_VERIFY(!other->cross()->enabled());
        host->settings->sync();
        QCOMPARE(host->settings->value("sync/continueBetweenFormats").toBool(), false);
        x->setEnabled(true);
        QTRY_VERIFY(host->core->cross()->enabled());
        // a UI cannot make the core resolve anything else, or write what it may not
        RawPeer raw(sockName);
        QTRY_VERIFY(raw.sock.state() == QLocalSocket::ConnectedState);
        raw.send({{"t", "hello"}, {"proto", kProtocol}, {"minProto", kMinProtocol}, {"visible", true}});
        QTRY_COMPARE(raw.count("synced"), 1);
        const int rejected = host->server->rejectedCommands();
        raw.send({{"t", "call"}, {"id", "1"}, {"o", "cross"}, {"m", "resolveNow"}, {"a", QJsonArray{"x"}}});
        raw.send({{"t", "call"}, {"id", "2"}, {"o", "cross"}, {"m", "noteLocalAudio"}, {"a", QJsonArray{"x", 1.0, false}}});
        QTRY_COMPARE(raw.count("result"), 2);
        QCOMPARE(host->server->rejectedCommands() - rejected, 2);
    }

    // Sync now on the phone (docs/sync.md): the UI starts the core's pass and mirrors its state; failure and Retry; two UIs see the same.
    void syncNowRunsInTheCoreAndItsStateReplicates()
    {
        MockAbs mock;
        auto host = startHost("sn");
        signIn(*host, mock);
        QTRY_VERIFY(host->core->library()->totalCount() > 0);
        auto ui = makeClient();
        auto other = makeClient();
        ui->start();
        other->start();
        QTRY_VERIFY(ui->isConnected());
        QTRY_VERIFY(other->isConnected());
        RemoteSync *s = ui->sync();
        QCOMPARE(s->state(), QStringLiteral("idle"));
        QVERIFY(!s->busy());
        QCOMPARE(s->lastSyncedMs(), qint64(0));

        const int me = mock.count("GET", "/api/me");
        QSignalSpy changed(s, &RemoteSync::changed);
        s->syncNow();
        QCOMPARE(s->state(), QStringLiteral("syncing"));   // at once, before the core answered
        QVERIFY(s->busy());
        QTRY_COMPARE_WITH_TIMEOUT(s->state(), QStringLiteral("synced"), 10000);
        QVERIFY(s->lastSyncedMs() > 0);
        QVERIFY(s->error().isEmpty());
        QVERIFY(mock.count("GET", "/api/me") > me);
        QVERIFY(changed.count() >= 2);
        QCOMPARE(host->core->syncNow()->state(), QStringLiteral("synced"));
        QTRY_COMPARE(other->sync()->state(), QStringLiteral("synced"));      // every UI sees the one pass
        QCOMPARE(other->sync()->lastSyncedMs(), s->lastSyncedMs());

        // a failing server: error with its text, then Retry succeeds
        mock.forceStatus = 500;
        s->syncNow();
        QTRY_COMPARE_WITH_TIMEOUT(s->state(), QStringLiteral("error"), 10000);
        QVERIFY(!s->error().isEmpty());
        QTRY_COMPARE(other->sync()->state(), QStringLiteral("error"));
        mock.forceStatus = 0;
        s->syncNow();
        QCOMPARE(s->state(), QStringLiteral("syncing"));
        QTRY_COMPARE_WITH_TIMEOUT(s->state(), QStringLiteral("synced"), 10000);
        QVERIFY(s->error().isEmpty());

        // only the whitelisted command is reachable, and the state is read-only
        RawPeer raw(sockName);
        QTRY_VERIFY(raw.sock.state() == QLocalSocket::ConnectedState);
        raw.send({{"t", "hello"}, {"proto", kProtocol}, {"minProto", kMinProtocol}, {"visible", true}});
        QTRY_COMPARE(raw.count("synced"), 1);
        const int rejected = host->server->rejectedCommands();
        raw.send({{"t", "call"}, {"id", "2"}, {"o", "sync"}, {"m", "finishIfDone"}, {"a", QJsonArray{}}});   // not whitelisted
        raw.send({{"t", "set"}, {"id", "3"}, {"o", "sync"}, {"p", "state"}, {"v", "synced"}});               // not writable
        QTRY_COMPARE(raw.count("result"), 2);
        QCOMPARE(host->server->rejectedCommands() - rejected, 2);
    }

    // A signed-out core answers the command with an error even though the state did not change since the last push.
    void syncNowWhileSignedOutAnswersTheUi()
    {
        auto host = startHost("sno");
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        for (int i = 0; i < 2; ++i) {
            ui->sync()->syncNow();
            QTRY_COMPARE(ui->sync()->state(), QStringLiteral("error"));
            QVERIFY(!ui->sync()->error().isEmpty());
        }
        // without a core the UI fails the same way instead of showing "syncing" forever
        ui->stop();
        ui->sync()->syncNow();
        QCOMPARE(ui->sync()->state(), QStringLiteral("error"));
    }

    // The media buttons have no UI in the loop: the core asks a connected UI to convert (docs/sync.md "Play buttons").
    void theCoreAsksTheUiToConvertAnEbookPositionForAMediaButton()
    {
        auto host = startHost("cv");
        CrossFormatService *cross = host->core->cross();
        QVERIFY(cross->hasConverter());
        // nobody connected: refused at once, the core plays as before
        bool done = false, ok = true;
        cross->requestAudioPosition("book", "epubcfi(/6/2)", [&](bool o, double, const QString &) { done = true; ok = o; });
        QVERIFY(done);
        QVERIFY(!ok);

        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        QSignalSpy asked(ui->cross(), &RemoteCross::convertRequested);
        double sec = 0;
        QString chapter;
        done = false;
        cross->requestAudioPosition("book", "epubcfi(/6/2)", [&](bool o, double s, const QString &c) { done = true; ok = o; sec = s; chapter = c; });
        QTRY_COMPARE(asked.count(), 1);
        QCOMPARE(asked.first().at(1).toString(), QStringLiteral("book"));
        QCOMPARE(asked.first().at(2).toString(), QStringLiteral("epubcfi(/6/2)"));
        QVERIFY(asked.first().at(0).toString().startsWith("core:"));
        QVERIFY(!done);
        ui->cross()->convertAnswer(asked.first().at(0).toString(), true, 321.5, "Chapter 3");
        QTRY_VERIFY(done);
        QVERIFY(ok);
        QCOMPARE(sec, 321.5);
        QCOMPARE(chapter, QStringLiteral("Chapter 3"));
        // an answer for a tag the core does not know (or a second answer) is ignored
        ui->cross()->convertAnswer("core:999", true, 1.0, "x");
        ui->cross()->convertAnswer(asked.first().at(0).toString(), false, 0, "");
        QTest::qWait(100);
        QCOMPARE(host->server->rejectedCommands(), 0);
        // a UI that never answers: the core gives up after its timeout
        done = false;
        cross->requestAudioPosition("book", "epubcfi(/6/2)", [&](bool o, double, const QString &) { done = true; ok = o; }, 120);
        QTRY_VERIFY(done);
        QVERIFY(!ok);
    }

    void downloadsAndModelsReplicate()
    {
        MockAbs mock;
        auto host = startHost("a");
        signIn(*host, mock);
        auto ui = makeClient();
        ui->start();
        QTRY_VERIFY(ui->isConnected());
        QCOMPARE(ui->downloads()->count(), host->core->downloads()->count());
        QCOMPARE(ui->downloads()->stateOf("nope"), QString());
        QCOMPARE(ui->downloads()->ebookKey("a"), host->core->downloads()->ebookKey("a"));
        const auto uiRoles = ui->downloads()->model()->roleNames().values(), coreRoles = host->core->downloads()->model()->roleNames().values();
        QCOMPARE(QSet<QByteArray>(uiRoles.begin(), uiRoles.end()), QSet<QByteArray>(coreRoles.begin(), coreRoles.end()));
        ui->downloads()->setCacheLimitMB(321);
        QTRY_COMPARE(host->core->downloads()->cacheLimitMB(), 321);
    }
};

QTEST_GUILESS_MAIN(TstRemote)
#include "tst_remote.moc"
