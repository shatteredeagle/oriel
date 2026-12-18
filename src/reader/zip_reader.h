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
    // Uncompressed bytes of an entry; empty (and *okOut false) when missing or corrupt.
    QByteArray read(const QString &name, bool *okOut = nullptr) const;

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
