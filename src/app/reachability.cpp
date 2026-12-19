// SPDX-License-Identifier: MIT
#include "reachability.h"
#include <QNetworkInformation>

namespace abp {

ReachabilityWatcher::ReachabilityWatcher(QObject *parent) : QObject(parent)
{
    if (!QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability) && !QNetworkInformation::instance()) {
        qInfo("network: no reachability backend, relying on retries");
        return;
    }
    QNetworkInformation *ni = QNetworkInformation::instance();
    if (!ni) return;
    m_available = true;
    m_wasOnline = ni->reachability() != QNetworkInformation::Reachability::Disconnected;
    connect(ni, &QNetworkInformation::reachabilityChanged, this, [this] { check(false); });
    if (ni->supports(QNetworkInformation::Feature::TransportMedium))
        connect(ni, &QNetworkInformation::transportMediumChanged, this, [this] { check(true); });
    qInfo("network: watching reachability (backend %s)", qPrintable(ni->backendName()));
}

bool ReachabilityWatcher::online() const
{
    const QNetworkInformation *ni = QNetworkInformation::instance();
    return !ni || ni->reachability() != QNetworkInformation::Reachability::Disconnected;
}

void ReachabilityWatcher::check(bool transportChanged)
{
    const bool on = online();
    if (!on) {
        if (m_wasOnline) { m_wasOnline = false; qInfo("network: lost"); emit lost(); }
        return;
    }
    const bool back = !m_wasOnline;
    m_wasOnline = true;
    if (!back && !transportChanged) return;
    // The system often reports the same change twice in a row (reachability, then transport).
    if (m_last.isValid() && m_last.elapsed() < 1000) return;
    m_last.start();
    qInfo("network: %s", back ? "regained" : "changed");
    emit regained();
}

} // namespace abp
