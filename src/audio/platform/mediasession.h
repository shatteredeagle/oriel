// SPDX-License-Identifier: MIT
// OS media integration (media keys, lock screen / shell widgets).
//
// One small interface, one implementation per OS, selected by
// createPlatformMediaSession(). MediaSessionBridge connects any implementation
// to a PlayerController, so adding an OS means writing one class.
//
//  Linux    MprisMediaSession (mpris.cpp): MPRIS2 over QtDBus. Implemented, tested.
//  macOS    MacMediaSession (mac/mediasession_mac.mm): MPNowPlayingInfoCenter +
//           MPRemoteCommandCenter. Written against the SDK and built on an Apple Silicon Mac;
//           media-key / Control Center behaviour needs a hands-on check.
//  iOS      MacMediaSession again (mac/mediasession_mac.mm compiled with TARGET_OS_IOS): same MediaPlayer
//           framework calls; UIImage artwork, 15/30 s skip intervals from preferences, speed command.
//  Windows  SmtcMediaSession (win/smtc.cpp): SystemMediaTransportControls via C++/WinRT,
//           MSVC only (ABP_HAVE_SMTC). Written on Linux, UNVERIFIED on Windows.
//
// To add one: subclass IPlatformMediaSession, add the file to abp_audio in
// CMakeLists.txt under the matching if(APPLE)/if(WIN32), and return it from
// createPlatformMediaSession().
#pragma once
#include <QObject>
#include <QString>
#include <QUrl>

namespace abp {

struct MediaMetadata {
    QString title;       // chapter-agnostic book title
    QString artist;      // author
    QString album;       // series or book title
    QString chapterTitle;
    double durationSec = 0;
    QUrl artUrl;         // only a url that is safe to expose to other apps
};

enum class PlaybackStatus { Stopped, Paused, Playing };

class IPlatformMediaSession : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // Publish ourselves to the OS. Returns false if the OS service is missing.
    virtual bool start() = 0;
    virtual void updateMetadata(const MediaMetadata &m) = 0;
    virtual void updatePlayback(PlaybackStatus s, double rate) = 0;
    // Cheap, called often; implementations must not emit change signals for it.
    virtual void updatePosition(double absSec) = 0;
    // The player jumped (not normal playback): tell the OS (MPRIS Seeked).
    virtual void notifySeeked(double absSec) = 0;
    virtual void setCapabilities(bool canGoNext, bool canGoPrevious) = 0;
    // Effective volume 0..1 (0 while muted), for OSes that show it (MPRIS Volume). Optional.
    virtual void updateVolume(double) {}
    // The preferred skip buttons of the OS surface (iOS lock screen and CarPlay show them with these numbers). Optional.
    virtual void setSkipIntervals(double /*backSec*/, double /*forwardSec*/) {}

signals:
    void playRequested();
    void pauseRequested();
    void toggleRequested();
    void stopRequested();
    void nextRequested();       // next chapter
    void previousRequested();   // previous chapter
    void seekRequested(double absSec);
    void seekByRequested(double deltaSec);
    void rateRequested(double rate);       // iOS lock screen / CarPlay speed button
    void volumeRequested(double volume);   // 0..1, e.g. MPRIS Volume set by a shell applet
};

// nullptr when this platform has no implementation (see header comment).
IPlatformMediaSession *createPlatformMediaSession(QObject *parent = nullptr);

} // namespace abp
