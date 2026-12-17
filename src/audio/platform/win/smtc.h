// SPDX-License-Identifier: MIT
// Windows media session: SystemMediaTransportControls (SMTC) behind IPlatformMediaSession.
// Windows only (MSVC + the Windows 10 SDK, which ships C++/WinRT). No WinRT type appears in
// this header, so Qt code can include it freely; everything lives in smtc.cpp.
//
// What the user sees: media keys and the volume/lock-screen overlay show book title, author,
// chapter and cover, with play/pause/stop/next-chapter/previous-chapter/rewind/fast-forward
// buttons and a seek bar.
//
// UNVERIFIED: written on Linux, never compiled or run on Windows (see docs/build-windows.md).
#pragma once
#include "../mediasession.h"
#include <QElapsedTimer>
#include <QUrl>
#include <memory>

namespace abp {

class SmtcMediaSession : public IPlatformMediaSession {
    Q_OBJECT
public:
    explicit SmtcMediaSession(QObject *parent = nullptr);
    ~SmtcMediaSession() override;

    bool start() override;
    void updateMetadata(const MediaMetadata &m) override;
    void updatePlayback(PlaybackStatus s, double rate) override;
    void updatePosition(double absSec) override;
    void notifySeeked(double absSec) override;
    void setCapabilities(bool canGoNext, bool canGoPrevious) override;

    // Seconds the rewind / fast-forward buttons jump by (audiobook convention).
    static constexpr double kRewindSec = 15.0;
    static constexpr double kForwardSec = 30.0;

private:
    struct Impl;
    void pushTimeline();
    void applyEnabled();

    std::unique_ptr<Impl> d_;
    MediaMetadata meta_;
    PlaybackStatus status_ = PlaybackStatus::Stopped;
    double rate_ = 1.0;
    double posSec_ = 0;
    bool canNext_ = false;
    bool canPrev_ = false;
    QUrl shownArt_;
    QElapsedTimer sinceTimeline_;
};

} // namespace abp
