// SPDX-License-Identifier: MIT
// Test doubles shared by the audio tests.
#pragma once
#include "api/types.h"
#include "audiooutput.h"
#include <QHash>
#include <QStringList>
#include <QVector>
#include <cmath>

namespace abptest {

struct BackendCall {
    enum Kind { Start, Sync, Close } kind;
    QString id;          // bookId for Start, sessionId otherwise
    double current = 0;
    double listened = 0;
};

class FakeBackend : public abp::IPlaybackBackend {
public:
    using IPlaybackBackend::IPlaybackBackend;
    void startSession(const QString &bookId) override { calls.append({BackendCall::Start, bookId}); }
    void syncSession(const QString &id, double cur, double l) override { calls.append({BackendCall::Sync, id, cur, l}); }
    void closeSession(const QString &id, double cur, double l) override { calls.append({BackendCall::Close, id, cur, l}); }

    QVector<BackendCall> of(BackendCall::Kind k) const
    {
        QVector<BackendCall> r;
        for (const auto &c : calls) if (c.kind == k) r.append(c);
        return r;
    }
    QVector<BackendCall> calls;
};

// Deterministic stand-in for QMediaPlayer. Time only moves when advance() is
// called; each source has a known duration so end-of-file is reported like the
// real thing.
class FakeOutput : public abp::IAudioOutput {
public:
    using IAudioOutput::IAudioOutput;
    void setSource(const QUrl &u, qint64 startMs) override
    {
        url = u; posMs = startMs; playing = false; sources.append({u, startMs}); trace << QStringLiteral("setSource");
        if (zeroOnReset) emit positionChanged(0);   // QMediaPlayer does this when its source changes
    }
    void preload(const QUrl &u) override { preloads.append(u); }
    void play() override { playing = true; trace << QStringLiteral("play"); }
    void pause() override { playing = false; }
    void seek(qint64 ms) override { posMs = ms; seeks.append(ms); }
    void setRate(double r) override { rate = r; }
    void setVolume(double v) override { volume = v; }
    void setMuted(bool m) override { muted = m; }
    void stop() override
    {
        playing = false; url.clear(); stopped = true;
        if (zeroOnReset) { posMs = 0; emit positionChanged(0); }   // ... and when it is stopped
    }
    qint64 positionMs() const override { return posMs; }
    void setEqProfile(const abp::eq::EqProfile &p) override { eqProfiles.append(p); }

    // Move media time by wallMs of real time (book time moves rate times faster).
    void advance(qint64 wallMs)
    {
        if (!playing) return;
        posMs += qint64(std::llround(wallMs * rate));
        const qint64 dur = durations.value(url, std::numeric_limits<qint64>::max());
        if (posMs >= dur) {
            posMs = dur;
            playing = false;
            emit positionChanged(posMs);
            emit finished();
            return;
        }
        emit positionChanged(posMs);
    }

    QUrl url;
    qint64 posMs = 0;
    bool playing = false, stopped = false, muted = false;
    bool zeroOnReset = false;   // report position 0 on stop() / setSource(), like the real output
    double rate = 1.0, volume = 1.0;
    QHash<QUrl, qint64> durations;
    QVector<QPair<QUrl, qint64>> sources;
    QVector<QUrl> preloads;
    QVector<qint64> seeks;
    QList<abp::eq::EqProfile> eqProfiles;   // every setEqProfile call, in order
    QStringList trace;          // "setSource" / "play" in the order the output received them
};

} // namespace abptest
