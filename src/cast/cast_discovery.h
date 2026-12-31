// SPDX-License-Identifier: MIT
// Finding Cast devices (`_googlecast._tcp` over mDNS). The interface keeps the platform apart from the core: Android implements it
// with NsdManager (src/cast/android), a desktop one (QMdnsEngine) follows, tests use a fake. Qt Core only.
#pragma once
#include <QObject>
#include <QString>

namespace abp::cast {

struct CastDevice {
    QString id;          // the device's stable id (TXT "id"), or host:port when it did not say
    QString name;        // friendly name (TXT "fn")
    QString model;       // TXT "md"
    QString host;        // an IP address
    quint16 port = 8009;
};

class ICastDiscovery : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // Browsing runs only while the picker is open (and a little after): start() and stop() are cheap and idempotent.
    virtual void start() = 0;
    virtual void stop() = 0;
    // False when this platform cannot browse (no permission, no multicast): the picker then offers "add by IP" only.
    virtual bool isAvailable() const { return true; }
signals:
    void deviceFound(const abp::cast::CastDevice &d);
    void deviceLost(const QString &id);
    void availabilityChanged();
};

} // namespace abp::cast
