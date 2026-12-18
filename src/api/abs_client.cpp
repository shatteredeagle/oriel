// SPDX-License-Identifier: MIT
#include "abs_client.h"
#include "safe_redirect.h"
#include <QEventLoop>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <algorithm>
#include <cmath>

namespace abp {

AbsClient::AbsClient(QObject *parent, QNetworkAccessManager *nam)
    : IPlaybackBackend(parent), m_nam(nam ? nam : new QNetworkAccessManager(this))
{
    qRegisterMetaType<abp::PlaybackSession>();
    qRegisterMetaType<abp::LibraryInfo>();
    qRegisterMetaType<abp::BookDetail>();
    qRegisterMetaType<abp::Bookmark>();
    qRegisterMetaType<QVector<abp::Bookmark>>();
}

void AbsClient::setServerUrl(const QUrl &url)
{
    QString s = url.toString().trimmed();
    if (!s.contains(QStringLiteral("://")))
        s.prepend(QStringLiteral("https://"));
    QUrl u(s);
    QString path = u.path();
    while (path.endsWith('/'))
        path.chop(1);
    u.setPath(path);
    u.setUserInfo(QString());   // never keep (or log, or send) credentials typed into the address
    u.setQuery(QString());
    u.setFragment(QString());
    m_base = u;
}

QUrl AbsClient::endpoint(const QString &path) const
{
    const int q = path.indexOf('?');
    QUrl u = m_base;
    u.setPath(m_base.path() + path.left(q < 0 ? path.size() : q));
    if (q >= 0)
        u.setQuery(path.mid(q + 1));
    return u;
}

QUrl AbsClient::coverUrl(const QString &bookId, int width) const
{
    QUrl u = endpoint(QStringLiteral("/api/items/%1/cover").arg(bookId));
    QUrlQuery q;
    if (width > 0)
        q.addQueryItem("width", QString::number(width));
    if (!m_token.isEmpty())
        q.addQueryItem("token", m_token);
    u.setQuery(q);
    return u;
}

QUrl AbsClient::resolveMediaUrl(const QUrl &relative) const
{
    QString relPath = relative.path(QUrl::FullyEncoded);
    const QString basePath = m_base.path();
    // A server mounted under a sub-path may already include it in the URL it hands out.
    if (relative.isRelative() && !basePath.isEmpty() && (relPath == basePath || relPath.startsWith(basePath + QLatin1Char('/'))))
        relPath = relPath.mid(basePath.size());
    QUrl u = relative.isRelative() ? endpoint(relPath) : relative;
    // keep the original query (if any); add the token only for our own server
    QUrlQuery q(relative.query());
    const bool ours = u.host().compare(m_base.host(), Qt::CaseInsensitive) == 0 && u.port(-1) == m_base.port(-1);
    if (!m_token.isEmpty() && ours && !q.hasQueryItem("token"))
        q.addQueryItem("token", m_token);
    u.setQuery(q);
    return u;
}

QString AbsClient::scrub(QString text) const
{
    if (!m_token.isEmpty())
        text.replace(m_token, QStringLiteral("***"));
    return text;
}

void AbsClient::send(const QByteArray &verb, const QString &path, const QJsonObject *body, Callback cb, bool auth, bool json, int timeoutMs)
{
    QNetworkRequest req(endpoint(path));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("oriel"));
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(timeoutMs > 0 ? timeoutMs : m_timeoutMs);
    prepareRedirects(req);
    if (auth && !m_token.isEmpty())
        req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    QByteArray payload;
    if (body) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        payload = QJsonDocument(*body).toJson(QJsonDocument::Compact);
    }
    QNetworkReply *reply = verb == "POST"  ? m_nam->post(req, payload)
                         : verb == "GET"   ? m_nam->get(req)
                                           : m_nam->sendCustomRequest(req, verb, payload);
    guardRedirects(reply);
    ++m_inflight;
    connect(reply, &QNetworkReply::finished, this, [this, reply, cb, json]() {
        --m_inflight;
        reply->deleteLater();
        Result r;
        r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        if (reply->error() == QNetworkReply::NoError && !json) {
            r.raw = data;
            r.mime = reply->header(QNetworkRequest::ContentTypeHeader).toString().section(';', 0, 0);
        } else if (reply->error() == QNetworkReply::NoError) {
            QJsonParseError pe;
            r.doc = QJsonDocument::fromJson(data, &pe);
            // ABS answers some POSTs (sync/close) with plain "OK"; only complain if JSON was required
            if (pe.error != QJsonParseError::NoError && !data.isEmpty() && data.trimmed() != "OK")
                r.error = QStringLiteral("Unexpected response from server");
        } else {
            r.authFailed = r.status == 401 || r.status == 403;
            QString text = QString::fromUtf8(data.left(200)).trimmed();
            if (text.startsWith('<') || text.startsWith('{'))
                text.clear();   // html error pages / json blobs are not user-facing
            if (text.isEmpty())
                text = r.status ? QStringLiteral("Server returned HTTP %1").arg(r.status)
                                : reply->error() == QNetworkReply::OperationCanceledError
                                      ? QStringLiteral("Request timed out")
                                : reply->error() == QNetworkReply::SslHandshakeFailedError
                                      ? QStringLiteral("The server's certificate is not trusted (self-signed or expired?)")
                                      : QStringLiteral("Cannot reach server");
            r.error = scrub(text);
        }
        cb(r);
    });
}

