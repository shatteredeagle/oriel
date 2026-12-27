// SPDX-License-Identifier: MIT
#include "server_probe.h"
#include "abs_client.h"
#include "request_gate.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QPointer>

namespace abp {

QString ProbeResult::kindName(Kind k)
{
    switch (k) {
    case Kind::Direct: return QStringLiteral("direct");
    case Kind::Gateway: return QStringLiteral("gateway");
    case Kind::Refused: return QStringLiteral("refused");
    case Kind::NotAbs: return QStringLiteral("notabs");
    case Kind::Unreachable: return QStringLiteral("unreachable");
    }
    return QStringLiteral("unreachable");
}

ServerProbe::ServerProbe(QNetworkAccessManager *nam, QObject *parent) : QObject(parent), m_api(nam, this), m_nam(nam) {}

void ServerProbe::cancel()
{
    ++m_gen;
    m_running = false;
    if (m_reply) { m_reply->disconnect(this); m_reply->abort(); m_reply->deleteLater(); m_reply = nullptr; }
}

void ServerProbe::start(const QString &address)
{
    cancel();
    m_running = true;
    const int gen = m_gen;
    const QUrl base(address);
    m_res = ProbeResult();
    m_res.address = address;
    m_res.host = base.port() > 0 ? QStringLiteral("%1:%2").arg(base.host(), QString::number(base.port())) : base.host();
    m_res.origin = base.scheme() + QStringLiteral("://") + m_res.host;
    if (!base.isValid() || base.host().isEmpty() || (base.scheme() != QLatin1String("http") && base.scheme() != QLatin1String("https"))) {
        done(ProbeResult::Kind::Unreachable, tr("That does not look like a server address. Check it and try again."), gen);
        return;
    }
    QUrl u = base;
    QString p = u.path();
    while (p.endsWith(QLatin1Char('/'))) p.chop(1);
    u.setPath(p + QStringLiteral("/ping"));
    QNetworkRequest req(u);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("oriel"));
    req.setRawHeader("Accept", "application/json");
    req.setAttribute(RequestGate::kControlRequest, true);
    req.setTransferTimeout(m_timeoutMs);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    if (m_decorate) m_decorate(req);
    m_reply = m_nam->get(req);
    QNetworkReply *r = m_reply;
    connect(r, &QNetworkReply::finished, this, [this, r, gen] { onPing(r, gen); });
}

void ServerProbe::onPing(QNetworkReply *reply, int gen)
{
    if (gen != m_gen) { reply->deleteLater(); return; }
    m_reply = nullptr;
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray data = reply->isOpen() ? reply->readAll() : QByteArray();
    if (status >= 200 && status < 300 && reply->error() == QNetworkReply::NoError) {
        const QJsonDocument doc = QJsonDocument::fromJson(data);
        if (doc.isObject() && doc.object().value(QStringLiteral("success")).toBool())
            done(ProbeResult::Kind::Direct, {}, gen);
        else
            done(ProbeResult::Kind::NotAbs, tr("Something answered at this address, but it does not look like an Audiobookshelf server."), gen);
        return;
    }
    if (status == 0) {
        done(ProbeResult::Kind::Unreachable, tr("Can’t reach %1. %2").arg(m_res.host, AbsClient::connectionProblem(reply->error())), gen);
        return;
    }
    if (!reply->rawHeader("X-Oriel-Gateway-Error").trimmed().isEmpty()) {   // only the Worker sets it
        done(ProbeResult::Kind::Gateway, {}, gen);
        return;
    }
    const QUrl loc = reply->url().resolved(QUrl(QString::fromLatin1(reply->rawHeader("Location"))));
    const bool refusal = RequestGate::isGatewayRefusal(status, reply->rawHeaderPairs(), loc);
    bool cf = RequestGate::isAccessHost(loc.host());
    for (const auto &h : reply->rawHeaderPairs()) {
        const QByteArray k = h.first.toLower();
        if (k.startsWith("cf-access-") || (k == "server" && h.second.toLower().contains("cloudflare"))) cf = true;
    }
    if (status == 401 || status == 403 || refusal || (status >= 300 && status < 400)) {
        confirmGateway(cf, status, gen);
        return;
    }
    if (status >= 500)
        done(ProbeResult::Kind::Unreachable, tr("%1 answered with an error (HTTP %2). Try again in a moment.").arg(m_res.host).arg(status), gen);
    else
        done(ProbeResult::Kind::NotAbs, tr("Something answered at this address (HTTP %1), but it does not look like an Audiobookshelf server.").arg(status), gen);
}

// A 401/403 or an Access refusal could be a gateway, Cloudflare Access, a proxy or a sign-in page. Ask the gateway's own unauthenticated
// endpoint with an empty key: the Worker refuses it with a 4xx that carries X-Oriel-Gateway-Error, nothing else does.
void ServerProbe::confirmGateway(bool cloudflare, int status, int gen)
{
    m_api.setBaseUrl(QUrl(m_res.origin));
    QPointer<ServerProbe> self(this);
    m_api.pairStart({}, QStringLiteral("probe"), QStringLiteral("probe"), QStringLiteral("0"), [self, cloudflare, status, gen](const GwReply &r) {
        if (!self || gen != self->m_gen) return;
        if (r.fromGateway && r.http >= 400 && r.http < 500) { self->done(ProbeResult::Kind::Gateway, {}, gen); return; }
        if (cloudflare || (status >= 300 && status < 400))
            self->done(ProbeResult::Kind::Refused, ServerProbe::tr("%1 is protected by Cloudflare Access and refused Oriel. If you have a service token, add it under Advanced, then continue.").arg(self->m_res.host), gen);
        else
            self->done(ProbeResult::Kind::Refused, ServerProbe::tr("%1 answered “not authorised” (HTTP %2), but it is not an Audiobookshelf server or an Oriel gateway. A proxy or a sign-in page may be in front of it.").arg(self->m_res.host).arg(status), gen);
    });
}

void ServerProbe::done(ProbeResult::Kind k, const QString &message, int gen)
{
    if (gen != m_gen) return;
    m_running = false;
    m_res.kind = k;
    m_res.message = message;
    emit finished(m_res);
}

} // namespace abp
