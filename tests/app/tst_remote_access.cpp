// SPDX-License-Identifier: MIT
// Remote access through Cloudflare Access (docs/remote-access.md): the service token headers on every request family,
// never to a foreign host, never in a log or a settings file, and the gateway's refusal handled as "offline" (no sign-out,
// no refresh, no retry storm). A fake gateway (the mock server with requireCfId) refuses any request that lacks the headers.
#include "abs_client.h"
#include "bookbridge_client.h"
#include "download_manager.h"
#include "abs_item_source.h"
#include "fake_socketio.h"
#include "mock_server.h"
#include "realtime_client.h"
#include "request_gate.h"
#include "session.h"
#include "stream_proxy.h"
#include <QDirIterator>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

namespace {
const QString kId = QStringLiteral("0a1b2c3d4e5f.access");
const QString kSecret = QStringLiteral("f00dfacecafe0123456789abcdef-SECRET");

struct MemoryStore : ITokenStore {
    QHash<QString, QString> tokens;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(tokens.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { tokens.insert(a, t); cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { tokens.remove(a); cb({}); }
};

// One book whose track and cover live on the mock server (what AbsItemSource would plan, minus the Audiobookshelf paths).
class FileSource : public IDownloadSource {
public:
    explicit FileSource(const QUrl &base) : m_base(base) {}
    void requestPlan(const QString &id) override
    {
        QTimer::singleShot(0, this, [this, id] {
            DownloadPlan p;
            p.bookId = id; p.title = "T"; p.author = "A";
            p.coverUrl = QUrl(m_base.toString() + QStringLiteral("/dl/cover"));
            PlanTrack t;
            t.track.index = 1; t.track.durationSec = 10; t.track.mime = "audio/mpeg";
            t.track.url = QUrl(m_base.toString() + QStringLiteral("/dl/1.mp3"));
            t.sizeBytes = 0; t.fileName = "p.mp3";
            p.tracks.push_back(t);
            emit planReady(p);
        });
    }
    void authorize(QNetworkRequest &) const override {}
private:
    QUrl m_base;
};

QStringList g_log;
void captureHandler(QtMsgType, const QMessageLogContext &, const QString &msg) { g_log << msg; }
} // namespace

class TstRemoteAccess : public QObject {
    Q_OBJECT
    MockAbs *mock = nullptr;

    RequestGate &gate() { return RequestGate::instance(); }
    bool allCarryHeaders() const
    {
        for (const SeenRequest &r : mock->seen)
            if (r.headers.value("cf-access-client-id") != kId.toLatin1() || r.headers.value("cf-access-client-secret") != kSecret.toLatin1()) return false;
        return !mock->seen.isEmpty();
    }
private slots:
    void init()
    {
        gate().resetForTest();
        mock = new MockAbs(this);
        mock->requireCfId = kId.toLatin1();
        mock->requireCfSecret = kSecret.toLatin1();
        gate().setServerHost(QStringLiteral("127.0.0.1"));
        gate().setAccess({kId, kSecret});
    }
    void cleanup() { delete mock; mock = nullptr; gate().resetForTest(); }

    // ---------------------------------------------------------------- parsing
    void parsesTheAcceptedForms()
    {
        QString err;
        CfAccess a = CfAccess::parse(QStringLiteral("  abc.access:s3cret  "), {}, &err);
        QVERIFY(a.valid()); QCOMPARE(a.id, QStringLiteral("abc.access")); QCOMPARE(a.secret, QStringLiteral("s3cret"));
        a = CfAccess::parse(QStringLiteral("abc.access"), QStringLiteral("  s3cret "), &err);
        QVERIFY(a.valid()); QCOMPARE(a.secret, QStringLiteral("s3cret"));
        const CfAccess round = CfAccess::parse(CfAccess::share({QStringLiteral("x.access"), QStringLiteral("y:z")}));
        QVERIFY(round.valid()); QCOMPARE(round.id, QStringLiteral("x.access")); QCOMPARE(round.secret, QStringLiteral("y:z"));   // the secret may contain ':'
        const QByteArray json = QByteArrayLiteral("{\"id\":\"j.access\",\"secret\":\"k\"}");
        a = CfAccess::parse(QStringLiteral("oriel-access://") + QString::fromLatin1(json.toBase64()));          // standard base64 with padding, JSON body
        QVERIFY(a.valid()); QCOMPARE(a.id, QStringLiteral("j.access"));
        QCOMPARE(CfAccess::parse(CfAccess::share({kId, kSecret})).idTail(), QStringLiteral("4e5f"));              // ".access" is not part of the hint
    }
    void refusesWhatCouldNotBeAHeader()
    {
        QString err;
        for (const QString &bad : {QString(), QStringLiteral("only-an-id"), QStringLiteral("a:"), QStringLiteral(":b"), QStringLiteral("a b:c"), QStringLiteral("a:b\r\nX-Evil: 1"),
                                   QStringLiteral("oriel-access://%%%"), QStringLiteral("a:bé")}) {
            err.clear();
            QVERIFY2(!CfAccess::parse(bad, {}, &err).valid(), qPrintable(bad));
            QVERIFY2(!err.isEmpty(), qPrintable(bad));
        }
    }

