// SPDX-License-Identifier: MIT
// The version the app reports: valid semver, equal to project(oriel VERSION ...) in CMakeLists.txt, build metadata only on
// dev builds, and the strings the About page and the log header are made of.
#include <QRegularExpression>
#include <QtTest>
#include "app_info.h"

using abp::AppInfo;

class TstVersion : public QObject {
    Q_OBJECT
private slots:
    void versionIsSemver()
    {
        // the official semver.org expression
        static const QRegularExpression semver(QStringLiteral(
            "^(0|[1-9]\\d*)\\.(0|[1-9]\\d*)\\.(0|[1-9]\\d*)(?:-((?:0|[1-9]\\d*|\\d*[a-zA-Z-][0-9a-zA-Z-]*)"
            "(?:\\.(?:0|[1-9]\\d*|\\d*[a-zA-Z-][0-9a-zA-Z-]*))*))?(?:\\+([0-9a-zA-Z-]+(?:\\.[0-9a-zA-Z-]+)*))?$"));
        QVERIFY2(semver.match(AppInfo::version()).hasMatch(), qPrintable(AppInfo::version()));
        QVERIFY2(semver.match(AppInfo::fullVersion()).hasMatch(), qPrintable(AppInfo::fullVersion()));
        QVERIFY(!AppInfo::version().contains(QLatin1Char('+')));   // build metadata is the build id's job
    }
    void numbersEqualTheCMakeVersion()
    {
        const QString core = AppInfo::version().section(QRegularExpression("[-+]"), 0, 0);
        QCOMPARE(core, QStringLiteral(ORIEL_EXPECTED_VERSION_CORE));
    }
    void buildIdFormat()
    {
        const QString id = AppInfo::buildId();
        if (id.isEmpty()) {   // release build, or no git
            QCOMPARE(AppInfo::fullVersion(), AppInfo::version());
        } else {
            QVERIFY2(QRegularExpression(QStringLiteral("^[0-9a-f]{7,}(-dirty)?$")).match(id).hasMatch(), qPrintable(id));
            QCOMPARE(AppInfo::fullVersion(), AppInfo::version() + QLatin1Char('+') + id);
        }
    }
    void displayStrings()
    {
        QCOMPARE(AppInfo::displayName(), QStringLiteral("Oriel ") + AppInfo::version());
        QVERIFY(AppInfo::copyText().contains(AppInfo::fullVersion()));
        QVERIFY(AppInfo::logHeader().startsWith(QStringLiteral("Oriel ") + AppInfo::fullVersion()));
    }
    void noticesAreReadable()
    {
        // The in-app Licences view gets its text here (XMLHttpRequest cannot read qrc: in Qt 6). The resource itself is
        // linked into the app, so the test reads the same file from the source tree.
        const QString text = AppInfo::readNotices(QStringLiteral(ORIEL_SOURCE_DIR "/THIRD-PARTY-NOTICES.md"));
        QVERIFY2(text.size() > 200, "THIRD-PARTY-NOTICES.md not read");
        QVERIFY(AppInfo::readNotices(QStringLiteral(":/no/such/file")).isEmpty());
        AppInfo info;
        QString viaQml;
        QMetaObject::invokeMethod(&info, "thirdPartyNotices", Q_RETURN_ARG(QString, viaQml));
        QVERIFY(viaQml.isEmpty() || viaQml.size() > 200);   // empty only because this binary has no qrc:/legal
    }
    void qmlPropertiesMatch()
    {
        AppInfo info;
        QCOMPARE(info.property("version").toString(), AppInfo::version());
        QCOMPARE(info.property("buildId").toString(), AppInfo::buildId());
        QCOMPARE(info.property("displayName").toString(), AppInfo::displayName());
    }
};

QTEST_GUILESS_MAIN(TstVersion)
#include "tst_version.moc"
