// SPDX-License-Identifier: MIT
// Wire protocol between the headless core (CoreServer) and a UI process (CoreClient): length-prefixed JSON frames over a
// local socket. Specified in docs/mobile/ipc-protocol.md. No QtGui, no desktop-only API: builds for Android unchanged.
#pragma once
#include "api/types.h"
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
class QLocalSocket;
#include <QUrl>

namespace abp::remote {

// Version negotiation: each side states the highest protocol it speaks (`proto`) and the lowest it still accepts
// (`minProto`); the session runs at min(a.proto, b.proto) when that is >= max(a.minProto, b.minProto), else the core
// answers `reject` and closes. Bump kProtocol for any message or field a peer must understand; additive fields do not need it.
constexpr int kProtocol = 1;
constexpr int kMinProtocol = 1;
constexpr int kMaxFrameBytes = 64 * 1024 * 1024;
constexpr int kHotIntervalMs = 250;      // positionSec (and the downloads progress) are pushed at 4 Hz at most, only while visible

// Default endpoint name: `oriel-core-<uid>` on a desktop, the same in the app-private directory on Android.
// On a Unix desktop it is an absolute path in a 0700 directory of this user (the runtime dir), never the shared /tmp (R3S-11); empty when no
// safe directory can be had.
QString defaultSocketName();
// True when the other end of a connected local socket runs as this user (SO_PEERCRED / getpeereid). Checked by the core on accept and by the UI on connect.
bool peerIsCurrentUser(QLocalSocket *s);

// Frames: 4 byte big-endian payload length, then compact UTF-8 JSON (one object per frame).
QByteArray encodeFrame(const QJsonObject &msg);
// Incremental decoder: feed raw bytes, pull complete messages. `bad()` is true once a frame was oversized or not an object.
class FrameDecoder {
public:
    void feed(const QByteArray &data) { m_buf.append(data); }
    bool next(QJsonObject &out);
    bool bad() const { return m_bad; }
private:
    QByteArray m_buf;
    bool m_bad = false;
};

// Covers and the audio session URLs carry the auth token as ?token= . Pushed state never contains it: the core strips
// it, the UI adds the token it asked for (CoreClient::authToken) back on http(s) URLs.
QUrl stripToken(const QUrl &u);
QUrl withToken(const QUrl &u, const QString &token);

QJsonObject bookToJson(const abp::BookSummary &b);        // coverUrl without a token
abp::BookSummary bookFromJson(const QJsonObject &o);

} // namespace abp::remote
