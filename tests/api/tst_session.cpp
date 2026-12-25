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
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(map.value(a), {}); }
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
private slots:
    void init()
    {
        srv = new MockAbs(this);
        store.map.clear(); store.failWrites = false;
        settings = new QSettings(dir.filePath("s.ini"), QSettings::IniFormat, this);
        settings->clear();
    }
    void cleanup() { delete settings; delete srv; }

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
