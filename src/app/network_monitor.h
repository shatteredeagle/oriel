// SPDX-License-Identifier: MIT
// Is the network the app would download over metered (mobile data, a hotspot)? The Wi-Fi-only download policy asks this
// through an interface so the core stays free of platform code: desktops are "unmetered" (no policy effect), Android reads
// ConnectivityManager.isActiveNetworkMetered over JNI (src/app/android/network_monitor_android.cpp), iOS asks NWPathMonitor
// (src/app/ios/network_monitor_ios.mm), tests use a fake.
#pragma once
#include <QObject>

namespace abp {

class INetworkMonitor : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual bool metered() const = 0;
    // Re-reads the system state now; emits meteredChanged when it moved. Called on a slow timer while downloads wait on the
    // policy, never otherwise (no polling when nothing depends on it). No-op where the state is always the same.
    virtual void recheck() {}
signals:
    void meteredChanged();
};

// Desktop default: never metered. Tests subclass or use setMetered.
class UnmeteredNetworkMonitor : public INetworkMonitor {
    Q_OBJECT
public:
    using INetworkMonitor::INetworkMonitor;
    bool metered() const override { return m_metered; }
    void setMetered(bool m) { if (m == m_metered) return; m_metered = m; emit meteredChanged(); }
private:
    bool m_metered = false;
};

// The platform's monitor: Android's ConnectivityManager, else an unmetered one. Owned by `parent`.
INetworkMonitor *createNetworkMonitor(QObject *parent);

} // namespace abp
