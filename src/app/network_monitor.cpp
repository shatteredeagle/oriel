// SPDX-License-Identifier: MIT
#include "network_monitor.h"

namespace abp {

#ifdef Q_OS_ANDROID
INetworkMonitor *createAndroidNetworkMonitor(QObject *parent);   // android/network_monitor_android.cpp
#endif

INetworkMonitor *createNetworkMonitor(QObject *parent)
{
#ifdef Q_OS_ANDROID
    return createAndroidNetworkMonitor(parent);
#else
    return new UnmeteredNetworkMonitor(parent);
#endif
}

} // namespace abp
