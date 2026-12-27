// SPDX-License-Identifier: MIT
// ServerProbe (src/api/server_probe.h): what is at the address, before any sign-in. Mock servers on 127.0.0.1: a real-looking
// Audiobookshelf (MockAbs), the fake Oriel gateway, and a canned server for the answers a proxy, Cloudflare Access or a dead app give.
// Not covered here: a real gateway (tests/app/tst_gateway_live.cpp needs wrangler and is opt-in) and a real Cloudflare Access.
#include "fake_gateway.h"
#include "mock_server.h"
#include "request_gate.h"
#include "server_probe.h"
#include <QSignalSpy>
#include <QtTest>

using namespace abp;

namespace {
// One canned answer per "METHOD path"; anything not listed answers 404 plain text. `silent`: accept and never answer.
class Canned : public QObject {
public:
    struct Ans { int status = 200; QByteArray headers, body; };
    explicit Canned(QObject *parent = nullptr) : QObject(parent)
    {
        connect(&m_srv, &QTcpServer::newConnection, this, [this] {
            while (auto *s = m_srv.nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, this, [this, s] { onData(s); });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
        m_srv.listen(QHostAddress::LocalHost, 0);
    }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(m_srv.serverPort()); }
    QMap<QString, Ans> answers;
    bool silent = false;
    QStringList seen;
private:
    void onData(QTcpSocket *s)
    {
        const QByteArray in = s->readAll();
        const int hdrEnd = in.indexOf("\r\n\r\n");
        if (hdrEnd < 0) return;
        const QList<QByteArray> rl = in.left(in.indexOf("\r\n")).split(' ');
        const QString key = QString::fromLatin1(rl.value(0) + " " + rl.value(1));
        seen << key;
        if (silent) return;
        Ans a;
        a.status = 404; a.body = "Not found";
        if (answers.contains(key)) a = answers.value(key);
        s->write("HTTP/1.1 " + QByteArray::number(a.status) + " X\r\n" + a.headers + "Content-Length: " + QByteArray::number(a.body.size()) +
                 "\r\nConnection: close\r\n\r\n" + a.body);
        s->disconnectFromHost();
    }
    QTcpServer m_srv;
};
}

Q_DECLARE_METATYPE(abp::ProbeResult)

class TstProbe : public QObject {
    Q_OBJECT
    QNetworkAccessManager *nam = nullptr;
    ServerProbe *probe = nullptr;
    ProbeResult run(const QString &address, int timeoutMs = 3000)
    {
        QSignalSpy spy(probe, &ServerProbe::finished);
        probe->setTimeoutMs(timeoutMs);
        probe->start(address);
        if (spy.isEmpty()) spy.wait(8000);
        return spy.isEmpty() ? ProbeResult() : spy.first().first().value<ProbeResult>();
    }
    static Canned::Ans ans(int status, const QByteArray &headers, const QByteArray &body) { Canned::Ans a; a.status = status; a.headers = headers; a.body = body; return a; }
private slots:
    void init()
    {
        RequestGate::instance().resetForTest();
        nam = makeNam(this);
        probe = new ServerProbe(nam, this);
        qRegisterMetaType<abp::ProbeResult>();
    }
    void cleanup() { delete probe; delete nam; probe = nullptr; nam = nullptr; }

