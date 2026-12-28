// SPDX-License-Identifier: MIT
#include "position_converter.h"
#include "cfi.h"
#include <QCryptographicHash>
#include <QThreadPool>
#include <QTimer>

namespace abp {

PositionConverter::PositionConverter(QObject *parent, QNetworkAccessManager *nam) : QObject(parent)
{
    m_client = new BookBridgeClient(this, nam);
    connect(m_client, &BookBridgeClient::manifestReady, this, &PositionConverter::onManifest);
    connect(m_client, &BookBridgeClient::wordMapReady, this, &PositionConverter::onWordMap);
    connect(m_client, &BookBridgeClient::epubReady, this, &PositionConverter::onEpub);
    connect(m_client, &BookBridgeClient::wordMapPending, this, [this](const QString &id, int) { if (id == m_loading) finish(id, fail(QStringLiteral("not-ready"))); });
    connect(m_client, &BookBridgeClient::noEbook, this, [this](const QString &id) { if (id == m_loading) finish(id, fail(QStringLiteral("no-word-map"))); });
    connect(m_client, &BookBridgeClient::failed, this, [this](const QString &op, const QString &id, const QString &err, bool) {
        qInfo("continue: converter %s failed: %s", qPrintable(op), qPrintable(err));
        if (op == QLatin1String("manifest")) finish(m_loading, fail(QStringLiteral("error")));
        else if (id == m_loading) finish(id, fail(op == QLatin1String("epub") ? QStringLiteral("no-epub") : QStringLiteral("not-ready")));
    });
}

QVariantMap PositionConverter::fail(const QString &reason)
{
    return {{QStringLiteral("ok"), false}, {QStringLiteral("reason"), reason}};
}

void PositionConverter::useSession(const QString &absId, std::shared_ptr<WordMap> map, std::unique_ptr<EpubBook> book)
{
    auto s = std::make_unique<Session>();
    s->absId = absId;
    s->map = std::move(map);
    s->book = std::move(book);
    ++m_sessGen;
    s->align = std::make_unique<Alignment>(s->map, s->book.get(), [this](int spine) -> const ChapterDocument * { return docFor(spine); });
    m_sess = std::move(s);
}

const ChapterDocument *PositionConverter::docFor(int spine)
{
    if (!m_sess || !m_sess->book) return nullptr;
    for (const auto &d : m_sess->docs)
        if (d->spineIndex() == spine) return d.get();
    if (m_track) { m_missing = spine; return nullptr; }
    std::shared_ptr<ChapterDocument> d = ChapterDocument::build(*m_sess->book, spine, RenderOptions());
    m_sess->docs.prepend(d);
    while (m_sess->docs.size() > 4) m_sess->docs.removeLast();
    return d.get();
}

void PositionConverter::toText(const QString &token, const QString &absId, double sec)
{
    Request r;
    r.token = token; r.absId = absId; r.toText = true; r.sec = sec;
    enqueue(r);
}

void PositionConverter::toAudio(const QString &token, const QString &absId, const QString &cfi)
{
    Request r;
    r.token = token; r.absId = absId; r.toText = false; r.cfi = cfi;
    enqueue(r);
}

void PositionConverter::enqueue(const Request &r)
{
    if (hasSession(r.absId)) { runRequest(r); return; }
    if (!m_client->isConfigured()) { emit converted(r.token, fail(QStringLiteral("no-server"))); return; }
    m_queue.append(r);
    if (m_loading.isEmpty()) startLoad(r.absId);
}

void PositionConverter::startLoad(const QString &absId)
{
    m_loading = absId;
    m_loadingMap.reset();
    if (m_client->hasBook(absId)) m_client->fetchWordMap(absId);
    else m_client->fetchManifest();
}

void PositionConverter::onManifest()
{
    if (m_loading.isEmpty()) return;
    if (!m_client->hasBook(m_loading)) { finish(m_loading, fail(QStringLiteral("no-word-map"))); return; }
    m_client->fetchWordMap(m_loading);
}

void PositionConverter::onWordMap(const QString &absId, const QByteArray &json)
{
    if (absId != m_loading) return;
    auto map = std::make_shared<WordMap>(WordMap::parse(json));
    if (!map->isValid()) { finish(absId, fail(QStringLiteral("no-word-map"))); return; }
    m_loadingMap = map;
    m_client->fetchEpub(absId);
}

void PositionConverter::onEpub(const QString &absId, const QByteArray &epub)
{
    if (absId != m_loading || !m_loadingMap) return;
    QString err;
    auto book = EpubBook::open(epub, &err);
    if (!book) { finish(absId, fail(QStringLiteral("no-epub"))); return; }
    const QString want = m_loadingMap->epubSha256();
    const QString have = QString::fromLatin1(QCryptographicHash::hash(epub, QCryptographicHash::Sha256).toHex());
    if (!want.isEmpty() && want != have) { finish(absId, fail(QStringLiteral("differs"))); return; }   // a wrong conversion is worse than none
    useSession(absId, m_loadingMap, std::move(book));
    finish(absId, {});
}

// Answers every queued request of `absId`: with the failure, or by running them on the new session. Starts the next book's load.
void PositionConverter::finish(const QString &absIdIn, const QVariantMap &failure)
{
    const QString absId = absIdIn;     // (often m_loading itself)
    if (m_loading.isEmpty()) return;
    m_loading.clear();
    m_loadingMap.reset();
    QList<Request> mine, rest;
    for (const Request &r : std::as_const(m_queue)) (r.absId == absId ? mine : rest).append(r);
    m_queue = rest;
    for (const Request &r : std::as_const(mine)) {
        if (failure.isEmpty()) runRequest(r);
        else emit converted(r.token, failure);
    }
    if (!m_queue.isEmpty()) startLoad(m_queue.first().absId);
}

void PositionConverter::runRequest(const Request &r)
{
    if (m_async) { attempt(r); return; }
    const QVariantMap out = r.toText ? convertToText(r.absId, r.sec) : convertToAudio(r.absId, r.cfi);
    qInfo("continue: converted %s ok=%d reason=%s", r.toText ? "audio->text" : "text->audio", int(out.value(QStringLiteral("ok")).toBool()),
          qPrintable(out.value(QStringLiteral("reason")).toString()));
    emit converted(r.token, out);
}

// Tries the request; a chapter it lacks is built on a pool thread and the request is tried again (until nothing is missing).
void PositionConverter::attempt(const Request &r)
{
    if (!hasSession(r.absId)) { emit converted(r.token, fail(QStringLiteral("no-word-map"))); return; }
    m_track = true;
    m_missing = -1;
    const QVariantMap out = r.toText ? convertToText(r.absId, r.sec) : convertToAudio(r.absId, r.cfi);
    m_track = false;
    if (m_missing < 0) {
        qInfo("continue: converted %s ok=%d reason=%s", r.toText ? "audio->text" : "text->audio", int(out.value(QStringLiteral("ok")).toBool()),
              qPrintable(out.value(QStringLiteral("reason")).toString()));
        emit converted(r.token, out);
        return;
    }
    const int spine = m_missing;
    m_missing = -1;
    const quint64 gen = m_sessGen;
    std::shared_ptr<EpubBook> book = m_sess->book;
    QThread *gui = thread();
    m_tasks.begin();
    QThreadPool::globalInstance()->start([this, r, spine, gen, book, gui]() mutable {
        PoolTasks::Scope scope(m_tasks);
        std::shared_ptr<ChapterDocument> d = ChapterDocument::build(*book, spine, RenderOptions());
        d->moveToThread(gui);
        QMetaObject::invokeMethod(this, [this, r, gen, d = std::move(d), book = std::move(book)]() mutable {
            if (gen != m_sessGen || !hasSession(r.absId)) { emit converted(r.token, fail(QStringLiteral("error"))); return; }
            m_sess->docs.prepend(d);
            while (m_sess->docs.size() > 4) m_sess->docs.removeLast();
            attempt(r);
        }, Qt::QueuedConnection);
    });
}

QVariantMap PositionConverter::convertToText(const QString &absId, double sec)
{
    if (!hasSession(absId)) return fail(QStringLiteral("no-word-map"));
    const TextPosition p = m_sess->align->locateNear(sec);
    if (!p.valid()) return fail(QStringLiteral("gap"));
    const ChapterDocument *d = docFor(p.spineIndex);
    if (!d) return fail(QStringLiteral("error"));
    int off = p.offset;
    const QString &t = d->plainText();
    while (off < t.size() && (t[off].isSpace() || t[off] == QChar(0xFFFC))) ++off;     // the same place the reader saves as the page start
    if (off >= t.size()) off = p.offset;
    const QString path = d->pathAt(off);
    if (path.isEmpty()) return fail(QStringLiteral("gap"));
    return {{QStringLiteral("ok"), true}, {QStringLiteral("cfi"), cfi::make(p.spineIndex, path)}, {QStringLiteral("spine"), p.spineIndex},
            {QStringLiteral("offset"), off}, {QStringLiteral("chapter"), m_sess->book->chapterTitle(p.spineIndex)}};
}

QVariantMap PositionConverter::convertToAudio(const QString &absId, const QString &cfiStr)
{
    if (!hasSession(absId)) return fail(QStringLiteral("no-word-map"));
    const cfi::Parsed c = cfi::parse(cfiStr);
    if (!c.valid() || c.spineIndex >= m_sess->book->spine().size()) return fail(QStringLiteral("bad-cfi"));
    int off = 0;
    if (!c.path.isEmpty()) {
        const ChapterDocument *d = docFor(c.spineIndex);
        if (!d) return fail(QStringLiteral("error"));
        off = qMax(0, d->docOffsetNear(c.path));
    }
    const double sec = m_sess->align->secondsForNear(c.spineIndex, off);
    if (sec < 0) return fail(QStringLiteral("gap"));
    return {{QStringLiteral("ok"), true}, {QStringLiteral("sec"), sec}, {QStringLiteral("spine"), c.spineIndex}, {QStringLiteral("offset"), off},
            {QStringLiteral("chapter"), m_sess->book->chapterTitle(c.spineIndex)}};
}

} // namespace abp