    // ---------------------------------------------------------------- headers on every request family
    void absClientRequestsAllCarryTheToken()
    {
        AbsClient c;
        c.setServerUrl(mock->url());
        QSignalSpy login(&c, &AbsClient::loginSucceeded);
        c.login(QStringLiteral("alice"), QString::fromLatin1(MockAbs::kPassword));    // the login request itself, no token yet
        QTRY_COMPARE(login.count(), 1);
        c.setToken(QString::fromLatin1(MockAbs::kToken));
        c.ping();
        c.fetchLibraries();
        c.fetchMe();
        c.pullProgress();
        c.fetchItems(QStringLiteral("lib1"));
        c.fetchItemDetail(QStringLiteral("li_fixture_threefile"));
        c.startSession(QStringLiteral("li_fixture_threefile"));
        c.fetchCover(QStringLiteral("li_fixture_threefile"), 200);
        c.fetchEbook(QStringLiteral("li_fixture_threefile"));
        c.saveEbookProgress(QStringLiteral("li_fixture_threefile"), QStringLiteral("epubcfi(/6/2)"), 0.2);
        c.createBookmark(QStringLiteral("li_fixture_threefile"), 12, QStringLiteral("b"));
        c.fetchProgressFor(QStringLiteral("li_fixture_threefile"));
        AudioUpload up; up.bookId = QStringLiteral("li_fixture_threefile"); up.positionSec = 5; up.durationSec = 100; up.listenedSec = 5; up.sessionId = QStringLiteral("s1");
        c.uploadAudioPosition(up);
        c.syncSession(QStringLiteral("ses_1"), 3, 1);
        c.closeSession(QStringLiteral("ses_1"), 3, 1);
        c.flushPending(5000);
        QVERIFY(mock->seen.size() >= 14);
        QCOMPARE(mock->gatewayHits, 0);
        QVERIFY(allCarryHeaders());
    }
    void tokenRefreshCarriesThemToo()
    {
        mock->refreshTokenValue = "REFRESH-1";
        mock->validToken = "ACCESS-OLD-REJECTED";   // the client's token is stale: 401 -> POST /auth/refresh -> retry
        mock->nextAccess = "ACCESS-2";
        AbsClient c;
        c.setServerUrl(mock->url());
        c.setToken(QStringLiteral("STALE"));
        c.setRefreshToken(QStringLiteral("REFRESH-1"));
        QSignalSpy refreshed(&c, &AbsClient::tokenRefreshed);
        QSignalSpy libs(&c, &AbsClient::librariesReady);
        c.fetchLibraries();
        QTRY_COMPARE(libs.count(), 1);
        QCOMPARE(refreshed.count(), 1);
        QVERIFY(mock->count("POST", "/auth/refresh") == 1);
        QCOMPARE(mock->gatewayHits, 0);
        QVERIFY(allCarryHeaders());
    }
    void downloadsCarryThem()
    {
        QTemporaryDir dir;
        AbsItemSource src(makeNam(this));
        src.setServerUrl(mock->url());
        src.setToken(QString::fromLatin1(MockAbs::kToken));
        DownloadManager dm(&src, dir.path());
        dm.setMinFreeBytes(0);
        dm.enqueue(QStringLiteral("li_fixture_threefile"));
        QTRY_VERIFY(mock->count("GET", "/api/items/li_fixture_threefile") >= 1);   // the plan request (the fixture has no file route to follow)
        QCOMPARE(mock->gatewayHits, 0);
        QVERIFY(allCarryHeaders());
    }
    void downloadTransfersCarryThem()
    {
        QTemporaryDir dir;
        FileSource src(mock->url());
        DownloadManager dm(&src, dir.path());
        dm.setMinFreeBytes(0);
        dm.enqueue(QStringLiteral("dl1"));
        QTRY_VERIFY_WITH_TIMEOUT(mock->count("GET", "/dl/1.mp3") >= 1, 8000);   // the track transfer (the mock then answers 401: no bearer, which is fine here)
        QCOMPARE(mock->gatewayHits, 0);
        QVERIFY(allCarryHeaders());
    }
    void bookBridgeCarriesThem()
    {
        BookBridgeClient bb;
        bb.configure(mock->url(), QStringLiteral("reader"), QStringLiteral("pw"));    // also registers the host with the gate
        bb.fetchManifest();
        bb.fetchWordMap(QStringLiteral("li_fixture_threefile"));
        bb.syncNow(QStringLiteral("li_fixture_threefile"));
        QTRY_VERIFY(mock->seen.size() >= 3);
        QTest::qWait(100);
        QCOMPARE(mock->gatewayHits, 0);
        QVERIFY(allCarryHeaders());
    }
    void realtimeHandshakeCarriesThem()
    {
        FakeSocketIo fake;
        gate().setServerHost(fake.httpUrl().host());
        AbsClient c;
        c.setServerUrl(fake.httpUrl());
        c.setToken(QStringLiteral("GOOD"));
        RealtimeClient rt(&c);
        rt.start();
        QTRY_VERIFY(rt.isOnline());
        QCOMPARE(fake.lastRequest.rawHeader("CF-Access-Client-Id"), kId.toLatin1());
        QCOMPARE(fake.lastRequest.rawHeader("CF-Access-Client-Secret"), kSecret.toLatin1());
    }
    void streamRelayCarriesThemAndTheRange()
    {
        mock->forceStatus = 200;                // answered before the bearer check; the point is what reached the server
        mock->forceBody = "0123456789";
        StreamProxy proxy;
        QVERIFY(proxy.start());
        const QUrl real(mock->url().toString() + QStringLiteral("/api/items/x/file/1.mp3?token=T"));
        QVERIFY(StreamProxy::needed(real));
        QVERIFY(!StreamProxy::needed(QUrl(QStringLiteral("http://other.example.com/a"))));
        const QUrl w = proxy.wrap(real);
        QCOMPARE(w.host(), QStringLiteral("127.0.0.1"));
        QVERIFY(!w.toString().contains(QStringLiteral("token")));          // the real url never reaches the player
        QTcpSocket s;
        s.connectToHost(w.host(), quint16(w.port()));
        QVERIFY(s.waitForConnected(2000));
        s.write("GET " + w.path().toLatin1() + " HTTP/1.1\r\nHost: x\r\nRange: bytes=2-5\r\n\r\n");
        QByteArray got;
        QTRY_VERIFY_WITH_TIMEOUT((got += s.readAll(), got.contains("0123456789")), 5000);
        QVERIFY(got.startsWith("HTTP/1.1 200"));
        QCOMPARE(mock->last().headers.value("range"), QByteArray("bytes=2-5"));
        QVERIFY(allCarryHeaders());
    }
    void everyManagerIsGatedAndTheQmlFactoryToo()
    {
        QNetworkAccessManager *n = makeNam();
        QVERIFY(dynamic_cast<GatedNam *>(n));
        QNetworkReply *r = n->get(QNetworkRequest(QUrl(mock->url().toString() + QStringLiteral("/ping"))));
        QSignalSpy done(r, &QNetworkReply::finished);
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(allCarryHeaders());
        delete n;
    }
    void headersOnlyGoToTheServersHosts()
    {
        gate().setServerHost(QStringLiteral("abs.example.com"));
        gate().setExtraHost(QStringLiteral("bridge.other.net"));
        QVERIFY(gate().allows(QStringLiteral("abs.example.com")));
        QVERIFY(!gate().allows(QStringLiteral("API.Example.com")));         // a sibling name never gets the credential
        QVERIFY(!gate().allows(QStringLiteral("other.example.com")));
        QVERIFY(gate().allows(QStringLiteral("bridge.other.net")));         // the ebook server
        QVERIFY(!gate().allows(QStringLiteral("evil.com")));
        QVERIFY(!gate().allows(QStringLiteral("example.com.evil.com")));
        QVERIFY(!gate().allows(QStringLiteral("cloudflareaccess.com")));
        QVERIFY(gate().headersFor(QUrl(QStringLiteral("https://evil.com/x"))).isEmpty());
        QCOMPARE(gate().headersFor(QUrl(QStringLiteral("https://abs.example.com/x"))).size(), 2);
        gate().setServerHost(QStringLiteral("192.168.1.5"));                  // an address matches only itself
        QVERIFY(!gate().allows(QStringLiteral("192.168.1.6")));
        QNetworkRequest req(QUrl(QStringLiteral("https://evil.com/")));
        gate().apply(req);
        QVERIFY(!req.hasRawHeader("CF-Access-Client-Secret"));
    }

