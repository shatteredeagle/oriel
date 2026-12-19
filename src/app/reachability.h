// SPDX-License-Identifier: MIT
// "The network came back": QNetworkInformation's reachability (Linux NetworkManager, Windows, macOS, Android), reduced to one
// signal. A change of network while online (Wi-Fi to mobile data) also counts: open sockets died with the old one.
// Without a backend nothing is ever emitted, and the callers' timers and the sockets' own retries cover the gap.
#pragma once
#include <QElapsedTimer>
#include <QObject>

namespace abp {

class ReachabilityWatcher : public QObject {
    Q_OBJECT
public:
    explicit ReachabilityWatcher(QObject *parent = nullptr);
    bool available() const { return m_available; }
    bool online() const;                 // true when unknown
signals:
    void regained();                     // offline -> online, or the transport changed while online
    void lost();
private:
    void check(bool transportChanged);
    bool m_available = false;
    bool m_wasOnline = true;
    QElapsedTimer m_last;
};

} // namespace abp