void AbsClient::flushPending(int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    QEventLoop loop;
    while (m_inflight > 0 && t.elapsed() < timeoutMs)
        loop.processEvents(QEventLoop::AllEvents, 50);
}

void AbsClient::failOp(const QString &op, const Result &r)
{
    emit requestFailed(op, r.error, r.authFailed);
}

void AbsClient::login(const QString &username, const QString &password)
{
    QJsonObject body{{"username", username}, {"password", password}};
    send("POST", "/login", &body, [this, username](const Result &r) {
        if (!r.error.isEmpty()) {
            emit loginFailed(r.authFailed ? QStringLiteral("Wrong username or password") : r.error);
            return;
        }
        const QJsonObject user = r.doc.object().value("user").toObject();
        const QString token = user.value("token").toString();
        if (token.isEmpty()) {
            emit loginFailed(QStringLiteral("Server did not return a token"));
            return;
        }
        m_token = token;
        m_progress = parse::mediaProgress(user.value("mediaProgress").toArray());
        setBookmarks(parse::bookmarks(user.value("bookmarks").toArray()));
        emit loginSucceeded(token, user.value("username").toString(username));
    }, false);
}

void AbsClient::ping()
{
    send("GET", "/ping", nullptr, [this](const Result &r) {
        const bool ok = r.error.isEmpty() && r.doc.object().value("success").toBool();
        emit pingFinished(ok, ok ? QString() : (r.error.isEmpty() ? QStringLiteral("Not an Audiobookshelf server") : r.error));
    }, false);
}

void AbsClient::fetchLibraries()
{
    send("GET", "/api/libraries", nullptr, [this](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("libraries", r);
        emit librariesReady(parse::libraries(r.doc.object()));
    });
}

void AbsClient::fetchMe()
{
    send("GET", "/api/me", nullptr, [this](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("me", r);
        m_progress = parse::mediaProgress(r.doc.object().value("mediaProgress").toArray());
        setBookmarks(parse::bookmarks(r.doc.object().value("bookmarks").toArray()));
        emit progressReady(m_progress);
    });
}

