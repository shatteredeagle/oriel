// SPDX-License-Identifier: MIT
// CastSession: the Cast v2 state machine over one CastChannel (docs/cast-design.md 5.5, with the answers of the C0 spike).
//   open -> CONNECT receiver-0 -> GET_STATUS -> (Connected) -> LAUNCH Default Media Receiver -> CONNECT transport -> (Ready)
//   -> LOAD -> MEDIA_STATUS ... ; commands issued while a load is under way are applied when it completes.
// It never touches the device volume on its own. Safety rules from the spike: level and mute are separate messages, and the
// device volume is read only from RECEIVER_STATUS.
#pragma once
#include "cast_channel.h"
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <optional>

namespace abp::cast {

inline constexpr char kDefaultMediaReceiver[] = "CC1AD845";

struct CastMedia {
    QString state;             // IDLE | PLAYING | PAUSED | BUFFERING
    QString idleReason;        // FINISHED | ERROR | CANCELLED | INTERRUPTED when IDLE
    double currentTime = 0;    // seconds, the receiver's own position
    double rate = 1.0;
    double duration = 0;
    int mediaSessionId = 0;
};

struct LoadRequest {
    QUrl url;
    QString contentType;
    QString title, artist;
    double startSec = 0;
    bool autoplay = false;
};

class CastSession : public QObject {
    Q_OBJECT
public:
    enum class State { Disconnected, Connecting, Connected, Launching, Ready, Reconnecting };
    Q_ENUM(State)
    struct Options {
        CastChannel::Options channel;
        QString appId = QString::fromLatin1(kDefaultMediaReceiver);
        int requestTimeoutMs = 8000;       // GET_STATUS after CONNECT
        int launchTimeoutMs = 20000;
        int loadTimeoutMs = 30000;
        int reconnectWindowMs = 10000;
        int reconnectDelayMs = 500;        // first retry; doubles up to 2 s
        int driftCheckMs = 5000;           // GET_STATUS while media is loaded
    };
    explicit CastSession(QObject *parent = nullptr) : CastSession(Options(), parent) {}
    explicit CastSession(const Options &opts, QObject *parent = nullptr);
    ~CastSession() override;

    State state() const { return m_state; }
    bool isReady() const { return m_state == State::Ready; }
    QString host() const { return m_host; }

    void open(const QString &host, quint16 port = 8009);
    // Ends the session. stopApp: also closes the receiver app on the device (STOP), as a finished route should.
    void close(bool stopApp);

    void load(const LoadRequest &req);
    void play();
    void pause();
    void seek(double sec);
    void setRate(double rate);
    void stopMedia();
    void requestStatus();
    // Device (receiver) volume. Level and mute are two messages on purpose.
    void setDeviceVolume(double level);
    void setDeviceMuted(bool muted);

signals:
    void stateChanged(abp::cast::CastSession::State s);
    void deviceReady();                                    // connected to the device, receiver status known
    void mediaStatus(const abp::cast::CastMedia &m);
    void loadFailed(const QString &reason, bool receiverRefused);   // receiverRefused: the device answered with an error (vs a timeout)
    void lost(const QString &reason);                      // the session is over (device gone, another sender took over)
    void reconnecting();
    void reconnected();
    void deviceVolume(double level, bool muted);
    void rateUnsupported();

private:
    struct After { std::optional<bool> play; std::optional<double> seek; std::optional<double> rate; };

    void setState(State s);
    void onOpened();
    void onClosed(const QString &reason);
    void onMessage(const CastMessage &m, const QJsonObject &j);
    void onReceiverStatus(const QJsonObject &j);
    void onMediaStatus(const QJsonObject &j);
    void logMediaStatus(const CastMedia &cm, int requestId);
    void attach(const QString &sessionId, const QString &transportId);
    void ensureApp();
    void scheduleLoad();
    void sendLoad();
    void finishLoad();
    void failLoad(const QString &why, bool refused);
    void sendMedia(QJsonObject payload);
    int request(const QString &dst, const char *ns, QJsonObject payload);
    void tryReconnect();
    void giveUp(const QString &why);
    void resetMedia();
    void resumeAfterReconnect();

    Options m_opts;
    CastChannel m_chan;
    State m_state = State::Disconnected;
    QString m_host;
    quint16 m_port = 8009;
    QString m_sessionId, m_transportId;
    int m_nextId = 1;
    int m_mediaSessionId = 0;
    int m_prevMediaSessionId = 0;               // the media of the load before this one: its late statuses must not complete the new load
    std::optional<LoadRequest> m_lastLoad;      // the LOAD in flight, kept to send it again after a reconnect
    bool m_stopOnLoad = false;                  // stopMedia() came while the LOAD reply was still on its way
    std::optional<LoadRequest> m_pendingLoad;   // not sent yet (waiting for the app, or for the next event loop turn)
    bool m_loadScheduled = false;
    bool m_loading = false;                     // LOAD sent, no answer yet
    int m_loadRequestId = 0, m_rateRequestId = 0;
    double m_rateAsked = 1.0;
    After m_after;
    bool m_playing = false;                     // last known receiver state is PLAYING (for the drift check only)
    bool m_closing = false;
    bool m_attempt = false;                     // a reconnect attempt is under way: the retry timer must not abort it
    QString m_loggedState, m_loggedIdle;        // for the log only: what the last logged media status said
    qint64 m_loggedAt = 0;
    int m_attempts = 0;
    qint64 m_reconnectDeadline = 0;
    int m_reconnectDelay = 0;
    QTimer m_phase, m_drift, m_retry;           // phase: connect status, launch or load timeout
};

} // namespace abp::cast
