// SPDX-License-Identifier: MIT
// "Mark as finished / not finished": the user's explicit choices that Audiobookshelf has not accepted yet, kept on disk
// (docs/sync.md, "Marking a book finished"). One entry per library entry. While an entry is unsent, or was accepted a moment
// ago, nothing the server says about that book (socket echo, catch-up pull, library refresh) may flip the flag back: the user's
// action is newer than whatever the server still holds. No tokens: item ids, flags, seconds.
#pragma once
#include <QHash>
#include <QObject>
#include <QStringList>

namespace abp {

struct FinishedMark {
    QString id;                    // the library entry (its audio item, or the ebook item of an ebook-only entry)
    bool finished = true;
    QString audioId;               // item whose audio progress changes ("" when the entry has no audio)
    QString ebookId;               // item whose reading progress changes ("" when it has no ebook); may equal audioId
    double positionSec = -1;       // audio: the position to hold after the mark (the duration when finishing); -1 untouched
    double durationSec = 0;
    double ebookFraction = -1;     // ebook: 0..1 to hold after the mark; -1 untouched
    qint64 setAt = 0;              // device clock, ms since epoch
    bool dirty = true;             // not yet accepted by the server (some target still owed)
    QStringList owed;              // item ids still to be PATCHed
    qint64 deliveredAt = 0;        // device clock of the last accepted target (grace period against stale echoes)
    bool valid() const { return !id.isEmpty() && (!audioId.isEmpty() || !ebookId.isEmpty()); }
    QStringList targets() const;   // audioId and ebookId, once each
};

class FinishedMarks : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    static constexpr qint64 kGraceMs = 15000;   // after delivery, stale server rows for this book are still ignored
    explicit FinishedMarks(const QString &file, QObject *parent = nullptr);

    void put(const FinishedMark &m);                         // replaces the entry, dirty, every target owed
    FinishedMark get(const QString &id) const { return m_all.value(id); }
    bool has(const QString &id) const { return m_all.contains(id); }
    QStringList dirtyIds() const;
    void delivered(const QString &id, const QString &targetItem, qint64 nowMs);   // one target accepted
    void drop(const QString &id);
    void reload() { m_all.clear(); load(); }   // the file now belongs to another account (see OrielCore)
    int size() const { return m_all.size(); }
    // The mark that covers a server item id (audio or ebook item of an entry), if it still guards it at nowMs: unsent, or accepted
    // less than kGraceMs ago. Returns an invalid mark otherwise.
    FinishedMark guarding(const QString &itemId, qint64 nowMs) const;
    QList<FinishedMark> guardingAll(qint64 nowMs) const;     // every mark that still guards its book

private:
    void load();
    void save() const;
    QString m_file;
    QHash<QString, FinishedMark> m_all;
};

} // namespace abp