void AbsClient::fetchItems(const QString &libraryId)
{
    send("GET", "/api/me", nullptr, [this, libraryId](const Result &me) {
        if (!me.error.isEmpty())
            return failOp("items", me);
        m_progress = parse::mediaProgress(me.doc.object().value("mediaProgress").toArray());
        setBookmarks(parse::bookmarks(me.doc.object().value("bookmarks").toArray()));
        emit progressReady(m_progress);
        const QString path = QStringLiteral("/api/libraries/%1/items?limit=0&minified=0&sort=media.metadata.title").arg(libraryId);
        send("GET", path, nullptr, [this, libraryId](const Result &r) {
            if (!r.error.isEmpty())
                return failOp("items", r);
            QVector<BookSummary> out;
            for (const auto &v : r.doc.object().value("results").toArray()) {
                const QJsonObject item = v.toObject();
                if (item.value("mediaType").toString() != "book")
                    continue;
                BookSummary b = parse::bookSummary(item);
                b.coverUrl = coverUrl(b.bookId);
                const auto it = m_progress.constFind(b.bookId);
                if (it != m_progress.constEnd()) {
                    b.ebookProgress = it->ebookProgress;
                    b.ebookLocation = it->ebookLocation;
                    b.progress = b.hasAudio ? it->progress : it->ebookProgress;   // ebook-only items track only reading progress
                    b.isFinished = it->isFinished;
                }
                out.push_back(b);
            }
            emit itemsReady(libraryId, out);
        });
    });
}

void AbsClient::setBookmarks(const QVector<Bookmark> &all)
{
    m_bookmarks.clear();
    for (const Bookmark &b : all)
        m_bookmarks[b.bookId].push_back(b);
}

void AbsClient::fetchBookmarks(const QString &bookId)
{
    send("GET", "/api/me", nullptr, [this, bookId](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("bookmarks", r);
        m_progress = parse::mediaProgress(r.doc.object().value("mediaProgress").toArray());
        setBookmarks(parse::bookmarks(r.doc.object().value("bookmarks").toArray()));
        emit bookmarksReady(bookId, m_bookmarks.value(bookId));
    });
}

// Whole seconds: the server compares the time for equality when it patches or deletes.
static qint64 bookmarkKey(double timeSec) { return qint64(std::floor(std::max(0.0, timeSec))); }

void AbsClient::bookmarkWrite(const QByteArray &verb, const QString &bookId, double key, const QString &title)
{
    QJsonObject body{{"time", key}, {"title", title}};
    const bool del = verb == "DELETE";
    const QString suffix = del ? QStringLiteral("/%1").arg(qint64(key)) : QString();
    send(verb, QStringLiteral("/api/me/item/%1/bookmark%2").arg(bookId, suffix), del ? nullptr : &body,
         [this, del, bookId, key](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("bookmarks", r);
        QVector<Bookmark> &list = m_bookmarks[bookId];
        list.erase(std::remove_if(list.begin(), list.end(), [&](const Bookmark &b) { return b.timeSec == key; }), list.end());
        if (!del) {
            Bookmark nb = parse::bookmark(r.doc.object());
            nb.bookId = bookId;
            nb.timeSec = key;
            list.push_back(nb);
            std::sort(list.begin(), list.end(), [](const Bookmark &x, const Bookmark &y) { return x.timeSec < y.timeSec; });
        }
        emit bookmarksReady(bookId, list);
    });
}

void AbsClient::createBookmark(const QString &bookId, double timeSec, const QString &title)
{
    bookmarkWrite("POST", bookId, double(bookmarkKey(timeSec)), title);
}

void AbsClient::renameBookmark(const QString &bookId, double timeSec, const QString &title)
{
    bookmarkWrite("PATCH", bookId, double(bookmarkKey(timeSec)), title);
}

void AbsClient::deleteBookmark(const QString &bookId, double timeSec)
{
    bookmarkWrite("DELETE", bookId, double(bookmarkKey(timeSec)), {});
}

void AbsClient::resetProgress(const QString &bookId)
{
    const auto it = m_progress.constFind(bookId);
    if (it == m_progress.constEnd() || it->id.isEmpty())
        return emit requestFailed("progress", QStringLiteral("No saved progress for this book"), false);
    send("DELETE", QStringLiteral("/api/me/progress/%1").arg(it->id), nullptr, [this, bookId](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("progress", r);
        m_progress.remove(bookId);
        emit progressReady(m_progress);
        emit progressReset(bookId);
    });
}

