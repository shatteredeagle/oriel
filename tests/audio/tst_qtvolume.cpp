// SPDX-License-Identifier: MIT
// QtAudioOutput volume and mute reach both of its players, so they survive the gapless switch.
// Needs no media and no audio device.
#include "qtaudiooutput.h"
#include <QAudioOutput>
#include <QtTest>

using namespace abp;

class TstQtVolume : public QObject {
    Q_OBJECT
private slots:
    void volumeAndMuteReachBothSinks()
    {
        QtAudioOutput out;
        const auto sinks = out.sinks();
        QCOMPARE(sinks.size(), 2);
        out.setVolume(0.3);
        out.setMuted(true);
        for (QAudioOutput *s : sinks) {
            QVERIFY(qAbs(s->volume() - 0.3f) < 1e-4f);
            QVERIFY(s->isMuted());
        }
        out.setMuted(false);
        out.setVolume(0.8);
        for (QAudioOutput *s : sinks) {
            QVERIFY(qAbs(s->volume() - 0.8f) < 1e-4f);
            QVERIFY(!s->isMuted());
        }
    }

    void settingsSurviveSetSourceAndPreloadSwitch()
    {
        QtAudioOutput out;
        out.setVolume(0.4);
        out.setMuted(true);
        // Unloadable urls are fine: the sink settings are applied before the media is touched.
        out.setSource(QUrl(QStringLiteral("file:///nonexistent/a.m4a")), 0);
        out.preload(QUrl(QStringLiteral("file:///nonexistent/b.m4a")));
        out.setSource(QUrl(QStringLiteral("file:///nonexistent/b.m4a")), 0);
        for (QAudioOutput *s : out.sinks()) {
            QVERIFY(qAbs(s->volume() - 0.4f) < 1e-4f);
            QVERIFY(s->isMuted());
        }
    }
};

QTEST_MAIN(TstQtVolume)
#include "tst_qtvolume.moc"
