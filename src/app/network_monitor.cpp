// SPDX-License-Identifier: MIT
#include "network_monitor.h"

namespace abp {

#ifdef Q_OS_ANDROID
INetworkMonitor *createAndroidNetworkMonitor(QObject *parent);   // android/network_monitor_android.cpp
#endif
#ifdef Q_OS_IOS
INetworkMonitor *createIosNetworkMonitor(QObject *parent);       // ios/network_monitor_ios.mm (NWPathMonitor)
#endif

INetworkMonitor *createNetworkMonitor(QObject *parent)
{
#ifdef Q_OS_ANDROID
    return createAndroidNetworkMonitor(parent);
#elif defined(Q_OS_IOS)
    return createIosNetworkMonitor(parent);
#else
    return new UnmeteredNetworkMonitor(parent);
#endif
}

} // namespace abp
