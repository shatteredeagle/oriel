// SPDX-License-Identifier: MIT
#include "invite_link.h"
#include "gateway_manager.h"
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace abp {

bool validInviteToken(const QString &t)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{8,64}$"));
    return re.match(t).hasMatch();
}

QString normalizeInviteCode(const QString &text)
{
    QString c;
    for (QChar ch : text.toUpper()) {
        if (ch == QLatin1Char('-') || ch == QLatin1Char(' ')) continue;
        if (!((ch >= QLatin1Char('A') && ch <= QLatin1Char('Z')) || (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')))) return {};
        c.append(ch);
    }
    // 8 symbols (codes issued before the gateway moved to 12) or 12, shown in groups of four
    if (c.size() == 8) return c.left(4) + QLatin1Char('-') + c.mid(4);
    if (c.size() == 12) return c.left(4) + QLatin1Char('-') + c.mid(4, 4) + QLatin1Char('-') + c.mid(8);
    return QString();
}

static InviteLink fail(const QString &why)
{
    InviteLink l;
    l.error = why;
    return l;
}

static bool sameServer(const QString &a, const QString &b)
{
    const QUrl x(a), y(b);
    return x.host().toLower() == y.host().toLower() && x.port(x.scheme() == QLatin1String("http") ? 80 : 443) == y.port(y.scheme() == QLatin1String("http") ? 80 : 443);
}

InviteLink parseInvite(const QString &textIn, const QString &address)
{
    const QString text = textIn.trimmed();
    if (text.isEmpty()) return fail(QObject::tr("Paste the invite link, or type the invite code."));
    QString expected;
    if (!address.trimmed().isEmpty()) {
        QString e;
        expected = GatewayManager::normalizeGatewayUrl(address, &e);
        if (expected.isEmpty()) return fail(e);
    }
    const QString bad = QObject::tr("That is not an Oriel invite. Paste the whole link the owner sent, or type the code with the server address.");
    InviteLink out;
    QString gw, tok;
    if (text.startsWith(QLatin1String("oriel://"), Qt::CaseInsensitive)) {
        const QUrl u(text);
        if (!u.isValid() || u.host().toLower() != QLatin1String("invite")) return fail(bad);
        const QUrlQuery q(u);
        QString e;
        gw = GatewayManager::normalizeGatewayUrl(q.queryItemValue(QStringLiteral("u"), QUrl::FullyDecoded), &e);
        tok = q.queryItemValue(QStringLiteral("t"), QUrl::FullyDecoded);
        if (gw.isEmpty() || !validInviteToken(tok)) return fail(bad);
    } else if (text.startsWith(QLatin1String("http://"), Qt::CaseInsensitive) || text.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)) {
        const QUrl u(text);
        if (!u.isValid() || !u.userInfo().isEmpty()) return fail(bad);
        static const QRegularExpression pathRe(QStringLiteral("^/i/([^/]+)/?$"));
        const auto m = pathRe.match(u.path(QUrl::FullyDecoded));
        if (!m.hasMatch()) return fail(bad);
        tok = m.captured(1);
        QUrl origin;
        origin.setScheme(u.scheme().toLower());
        origin.setHost(u.host());
        if (u.port() > 0) origin.setPort(u.port());
        gw = GatewayManager::normalizeGatewayUrl(origin.toString(), nullptr);
        if (gw.isEmpty() || !validInviteToken(tok)) return fail(bad);
    } else {
        // a code or a bare token: the address is typed next to it
        const QString code = normalizeInviteCode(text);
        static const QRegularExpression codeShape(QStringLiteral("^[A-Za-z0-9]{4}[- ]?[A-Za-z0-9]{4}([- ]?[A-Za-z0-9]{4})?$"));
        if (codeShape.match(text).hasMatch() && !code.isEmpty()) { out.isCode = true; tok = code; }
        else if (validInviteToken(text) && text.size() >= 9) tok = text;
        else return fail(bad);
        if (expected.isEmpty()) return fail(QObject::tr("Enter the server address first, then the invite code."));
        gw = expected;
    }
    if (!expected.isEmpty() && !sameServer(gw, expected))
        return fail(QObject::tr("This invite is for a different server than the address you entered. Clear the address, or ask for the right invite."));
    out.ok = true;
    out.gateway = gw;
    out.token = tok;
    return out;
}

} // namespace abp
