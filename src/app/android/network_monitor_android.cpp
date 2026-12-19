// SPDX-License-Identifier: MIT
// Metered-network detection for the Wi-Fi-only download policy: ConnectivityManager.isActiveNetworkMetered() over JNI. Compiles
// on Android only (see src/app/CMakeLists.txt). Needs android.permission.ACCESS_NETWORK_STATE in the manifest. Polled by the
// downloads controller (recheck) only while downloads wait on the policy, so an idle core never wakes for it.
#include "../network_monitor.h"
#include <QJniEnvironment>
#include <QJniObject>
#include <QCoreApplication>

namespace abp {

namespace {
class AndroidNetworkMonitor : public INetworkMonitor {
public:
    explicit AndroidNetworkMonitor(QObject *parent) : INetworkMonitor(parent) { m_metered = read(); }
    bool metered() const override { return m_metered; }
    void recheck() override
    {
        const bool m = read();
        if (m == m_metered) return;
        m_metered = m;
        emit meteredChanged();
    }
private:
    // Unknown (no context, no permission, JNI error) reads as unmetered: a broken probe must not stall downloads for good.
    static bool read()
    {
        QJniEnvironment env;
        const QJniObject ctx = QNativeInterface::QAndroidApplication::context();
        if (!ctx.isValid()) return false;
        const QJniObject name = QJniObject::fromString(QStringLiteral("connectivity"));
        const QJniObject cm = ctx.callObjectMethod("getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;", name.object<jstring>());
        bool metered = false;
        if (cm.isValid()) metered = cm.callMethod<jboolean>("isActiveNetworkMetered", "()Z");
        if (env->ExceptionCheck()) { env->ExceptionClear(); return false; }
        return metered;
    }
    bool m_metered = false;
};
} // namespace

INetworkMonitor *createAndroidNetworkMonitor(QObject *parent) { return new AndroidNetworkMonitor(parent); }

} // namespace abp
