// SPDX-License-Identifier: MIT
// Wires a PlayerController to an IPlatformMediaSession (both directions).
#pragma once
#include "mediasession.h"
#include <QObject>
#include <functional>

namespace abp {

class PlayerController;

class MediaSessionBridge : public QObject {
    Q_OBJECT
public:
    MediaSessionBridge(PlayerController *player, IPlatformMediaSession *session, QObject *parent = nullptr);

    // The cover url from the server carries the auth token and must never be
    // handed to other apps. By default only file:// urls and token-free http(s)
    // urls pass; the app can install a resolver that returns a locally cached
    // cover (file://) instead.
    void setArtUrlResolver(std::function<QUrl(const QUrl &)> r);
    static bool isSafeArtUrl(const QUrl &u);

private:
    void pushMetadata();
    void pushPlayback();
    void pushVolume();
    PlayerController *p_;
    IPlatformMediaSession *s_;
    std::function<QUrl(const QUrl &)> resolver_;
};

} // namespace abp
