// SPDX-License-Identifier: MIT
// QA: adversarial checks of the api layer. Cases marked BUG failed when written; see docs in the report.
#include "abs_client.h"
#include "session.h"
#include <QHostAddress>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

namespace {
// Records the raw request head of every connection and answers with a canned reply.
class Probe : public QObject {
public:
    QByteArray reply = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}";
    QList<QByteArray> heads;
    Probe()
    {
        connect(&srv, &QTcpServer::newConnection, this, [this] {
            while (auto *s = srv.nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, this, [this, s] {
                    heads << s->readAll();
                    s->write(reply);
                    s->disconnectFromHost();
                });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
        srv.listen(QHostAddress::LocalHost, 0);
    }
    quint16 port() const { return srv.serverPort(); }
    bool sawHeader(const QByteArray &h) const
    {
        for (const auto &x : heads)
            if (x.toLower().contains(h.toLower())) return true;
        return false;
    }
    QTcpServer srv;
};

class MemStore : public ITokenStore {
public:
    QHash<QString, QString> map;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(map.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { map.insert(a, t); cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { map.remove(a); cb({}); }
};
} // namespace

class TstQaNet : public QObject {
    Q_OBJECT
private slots:
    // BUG (security, high): a redirect to another origin must not carry the Authorization header.
    void redirectToOtherOriginDropsBearer()
    {
        Probe other;     // plays the attacker / third party
        Probe origin;
        origin.reply = "HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:" + QByteArray::number(other.port())
                       + "/api/libraries\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        AbsClient c;
        c.setServerUrl(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(origin.port())));
        c.setToken(QStringLiteral("SECRET-TOKEN-123"));
        c.fetchLibraries();
        QTRY_VERIFY_WITH_TIMEOUT(!origin.heads.isEmpty(), 5000);
        QTest::qWait(700);                      // time for a (wrongly) followed redirect to arrive
        QVERIFY2(!other.sawHeader("authorization"), "Bearer token forwarded to a different origin on redirect");
    }

    // BUG (security, medium): credentials typed into the server URL must never reach the settings file.
    void urlUserinfoNotPersisted()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("s.ini"), QSettings::IniFormat);
        MemStore store;
        Probe p;
        p.reply = "HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        Session s(nullptr, nullptr, &store, &settings);
        s.login(QStringLiteral("http://alice:hunter2@127.0.0.1:%1").arg(p.port()), "alice", "pw");
        QTRY_VERIFY(!s.busy());
        QVERIFY2(!s.serverUrl().contains("hunter2"), "password in serverUrl property (shown in UI)");
        settings.sync();
        QFile f(dir.filePath("s.ini"));
        if (f.open(QIODevice::ReadOnly))   // a failed login may persist nothing at all
            QVERIFY2(!f.readAll().contains("hunter2"), "password in plain-text settings file");
    }