    void sharedSuffixHostsNeverGetTheToken()
    {
        gate().setServerHost(QStringLiteral("books.example.co.uk"));
        QVERIFY(gate().allows(QStringLiteral("books.example.co.uk")));
        QVERIFY(!gate().allows(QStringLiteral("evil.co.uk")));
        QVERIFY(!gate().allows(QStringLiteral("other.example.co.uk")));
        gate().setServerHost(QStringLiteral("me.duckdns.org"));
        QVERIFY(!gate().allows(QStringLiteral("you.duckdns.org")));
        QVERIFY(gate().headersFor(QUrl(QStringLiteral("https://you.duckdns.org/x"))).isEmpty());
        QCOMPARE(gate().headersFor(QUrl(QStringLiteral("https://me.duckdns.org/x"))).size(), 2);
    }
    // R3S-14: the gate matches the origin, not only the host name
    void headersGoOnlyToThePinnedOrigin()
    {
        gate().setServerOrigin(QUrl(QStringLiteral("https://abs.example.com")));
        QCOMPARE(gate().headersFor(QUrl(QStringLiteral("https://abs.example.com/x"))).size(), 2);
        QCOMPARE(gate().headersFor(QUrl(QStringLiteral("https://abs.example.com:443/x"))).size(), 2);
        QVERIFY(gate().headersFor(QUrl(QStringLiteral("http://abs.example.com/x"))).isEmpty());          // plain http on the same name
        QVERIFY(gate().headersFor(QUrl(QStringLiteral("https://abs.example.com:8443/x"))).isEmpty());    // another port
        QVERIFY(gate().headersFor(QUrl(QStringLiteral("ftp://abs.example.com/x"))).isEmpty());
        gate().setServerOrigin(QUrl(QStringLiteral("http://nas.lan:13378")));
        QCOMPARE(gate().headersFor(QUrl(QStringLiteral("http://nas.lan:13378/x"))).size(), 2);
        QVERIFY(gate().headersFor(QUrl(QStringLiteral("http://nas.lan:80/x"))).isEmpty());
        QVERIFY(gate().headersFor(QUrl(QStringLiteral("http://nas.lan/x"))).isEmpty());
        gate().setGatewayHost(QStringLiteral("gw.example.com"), QStringLiteral("https"), -1);
        gate().setGatewaySession(QStringLiteral("0123456789abcdef0123456789abcdef"), 4102444800);
        bool sessionOnHttps = false;
        for (const auto &h : gate().headersFor(QUrl(QStringLiteral("https://gw.example.com/x")))) sessionOnHttps |= h.first == "X-Oriel-Session";
        QVERIFY(gate().headersFor(QUrl(QStringLiteral("http://gw.example.com/x"))).isEmpty());   // never in clear text
        Q_UNUSED(sessionOnHttps);
    }

