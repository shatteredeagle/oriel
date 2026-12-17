// SPDX-License-Identifier: MIT
// Narrow interface between PlayerController and the thing that actually makes
// sound. QtAudioOutput implements it with QMediaPlayer; tests use a fake.
#pragma once
#include <QObject>
#include <QUrl>

namespace abp {

class IAudioOutput : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~IAudioOutput() override = default;

    // Load `url` and park at startMs. Does not start playback; call play().
    // If the url was handed to preload() earlier, the switch is gapless-ish.
    virtual void setSource(const QUrl &url, qint64 startMs) = 0;
    // Hint: this url plays next; warm it up in the background.
    virtual void preload(const QUrl &url) = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void seek(qint64 ms) = 0;            // within the current source
    virtual void setRate(double rate) = 0;       // pitch is preserved
    // Final output gain, 0..1, already shaped by the caller (user volume curve times sleep-timer
    // fade). The output applies it as is.
    virtual void setVolume(double linear) = 0;
    virtual void setMuted(bool muted) = 0;       // silences without touching the gain
    virtual void stop() = 0;                     // release the source
    virtual qint64 positionMs() const = 0;

signals:
    void positionChanged(qint64 ms);             // within the current source
    void finished();                             // current source reached its end
    void bufferingChanged(bool buffering);
    void errorOccurred(const QString &message);  // may contain urls: caller sanitises
};

} // namespace abp
