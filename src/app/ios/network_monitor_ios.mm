// SPDX-License-Identifier: MIT
// iOS INetworkMonitor over NWPathMonitor (Network.framework): metered = the active path is "expensive" (cellular, personal
// hotspot) or "constrained" (Low Data Mode). Compiled with ARC (src/app/CMakeLists.txt).
#include "network_monitor.h"

#include <QPointer>
#include <atomic>
#include <memory>

#import <Network/Network.h>

namespace abp {

namespace {

class IosNetworkMonitor : public INetworkMonitor {
public:
    explicit IosNetworkMonitor(QObject *parent) : INetworkMonitor(parent)
    {
        m_monitor = nw_path_monitor_create();
        m_queue = dispatch_queue_create("org.oriel.netmon", DISPATCH_QUEUE_SERIAL);
        nw_path_monitor_set_queue(m_monitor, m_queue);
        QPointer<IosNetworkMonitor> self(this);
        nw_path_monitor_set_update_handler(m_monitor, ^(nw_path_t path) {
            const bool metered = nw_path_is_expensive(path) || nw_path_is_constrained(path);
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!self) return;
                if (self->m_metered.exchange(metered) != metered) emit self->meteredChanged();
            });
        });
        nw_path_monitor_start(m_monitor);
    }
    ~IosNetworkMonitor() override { nw_path_monitor_cancel(m_monitor); }
    bool metered() const override { return m_metered.load(); }

private:
    nw_path_monitor_t m_monitor;
    dispatch_queue_t m_queue;
    std::atomic<bool> m_metered{false};
};

} // namespace

INetworkMonitor *createIosNetworkMonitor(QObject *parent) { return new IosNetworkMonitor(parent); }

} // namespace abp
