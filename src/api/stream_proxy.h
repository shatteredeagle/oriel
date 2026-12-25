// SPDX-License-Identifier: MIT
// A loopback HTTP relay for desktop audio. Qt Multimedia (FFmpeg, AVFoundation) opens a URL itself and cannot send custom
// headers, so with a Cloudflare Access service token set the player is pointed at http://127.0.0.1:<port>/s/<id>.<ext> and
// this relays the request (Range included) through a GatedNam, which adds the token headers. 127.0.0.1 only; the real URL
// (with the ?token=) never leaves the process. Android plays through ExoPlayer, whose data source adds the headers itself.
#pragma once
#include <QHash>
#include <functional>
#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>
#include <QTcpServer>
#include <QUrl>

namespace abp {

class StreamProxy : public QObject {
    Q_OBJECT
public:
    explicit StreamProxy(QObject *parent = nullptr, QNetworkAccessManager *nam = nullptr);
    bool start();                       // listens on 127.0.0.1, any port; false when that fails
    quint16 port() const { return m_server.serverPort(); }
    // The loopback URL for a real one (stable for the same url). Empty url when the proxy is not listening.
    QUrl wrap(const QUrl &real);
    // The current access token. Audiobookshelf's short-lived tokens rotate while the app runs, but the wrapped URLs keep the
    // token they were made with: each relayed request swaps in the provider's value (only when the URL carries ?token=).
    void setTokenProvider(std::function<QString()> p) { m_tokenProvider = std::move(p); }
    QUrl withCurrentToken(const QUrl &real) const;
    int connections() const { return m_connections; }
    // True when `u` should go through the relay: a credential is set and the url's host is one the gate sends it to.
    static bool needed(const QUrl &u);

private:
    void onConnection();
    class Conn;
    friend class Conn;
    QTcpServer m_server;
    QNetworkAccessManager *m_nam;
    QHash<QString, QUrl> m_urls;
    QStringList m_order;
    std::function<QString()> m_tokenProvider;
    int m_connections = 0;
};

} // namespace abp