    void direct_audiobookshelf()
    {
        MockAbs abs;
        const ProbeResult r = run(abs.url().toString());
        QCOMPARE(r.kind, ProbeResult::Kind::Direct);
        QCOMPARE(r.host, QStringLiteral("127.0.0.1:%1").arg(abs.url().port()));
        QCOMPARE(abs.seen.size(), 1);
        QCOMPARE(abs.seen.first().path, QByteArray("/ping"));
    }
    void direct_under_a_subpath()
    {
        Canned c;
        c.answers["GET /audiobookshelf/ping"] = ans(200, "Content-Type: application/json\r\n", R"({"success":true})");
        QCOMPARE(run(c.url() + "/audiobookshelf/").kind, ProbeResult::Kind::Direct);
        QCOMPARE(c.seen, QStringList{"GET /audiobookshelf/ping"});
    }
    void gateway_is_recognised_by_its_marker_and_creates_nothing()
    {
        FakeGateway gw;   // GET /ping answers 404 with X-Oriel-Gateway-Error, as the Worker does for a request without a session
        const ProbeResult r = run(gw.url().toString());
        QCOMPARE(r.kind, ProbeResult::Kind::Gateway);
        QCOMPARE(r.origin, QStringLiteral("http://127.0.0.1:%1").arg(gw.url().port()));
        QVERIFY(gw.devices.isEmpty());
        QCOMPARE(gw.starts, 0);
        for (const auto &s : gw.seen) QVERIFY(!s.headers.contains("x-oriel-session"));
    }
    void bare_401_that_is_a_gateway_is_confirmed_with_pair_start()
    {
        Canned c;   // a gateway that answers /ping without its marker (older Worker), but refuses an empty key the Worker's way
        c.answers["GET /ping"] = ans(401, "Content-Type: text/plain\r\n", "Unauthorized");
        c.answers["POST /pair/start"] = ans(400, "Content-Type: application/json\r\nX-Oriel-Gateway-Error: bad_public_key\r\n", R"({"error":"bad_public_key"})");
        QCOMPARE(run(c.url()).kind, ProbeResult::Kind::Gateway);
        QCOMPARE(c.seen, (QStringList{"GET /ping", "POST /pair/start"}));
    }
    void bare_401_without_a_gateway_is_refused_not_a_gateway()
    {
        Canned c;   // a proxy or a sign-in page: /pair/start is as unfriendly as /ping
        c.answers["GET /ping"] = ans(401, "", "Unauthorized");
        c.answers["POST /pair/start"] = ans(401, "", "Unauthorized");
        const ProbeResult r = run(c.url());
        QCOMPARE(r.kind, ProbeResult::Kind::Refused);
        QVERIFY2(r.message.contains("not authorised"), qPrintable(r.message));
    }
    void cloudflare_access_refusal_is_refused_and_points_to_the_token()
    {
        Canned c;
        c.answers["GET /ping"] = ans(403, "Server: cloudflare\r\nCF-Access-Domain: team.example.com\r\n", "Forbidden");
        c.answers["POST /pair/start"] = ans(403, "Server: cloudflare\r\n", "Forbidden");
        const ProbeResult r = run(c.url());
        QCOMPARE(r.kind, ProbeResult::Kind::Refused);
        QVERIFY2(r.message.contains("Cloudflare Access"), qPrintable(r.message));
    }
    void cloudflare_access_login_redirect_is_refused()
    {
        Canned c;
        c.answers["GET /ping"] = ans(302, "Location: https://team.cloudflareaccess.com/cdn-cgi/access/login/x\r\n", "");
        const ProbeResult r = run(c.url());
        QCOMPARE(r.kind, ProbeResult::Kind::Refused);
        QVERIFY2(r.message.contains("Cloudflare Access"), qPrintable(r.message));
    }
    void a_gateway_behind_cloudflare_access_still_wins_when_pair_start_is_marked()
    {
        Canned c;
        c.answers["GET /ping"] = ans(403, "Server: cloudflare\r\nCF-Access-Domain: x\r\n", "Forbidden");
        c.answers["POST /pair/start"] = ans(400, "X-Oriel-Gateway-Error: bad_public_key\r\n", R"({"error":"bad_public_key"})");
        QCOMPARE(run(c.url()).kind, ProbeResult::Kind::Gateway);
    }
    void unreachable_gives_a_readable_reason()
    {
        QString url;
        { QTcpServer s; s.listen(QHostAddress::LocalHost, 0); url = QStringLiteral("http://127.0.0.1:%1").arg(s.serverPort()); }   // closed again
        const ProbeResult r = run(url);
        QCOMPARE(r.kind, ProbeResult::Kind::Unreachable);
        QVERIFY2(r.message.startsWith("Can’t reach") && r.message.contains("refused"), qPrintable(r.message));
    }
    void a_server_that_never_answers_times_out()
    {
        Canned c;
        c.silent = true;
        const ProbeResult r = run(c.url(), 300);
        QCOMPARE(r.kind, ProbeResult::Kind::Unreachable);
        QVERIFY2(r.message.contains("did not answer in time"), qPrintable(r.message));
    }
    void something_else_answering_is_not_audiobookshelf()
    {
        Canned c;
        c.answers["GET /ping"] = ans(200, "Content-Type: text/html\r\n", "<html>hello</html>");
        QCOMPARE(run(c.url()).kind, ProbeResult::Kind::NotAbs);
        Canned d;   // 404: a web server with no Audiobookshelf behind it
        QCOMPARE(run(d.url()).kind, ProbeResult::Kind::NotAbs);
    }
    void a_5xx_is_unreachable_with_the_status()
    {
        Canned c;
        c.answers["GET /ping"] = ans(502, "", "Bad Gateway");
        const ProbeResult r = run(c.url());
        QCOMPARE(r.kind, ProbeResult::Kind::Unreachable);
        QVERIFY2(r.message.contains("502"), qPrintable(r.message));
    }
    void a_new_probe_cancels_the_old_one_and_cancel_is_silent()
    {
        Canned slow;
        slow.silent = true;
        MockAbs abs;
        QSignalSpy spy(probe, &ServerProbe::finished);
        probe->setTimeoutMs(5000);
        probe->start(slow.url());
        probe->start(abs.url().toString());
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.first().first().value<ProbeResult>().kind, ProbeResult::Kind::Direct);
        probe->start(slow.url());
        probe->cancel();
        QVERIFY(!spy.wait(600));
        QVERIFY(!probe->running());
    }
    void a_bad_address_is_refused_before_any_request()
    {
        QCOMPARE(run("ftp://x.example.com").kind, ProbeResult::Kind::Unreachable);
        QCOMPARE(run("https://").kind, ProbeResult::Kind::Unreachable);
    }
    void a_saved_access_token_goes_through_the_decorator()
    {
        MockAbs abs;
        probe->setDecorator([](QNetworkRequest &r) { r.setRawHeader("CF-Access-Client-Id", "x.access"); });
        QCOMPARE(run(abs.url().toString()).kind, ProbeResult::Kind::Direct);
        QCOMPARE(abs.seen.first().headers.value("cf-access-client-id"), QByteArray("x.access"));
    }
};

QTEST_GUILESS_MAIN(TstProbe)
#include "tst_probe.moc"
