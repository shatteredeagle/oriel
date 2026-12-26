// SPDX-License-Identifier: MIT
#include "inflate.h"
#include <cstdint>

namespace abp {
namespace {

constexpr int kMaxBits = 15;

struct Huffman {
    uint16_t count[kMaxBits + 1] = {};
    uint16_t symbol[288] = {};
};

// Canonical Huffman table from code lengths. Returns false for an over-subscribed set.
bool build(Huffman &h, const uint8_t *lengths, int n)
{
    for (int i = 0; i <= kMaxBits; ++i) h.count[i] = 0;
    for (int i = 0; i < n; ++i) h.count[lengths[i]]++;
    int left = 1;
    for (int len = 1; len <= kMaxBits; ++len) {
        left <<= 1;
        left -= h.count[len];
        if (left < 0) return false;
    }
    uint16_t offs[kMaxBits + 2];
    offs[1] = 0;
    for (int len = 1; len < kMaxBits; ++len) offs[len + 1] = offs[len] + h.count[len];
    for (int i = 0; i < n; ++i)
        if (lengths[i]) h.symbol[offs[lengths[i]]++] = uint16_t(i);
    return true;
}

class Decoder {
public:
    Decoder(const QByteArray &in, QByteArray *out, qint64 maxSize)
        : m_in(reinterpret_cast<const uint8_t *>(in.constData())), m_size(in.size()), m_out(out), m_max(maxSize) {}

    bool run()
    {
        bool last;
        do {
            int a = bits(1), b = bits(2);
            if (m_bad) return false;
            last = a;
            bool ok;
            switch (b) {
            case 0: ok = stored(); break;
            case 1: ok = fixedBlock(); break;
            case 2: ok = dynamicBlock(); break;
            default: ok = false;
            }
            if (!ok || m_bad) return false;
        } while (!last);
        return true;
    }

private:
    int bits(int need)
    {
        long val = m_bitBuf;
        while (m_bitCnt < need) {
            if (m_pos >= m_size) { m_bad = true; return 0; }
            val |= long(m_in[m_pos++]) << m_bitCnt;
            m_bitCnt += 8;
        }
        m_bitBuf = int(val >> need);
        m_bitCnt -= need;
        return int(val & ((1L << need) - 1));
    }

    int decode(const Huffman &h)
    {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            code |= bits(1);
            if (m_bad) return -1;
            int count = h.count[len];
            if (code - count < first) return h.symbol[index + (code - first)];
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }

    bool stored()
    {
        m_bitBuf = 0;
        m_bitCnt = 0;
        if (m_pos + 4 > m_size) return false;
        unsigned len = m_in[m_pos] | (m_in[m_pos + 1] << 8);
        unsigned nlen = m_in[m_pos + 2] | (m_in[m_pos + 3] << 8);
        m_pos += 4;
        if (len != (~nlen & 0xffff) || m_pos + qint64(len) > m_size) return false;
        if (m_out->size() + qint64(len) > m_max) return false;
        m_out->append(reinterpret_cast<const char *>(m_in + m_pos), int(len));
        m_pos += len;
        return true;
    }

    bool codes(const Huffman &lit, const Huffman &dist)
    {
        static const uint16_t lbase[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const uint16_t lext[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const uint16_t dbase[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const uint16_t dext[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            int sym = decode(lit);
            if (sym < 0) return false;
            if (sym < 256) {
                if (m_out->size() >= m_max) return false;
                m_out->append(char(sym));
            } else if (sym == 256) {
                return true;
            } else {
                sym -= 257;
                if (sym >= 29) return false;
                int len = lbase[sym] + bits(lext[sym]);
                int ds = decode(dist);
                if (ds < 0 || ds >= 30) return false;
                qint64 d = dbase[ds] + bits(dext[ds]);
                if (m_bad || d > m_out->size() || m_out->size() + len > m_max) return false;
                qint64 from = m_out->size() - d;
                for (int i = 0; i < len; ++i) m_out->append(m_out->at(int(from + i)));
            }
        }
    }

    bool fixedBlock()
    {
        // Built once, thread-safely (several threads inflate entries of the same book).
        struct Fixed { Huffman lit, dist; };
        static const Fixed fixed = [] {
            Fixed f;
            Huffman &lit = f.lit, &dist = f.dist;
            uint8_t l[288];
            int i = 0;
            for (; i < 144; ++i) l[i] = 8;
            for (; i < 256; ++i) l[i] = 9;
            for (; i < 280; ++i) l[i] = 7;
            for (; i < 288; ++i) l[i] = 8;
            build(lit, l, 288);
            uint8_t d[30];
            for (i = 0; i < 30; ++i) d[i] = 5;
            build(dist, d, 30);
            return f;
        }();
        return codes(fixed.lit, fixed.dist);
    }

    bool dynamicBlock()
    {
        static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        int nlen = bits(5) + 257, ndist = bits(5) + 1, ncode = bits(4) + 4;
        if (m_bad || nlen > 286 || ndist > 30) return false;
        uint8_t lengths[320] = {};
        for (int i = 0; i < ncode; ++i) lengths[order[i]] = uint8_t(bits(3));
        if (m_bad) return false;
        Huffman lencode;
        if (!build(lencode, lengths, 19)) return false;
        int idx = 0;
        uint8_t ll[320] = {};
        while (idx < nlen + ndist) {
            int sym = decode(lencode);
            if (sym < 0) return false;
            if (sym < 16) {
                ll[idx++] = uint8_t(sym);
            } else {
                int len = 0, rep;
                if (sym == 16) {
                    if (idx == 0) return false;
                    len = ll[idx - 1];
                    rep = 3 + bits(2);
                } else if (sym == 17) {
                    rep = 3 + bits(3);
                } else {
                    rep = 11 + bits(7);
                }
                if (m_bad || idx + rep > nlen + ndist) return false;
                while (rep--) ll[idx++] = uint8_t(len);
            }
        }
        if (ll[256] == 0) return false;
        Huffman lit, dist;
        if (!build(lit, ll, nlen) || !build(dist, ll + nlen, ndist)) return false;
        return codes(lit, dist);
    }

    const uint8_t *m_in;
    qint64 m_size;
    qint64 m_pos = 0;
    QByteArray *m_out;
    qint64 m_max;
    long m_bitBuf = 0;
    int m_bitCnt = 0;
    bool m_bad = false;
};

} // namespace

bool inflateRaw(const QByteArray &in, QByteArray *out, qint64 maxSize, qint64 expectedSize)
{
    out->clear();
    if (expectedSize > 0) out->reserve(qsizetype(qMin(expectedSize, maxSize)));   // one allocation, no growth copies
    return Decoder(in, out, maxSize).run();
}

} // namespace abp
