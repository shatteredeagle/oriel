// SPDX-License-Identifier: MIT
// The last reading position of each ebook, kept on disk. A position is "dirty" until Audiobookshelf has accepted
// it, so reading offline keeps working: the position is saved here, uploaded when the server is reachable again,
// and still found on the next start. No tokens, no book text: item id, EPUB CFI, fraction, timestamps.
#pragma once
#include <QHash>
#include <QObject>
#include <QStringList>

namespace abp {

struct EbookPosition {
    QString id;                 // library item id
    QString cfi;
    double fraction = 0;        // 0..1
    int finished = -1;          // -1 leave the flag alone, 0 clear, 1 set
    qint64 savedAt = 0;         // device clock, ms since epoch
    bool dirty = true;          // not yet accepted by the server
    bool valid() const { return !id.isEmpty() && !cfi.isEmpty(); }
};

class EbookPendingStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    explicit EbookPendingStore(const QString &file, QObject *parent = nullptr);

    void put(const EbookPosition &p);                    // replaces the entry, marks it dirty
    EbookPosition get(const QString &id) const { return m_all.value(id); }
    void markSynced(const QString &id, const QString &cfi);   // only if the stored position is still `cfi`
    void drop(const QString &id);
    QStringList dirtyIds() const;
    int size() const { return m_all.size(); }

    // Where to open the book. `serverKnown`: the server answered (404 included). Offline, the local position is
    // used; online, a dirty local position is used unless the server's was written after it by another device.
    static QString startLocation(const EbookPosition &local, const QString &serverCfi, qint64 serverLastUpdate, bool serverKnown);

private:
    void load();
    void save() const;
    QString m_file;
    QHash<QString, EbookPosition> m_all;
};

} // namespace abp
