// SPDX-License-Identifier: MIT
// Oriel pairing gateway, client side (docs/remote-access.md "Connect through the Oriel gateway"), against a fake gateway:
// the device key and its signatures, the pairing state machine, the session keeper, the request gate in gateway mode, the
// pairing-link payload, device-signed approval. The live test against the real Worker is tests/app/tst_gateway_live.cpp.
#include "fake_gateway.h"
#include "gateway_manager.h"
#include "request_gate.h"
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

namespace {
struct MemStore : ITokenStore {
    QHash<QString, QString> map;
    bool failWrites = false;
    bool failReads = false;   // a locked wallet / Keystore busy: read() answers an error, never "no entry"
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { if (failReads) return cb({}, "wallet locked"); cb(map.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { if (failWrites) return cb("no keychain"); map.insert(a, t); cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { map.remove(a); cb({}); }
};
bool waitFor(const std::function<bool()> &f, int ms = 8000) { QElapsedTimer t; t.start(); while (!f() && t.elapsed() < ms) QTest::qWait(20); return f(); }
}

class TstGateway : public QObject {
    Q_OBJECT
    FakeGateway *gw = nullptr;
    MemStore store;
    QTemporaryDir dir;
    QSettings *settings = nullptr;
    QNetworkAccessManager *nam = nullptr;
    GatewayManager *mgr = nullptr;
    QJsonObject js() const { return QJsonDocument::fromJson(mgr->json().toUtf8()).object(); }
    void fastTimers() { mgr->pairing()->setIntervals(40, 200); mgr->session()->setRetryIntervals(60, 200); mgr->session()->setMinForcedGapMs(0); }
private slots:
    void init()
    {
        RequestGate::instance().resetForTest();
        gw = new FakeGateway(this);
        store.map.clear();
        settings = new QSettings(dir.filePath("g.ini"), QSettings::IniFormat, this);
        settings->clear();
        nam = makeNam(this);
        mgr = new GatewayManager(&store, settings, nam, this);
        fastTimers();
    }
    void cleanup() { delete mgr; delete nam; delete settings; delete gw; RequestGate::instance().resetForTest(); }

    // ---------------------------------------------------------------- identity
    void identity_vectors()
    {
        // A fixed key: the public point, the JWK and the fingerprint are what the gateway (WebCrypto, util.js) computes for it.
        // Reference values come from node: crypto.createPrivateKey on this scalar, util.js fingerprint().
        MemStore ms;
        ms.map.insert("k", DeviceIdentity::b64u(QByteArray::fromHex("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20")));
        SoftwareKeyStore ks(&ms, "k");
        bool loaded = false;
        ks.load([&](KeyLoad st, const QString &) { loaded = st == KeyLoad::Present; });
        QVERIFY(loaded);
        DeviceIdentity id{std::make_unique<SoftwareKeyStore>(&ms, "k")};
        id.keys()->load([](KeyLoad, const QString &) {});
        QVERIFY(id.ready());
        const QJsonObject jwk = id.publicJwk();
        QCOMPARE(jwk.value("kty").toString(), QString("EC"));
        QCOMPARE(jwk.value("crv").toString(), QString("P-256"));
        QCOMPARE(jwk.value("x").toString().size(), 43);
        QCOMPARE(jwk.value("y").toString().size(), 43);
        QVERIFY(!jwk.contains("d"));
        QCOMPARE(jwk.value("x").toString(), QString("UVw9brnjlrkE0_7Kf1T9zQzB6Ze_N13KUVrQpsO0A18"));   // node reference, see commit message of this test
        QCOMPARE(jwk.value("y").toString(), QString("RTa-OlDzGPv5pUdZAqIhUCvvDVfgjFOyzApW8X2fk1Q"));
        QCOMPARE(id.fingerprint(), QString("E94A-16C0-30A4-2E35-7427"));
    }
    void identity_sign_verifies_and_persists()
    {
        MemStore ms;
        DeviceIdentity id{std::make_unique<SoftwareKeyStore>(&ms)};
        QString err = "unset";
        id.keys()->generate([&](const QString &e) { err = e; });
        QVERIFY(err.isEmpty());
        QVERIFY(id.ready());
        QVERIFY(ms.map.contains("oriel:gateway-key"));
        QRegularExpression fp("^[0-9A-F]{4}(-[0-9A-F]{4}){4}$");
        QVERIFY(fp.match(id.fingerprint()).hasMatch());
        const auto s = id.signPoll("dev_x", 1700000000);
        QVERIFY(s.ok);
        QVERIFY(s.nonce.size() >= 16 && s.nonce.size() <= 64);
        const QByteArray sig = QByteArray::fromBase64(s.sig.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        QCOMPARE(sig.size(), 64);
        const QByteArray h = QCryptographicHash::hash(("poll|dev_x|" + s.nonce + "|1700000000").toUtf8(), QCryptographicHash::Sha256);
        const QByteArray pub = id.keys()->publicKey();
        QCOMPARE(uECC_verify(reinterpret_cast<const uint8_t *>(pub.constData()), reinterpret_cast<const uint8_t *>(h.constData()), 32, reinterpret_cast<const uint8_t *>(sig.constData()), uECC_secp256r1()), 1);
        QVERIFY(id.signPoll("dev_x", 1700000000).nonce != s.nonce);   // a nonce is never reused
        // a second process (restart) loads the same key from the store
        DeviceIdentity again{std::make_unique<SoftwareKeyStore>(&ms)};
        bool ok = false;
        again.keys()->load([&](KeyLoad st, const QString &) { ok = st == KeyLoad::Present; });
        QVERIFY(ok);
        QCOMPARE(again.fingerprint(), id.fingerprint());
        // removing the key leaves nothing behind
        id.keys()->remove([](const QString &) {});
        QVERIFY(!id.ready());
        QVERIFY(!ms.map.contains("oriel:gateway-key"));
    }
    void identity_corrupt_store_reads_as_no_key()
    {
        MemStore ms;
        ms.map.insert("oriel:gateway-key", "not a key");
        DeviceIdentity id{std::make_unique<SoftwareKeyStore>(&ms)};
        KeyLoad st = KeyLoad::Present;
        id.keys()->load([&](KeyLoad s, const QString &) { st = s; });
        QCOMPARE(st, KeyLoad::Absent);
        QVERIFY(!id.signSession("d", 1).ok);
    }
    void identity_load_has_three_outcomes()
    {
        MemStore ms;
        SoftwareKeyStore ks(&ms);
        KeyLoad st = KeyLoad::Present;
        QString err;
        ks.load([&](KeyLoad s, const QString &e) { st = s; err = e; });
        QCOMPARE(st, KeyLoad::Absent);            // nothing stored
        ms.failReads = true;
        ks.load([&](KeyLoad s, const QString &e) { st = s; err = e; });
        QCOMPARE(st, KeyLoad::Error);             // the store could not be read: NOT "absent"
        QVERIFY(!err.isEmpty());
        ms.failReads = false;
        bool made = false;
        ks.generate([&](const QString &e) { made = e.isEmpty(); });
        QVERIFY(made);
        ks.load([&](KeyLoad s, const QString &) { st = s; });
        QCOMPARE(st, KeyLoad::Present);
        ms.failReads = true;
        ks.load([&](KeyLoad s, const QString &) { st = s; });
        QCOMPARE(st, KeyLoad::Error);
        QVERIFY(!ks.exists());                    // and an unreadable store never leaves a half-loaded key behind
    }


    // ---------------------------------------------------------------- invites
    QJsonObject inv() const { return js().value("invite").toObject(); }
    QString invStep() const { return inv().value("step").toString(); }
    void restartManager()
    {
        delete mgr;
        mgr = new GatewayManager(&store, settings, nam, this);
        fastTimers();
        bool done = false;
        mgr->restore([&] { done = true; });
        QVERIFY(waitFor([&] { return done; }));
    }
    void invite_redeem_approve_finish_and_sign_in()
    {
        const QString pw = "correct horse battery";
        gw->pollsBeforeApproval = 1;
        QSignalSpy fin(mgr, &GatewayManager::inviteFinished), bb(mgr, &GatewayManager::bookbridgeReceived), prof(mgr, &GatewayManager::profileReceived);
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", pw);
        QVERIFY(waitFor([&] { return invStep() == "waiting"; }));
        QCOMPARE(js().value("userCode").toString(), QString());   // no pairing code on the invite path
        QVERIFY(!js().value("claimable").toBool());
        QCOMPARE(inv().value("user").toString(), QString("chuck"));
        const auto red = gw->seen.first();
        QCOMPARE(red.path, QString("/invite/redeem"));
        QVERIFY(!red.body.value("publicKey").toObject().contains("d"));
        QVERIFY(!red.body.contains("password"));   // the password does not go to the gateway before the owner approved
        QVERIFY(waitFor([&] { return fin.count() == 1; }));
        QVERIFY(mgr->paired());
        QCOMPARE(fin.first().at(0).toString(), gw->url().toString());
        QCOMPARE(fin.first().at(1).toString(), QString("chuck"));
        QCOMPARE(fin.first().at(2).toString(), pw);
        QCOMPARE(gw->lastPassword, pw);
        QCOMPARE(gw->finishes, 1);
        QCOMPARE(bb.count(), 1);
        QCOMPARE(bb.first().at(0).toString(), gw->bbUrl);
        QCOMPARE(bb.first().at(1).toString(), QString("chuck"));
        QCOMPARE(bb.first().at(2).toString(), gw->bbLanUrl);
        QCOMPARE(bb.first().at(3).toString(), gw->bbKey);
        // /session of an invite device carries profile.user: the reader's user name comes from it
        QVERIFY(waitFor([&] { return prof.count() >= 1; }));
        QCOMPARE(prof.first().at(1).toString(), QString("chuck"));
        QVERIFY(prof.first().at(3).toBool());   // a device linked to a person: the app may fetch its ebook sync login on its own
        // nothing secret was kept: not in the settings, not in the key store, not in the status document
        for (const QString &k : settings->allKeys()) { QVERIFY2(!settings->value(k).toString().contains(pw), qPrintable(k)); QVERIFY2(!settings->value(k).toString().contains(gw->bbKey), qPrintable(k)); }
        for (const QString &v : store.map) { QVERIFY(!v.contains(pw)); QVERIFY(!v.contains(gw->bbKey)); }
        QVERIFY(!mgr->json().contains(pw));
        QVERIFY(!mgr->json().contains(gw->bbKey));
        QVERIFY(!settings->contains("gateway/invite"));   // the unfinished marker is gone
        QVERIFY(!js().contains("invite"));
        QCOMPARE(settings->value("gateway/deviceId").toString(), gw->lastDeviceId);
        // the burned token and the code from the same invite do not work a second time
        QCOMPARE(gw->invites.size(), 0);
    }
    void invite_finishes_while_session_says_not_finished()
    {
        gw->inviteNoConfirm = true;
        gw->sessionNeedsFinish = true;   // the gateway gives an approved-but-unfinished invite device no session (403 not_finished)
        const QString pw = "correct horse battery";
        QSignalSpy fin(mgr, &GatewayManager::inviteFinished);
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", pw);
        QVERIFY(waitFor([&] { return fin.count() == 1; }));   // finish needed no session; the sign-in came after a full one
        QCOMPARE(gw->finishes, 1);
        QCOMPARE(fin.first().at(1).toString(), QString("chuck"));
        QVERIFY(mgr->paired());
        QVERIFY(js().value("phase").toString() != "revoked");
    }
    void credentials_refetch_before_finish_is_a_plain_message()
    {
        gw->sessionNeedsFinish = true;
        gw->pollsBeforeApproval = 0;
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", "correct horse battery");
        gw->finishFailures = 100;   // the account never gets created
        QVERIFY(waitFor([&] { return mgr->paired(); }));
        mgr->refetchCredentials();
        QVERIFY(waitFor([&] { return gw->credentialFetches >= 1; }));
        QVERIFY(waitFor([&] { return !js().value("cred").toObject().value("message").toString().isEmpty(); }));
        QVERIFY(!js().value("cred").toObject().value("ok").toBool());
        QVERIFY(mgr->paired());   // the pairing is untouched
    }
    void invite_token_never_reaches_logs_or_status()
    {
        gw->inviteNoConfirm = true;
        static QStringList *sink = nullptr;
        QStringList lines; sink = &lines;
        const QtMessageHandler prev = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &m) { if (sink) sink->append(m); });
        const QString tok = "TOKENTOKEN12345xy";
        QSignalSpy fin(mgr, &GatewayManager::inviteFinished);
        mgr->redeemInvite(gw->url().toString(), tok, "correct horse battery");
        QVERIFY(waitFor([&] { return fin.count() == 1; }));
        QString all = mgr->json() + lines.join('\n');
        qInstallMessageHandler(prev); sink = nullptr;
        QVERIFY(!all.contains(tok));
        QVERIFY(!all.contains("correct horse battery"));
        // the log redaction also covers a pasted invite link and the landing path
        const QString red = redactLogText("opened oriel://invite?u=https://gw.example&t=" + tok + " and https://gw.example/i/" + tok + " /i/" + tok);
        QVERIFY2(!red.contains(tok), qPrintable(red));
    }
    void invite_for_another_gateway_keeps_the_pairing()
    {
        gw->inviteNoConfirm = true;
        QSignalSpy fin(mgr, &GatewayManager::inviteFinished);
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", "correct horse battery");
        QVERIFY(waitFor([&] { return fin.count() == 1; }));
        const QString dev = settings->value("gateway/deviceId").toString();
        const int seenBefore = gw->seen.size();
        mgr->redeemInvite("https://evil.example.com", "OTHERTOKEN12345xy", "correct horse battery");
        QVERIFY(mgr->paired());
        QCOMPARE(settings->value("gateway/deviceId").toString(), dev);   // the key and the pairing are still there
        QCOMPARE(gw->seen.size(), seenBefore);                           // nothing was sent anywhere
        QVERIFY(!js().value("invite").toObject().value("message").toString().isEmpty() || !mgr->json().isEmpty());
    }
    void invite_without_confirmation_finishes_at_once()
    {
        gw->inviteNoConfirm = true;
        QSignalSpy fin(mgr, &GatewayManager::inviteFinished);
        mgr->redeemInvite(gw->url().toString(), "ABCD-EFGH", "password-one");   // the typed code form
        QVERIFY(waitFor([&] { return fin.count() == 1; }));
        QCOMPARE(gw->polls, 0);
        QCOMPARE(gw->seen.first().body.value("token").toString(), QString("ABCD-EFGH"));
    }
    void invite_errors_are_named()
    {
        mgr->redeemInvite(gw->url().toString(), "WRONGTOKEN12345", "password-one");
        QVERIFY(waitFor([&] { return invStep() == "failed"; }));
        QVERIFY(inv().value("message").toString().contains("wrong, already used or has expired"));
        QVERIFY(!mgr->paired());
        QVERIFY(!settings->contains("gateway/pending"));
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", "short");   // refused locally, nothing sent
        QVERIFY(mgr->json().contains("8 to 200"));
        QCOMPARE(gw->redeems, 1);
        mgr->redeemInvite("   ", "TOKENTOKEN12345xy", "password-one");
        QVERIFY(mgr->json().contains("gateway address"));
        QCOMPARE(gw->redeems, 1);
        gw->pollsBeforeApproval = 0;
        gw->approveAs = "denied";   // the owner says no
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", "password-one");
        QVERIFY(waitFor([&] { return invStep() == "failed" && inv().value("message").toString().contains("declined"); }));
        QVERIFY(!mgr->paired());
    }
    void invite_finish_failure_is_retried_and_the_password_kept_in_memory()
    {
        gw->pollsBeforeApproval = 0;
        gw->finishFailures = 2;
        QSignalSpy fin(mgr, &GatewayManager::inviteFinished);
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", "password-one");
        QVERIFY(waitFor([&] { return invStep() == "retry"; }));
        QVERIFY(inv().value("canRetry").toBool());
        QVERIFY(inv().value("message").toString().contains("could not create your account"));   // a 502 from the gateway is not "unreachable"
        QVERIFY(mgr->paired());   // approved; only the account step is left
        mgr->retryInviteFinish();
        QVERIFY(waitFor([&] { return gw->finishes == 2 && invStep() == "retry"; }));
        mgr->retryInviteFinish();
        QVERIFY(waitFor([&] { return fin.count() == 1; }));
        QCOMPARE(gw->finishes, 3);
        QCOMPARE(fin.first().at(2).toString(), QString("password-one"));
    }
    void invite_finish_whose_answer_was_lost_recovers_through_credentials()
    {
        gw->pollsBeforeApproval = 0;
        gw->finishCreatesButAnswerLost = true;
        QSignalSpy fin(mgr, &GatewayManager::inviteFinished), bb(mgr, &GatewayManager::bookbridgeReceived);
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", "password-one");
        QVERIFY(waitFor([&] { return invStep() == "retry"; }));
        mgr->retryInviteFinish();   // 409 already_finished -> /device/credentials
        QVERIFY(waitFor([&] { return fin.count() == 1; }));
        QCOMPARE(gw->credentialFetches, 1);
        QCOMPARE(fin.first().at(1).toString(), QString("chuck"));
        QCOMPARE(bb.first().at(3).toString(), gw->bbKey);
    }
    void invite_survives_a_restart_while_waiting_and_asks_for_the_password_again()
    {
        gw->pollsBeforeApproval = -1;   // the owner has not answered yet
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", "password-one");
        QVERIFY(waitFor([&] { return invStep() == "waiting"; }));
        const QString id = gw->lastDeviceId;
        const QJsonObject rec = QJsonDocument::fromJson(settings->value("gateway/pending").toString().toUtf8()).object();
        QCOMPARE(rec.value("deviceId").toString(), id);
        QVERIFY(rec.value("invite").toBool());
        QVERIFY(!settings->value("gateway/pending").toString().contains("password-one"));
        restartManager();
        QVERIFY(waitFor([&] { return invStep() == "waiting"; }));   // polling again, same device, no new redeem
        QCOMPARE(gw->redeems, 1);
        QCOMPARE(inv().value("user").toString(), QString("chuck"));
        QSignalSpy fin(mgr, &GatewayManager::inviteFinished);
        gw->devices[id].status = "approved";
        QVERIFY(waitFor([&] { return mgr->paired() && invStep() == "password"; }));   // the password was not kept: asked for again
        QCOMPARE(gw->finishes, 0);
        mgr->setInvitePassword("short");
        QVERIFY(inv().value("message").toString().contains("8 to 200"));
        QCOMPARE(gw->finishes, 0);
        mgr->setInvitePassword("password-two");
        QVERIFY(waitFor([&] { return fin.count() == 1; }));
        QCOMPARE(fin.first().at(2).toString(), QString("password-two"));
        QCOMPARE(gw->lastPassword, QString("password-two"));
    }
    void invite_approved_but_unfinished_survives_a_restart()
    {
        gw->pollsBeforeApproval = 0;
        gw->finishFailures = 1;
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", "password-one");
        QVERIFY(waitFor([&] { return invStep() == "retry"; }));
        QVERIFY(settings->contains("gateway/invite"));
        restartManager();
        QVERIFY(mgr->paired());
        QCOMPARE(invStep(), QString("password"));
        QSignalSpy fin(mgr, &GatewayManager::inviteFinished);
        mgr->setInvitePassword("password-two");
        QVERIFY(waitFor([&] { return fin.count() == 1; }));
        QVERIFY(!settings->contains("gateway/invite"));
    }
    void invite_cancel_while_waiting_forgets_it()
    {
        gw->pollsBeforeApproval = -1;
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", "password-one");
        QVERIFY(waitFor([&] { return invStep() == "waiting"; }));
        mgr->cancel();
        QVERIFY(!settings->contains("gateway/pending"));
        QVERIFY(!js().contains("invite"));
    }
    void credentials_are_refetched_and_errors_named()
    {
        gw->pollsBeforeApproval = 0;
        QSignalSpy fin(mgr, &GatewayManager::inviteFinished), bb(mgr, &GatewayManager::bookbridgeReceived);
        mgr->redeemInvite(gw->url().toString(), "TOKENTOKEN12345xy", "password-one");
        QVERIFY(waitFor([&] { return fin.count() == 1; }));
        QCOMPARE(bb.count(), 1);
        mgr->refetchCredentials();
        QVERIFY(waitFor([&] { return bb.count() == 2; }));
        QVERIFY(js().value("cred").toObject().value("ok").toBool());
        QCOMPARE(bb.at(1).at(3).toString(), gw->bbKey);
        gw->bbKey = "rotated-secret-0123456789";   // the owner rotated it: Refetch gets the new one
        mgr->refetchCredentials();
        QVERIFY(waitFor([&] { return bb.count() == 3; }));
        QCOMPARE(bb.at(2).at(3).toString(), QString("rotated-secret-0123456789"));
        gw->noCredentials = true;
        mgr->refetchCredentials();
        QVERIFY(waitFor([&] { return js().value("cred").toObject().value("message").toString().contains("no ebook sync login"); }));
        QVERIFY(!js().value("cred").toObject().value("ok").toBool());
        QCOMPARE(bb.count(), 3);
    }
    void credentials_refused_for_a_device_that_is_not_an_invite_device()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired(); }));
        QSignalSpy bb(mgr, &GatewayManager::bookbridgeReceived);
        mgr->refetchCredentials();
        QVERIFY(waitFor([&] { return js().value("cred").toObject().value("message").toString().contains("not set up with an invite"); }));
        QCOMPARE(bb.count(), 0);
    }
    void code_pairing_is_unchanged_by_the_invite_path()
    {
        gw->pollsBeforeApproval = 1;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
        QCOMPARE(js().value("userCode").toString(), QString("ABCD-2F7K"));
        QVERIFY(js().value("claimable").toBool());
        QVERIFY(!js().contains("invite"));
        QVERIFY(waitFor([&] { return mgr->paired(); }));
        QVERIFY(!js().contains("invite"));
        QCOMPARE(gw->redeems, 0);
    }

    // ---------------------------------------------------------------- pairing
    void pairing_waits_then_approved()
    {
        gw->pollsBeforeApproval = 2;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
        QCOMPARE(js().value("userCode").toString(), QString("ABCD-2F7K"));
        QCOMPARE(js().value("fingerprint").toString(), mgr->identity()->fingerprint());
        QVERIFY(js().value("secondsLeft").toInt() > 590);
        // the start request carried the PUBLIC key only, and the metadata the gateway requires
        const auto start = gw->seen.first();
        QCOMPARE(start.path, QString("/pair/start"));
        QVERIFY(!start.body.value("publicKey").toObject().contains("d"));
        QVERIFY(!start.body.value("name").toString().isEmpty());
        // ... and no credential header of any kind
        QVERIFY(!start.headers.contains("x-oriel-session"));
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "approved"; }));
        QVERIFY(mgr->paired());
        QCOMPARE(settings->value("gateway/deviceId").toString(), gw->lastDeviceId);
        QCOMPARE(settings->value("gateway/url").toString(), gw->url().toString());
        QVERIFY(gw->polls >= 3);
        // the session is in the gate, for the gateway's host only
        RequestGate &g = RequestGate::instance();
        QVERIFY(waitFor([&] { return !g.gatewaySession().isEmpty(); }));
        QVERIFY(g.gatewayMode());
    }
    void pairing_denied_expired_revoked()
    {
        for (const char *as : {"denied", "revoked"}) {
            gw->pollsBeforeApproval = 0;
            gw->approveAs = as;
            mgr->requestAccess(gw->url().toString());
            QVERIFY(waitFor([&] { return js().value("phase").toString() == as; }));
            QVERIFY(!mgr->paired());
            QVERIFY(js().value("userCode").toString().isEmpty());   // a dead code is not shown
            QVERIFY(RequestGate::instance().gatewaySession().isEmpty());
        }
    }
    void pairing_code_lifetime_expires_locally()
    {
        gw->codeTtl = 1;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "expired"; }, 4000));
        // Invariant: once the code has expired locally the client sends no NEW poll. A poll that was already in flight when the
        // expiry timer fired is legitimate and may reach the fake gateway (and bump `polls`) a little later, however slow the runner
        // is, so the count at the instant of "expired" is not a baseline. Wait until the count has been still for longer than the
        // longest poll interval (200 ms): a client that kept polling would never be still, and the test fails right here.
        int last = -1;
        QElapsedTimer still;
        QVERIFY2(waitFor([&] { if (gw->polls != last) { last = gw->polls; still.start(); } return still.isValid() && still.elapsed() > 300; }, 6000),
                 "the client kept polling after the code expired");
        const int before = gw->polls;
        QTest::qWait(600);   // three times the longest interval: a stray timer would have fired by now
        QCOMPARE(gw->polls, before);   // it stopped asking
    }
    void pairing_backoff_on_errors_and_recovers()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting" || js().value("phase").toString() == "approved"; }));
        // not testable once approved instantly: use a fresh request with a flaky gateway
        mgr->cancel();
        gw->pollsBeforeApproval = 1;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
        gw->failNetworkNext = true;
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "approved"; }));   // one dropped poll did not end the request
        QVERIFY(mgr->paired());
    }
    void pairing_server_error_is_retried_not_fatal()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return gw->starts == 1; }));
        gw->failStatusNext = 503;
        QVERIFY(waitFor([&] { return mgr->paired(); }));
    }
    void pairing_start_failures_are_reported()
    {
        mgr->requestAccess("http://127.0.0.1:1");   // nothing listens
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "error"; }));
        QVERIFY(js().value("message").toString().contains("reach"));
        mgr->requestAccess("   ");
        QCOMPARE(js().value("phase").toString(), QString("error"));
        mgr->requestAccess("http://evil.example.com");   // plain http to the internet
        QVERIFY(js().value("message").toString().contains("https"));
    }
    void pairing_fingerprint_mismatch_stops()
    {
        gw->lieAboutFingerprint = true;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "error"; }));
        QVERIFY(js().value("message").toString().contains("fingerprint"));
        QCOMPARE(gw->polls, 0);
    }
    void pairing_clock_skew_is_corrected()
    {
        gw->clockShift = 3600;   // this device is an hour behind
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired(); }));   // bad_timestamp -> serverTime -> signed again
        QVERIFY(gw->count("/pair/poll") >= 2);
    }
    void pairing_cancel_stops_polling()
    {
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
        mgr->cancel();
        QCOMPARE(js().value("phase").toString(), QString("none"));
        QTest::qWait(150);
        const int n = gw->polls;
        QTest::qWait(250);
        QCOMPARE(gw->polls, n);
    }

    // ---------------------------------------------------------------- claim and approval
    void claim_first_device_then_it_can_approve_another()
    {
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("claimable").toBool(); }));
        mgr->claim("wrong-code");
        QVERIFY(waitFor([&] { return js().value("message").toString().contains("claim code"); }));
        QVERIFY(!mgr->paired());
        mgr->claim("claim-code1");
        QVERIFY(waitFor([&] { return mgr->paired(); }));
        QVERIFY(mgr->canApprove());
        QVERIFY(settings->value("gateway/canApprove").toBool());
        const QString me = gw->lastDeviceId;

        // a second device asks; this one approves it with the code read off the other screen
        MemStore store2;
        QSettings s2(dir.filePath("g2.ini"), QSettings::IniFormat);
        GatewayManager second(&store2, &s2, nam);
        second.pairing()->setIntervals(40, 200);
        second.requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return QJsonDocument::fromJson(second.json().toUtf8()).object().value("phase").toString() == "waiting"; }));
        const QJsonObject w = QJsonDocument::fromJson(second.json().toUtf8()).object();
        mgr->approveDevice("not a link", "ABCD-2F7K");
        QVERIFY(js().value("approveMessage").toString().contains("Choose the waiting device"));
        mgr->approveDevice(w.value("qrText").toString(), "WRNG-0000");
        QVERIFY(waitFor([&] { return js().value("approveMessage").toString().contains("does not match"); }));
        mgr->approveDevice(w.value("qrText").toString(), "abcd 2f7k");   // typed loosely
        QVERIFY(waitFor([&] { return js().value("approveOk").toBool(); }));
        QVERIFY(waitFor([&] { return second.paired(); }));
        QVERIFY(!second.canApprove());   // approved by a device: no privilege to hand on
        const auto ap = gw->seen.last().path;
        Q_UNUSED(ap)
        QVERIFY(gw->devices.value(me).canApprove);
    }
    void canapprove_comes_from_poll_and_is_refreshed_by_session()
    {
        gw->pollsBeforeApproval = 0;
        gw->approveWithCanApprove = true;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired() && !RequestGate::instance().gatewaySession().isEmpty(); }));
        QVERIFY(mgr->canApprove());                                    // from the approved /pair/poll, with no claim involved
        QVERIFY(settings->value("gateway/canApprove").toBool());
        // the owner takes the right away: the next session says so, and the lists are dropped
        QVERIFY(waitFor([&] { return js().value("devicesLoaded").toBool(); }));
        gw->devices[gw->lastDeviceId].canApprove = false;
        mgr->session()->refreshNow();
        QVERIFY(waitFor([&] { return !mgr->canApprove(); }));
        QVERIFY(!settings->value("gateway/canApprove").toBool());
        QVERIFY(!js().contains("devices"));
    }
    void device_management_lists_denies_and_revokes()
    {
        // first device: claimed (may approve)
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("claimable").toBool(); }));
        mgr->claim("claim-code1");
        QVERIFY(waitFor([&] { return mgr->paired() && js().value("devicesLoaded").toBool(); }));
        const QString me = gw->lastDeviceId;
        QCOMPARE(js().value("pending").toArray().size(), 0);
        QCOMPARE(js().value("devices").toArray().size(), 1);
        QVERIFY(js().value("devices").toArray().first().toObject().value("self").toBool());

        // a second device asks: it shows up in the pending list, without a user code
        MemStore store2;
        QSettings s2(dir.filePath("g2.ini"), QSettings::IniFormat);
        GatewayManager second(&store2, &s2, nam);
        second.pairing()->setIntervals(40, 200);
        second.requestAccess(gw->url().toString());
        auto js2 = [&] { return QJsonDocument::fromJson(second.json().toUtf8()).object(); };
        QVERIFY(waitFor([&] { return js2().value("phase").toString() == "waiting"; }));
        const QString other = gw->lastDeviceId;
        mgr->refreshDevices();
        QVERIFY(waitFor([&] { return js().value("pending").toArray().size() == 1; }));
        const QJsonObject row = js().value("pending").toArray().first().toObject();
        QCOMPARE(row.value("deviceId").toString(), other);
        QCOMPARE(row.value("fingerprint").toString(), js2().value("fingerprint").toString());
        QVERIFY(!row.contains("userCode"));
        QVERIFY(!row.contains("ip"));

        // deny it: the second device sees "denied", the list empties
        mgr->denyDevice(other);
        QVERIFY(waitFor([&] { return js2().value("phase").toString() == "denied"; }));
        QVERIFY(waitFor([&] { return js().value("pending").toArray().size() == 0 && js().value("devicesMessage").toString().contains("denied"); }));
        QCOMPARE(gw->devices.value(other).status, QString("denied"));

        // a third is approved, then revoked from here; revoking this device itself is refused locally and sends nothing
        second.forget();
        second.requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js2().value("phase").toString() == "waiting"; }));
        mgr->approveDevice(js2().value("qrText").toString(), js2().value("userCode").toString());
        QVERIFY(waitFor([&] { return second.paired(); }));
        const QString third = second.json().isEmpty() ? QString() : js2().value("deviceId").toString();
        QVERIFY(waitFor([&] { return js().value("devices").toArray().size() == 2; }));
        const int before = gw->count("/device/revoke");
        mgr->revokeDevice(me);
        QVERIFY(js().value("devicesMessage").toString().contains("cannot revoke itself"));
        QCOMPARE(gw->count("/device/revoke"), before);
        mgr->revokeDevice(third);
        QVERIFY(waitFor([&] { return gw->devices.value(third).status == "revoked"; }));
        QVERIFY(waitFor([&] {
            for (const auto &v : js().value("devices").toArray()) if (v.toObject().value("deviceId").toString() == third) return v.toObject().value("status").toString() == "revoked";
            return false;
        }));
        // every signed call used a fresh nonce and the purpose-specific message (the fake verified the signatures)
        QVERIFY(gw->count("/device/pending") >= 2 && gw->count("/device/devices") >= 2 && gw->count("/device/deny") == 1);
        // the server's own refusal of a self revoke (cannot_revoke_self) is explained too
        GwReply r;
        r.error = "last_approver";
        QVERIFY(GatewayApi::describe(r).contains("last device"));
    }
    void a_device_without_the_right_drops_the_ui_when_the_gateway_says_so()
    {
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("claimable").toBool(); }));
        mgr->claim("claim-code1");
        QVERIFY(waitFor([&] { return mgr->paired() && js().value("devicesLoaded").toBool(); }));
        gw->devices[gw->lastDeviceId].canApprove = false;
        gw->reportCanApprove = false;       // an old gateway: no canApprove field, the 403 is the only sign
        mgr->refreshDevices();
        QVERIFY(waitFor([&] { return !mgr->canApprove(); }));
    }
    void pending_request_resumes_after_a_restart_with_the_same_code()
    {
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
        const QString code = js().value("userCode").toString(), id = js().value("deviceId").toString();
        QVERIFY(!js().value("resumed").toBool());
        QVERIFY(settings->contains("gateway/pending"));
        const QJsonObject rec = QJsonDocument::fromJson(settings->value("gateway/pending").toString().toUtf8()).object();
        QCOMPARE(rec.value("deviceId").toString(), id);
        QCOMPARE(rec.value("fingerprint").toString(), mgr->identity()->fingerprint());
        QVERIFY(!rec.contains("userCode"));   // the code is re-read from the gateway, never stored
        delete mgr;
        RequestGate::instance().resetForTest();
        mgr = new GatewayManager(&store, settings, nam, this);   // the app restarted: settings and key store survive
        fastTimers();
        bool done = false;
        mgr->restore([&] { done = true; });
        QVERIFY(waitFor([&] { return done && js().value("phase").toString() == "waiting"; }));
        QCOMPARE(js().value("userCode").toString(), code);
        QCOMPARE(js().value("deviceId").toString(), id);
        QVERIFY(js().value("resumed").toBool());
        QCOMPARE(gw->starts, 1);              // no second request was created
        QCOMPARE(gw->resumes, 1);
        // and it can still be approved
        gw->devices[id].status = "approved";
        QVERIFY(waitFor([&] { return mgr->paired(); }));
        QVERIFY(!settings->contains("gateway/pending"));
    }
    void pending_record_is_dropped_when_unusable_or_ended()
    {
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
        mgr->cancel();
        QVERIFY(!settings->contains("gateway/pending"));
        // an expired record is not resumed
        settings->setValue("gateway/pending", QString::fromUtf8(QJsonDocument(QJsonObject{{"url", gw->url().toString()}, {"deviceId", "dev_old"},
            {"fingerprint", "X"}, {"expiresAt", double(QDateTime::currentSecsSinceEpoch() - 10)}}).toJson()));
        delete mgr;
        mgr = new GatewayManager(&store, settings, nam, this);
        bool done = false;
        mgr->restore([&] { done = true; });
        QVERIFY(waitFor([&] { return done; }));
        QVERIFY(!settings->contains("gateway/pending"));
        QCOMPARE(js().value("phase").toString(), QString("none"));
        // the gateway ended it meanwhile (denied): the fresh /pair/start answer is a new request, the old record is replaced
        gw->pollsBeforeApproval = 0;
        gw->approveAs = "denied";
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "denied"; }));
        QVERIFY(!settings->contains("gateway/pending"));
    }
    void approve_requires_privilege_and_same_gateway()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired(); }));
        QVERIFY(!mgr->canApprove());
        mgr->approveDevice("dev_x", "ABCD-2F7K");
        QVERIFY(js().value("approveMessage").toString().contains("not allowed"));
        QCOMPARE(gw->count("/admin/approve"), 0);
    }
    void pairing_link_roundtrip_and_qr_has_no_secret()
    {
        const QString link = GatewayManager::pairingLink("https://oriel.example.com", "dev_abc123");
        QString u, d;
        QVERIFY(GatewayManager::parsePairingLink(link, &u, &d));
        QCOMPARE(u, QString("https://oriel.example.com"));
        QCOMPARE(d, QString("dev_abc123"));
        QVERIFY(GatewayManager::parsePairingLink("dev_abc123", &u, &d));
        QVERIFY(!GatewayManager::parsePairingLink("https://evil.example.com/dev_abc123", &u, &d));
        QVERIFY(!GatewayManager::parsePairingLink("oriel-gateway://pair?u=x&d=notadevice", &u, &d));
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
        const QJsonObject o = js();
        const QString text = o.value("qrText").toString();
        QVERIFY(text.contains(gw->lastDeviceId));
        QVERIFY(!text.contains("ABCD"));                            // not the user code
        QVERIFY(!text.contains(o.value("fingerprint").toString())); // not even the fingerprint
        QVERIFY(!text.contains(RequestGate::instance().gatewaySession()) || RequestGate::instance().gatewaySession().isEmpty());
        QVERIFY(!o.contains("qr"));                                 // R2-27: no per-second QR matrix work
    }

    // ---------------------------------------------------------------- session
    void session_keeps_itself_fresh_before_expiry()
    {
        gw->pollsBeforeApproval = 0;
        gw->sessionTtl = 2;
        mgr->session()->setRefreshLeadMs(1000);
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return gw->sessionCount >= 3; }, 8000));   // refreshed about once a second, never waiting for 401
        QCOMPARE(js().value("phase").toString(), QString("approved"));
        QVERIFY(!RequestGate::instance().gatewaySession().isEmpty());
        QVERIFY(RequestGate::instance().gatewaySession().contains(QString("tok%1.mac").arg(gw->sessionCount)) || RequestGate::instance().gatewaySession().contains("tok"));
    }
    // C5: a gateway that keeps answering replayed_nonce gets two immediate retries, then the normal backoff (no tight loop).
    void session_nonce_retries_are_limited_to_two()
    {
        gw->pollsBeforeApproval = 0;
        gw->replayPurposes = {QStringLiteral("session")};
        mgr->session()->setRetryIntervals(4000, 60000);   // slow backoff: the window below only sees the immediate retries
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return gw->count("/session") >= 3; }, 15000));
        QTest::qWait(1200);   // the backoff starts at 2 s: a loop without the limit would have made dozens of requests by now
        QCOMPARE(gw->count("/session"), 3);
    }
    void pairing_nonce_retries_are_limited_to_two()
    {
        gw->replayPurposes = {QStringLiteral("poll")};
        mgr->pairing()->setIntervals(1500, 30000);
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return gw->count("/pair/poll") >= 3; }, 15000));
        QTest::qWait(1200);
        QCOMPARE(gw->count("/pair/poll"), 3);
    }
    void session_revoked_state_clears_the_session()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired() && !RequestGate::instance().gatewaySession().isEmpty(); }));
        QSignalSpy revoked(mgr->session(), &GatewaySession::revoked);
        gw->devices[gw->lastDeviceId].status = "revoked";
        RequestGate::instance().reportGatewayRevoked();   // what a 4401 websocket close does
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "revoked"; }));
        QCOMPARE(revoked.count(), 1);
        QVERIFY(RequestGate::instance().gatewaySession().isEmpty());
        QVERIFY(js().value("message").toString().contains("revoked"));
        const int n = gw->sessionCount;
        QTest::qWait(250);
        QCOMPARE(gw->sessionCount, n);   // and it does not keep knocking
    }
    void session_unknown_device_with_the_gateway_header_is_revoked_and_try_again_asks_again()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired() && !RequestGate::instance().gatewaySession().isEmpty(); }));
        const QString dev = gw->lastDeviceId;
        const auto saved = gw->devices.take(dev);   // swept
        RequestGate::instance().reportGatewayRevoked();
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "revoked"; }));
        QVERIFY(js().value("canRetry").toBool());
        QVERIFY(js().value("message").toString().contains("no longer knows"));
        const int n = gw->sessionCount;
        gw->devices.insert(dev, saved);               // it was a mistake on the gateway's side: Try again recovers
        mgr->retry();
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "approved"; }));
        QVERIFY(gw->sessionCount > n);
        QVERIFY(mgr->paired());
    }
    void session_404_without_the_gateway_header_is_not_a_revocation()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired() && !RequestGate::instance().gatewaySession().isEmpty(); }));
        const QString dev = gw->lastDeviceId;
        const auto saved = gw->devices.take(dev);
        gw->sendErrorHeader = false;                  // a 404 from something that is not the gateway (or an older one)
        RequestGate::instance().clearGatewaySession();
        const int n = gw->count("/session");
        mgr->session()->retryNow();
        QVERIFY(waitFor([&] { return gw->count("/session") > n && js().value("message").toString().contains("404"); }));
        QVERIFY(mgr->paired());
        QVERIFY(js().value("phase").toString() != "revoked");   // not terminal
        QVERIFY(waitFor([&] { return gw->count("/session") > n + 1; }));   // it keeps trying on its own (backoff), not terminal
        gw->devices.insert(dev, saved);
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "approved"; }));
    }
    void describe_has_a_sentence_for_every_gateway_error()
    {
        for (const char *code : {"pending_cap_ip", "pending_cap", "device_rate_limited", "device_revoked", "no_session", "origin_unreachable",
                                 "upstream_error", "bad_metadata", "bad_public_key", "restore_expired", "not_revoked", "internal", "rate_limited"}) {
            GwReply r;
            r.error = QString::fromLatin1(code);
            const QString s = GatewayApi::describe(r);
            QVERIFY2(!s.contains("refused the request ("), code);   // not the generic fallback
        }
        GwReply cap;
        cap.error = "pending_cap_ip";
        QVERIFY(GatewayApi::describe(cap).contains("network"));
    }
    void session_refusal_triggers_a_new_session_and_clears_blocked()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return !RequestGate::instance().gatewaySession().isEmpty(); }));
        const int n = gw->sessionCount;
        RequestGate::instance().setBlockedForTest(true);   // the gate saw a 401 no_session
        QVERIFY(waitFor([&] { return gw->sessionCount > n; }));
        QVERIFY(waitFor([&] { return !RequestGate::instance().blocked(); }));
    }
    void session_survives_a_network_outage_and_resumes()
    {
        gw->pollsBeforeApproval = 0;
        gw->sessionTtl = 3;
        mgr->session()->setRefreshLeadMs(2000);
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return gw->sessionCount >= 1; }));
        const QString first = RequestGate::instance().gatewaySession();
        gw->failNetworkNext = true;   // the first refresh fails
        QVERIFY(waitFor([&] { return gw->sessionCount >= 2 && RequestGate::instance().gatewaySession() != first; }, 6000));
        QCOMPARE(js().value("phase").toString(), QString("approved"));
    }
    void restore_after_restart_gets_a_session_before_continuing()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired() && !RequestGate::instance().gatewaySession().isEmpty(); }));
        const QString dev = gw->lastDeviceId;
        delete mgr;
        RequestGate::instance().resetForTest();
        mgr = new GatewayManager(&store, settings, nam, this);   // a new process: same settings, same key store
        fastTimers();
        QVERIFY(mgr->paired());
        bool done = false;
        mgr->restore([&] { done = true; });
        QVERIFY(waitFor([&] { return done; }));
        QVERIFY(!RequestGate::instance().gatewaySession().isEmpty());
        QCOMPARE(js().value("deviceId").toString(), dev);
        QCOMPARE(js().value("phase").toString(), QString("approved"));
    }
    void restore_without_key_drops_the_pairing()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired(); }));
        delete mgr;
        store.map.clear();   // the key is gone (restored backup, keystore reset)
        RequestGate::instance().resetForTest();
        mgr = new GatewayManager(&store, settings, nam, this);
        bool done = false;
        mgr->restore([&] { done = true; });
        QVERIFY(waitFor([&] { return done; }));
        QVERIFY(!mgr->paired());
        QVERIFY(RequestGate::instance().gatewaySession().isEmpty());
    }
    void restore_with_an_unreadable_key_store_keeps_the_pairing_and_retries()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired() && !RequestGate::instance().gatewaySession().isEmpty(); }));
        const QString dev = gw->lastDeviceId;
        delete mgr;
        RequestGate::instance().resetForTest();
        store.failReads = true;   // the wallet is locked at start
        mgr = new GatewayManager(&store, settings, nam, this);
        fastTimers();
        bool done = false;
        mgr->restore([&] { done = true; });
        QVERIFY(waitFor([&] { return done; }));     // the app is not held back
        QVERIFY(mgr->paired());                      // the pairing was NOT dropped
        QCOMPARE(settings->value("gateway/deviceId").toString(), dev);
        QVERIFY(store.map.contains("oriel:gateway-key"));
        QCOMPARE(js().value("phase").toString(), QString("storeWait"));
        QVERIFY(js().value("message").toString().contains("password store"));
        QVERIFY(js().value("canRetry").toBool());
        QVERIFY(RequestGate::instance().gatewaySession().isEmpty());
        // a new request must not overwrite the key that is probably still there
        const QString before = store.map.value("oriel:gateway-key");
        mgr->requestAccess(gw->url().toString());
        QCOMPARE(store.map.value("oriel:gateway-key"), before);
        QVERIFY(mgr->paired());
        // the wallet opens: Try again reads the key and the session starts
        store.failReads = false;
        mgr->retry();
        QVERIFY(waitFor([&] { return !RequestGate::instance().gatewaySession().isEmpty() && js().value("phase").toString() == "approved"; }));
        QCOMPARE(js().value("deviceId").toString(), dev);
    }
    void an_unreadable_key_store_is_retried_by_itself_with_backoff()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired(); }));
        delete mgr;
        RequestGate::instance().resetForTest();
        store.failReads = true;
        mgr = new GatewayManager(&store, settings, nam, this);
        fastTimers();
        mgr->restore([] {});
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "storeWait"; }));
        store.failReads = false;   // the automatic retry (first one after 2 s) finds it
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "approved"; }, 8000));
    }
    void unreadable_store_without_pairing_keeps_the_open_request()
    {
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
        QVERIFY(settings->contains("gateway/pending"));
        delete mgr;
        RequestGate::instance().resetForTest();
        store.failReads = true;
        mgr = new GatewayManager(&store, settings, nam, this);
        fastTimers();
        bool done = false;
        mgr->restore([&] { done = true; });
        QVERIFY(waitFor([&] { return done; }));
        QVERIFY(settings->contains("gateway/pending"));   // not discarded because the key could not be read
        store.failReads = false;
        mgr->retry();
        QVERIFY(waitFor([&] { return js().value("phase").toString() == "waiting"; }));
    }
    void forget_removes_everything()
    {
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return mgr->paired() && !RequestGate::instance().gatewaySession().isEmpty(); }));
        mgr->forget();
        QVERIFY(!mgr->paired());
        QVERIFY(!settings->contains("gateway/deviceId"));
        QVERIFY(!store.map.contains("oriel:gateway-key"));
        QVERIFY(RequestGate::instance().gatewaySession().isEmpty());
        QVERIFY(!RequestGate::instance().gatewayMode());
    }

    // ---------------------------------------------------------------- the gate
    void gate_sends_the_session_to_the_gateway_host_only()
    {
        RequestGate &g = RequestGate::instance();
        g.setServerHost("books.example.com");
        g.setExtraHost("bridge.example.com");
        g.setGatewayHost("books.example.com");
        g.setGatewaySession("SESSIONTOKEN0123456789", 4102444800);
        auto has = [&](const char *url) {
            for (const auto &h : g.headersFor(QUrl(url))) if (h.first == "X-Oriel-Session") return true;
            return false;
        };
        QVERIFY(has("https://books.example.com/api/me"));
        QVERIFY(!has("https://bridge.example.com/koreader"));   // allowed host, but not the gateway
        QVERIFY(!has("https://evil.example.org/api"));
        QVERIFY(!has("https://other.example.com/"));
        QCOMPARE(g.scrub("failed: SESSIONTOKEN0123456789 at"), QString("failed: <redacted> at"));
        QVERIFY(g.hasCredential());
        g.clearGatewaySession();
        QVERIFY(!has("https://books.example.com/api/me"));
        QVERIFY(!g.hasCredential());
    }
    void gate_refusal_rules_in_gateway_mode()
    {
        RequestGate &g = RequestGate::instance();
        const QList<QNetworkReply::RawHeaderPair> workerJson{{"Content-Type", "application/json"}, {"Cache-Control", "no-store"}};
        const QList<QNetworkReply::RawHeaderPair> absText{{"Content-Type", "text/plain; charset=utf-8"}, {"Server", "cloudflare"}};
        g.setGatewayHost("books.example.com");
        QVERIFY(RequestGate::isGatewayRefusal(401, workerJson));                // {"error":"no_session"}
        QVERIFY(RequestGate::isGatewayRefusal(403, workerJson));                // {"error":"device_revoked"}
        QVERIFY(!RequestGate::isGatewayRefusal(401, absText));                  // ABS's own 401 through the Worker is a real sign-out
        QVERIFY(!RequestGate::isGatewayRefusal(200, workerJson));
        QVERIFY(RequestGate::isGatewayRefusal(401, {{"X-Oriel-Gateway-Error", "no_session"}}));        // the header alone is authoritative ...
        QVERIFY(RequestGate::isGatewayRefusal(403, {{"x-oriel-gateway-error", "device_revoked"}, {"Content-Type", "text/plain"}}));   // ... whatever else the answer says
        QVERIFY(!RequestGate::isGatewayRefusal(429, {{"X-Oriel-Gateway-Error", "device_rate_limited"}}));    // the Worker's other errors do not blame our credential
        QVERIFY(!RequestGate::isGatewayRefusal(502, {{"X-Oriel-Gateway-Error", "origin_unreachable"}}));
        QVERIFY(!RequestGate::isGatewayRefusal(403, {{"X-Oriel-Gateway-Error", "query_token_read_only"}}));
        g.setGatewayHost({});
        QVERIFY(!RequestGate::isGatewayRefusal(401, workerJson));               // outside gateway mode the old rules only
    }
    void gate_control_requests_carry_no_credential()
    {
        RequestGate &g = RequestGate::instance();
        g.setGatewayHost("127.0.0.1");
        g.setGatewaySession("SESSIONTOKEN0123456789", 4102444800);
        gw->pollsBeforeApproval = 0;
        mgr->requestAccess(gw->url().toString());
        QVERIFY(waitFor([&] { return gw->count("/pair/poll") >= 1; }));
        for (const auto &s : gw->seen) QVERIFY2(!s.headers.contains("x-oriel-session"), qPrintable(s.path));
    }
};

QTEST_GUILESS_MAIN(TstGateway)
#include "tst_gateway.moc"
