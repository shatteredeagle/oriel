// SPDX-License-Identifier: MIT
#include "zip_reader.h"
#include "inflate.h"
#include <QtGlobal>
#include <array>

namespace abp {
namespace {
quint16 u16(const QByteArray &d, qint64 p) { return quint16(uchar(d[p]) | (uchar(d[p + 1]) << 8)); }
quint32 u32(const QByteArray &d, qint64 p) { return u16(d, p) | (quint32(u16(d, p + 2)) << 16); }
quint32 crc32(const QByteArray &d)
{
    // Chapters are built on pool threads while the GUI thread reads the same book: the table is made once, thread-safely.
    static const std::array<quint32, 256> table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    quint32 c = 0xFFFFFFFFu;
    for (char ch : d) c = table[(c ^ uchar(ch)) & 0xff] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
}

ZipReader::ZipReader(QByteArray data) : m_data(std::move(data))
{
    const qint64 n = m_data.size();
    // End of central directory: last 22..65557 bytes.
    qint64 eocd = -1;
    for (qint64 p = n - 22; p >= 0 && p >= n - 22 - 65535; --p)
        if (u32(m_data, p) == 0x06054b50) { eocd = p; break; }
    if (eocd < 0) { m_error = QStringLiteral("not a zip file"); return; }
    const int count = u16(m_data, eocd + 10);
    qint64 p = u32(m_data, eocd + 16);
    for (int i = 0; i < count; ++i) {
        if (p < 0 || p + 46 > n || u32(m_data, p) != 0x02014b50) { m_error = QStringLiteral("bad central directory"); return; }
        Entry e;
        quint16 flags = u16(m_data, p + 8);
        e.method = u16(m_data, p + 10);
        e.crc = u32(m_data, p + 16);
        e.csize = u32(m_data, p + 20);
        e.usize = u32(m_data, p + 24);
        const int nameLen = u16(m_data, p + 28), extraLen = u16(m_data, p + 30), commentLen = u16(m_data, p + 32);
        e.localOffset = u32(m_data, p + 42);
        if (p + 46 + nameLen > n) { m_error = QStringLiteral("bad central directory"); return; }
        const QString name = QString::fromUtf8(m_data.constData() + p + 46, nameLen);
        if (!(flags & 1) && !name.endsWith(QLatin1Char('/'))) {
            if (!m_entries.contains(name)) m_order << name;
            m_entries.insert(name, e);
        }
        p += 46 + nameLen + extraLen + commentLen;
    }
}

QStringList ZipReader::names() const { return m_order; }

QByteArray ZipReader::read(const QString &name, bool *okOut, qint64 maxBytes) const
{
    if (okOut) *okOut = false;
    auto it = m_entries.constFind(name);
    if (it == m_entries.constEnd()) return {};
    const Entry &e = *it;
    const qint64 lp = e.localOffset, n = m_data.size();
    if (lp + 30 > n || u32(m_data, lp) != 0x04034b50) return {};
    const qint64 start = lp + 30 + u16(m_data, lp + 26) + u16(m_data, lp + 28);
    if (start + qint64(e.csize) > n || qint64(e.usize) > maxBytes) return {};
    QByteArray out;
    if (e.method == 0) {
        if (e.csize != e.usize) return {};
        out = QByteArray(m_data.constData() + start, int(e.csize));      // the one copy
    } else if (e.method == 8) {
        const QByteArray raw = QByteArray::fromRawData(m_data.constData() + start, int(e.csize));
        // The header's size is the limit: a stream that inflates past it is a bomb (or corrupt), stop there, not at the global cap.
        if (!inflateRaw(raw, &out, qMin<qint64>(maxBytes, e.usize), e.usize)) return {};
    } else {
        return {};
    }
    if (quint32(out.size()) != e.usize) return {};
    if (crc32(out) != e.crc) return {};
    if (okOut) *okOut = true;
    return out;
}

} // namespace abp
