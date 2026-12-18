// SPDX-License-Identifier: MIT
#include "annotation_store.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

namespace abp {

AnnotationStore::AnnotationStore(const QString &path) : m_path(path.isEmpty() ? defaultPath() : path) { load(); }

QString AnnotationStore::defaultPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("reader/annotations.json"));
}

QString AnnotationStore::newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces).left(12); }

QString AnnotationStore::addBookmark(const QString &book, EbookBookmark b)
{
    if (b.id.isEmpty()) b.id = newId();
    if (!b.created) b.created = QDateTime::currentMSecsSinceEpoch();
    m_books[book].bookmarks << b;
    save();
    return b.id;
}

bool AnnotationStore::removeBookmark(const QString &book, const QString &id)
{
    auto it = m_books.find(book);
    if (it == m_books.end()) return false;
    for (int i = 0; i < it->bookmarks.size(); ++i)
        if (it->bookmarks[i].id == id) { it->bookmarks.removeAt(i); save(); return true; }
    return false;
}

QString AnnotationStore::addHighlight(const QString &book, EbookHighlight h)
{
    if (h.id.isEmpty()) h.id = newId();
    if (!h.created) h.created = QDateTime::currentMSecsSinceEpoch();
    m_books[book].highlights << h;
    save();
    return h.id;
}

bool AnnotationStore::removeHighlight(const QString &book, const QString &id)
{
    auto it = m_books.find(book);
    if (it == m_books.end()) return false;
    for (int i = 0; i < it->highlights.size(); ++i)
        if (it->highlights[i].id == id) { it->highlights.removeAt(i); save(); return true; }
    return false;
}

bool AnnotationStore::setNote(const QString &book, const QString &id, const QString &note)
{
    auto it = m_books.find(book);
    if (it == m_books.end()) return false;
    for (EbookHighlight &h : it->highlights)
        if (h.id == id) { h.note = note; save(); return true; }
    return false;
}

bool AnnotationStore::save() const
{
    QJsonObject books;
    for (auto it = m_books.constBegin(); it != m_books.constEnd(); ++it) {
        if (it->bookmarks.isEmpty() && it->highlights.isEmpty()) continue;
        QJsonArray bm, hl;
        for (const EbookBookmark &b : it->bookmarks)
            bm << QJsonObject{{"id", b.id}, {"cfi", b.cfi}, {"spine", b.spine}, {"off", b.off}, {"chapter", b.chapter}, {"snippet", b.snippet}, {"created", double(b.created)}};
        for (const EbookHighlight &h : it->highlights)
            hl << QJsonObject{{"id", h.id}, {"cfi", h.cfi}, {"endCfi", h.endCfi}, {"spine", h.spine}, {"off", h.off}, {"end", h.end}, {"chapter", h.chapter},
                              {"text", h.text}, {"note", h.note}, {"created", double(h.created)}};
        books.insert(it.key(), QJsonObject{{"bookmarks", bm}, {"highlights", hl}});
    }
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(QJsonObject{{"version", 1}, {"books", books}}).toJson(QJsonDocument::Compact));
    return f.commit();
}

bool AnnotationStore::load()
{
    m_books.clear();
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
    if (!d.isObject()) return false;
    const QJsonObject books = d.object().value(QStringLiteral("books")).toObject();
    for (auto it = books.constBegin(); it != books.constEnd(); ++it) {
        const QJsonObject o = it->toObject();
        Book b;
        for (const QJsonValue &v : o.value(QStringLiteral("bookmarks")).toArray()) {
            const QJsonObject j = v.toObject();
            EbookBookmark m;
            m.id = j.value("id").toString(); m.cfi = j.value("cfi").toString(); m.spine = j.value("spine").toInt(); m.off = j.value("off").toInt();
            m.chapter = j.value("chapter").toString(); m.snippet = j.value("snippet").toString(); m.created = qint64(j.value("created").toDouble());
            if (!m.id.isEmpty()) b.bookmarks << m;
        }
        for (const QJsonValue &v : o.value(QStringLiteral("highlights")).toArray()) {
            const QJsonObject j = v.toObject();
            EbookHighlight h;
            h.id = j.value("id").toString(); h.cfi = j.value("cfi").toString(); h.endCfi = j.value("endCfi").toString(); h.spine = j.value("spine").toInt();
            h.off = j.value("off").toInt(); h.end = j.value("end").toInt(); h.chapter = j.value("chapter").toString(); h.text = j.value("text").toString();
            h.note = j.value("note").toString(); h.created = qint64(j.value("created").toDouble());
            if (!h.id.isEmpty()) b.highlights << h;
        }
        m_books.insert(it.key(), b);
    }
    return true;
}

} // namespace abp
