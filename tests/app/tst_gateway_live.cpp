// SPDX-License-Identifier: MIT
// LIVE, opt-in: the client against the REAL gateway Worker running locally (workerd through `wrangler dev`, local D1, the gateway's
// fake origin). Skipped unless ABP_GATEWAY_DIR points at an oriel-gateway checkout with node_modules, and node is on PATH.
//   ABP_GATEWAY_DIR=~/code/oriel-gateway ctest -R core_gateway_live --output-on-failure
// It proves what the fake gateway in tests/api cannot: the Worker's WebCrypto accepts our signatures and fingerprint, the owner's
// admin approval works against the code the client shows, sessions authenticate real proxied calls, revocation reaches the client.
// Nothing here touches Cloudflare or a real Audiobookshelf.
#include "gateway_manager.h"
#include "request_gate.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

namespace {
struct MemStore : ITokenStore {
    QHash<QString, QString> map;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(map.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { map.insert(a, t); cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { map.remove(a); cb({}); }
};
bool waitFor(const std::function<bool()> &f, int ms = 15000) { QElapsedTimer t; t.start(); while (!f() && t.elapsed() < ms) QTest::qWait(25); return f(); }
}

class TstGatewayLive : public QObject {
    Q_OBJECT
    QProcess server;
    QNetworkAccessManager *nam = nullptr;
    const QString gw = QStringLiteral("http://127.0.0.1:18788");

    // The owner's admin call (X-Admin-Token), outside the client.
    QJsonObject admin(const QString &path, const QJsonObject &body)
    {
        QNetworkRequest r(QUrl(gw + path));
        r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        r.setRawHeader("x-admin-token", "test-admin-token");
        r.setAttribute(RequestGate::kControlRequest, true);
        QNetworkReply *rep = nam->post(r, QJsonDocument(body).toJson());
        waitFor([&] { return rep->isFinished(); }, 10000);
        const QJsonObject o = QJsonDocument::fromJson(rep->readAll()).object();
        rep->deleteLater();
        return o;
    }
    // A plain call through the gate, the way the app makes one.
    QPair<int, QByteArray> get(const QString &path, const QByteArray &sessionOverride = {})
    {
        QNetworkRequest r(QUrl(gw + path));
        if (!sessionOverride.isEmpty()) r.setRawHeader("X-Oriel-Session", sessionOverride);
        QNetworkReply *rep = nam->get(r);
        waitFor([&] { return rep->isFinished(); }, 10000);
        QPair<int, QByteArray> out{rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), rep->readAll()};
        rep->deleteLater();
        return out;
    }
private slots:
    void initTestCase()
    {
        const QString dir = qEnvironmentVariable("ABP_GATEWAY_DIR");
        if (dir.isEmpty()) QSKIP("set ABP_GATEWAY_DIR to an oriel-gateway checkout to run the live gateway test");
        const QString node = QStandardPaths::findExecutable("node");
        if (node.isEmpty()) QSKIP("node not found");
        server.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        server.start(node, {QStringLiteral(ABP_GATEWAY_RIG), dir});
        if (!server.waitForStarted(5000)) QSKIP("could not start the gateway rig");
        QByteArray out;
        QElapsedTimer t; t.start();
        while (!out.contains("READY") && t.elapsed() < 90000 && server.state() == QProcess::Running) { server.waitForReadyRead(500); out += server.readAllStandardOutput(); }
        if (!out.contains("READY")) QSKIP("the gateway rig did not come up (wrangler dev)");
        nam = makeNam(this);
    }
    void cleanupTestCase() { server.terminate(); if (!server.waitForFinished(5000)) server.kill(); }

