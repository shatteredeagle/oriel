// SPDX-License-Identifier: MIT
// QMediaPlayer based IAudioOutput. Two players ping-pong so the next track of a
// multi-file book is already decoded when the current one ends.
#pragma once
#include "audiooutput.h"
#include <QList>
#include <memory>

class QMediaPlayer;
class QAudioOutput;

namespace abp {

class QtAudioOutput : public IAudioOutput {
    Q_OBJECT
public:
    explicit QtAudioOutput(QObject *parent = nullptr);
    ~QtAudioOutput() override;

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
    // The two QAudioOutput sinks (current and standby player), for diagnostics and tests.
    QList<QAudioOutput *> sinks() const;

private:
    struct Slot;
    void wire(Slot &s);
    void onStatus(Slot &s, int status);
    void apply(Slot &s);
    Slot &active() { return *slots_[active_]; }
    const Slot &active() const { return *slots_[active_]; }
    Slot &standby() { return *slots_[1 - active_]; }

    std::unique_ptr<Slot> slots_[2];
    int active_ = 0;
    double rate_ = 1.0;
    double volume_ = 1.0;
    bool muted_ = false;
};

} // namespace abp
