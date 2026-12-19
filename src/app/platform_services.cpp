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
        });
}

bool PlatformServices::canOpenAppInfo() const
{
#ifdef Q_OS_ANDROID
    return true;
#else
    return false;
#endif
}

void PlatformServices::openAppInfo()
{
#ifdef Q_OS_ANDROID
    if (!android::openAppInfo()) qWarning("platform: could not open the app info page");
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
#endif
    emit keepScreenOnChanged();
}

void PlatformServices::refresh()
{
#ifdef Q_OS_ANDROID
    setFontScale(android::readFontScale());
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
