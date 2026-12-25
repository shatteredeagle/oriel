// SPDX-License-Identifier: MIT
// Generates short test media with ffmpeg into the build dir (once per run).
#pragma once
#include <QDir>
#include <QProcess>
#include <QString>
#include <QtTest>
#include <QUrl>
#include <QVector>

namespace abptest {

// A test binary whose initTestCase skipped everything (no ffmpeg, no audio device, no session bus) must not show as "Passed":
// it sets this flag and the main below exits 77, which ctest reports as "Skipped" (SKIP_RETURN_CODE 77 in tests/audio/CMakeLists.txt).
inline bool g_wholeBinarySkipped = false;
inline int runSkipAware(QObject *test, int argc, char **argv)
{
    const int rc = QTest::qExec(test, argc, argv);
    return rc == 0 && g_wholeBinarySkipped ? 77 : rc;
}

struct MediaFile {
    QString path;
    double sec;
    QUrl url() const { return QUrl::fromLocalFile(path); }
};

// Returns the files, or an empty vector (with `why` set) if ffmpeg is missing.
inline QVector<MediaFile> generateMedia(QString *why)
{
    const QString dir = QStringLiteral(ABP_TEST_MEDIA_DIR);
    QDir().mkpath(dir);
    struct Spec { const char *name; double sec; int freq; };
    const Spec specs[] = {{"part1.m4a", 3.0, 330}, {"part2.m4a", 2.0, 440}, {"part3.m4a", 3.0, 550}};
    QVector<MediaFile> out;
    for (const auto &s : specs) {
        const QString path = dir + QLatin1Char('/') + QLatin1String(s.name);
        if (!QFile::exists(path)) {
            QProcess p;
            p.start(QStringLiteral("ffmpeg"),
                    {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-y"),
                     QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                     QStringLiteral("sine=frequency=%1:duration=%2:sample_rate=44100").arg(s.freq).arg(s.sec),
                     QStringLiteral("-c:a"), QStringLiteral("aac"), QStringLiteral("-b:a"), QStringLiteral("48k"),
                     path});
            if (!p.waitForFinished(30000) || p.exitCode() != 0) {
                if (why) *why = QStringLiteral("ffmpeg failed: ") + QString::fromUtf8(p.readAllStandardError());
                return {};
            }
        }
        out.append({path, s.sec});
    }
    return out;
}

// Real duration via ffprobe, to prove the fixture is what we claim.
inline double probeSeconds(const QString &path)
{
    QProcess p;
    p.start(QStringLiteral("ffprobe"), {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-show_entries"),
            QStringLiteral("format=duration"), QStringLiteral("-of"), QStringLiteral("csv=p=0"), path});
    if (!p.waitForFinished(15000)) return -1;
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed().toDouble();
}

} // namespace abptest