    // R3S-3: a cover (or any request without its own redirect policy) is never redirected out of its origin with the credentials
    void aCoverRedirectedToAnotherHostCarriesNothing()
    {
        MockAbs other;
        other.forceStatus = 200;
        mock->redirectTo = other.url().toString().replace(QStringLiteral("127.0.0.1"), QStringLiteral("localhost")).toUtf8() + "/redirected-cover.png";
        QNetworkAccessManager *n = makeNam();
        QNetworkReply *r = n->get(QNetworkRequest(QUrl(mock->url().toString() + QStringLiteral("/api/items/x/cover"))));
        QSignalSpy done(r, &QNetworkReply::finished);
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 5000);
        QVERIFY(r->error() != QNetworkReply::NoError);       // the redirect was refused
        QCOMPARE(other.seen.size(), 0);                        // nothing reached the other host, so no headers either
        QVERIFY(!mock->seen.isEmpty());
        delete n;
    }
    void aCoverRedirectedToAnotherPortCarriesNothing()
    {
        MockAbs other;                             // same host name, another port
        other.forceStatus = 200;
        mock->redirectTo = other.url().toString().toUtf8() + "/c.png";
        QNetworkAccessManager *n = makeNam();
        QNetworkReply *r = n->get(QNetworkRequest(QUrl(mock->url().toString() + QStringLiteral("/api/items/x/cover"))));
        QSignalSpy done(r, &QNetworkReply::finished);
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 5000);
        QCOMPARE(other.seen.size(), 0);
        delete n;
    }

    void streamRelayRefusesACrossHostRedirect()
    {
        MockAbs other;                           // a second origin: another port is another origin for the same-host guard
        other.forceStatus = 200;
        mock->redirectTo = other.url().toString().toUtf8() + "/other";
        StreamProxy proxy;
        QVERIFY(proxy.start());
        const QUrl w = proxy.wrap(QUrl(mock->url().toString() + QStringLiteral("/api/items/x/file/1.mp3")));
        QTcpSocket s;
        s.connectToHost(w.host(), quint16(w.port()));
        QVERIFY(s.waitForConnected(2000));
        s.write("GET " + w.path().toLatin1() + " HTTP/1.1\r\nHost: x\r\n\r\n");
        QByteArray got;
        QTRY_VERIFY_WITH_TIMEOUT((got += s.readAll(), got.startsWith("HTTP/1.1 502")), 5000);
        QCOMPARE(other.seen.size(), 0);          // the redirect was not followed: no request, so no forwarded headers
        QVERIFY(mock->seen.size() >= 1);
    }

