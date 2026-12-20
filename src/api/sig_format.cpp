// SPDX-License-Identifier: MIT
#include "sig_format.h"

namespace abp::sigformat {

namespace {
// Reads a DER length at `i` (short form or 0x81/0x82 long form); advances i. -1 on error.
int readLen(const QByteArray &b, int &i)
{
    if (i >= b.size()) return -1;
    const uchar first = uchar(b[i++]);
    if (first < 0x80) return first;
    const int n = first & 0x7f;
    if (n < 1 || n > 2 || i + n > b.size()) return -1;
    int len = 0;
    for (int k = 0; k < n; ++k) len = (len << 8) | uchar(b[i++]);
    return len;
}

// One INTEGER at `i` -> exactly 32 big-endian bytes, or empty.
QByteArray readInt32(const QByteArray &b, int &i)
{
    if (i >= b.size() || uchar(b[i]) != 0x02) return {};
    ++i;
    const int len = readLen(b, i);
    if (len < 1 || i + len > b.size()) return {};
    QByteArray v = b.mid(i, len);
    i += len;
    if (uchar(v[0]) & 0x80) return {};          // negative: not a valid r or s
    while (v.size() > 1 && v[0] == 0 && v.size() > 32) v.remove(0, 1);   // sign byte (and any redundant zeros)
    if (v.size() > 32) return {};
    return QByteArray(32 - v.size(), '\0') + v;
}

void appendInt(QByteArray &out, const QByteArray &raw32)
{
    int start = 0;
    while (start < 31 && raw32[start] == 0) ++start;
    QByteArray v = raw32.mid(start);
    if (uchar(v[0]) & 0x80) v.prepend('\0');
    out.append(char(0x02));
    out.append(char(v.size()));
    out.append(v);
}
} // namespace

QByteArray derToRaw64(const QByteArray &der)
{
    int i = 0;
    if (der.size() < 8 || uchar(der[i++]) != 0x30) return {};
    const int seqLen = readLen(der, i);
    if (seqLen < 0 || i + seqLen != der.size()) return {};
    const QByteArray r = readInt32(der, i);
    if (r.isEmpty()) return {};
    const QByteArray s = readInt32(der, i);
    if (s.isEmpty() || i != der.size()) return {};
    return r + s;
}

QByteArray rawToDer(const QByteArray &raw)
{
    if (raw.size() != 64) return {};
    QByteArray body;
    appendInt(body, raw.left(32));
    appendInt(body, raw.mid(32));
    QByteArray out;
    out.append(char(0x30));
    if (body.size() < 0x80) {
        out.append(char(body.size()));
    } else {
        out.append(char(0x81));
        out.append(char(body.size()));
    }
    out.append(body);
    return out;
}

} // namespace abp::sigformat
