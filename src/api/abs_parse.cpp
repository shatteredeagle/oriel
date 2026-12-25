// SPDX-License-Identifier: MIT
#include "abs_parse.h"
#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>

namespace abp::parse {

static QVector<AudioTrack> tracksFromArray(const QJsonArray &arr)
{
    QVector<AudioTrack> out;
    for (const auto &v : arr) {
        const QJsonObject o = v.toObject();
        AudioTrack t;
        t.index = o.value("index").toInt(out.size());
        t.startOffsetSec = o.value("startOffset").toDouble();
        t.durationSec = o.value("duration").toDouble();
        t.url = QUrl(o.value("contentUrl").toString());
        t.mime = o.value("mimeType").toString();
        out.push_back(t);
    }
    std::sort(out.begin(), out.end(), [](const AudioTrack &a, const AudioTrack &b) { return a.index < b.index; });
    return out;
}

BookSummary bookSummary(const QJsonObject &item)
{
    const QJsonObject media = item.value("media").toObject();
    const QJsonObject md = media.value("metadata").toObject();
    BookSummary b;
    b.bookId = item.value("id").toString();
    b.title = md.value("title").toString();
    b.author = md.value("authorName").toString();
    b.narrator = md.value("narratorName").toString();
    b.series = md.value("seriesName").toString();
    b.durationSec = media.value("duration").toDouble();
    b.addedAt = qint64(item.value("addedAt").toDouble());
    b.ebookFormat = media.value("ebookFormat").toString();
    if (b.ebookFormat.isEmpty() && media.contains("ebookFile"))
        b.ebookFormat = media.value("ebookFile").toObject().value("metadata").toObject().value("ext").toString().mid(1).toLower();
    // numAudioFiles/numTracks are only present in library listings; a bare item without them keeps the old default.
    if (media.contains("numAudioFiles") || media.contains("numTracks"))
        b.hasAudio = media.value("numAudioFiles").toInt() > 0 || media.value("numTracks").toInt() > 0 || b.durationSec > 0;
    return b;
}

QVector<LibraryInfo> libraries(const QJsonObject &root)
{
    QVector<LibraryInfo> out;
    for (const auto &v : root.value("libraries").toArray()) {
        const QJsonObject o = v.toObject();
        out.push_back({o.value("id").toString(), o.value("name").toString(), o.value("mediaType").toString()});
    }
    return out;
}

QHash<QString, BookProgress> mediaProgress(const QJsonArray &arr)
{
    QHash<QString, BookProgress> out;
    for (const auto &v : arr) {
        const QJsonObject o = v.toObject();
        if (!o.value("episodeId").isNull() && !o.value("episodeId").isUndefined())
            continue;
        BookProgress p;
        p.isFinished = o.value("isFinished").toBool();
        p.progress = p.isFinished ? 1.0 : std::clamp(o.value("progress").toDouble(), 0.0, 1.0);
        p.currentSec = o.value("currentTime").toDouble();
        p.id = o.value("id").toString();
        p.ebookProgress = std::clamp(o.value("ebookProgress").toDouble(), 0.0, 1.0);
        p.ebookLocation = o.value("ebookLocation").toString();
        p.lastUpdate = static_cast<qint64>(o.value("lastUpdate").toDouble());
        const QString id = o.value("libraryItemId").toString();
        if (!id.isEmpty())
            out.insert(id, p);
    }
    return out;
}

QVector<Chapter> chapters(const QJsonArray &arr)
{
    QVector<Chapter> out;
    for (const auto &v : arr) {
        const QJsonObject o = v.toObject();
        Chapter c;
        c.index = out.size();
        c.title = o.value("title").toString();
        c.startSec = o.value("start").toDouble();
        c.endSec = o.value("end").toDouble();
        out.push_back(c);
    }
    return out;
}

Bookmark bookmark(const QJsonObject &o)
{
    Bookmark b;
    b.bookId = o.value("libraryItemId").toString();
    b.title = o.value("title").toString();
    b.timeSec = o.value("time").toDouble();
    b.createdAt = qint64(o.value("createdAt").toDouble());
    return b;
}

QVector<Bookmark> bookmarks(const QJsonArray &arr)
{
    QVector<Bookmark> out;
    for (const auto &v : arr)
        out.push_back(bookmark(v.toObject()));
    std::sort(out.begin(), out.end(), [](const Bookmark &a, const Bookmark &b) { return a.timeSec < b.timeSec; });
    return out;
}

QString plainDescription(const QString &in)
{
    static const QRegularExpression tag(QStringLiteral("<[A-Za-z/!][^>]*>"));
    if (!in.contains(tag)) return in.trimmed();
    QString s = in;
    static const QRegularExpression breaks(QStringLiteral("<\\s*(br|/p|/div|/h[1-6]|/li|/ul|/ol|/blockquote)\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression li(QStringLiteral("<\\s*li\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
    s.replace(li, QStringLiteral("\u2022 "));
    s.replace(breaks, QStringLiteral("\n"));
    s.remove(tag);
    s.replace(QStringLiteral("&nbsp;"), QStringLiteral(" ")).replace(QStringLiteral("&lt;"), QStringLiteral("<")).replace(QStringLiteral("&gt;"), QStringLiteral(">"))
     .replace(QStringLiteral("&quot;"), QStringLiteral("\"")).replace(QStringLiteral("&#39;"), QStringLiteral("'")).replace(QStringLiteral("&apos;"), QStringLiteral("'"))
     .replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    s.replace(QRegularExpression(QStringLiteral("[ \\t]+\n")), QStringLiteral("\n"));
    s.replace(QRegularExpression(QStringLiteral("\n{3,}")), QStringLiteral("\n\n"));
    return s.trimmed();
}

BookDetail itemDetail(const QJsonObject &item)
{
    BookDetail d;
    d.summary = bookSummary(item);
    const QJsonObject media = item.value("media").toObject();
    const QJsonObject md = media.value("metadata").toObject();
    d.description = plainDescription(md.contains("descriptionPlain") && !md.value("descriptionPlain").toString().isEmpty()
                                         ? md.value("descriptionPlain").toString() : md.value("description").toString());
    d.chapters = chapters(media.value("chapters").toArray());
    if (media.contains("tracks")) {
        d.tracks = tracksFromArray(media.value("tracks").toArray());
    } else {
        // Older servers: build tracks from audioFiles; the file endpoint is /api/items/{id}/file/{ino}.
        QVector<QJsonObject> files;
        for (const auto &v : media.value("audioFiles").toArray())
            if (!v.toObject().value("exclude").toBool())
                files.push_back(v.toObject());
        std::sort(files.begin(), files.end(), [](const QJsonObject &a, const QJsonObject &b) {
            return a.value("index").toInt() < b.value("index").toInt();
        });
        double offset = 0;
        for (const auto &f : files) {
            AudioTrack t;
            t.index = d.tracks.size();
            t.startOffsetSec = offset;
            t.durationSec = f.value("duration").toDouble();
            t.mime = f.value("mimeType").toString();
            t.url = QUrl(QStringLiteral("/api/items/%1/file/%2").arg(d.summary.bookId, f.value("ino").toString()));
            offset += t.durationSec;
            d.tracks.push_back(t);
        }
    }
    return d;
}

PlaybackSession playbackSession(const QJsonObject &s)
{
    PlaybackSession p;
    p.sessionId = s.value("id").toString();
    p.bookId = s.value("libraryItemId").toString();
    p.title = s.value("displayTitle").toString();
    p.author = s.value("displayAuthor").toString();
    p.narrator = s.value("mediaMetadata").toObject().value("narratorName").toString();
    p.durationSec = s.value("duration").toDouble();
    p.startSec = s.value("currentTime").toDouble();
    p.tracks = tracksFromArray(s.value("audioTracks").toArray());
    p.chapters = chapters(s.value("chapters").toArray());
    return p;
}

} // namespace abp::parse
