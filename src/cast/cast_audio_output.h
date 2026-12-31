// SPDX-License-Identifier: MIT
// CastAudioOutput: an IAudioOutput that plays on a Cast device (docs/cast-design.md 5.5). PlayerController stays the single brain;
// this class only translates its calls into CastSession commands and the receiver's MEDIA_STATUS into output signals.
//
// The url PlayerController hands in carries the account token. It is never sent: the mapper replaces it with the file's public
// session url, and anything that is not such a url (a query string, another path, a loopback host) is refused with an error.
#pragma once
#include "audiooutput.h"
#include "cast_session.h"
#include <QTimer>
#include <functional>

namespace abp::cast {

struct CastTrackInfo {
    QUrl publicUrl;
    QString mime;
    QString title, author;
};
// Maps the url the player has (token included) to what may be sent to the device. False when there is no public form.
using CastTrackMapper = std::function<bool(const QUrl &trackUrl, CastTrackInfo *out)>;

// The one place that decides what may leave for a Cast device. Returns an empty string when `u` is fine, else the reason.
QString castUrlProblem(const QUrl &u);
// audio/mp4 for m4b/m4a/aac, audio/mpeg, audio/ogg, audio/flac ...; falls back to what the server said.
QString castContentType(const QString &serverMime);

class CastAudioOutput : public abp::IAudioOutput {
    Q_OBJECT
public:
    struct Options {
        std::function<qint64()> clock;   // monotonic ms; default steady_clock
        int tickMs = 250;                // position events while playing; 0: call tick() by hand
        int commandGraceMs = 1500;       // statuses this soon after our own command do not count as "someone else did it"
    };
    explicit CastAudioOutput(QObject *parent = nullptr) : CastAudioOutput(Options(), CastSession::Options(), parent) {}
    CastAudioOutput(const Options &opts, const CastSession::Options &sessionOpts, QObject *parent = nullptr);

    CastSession *session() { return &m_session; }
    void setMapper(CastTrackMapper m) { m_mapper = std::move(m); }
    // Only an active output reacts to the session. The routing output turns it on when the device is the route.
    void setActive(bool on);
    bool isActive() const { return m_active; }

    void setSource(const QUrl &url, qint64 startMs) override;
    void preload(const QUrl &url) override { Q_UNUSED(url) }
    void play() override;
    void pause() override;
    void seek(qint64 ms) override;
    void setRate(double rate) override;
    void setVolume(double linear) override { Q_UNUSED(linear) }   // the device has its own volume: see userVolumeChanged
    void setMuted(bool muted) override;
    void stop() override;
    qint64 positionMs() const override;
    double maxRate() const override { return m_rateSupported ? 2.0 : 1.0; }
    void userVolumeChanged(double linear) override;

    void tick();   // public for tests

private:
    void onStatus(const CastMedia &m);
    void onLoadFailed(const QString &why, bool refused);
    void setBuffering(bool b);
    void anchor(double sec, double rate);
    void fail(const QString &message);
    void reload(qint64 startMs);          // the same source again at startMs (after an error or when the media has ended)
    qint64 now() const { return m_opts.clock(); }

    Options m_opts;
    CastSession m_session;
    CastTrackMapper m_mapper;
    QTimer m_tick;
    bool m_active = false;
    bool m_loaded = false;
    bool m_ended = false;                // the receiver finished the media: it must be loaded again before it can play
    QUrl m_lastUrl;                      // the source last handed to setSource() that could be cast (kept to retry after an error)
    bool m_want = false;                 // what PlayerController asked for
    bool m_playing = false;              // receiver state PLAYING
    bool m_buffering = false;
    bool m_rateSupported = true;
    bool m_mutedSent = false;
    double m_rate = 1.0;
    double m_anchorSec = 0;              // receiver position at m_anchorMs
    qint64 m_anchorMs = 0;
    double m_durationSec = 0;
    bool m_seekPending = false;
    qint64 m_seekDeadline = 0;
    qint64 m_graceUntil = 0;
    qint64 m_lastEmitted = -1;
};

} // namespace abp::cast
