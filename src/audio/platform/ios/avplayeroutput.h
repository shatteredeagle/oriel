// SPDX-License-Identifier: MIT
// IAudioOutput over AVFoundation's AVPlayer (docs/ios/PLAN.md section 3). The iOS Qt kit has no AVFoundation media
// plugin (only FFmpeg), so the app plays through the platform player itself and never links Qt Multimedia.
//
// Behaviour mirrors QtAudioOutput: two slots (one AVPlayer each) ping-pong, so the next file of a multi-file book is already
// buffered when the current one ends. Objective-C++ lives in avplayeroutput.mm; this header is plain C++/Qt, so a test on
// macOS can use the same class (AVFoundation is the same there).
#pragma once
#include "audiooutput.h"
#include <QByteArray>
#include <QList>
#include <QPair>
#include <QUrl>
#include <functional>
#include <memory>

namespace abp {

class AvPlayerAudioOutput : public IAudioOutput {
    Q_OBJECT
public:
    explicit AvPlayerAudioOutput(QObject *parent = nullptr);
    ~AvPlayerAudioOutput() override;

    void setSource(const QUrl &url, qint64 startMs) override;
    void preload(const QUrl &url) override;
    void play() override;
    void pause() override;
    void seek(qint64 ms) override;
    void setRate(double rate) override;
    void setVolume(double linear) override;
    void setMuted(bool muted) override;
    void stop() override;
    qint64 positionMs() const override;

    // Request headers for a url (gateway session, Cloudflare Access token), given to AVURLAsset through
    // AVURLAssetHTTPHeaderFieldsKey. Called when an item is created.
    using HeaderProvider = std::function<QList<QPair<QByteArray, QByteArray>>(const QUrl &)>;
    void setHeaderProvider(HeaderProvider p);
    // The url handed to AVFoundation for a logical one: ATS refuses cleartext http for AVPlayer (iOS 27: even with the
    // exceptions), so http streams go through the loopback relay (StreamProxy), which also adds the gateway headers.
    // When the rewriter changes the url, no headers are attached (the relay adds them).
    void setUrlRewriter(std::function<QUrl(const QUrl &)> f) { rewrite_ = std::move(f); }
    // The gateway session rolled (about every 30 minutes): rebuild the active item with the new headers at the same position.
    void refreshHeaders();
    // AVAudioSessionMediaServicesWereReset: the audio daemon restarted and every AVPlayer is dead. Creates new players and reloads
    // the active file at the same position (playing again when it was). `knownPositionMs` >= 0: the position the controller holds,
    // used instead of reading the dead players.
    void rebuildPlayers(qint64 knownPositionMs = -1);

private:
    std::function<QUrl(const QUrl &)> rewrite_;
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace abp
