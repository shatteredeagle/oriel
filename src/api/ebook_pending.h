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
    qint64 savedAt = 0;         // recency; an adopted position carries the server's last-update time
    bool dirty = true;          // not yet accepted by the server
    // BASELINE: the location the server held when we last agreed with it (A1a). The upload decision compares the server
    // with this, never with the shared lastUpdate clock. baseKnown false: unknown (older files), decided by time.
    QString baseCfi;
    bool baseKnown = false;
    qint64 touchedAt = 0;       // device clock, set by every put: the 90 day retention counts from here (not savedAt: that can be the server's time)
    bool valid() const { return !id.isEmpty() && !cfi.isEmpty(); }
};

class EbookPendingStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    explicit EbookPendingStore(const QString &file, QObject *parent = nullptr);

    void put(const EbookPosition &p);                    // replaces the entry, marks it dirty
    EbookPosition get(const QString &id) const { return m_all.value(id); }
    void markSynced(const QString &id, const QString &cfi);   // only if the stored position is still `cfi`; also the new baseline
    void setBaseline(const QString &id, const QString &serverCfi);   // first value wins; later ones only through markSynced
    void drop(const QString &id);
    void reload() { m_all.clear(); load(); }   // the file now belongs to another account (see OrielCore)
    QStringList dirtyIds() const;
    int size() const { return m_all.size(); }

    // Where to open the book. `serverKnown`: the server answered (404 included). Offline, the local position is
    // used; online, a dirty local position is used unless the server's was written after it by another device.
    static QString startLocation(const EbookPosition &local, const QString &serverCfi, qint64 serverLastUpdate, bool serverKnown, qint64 skewMs = 0);

    // What to do with a dirty local position once the server answered. Rule (docs/mobile/android-design.md section 8):
    // server still at the baseline (or already equal) -> ours; only the server moved -> theirs; both moved -> the later
    // one on the server's clock (skewMs = server minus device). lastUpdate alone never decides the first two.
    enum class Decision { UploadLocal, UseServer, AlreadyEqual };
    static Decision decide(const EbookPosition &local, const QString &serverCfi, qint64 serverLastUpdate, qint64 skewMs);

private:
    void load();
    void save() const;
    QString m_file;
    QHash<QString, EbookPosition> m_all;
};

} // namespace abp
