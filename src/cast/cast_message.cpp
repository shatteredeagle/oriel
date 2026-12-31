// SPDX-License-Identifier: MIT
#include "cast_message.h"

namespace abp::cast {

namespace {
void putVarint(QByteArray &b, quint64 n)
{
    while (true) {
        const quint8 c = n & 0x7F;
        n >>= 7;
        if (n) b.append(char(c | 0x80)); else { b.append(char(c)); return; }
    }
}
void putBytes(QByteArray &b, int field, const QByteArray &d)
{
    putVarint(b, quint64(field) << 3 | 2);
    putVarint(b, quint64(d.size()));
    b += d;
}
void putEnum(QByteArray &b, int field, int v)
{
    putVarint(b, quint64(field) << 3);
    putVarint(b, quint64(v));
}
bool getVarint(const QByteArray &b, int &i, quint64 *v)
{
    quint64 n = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        if (i >= b.size()) return false;
        const quint8 c = quint8(b.at(i++));
        n |= quint64(c & 0x7F) << shift;
        if (!(c & 0x80)) { *v = n; return true; }
    }
    return false;
}
}

QByteArray encodeMessage(const CastMessage &m)
{
    QByteArray b;
    putEnum(b, 1, 0);                                   // protocol_version = CASTV2_1_0
    putBytes(b, 2, m.source.toUtf8());
    putBytes(b, 3, m.destination.toUtf8());
    putBytes(b, 4, m.ns.toUtf8());
    putEnum(b, 5, m.binary ? 1 : 0);                    // payload_type
    if (m.binary) putBytes(b, 7, m.binaryPayload);
    else putBytes(b, 6, m.payload.toUtf8());
    return b;
}

bool decodeMessage(const QByteArray &b, CastMessage *out)
{
    CastMessage m;
    int i = 0;
    while (i < b.size()) {
        quint64 key = 0;
        if (!getVarint(b, i, &key)) return false;
        const int field = int(key >> 3), wire = int(key & 7);
        if (wire == 0) {
            quint64 v = 0;
            if (!getVarint(b, i, &v)) return false;
            if (field == 5) m.binary = v == 1;
        } else if (wire == 2) {
            quint64 len = 0;
            if (!getVarint(b, i, &len) || len > quint64(b.size() - i)) return false;
            const QByteArray d = b.mid(i, int(len));
            i += int(len);
            switch (field) {
            case 2: m.source = QString::fromUtf8(d); break;
            case 3: m.destination = QString::fromUtf8(d); break;
            case 4: m.ns = QString::fromUtf8(d); break;
            case 6: m.payload = QString::fromUtf8(d); break;
            case 7: m.binaryPayload = d; break;
            default: break;
            }
        } else if (wire == 1) {
            if (b.size() - i < 8) return false;
            i += 8;
        } else if (wire == 5) {
            if (b.size() - i < 4) return false;
            i += 4;
        } else {
            return false;   // groups are not valid in proto2 CastMessage
        }
    }
    *out = m;
    return true;
}

QByteArray frameMessage(const CastMessage &m)
{
    const QByteArray body = encodeMessage(m);
    if (body.size() > kMaxFrameBytes) return {};
    QByteArray f;
    const quint32 n = quint32(body.size());
    f.append(char(n >> 24)); f.append(char(n >> 16)); f.append(char(n >> 8)); f.append(char(n));
    return f + body;
}

bool FrameDecoder::next(CastMessage *out)
{
    if (m_bad || m_buf.size() < 4) return false;
    const quint32 n = quint32(quint8(m_buf[0])) << 24 | quint32(quint8(m_buf[1])) << 16 | quint32(quint8(m_buf[2])) << 8 | quint8(m_buf[3]);
    if (n > quint32(kMaxFrameBytes)) { m_bad = true; return false; }
    if (m_buf.size() < 4 + int(n)) return false;
    const QByteArray body = m_buf.mid(4, int(n));
    m_buf.remove(0, 4 + int(n));
    if (!decodeMessage(body, out)) { m_bad = true; return false; }
    return true;
}

} // namespace abp::cast
