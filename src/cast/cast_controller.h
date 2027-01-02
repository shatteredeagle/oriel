// SPDX-License-Identifier: MIT
// CastController: the casting surface of the core (docs/cast-design.md 5.6). Owns nothing of the audio path except the decision to
// route it: discovery, the device list, connect and stop. The UI sees it as the `cast` object (replicated by CoreServer).
#pragma once
#include "cast_discovery.h"
#include "routing_audio_output.h"
#include <QAbstractListModel>
#include <QTimer>
#include <QVector>

namespace abp { class PlayerController; }

namespace abp::cast {

class CastAudioOutput;

class CastDeviceModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, ModelRole, HostRole };
    explicit CastDeviceModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_devices.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE QVariantMap get(int row) const;
    void upsert(const CastDevice &d);
    void remove(const QString &id);
    void clear();
    bool find(const QString &id, CastDevice *out) const;
signals:
    void countChanged();
private:
    QVector<CastDevice> m_devices;
};

class CastController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool discoveryAvailable READ discoveryAvailable NOTIFY changed)
    Q_PROPERTY(bool discovering READ discovering NOTIFY changed)
    // "idle" | "connecting" | "connected" | "reconnecting"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY changed)   // empty unless connecting or connected
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QAbstractItemModel *devices READ devices CONSTANT)
public:
    struct Options {
        int discoveryWindowMs = 60000;   // browsing stops by itself this long after startDiscovery
        quint16 port = 8009;
    };
    // `discovery` may be null (add by IP only). Nothing is owned.
    CastController(RoutingAudioOutput *routing, ICastDiscovery *discovery, const Options &opts, QObject *parent = nullptr);
    CastController(RoutingAudioOutput *routing, ICastDiscovery *discovery, QObject *parent = nullptr)
        : CastController(routing, discovery, Options(), parent) {}

    void setPlayer(PlayerController *p) { m_player = p; }   // for the "paused on this device" notice

    bool available() const { return true; }
    bool discoveryAvailable() const { return m_discovery && m_discovery->isAvailable(); }
    bool discovering() const { return m_discovering; }
    QString state() const { return m_state; }
    QString deviceName() const { return m_deviceName; }
    QString deviceId() const { return m_deviceId; }
    QString error() const { return m_error; }
    QAbstractItemModel *devices() { return &m_devices; }

    Q_INVOKABLE void startDiscovery();
    Q_INVOKABLE void stopDiscovery();
    Q_INVOKABLE void connectDevice(const QString &id);
    Q_INVOKABLE void connectHost(const QString &host);      // an IP address typed by the user
    Q_INVOKABLE void stopCasting();                          // back to this device at the same position
    Q_INVOKABLE void clearError();
    void noteForeground(bool visible);                       // log only: the app went to the background or came back while casting
    void shutdown();                                         // desktop quit: stop the device too

signals:
    void changed();

private:
    void connectTo(const QString &id, const QString &name, const QString &host, quint16 port);
    void setState(const QString &s);
    void onReady();
    void onLost(const QString &reason);

    RoutingAudioOutput *m_routing;
    ICastDiscovery *m_discovery;
    Options m_opts;
    PlayerController *m_player = nullptr;
    CastDeviceModel m_devices;
    QTimer m_window;
    bool m_discovering = false;
    QString m_state = QStringLiteral("idle");
    QString m_deviceName, m_deviceId, m_error;
};

} // namespace abp::cast
