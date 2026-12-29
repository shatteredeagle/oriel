// SPDX-License-Identifier: MIT
// The Android Auto browse tree as one small JSON file (browse.json), written by the core and read by Java before Qt
// has booted. Pure C++: no models, no network, no clock (the caller passes the time), so the output is deterministic.
// Format and caps: docs/mobile/browse-snapshot.md.
#pragma once
#include "types.h"
#include <QByteArray>
#include <QHash>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

namespace abp {

constexpr int kSnapshotVersion = 1;
constexpr int kSnapshotContinueMax = 20;    // Continue Listening
constexpr int kSnapshotRecentMax = 30;      // Recently Added
constexpr int kSnapshotLevelMax = 100;      // any other level; longer folder lists get letter buckets
constexpr int kSnapshotDownloadsMax = 500;  // Downloads: "all of them", with a safety cap

struct SnapshotInput {
    QVector<BookSummary> books;                 // the merged catalog (ebook-only entries are skipped)
    QHash<QString, qint64> lastListened;        // bookId -> ms since epoch (server lastUpdate), for Continue Listening
    QStringList downloaded;                     // bookIds with a finished audio download
    // Downloaded books the catalog does not know (offline start, failed sync, a cached copy without them), built from what the
    // download itself kept. They appear in Downloads only; an entry whose id is in `books` is ignored (the catalog wins).
    QVector<BookSummary> downloadedExtra;
    qint64 generatedAt = 0;                     // ms since epoch, written verbatim
};

struct SnapshotItem {
    QString id;             // "book:<id>", "tab:continue", "series:<name>", ... (opaque to Java)
    QString title;
    QString subtitle;       // author for a book, "N books" is left to Java (see count)
    bool browsable = false; // folder; false = playable book
    int durationSec = 0;
    int pct = 0;            // progress in per mille, 0..1000
    int state = 0;          // completion: 0 not played, 1 partially played, 2 fully played
    bool downloaded = false;
    int count = 0;          // folders: number of children
};

struct SnapshotNode {
    QString title;
    QVector<SnapshotItem> items;
};

struct Snapshot {
    qint64 generatedAt = 0;
    QMap<QString, SnapshotNode> nodes;      // parent media id -> children; "root" is the entry point
};

Snapshot buildSnapshot(const SnapshotInput &in);
QByteArray snapshotToJson(const Snapshot &s);
// nullopt-like: returns false for anything that is not a version-1 snapshot.
bool snapshotFromJson(const QByteArray &json, Snapshot &out);
// Identifies the tree's shape, completion state and download flags but not the progress numbers: while it stays equal
// a rewrite can wait (progress ticks every few seconds during playback).
QByteArray snapshotStructureKey(const Snapshot &s);
bool writeSnapshotFile(const QString &path, const QByteArray &json);   // atomic

} // namespace abp
