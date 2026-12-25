// SPDX-License-Identifier: MIT
#include "mock_server.h"
#include "session.h"
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

// In-memory stand-in for the keychain.
class MemStore : public ITokenStore {
public:
    QHash<QString, QString> map;
    bool failWrites = false;
    int failReads = 0;   // the next N reads fail like a locked wallet (an error, not "no entry")
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override
    {
        if (failReads > 0) { --failReads; return cb({}, "token vault JNI error"); }
        cb(map.value(a), {});
    }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override
    {
        if (failWrites) return cb("no keychain");
        map.insert(a, t); cb({});
    }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { map.remove(a); cb({}); }
};

class TstSession : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    MockAbs *srv = nullptr;
    MemStore store;
    QSettings *settings = nullptr;
    QString token() const { return QString::fromLatin1(MockAbs::kToken); }
    void enterGatewayMode()
    {
        RequestGate::instance().setGatewayHost(srv->url().host());
        RequestGate::instance().setGatewaySession(QStringLiteral("gw-session-for-tests-0123456789"), QDateTime::currentSecsSinceEpoch() + 3600);
    }
    void storeStaleSession()
    {
        settings->setValue("server/url", srv->url().toString());
        settings->setValue("server/username", "alice");
        store.map.insert("alice@" + srv->url().toString(), "stale-token");
    }
