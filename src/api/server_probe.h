// SPDX-License-Identifier: MIT
// What is at the address the user typed, found out before any sign-in (the phone's three-step sign-in, step 1).
//
//   GET <address>/ping
//     200 {"success":true}                          -> Direct     (an Audiobookshelf server)
//     X-Oriel-Gateway-Error header                  -> Gateway    (only the Worker sets it; authoritative)
//     401/403, or a Cloudflare Access refusal       -> confirm with POST <origin>/pair/start and an empty key:
//                                                       the gateway answers 4xx with X-Oriel-Gateway-Error   -> Gateway
//                                                       anything else                                         -> Refused
//     200 that is not Audiobookshelf's JSON / 404   -> NotAbs
//     no HTTP answer (DNS, refused, TLS, timeout)   -> Unreachable (one readable sentence); a 5xx too
//
// The confirmation creates nothing on the gateway (the key is empty, so it refuses the request before it stores anything). Both requests are
// control requests: RequestGate neither adds a credential of its own nor reads the answer as "the app is blocked", so a probe never
// starts a pairing by itself. A Cloudflare Access service token the user saved is added through the decorator (Session passes it).
#pragma once
#include "gateway_api.h"
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QObject>
#include <QString>
#include <functional>

namespace abp {

struct ProbeResult {
    enum class Kind { Direct, Gateway, Refused, NotAbs, Unreachable };
    Kind kind = Kind::Unreachable;
    QString address;   // what was probed (normalised)
    QString host;      // "books.example.com" (with :port when not the default)
    QString origin;    // "https://books.example.com[:port]": where a gateway would be paired
    QString message;   // one readable sentence for every kind but Direct and Gateway
    static QString kindName(Kind k);
};

class ServerProbe : public QObject {
    Q_OBJECT
public:
    using Decorate = std::function<void(QNetworkRequest &)>;
    explicit ServerProbe(QNetworkAccessManager *nam, QObject *parent = nullptr);

    void setDecorator(Decorate d) { m_decorate = std::move(d); }
    void setTimeoutMs(int ms) { m_timeoutMs = ms; }    // per request; test seam (default 10 s)
    void start(const QString &address);                // a normalised address (Session does that)
    void cancel();                                     // no finished() for the running probe
    bool running() const { return m_running; }

signals:
    void finished(const abp::ProbeResult &r);

private:
    void onPing(QNetworkReply *reply, int gen);
    void confirmGateway(bool cloudflare, int status, int gen);
    void done(ProbeResult::Kind k, const QString &message, int gen);
    GatewayApi m_api;
    QNetworkAccessManager *m_nam;
    Decorate m_decorate;
    ProbeResult m_res;
    QNetworkReply *m_reply = nullptr;
    int m_timeoutMs = 10000, m_gen = 0;
    bool m_running = false;
};

} // namespace abp
