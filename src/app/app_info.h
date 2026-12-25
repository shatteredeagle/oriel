// SPDX-License-Identifier: MIT
// `appInfo`: the one place the app's version is read (QML context property, C++ callers, log headers). Core only, so the
// headless Android core service can use it too.
// The numbers come from project(oriel VERSION ...) in CMakeLists.txt through cmake/OrielVersion.cmake (docs/releasing.md).
//   version      semantic version, no build metadata:  "0.2.0", "0.3.0-beta.1"
//   buildId      git short hash (+ "-dirty") of a dev build, empty for a release build:  "a1b2c3d", "a1b2c3d-dirty"
//   fullVersion  version[+buildId], valid semver:  "0.2.0+a1b2c3d"
//   displayName  "Oriel 0.2.0" (About title; the build id is shown on its own line)
//   copyText     what a tap on the build line copies: "Oriel 0.2.0+a1b2c3d"
//   logHeader    one line for the top of a log:  "Oriel 0.2.0+a1b2c3d (Qt 6.12.0, linux)"
#pragma once
#include <QObject>
#include <QString>

namespace abp {

class AppInfo : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString buildId READ buildId CONSTANT)
    Q_PROPERTY(QString fullVersion READ fullVersion CONSTANT)
    Q_PROPERTY(QString displayName READ displayName CONSTANT)
    Q_PROPERTY(QString copyText READ copyText CONSTANT)
    Q_PROPERTY(QString logHeader READ logHeader CONSTANT)
public:
    explicit AppInfo(QObject *parent = nullptr) : QObject(parent) {}
    static QString version();
    static QString buildId();
    static QString fullVersion();
    static QString displayName();
    static QString copyText();
    static QString logHeader();
    // The bundled third-party notices (qrc:/legal/THIRD-PARTY-NOTICES.md), read here because Qt 6 blocks XMLHttpRequest GET
    // on local and qrc files. Empty when the resource is not in this build. `path` is for tests.
    Q_INVOKABLE QString thirdPartyNotices() const { return readNotices(); }
    static QString readNotices(const QString &path = QStringLiteral(":/legal/THIRD-PARTY-NOTICES.md"));
};

} // namespace abp
