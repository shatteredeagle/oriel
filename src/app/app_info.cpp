// SPDX-License-Identifier: MIT
#include "app_info.h"
#include <QFile>
#include <QSysInfo>

// Set by CMake (cmake/OrielVersion.cmake); the fallbacks only matter for a build outside the project's CMake.
#ifndef ABP_VERSION
#define ABP_VERSION "0.0.0"
#endif
#ifndef ABP_BUILD_ID
#define ABP_BUILD_ID ""
#endif

namespace abp {

QString AppInfo::version() { return QStringLiteral(ABP_VERSION); }
QString AppInfo::buildId() { return QStringLiteral(ABP_BUILD_ID); }

QString AppInfo::fullVersion()
{
    return buildId().isEmpty() ? version() : version() + QLatin1Char('+') + buildId();
}

QString AppInfo::displayName() { return QStringLiteral("Oriel ") + version(); }
QString AppInfo::copyText() { return QStringLiteral("Oriel ") + fullVersion(); }

QString AppInfo::logHeader()
{
    return QStringLiteral("Oriel %1 (Qt %2, %3)").arg(fullVersion(), QString::fromLatin1(qVersion()), QSysInfo::productType());
}

QString AppInfo::readNotices(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readAll());
}

} // namespace abp