void AbsClient::readProgress(BookProgress &bp, const QJsonObject &o)
{
    bp.ebookLocation = o.value("ebookLocation").toString();
    bp.ebookProgress = std::clamp(o.value("ebookProgress").toDouble(), 0.0, 1.0);
    bp.isFinished = o.value("isFinished").toBool();
    bp.id = o.value("id").toString();
    bp.lastUpdate = static_cast<qint64>(o.value("lastUpdate").toDouble());
}

void AbsClient::fetchEbook(const QString &bookId)
{
    // The saved position first, so another device's progress wins over what was cached at login. 404 = never opened: fine.
    send("GET", QStringLiteral("/api/me/progress/%1").arg(bookId), nullptr, [this, bookId](const Result &p) {
        if (p.error.isEmpty())
            readProgress(m_progress[bookId], p.doc.object());
        send("GET", QStringLiteral("/api/items/%1/ebook").arg(bookId), nullptr, [this, bookId](const Result &r) {
            if (!r.error.isEmpty())
                return failOp("ebook", r);
            emit ebookReady(bookId, r.raw);
        }, true, false);
    });
}

void AbsClient::fetchEbookPosition(const QString &bookId, int timeoutMs)
{
    send("GET", QStringLiteral("/api/me/progress/%1").arg(bookId), nullptr, [this, bookId](const Result &p) {
        if (p.error.isEmpty())
            readProgress(m_progress[bookId], p.doc.object());
        emit ebookPositionFetched(bookId, p.error.isEmpty() || p.status == 404);   // 404: never opened, the server answered
    }, true, true, timeoutMs);
}

void AbsClient::patchEbookProgress(const QString &bookId, const QString &location, double fraction, int finished)
{
    QJsonObject body{{"ebookLocation", location}, {"ebookProgress", fraction}};
    if (finished >= 0)
        body.insert("isFinished", finished > 0);
    send("PATCH", QStringLiteral("/api/me/progress/%1").arg(bookId), &body, [this, bookId, location](const Result &r) {
        if (!r.error.isEmpty()) {
            emit ebookProgressFailed(bookId, location);
            return failOp("progress", r);
        }
        emit ebookProgressSaved(bookId);
        emit ebookProgressDelivered(bookId, location);
    });
}

void AbsClient::saveEbookProgress(const QString &bookId, const QString &location, double fraction, int finished)
{
    fraction = std::clamp(fraction, 0.0, 1.0);
    BookProgress &p = m_progress[bookId];          // keep the cache current so a re-open starts where we left off
    p.ebookLocation = location;
    p.ebookProgress = fraction;
    if (finished >= 0)
        p.isFinished = finished > 0;
    patchEbookProgress(bookId, location, fraction, finished);
}

void AbsClient::syncEbookProgress(const QString &bookId, const QString &location, double fraction, int finished, qint64 localTimeMs)
{
    fraction = std::clamp(fraction, 0.0, 1.0);
    send("GET", QStringLiteral("/api/me/progress/%1").arg(bookId), nullptr, [=](const Result &p) {
        if (!p.error.isEmpty() && p.status != 404) {
            emit ebookProgressFailed(bookId, location);
            return;
        }
        if (p.error.isEmpty()) {
            BookProgress remote;
            readProgress(remote, p.doc.object());
            if (remote.lastUpdate > localTimeMs && remote.ebookLocation != location) {   // read on elsewhere since: that wins
                BookProgress &bp = m_progress[bookId];
                bp.ebookLocation = remote.ebookLocation;
                bp.ebookProgress = remote.ebookProgress;
                bp.lastUpdate = remote.lastUpdate;
                emit ebookPositionSuperseded(bookId);
                return;
            }
        }
        BookProgress &bp = m_progress[bookId];
        bp.ebookLocation = location;
        bp.ebookProgress = fraction;
        if (finished >= 0)
            bp.isFinished = finished > 0;
        patchEbookProgress(bookId, location, fraction, finished);
    });
}