    // A failed request must never echo the token, even if the server reflects it.
    void errorStringsNeverContainToken()
    {
        Probe p;
        p.reply = "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 38\r\nConnection: close\r\n\r\nbad Bearer SECRET-TOKEN-123 and more!!";
        AbsClient c;
        c.setServerUrl(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(p.port())));
        c.setToken(QStringLiteral("SECRET-TOKEN-123"));
        QSignalSpy sp(&c, &AbsClient::requestFailed);
        c.fetchLibraries();
        QTRY_COMPARE(sp.count(), 1);
        QVERIFY(!sp.first().at(1).toString().contains("SECRET-TOKEN-123"));
    }

    // Server address forms users actually type.
    void serverUrlForms_data()
    {
        QTest::addColumn<QString>("in");
        QTest::addColumn<QString>("cover");
        QTest::newRow("trailing slashes") << "http://h:1/abs///" << "http://h:1/abs/api/items/x/cover";
        QTest::newRow("ipv6") << "http://[::1]:13378" << "http://[::1]:13378/api/items/x/cover";
        QTest::newRow("no scheme") << "h.example:13378" << "https://h.example:13378/api/items/x/cover";
        QTest::newRow("query and fragment dropped") << "https://h/abs?x=1#f" << "https://h/abs/api/items/x/cover";
        QTest::newRow("whitespace") << "  https://h/abs/ " << "https://h/abs/api/items/x/cover";
    }
    void serverUrlForms()
    {
        QFETCH(QString, in);
        QFETCH(QString, cover);
        AbsClient c;
        c.setServerUrl(QUrl(in.trimmed()));
        QCOMPARE(c.coverUrl("x").toString(), cover);
    }

    // Media URL handed back by a server mounted under /abs must end up under /abs exactly once.
    void mediaUrlUnderSubpath()
    {
        AbsClient c;
        c.setServerUrl(QUrl("https://h/abs"));
        c.setToken("T");
        QCOMPARE(c.resolveMediaUrl(QUrl("/api/items/i/file/1")).toString(), QString("https://h/abs/api/items/i/file/1?token=T"));
        // BUG (low): a server that already includes its router base path gets it doubled.
        QCOMPARE(c.resolveMediaUrl(QUrl("/abs/api/items/i/file/1")).toString(), QString("https://h/abs/api/items/i/file/1?token=T"));
    }

    // An absolute media URL that points at a different host must not get our token appended.
    void tokenNotAppendedToForeignHost()
    {
        AbsClient c;
        c.setServerUrl(QUrl("https://h/abs"));
        c.setToken("T");
        const QUrl u = c.resolveMediaUrl(QUrl("https://cdn.example.org/a.mp3"));
        QVERIFY2(!u.toString().contains("token=T"), "token appended to a URL on another host");
    }

    // R3S-14: an absolute media URL is accepted only on the server's own origin (scheme, host and port)
    void mediaUrlMustBeOnTheServersOrigin()
    {
        AbsClient c;
        c.setServerUrl(QUrl("https://h:8443/abs"));
        c.setToken("T");
        QCOMPARE(c.resolveMediaUrl(QUrl("https://h:8443/abs/api/items/i/file/1")).toString(), QString("https://h:8443/abs/api/items/i/file/1?token=T"));
        QVERIFY(c.resolveMediaUrl(QUrl("http://h:8443/abs/api/items/i/file/1")).isEmpty());       // plain http for an https server
        QVERIFY(c.resolveMediaUrl(QUrl("https://h/abs/api/items/i/file/1")).isEmpty());           // another port
        QVERIFY(c.resolveMediaUrl(QUrl("https://other:8443/a.mp3")).isEmpty());                   // another host
        QVERIFY(c.resolveMediaUrl(QUrl("file:///etc/passwd")).isEmpty());
        QVERIFY(c.resolveMediaUrl(QUrl("content://media/external/audio/1")).isEmpty());
        QVERIFY(c.resolveMediaUrl(QUrl("udp://10.0.0.1:9999")).isEmpty());
        QVERIFY(c.resolveMediaUrl(QUrl("data:audio/mpeg;base64,AAAA")).isEmpty());
        AbsClient d;
        d.setServerUrl(QUrl("https://h"));
        QVERIFY(!d.resolveMediaUrl(QUrl("https://h:443/a.mp3")).isEmpty());                       // default port spelled out is the same origin
    }

    // BUG (correctness, high): the final close (position + listened time) is posted while the app quits.
    // Emulates main(): shutdown() fires the request, the event loop ends, objects are destroyed.
    void closeSurvivesImmediateQuit()
    {
        Probe p;
        {
            AbsClient c;
            c.setServerUrl(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(p.port())));
            c.setToken(QStringLiteral("T"));
            c.closeSession("s1", 123, 45);
            c.flushPending(2000);          // the fix: block briefly until in-flight requests finish
        }
        QTRY_VERIFY_WITH_TIMEOUT(!p.heads.isEmpty(), 3000);
        QVERIFY(p.heads.first().contains("/api/session/s1/close"));
    }

    // Sync / close failures are reported (so the UI/player can retry); at least the signal must fire.
    void syncFailureIsReported()
    {
        Probe p;
        p.reply = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        AbsClient c;
        c.setServerUrl(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(p.port())));
        QSignalSpy sp(&c, &AbsClient::requestFailed);
        c.syncSession("s1", 10, 5);
        QTRY_COMPARE(sp.count(), 1);
        QCOMPARE(sp.first().at(0).toString(), QString("sync"));
    }
};

QTEST_MAIN(TstQaNet)
#include "tst_net.moc"
