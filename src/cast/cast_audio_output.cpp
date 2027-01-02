// SPDX-License-Identifier: MIT
#include "cast_audio_output.h"
#include "cast_log.h"
#include <QHostAddress>
#include <algorithm>
#include <chrono>
#include <cmath>

namespace abp::cast {

QString castUrlProblem(const QUrl &u)
{
    if (!u.isValid() || u.isEmpty()) return QStringLiteral("This book has no address a cast device can use.");
    if (u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("https"))
        return QStringLiteral("This book has no address a cast device can use.");
    if (u.hasQuery() || u.hasFragment() || !u.userInfo().isEmpty() || !u.path().contains(QLatin1String("/public/session/")))
        return QStringLiteral("This book has no address a cast device can use.");   // a token url must never reach a device
    const QString h = u.host().toLower();
    QHostAddress a;
    if (h == QLatin1String("localhost") || h.endsWith(QLatin1String(".localhost")) || (a.setAddress(h) && a.isLoopback()))
        return QStringLiteral("The server address only works on this device, so a cast device cannot reach it. Use the server's network address instead.");
    return {};
}

QString castContentType(const QString &serverMime)
{
    const QString m = serverMime.toLower();
    if (m.contains(QLatin1String("mp4")) || m.contains(QLatin1String("m4b")) || m.contains(QLatin1String("m4a")) || m.contains(QLatin1String("aac")))
        return QStringLiteral("audio/mp4");
    if (m.contains(QLatin1String("mpeg")) || m.contains(QLatin1String("mp3"))) return QStringLiteral("audio/mpeg");
    if (m.contains(QLatin1String("ogg")) || m.contains(QLatin1String("opus")) || m.contains(QLatin1String("vorbis"))) return QStringLiteral("audio/ogg");
    if (m.contains(QLatin1String("flac"))) return QStringLiteral("audio/flac");
    if (m.contains(QLatin1String("wav"))) return QStringLiteral("audio/wav");
    return m.startsWith(QLatin1String("audio/")) ? m : QStringLiteral("audio/mp4");
}

CastAudioOutput::CastAudioOutput(const Options &opts, const CastSession::Options &so, QObject *parent)
    : IAudioOutput(parent), m_opts(opts), m_session(so)
{
    if (!m_opts.clock) m_opts.clock = [] {
        return qint64(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    };
    connect(&m_session, &CastSession::mediaStatus, this, &CastAudioOutput::onStatus);
    connect(&m_session, &CastSession::loadFailed, this, &CastAudioOutput::onLoadFailed);
    connect(&m_session, &CastSession::reconnecting, this, [this] { if (m_active) emit notice(tr("Reconnecting to the cast device...")); });
    connect(&m_session, &CastSession::rateUnsupported, this, [this] {
        if (!m_rateSupported) return;
        m_rateSupported = false;
        emit notice(tr("This device cannot change the playback speed."));
        emit capabilitiesChanged();
    });
    if (m_opts.tickMs > 0) {
        m_tick.setInterval(m_opts.tickMs);
        connect(&m_tick, &QTimer::timeout, this, &CastAudioOutput::tick);
    }
}

void CastAudioOutput::setActive(bool on)
{
    if (on == m_active) return;
    m_active = on;
    m_loaded = false; m_want = false; m_playing = false; m_buffering = false;
    m_mutedSent = false;           // the device's own mute state is unknown: only a change by the user is sent
    m_rateSupported = true;
    m_seekPending = false;
    m_lastEmitted = -1;
    if (on && m_opts.tickMs > 0) m_tick.start(); else m_tick.stop();
}

void CastAudioOutput::anchor(double sec, double rate)
{
    m_anchorSec = sec;
    m_anchorMs = now();
    m_rate = rate;
}

void CastAudioOutput::fail(const QString &message)
{
    qInfo("cast: error shown: %s", qPrintable(message));
    QMetaObject::invokeMethod(this, [this, message] { emit errorOccurred(message); }, Qt::QueuedConnection);   // never inside setSource()
}

void CastAudioOutput::setSource(const QUrl &url, qint64 startMs)
{
    m_loaded = false;
    m_ended = false;
    m_playing = false;
    m_want = false;
    m_seekPending = false;
    m_lastUrl.clear();
    m_durationSec = 0;
    anchor(startMs / 1000.0, m_rate);       // the position survives a refusal: the way back to this device starts from it
    CastTrackInfo info;
    if (!m_mapper || !m_mapper(url, &info)) {
        fail(tr("This book is not available to cast. Books played from a download on this device cannot be cast."));
        return;
    }
    const QString problem = castUrlProblem(info.publicUrl);
    if (!problem.isEmpty()) { fail(problem); return; }
    m_loaded = true;
    m_lastUrl = url;
    m_graceUntil = now() + m_opts.commandGraceMs;
    setBuffering(true);
    LoadRequest r;
    r.url = info.publicUrl;
    r.contentType = castContentType(info.mime);
    r.title = info.title;
    r.artist = info.author;
    r.startSec = startMs / 1000.0;
    r.autoplay = false;
    m_session.load(r);
}

// The same file again: after a load error (a retry with Play) or when the media ended (play again, seek back).
void CastAudioOutput::reload(qint64 startMs)
{
    const QUrl u = m_lastUrl;
    const bool want = m_want;
    setSource(u, startMs);
    m_want = want;
}

void CastAudioOutput::play()
{
    m_graceUntil = now() + m_opts.commandGraceMs;
    if ((!m_loaded || m_ended) && m_lastUrl.isValid() && !m_lastUrl.isEmpty()) reload(positionMs());
    m_want = true;
    if (m_loaded) m_session.play();
}

void CastAudioOutput::pause()
{
    anchor(positionMs() / 1000.0, m_rate);   // freeze the interpolation at where we are
    m_want = false;
    m_playing = false;
    m_graceUntil = now() + m_opts.commandGraceMs;
    if (m_loaded) m_session.pause();
}

void CastAudioOutput::seek(qint64 ms)
{
    if (m_ended && m_lastUrl.isValid() && !m_lastUrl.isEmpty()) { reload(ms); return; }
    anchor(ms / 1000.0, m_rate);
    m_seekPending = true;                    // report the requested position until the device confirms it
    m_seekDeadline = now() + 2500;
    m_graceUntil = now() + m_opts.commandGraceMs;
    if (m_loaded) m_session.seek(ms / 1000.0);
}

void CastAudioOutput::setRate(double rate)
{
    rate = std::clamp(rate, 0.5, maxRate());
    anchor(positionMs() / 1000.0, rate);
    m_session.setRate(rate);
}

void CastAudioOutput::setMuted(bool muted)
{
    if (muted == m_mutedSent) return;        // never touches the device unless the user asked for something different
    m_mutedSent = muted;
    if (m_active) m_session.setDeviceMuted(muted);
}

void CastAudioOutput::userVolumeChanged(double linear)
{
    if (m_active) m_session.setDeviceVolume(linear);
}

void CastAudioOutput::stop()
{
    m_loaded = false; m_ended = false; m_playing = false; m_want = false; m_seekPending = false;
    m_lastUrl.clear();
    setBuffering(false);
    m_session.stopMedia();
}

qint64 CastAudioOutput::positionMs() const
{
    double sec = m_anchorSec;
    if (m_playing && !m_buffering) sec += double(now() - m_anchorMs) / 1000.0 * m_rate;
    if (m_durationSec > 0) sec = std::min(sec, m_durationSec);
    return qint64(std::llround(std::max(0.0, sec) * 1000.0));
}

void CastAudioOutput::tick()
{
    if (!m_active || !m_loaded || !(m_playing || m_seekPending)) return;
    const qint64 p = positionMs();
    if (p == m_lastEmitted) return;
    m_lastEmitted = p;
    emit positionChanged(p);
}

void CastAudioOutput::setBuffering(bool b)
{
    if (b == m_buffering) return;
    m_buffering = b;
    emit bufferingChanged(b);
}

void CastAudioOutput::onStatus(const CastMedia &m)
{
    if (!m_active || !m_loaded) return;
    const qint64 t = now();
    if (m.state == QLatin1String("IDLE")) {
        if (m.idleReason == QLatin1String("FINISHED")) {
            m_playing = false;
            m_want = false;
            m_ended = true;
            anchor(m_durationSec > 0 ? m_durationSec : m.currentTime, m_rate);
            setBuffering(false);
            emit finished();
        } else if (m.idleReason == QLatin1String("ERROR")) {
            fail(tr("The cast device could not play this audio."));
        } else if (m_want) {
            m_want = false;                  // CANCELLED or INTERRUPTED: something else took the player
            m_playing = false;
            emit playStateChangedExternally(false);
        }
        return;
    }
    if (m.duration > 0) m_durationSec = m.duration;
    if (m.state == QLatin1String("BUFFERING")) { setBuffering(true); return; }
    setBuffering(false);

    bool takePosition = true;
    if (m_seekPending) {
        // A status that still shows the old position (sent before the device handled the seek) must not move the scrubber back.
        if (std::abs(m.currentTime - m_anchorSec) > 1.5 && t < m_seekDeadline) takePosition = false;
        else m_seekPending = false;
    }
    const bool playing = m.state == QLatin1String("PLAYING");
    if (takePosition) anchor(m.currentTime, m.rate > 0 ? m.rate : m_rate);
    m_playing = playing;

    if (t >= m_graceUntil && playing != m_want) {   // somebody else paused or resumed the device
        m_want = playing;
        emit playStateChangedExternally(playing);
    }
    if (takePosition) {
        m_lastEmitted = positionMs();
        emit positionChanged(m_lastEmitted);
    }
}

void CastAudioOutput::onLoadFailed(const QString &why, bool refused)
{
    if (!m_active) return;
    qInfo("cast: load failed (%s), error shown: %s", qPrintable(why),
          refused ? "The cast device could not play this book." : "The cast device did not start playing in time.");
    m_loaded = false;
    setBuffering(false);
    emit errorOccurred(refused
        ? tr("The cast device could not play this book. It may not support the file format, or it cannot reach the server: the server must be on the same network, with a plain http address or a publicly trusted https certificate.")
        : tr("The cast device did not start playing in time."));
}

} // namespace abp::cast
