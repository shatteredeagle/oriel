// SPDX-License-Identifier: MIT
#include "platform_services.h"
#include <QGuiApplication>
#include <algorithm>
#include <cmath>

namespace abp {

PlatformServices::PlatformServices(QObject *parent) : QObject(parent)
{
    refresh();
    if (qGuiApp)
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState s) {
            if (s == Qt::ApplicationActive) refresh();
#ifdef Q_OS_IOS
            // Leaving the foreground: keep the process alive long enough for the last sync / session close to finish.
            if (s == Qt::ApplicationActive) ios::endBackgroundGrace();
            else ios::beginBackgroundGrace(25);
#endif
        });
}

bool PlatformServices::canOpenAppInfo() const
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    return true;
#else
    return false;
#endif
}

bool PlatformServices::canShareLog() const
{
#ifdef Q_OS_ANDROID
    return true;
#else
    return false;
#endif
}

bool PlatformServices::canShareText() const
{
#ifdef Q_OS_ANDROID
    return true;
#else
    return false;
#endif
}

void PlatformServices::shareText(const QString &text, const QString &title)
{
#ifdef Q_OS_ANDROID
    if (!android::shareText(text, title)) qWarning("platform: could not share the text");
#else
    Q_UNUSED(text); Q_UNUSED(title);
#endif
}

void PlatformServices::announce(const QString &text)
{
#ifdef Q_OS_ANDROID
    android::announce(text);
#else
    Q_UNUSED(text);
#endif
}

void PlatformServices::openAppInfo()
{
#ifdef Q_OS_ANDROID
    if (!android::openAppInfo()) qWarning("platform: could not open the app info page");
#elif defined(Q_OS_IOS)
    if (!ios::openAppInfo()) qWarning("platform: could not open the settings page");
#endif
}

bool PlatformServices::needsNotificationPermission() const
{
#ifdef Q_OS_ANDROID
    return android::needsNotificationPermission();
#else
    return false;
#endif
}

bool PlatformServices::notificationsEnabled() const
{
#ifdef Q_OS_ANDROID
    return android::notificationsEnabled();
#else
    return false;
#endif
}

bool PlatformServices::openNotificationSettings()
{
#ifdef Q_OS_ANDROID
    return android::openNotificationSettings();
#else
    return false;
#endif
}

void PlatformServices::answerNotificationPrompt(bool allow)
{
#ifdef Q_OS_ANDROID
    android::answerNotificationPrompt(allow);
#else
    Q_UNUSED(allow);
#endif
}

void PlatformServices::shareLog()
{
#ifdef Q_OS_ANDROID
    if (!android::shareLog()) qWarning("platform: could not share the log");
#endif
}

void PlatformServices::setKeepScreenOn(bool on)
{
    if (on == m_keepOn) return;
    m_keepOn = on;
#ifdef Q_OS_ANDROID
    android::setKeepScreenOn(on);
#elif defined(Q_OS_IOS)
    ios::setKeepScreenOn(on);
#endif
    emit keepScreenOnChanged();
}

void PlatformServices::refresh()
{
#ifdef Q_OS_ANDROID
    setFontScale(android::readFontScale());
#elif defined(Q_OS_IOS)
    setFontScale(ios::readFontScale());
#endif
}

void PlatformServices::setFontScale(double s)
{
    s = std::isfinite(s) && s > 0 ? std::clamp(s, 0.5, 3.0) : 1.0;
    if (qFuzzyCompare(s, m_fontScale)) return;
    m_fontScale = s;
    emit fontScaleChanged();
}

} // namespace abp
