// SPDX-License-Identifier: MIT
// A fake Oriel pairing gateway on 127.0.0.1 for tests: the endpoints of oriel-gateway docs/API.md with the same signature rules
// (ES256, raw r||s over SHA-256 of "purpose|ids|nonce|ts", nonce unique per device, +-120 s clock window), a device table, and
// switches to force the failures the client must survive. It verifies with micro-ecc, an implementation independent of the client's
// signing path (the client signs with micro-ecc too, but the *format* is checked here; the live test against the real Worker checks WebCrypto).
#pragma once
#include <QCryptographicHash>
#include <QDateTime>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimeZone>
#include <QUrl>
extern "C" {
#include "uECC.h"
}

struct GwDevice {
    QByteArray pub;            // 64 bytes X||Y
    QString name, status = QStringLiteral("pending"), userCode, fingerprint, claimCode;
    bool canApprove = false;
    QString user;              // invite-created: the account the device belongs to
    bool provisioned = false;  // /invite/finish succeeded
    qint64 expiresAt = 0;
    QSet<QString> nonces;
};

class FakeGateway : public QObject {
public:
    struct Seen { QString path; QJsonObject body; QMap<QByteArray, QByteArray> headers; };
    explicit FakeGateway(QObject *parent = nullptr) : QObject(parent)
    {
        connect(&m_srv, &QTcpServer::newConnection, this, [this] {
            while (auto *s = m_srv.nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, this, [this, s] { onData(s); });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
        m_srv.listen(QHostAddress::LocalHost, 0);
    }
    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_srv.serverPort())); }

    QMap<QString, GwDevice> devices;
    QList<Seen> seen;
    int codeTtl = 600, sessionTtl = 1800, sessionCount = 0;
    qint64 clockShift = 0;                 // the gateway's clock minus the test machine's, seconds (a skewed device)
    bool failNetworkNext = false;          // the next request is dropped without an answer
    int failStatusNext = 0;                // the next request answers this status with a text body (e.g. 503)
    int pollsBeforeApproval = -1;          // >=0: approve automatically after this many polls
    QString approveAs = QStringLiteral("approved");   // what the automatic decision becomes (approved|denied|revoked)
    bool lieAboutFingerprint = false;
    QStringList replayPurposes;            // purposes ('poll', 'session') whose signed requests always answer 409 replayed_nonce
    bool sendErrorHeader = true;           // X-Oriel-Gateway-Error on every error this fake makes (older gateways did not)
    bool approveWithCanApprove = false;    // the automatic approval grants canApprove (the owner ticked it on the admin page)
    bool reportCanApprove = true;          // /pair/poll approved and /session carry canApprove
    QString goodClaim = QStringLiteral("CLAIM-CODE1");
    int starts = 0, polls = 0, resumes = 0;
    QString lastDeviceId;
    // Invites (oriel-gateway docs/API.md "Invites"): a token or code burns on use; the password is checked for length and kept only for the test to read.
    QMap<QString, QString> invites{{QStringLiteral("TOKENTOKEN12345xy"), QStringLiteral("chuck")}, {QStringLiteral("ABCD-EFGH"), QStringLiteral("chuck")}};
    bool inviteNoConfirm = false;          // redeem answers approved
    int finishFailures = 0;                // the next N /invite/finish answer 502 provision_failed (nothing is created)
    bool finishCreatesButAnswerLost = false;   // the next finish creates the account and answers 502: the retry meets already_finished
    bool sessionNeedsFinish = false;       // /session and /device/credentials of an approved invite device that has not finished answer 403 not_finished
    bool noCredentials = false;            // /device/credentials answers 404 no_credentials
    QString bbUrl = QStringLiteral("https://gw.example.com/koreader"), bbLanUrl = QStringLiteral("http://nas.lan:5758/koreader"), bbKey = QStringLiteral("kosync-secret-0123456789");
    QString lastPassword;                  // what /invite/finish received (the test checks it arrived and nothing else stored it)
    int redeems = 0, finishes = 0, credentialFetches = 0;

    int count(const QString &path) const { int n = 0; for (const auto &s : seen) n += s.path == path; return n; }
    qint64 now() const { return QDateTime::currentSecsSinceEpoch() + clockShift; }