    // ---------------------------------------------------------------- the gateway says no
    void accessHeaderOnASuccessIsNotARefusal()
    {
        QVERIFY(!RequestGate::isGatewayRefusal(200, {{"CF-Access-Authenticated-User-Email", "a@b.c"}}));
        QVERIFY(!RequestGate::isGatewayRefusal(404, {{"CF-Access-Domain", "abs.example.com"}}));
        QVERIFY(RequestGate::isGatewayRefusal(403, {{"CF-Access-Domain", "abs.example.com"}}));
        QVERIFY(RequestGate::isGatewayRefusal(302, {{"CF-Access-Domain", "abs.example.com"}}));
    }
    void blockedMessageFollowsTheGatewayPhase()
    {
        QCOMPARE(RequestGate::blockedMessage(), QString::fromLatin1(RequestGate::kBlockedMessage));
        QVERIFY(!gate().gatewayUnpaired());
        gate().setGatewayHost(QStringLiteral("gw.example.com"));
        QVERIFY(gate().gatewayUnpaired());
        QCOMPARE(RequestGate::blockedMessage(), QString::fromLatin1(RequestGate::kGatewayUnpairedMessage));
        QCOMPARE(RequestGate::blockedMessage(), QStringLiteral("This server needs the owner's approval before you can sign in."));
        gate().setGatewaySession(QStringLiteral("0123456789abcdef0123"), 4102444800LL);
        QVERIFY(!gate().gatewayUnpaired());
        QCOMPARE(RequestGate::blockedMessage(), QString::fromLatin1(RequestGate::kBlockedMessage));
    }
    void loginAtAnUnpairedGatewayExplainsPairing()
    {
        gate().setAccess({});
        mock->requireCfId.clear();
        mock->forceStatus = 401;                     // the Worker's own refusal: 401 with its error code header
        mock->allResponseHeaders = "X-Oriel-Gateway-Error: no_session\r\n";
        gate().setGatewayHost(mock->url().host());   // the mock's host plays the gateway; no session yet
        AbsClient c;
        c.setServerUrl(mock->url());
        QSignalSpy failed(&c, &AbsClient::loginFailed);
        c.login(QStringLiteral("alice"), QString::fromLatin1(MockAbs::kPassword));
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(failed.at(0).at(0).toString(), QString::fromLatin1(RequestGate::kGatewayUnpairedMessage));
    }
    // R2-5 / U2: a never-paired user types an address and presses Sign In. Nothing sets the gateway host by hand: the refusal's own
    // X-Oriel-Gateway-Error header makes the gate treat the address as a gateway, the error is the gateway sentence, and the pairing
    // request starts by itself (the user already pressed Sign In).
    void firstSignInAtAnUnpairedGatewayStartsThePairing()
    {
        gate().setAccess({});
        mock->requireCfId.clear();
        mock->forceStatus = 401;
        mock->allResponseHeaders = "X-Oriel-Gateway-Error: no_session\r\n";
        MemoryStore store;
        QTemporaryDir dir;
        QSettings settings(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        Session s(nullptr, nullptr, &store, &settings);
        QVERIFY(!gate().gatewayMode());
        QVERIFY(!s.gateway()->paired());
        QSignalSpy detected(&gate(), &RequestGate::gatewayDetected);
        s.login(mock->url().toString(), QStringLiteral("alice"), QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(!s.busy());
        QCOMPARE(s.error(), QString::fromLatin1(RequestGate::kGatewayUnpairedMessage));
        QVERIFY(!s.loggedIn());
        QCOMPARE(detected.count(), 1);
        QCOMPARE(detected.at(0).at(0).toString(), mock->url().toString());
        QCOMPARE(gate().gatewayHost(), mock->url().host());
        QVERIFY(gate().gatewayUnpaired());
        // the pairing request went out to the same address without a second tap
        QTRY_VERIFY(mock->count("POST", "/pair/start") >= 1);
        const QJsonObject st = QJsonDocument::fromJson(s.gatewayJson().toUtf8()).object();
        QCOMPARE(st.value("url").toString(), mock->url().toString());
        QVERIFY(st.value("phase").toString() != QLatin1String("none"));
        // a second Sign In neither re-detects nor restarts the request
        const int starts = mock->count("POST", "/pair/start");
        s.login(mock->url().toString(), QStringLiteral("alice"), QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(!s.busy());
        QCOMPARE(detected.count(), 1);
        QCOMPARE(mock->count("POST", "/pair/start"), starts);
    }
    void otherRefusalsDoNotStartAPairing()
    {
        gate().setAccess({});
        mock->requireCfId.clear();
        mock->forceStatus = 401;
        mock->allResponseHeaders = "X-Oriel-Gateway-Error: device_revoked\r\n";   // not the never-paired marker
        MemoryStore store;
        QTemporaryDir dir;
        QSettings settings(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        Session s(nullptr, nullptr, &store, &settings);
        s.login(mock->url().toString(), QStringLiteral("alice"), QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(!s.busy());
        QVERIFY(!gate().gatewayMode());
        QCOMPARE(mock->count("POST", "/pair/start"), 0);
    }
    void signatureTable()
    {
        using P = QList<QNetworkReply::RawHeaderPair>;
        const P cf{{"Server", "cloudflare"}};
        const P cfExpress{{"Server", "cloudflare"}, {"X-Powered-By", "Express"}};
        QVERIFY(RequestGate::isGatewayRefusal(403, cf));
        QVERIFY(RequestGate::isGatewayRefusal(401, cf));
        QVERIFY(RequestGate::isGatewayRefusal(401, {{"CF-Access-Domain", "abs.example.com"}}));
        QVERIFY(RequestGate::isGatewayRefusal(302, {{"Location", "https://team.cloudflareaccess.com/cdn-cgi/access/login/x"}}));
        QVERIFY(RequestGate::isGatewayRefusal(0, {}, QUrl(QStringLiteral("https://team.cloudflareaccess.com/login"))));   // redirect refused, reply aborted
        QVERIFY(!RequestGate::isGatewayRefusal(401, cfExpress));      // Audiobookshelf's own 401 seen through the edge: a real sign-out
        QVERIFY(!RequestGate::isGatewayRefusal(401, {}));
        QVERIFY(!RequestGate::isGatewayRefusal(200, cf));
        QVERIFY(!RequestGate::isGatewayRefusal(404, cf));
    }
    void missingTokenIsOfflineNotSignedOut_data()
    {
        QTest::addColumn<int>("mode");
        QTest::newRow("bare cloudflare 401") << 0;
        QTest::newRow("cf-access header") << 1;
        QTest::newRow("302 to cloudflareaccess.com") << 2;
    }
    void missingTokenIsOfflineNotSignedOut()
    {
        QFETCH(int, mode);
        mock->gatewayHeaders = mode == 1;
        mock->gatewayRedirect = mode == 2;
        mock->refreshTokenValue = "REFRESH-1";
        gate().setAccess({});                       // no token configured: the edge refuses
        AbsClient c;
        c.setServerUrl(mock->url());
        c.setToken(QString::fromLatin1(MockAbs::kToken));
        c.setRefreshToken(QStringLiteral("REFRESH-1"));
        QSignalSpy failed(&c, &AbsClient::requestFailed);
        QSignalSpy blocked(&gate(), &RequestGate::blockedChanged);
        c.fetchLibraries();
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(failed.at(0).at(1).toString(), QString::fromLatin1(RequestGate::kBlockedMessage));
        QCOMPARE(failed.at(0).at(2).toBool(), false);                         // not authFailed: the user stays signed in
        QVERIFY(gate().blocked());
        QCOMPARE(blocked.count(), 1);
        QCOMPARE(mock->count("POST", "/auth/refresh"), 0);                    // a refresh would hit the same wall
        QCOMPARE(c.refreshToken(), QStringLiteral("REFRESH-1"));              // and the refresh token is kept

        // back-off: while held, requests fail at once without touching the network
        const int hits = mock->gatewayHits;
        c.fetchMe();
        c.fetchLibraries();
        QTRY_COMPARE(failed.count(), 3);
        QCOMPARE(mock->gatewayHits, hits);
        QCOMPARE(failed.at(2).at(2).toBool(), false);

        // a new token ends it at once
        gate().setAccess({kId, kSecret});
        QVERIFY(!gate().blocked());
        QSignalSpy libs(&c, &AbsClient::librariesReady);
        c.fetchLibraries();
        QTRY_COMPARE(libs.count(), 1);
        QVERIFY(!gate().blocked());
    }
    void anOriginsOwn401BehindTheEdgeStillMeansSignedOut()
    {
        mock->requireCfId.clear();
        mock->allResponseHeaders = "Server: cloudflare\r\nX-Powered-By: Express\r\n";
        AbsClient c;
        c.setServerUrl(mock->url());
        c.setToken(QStringLiteral("WRONG"));
        QSignalSpy failed(&c, &AbsClient::requestFailed);
        c.fetchLibraries();
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(failed.at(0).at(2).toBool(), true);
        QVERIFY(!gate().blocked());
    }
    void sessionStaysSignedInAndRecoversWhenTheTokenIsSaved()
    {
        gate().setAccess({});
        MemoryStore store;
        QTemporaryDir dir;
        QSettings settings(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        const QString acct = QStringLiteral("alice@") + mock->url().toString();
        settings.setValue("server/url", mock->url().toString());
        settings.setValue("server/username", "alice");
        store.tokens.insert(acct, QString::fromLatin1(MockAbs::kToken));
        Session s(nullptr, nullptr, &store, &settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(s.loggedIn());                                                // not signed out
        QVERIFY(s.remoteAccessBlocked());
        QCOMPARE(s.error(), QString::fromLatin1(RequestGate::kBlockedMessage));
        QCOMPARE(store.tokens.value(acct), QString::fromLatin1(MockAbs::kToken));   // the Audiobookshelf token is untouched

        QSignalSpy changed(&s, &Session::accessChanged);
        s.setRemoteAccess(kId + QLatin1Char(':') + kSecret);
        QVERIFY(s.remoteAccessConfigured());
        QCOMPARE(s.remoteAccessHint(), QStringLiteral("4e5f"));
        QVERIFY(!s.remoteAccessBlocked());
        QVERIFY(!changed.isEmpty());
        QCOMPARE(store.tokens.value(QStringLiteral("oriel:cf-access")), kId + QLatin1Char(':') + kSecret);   // in the secure store

        // the secret is nowhere in the plain settings
        settings.sync();
        for (const QString &k : settings.allKeys()) QVERIFY2(!settings.value(k).toString().contains(kSecret), qPrintable(k));
        QFile f(settings.fileName());
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(!f.readAll().contains(kSecret.toUtf8()));

        // a fresh start reads it back before the first request
        gate().setAccess({});
        Session again(nullptr, nullptr, &store, &settings);
        again.restore();
        QTRY_VERIFY(again.loggedIn());
        QVERIFY(again.remoteAccessConfigured());
        QTRY_VERIFY(!again.remoteAccessBlocked());
        again.clearRemoteAccess();
        QVERIFY(!again.remoteAccessConfigured());
        QVERIFY(store.tokens.value(QStringLiteral("oriel:cf-access")).isEmpty());
    }
    void aBadTokenIsRefusedWithAReason()
    {
        MemoryStore store;
        QTemporaryDir dir;   // never the real oriel/oriel settings of whoever runs the tests
        QSettings settings(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        Session s(nullptr, nullptr, &store, &settings);
        s.setRemoteAccess(QStringLiteral("just-an-id"));
        QVERIFY(!s.remoteAccessError().isEmpty());
        QVERIFY(store.tokens.isEmpty());
    }
    void realtimeBacksOffWhileBlocked()
    {
        FakeSocketIo fake;
        gate().setServerHost(fake.httpUrl().host());
        AbsClient c;
        c.setServerUrl(fake.httpUrl());
        c.setToken(QStringLiteral("GOOD"));
        RealtimeClient rt(&c);
        rt.setBackoff(30, 60);
        rt.setBlockedBackoff(900);
        rt.start();
        QTRY_VERIFY(rt.isOnline());
        gate().setBlockedForTest(true);
        fake.dropClients();
        QTest::qWait(500);                       // unblocked it would have been back within ~100 ms
        QCOMPARE(fake.connections, 1);
        gate().setAccess({kId, kSecret});        // a new token clears the state; the pending retry still fires on its own timer
        QTRY_COMPARE_WITH_TIMEOUT(fake.connections, 2, 3000);
    }

    // ---------------------------------------------------------------- the secret stays out of logs
    void logsNeverShowTheSecret()
    {
        const QtMessageHandler before = qInstallMessageHandler(captureHandler);
        installRedactingLogHandler();                         // chains in front of the capture
        g_log.clear();
        qInfo("sent CF-Access-Client-Secret: %s and id=%s", qPrintable(kSecret), qPrintable(kId));
        qWarning("error text with the raw secret %s inside", qPrintable(kSecret));
        qInfo("header form cf-access-client-id=other.access cf-access-client-secret=zzz");
        qWarning("QML Image: Error transferring http://abs.example/api/items/x/cover?token=URLTOK-9 - server replied: Not Found");
        AbsClient c;
        QVERIFY(!c.scrub(QStringLiteral("boom ") + kSecret + QLatin1Char(' ') + kId).contains(kSecret));
        QVERIFY(!c.scrub(QStringLiteral("boom ") + kId).contains(kId));
        // a failing request's logged/printed error text
        mock->requireCfId.clear();
        c.setServerUrl(mock->url());
        c.setToken(QStringLiteral("T"));
        QSignalSpy failed(&c, &AbsClient::requestFailed);
        mock->forceStatus = 500;
        mock->forceBody = "internal " + kSecret.toUtf8();     // a server that echoes the secret back must not get it into the UI text
        c.fetchLibraries();
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(!failed.at(0).at(1).toString().contains(kSecret));
        const QString all = g_log.join('\n');
        QVERIFY2(!all.contains(kSecret), qPrintable(all));
        QVERIFY2(!all.contains(kId), qPrintable(all));
        QVERIFY2(!all.contains(QStringLiteral("zzz")), qPrintable(all));
        QVERIFY2(!all.contains(QStringLiteral("URLTOK-9")), qPrintable(all));
        QVERIFY(all.contains(QStringLiteral("<redacted>")));
        qInstallMessageHandler(before);
    }

    // R3S-8: tokens in urls and key=value text (a failed cover Image prints the whole url) never reach a sink.
    void tokensInUrlsAreRedacted()
    {
        const QString all = redactLogText(QStringLiteral("QML Image: Error transferring http://abs.example:13378/api/items/li_1/cover?width=64&token=TOK-SECRET-1 - server replied: Not Found\n"
            "GET https://u:pw@abs.example/audiobookshelf/api/me?access_token=TOK-SECRET-2&x=1 failed\n"
            "auth Bearer TOK-SECRET-3 and refresh_token=TOK-SECRET-4 and apikey=TOK-SECRET-5"));
        for (const char *t : {"TOK-SECRET-1", "TOK-SECRET-2", "TOK-SECRET-3", "TOK-SECRET-4", "TOK-SECRET-5", "pw@"})
            QVERIFY2(!all.contains(QLatin1String(t)), qPrintable(all));
        QVERIFY(all.contains(QStringLiteral("abs.example")));   // the host stays: it says what failed
        QVERIFY(!redactLogText(QStringLiteral("http://h/a/b?c=d")).contains(QStringLiteral("/a/b")));
    }
    // R3S-5 at the gate: a token bound to a host is sent there (and to the BookBridge host) only.
    void boundAccessTokenGoesToItsHostOnly()
    {
        gate().setServerHost(QStringLiteral("other.example"));   // the app is now pointed at another address
        gate().setExtraHost(QStringLiteral("bb.example"));
        gate().setAccess({kId, kSecret}, QStringLiteral("127.0.0.1"));
        QVERIFY(gate().headersFor(QUrl(QStringLiteral("http://other.example/x"))).isEmpty());
        QVERIFY(!gate().headersFor(QUrl(QStringLiteral("http://bb.example/x"))).isEmpty());
        gate().setServerHost(QStringLiteral("127.0.0.1"));
        QVERIFY(!gate().headersFor(QUrl(QStringLiteral("http://127.0.0.1/x"))).isEmpty());
    }

    // ---------------------------------------------------------------- nothing builds a request around the gate
    void noManagerOrSocketIsCreatedOutsideTheGate()
    {
        const QString root = QStringLiteral(ABP_SOURCE_DIR);
        QStringList bad;
        QDirIterator it(root, {QStringLiteral("*.cpp"), QStringLiteral("*.h"), QStringLiteral("*.mm")}, QDir::Files, QDirIterator::Subdirectories);
        int scanned = 0;
        while (it.hasNext()) {
            const QString path = it.next();
            if (path.endsWith(QLatin1String("request_gate.h"))) continue;       // makeNam itself
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) continue;
            ++scanned;
            const QString text = QString::fromUtf8(f.readAll());
            if (text.contains(QRegularExpression(QStringLiteral("new\\s+QNetworkAccessManager\\b"))) ||
                text.contains(QRegularExpression(QStringLiteral("\\bQNetworkAccessManager\\s+\\w+\\s*[;({]"))))      // a stack one
                bad << path + QStringLiteral(": a bare QNetworkAccessManager (use abp::makeNam)");
            if (text.contains(QStringLiteral("new QWebSocket")) && !text.contains(QStringLiteral("applyExtraHeaders")))
                bad << path + QStringLiteral(": a QWebSocket without the gate headers on its handshake");
            if (text.contains(QStringLiteral("QNetworkRequest req")) && text.contains(QRegularExpression(QStringLiteral("\\bQTcpSocket\\b"))) && false)
                bad << path;
        }
        QVERIFY(scanned > 50);
        // Java side: every HTTP client is the one ExoPlayer factory, and it gets the Access properties.
        QDirIterator j(QStringLiteral(ABP_JAVA_DIR), {QStringLiteral("*.java")}, QDir::Files, QDirIterator::Subdirectories);
        while (j.hasNext()) {
            const QString path = j.next();
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) continue;
            const QString text = QString::fromUtf8(f.readAll());
            const bool sameOriginSource = path.endsWith(QLatin1String("/SafeHttp.java")) || path.endsWith(QLatin1String("/SameOriginDataSource.java"));
            if (!sameOriginSource && text.contains(QRegularExpression(QStringLiteral("HttpURLConnection|OkHttp|HttpsURLConnection|new\\s+URL\\s*\\("))))
                bad << path + QStringLiteral(": its own HTTP client; it would miss the Access headers");
            if ((text.contains(QStringLiteral("DefaultHttpDataSource.Factory")) || text.contains(QStringLiteral("new SameOriginDataSource.Factory"))) && !text.contains(QStringLiteral("UrlAuth.requestProperties")))
                bad << path + QStringLiteral(": a data source factory without the Access properties");
        }
        QVERIFY2(bad.isEmpty(), qPrintable(bad.join('\n')));
    }
};

QTEST_GUILESS_MAIN(TstRemoteAccess)
#include "tst_remote_access.moc"
