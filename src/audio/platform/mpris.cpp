// SPDX-License-Identifier: MIT
#include "mpris.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <algorithm>
#include <cmath>

namespace abp {

static const char *kPath = "/org/mpris/MediaPlayer2";
static qlonglong toUs(double sec) { return qlonglong(std::llround(sec * 1e6)); }

// ---- Player adaptor: thin forwarding ------------------------------------

MprisPlayerAdaptor::MprisPlayerAdaptor(MprisMediaSession *s) : QDBusAbstractAdaptor(s), s_(s) {}

QString MprisPlayerAdaptor::playbackStatus() const
{
    switch (s_->status_) {
    case PlaybackStatus::Playing: return QStringLiteral("Playing");
    case PlaybackStatus::Paused: return QStringLiteral("Paused");
    default: return QStringLiteral("Stopped");
    }
}
double MprisPlayerAdaptor::rate() const { return s_->rate_; }
double MprisPlayerAdaptor::volume() const { return s_->volume_; }
void MprisPlayerAdaptor::setVolume(double v)
{
    if (std::isnan(v)) return;
    emit s_->volumeRequested(std::clamp(v, 0.0, 1.0));   // the player echoes the new value via updateVolume()
}
qlonglong MprisPlayerAdaptor::position() const { return toUs(s_->positionSec_); }
QVariantMap MprisPlayerAdaptor::metadata() const { return s_->buildMetadata(); }
bool MprisPlayerAdaptor::canGoNext() const { return s_->canNext_; }
bool MprisPlayerAdaptor::canGoPrevious() const { return s_->canPrev_; }
bool MprisPlayerAdaptor::canPlay() const { return s_->status_ != PlaybackStatus::Stopped; }
bool MprisPlayerAdaptor::canPause() const { return s_->status_ != PlaybackStatus::Stopped; }
bool MprisPlayerAdaptor::canSeek() const { return s_->status_ != PlaybackStatus::Stopped; }

void MprisPlayerAdaptor::Next() { emit s_->nextRequested(); }
void MprisPlayerAdaptor::Previous() { emit s_->previousRequested(); }
void MprisPlayerAdaptor::Pause() { emit s_->pauseRequested(); }
void MprisPlayerAdaptor::PlayPause() { emit s_->toggleRequested(); }
void MprisPlayerAdaptor::Stop() { emit s_->stopRequested(); }
void MprisPlayerAdaptor::Play() { emit s_->playRequested(); }
void MprisPlayerAdaptor::Seek(qlonglong offsetUs) { emit s_->seekByRequested(offsetUs / 1e6); }
void MprisPlayerAdaptor::SetPosition(const QDBusObjectPath &trackId, qlonglong posUs)
{
    // Spec: ignore if the id is not the current track (stale client).
    if (trackId != MprisMediaSession::trackPath() || posUs < 0) return;
    emit s_->seekRequested(posUs / 1e6);
}

// ---- Session ------------------------------------------------------------

MprisMediaSession::MprisMediaSession(const QString &suffix, QObject *parent)
    : IPlatformMediaSession(parent)
{
    service_ = QStringLiteral("org.mpris.MediaPlayer2.oriel");
    if (!suffix.isEmpty()) service_ += QLatin1Char('.') + suffix;
    new MprisRootAdaptor(this);
    player_ = new MprisPlayerAdaptor(this);
}

MprisMediaSession::~MprisMediaSession()
{
    if (registered_) {
        auto bus = QDBusConnection::sessionBus();
        bus.unregisterObject(QLatin1String(kPath));
        bus.unregisterService(service_);
    }
}

bool MprisMediaSession::start()
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    if (!bus.registerObject(QLatin1String(kPath), this, QDBusConnection::ExportAdaptors)) return false;
    if (!bus.registerService(service_)) {
        bus.unregisterObject(QLatin1String(kPath));
        return false;
    }
    registered_ = true;
    return true;
}

QVariantMap MprisMediaSession::buildMetadata() const
{
    QVariantMap m;
    if (status_ == PlaybackStatus::Stopped && meta_.title.isEmpty()) return m;
    m.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(trackPath()));
    m.insert(QStringLiteral("mpris:length"), qlonglong(toUs(meta_.durationSec)));
    m.insert(QStringLiteral("xesam:title"), meta_.chapterTitle.isEmpty() ? meta_.title : meta_.chapterTitle);
    m.insert(QStringLiteral("xesam:album"), meta_.album);
    m.insert(QStringLiteral("xesam:artist"), QStringList{meta_.artist});
    if (!meta_.artUrl.isEmpty()) m.insert(QStringLiteral("mpris:artUrl"), meta_.artUrl.toString());
    return m;
}

void MprisMediaSession::propertiesChanged(const QVariantMap &changed)
{
    if (!registered_ || changed.isEmpty()) return;
    QDBusMessage sig = QDBusMessage::createSignal(QLatin1String(kPath),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
    sig << QStringLiteral("org.mpris.MediaPlayer2.Player") << changed << QStringList();
    QDBusConnection::sessionBus().send(sig);
}

void MprisMediaSession::updateMetadata(const MediaMetadata &m)
{
    const bool same = m.title == meta_.title && m.artist == meta_.artist && m.album == meta_.album
                      && m.chapterTitle == meta_.chapterTitle && m.artUrl == meta_.artUrl
                      && m.durationSec == meta_.durationSec;
    meta_ = m;
    if (!same) propertiesChanged({{QStringLiteral("Metadata"), buildMetadata()}});
}

void MprisMediaSession::updatePlayback(PlaybackStatus s, double rate)
{
    QVariantMap ch;
    if (s != status_) {
        const bool wasStopped = status_ == PlaybackStatus::Stopped;
        status_ = s;
        ch.insert(QStringLiteral("PlaybackStatus"), player_->playbackStatus());
        if (wasStopped || s == PlaybackStatus::Stopped) {
            ch.insert(QStringLiteral("CanPlay"), player_->canPlay());
            ch.insert(QStringLiteral("CanPause"), player_->canPause());
            ch.insert(QStringLiteral("CanSeek"), player_->canSeek());
            ch.insert(QStringLiteral("Metadata"), buildMetadata());
        }
    }
    if (!qFuzzyCompare(rate, rate_)) {
        rate_ = rate;
        ch.insert(QStringLiteral("Rate"), rate_);
    }
    propertiesChanged(ch);
}

void MprisMediaSession::notifySeeked(double absSec) { emit player_->Seeked(toUs(absSec)); }

void MprisMediaSession::updateVolume(double v)
{
    if (qFuzzyCompare(v + 1.0, volume_ + 1.0)) return;
    volume_ = v;
    propertiesChanged({{QStringLiteral("Volume"), volume_}});
}

void MprisMediaSession::setCapabilities(bool n, bool p)
{
    QVariantMap ch;
    if (n != canNext_) { canNext_ = n; ch.insert(QStringLiteral("CanGoNext"), n); }
    if (p != canPrev_) { canPrev_ = p; ch.insert(QStringLiteral("CanGoPrevious"), p); }
    propertiesChanged(ch);
}

} // namespace abp
