// SPDX-License-Identifier: MIT
// Helpers for the `cast:` log lines (Settings > Share log). What must never reach the log: tokens, cookies, session ids, query strings,
// full URLs, the cover image URL. Lines are one short sentence each, in the style of `gateway: restore: paired`.
#pragma once
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace abp::cast {

// scheme://host[:port]/path with the id after /public/session/ replaced by <session>, any other id-looking segment by <id>, no query,
// no fragment, no user info. For the LOAD line: it shows where the device is sent, not what identifies the listener.
inline QString castUrlShape(const QUrl &u)
{
    if (!u.isValid() || u.isEmpty()) return QStringLiteral("(none)");
    static const QRegularExpression idLike(QStringLiteral("^(?:[0-9a-fA-F-]{16,}|[A-Za-z0-9_.~-]{24,})$"));
    const QStringList segs = u.path().split(QLatin1Char('/'));
    QStringList out;
    bool afterSession = false;
    for (const QString &seg : segs) {
        if (afterSession && !seg.isEmpty()) { out << QStringLiteral("<session>"); afterSession = false; continue; }
        afterSession = false;
        if (seg == QLatin1String("session") && !out.isEmpty() && out.last() == QLatin1String("public")) afterSession = true;
        out << (idLike.match(seg).hasMatch() ? QStringLiteral("<id>") : seg);
    }
    QString host = u.host();
    if (u.port() > 0) host += QLatin1Char(':') + QString::number(u.port());
    return u.scheme() + QStringLiteral("://") + host + out.join(QLatin1Char('/'));
}

// Free text from a device (a reason, an error string) for the log: URLs cut out, long tokens hidden, length capped.
inline QString castScrub(QString t)
{
    static const QRegularExpression url(QStringLiteral("[A-Za-z][A-Za-z0-9+.-]*://\\S+"));
    static const QRegularExpression longToken(QStringLiteral("[A-Za-z0-9_.~=-]{32,}"));
    t.replace(url, QStringLiteral("<url>"));
    t.replace(longToken, QStringLiteral("<redacted>"));
    t.replace(QLatin1Char('\n'), QLatin1Char(' '));
    if (t.size() > 120) t = t.left(120) + QStringLiteral("...");
    return t;
}

} // namespace abp::cast
