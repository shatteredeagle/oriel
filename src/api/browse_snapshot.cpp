// SPDX-License-Identifier: MIT
#include "browse_snapshot.h"
#include "catalog_search.h"
#include "group_model.h"
#include <algorithm>
#include <cmath>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUrl>

namespace abp {

namespace {

QString enc(const QString &s) { return QString::fromLatin1(QUrl::toPercentEncoding(s)); }

SnapshotItem bookItem(const BookSummary &b, const QSet<QString> &dl)
{
    SnapshotItem it;
    it.id = QStringLiteral("book:") + b.bookId;
    it.title = b.title;
    it.subtitle = b.author;
    it.durationSec = int(std::lround(b.durationSec));
    const double p = b.isFinished ? 1.0 : std::clamp(b.progress, 0.0, 1.0);
    it.pct = int(std::lround(p * 1000));
    it.state = b.isFinished ? 2 : (b.progress > 0 ? 1 : 0);
    it.downloaded = dl.contains(b.bookId);
    return it;
}

// Sorting key so "The Hobbit" files under H, like the library table.
QString sortKey(const QString &title)
{
    QString f = foldText(title);
    for (const char *art : {"the ", "a ", "an "})
        if (f.startsWith(QLatin1String(art))) { f = f.mid(int(strlen(art))); break; }
    return f;
}

bool titleLess(const BookSummary &a, const BookSummary &b)
{
    const QString x = sortKey(a.title), y = sortKey(b.title);
    if (x != y) return x < y;
    return a.bookId < b.bookId;
}

QVector<SnapshotItem> booksOf(const QVector<const BookSummary *> &list, const QSet<QString> &dl, int cap)
{
    QVector<SnapshotItem> out;
    for (const BookSummary *b : list) {
        if (out.size() >= cap) break;
        out.push_back(bookItem(*b, dl));
    }
    return out;
}

// A list of folders (series or authors): plain when it fits, else letter buckets of at most kSnapshotLevelMax.
void addFolderList(Snapshot &s, const QString &listId, const QString &title, const QString &kind,
                   const QVector<QPair<QString, int>> &folders /* sorted name, book count */)
{
    auto folderItem = [&](const QPair<QString, int> &f) {
        SnapshotItem it;
        it.id = kind + QLatin1Char(':') + enc(f.first);
        it.title = f.first;
        it.browsable = true;
        it.count = f.second;
        return it;
    };
    SnapshotNode node;
    node.title = title;
    if (folders.size() <= kSnapshotLevelMax) {
        for (const auto &f : folders) node.items.push_back(folderItem(f));
    } else {
        for (int start = 0, n = 0; start < folders.size(); start += kSnapshotLevelMax, ++n) {
            const int end = std::min<int>(start + kSnapshotLevelMax, folders.size());
            auto initial = [](const QString &name) { const QString f = foldText(name); return f.isEmpty() ? QStringLiteral("#") : f.left(1).toUpper(); };
            const QString a = initial(folders.at(start).first), b = initial(folders.at(end - 1).first);
            SnapshotNode bucket;
            bucket.title = a == b ? a : a + QStringLiteral("-") + b;
            for (int i = start; i < end; ++i) bucket.items.push_back(folderItem(folders.at(i)));
            const QString bucketId = QStringLiteral("bucket:%1:%2").arg(kind).arg(n);
            s.nodes.insert(bucketId, bucket);
            SnapshotItem it;
            it.id = bucketId;
            it.title = bucket.title;
            it.browsable = true;
            it.count = end - start;
            node.items.push_back(it);
        }
    }
    s.nodes.insert(listId, node);
}

SnapshotItem tab(const QString &id, const QString &title, int count)
{
    SnapshotItem it;
    it.id = id;
    it.title = title;
    it.browsable = true;
    it.count = count;
    return it;
}

} // namespace

Snapshot buildSnapshot(const SnapshotInput &in)
{
    Snapshot s;
    s.generatedAt = in.generatedAt;
    const QSet<QString> dl(in.downloaded.begin(), in.downloaded.end());

    QVector<const BookSummary *> audio;
    for (const BookSummary &b : in.books)
        if (b.hasAudio) audio.push_back(&b);
    std::sort(audio.begin(), audio.end(), [](const BookSummary *a, const BookSummary *b) { return titleLess(*a, *b); });

    // Continue Listening: started, not finished, most recently listened first.
    QVector<const BookSummary *> cont;
    for (const BookSummary *b : audio)
        if (!b->isFinished && b->progress > 0) cont.push_back(b);
    std::stable_sort(cont.begin(), cont.end(), [&](const BookSummary *a, const BookSummary *b) {
        return in.lastListened.value(a->bookId) > in.lastListened.value(b->bookId);
    });
    // Recently Added: newest first.
    QVector<const BookSummary *> recent = audio;
    std::stable_sort(recent.begin(), recent.end(), [](const BookSummary *a, const BookSummary *b) { return a->addedAt > b->addedAt; });
    // Downloads: audiobooks that are on the device, by title.
    QVector<const BookSummary *> down;
    for (const BookSummary *b : audio)
        if (dl.contains(b->bookId)) down.push_back(b);
    QSet<QString> known;
    for (const BookSummary &b : in.books) known.insert(b.bookId);
    for (const BookSummary &b : in.downloadedExtra)
        if (b.hasAudio && dl.contains(b.bookId) && !known.contains(b.bookId)) { known.insert(b.bookId); down.push_back(&b); }
    std::sort(down.begin(), down.end(), [](const BookSummary *a, const BookSummary *b) { return titleLess(*a, *b); });

    // Series (volume order) and authors.
    QMap<QString, QVector<const BookSummary *>> bySeries, byAuthor;
    for (const BookSummary *b : audio) {
        for (const QString &n : seriesNames(b->series)) bySeries[n].push_back(b);
        for (const QString &n : authorNames(b->author)) byAuthor[n].push_back(b);
    }
    auto sortedFolders = [](const QMap<QString, QVector<const BookSummary *>> &m) {
        QVector<QPair<QString, int>> v;
        for (auto it = m.begin(); it != m.end(); ++it) v.push_back({it.key(), int(it.value().size())});
        std::sort(v.begin(), v.end(), [](const auto &a, const auto &b) {
            const QString x = foldText(a.first), y = foldText(b.first);
            return x != y ? x < y : a.first < b.first;
        });
        return v;
    };

    for (auto it = bySeries.begin(); it != bySeries.end(); ++it) {
        QVector<const BookSummary *> v = it.value();
        const QString name = it.key();
        std::stable_sort(v.begin(), v.end(), [&](const BookSummary *a, const BookSummary *b) {
            const double x = seriesSequence(a->series, name), y = seriesSequence(b->series, name);
            if (x != y) return x < y;
            return titleLess(*a, *b);
        });
        s.nodes.insert(QStringLiteral("series:") + enc(name), {name, booksOf(v, dl, kSnapshotLevelMax)});
    }
    for (auto it = byAuthor.begin(); it != byAuthor.end(); ++it)
        s.nodes.insert(QStringLiteral("author:") + enc(it.key()), {it.key(), booksOf(it.value(), dl, kSnapshotLevelMax)});

    addFolderList(s, QStringLiteral("list:series"), QStringLiteral("Series"), QStringLiteral("series"), sortedFolders(bySeries));
    addFolderList(s, QStringLiteral("list:authors"), QStringLiteral("Authors"), QStringLiteral("author"), sortedFolders(byAuthor));
    s.nodes.insert(QStringLiteral("tab:library"), {QStringLiteral("Library"),
        {tab(QStringLiteral("list:series"), QStringLiteral("Series"), int(bySeries.size())),
         tab(QStringLiteral("list:authors"), QStringLiteral("Authors"), int(byAuthor.size()))}});

    s.nodes.insert(QStringLiteral("tab:continue"), {QStringLiteral("Continue Listening"), booksOf(cont, dl, kSnapshotContinueMax)});
    s.nodes.insert(QStringLiteral("tab:recent"), {QStringLiteral("Recently Added"), booksOf(recent, dl, kSnapshotRecentMax)});
    s.nodes.insert(QStringLiteral("tab:downloads"), {QStringLiteral("Downloads"), booksOf(down, dl, kSnapshotDownloadsMax)});

    s.nodes.insert(QStringLiteral("root"), {QStringLiteral("Oriel"), {
        tab(QStringLiteral("tab:continue"), QStringLiteral("Continue Listening"), s.nodes["tab:continue"].items.size()),
        tab(QStringLiteral("tab:recent"), QStringLiteral("Recently Added"), s.nodes["tab:recent"].items.size()),
        tab(QStringLiteral("tab:library"), QStringLiteral("Library"), 2),
        tab(QStringLiteral("tab:downloads"), QStringLiteral("Downloads"), s.nodes["tab:downloads"].items.size())}});
    return s;
}

namespace {

QJsonObject itemToJson(const SnapshotItem &i, bool withPct)
{
    QJsonObject o;
    o["id"] = i.id;
    o["title"] = i.title;
    if (!i.subtitle.isEmpty()) o["sub"] = i.subtitle;
    o["browsable"] = i.browsable;
    if (i.browsable) o["count"] = i.count;
    else {
        o["dur"] = i.durationSec;
        o["state"] = i.state;
        o["dl"] = i.downloaded;
        if (withPct) o["pct"] = i.pct;
    }
    return o;
}

QByteArray render(const Snapshot &s, bool full)
{
    QJsonObject nodes;
    for (auto it = s.nodes.begin(); it != s.nodes.end(); ++it) {
        QJsonArray items;
        for (const SnapshotItem &i : it.value().items) items.append(itemToJson(i, full));
        nodes[it.key()] = QJsonObject{{"title", it.value().title}, {"items", items}};
    }
    QJsonObject root;
    root["version"] = kSnapshotVersion;
    if (full) root["generatedAt"] = double(s.generatedAt);
    root["nodes"] = nodes;
    return QJsonDocument(root).toJson(QJsonDocument::Compact);   // QJsonObject keys are sorted: stable output
}

} // namespace

QByteArray snapshotToJson(const Snapshot &s) { return render(s, true); }

QByteArray snapshotStructureKey(const Snapshot &s)
{
    return QCryptographicHash::hash(render(s, false), QCryptographicHash::Sha1).toHex();
}

bool snapshotFromJson(const QByteArray &json, Snapshot &out)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
    const QJsonObject root = doc.object();
    if (root["version"].toInt(-1) != kSnapshotVersion || !root["nodes"].isObject()) return false;
    Snapshot s;
    s.generatedAt = qint64(root["generatedAt"].toDouble());
    const QJsonObject nodes = root["nodes"].toObject();
    for (auto n = nodes.begin(); n != nodes.end(); ++n) {
        if (!n.value().isObject()) return false;
        SnapshotNode node;
        node.title = n.value().toObject()["title"].toString();
        for (const QJsonValue &v : n.value().toObject()["items"].toArray()) {
            const QJsonObject o = v.toObject();
            SnapshotItem i;
            i.id = o["id"].toString();
            if (i.id.isEmpty()) return false;
            i.title = o["title"].toString();
            i.subtitle = o["sub"].toString();
            i.browsable = o["browsable"].toBool();
            i.count = o["count"].toInt();
            i.durationSec = o["dur"].toInt();
            i.state = o["state"].toInt();
            i.downloaded = o["dl"].toBool();
            i.pct = o["pct"].toInt();
            node.items.push_back(i);
        }
        s.nodes.insert(n.key(), node);
    }
    if (!s.nodes.contains(QStringLiteral("root"))) return false;
    out = s;
    return true;
}

bool writeSnapshotFile(const QString &path, const QByteArray &json)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(json);
    return f.commit();
}

} // namespace abp
