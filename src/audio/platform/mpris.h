// SPDX-License-Identifier: MIT
// MPRIS2 (org.mpris.MediaPlayer2) service over QtDBus: media keys, KDE/GNOME
// shell widgets, playerctl. Registers on the session bus.
#pragma once
#include "mediasession.h"
#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QVariantMap>

namespace abp {

class MprisMediaSession;

// org.mpris.MediaPlayer2
class MprisRootAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ canQuit)
    Q_PROPERTY(bool CanRaise READ canRaise)
    Q_PROPERTY(bool HasTrackList READ hasTrackList)
    Q_PROPERTY(QString Identity READ identity)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry)
    Q_PROPERTY(QStringList SupportedUriSchemes READ schemes)
    Q_PROPERTY(QStringList SupportedMimeTypes READ mimeTypes)
public:
    explicit MprisRootAdaptor(QObject *parent) : QDBusAbstractAdaptor(parent) {}
    bool canQuit() const { return false; }
    bool canRaise() const { return false; }
    bool hasTrackList() const { return false; }
    QString identity() const { return QStringLiteral("Oriel"); }
    QString desktopEntry() const { return QStringLiteral("oriel"); }
    QStringList schemes() const { return {}; }
    QStringList mimeTypes() const { return {}; }
public slots:
    void Raise() {}
    void Quit() {}
};

// org.mpris.MediaPlayer2.Player
class MprisPlayerAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(QString LoopStatus READ loopStatus)
    Q_PROPERTY(bool Shuffle READ shuffle)
    Q_PROPERTY(double Rate READ rate)
    Q_PROPERTY(double MinimumRate READ minRate)
    Q_PROPERTY(double MaximumRate READ maxRate)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(bool CanGoNext READ canGoNext)
    Q_PROPERTY(bool CanGoPrevious READ canGoPrevious)
    Q_PROPERTY(bool CanPlay READ canPlay)
    Q_PROPERTY(bool CanPause READ canPause)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ canControl)
public:
    explicit MprisPlayerAdaptor(MprisMediaSession *s);
    QString playbackStatus() const;
    QString loopStatus() const { return QStringLiteral("None"); }
    bool shuffle() const { return false; }
    double rate() const;
    double minRate() const { return 0.5; }
    double maxRate() const { return 3.0; }
    double volume() const;
    void setVolume(double v);
    qlonglong position() const;
    QVariantMap metadata() const;
    bool canGoNext() const;
    bool canGoPrevious() const;
    bool canPlay() const;
    bool canPause() const;
    bool canSeek() const;
    bool canControl() const { return true; }
public slots:
    void Next();
    void Previous();
    void Pause();
    void PlayPause();
    void Stop();
    void Play();
    void Seek(qlonglong offsetUs);
    void SetPosition(const QDBusObjectPath &trackId, qlonglong posUs);
    void OpenUri(const QString &) {}
signals:
    void Seeked(qlonglong posUs);
private:
    MprisMediaSession *s_;
};

class MprisMediaSession : public IPlatformMediaSession {
    Q_OBJECT
public:
    // serviceSuffix: empty for the normal name org.mpris.MediaPlayer2.oriel;
    // a second instance (or a test) passes e.g. "instance1234".
    explicit MprisMediaSession(const QString &serviceSuffix = {}, QObject *parent = nullptr);
    ~MprisMediaSession() override;

    bool start() override;
    void updateMetadata(const MediaMetadata &m) override;
    void updatePlayback(PlaybackStatus s, double rate) override;
    void updatePosition(double absSec) override { positionSec_ = absSec; }
    void notifySeeked(double absSec) override;
    void setCapabilities(bool canGoNext, bool canGoPrevious) override;
    void updateVolume(double v) override;

    QString serviceName() const { return service_; }
    static QDBusObjectPath trackPath() { return QDBusObjectPath(QStringLiteral("/org/oriel/track/current")); }

private:
    friend class MprisPlayerAdaptor;
    void propertiesChanged(const QVariantMap &changed);
    QVariantMap buildMetadata() const;

    QString service_;
    bool registered_ = false;
    MediaMetadata meta_;
    PlaybackStatus status_ = PlaybackStatus::Stopped;
    double rate_ = 1.0;
    double volume_ = 1.0;
    double positionSec_ = 0;
    bool canNext_ = false, canPrev_ = false;
    MprisPlayerAdaptor *player_ = nullptr;
};

} // namespace abp
