// SPDX-License-Identifier: MIT
#include "catalog_store.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace abp {

namespace {

QJsonObject bookToJson(const BookSummary &b)
{
    QJsonObject o;
    o["id"] = b.bookId;
    o["title"] = b.title;
    if (!b.author.isEmpty()) o["author"] = b.author;
    if (!b.narrator.isEmpty()) o["narrator"] = b.narrator;
    if (!b.series.isEmpty()) o["series"] = b.series;
    o["duration"] = b.durationSec;
    // A reference, not the url: the url carries the access token.
    o["cover"] = QStringLiteral("/api/items/%1/cover").arg(b.bookId);
    o["progress"] = b.progress;
    if (b.isFinished) o["finished"] = true;
    o["added"] = double(b.addedAt);
    o["audio"] = b.hasAudio;
    if (!b.ebookFormat.isEmpty()) o["ebookFormat"] = b.ebookFormat;
    if (b.ebookProgress > 0) o["ebookProgress"] = b.ebookProgress;
    if (b.lastUpdate > 0) o["lastUpdate"] = double(b.lastUpdate);
    if (!b.ebookLocation.isEmpty()) o["ebookLocation"] = b.ebookLocation;
    if (!b.ebookItemId.isEmpty()) o["ebookItem"] = b.ebookItemId;
    return o;
}

bool bookFromJson(const QJsonValue &v, BookSummary &b)
{
    if (!v.isObject()) return false;
    const QJsonObject o = v.toObject();
    b.bookId = o["id"].toString();
    if (b.bookId.isEmpty()) return false;
    b.title = o["title"].toString();
    b.author = o["author"].toString();
    b.narrator = o["narrator"].toString();
    b.series = o["series"].toString();
    b.durationSec = o["duration"].toDouble();
    b.coverUrl = QUrl(o["cover"].toString());
    b.progress = o["progress"].toDouble();
    b.isFinished = o["finished"].toBool();
    b.addedAt = qint64(o["added"].toDouble());
    b.hasAudio = o["audio"].toBool(true);
    b.ebookFormat = o["ebookFormat"].toString();
    b.ebookProgress = o["ebookProgress"].toDouble();
    b.lastUpdate = qint64(o["lastUpdate"].toDouble());
    b.ebookLocation = o["ebookLocation"].toString();
    b.ebookItemId = o["ebookItem"].toString();
    return true;
}

} // namespace

QByteArray catalogToJson(const CatalogState &s)
{
    QJsonObject root;
    root["version"] = kCatalogFileVersion;
    root["savedAt"] = double(s.savedAt);
    root["current"] = s.currentLibraryId;
    QJsonArray libs;
    for (const LibraryInfo &l : s.libraries)
        libs.append(QJsonObject{{"id", l.id}, {"name", l.name}, {"mediaType", l.mediaType}});
    root["libraries"] = libs;
    QJsonArray books;
    for (const BookSummary &b : s.books)
        books.append(bookToJson(b));
    root["books"] = books;
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

std::optional<CatalogState> catalogFromJson(const QByteArray &json)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const QJsonObject root = doc.object();
    if (root["version"].toInt(-1) != kCatalogFileVersion) return std::nullopt;
    if (!root["libraries"].isArray() || !root["books"].isArray()) return std::nullopt;
    CatalogState s;
    s.savedAt = qint64(root["savedAt"].toDouble());
    s.currentLibraryId = root["current"].toString();
    for (const QJsonValue &v : root["libraries"].toArray()) {
        if (!v.isObject()) return std::nullopt;
        const QJsonObject o = v.toObject();
        if (o["id"].toString().isEmpty()) return std::nullopt;
        s.libraries.push_back({o["id"].toString(), o["name"].toString(), o["mediaType"].toString()});
    }
    for (const QJsonValue &v : root["books"].toArray()) {
        BookSummary b;
        if (!bookFromJson(v, b)) return std::nullopt;
        s.books.push_back(b);
    }
    return s;
}

bool saveCatalogFile(const QString &path, const CatalogState &s)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(catalogToJson(s));
    return f.commit();
}

std::optional<CatalogState> loadCatalogFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    return catalogFromJson(f.readAll());
}

} // namespace abp