void AbsClient::fetchCover(const QString &bookId, int width)
{
    QString path = QStringLiteral("/api/items/%1/cover").arg(bookId);
    if (width > 0)
        path += QStringLiteral("?width=%1").arg(width);
    send("GET", path, nullptr, [this, bookId, width](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("cover", r);
        emit coverFetched(bookId, width, r.raw, r.mime);
    }, true, false);
}

void AbsClient::fetchItemDetail(const QString &bookId)
{
    send("GET", QStringLiteral("/api/items/%1?expanded=1").arg(bookId), nullptr, [this](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("item", r);
        BookDetail d = parse::itemDetail(r.doc.object());
        d.summary.coverUrl = coverUrl(d.summary.bookId);
        for (auto &t : d.tracks)
            t.url = resolveMediaUrl(t.url);
        if (const auto it = m_progress.constFind(d.summary.bookId); it != m_progress.constEnd()) {
            d.summary.progress = it->progress;
            d.summary.isFinished = it->isFinished;
        }
        emit itemDetailReady(d);
    });
}

void AbsClient::startSession(const QString &bookId)
{
    QJsonObject device{{"deviceId", QStringLiteral("oriel")}, {"clientName", QStringLiteral("oriel")},
                       {"clientVersion", QStringLiteral("0.1")}};
    QJsonObject body{{"deviceInfo", device},
                     {"forceDirectPlay", true},
                     {"forceTranscode", false},
                     {"mediaPlayer", QStringLiteral("oriel")},
                     {"supportedMimeTypes",
                      QJsonArray{"audio/flac", "audio/mpeg", "audio/mp4", "audio/m4b", "audio/x-m4b", "audio/ogg",
                                 "audio/opus", "audio/aac", "audio/x-aac", "audio/wav", "audio/x-ms-wma", "audio/webm"}}};
    send("POST", QStringLiteral("/api/items/%1/play").arg(bookId), &body, [this, bookId](const Result &r) {
        if (!r.error.isEmpty())
            return emit sessionFailed(bookId, r.error);
        PlaybackSession s = parse::playbackSession(r.doc.object());
        if (s.sessionId.isEmpty() || s.tracks.isEmpty())
            return emit sessionFailed(bookId, QStringLiteral("Server returned no playable audio"));
        if (s.bookId.isEmpty())
            s.bookId = bookId;
        s.coverUrl = coverUrl(s.bookId);
        for (auto &t : s.tracks)
            t.url = resolveMediaUrl(t.url);
        m_sessionDuration.insert(s.sessionId, s.durationSec);
        emit sessionStarted(s);
    });
}

QJsonObject AbsClient::syncBody(double currentSec, double listenedSec, double durationSec)
{
    QJsonObject o{{"currentTime", std::max(0.0, currentSec)}, {"timeListened", std::max(0.0, listenedSec)}};
    if (durationSec > 0)
        o.insert("duration", durationSec);
    return o;
}

void AbsClient::syncSession(const QString &sessionId, double currentSec, double listenedSec)
{
    // Listened time that a failed sync could not deliver is carried into the next one.
    listenedSec += m_unsentListened.take(sessionId);
    QJsonObject body = syncBody(currentSec, listenedSec, m_sessionDuration.value(sessionId));
    send("POST", QStringLiteral("/api/session/%1/sync").arg(sessionId), &body, [this, sessionId, listenedSec](const Result &r) {
        if (!r.error.isEmpty()) {
            m_unsentListened[sessionId] += listenedSec;
            return failOp("sync", r);
        }
        emit sessionSynced(sessionId);
    });
}

void AbsClient::closeSession(const QString &sessionId, double currentSec, double listenedSec)
{
    listenedSec += m_unsentListened.take(sessionId);
    QJsonObject body = syncBody(currentSec, listenedSec, m_sessionDuration.take(sessionId));
    send("POST", QStringLiteral("/api/session/%1/close").arg(sessionId), &body, [this, sessionId](const Result &r) {
        if (!r.error.isEmpty())
            return failOp("close", r);
        emit sessionClosed(sessionId);
    });
}

} // namespace abp