private:
    static QString b64u(const QByteArray &b) { return QString::fromLatin1(b.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)); }
    static QByteArray unb64u(const QString &s) { return QByteArray::fromBase64(s.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals); }

    void reply(QTcpSocket *s, int status, const QJsonObject &o, QByteArray extra = {})
    {
        if (status >= 400 && sendErrorHeader) extra += "X-Oriel-Gateway-Error: " + o.value("error").toString().toLatin1() + "\r\n";
        const QByteArray body = QJsonDocument(o).toJson(QJsonDocument::Compact);
        s->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nContent-Length: " +
                 QByteArray::number(body.size()) + "\r\nConnection: close\r\n" + extra + "\r\n" + body);
        s->disconnectFromHost();
    }
    void err(QTcpSocket *s, int status, const QString &code, QJsonObject extra = {})
    {
        extra.insert(QStringLiteral("error"), code);
        reply(s, status, extra);
    }
    bool verify(const GwDevice &d, const QString &msg, const QString &sig)
    {
        const QByteArray raw = unb64u(sig);
        if (raw.size() != 64) return false;
        const QByteArray h = QCryptographicHash::hash(msg.toUtf8(), QCryptographicHash::Sha256);
        return uECC_verify(reinterpret_cast<const uint8_t *>(d.pub.constData()), reinterpret_cast<const uint8_t *>(h.constData()), unsigned(h.size()),
                           reinterpret_cast<const uint8_t *>(raw.constData()), uECC_secp256r1()) == 1;
    }
    // Checks the signature envelope shared by poll/session/claim/approve. Returns false after answering the error.
    bool check(QTcpSocket *s, GwDevice &d, const QString &id, const QString &purpose, const QString &extraMid, const QJsonObject &b)
    {
        const qint64 ts = qint64(b.value("ts").toDouble());
        if (qAbs(now() - ts) > 120) { err(s, 400, QStringLiteral("bad_timestamp"), {{"serverTime", double(now())}}); return false; }
        const QString nonce = b.value("nonce").toString();
        if (nonce.size() < 16 || nonce.size() > 64) { err(s, 400, QStringLiteral("bad_nonce")); return false; }
        if (replayPurposes.contains(purpose)) { err(s, 409, QStringLiteral("replayed_nonce")); return false; }
        const QString msg = purpose + "|" + id + "|" + (extraMid.isEmpty() ? QString() : extraMid + "|") + nonce + "|" + QString::number(ts);
        if (!verify(d, msg, b.value("sig").toString())) { err(s, 401, QStringLiteral("bad_signature")); return false; }
        if (d.nonces.contains(nonce)) { err(s, 409, QStringLiteral("replayed_nonce")); return false; }
        d.nonces.insert(nonce);
        return true;
    }

    void onData(QTcpSocket *s)
    {
        QByteArray &buf = m_bufs[s];
        buf += s->readAll();
        const int hdrEnd = buf.indexOf("\r\n\r\n");
        if (hdrEnd < 0) return;
        const QList<QByteArray> lines = buf.left(hdrEnd).split('\n');
        const QList<QByteArray> rl = lines.first().trimmed().split(' ');
        Seen sn;
        sn.path = QString::fromLatin1(rl.value(1));
        int len = 0;
        for (int i = 1; i < lines.size(); ++i) {
            const int c = lines[i].indexOf(':');
            if (c < 0) continue;
            const QByteArray k = lines[i].left(c).trimmed().toLower(), v = lines[i].mid(c + 1).trimmed();
            sn.headers.insert(k, v);
            if (k == "content-length") len = v.toInt();
        }
        if (buf.size() < hdrEnd + 4 + len) return;
        const QByteArray body = buf.mid(hdrEnd + 4, len);
        m_bufs.remove(s);
        disconnect(s, &QTcpSocket::readyRead, nullptr, nullptr);
        const QJsonObject b = QJsonDocument::fromJson(body).object();
        sn.body = b;
        seen.append(sn);
        if (failNetworkNext) { failNetworkNext = false; s->abort(); return; }
        if (failStatusNext) { const int st = failStatusNext; failStatusNext = 0; s->write("HTTP/1.1 " + QByteArray::number(st) + " X\r\nContent-Length: 4\r\nConnection: close\r\n\r\nBoom"); s->disconnectFromHost(); return; }
        handle(s, sn.path, b);
    }

    QJsonObject bbJson(const QString &user) const { return {{"url", bbUrl}, {"lanUrl", bbLanUrl}, {"user", user}, {"key", bbKey}}; }

    // POST /invite/redeem: the NEW key signs `redeem|<token as sent>|<nonce>|<ts>`; the token is burned; the device starts pending (or approved).
    void handleRedeem(QTcpSocket *s, const QJsonObject &b, const QByteArray &hdr)
    {
        ++redeems;
        const QJsonObject k = b.value("publicKey").toObject();
        const QByteArray x = unb64u(k.value("x").toString()), y = unb64u(k.value("y").toString());
        if (k.value("kty") != "EC" || k.value("crv") != "P-256" || x.size() != 32 || y.size() != 32 || k.contains("d")) return err(s, 400, QStringLiteral("bad_public_key"));
        if (b.value("name").toString().isEmpty() || b.value("platform").toString().isEmpty()) return err(s, 400, QStringLiteral("bad_metadata"));
        const qint64 ts = qint64(b.value("ts").toDouble());
        if (qAbs(now() - ts) > 120) return err(s, 400, QStringLiteral("bad_timestamp"), {{"serverTime", double(now())}});
        GwDevice d;
        d.pub = x + y;
        const QString token = b.value("token").toString();
        const QString nonce = b.value("nonce").toString();
        if (nonce.size() < 16 || nonce.size() > 64) return err(s, 400, QStringLiteral("bad_nonce"));
        if (!verify(d, "redeem|" + token + "|" + nonce + "|" + QString::number(ts), b.value("sig").toString())) return err(s, 401, QStringLiteral("bad_signature"));
        if (!invites.contains(token)) return err(s, 403, QStringLiteral("bad_invite"));
        d.user = invites.take(token);
        for (const QString &t : invites.keys()) if (invites.value(t) == d.user) invites.remove(t);   // token and code are one invite
        d.name = b.value("name").toString();
        d.status = inviteNoConfirm ? QStringLiteral("approved") : QStringLiteral("pending");
        d.expiresAt = now() + 86400;
        const QByteArray canon = "{\"crv\":\"P-256\",\"kty\":\"EC\",\"x\":\"" + k.value("x").toString().toLatin1() + "\",\"y\":\"" + k.value("y").toString().toLatin1() + "\"}";
        const QByteArray hex = QCryptographicHash::hash(canon, QCryptographicHash::Sha256).left(10).toHex().toUpper();
        QStringList g;
        for (int i = 0; i < hex.size(); i += 4) g << QString::fromLatin1(hex.mid(i, 4));
        d.fingerprint = g.join('-');
        d.nonces.insert(nonce);
        const QString id = QStringLiteral("dev_inv%1").arg(redeems);
        lastDeviceId = id;
        devices.insert(id, d);
        return reply(s, 201, {{"deviceId", id}, {"username", d.user}, {"fingerprint", d.fingerprint}, {"status", d.status}, {"expiresIn", 86400}}, hdr);
    }

    void handle(QTcpSocket *s, const QString &path, const QJsonObject &b)
    {
        const QByteArray date = QLocale::c().toString(QDateTime::fromSecsSinceEpoch(now(), QTimeZone::utc()), QStringLiteral("ddd, dd MMM yyyy HH:mm:ss 'GMT'")).toLatin1();
        const QByteArray hdr = "Date: " + date + "\r\n";
        if (path == "/pair/start") {
            const QJsonObject k = b.value("publicKey").toObject();
            const QByteArray x = unb64u(k.value("x").toString()), y = unb64u(k.value("y").toString());
            if (k.value("kty") != "EC" || k.value("crv") != "P-256" || x.size() != 32 || y.size() != 32 || k.contains("d")) return err(s, 400, QStringLiteral("bad_public_key"));
            if (b.value("name").toString().isEmpty() || b.value("platform").toString().isEmpty() || b.value("appVersion").toString().isEmpty()) return err(s, 400, QStringLiteral("bad_metadata"));
            for (auto it = devices.begin(); it != devices.end(); ++it)   // idempotent per public key while pending and unexpired
                if (it->pub == x + y && it->status == "pending" && it->expiresAt > now()) {
                    ++resumes;
                    return reply(s, 200, {{"deviceId", it.key()}, {"userCode", it->userCode}, {"fingerprint", it->fingerprint}, {"expiresIn", int(it->expiresAt - now())}, {"resumed", true}}, hdr);
                }
            ++starts;
            GwDevice d;
            d.pub = x + y;
            d.name = b.value("name").toString();
            d.userCode = QStringLiteral("ABCD-2F7K");
            const QByteArray canon = "{\"crv\":\"P-256\",\"kty\":\"EC\",\"x\":\"" + k.value("x").toString().toLatin1() + "\",\"y\":\"" + k.value("y").toString().toLatin1() + "\"}";
            const QByteArray hex = QCryptographicHash::hash(canon, QCryptographicHash::Sha256).left(10).toHex().toUpper();
            QStringList g;
            for (int i = 0; i < hex.size(); i += 4) g << QString::fromLatin1(hex.mid(i, 4));
            d.fingerprint = g.join('-');
            d.expiresAt = now() + codeTtl;
            const QString id = QStringLiteral("dev_test%1").arg(starts);
            lastDeviceId = id;
            devices.insert(id, d);
            return reply(s, 201, {{"deviceId", id}, {"userCode", d.userCode}, {"fingerprint", lieAboutFingerprint ? QStringLiteral("AAAA-AAAA-AAAA-AAAA-AAAA") : d.fingerprint}, {"expiresIn", codeTtl}}, hdr);
        }
        if (path == "/invite/redeem") return handleRedeem(s, b, hdr);
        const QString id = b.value("deviceId").toString().isEmpty() ? b.value("approver").toObject().value("deviceId").toString() : b.value("deviceId").toString();
        if (!devices.contains(id)) return err(s, 404, QStringLiteral("unknown_device"));
        GwDevice &d = devices[id];
        if (path == "/pair/poll") {
            if (!check(s, d, id, "poll", {}, b)) return;
            ++polls;
            if (d.status == "pending" && pollsBeforeApproval >= 0 && polls > pollsBeforeApproval) { d.status = approveAs; d.canApprove = approveWithCanApprove && approveAs == "approved"; }
            if (d.status == "pending" && d.expiresAt <= now()) d.status = QStringLiteral("expired");
            QJsonObject po{{"status", d.status}};
            if (d.status == "approved") { po.insert("deviceId", id); if (reportCanApprove) po.insert("canApprove", d.canApprove); }
            return reply(s, 200, po, hdr);
        }
        if (path == "/session") {
            if (!check(s, d, id, "session", {}, b)) return;
            if (d.status != "approved") return err(s, 403, QStringLiteral("not_approved"), {{"status", d.status}});
            if (sessionNeedsFinish && !d.user.isEmpty() && !d.provisioned) return err(s, 403, QStringLiteral("not_finished"));
            ++sessionCount;
            const qint64 exp = now() + sessionTtl;
            QJsonObject prof;
            if (!d.user.isEmpty()) prof = QJsonObject{{"user", d.user}, {"bookbridge", QJsonObject{{"url", bbUrl}, {"lanUrl", bbLanUrl}}}};
            if (!prof.isEmpty()) return reply(s, 200, {{"token", QStringLiteral("tok%1.mac").arg(sessionCount) + QStringLiteral("0123456789abcdef")}, {"expiresAt", double(exp)}, {"expiresIn", sessionTtl}, {"serverTime", double(now())}, {"canApprove", false}, {"profile", prof}}, hdr);
            return reply(s, 200, {{"token", QStringLiteral("tok%1.mac").arg(sessionCount) + QStringLiteral("0123456789abcdef")}, {"expiresAt", double(exp)}, {"expiresIn", sessionTtl}, {"serverTime", double(now())}, {"canApprove", reportCanApprove ? QJsonValue(d.canApprove) : QJsonValue(QJsonValue::Undefined)}}, hdr);
        }
        if (path == "/device/pending" || path == "/device/devices" || path == "/device/deny" || path == "/device/revoke") {
            const QString target = b.value("targetId").toString();
            const QString purpose = path == "/device/pending" ? "list-pending" : path == "/device/devices" ? "list-devices" : path == "/device/deny" ? "deny" : "revoke";
            const bool hasTarget = purpose == "deny" || purpose == "revoke";
            if (!check(s, d, id, purpose, hasTarget ? target : QString(), b)) return;
            if (d.status != "approved" || !d.canApprove) return err(s, 403, QStringLiteral("approver_not_allowed"));
            auto row = [&](const QString &rid, const GwDevice &x) {
                return QJsonObject{{"deviceId", rid}, {"name", x.name}, {"platform", "linux"}, {"appVersion", "1"}, {"fingerprint", x.fingerprint}, {"status", x.status},
                                   {"canApprove", x.canApprove}, {"createdAt", double(now() - 60)}, {"expiresAt", double(x.expiresAt)}, {"approvedAt", QJsonValue(QJsonValue::Null)}};
            };
            if (purpose == "list-pending" || purpose == "list-devices") {
                QJsonArray rows;
                for (auto it = devices.constBegin(); it != devices.constEnd(); ++it) {
                    const bool pend = it->status == "pending" && it->expiresAt > now();
                    const bool dev = it->status == "approved" || it->status == "revoked";
                    if (purpose == "list-pending" ? pend : dev) rows.append(row(it.key(), it.value()));
                }
                return reply(s, 200, purpose == "list-pending" ? QJsonObject{{"pending", rows}} : QJsonObject{{"devices", rows}}, hdr);
            }
            if (target.isEmpty()) return err(s, 400, QStringLiteral("bad_target"));
            if (!devices.contains(target)) return err(s, 404, QStringLiteral("unknown_device"));
            GwDevice &t = devices[target];
            if (purpose == "deny") {
                if (t.status != "pending") return err(s, 409, QStringLiteral("not_pending"), {{"status", t.status}});
                t.status = QStringLiteral("denied");
                return reply(s, 200, {{"ok", true}}, hdr);
            }
            if (target == id) return err(s, 403, QStringLiteral("cannot_revoke_self"));
            if (t.status != "approved") return err(s, 409, QStringLiteral("not_approved"), {{"status", t.status}});
            t.status = QStringLiteral("revoked");
            t.canApprove = false;
            return reply(s, 200, {{"ok", true}}, hdr);
        }
        if (path == "/invite/finish") {
            if (!check(s, d, id, "finish", {}, b)) return;
            ++finishes;
            if (d.user.isEmpty()) return err(s, 403, QStringLiteral("not_invite_device"));
            if (d.status != "approved") return err(s, 403, QStringLiteral("not_approved"), {{"status", d.status}});
            if (d.provisioned) return err(s, 409, QStringLiteral("already_finished"));
            const QString pw = b.value("password").toString();
            if (pw.size() < 8 || pw.size() > 200) return err(s, 400, QStringLiteral("bad_password"));
            if (finishFailures > 0) { --finishFailures; return err(s, 502, QStringLiteral("provision_failed")); }
            lastPassword = pw;
            d.provisioned = true;
            if (finishCreatesButAnswerLost) { finishCreatesButAnswerLost = false; return err(s, 502, QStringLiteral("provision_failed")); }
            return reply(s, 200, {{"absUser", d.user}, {"abs", QJsonObject{{"url", QStringLiteral("https://gw.example.com")}}}, {"bookbridge", bbJson(d.user)}}, hdr);
        }
        if (path == "/device/credentials") {
            if (!check(s, d, id, "credentials", {}, b)) return;
            ++credentialFetches;
            if (d.status != "approved") return err(s, 403, QStringLiteral("not_approved"), {{"status", d.status}});
            if (d.user.isEmpty()) return err(s, 403, QStringLiteral("not_invite_device"));
            if (sessionNeedsFinish && !d.provisioned) return err(s, 403, QStringLiteral("not_finished"));
            if (noCredentials) return err(s, 404, QStringLiteral("no_credentials"));
            return reply(s, 200, {{"bookbridge", bbJson(d.user)}}, hdr);
        }
        if (path == "/pair/claim") {
            if (!check(s, d, id, "claim", {}, b)) return;
            if (d.status != "pending") return err(s, 409, QStringLiteral("not_pending"));
            if (b.value("claimCode").toString().toUpper().remove('-') != goodClaim.toUpper().remove('-')) return err(s, 403, QStringLiteral("bad_claim"));
            d.status = QStringLiteral("approved");
            d.canApprove = true;
            return reply(s, 200, {{"ok", true}, {"status", "approved"}, {"deviceId", id}, {"canApprove", true}}, hdr);
        }
        if (path == "/admin/approve") {
            const QJsonObject a = b.value("approver").toObject();
            const QString aid = a.value("deviceId").toString();
            if (!devices.contains(aid)) return err(s, 404, QStringLiteral("unknown_device"));
            GwDevice &ap = devices[aid];
            if (ap.status != "approved" || !ap.canApprove) return err(s, 403, QStringLiteral("approver_not_allowed"));
            const QString target = b.value("deviceId").toString();
            if (!devices.contains(target)) return err(s, 404, QStringLiteral("unknown_device"));
            const qint64 ts = qint64(a.value("ts").toDouble());
            if (qAbs(now() - ts) > 120) return err(s, 400, QStringLiteral("bad_timestamp"), {{"serverTime", double(now())}});
            const QString msg = "approve|" + aid + "|" + target + "|" + b.value("userCode").toString() + "|" + a.value("nonce").toString() + "|" + QString::number(ts);
            if (!verify(ap, msg, a.value("sig").toString())) return err(s, 401, QStringLiteral("bad_signature"));
            GwDevice &t = devices[target];
            if (t.status != "pending") return err(s, 409, QStringLiteral("not_pending"), {{"status", t.status}});
            if (b.value("userCode").toString().toUpper().remove('-') != QString(t.userCode).remove('-')) return err(s, 403, QStringLiteral("wrong_code"), {{"attemptsLeft", 4}});
            t.status = QStringLiteral("approved");
            return reply(s, 200, {{"ok", true}, {"deviceId", target}, {"fingerprint", t.fingerprint}}, hdr);
        }
        err(s, 404, QStringLiteral("not_found"));
    }

    QTcpServer m_srv;
    QMap<QTcpSocket *, QByteArray> m_bufs;
};
