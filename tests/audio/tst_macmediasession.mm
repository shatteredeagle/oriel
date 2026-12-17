// SPDX-License-Identifier: MIT
// MacMediaSession against the real MPNowPlayingInfoCenter / MPRemoteCommandCenter.
#include "platform/mac/mediasession_mac.h"
#include <QtTest>
#import <MediaPlayer/MediaPlayer.h>

using namespace abp;

class TstMacMediaSession : public QObject {
    Q_OBJECT
private slots:
    void factoryReturnsMacSession()
    {
        std::unique_ptr<IPlatformMediaSession> s(createPlatformMediaSession());
        QVERIFY(s);
        QVERIFY(dynamic_cast<MacMediaSession *>(s.get()));
    }

    void publishesNowPlayingInfo()
    {
        MacMediaSession s;
        QVERIFY(s.start());
        MediaMetadata m;
        m.title = QStringLiteral("Book Title");
        m.artist = QStringLiteral("An Author");
        m.chapterTitle = QStringLiteral("Chapter 3");
        m.durationSec = 3600;
        s.updateMetadata(m);
        s.updatePosition(120.5);
        s.updatePlayback(PlaybackStatus::Playing, 1.5);

        NSDictionary *i = [MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo;
        QVERIFY(i != nil);
        QCOMPARE(QString::fromNSString(i[MPMediaItemPropertyTitle]), QStringLiteral("Chapter 3"));
        QCOMPARE(QString::fromNSString(i[MPMediaItemPropertyArtist]), QStringLiteral("An Author"));
        QCOMPARE([i[MPMediaItemPropertyPlaybackDuration] doubleValue], 3600.0);
        QCOMPARE([i[MPNowPlayingInfoPropertyElapsedPlaybackTime] doubleValue], 120.5);
        QCOMPARE([i[MPNowPlayingInfoPropertyPlaybackRate] doubleValue], 1.5);
        QCOMPARE([MPNowPlayingInfoCenter defaultCenter].playbackState, MPNowPlayingPlaybackStatePlaying);

        s.updatePlayback(PlaybackStatus::Paused, 1.5);
        i = [MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo;
        QCOMPARE([i[MPNowPlayingInfoPropertyPlaybackRate] doubleValue], 0.0);
        QCOMPARE([MPNowPlayingInfoCenter defaultCenter].playbackState, MPNowPlayingPlaybackStatePaused);

        s.notifySeeked(900);
        i = [MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo;
        QCOMPARE([i[MPNowPlayingInfoPropertyElapsedPlaybackTime] doubleValue], 900.0);

        s.updatePlayback(PlaybackStatus::Stopped, 1.0);
        QVERIFY([MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo == nil);
    }

    void commandsEnabledAndCapabilities()
    {
        MacMediaSession s;
        QVERIFY(s.start());
        MPRemoteCommandCenter *cc = [MPRemoteCommandCenter sharedCommandCenter];
        QVERIFY(cc.playCommand.enabled);
        QVERIFY(cc.pauseCommand.enabled);
        QVERIFY(cc.togglePlayPauseCommand.enabled);
        QVERIFY(cc.skipForwardCommand.enabled);
        QVERIFY(cc.skipBackwardCommand.enabled);
        QVERIFY(cc.changePlaybackPositionCommand.enabled);
        s.setCapabilities(true, false);
        QVERIFY(cc.nextTrackCommand.enabled);
        QVERIFY(!cc.previousTrackCommand.enabled);
        s.setCapabilities(false, true);
        QVERIFY(!cc.nextTrackCommand.enabled);
        QVERIFY(cc.previousTrackCommand.enabled);
    }
};

QTEST_MAIN(TstMacMediaSession)
#include "tst_macmediasession.moc"
