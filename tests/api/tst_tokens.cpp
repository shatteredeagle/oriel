// SPDX-License-Identifier: MIT
// A token that rotates while the app runs: the stream relay and cover requests must use the new one.
#include "abs_client.h"
#include "cover_cache.h"
#include "mock_server.h"
#include "stream_proxy.h"
#include <QSignalSpy>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

class TstTokens : public QObject {
    Q_OBJECT
private slots:
    void rotationReachesRelayAndCovers()
    {
        MockAbs srv;
        srv.refreshTokenValue = "R1";
        srv.nextAccess = "ACCESS-2";
        srv.validToken = "ACCESS-2";                       // the client still holds the old one
        AbsClient c;
        c.setServerUrl(srv.url());
        c.setToken(MockAbs::kToken);
        c.setRefreshToken("R1");

        StreamProxy proxy;
        proxy.setTokenProvider([&c] { return c.token(); });
        QVERIFY(proxy.start());
        const QUrl real(srv.url().toString() + QStringLiteral("/api/items/x/file/1.mp3?token=") + QString::fromLatin1(MockAbs::kToken));
        const QUrl w = proxy.wrap(real);                   // made before the rotation
        QVERIFY(c.coverUrl("x").toString().contains(MockAbs::kToken));

        QSignalSpy rotated(&c, &AbsClient::tokenRefreshed);
        c.fetchMe();                                       // 401, refresh, retry
        QTRY_COMPARE(rotated.count(), 1);
        QCOMPARE(c.token(), QStringLiteral("ACCESS-2"));
        QVERIFY(c.coverUrl("x").toString().contains(QStringLiteral("token=ACCESS-2")));

        // the relay swaps the new token into the URL it made before
        srv.seen.clear();
        srv.forceStatus = 200;
        srv.forceBody = "0123456789";
        QTcpSocket s;
        s.connectToHost(w.host(), quint16(w.port()));
        QVERIFY(s.waitForConnected(2000));
        s.write("GET " + w.path().toLatin1() + " HTTP/1.1\r\nHost: x\r\n\r\n");
        QByteArray got;
        QTRY_VERIFY_WITH_TIMEOUT((got += s.readAll(), got.contains("0123456789")), 5000);
        QVERIFY(srv.seen.last().path.contains("token=ACCESS-2"));
        QVERIFY(!srv.seen.last().path.contains(MockAbs::kToken));
        QVERIFY(!w.toString().contains(QStringLiteral("ACCESS-2")));

        // a cover fetch goes out with the new bearer token (the mock refuses anything else)
        srv.forceStatus = 0;
        QTemporaryDir dir;
        CoverCache cache(&c, dir.path());
        QSignalSpy got2(&c, &AbsClient::coverFetched);
        c.fetchCover("x");
        QTRY_COMPARE(got2.count(), 1);
        QCOMPARE(srv.seen.last().headers.value("authorization"), QByteArray("Bearer ACCESS-2"));
    }
};
QTEST_MAIN(TstTokens)
#include "tst_tokens.moc"
