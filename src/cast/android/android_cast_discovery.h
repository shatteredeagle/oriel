// SPDX-License-Identifier: MIT
// AndroidCastDiscovery: ICastDiscovery over the platform's NsdManager (org.oriel.core.CastDiscovery, Java), reached through JNI.
// No Google Play services. Java reports from NsdManager's thread; the results are queued onto this object's thread.
#pragma once
#include "cast/cast_discovery.h"

namespace abp::cast {

class AndroidCastDiscovery : public ICastDiscovery {
    Q_OBJECT
public:
    explicit AndroidCastDiscovery(QObject *parent = nullptr);
    ~AndroidCastDiscovery() override;
    void start() override;
    void stop() override;
    bool isAvailable() const override { return m_available; }
    void setAvailable(bool ok);   // Java reports that the platform refused (no NSD, permission denied)
private:
    bool m_available = true;   // until Java says the platform refused (no NSD, permission denied)
    bool m_started = false;
};

} // namespace abp::cast
