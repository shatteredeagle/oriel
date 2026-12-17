// SPDX-License-Identifier: MIT
// Redirect handling that cannot leak credentials. Qt forwards the Authorization header (and our
// ?token= query) to whatever host a redirect points at; these helpers only allow a redirect that
// stays on the same host, on the same scheme and port or upgrading http to https.
#pragma once
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

namespace abp {

inline bool redirectIsSafe(const QUrl &from, const QUrl &to)
{
    if (!to.isValid() || to.host().compare(from.host(), Qt::CaseInsensitive) != 0)
        return false;
    const QString fs = from.scheme().toLower(), ts = to.scheme().toLower();
    if (fs == ts)
        return to.port(-1) == from.port(-1);
    return fs == QLatin1String("http") && ts == QLatin1String("https");
}

// Call on the request before it is sent, then guardRedirects() on the reply it produced.
inline void prepareRedirects(QNetworkRequest &req)
{
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
}

inline void guardRedirects(QNetworkReply *reply)
{
    // reply->url() may already show the target when the signal arrives, so track the hops ourselves.
    QObject::connect(reply, &QNetworkReply::redirected, reply, [reply, from = reply->request().url()](const QUrl &to) mutable {
        if (redirectIsSafe(from, to)) {
            from = to;
            emit reply->redirectAllowed();
        } else {
            reply->abort();
        }
    });
}

} // namespace abp
