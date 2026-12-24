// SPDX-License-Identifier: MIT
// Listening and reading as one position. A title can have an audiobook and an ebook (one merged library entry, two
// Audiobookshelf items). Whichever format moved MOST RECENTLY is the truth; the other one starts from that place when
// the user opens it (the conversion itself, audio time <-> text, is the reader layer's: src/reader/position_converter.*).
//
// "Moved" is judged like the rest of the sync (docs/sync.md): a format only counts as moved when its position differs
// from the last position this device saw for it (the baseline). An unrelated `lastUpdate` bump on the server (another
// device's session sync with the same position) does not make a format look newer. Times are the server's clock; a local
// move is stamped with the device clock plus the measured skew.
//
// Nothing here writes to the server, and nothing here is touched by an adoption: a converted position that the user did not
// read or play from is never recorded as a move.
#pragma once
#include <QHash>
#include <QObject>
#include <QString>
#include <QVariantMap>

namespace abp {

enum class Format { None, Audio, Ebook };
QString formatName(Format f);                      // "audio" | "ebook" | "none"
Format formatFromName(const QString &s);

constexpr qint64 kNearSimultaneousMs = 30 * 1000;  // two moves closer than this are "at the same time": each keeps its own

// What the tracker knows about one title (key: the audio item id of the merged entry).
struct CrossEntry {
    QString id;
    double audioSeen = -1;          // last audio position seen (seconds), -1 never
    qint64 audioMovedAt = 0;        // server clock, ms; when audioSeen was reached
    bool audioFinished = false;
    QString ebookSeen;              // last EPUB CFI seen, "" never
    qint64 ebookMovedAt = 0;
    bool ebookFinished = false;
    Format declined = Format::None; // the user said "Undo" to an adoption of this format's position ...
    qint64 declinedAt = 0;          // ... made while that format's movedAt was this: no second offer until it moves again
    bool hasAudio() const { return audioSeen > 1.0; }
    bool hasEbook() const { return !ebookSeen.isEmpty(); }
};

struct CrossResult {
    Format winner = Format::None;   // the format that moved last; None when there is nothing to compare or the two are within 30 s
    bool convert = false;           // true: the OTHER format should start from the winner's position
    qint64 marginMs = -1;           // how much later the winner moved; -1: only one format has progress
    double audioSec = 0;            // the audio position (the winner's when winner == Audio)
    QString ebookLocation;          // the EPUB CFI (the winner's when winner == Ebook)
    QString reason;                 // for the log and the tests
    QVariantMap toMap() const;
};

class CrossFormatPosition {
public:
    // The pure decision. `wordMap` false: the title has no usable word map, so positions cannot be converted.
    static CrossResult decide(const CrossEntry &e, bool wordMap = true);
};

// Per-title movement history on disk (no tokens: ids, seconds, CFIs, timestamps).
class CrossFormatStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    explicit CrossFormatStore(const QString &file, QObject *parent = nullptr);

    CrossEntry get(const QString &id) const { return m_all.value(id); }
    int size() const { return m_all.size(); }
    // A position of one format arrived (server row) or was reached here. `atMs`: server clock. True when it counted as a
    // move (first sight, or a different position than the one seen before).
    bool observeAudio(const QString &id, double sec, qint64 atMs, bool finished);
    bool observeEbook(const QString &id, const QString &cfi, qint64 atMs, bool finished);
    // The user undid an adoption of `winner`'s position: do not offer it again until that format moves.
    void decline(const QString &id, Format winner);
    void drop(const QString &id);
    void reload() { m_all.clear(); load(); }   // the file now belongs to another account (see OrielCore)
    // A pull observes one row per book: inside a batch the file is written once, at the matching endBatch(), not once per row.
    void beginBatch() { ++m_batch; }
    void endBatch();

private:
    void load();
    void save() const;
    QString m_file;
    QHash<QString, CrossEntry> m_all;
    int m_batch = 0;
    mutable bool m_dirty = false;   // a save was asked for inside a batch
};

} // namespace abp
