// SPDX-License-Identifier: MIT
// Cast v2 wire format: the CastMessage protobuf (proto2) written and read by hand, and the 4 byte big-endian length framing
// (docs/cast-design.md section 5.3). Qt Core only, no libprotobuf.
#pragma once
#include <QByteArray>
#include <QString>

namespace abp::cast {

inline constexpr char kNsConnection[] = "urn:x-cast:com.google.cast.tp.connection";
inline constexpr char kNsHeartbeat[] = "urn:x-cast:com.google.cast.tp.heartbeat";
inline constexpr char kNsReceiver[] = "urn:x-cast:com.google.cast.receiver";
inline constexpr char kNsMedia[] = "urn:x-cast:com.google.cast.media";
inline constexpr char kSenderId[] = "sender-0";
inline constexpr char kReceiverId[] = "receiver-0";
inline constexpr int kMaxFrameBytes = 64 * 1024;   // the Cast channel limit

struct CastMessage {
    QString source, destination, ns;   // sender id, destination id, namespace
    bool binary = false;               // payload_type BINARY
    QString payload;                   // payload_utf8 (JSON text) for string messages
    QByteArray binaryPayload;
    bool operator==(const CastMessage &o) const
    {
        return source == o.source && destination == o.destination && ns == o.ns && binary == o.binary
            && payload == o.payload && binaryPayload == o.binaryPayload;
    }
};

// The protobuf body of one message (no length prefix).
QByteArray encodeMessage(const CastMessage &m);
// Parses a protobuf body. Unknown fields are skipped; false on a truncated or malformed body.
bool decodeMessage(const QByteArray &body, CastMessage *out);
// Length prefix plus body, ready for the socket. Empty when the body would exceed kMaxFrameBytes.
QByteArray frameMessage(const CastMessage &m);

// Reassembles frames from a byte stream.
class FrameDecoder {
public:
    void feed(const QByteArray &bytes) { m_buf += bytes; }
    // True and fills `out` when a whole message is buffered. After bad() is true nothing more is returned.
    bool next(CastMessage *out);
    bool bad() const { return m_bad; }
private:
    QByteArray m_buf;
    bool m_bad = false;
};

} // namespace abp::cast
