// SPDX-License-Identifier: MIT
// The core IPC contract (docs/mobile/ipc-protocol.md): an OrielCore hosted by CoreServer and the UI-side CoreClient proxies
// over a real local socket, with the mock ABS server and the fake audio output. Core and client share this test's event
// loop (the contract is the socket, not the thread), which keeps the mock server and the fake output single-threaded.
#include "core_client.h"
#include "core_server.h"
#include "fakes.h"
#include "mock_server.h"
#include <QCoreApplication>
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

    struct Host {                 // one core plus its server
        abptest::FakeOutput out;
        QSettings *settings = nullptr, *sessionSettings = nullptr;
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
        o.tokenStore = &store;
        o.settings = h->settings;
        o.sessionSettings = h->sessionSettings;
        o.downloadsDir = dir.filePath(tag + "-data");
        o.coversDir = dir.filePath(tag + "-covers");
        o.mediaSession = false;
        o.player.tickIntervalMs = 0;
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
    void cleanup() { QLocalServer::removeServer(sockName); store.tokens.clear(); }

    void signInAndLibraryReplica()
    {
        MockAbs mock;
        auto host = startHost("a");
        auto ui = makeClient();
        QVERIFY(!ui->isConnected());
        ui->start();
        QTRY_VERIFY(ui->isConnected());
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
        QTRY_COMPARE(ui->player()->positionSec(), host->core->player()->positionSec());

        ui->setVisible(false);
        QTRY_VERIFY(!host->server->anyClientVisible());
        const int f1 = host->server->positionFrames();
        for (int i = 0; i < 10; ++i) { host->out.advance(250); host->core->player()->tick(); QTest::qWait(5); }
        QCOMPARE(host->server->positionFrames(), f1);
        QVERIFY(server.count() >= 2);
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
