// SPDX-License-Identifier: MIT
// Minimal read-only zip access (central directory, stored and deflate entries) for EPUB files.
// No encryption, no zip64 (an EPUB over 4 GB is not a thing we open).
#pragma once
#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

namespace abp {

class ZipReader {
public:
    // Parses the central directory of the zip held in `data`. Check ok() / error().
    explicit ZipReader(QByteArray data);
    bool ok() const { return m_error.isEmpty(); }
    QString error() const { return m_error; }
    QStringList names() const;
    qint64 uncompressedSize(const QString &name) const { return m_entries.contains(name) ? qint64(m_entries[name].usize) : 0; }
    bool contains(const QString &name) const { return m_entries.contains(name); }
    // Largest entry read() hands out by default (images and other binaries); text entries use kMaxTextEntry.
    static constexpr qint64 kMaxEntry = 32LL * 1024 * 1024;
    static constexpr qint64 kMaxTextEntry = 16LL * 1024 * 1024;
    // Uncompressed bytes of an entry; empty (and *okOut false) when missing, corrupt or larger than maxBytes.
    QByteArray read(const QString &name, bool *okOut = nullptr, qint64 maxBytes = kMaxEntry) const;

private:
    struct Entry {
        quint16 method = 0;
        quint32 crc = 0, csize = 0, usize = 0, localOffset = 0;
    };
    QByteArray m_data;
    QHash<QString, Entry> m_entries;
    QStringList m_order;
    QString m_error;
};

} // namespace abp