private slots:
    void init()
    {
        srv = new MockAbs(this);
        store.map.clear(); store.failWrites = false; store.failReads = 0;
        settings = new QSettings(dir.filePath("s.ini"), QSettings::IniFormat, this);
        settings->clear();
    }
    void cleanup() { delete settings; delete srv; RequestGate::instance().resetForTest(); }

    void loginStoresTokenInStoreNotSettings()
    {
        Session s(nullptr, nullptr, &store, settings);
        QSignalSpy sp(&s, &Session::changed);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QVERIFY(s.busy());
        QTRY_VERIFY(s.loggedIn());
        QVERIFY(!s.busy());
        QCOMPARE(s.username(), QString("alice"));
        QCOMPARE(store.map.size(), 1);
        QCOMPARE(store.map.values().first(), token());
        // nothing secret on disk
        settings->sync();
        QFile f(dir.filePath("s.ini"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(!f.readAll().contains(MockAbs::kToken));
        QVERIFY(!f.fileName().isEmpty());
    }
    // ABS 2.26+: the refresh token is kept next to the access token, survives a restart, and an expired access token
    // is refreshed silently on the next start (no sign-out).
    void refreshTokenIsStoredAndUsedAfterRestart()
    {
        srv->loginReturnsTokens = true;
        srv->refreshTokenValue = "REFRESH-1";
        {
            Session s(nullptr, nullptr, &store, settings);
            s.login(srv->url().toString(), "alice", MockAbs::kPassword);
            QTRY_VERIFY(s.loggedIn());
        }
        QCOMPARE(store.map.size(), 2);
        QVERIFY(store.map.values().contains("REFRESH-1"));
        srv->validToken = "ACCESS-2";                    // the stored access token has expired meanwhile
        Session again(nullptr, nullptr, &store, settings);
        again.restore();
        QTRY_VERIFY(again.loggedIn());
        QCOMPARE(again.client()->token(), QStringLiteral("ACCESS-2"));
        QVERIFY(store.map.values().contains("ACCESS-2"));   // the new token was saved for the next start
        again.logout();
        QVERIFY(store.map.isEmpty());
    }
    void loginFailureSetsError()
    {
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", "wrong");
        QTRY_VERIFY(!s.busy());
        QVERIFY(!s.loggedIn());
        QVERIFY(!s.error().isEmpty());
        QVERIFY(store.map.isEmpty());
        QVERIFY(!settings->contains("server/username"));
    }
    void loginRejectsEmptyFields()
    {
        Session s(nullptr, nullptr, &store, settings);
        s.login("", "", "");
        QVERIFY(!s.loggedIn() && !s.busy() && !s.error().isEmpty());
        QCOMPARE(srv->seen.size(), 0);
    }
    void keychainUnavailableStillLogsInWithWarning()
    {
        store.failWrites = true;
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        QVERIFY(!s.error().isEmpty());
        QVERIFY(!s.error().contains(token()));
    }
    void restoreAfterRestart()
    {
        {
            Session s(nullptr, nullptr, &store, settings);
            s.login(srv->url().toString(), "alice", MockAbs::kPassword);
            QTRY_VERIFY(s.loggedIn());
        }
        srv->seen.clear();
        Session s2(nullptr, nullptr, &store, settings);
        QVERIFY(!s2.loggedIn());
        s2.restore();
        QTRY_VERIFY(s2.loggedIn());
        QCOMPARE(s2.username(), QString("alice"));
        QCOMPARE(srv->count("GET", "/api/me"), 1);
        QCOMPARE(srv->last().headers.value("authorization"), QByteArray("Bearer ") + MockAbs::kToken);
    }
    // R2-4: an unreadable store is "cannot check yet", not "signed out": retried by itself, never the raw store error.
    void restoreWithAnUnreadableStoreRetriesAndThenSignsIn()
    {
        {
            Session s(nullptr, nullptr, &store, settings);
            s.login(srv->url().toString(), "alice", MockAbs::kPassword);
            QTRY_VERIFY(s.loggedIn());
        }
        store.failReads = 2;   // the wallet is locked for the first two reads
        Session s2(nullptr, nullptr, &store, settings);
        s2.setStoreRetryBaseMs(20);
        s2.restore();
        QTRY_VERIFY_WITH_TIMEOUT(s2.loggedIn(), 5000);
        QCOMPARE(s2.username(), QString("alice"));
        QVERIFY(!store.map.isEmpty());   // nothing was deleted
    }
    void restoreWithAStoreThatStaysUnreadableOffersTryAgain()
    {
        {
            Session s(nullptr, nullptr, &store, settings);
            s.login(srv->url().toString(), "alice", MockAbs::kPassword);
            QTRY_VERIFY(s.loggedIn());
        }
        store.failReads = 100;
        Session s2(nullptr, nullptr, &store, settings);
        s2.setStoreRetryBaseMs(10);
        s2.restore();
        QTRY_VERIFY_WITH_TIMEOUT(!s2.busy() && s2.ready(), 5000);
        QVERIFY(!s2.loggedIn());
        QVERIFY(s2.error().contains("password store"));
        QVERIFY(!s2.error().contains("JNI"));
        QVERIFY(s2.error().contains("tries again"));
        QVERIFY(!store.map.isEmpty());       // the stored sign-in is untouched
        store.failReads = 0;
        s2.restore();                         // the Try again button
        QTRY_VERIFY(s2.loggedIn());
    }
    void restoreWithRevokedTokenSignsOut()
    {
        settings->setValue("server/url", srv->url().toString());
        settings->setValue("server/username", "alice");
        store.map.insert("alice@" + srv->url().toString(), "stale-token");
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(!s.loggedIn());
        QVERIFY(!s.error().isEmpty());
        QVERIFY(store.map.isEmpty());
    }
    // C1: a refresh that fails for network / 5xx / 429 reasons is not a sign-out; the stored credentials stay.
    void restoreWithFailingRefreshKeepsCredentials_data()
    {
        QTest::addColumn<int>("status");
        QTest::newRow("503") << 503;
        QTest::newRow("429") << 429;
        QTest::newRow("500") << 500;
    }
    void restoreWithFailingRefreshKeepsCredentials()
    {
        QFETCH(int, status);
        srv->loginReturnsTokens = true;
        srv->refreshTokenValue = "REFRESH-1";
        {
            Session s(nullptr, nullptr, &store, settings);
            s.login(srv->url().toString(), "alice", MockAbs::kPassword);
            QTRY_VERIFY(s.loggedIn());
        }
        QCOMPARE(store.map.size(), 2);
        srv->validToken = "ACCESS-2";        // the stored access token expired
        srv->refreshStatus = status;         // and the refresh endpoint is down / throttled
        Session again(nullptr, nullptr, &store, settings);
        again.restore();
        QTRY_VERIFY(!again.busy());
        QVERIFY(again.loggedIn());           // kept: the server is merely unreachable for now
        QCOMPARE(store.map.size(), 2);       // both tokens still stored
        QVERIFY(store.map.values().contains("REFRESH-1"));
    }
    // ... while a refresh the server refuses (401) is a real sign-out that deletes the stored credentials.
    void restoreWithRefusedRefreshSignsOut()
    {
        srv->loginReturnsTokens = true;
        srv->refreshTokenValue = "REFRESH-1";
        {
            Session s(nullptr, nullptr, &store, settings);
            s.login(srv->url().toString(), "alice", MockAbs::kPassword);
            QTRY_VERIFY(s.loggedIn());
        }
        srv->validToken = "ACCESS-2";
        srv->refreshTokenValue = "REFRESH-OTHER";   // the stored refresh token is no longer valid
        Session again(nullptr, nullptr, &store, settings);
        again.restore();
        QTRY_VERIFY(!again.busy());
        QVERIFY(!again.loggedIn());
        QVERIFY(store.map.isEmpty());
    }
    // C3: a 401 that is not recognisably Audiobookshelf's (proxy, WAF, captive portal) signs out in memory only.
    void restoreWithProxy401KeepsStoredToken()
    {
        settings->setValue("server/url", srv->url().toString());
        settings->setValue("server/username", "alice");
        store.map.insert("alice@" + srv->url().toString(), token());
        srv->expressHeader = false;
        srv->forceStatus = 401;
        srv->htmlOnError = true;
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(!s.loggedIn());
        QVERIFY(!s.error().isEmpty());
        QCOMPARE(store.map.size(), 1);       // the token is still in the keychain
        // the next start, with the proxy fixed, signs in again
        srv->forceStatus = 0;
        srv->expressHeader = true;
        Session s2(nullptr, nullptr, &store, settings);
        s2.restore();
        QTRY_VERIFY(s2.loggedIn());
    }
    // ---- Behind the Oriel gateway (the phone's setup): the Worker drops x-return-tokens / x-refresh-token and strips X-Powered-By ----
    // The refresh token only comes back as the refresh_token cookie; it is stored, survives a restart, and an expired access
    // token is renewed on the next start through the cookie (rotated each time) instead of showing the sign-in form.
    void gatewayRefreshTokenFromCookieSurvivesRestart()
    {
        enterGatewayMode();
        srv->behindWorker = true;
        srv->absCookieSemantics = true;
        srv->loginReturnsTokens = true;
        srv->rotateRefresh = true;
        srv->refreshTokenValue = "REFRESH-1";
        {
            Session s(nullptr, nullptr, &store, settings);
            s.login(srv->url().toString(), "alice", MockAbs::kPassword);
            QTRY_VERIFY(s.loggedIn());
        }
        const QString acct = "alice@" + srv->url().toString();
        QCOMPARE(store.map.value(acct + "#refresh"), QStringLiteral("REFRESH-1"));
        srv->validToken = "ACCESS-2";                    // an hour later: the stored access token has expired
        Session again(nullptr, nullptr, &store, settings);
        again.restore();
        QTRY_VERIFY(!again.busy());
        QVERIFY2(again.loggedIn(), qPrintable(again.error()));
        QCOMPARE(again.client()->token(), QStringLiteral("ACCESS-2"));
        QCOMPARE(srv->refreshes, 1);
        bool cookieSent = false;
        for (const auto &r : srv->seen) if (r.path == "/auth/refresh") cookieSent = r.headers.value("cookie").contains("refresh_token=REFRESH-1");
        QVERIFY2(cookieSent, "the refresh token went as the cookie the Worker forwards");
        QCOMPARE(store.map.value(acct), QStringLiteral("ACCESS-2"));
        QCOMPARE(store.map.value(acct + "#refresh"), QStringLiteral("REFRESH-2"));   // the rotated one, read from Set-Cookie
        // and once more: the rotated token works on the following start
        srv->nextAccess = "ACCESS-3";
        srv->validToken = "ACCESS-X";
        Session third(nullptr, nullptr, &store, settings);
        third.restore();
        QTRY_VERIFY(!third.busy());
        QVERIFY(third.loggedIn());
        QCOMPARE(third.client()->token(), QStringLiteral("ACCESS-3"));
    }
    // An expired session with no refresh token (what installs signed in before this fix hold): Audiobookshelf's 401 through the
    // Worker has no X-Powered-By, but it is still recognised as Audiobookshelf's: "session expired", not "a proxy or sign-in page".
    void gatewayAbs401WithoutRefreshTokenIsASessionExpiry()
    {
        enterGatewayMode();
        srv->behindWorker = true;
        storeStaleSession();
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(!s.loggedIn());
        QCOMPARE(s.error(), QStringLiteral("Your session expired. Sign in again."));
        QVERIFY(store.map.isEmpty());
        QCOMPARE(s.serverUrl(), srv->url().toString());   // the sign-in form is filled with these
        QCOMPARE(s.username(), QStringLiteral("alice"));
    }
    // The Worker's own refusal (X-Oriel-Gateway-Error) is about the device session, not the Audiobookshelf token: nothing is deleted.
    void gatewayWorkerRefusalKeepsTheSession()
    {
        enterGatewayMode();
        storeStaleSession();
        srv->forceStatus = 401;
        srv->forceBody = "{\"error\":\"no_session\"}";
        srv->allResponseHeaders = "X-Oriel-Gateway-Error: no_session\r\nCache-Control: no-store\r\n";
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QCOMPARE(store.map.size(), 1);
        QVERIFY(s.error() != QStringLiteral("Your session expired. Sign in again."));
    }
    // Without the gateway and without X-Powered-By (a tunnel or CDN that strips it): passport's bare "Unauthorized" is Audiobookshelf's.
    void abs401WithoutPoweredByIsRecognisedByItsBody()
    {
        srv->expressHeader = false;
        storeStaleSession();
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(!s.loggedIn());
        QCOMPARE(s.error(), QStringLiteral("Your session expired. Sign in again."));
        QVERIFY(store.map.isEmpty());
    }
    void absAuthFailureClassification()
    {
        using H = QList<QPair<QByteArray, QByteArray>>;
        QVERIFY(AbsClient::isAbsAuthFailure(401, H{{"X-Powered-By", "Express"}}, "<html>x</html>", false));
        QVERIFY(AbsClient::isAbsAuthFailure(401, {}, "Unauthorized", false));
        QVERIFY(AbsClient::isAbsAuthFailure(401, {}, "Unauthorized", true));          // through the Worker: Audiobookshelf's own body
        QVERIFY(!AbsClient::isAbsAuthFailure(401, {}, "<html>sign in</html>", true)); // ... a Cloudflare page is not (R3S-7)
        QVERIFY(!AbsClient::isAbsAuthFailure(403, {}, "Unauthorized", true));
        QVERIFY(!AbsClient::isAbsAuthFailure(401, {}, "<html>sign in</html>", false));
        QVERIFY(!AbsClient::isAbsAuthFailure(401, H{{"WWW-Authenticate", "Basic realm=x"}}, "Unauthorized", false));   // a Basic-auth proxy
        QVERIFY(!AbsClient::isAbsAuthFailure(200, H{{"X-Powered-By", "Express"}}, "", true));
        QCOMPARE(AbsClient::refreshCookieIn(H{{"Set-Cookie", "a=1; Path=/\nrefresh_token=RT-9; Path=/; HttpOnly"}}), QStringLiteral("RT-9"));
        QCOMPARE(AbsClient::refreshCookieIn(H{{"Content-Type", "x"}}), QString());
    }
    // The saved address and user are there from the start, before restore() has answered (the sign-in form may already be up).
    void savedAddressIsKnownBeforeRestoreAnswers()
    {
        storeStaleSession();
        Session s(nullptr, nullptr, &store, settings);
        QCOMPARE(s.serverUrl(), srv->url().toString());
        QCOMPARE(s.username(), QStringLiteral("alice"));
        QVERIFY(!s.ready());
    }
    // C4: one random id per install, kept with the settings; the real version and a device name go to the server.
    void deviceIdIsRandomPersistedAndSent()
    {
        QString first;
        {
            Session s(nullptr, nullptr, &store, settings);
            first = settings->value("device/id").toString();
            QVERIFY(first.size() >= 16);
            QVERIFY(first != "oriel");
            QCOMPARE(s.client()->deviceId(), first);
            s.login(srv->url().toString(), "alice", MockAbs::kPassword);
            QTRY_VERIFY(s.loggedIn());
            s.client()->startSession("li_fixture_threefile");
            QTRY_VERIFY(srv->count("POST", "/api/items/li_fixture_threefile/play") >= 1);
            const QJsonObject dev = QJsonDocument::fromJson(srv->last().body).object().value("deviceInfo").toObject();
            QCOMPARE(dev.value("deviceId").toString(), first);
            QVERIFY(dev.value("clientVersion").toString() != "0.1");
            QVERIFY(!dev.value("clientVersion").toString().isEmpty());
            QVERIFY(!dev.value("deviceName").toString().isEmpty());
        }
        Session again(nullptr, nullptr, &store, settings);                  // a restart keeps it
        QCOMPARE(again.client()->deviceId(), first);
        QTemporaryDir other;
        QSettings s2(other.filePath("o.ini"), QSettings::IniFormat);        // another install gets another
        Session second(nullptr, nullptr, &store, &s2);
        QVERIFY(second.client()->deviceId() != first);
    }
    void restoreWithServerDownKeepsSession()
    {
        settings->setValue("server/url", "http://127.0.0.1:1");
        settings->setValue("server/username", "alice");
        store.map.insert("alice@http://127.0.0.1:1", token());
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(s.loggedIn());
        QVERIFY(!s.error().isEmpty());
        QCOMPARE(store.map.size(), 1);
    }
    void restoreWithNothingStored()
    {
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QVERIFY(!s.loggedIn() && !s.busy());
    }
    // R2-7: a 401 that survives the refresh, while running, ends the session in memory only.
    void expiredWhileRunningSignsOutAndKeepsTheForm()
    {
        srv->loginReturnsTokens = true;
        srv->refreshTokenValue = "REFRESH-1";
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        QSignalSpy expired(&s, &Session::sessionExpired);
        srv->validToken = "REVOKED-ELSEWHERE";
        srv->refreshTokenValue = "OTHER";               // the refresh token is refused too
        s.client()->fetchMe();
        QTRY_VERIFY(!s.loggedIn());
        QCOMPARE(expired.count(), 1);
        QCOMPARE(s.error(), QStringLiteral("Your session expired. Sign in again."));
        QVERIFY(!s.error().contains(QStringLiteral("proxy")));
        QVERIFY(!s.client()->hasToken());
        QCOMPARE(s.username(), QStringLiteral("alice"));                           // prefilled
        QCOMPARE(settings->value("server/username").toString(), QStringLiteral("alice"));
        QCOMPARE(settings->value("server/url").toString(), srv->url().toString());
        QVERIFY(store.map.isEmpty());                                              // the dead credentials only
    }
    void expiredLegacyTokenWithoutRefreshAlsoSignsOut()
    {
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        srv->validToken = "NEW";
        s.client()->fetchMe();
        QTRY_VERIFY(!s.loggedIn());
    }
    void notAbsOrTransientFailuresDoNotSignOut()
    {
        srv->loginReturnsTokens = true;
        srv->refreshTokenValue = "REFRESH-1";
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        QSignalSpy expired(&s, &Session::sessionExpired);
        QSignalSpy failed(s.client(), &AbsClient::requestFailed);
        srv->forceStatus = 403;                          // one resource refused: not an expiry
        s.client()->fetchMe();
        QTRY_COMPARE(failed.count(), 1);
        srv->forceStatus = 401; srv->expressHeader = false;   // a proxy's 401
        s.client()->fetchMe();
        QTRY_COMPARE(failed.count(), 2);
        srv->forceStatus = 0; srv->expressHeader = true;
        srv->validToken = "ROTATED"; srv->refreshStatus = 503;   // refresh could not be completed
        s.client()->fetchMe();
        QTRY_COMPARE(failed.count(), 3);
        QVERIFY(s.loggedIn());
        QCOMPARE(expired.count(), 0);
        QVERIFY(s.client()->hasToken());
        QCOMPARE(store.map.size(), 2);
    }
    // R3S-7: a 403 or a 401 page that Cloudflare itself makes on the gateway hostname (no X-Oriel-Gateway-Error, HTML) is "cannot check now".
    void gatewayCloudflareBlockKeepsStoredTokens_data()
    {
        QTest::addColumn<int>("status");
        QTest::newRow("403") << 403;
        QTest::newRow("401") << 401;
    }
    void gatewayCloudflareBlockKeepsStoredTokens()
    {
        QFETCH(int, status);
        enterGatewayMode();
        srv->behindWorker = true;
        storeStaleSession();
        store.map.insert("alice@" + srv->url().toString() + "#refresh", "RT");
        srv->forceStatus = status;
        srv->htmlOnError = true;
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(!s.loggedIn());
        QCOMPARE(store.map.size(), 2);
        QVERIFY(s.error() != QStringLiteral("Your session expired. Sign in again."));
    }
    // ... and so is a 403 from Audiobookshelf itself: it is not an expiry.
    void restoreWith403KeepsStoredTokens()
    {
        storeStaleSession();
        srv->forceStatus = 403;
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(!s.loggedIn());
        QCOMPARE(store.map.size(), 1);
    }
    // R3S-12
    void logoutEndsTheServerSessionAndForgetsTheCookie()
    {
        srv->loginReturnsTokens = true;
        srv->refreshTokenValue = "REFRESH-1";
        srv->allResponseHeaders = "Set-Cookie: refresh_token=OLD-ACCOUNT; Path=/\r\n";
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        s.client()->fetchMe();
        QTRY_VERIFY(srv->seen.last().path.startsWith("/api/me"));
        QVERIFY(srv->seen.last().headers.value("cookie").contains("OLD-ACCOUNT"));   // the jar does hold it
        s.logout();
        QTRY_COMPARE(srv->logouts, 1);
        QCOMPARE(srv->logoutRefresh, QByteArray("REFRESH-1"));
        QVERIFY(srv->logoutBody.contains("REFRESH-1"));
        srv->allResponseHeaders.clear();
        srv->seen.clear();
        s.login(srv->url().toString(), "bob", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        QVERIFY(!srv->seen.isEmpty());
        QCOMPARE(srv->seen.first().path, QByteArray("/login"));
        QVERIFY2(srv->seen.first().headers.value("cookie").isEmpty(), "the next account's login carried the previous refresh cookie");
    }
    void aRefreshThatAnswersAfterSignOutIsDropped()
    {
        srv->loginReturnsTokens = true;
        srv->refreshTokenValue = "REFRESH-1";
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        QSignalSpy refreshed(s.client(), &AbsClient::tokenRefreshed);
        srv->validToken = "EXPIRED-NOW";
        srv->replyDelayMs = 300;
        s.client()->fetchMe();
        auto sawRefresh = [this] { for (const SeenRequest &r : srv->seen) if (r.path == "/auth/refresh") return true; return false; };
        QTRY_VERIFY(sawRefresh());
        s.logout();                                  // the refresh is still out
        QTest::qWait(900);
        QCOMPARE(refreshed.count(), 0);
        QVERIFY(!s.client()->hasToken());
        QVERIFY(s.client()->refreshToken().isEmpty());
        QVERIFY(store.map.isEmpty());                // nothing of the old account was written back
    }
    // R3S-5: the Access service token belongs to one host.
    void accessTokenIsBoundToItsHost()
    {
        const QString id = QStringLiteral("abcdefgh12345678.access"), secret = QStringLiteral("sssssssssssssss1");
        srv->requireCfId = id.toLatin1();
        srv->requireCfSecret = secret.toLatin1();
        store.map.insert("oriel:cf-access", id + ":" + secret);   // saved by an older version: no host recorded
        settings->setValue("server/url", srv->url().toString());
        settings->setValue("server/username", "alice");
        store.map.insert("alice@" + srv->url().toString(), token());
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(s.loggedIn());
        QCOMPARE(settings->value("access/host").toString(), QStringLiteral("127.0.0.1"));   // adopted by the saved server
        QVERIFY(s.remoteAccessConfigured());
        // A sign-in at another address never carries it (only the host name differs; the mock answers on both).
        srv->seen.clear();
        const QString other = QStringLiteral("http://localhost:%1").arg(srv->url().port());
        s.login(other, "bob", MockAbs::kPassword);
        QTRY_VERIFY(!s.busy());
        QVERIFY(!srv->seen.isEmpty());
        for (const SeenRequest &r : srv->seen) {
            QVERIFY(!r.headers.contains("cf-access-client-id"));
            QVERIFY(!r.headers.contains("cf-access-client-secret"));
        }
        QVERIFY(!s.remoteAccessError().isEmpty());
        QCOMPARE(RequestGate::instance().accessHost(), QStringLiteral("127.0.0.1"));
        QVERIFY(RequestGate::instance().headersFor(QUrl(other)).isEmpty());
    }
    void accessTokenOfAnotherServerIsNotLoaded()
    {
        store.map.insert("oriel:cf-access", "abcdefgh12345678.access:sssssssssssssss1");
        settings->setValue("access/host", "elsewhere.example");
        storeStaleSession();
        Session s(nullptr, nullptr, &store, settings);
        s.restore();
        QTRY_VERIFY(!s.busy());
        QVERIFY(!s.remoteAccessConfigured());
        QCOMPARE(store.map.value("oriel:cf-access"), QStringLiteral("abcdefgh12345678.access:sssssssssssssss1"));   // kept for that server
    }
    // A token typed on the form before the first sign-in binds to the address that sign-in uses.
    void freshAccessTokenBindsToTheSignInAddress()
    {
        Session s(nullptr, nullptr, &store, settings);
        s.setRemoteAccess(QStringLiteral("abcdefgh12345678.access"), QStringLiteral("sssssssssssssss1"));
        QVERIFY(RequestGate::instance().accessHost().isEmpty());
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        QCOMPARE(RequestGate::instance().accessHost(), QStringLiteral("127.0.0.1"));
        QCOMPARE(settings->value("access/host").toString(), QStringLiteral("127.0.0.1"));
    }
    void logoutClearsEverything()
    {
        Session s(nullptr, nullptr, &store, settings);
        s.login(srv->url().toString(), "alice", MockAbs::kPassword);
        QTRY_VERIFY(s.loggedIn());
        s.logout();
        QVERIFY(!s.loggedIn());
        QVERIFY(store.map.isEmpty());
        QVERIFY(!s.client()->hasToken());
        QVERIFY(!settings->contains("server/username"));
    }
};
QTEST_MAIN(TstSession)
#include "tst_session.moc"
