// SPDX-License-Identifier: MIT
#include "cast_controller.h"
#include "audio/playercontroller.h"
#include "cast_audio_output.h"
#include "cast_log.h"
#include <QHostAddress>
#include <algorithm>

namespace abp::cast {

// ---- CastDeviceModel -------------------------------------------------------------------------------------------

QHash<int, QByteArray> CastDeviceModel::roleNames() const
{
    return {{IdRole, "id"}, {NameRole, "name"}, {ModelRole, "model"}, {HostRole, "host"}};
}

QVariant CastDeviceModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_devices.size()) return {};
    const CastDevice &d = m_devices.at(index.row());
    switch (role) {
    case IdRole: return d.id;
    case NameRole: return d.name;
    case ModelRole: return d.model;
    case HostRole: return d.host;
    default: return {};
    }
}

QVariantMap CastDeviceModel::get(int row) const
{
    if (row < 0 || row >= m_devices.size()) return {};
    const CastDevice &d = m_devices.at(row);
    return {{"id", d.id}, {"name", d.name}, {"model", d.model}, {"host", d.host}};
}

void CastDeviceModel::upsert(const CastDevice &d)
{
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices[i].id != d.id) continue;
        m_devices[i] = d;
        emit dataChanged(index(i), index(i));
        return;
    }
    int at = 0;   // sorted by name
    while (at < m_devices.size() && QString::localeAwareCompare(m_devices[at].name, d.name) < 0) ++at;
    beginInsertRows({}, at, at);
    m_devices.insert(at, d);
    endInsertRows();
    emit countChanged();
}

void CastDeviceModel::remove(const QString &id)
{
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices[i].id != id) continue;
        beginRemoveRows({}, i, i);
        m_devices.remove(i);
        endRemoveRows();
        emit countChanged();
        return;
    }
}

void CastDeviceModel::clear()
{
    if (m_devices.isEmpty()) return;
    beginResetModel();
    m_devices.clear();
    endResetModel();
    emit countChanged();
}

bool CastDeviceModel::find(const QString &id, CastDevice *out) const
{
    for (const CastDevice &d : m_devices)
        if (d.id == id) { if (out) *out = d; return true; }
    return false;
}

// ---- CastController --------------------------------------------------------------------------------------------

CastController::CastController(RoutingAudioOutput *routing, ICastDiscovery *discovery, const Options &opts, QObject *parent)
    : QObject(parent), m_routing(routing), m_discovery(discovery), m_opts(opts), m_devices(this)
{
    m_window.setSingleShot(true);
    connect(&m_window, &QTimer::timeout, this, &CastController::stopDiscovery);
    if (m_discovery) {
        connect(m_discovery, &ICastDiscovery::deviceFound, &m_devices, &CastDeviceModel::upsert);
        connect(m_discovery, &ICastDiscovery::deviceLost, &m_devices, &CastDeviceModel::remove);
        connect(m_discovery, &ICastDiscovery::availabilityChanged, this, &CastController::changed);
    }
    CastSession *s = m_routing->cast()->session();
    connect(s, &CastSession::deviceReady, this, &CastController::onReady);
    connect(s, &CastSession::lost, this, &CastController::onLost);
    connect(s, &CastSession::reconnecting, this, [this] { if (m_state == QLatin1String("connected")) setState(QStringLiteral("reconnecting")); });
    connect(s, &CastSession::reconnected, this, [this] { if (m_state == QLatin1String("reconnecting")) setState(QStringLiteral("connected")); });
}

void CastController::setState(const QString &s)
{
    if (s == m_state) return;
    m_state = s;
    emit changed();
}

void CastController::startDiscovery()
{
    if (!m_discovery) return;
    m_discovery->start();
    m_discovering = true;
    m_window.start(m_opts.discoveryWindowMs);
    emit changed();
}

void CastController::stopDiscovery()
{
    m_window.stop();
    if (m_discovery) m_discovery->stop();
    if (m_discovering) { m_discovering = false; emit changed(); }
}

void CastController::clearError()
{
    if (m_error.isEmpty()) return;
    m_error.clear();
    emit changed();
}

void CastController::connectDevice(const QString &id)
{
    CastDevice d;
    if (!m_devices.find(id, &d)) {
        m_error = tr("That device is no longer visible. Check that it is on and on the same network.");
        qInfo("cast: device not visible any more (%d in the list), error shown: %s", int(m_devices.rowCount()), qPrintable(m_error));
        emit changed();
        return;
    }
    connectTo(d.id, d.name, d.host, d.port ? d.port : m_opts.port);
}

void CastController::connectHost(const QString &host)
{
    QHostAddress a;
    const QString h = host.trimmed();
    if (!a.setAddress(h) || a.isNull() || a.isLoopback() || a.isMulticast() || a == QHostAddress::Any || a == QHostAddress::AnyIPv6
        || a == QHostAddress::Broadcast) {
        m_error = tr("Enter the device's IP address on your network, for example 192.168.1.20.");
        qInfo("cast: typed address rejected, error shown: %s", qPrintable(m_error));
        emit changed();
        return;
    }
    connectTo(QStringLiteral("host:") + a.toString(), a.toString(), a.toString(), m_opts.port);
}

void CastController::connectTo(const QString &id, const QString &name, const QString &host, quint16 port)
{
    qInfo("cast: connecting to \"%s\" at %s:%u (%d device(s) found, state was %s)", qPrintable(name), qPrintable(host), unsigned(port), int(m_devices.rowCount()),
          qPrintable(m_state));
    if (m_routing->casting()) m_routing->routeToLocal(true);   // moving from one device to another passes through this one
    if (m_state != QLatin1String("idle")) m_routing->cast()->session()->close(true);   // the old device is told to stop before the new session opens
    m_error.clear();
    m_deviceId = id;
    m_deviceName = name;
    m_state = QStringLiteral("connecting");
    emit changed();
    m_routing->cast()->session()->open(host, port);
}

void CastController::onReady()
{
    if (m_state != QLatin1String("connecting")) return;
    qInfo("cast: connected to the device, playback moves to it");
    setState(QStringLiteral("connected"));
    m_routing->routeToCast();
}

void CastController::onLost(const QString &reason)
{
    const bool wasCasting = m_routing->casting();
    const QString name = m_deviceName;
    if (wasCasting) m_routing->routeToLocal(false);   // paused on this device, at the last position
    m_error = wasCasting ? tr("Lost the connection to %1. Playback is paused on this device.").arg(name) : reason;
    qInfo("cast: lost the device (%s), error shown: %s", qPrintable(reason), qPrintable(m_error));
    if (wasCasting && m_player) m_player->postNotice(m_error);
    m_deviceName.clear();
    m_deviceId.clear();
    m_state = QStringLiteral("idle");
    emit changed();
}

void CastController::stopCasting()
{
    qInfo("cast: stop casting (state %s)", qPrintable(m_state));
    if (m_routing->casting()) m_routing->routeToLocal(true);
    m_routing->cast()->session()->close(true);
    m_deviceName.clear();
    m_deviceId.clear();
    m_error.clear();
    setState(QStringLiteral("idle"));
    emit changed();
}

void CastController::noteForeground(bool visible)
{
    if (m_state != QLatin1String("idle")) qInfo("cast: app is now %s while casting (state %s)", visible ? "in the foreground" : "in the background", qPrintable(m_state));
}

void CastController::shutdown()
{
    if (m_state != QLatin1String("idle")) stopCasting();
}

} // namespace abp::cast