    void full_flow_pair_approve_session_proxy_revoke()
    {
        RequestGate::instance().resetForTest();
        MemStore store;
        QTemporaryDir d;
        QSettings st(d.filePath("s.ini"), QSettings::IniFormat);
        GatewayManager m(&store, &st, nam);
        m.pairing()->setIntervals(300, 1000);
        auto js = [&] { return QJsonDocument::fromJson(m.json().toUtf8()).object(); };

        m.requestAccess(gw);
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
        const QString id = js().value("deviceId").toString(), code = js().value("userCode").toString();
        QVERIFY(id.startsWith("dev_"));
        QVERIFY(QRegularExpression("^[A-Z2-9]{4}-[A-Z2-9]{4}$").match(code).hasMatch());

        // the owner sees the request with OUR fingerprint (the Worker computed it from the key we sent), and never the code
        const QJsonArray pending = admin("/admin/pending", {}).value("pending").toArray();
        bool found = false;
        for (const auto &p : pending) {
            const QJsonObject o = p.toObject();
            if (o.value("deviceId").toString() != id) continue;
            found = true;
            QCOMPARE(o.value("fingerprint").toString(), js().value("fingerprint").toString());
            QVERIFY(!o.contains("userCode"));
        }
        QVERIFY(found);
        QCOMPARE(admin("/admin/approve", {{"deviceId", id}, {"userCode", "ZZZZ-ZZZZ"}}).value("error").toString(), QString("wrong_code"));
        QVERIFY(admin("/admin/approve", {{"deviceId", id}, {"userCode", code}, {"canApprove", true}}).value("ok").toBool());

        QVERIFY(waitFor([&] { return js().value("phase").toString() == "approved"; }));   // poll signature + session signature accepted by WebCrypto
        RequestGate &g = RequestGate::instance();
        QVERIFY(!g.gatewaySession().isEmpty());
        QCOMPARE(g.gatewayHost(), QString("127.0.0.1"));

        // a proxied call through the gate carries the session and reaches the fake origin
        const auto ok = get("/api/libraries");
        QCOMPARE(ok.first, 200);
        QVERIFY(ok.second.contains("Books"));
        // media-style url: the session in the query, GET only
        {
            QNetworkRequest qr(QUrl(gw + "/api/libraries?" + RequestGate::kSessionParam + "=" + g.gatewaySession()));
            qr.setAttribute(RequestGate::kControlRequest, true);   // no header: the query alone must authenticate a GET
            QNetworkReply *qp = nam->get(qr);
            QVERIFY(waitFor([&] { return qp->isFinished(); }));
            QCOMPARE(qp->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
            qp->deleteLater();
            QNetworkRequest post(QUrl(gw + "/api/echo?" + RequestGate::kSessionParam + "=" + g.gatewaySession()));
            post.setAttribute(RequestGate::kControlRequest, true);
            QNetworkReply *pp = nam->post(post, QByteArray("x"));
            QVERIFY(waitFor([&] { return pp->isFinished(); }));
            QCOMPARE(pp->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 403);   // a url token never writes
            pp->deleteLater();
        }
        // no session at all: the Worker's JSON 401 is recognised as a gateway refusal
        QNetworkRequest bare(QUrl(gw + "/api/libraries"));
        bare.setAttribute(RequestGate::kControlRequest, true);
        QNetworkReply *rep = nam->get(bare);
        QVERIFY(waitFor([&] { return rep->isFinished(); }));
        QCOMPARE(rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 401);
        QVERIFY(RequestGate::isGatewayRefusal(401, rep->rawHeaderPairs()));
        rep->deleteLater();

        // device-signed approval by this device (canApprove): a second client is approved with the code off its screen
        MemStore store2;
        QSettings st2(d.filePath("s2.ini"), QSettings::IniFormat);
        GatewayManager second(&store2, &st2, nam);
        second.pairing()->setIntervals(300, 1000);
        second.requestAccess(gw);
        auto js2 = [&] { return QJsonDocument::fromJson(second.json().toUtf8()).object(); };
        QVERIFY(waitFor([&] { return js2().value("phase").toString() == "waiting"; }));
        QVERIFY(m.canApprove());   // the owner approved it with canApprove: the Worker said so on /pair/poll and /session
        m.approveDevice(js2().value("qrText").toString(), js2().value("userCode").toString());
        QVERIFY(waitFor([&] { return js().value("approveOk").toBool(); }));
        QVERIFY(waitFor([&] { return second.paired(); }));
        QVERIFY(!second.canApprove());

        // the owner revokes the first device: its next session fetch says revoked and the session is dropped
        QVERIFY(admin("/admin/revoke", {{"deviceId", id}}).value("ok").toBool());
        m.session()->setMinForcedGapMs(0);
        m.session()->refreshNow();
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "revoked"; }));
        QVERIFY(g.gatewaySession().isEmpty());
        second.forget();
        m.forget();
    }
    // The later additions: canApprove from /pair/poll and /session, /pair/start idempotency (a restart resumes the same code), the
    // device-signed list / deny / revoke endpoints, and X-Oriel-Gateway-Error on the Worker's own errors.
    void approver_device_resume_and_management()
    {
        RequestGate::instance().resetForTest();
        MemStore storeA, storeB;
        QTemporaryDir d;
        QSettings sa(d.filePath("a.ini"), QSettings::IniFormat), sb(d.filePath("b.ini"), QSettings::IniFormat);
        GatewayManager a(&storeA, &sa, nam);
        a.pairing()->setIntervals(300, 1000);
        auto ja = [&] { return QJsonDocument::fromJson(a.json().toUtf8()).object(); };
        a.requestAccess(gw);
        QVERIFY(waitFor([&] { return ja().value("phase").toString() == "waiting"; }));
        QVERIFY(admin("/admin/approve", {{"deviceId", ja().value("deviceId").toString()}, {"userCode", ja().value("userCode").toString()}, {"canApprove", true}}).value("ok").toBool());
        QVERIFY(waitFor([&] { return ja().value("phase").toString() == "approved"; }));
        QVERIFY(a.canApprove());                                             // told by /pair/poll: no claim, no test seam
        QVERIFY(waitFor([&] { return ja().value("devicesLoaded").toBool(); }));

        // B asks, the app "restarts": same key, same settings -> the gateway answers resumed with the same code
        auto mkB = [&](GatewayManager *&m) { m = new GatewayManager(&storeB, &sb, nam, this); m->pairing()->setIntervals(300, 1000); };
        GatewayManager *b = nullptr;
        mkB(b);
        auto jb = [&] { return QJsonDocument::fromJson(b->json().toUtf8()).object(); };
        b->requestAccess(gw);
        QVERIFY(waitFor([&] { return jb().value("phase").toString() == "waiting"; }));
        const QString bId = jb().value("deviceId").toString(), bCode = jb().value("userCode").toString();
        QVERIFY(!jb().value("resumed").toBool());
        delete b;
        mkB(b);
        bool restored = false;
        b->restore([&] { restored = true; });
        QVERIFY(waitFor([&] { return restored && jb().value("phase").toString() == "waiting"; }));
        QCOMPARE(jb().value("deviceId").toString(), bId);
        QCOMPARE(jb().value("userCode").toString(), bCode);
        QVERIFY(jb().value("resumed").toBool());

        // A lists it (no user code, no ip), and denies it: B is told
        a.refreshDevices();
        QVERIFY(waitFor([&] {
            for (const auto &v : ja().value("pending").toArray()) if (v.toObject().value("deviceId").toString() == bId) return true;
            return false;
        }));
        for (const auto &v : ja().value("pending").toArray()) { QVERIFY(!v.toObject().contains("userCode")); QVERIFY(!v.toObject().contains("ip")); }
        a.denyDevice(bId);
        QVERIFY(waitFor([&] { return jb().value("phase").toString() == "denied"; }));

        // C is approved by A with the code off its screen, then revoked by A; A cannot revoke itself
        MemStore storeC;
        QSettings sc(d.filePath("c.ini"), QSettings::IniFormat);
        GatewayManager c(&storeC, &sc, nam);
        c.pairing()->setIntervals(300, 1000);
        auto jc = [&] { return QJsonDocument::fromJson(c.json().toUtf8()).object(); };
        c.requestAccess(gw);
        QVERIFY(waitFor([&] { return jc().value("phase").toString() == "waiting"; }));
        const QString cId = jc().value("deviceId").toString();
        a.approveDevice(jc().value("qrText").toString(), jc().value("userCode").toString());
        QVERIFY(waitFor([&] { return c.paired(); }));
        QVERIFY(!c.canApprove());
        a.refreshDevices();
        QVERIFY(waitFor([&] {
            for (const auto &v : ja().value("devices").toArray()) if (v.toObject().value("deviceId").toString() == cId) return true;
            return false;
        }));
        a.revokeDevice(ja().value("deviceId").toString());
        QVERIFY(ja().value("devicesMessage").toString().contains("cannot revoke itself"));
        a.revokeDevice(cId);
        QVERIFY(waitFor([&] {
            for (const auto &v : admin("/admin/devices", {}).value("devices").toArray())
                if (v.toObject().value("deviceId").toString() == cId) return v.toObject().value("status").toString() == "revoked";
            return false;
        }));
        c.session()->setMinForcedGapMs(0);
        c.session()->refreshNow();
        QVERIFY(waitFor([&] { return jc().value("phase").toString() == "revoked"; }));

        // The Worker marks its own errors (an Audiobookshelf answer through the proxy would not carry the header).
        QNetworkRequest bare(QUrl(gw + "/api/libraries"));
        bare.setAttribute(RequestGate::kControlRequest, true);
        QNetworkReply *rep = nam->get(bare);
        QVERIFY(waitFor([&] { return rep->isFinished(); }));
        QCOMPARE(rep->rawHeader("X-Oriel-Gateway-Error"), QByteArray("no_session"));
        QVERIFY(RequestGate::isGatewayRefusal(401, rep->rawHeaderPairs()));
        rep->deleteLater();
        delete b;
        c.forget();
        a.forget();
    }
};

QTEST_MAIN(TstGatewayLive)
#include "tst_gateway_live.moc"
