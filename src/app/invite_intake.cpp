// SPDX-License-Identifier: MIT
#include "invite_intake.h"
#include "api/invite_link.h"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QPointer>

namespace abp {

bool InviteIntake::submit(const QString &text, const QString &address)
{
    const InviteLink l = parseInvite(text, address);
    m_pending = l.ok;
    m_gateway = l.ok ? l.gateway : QString();
    m_token = l.ok ? l.token : QString();
    m_isCode = l.ok && l.isCode;
    m_error = l.ok ? QString() : l.error;
    emit changed();
    return l.ok;
}

void InviteIntake::clear()
{
    if (!m_pending && m_error.isEmpty() && m_token.isEmpty()) return;
    m_pending = m_isCode = false;
    m_gateway.clear();
    m_token.clear();
    m_error.clear();
    emit changed();
}

bool InviteIntake::handleUrl(const QUrl &url)
{
    const bool custom = url.scheme().toLower() == QLatin1String("oriel");
    if (!custom && !url.path().startsWith(QLatin1String("/i/"))) return false;
    submit(url.toString(QUrl::FullyEncoded));   // a malformed oriel:// link shows its error on the page
    emit received();
    return true;
}

void InviteIntake::onHttpsUrl(const QUrl &url)
{
    if (handleUrl(url)) return;
    // not an invite: hand it back to the system (the handler is lifted for the call so it does not come back here)
    QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
    QDesktopServices::openUrl(url);
    QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "onHttpsUrl");
}

void InviteIntake::install()
{
    QDesktopServices::setUrlHandler(QStringLiteral("oriel"), this, "onOrielUrl");
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    // App Links / universal links arrive as https URLs
    QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "onHttpsUrl");
#endif
    for (const QString &a : QCoreApplication::arguments().mid(1))   // a link passed on the command line (desktop)
        if (a.startsWith(QLatin1String("oriel://"), Qt::CaseInsensitive)) handleUrl(QUrl(a));
}

} // namespace abp
