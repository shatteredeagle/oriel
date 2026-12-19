// SPDX-License-Identifier: MIT
#include "bookbridge_client.h"
#include "api/request_gate.h"
#include "api/safe_redirect.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTimer>

namespace abp {

BookBridgeClient::BookBridgeClient(QObject *parent, QNetworkAccessManager *nam)
    : QObject(parent), m_nam(nam ? nam : makeNam(this)) {}

QString BookBridgeClient::md5Hex(const QString &password)
{
    return QString::fromLatin1(QCryptographicHash::hash(password.toUtf8(), QCryptographicHash::Md5).toHex());
}

void BookBridgeClient::configure(const QUrl &baseUrl, const QString &user, const QString &password)
{
    QString s = baseUrl.toString().trimmed();
    if (!s.isEmpty() && !s.contains(QStringLiteral("://"))) s.prepend(QStringLiteral("http://"));
    QUrl u(s);
    QString path = u.path();
    while (path.endsWith(QLatin1Char('/'))) path.chop(1);
    u.setPath(path);
    u.setUserInfo(QString());
    u.setQuery(QString());
    u.setFragment(QString());
    m_base = u;
    RequestGate::instance().setExtraHost(u.host());   // the Cloudflare Access token goes here too (same Access policy)
    m_user = user;
    m_key = password.isEmpty() ? QString() : md5Hex(password);
    m_books.clear();
}

QUrl BookBridgeClient::endpoint(const QString &path) const
{
    QUrl u = m_base;
    u.setPath(m_base.path() + path);
    return u;
}

QNetworkReply *BookBridgeClient::get(const QUrl &url, const QByteArray &etag)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("oriel"));
    req.setRawHeader("x-auth-user", m_user.toUtf8());
    req.setRawHeader("x-auth-key", m_key.toUtf8());
    if (!etag.isEmpty()) req.setRawHeader("If-None-Match", etag);
    req.setTransferTimeout(60000);
    prepareRedirects(req);
    QNetworkReply *r = m_nam->get(req);
    guardRedirects(r);
    return r;
}

// 401/403 from the ebook server itself (a wrong password), not from the gateway in front of it.
static bool authRefused(QNetworkReply *r, int status)
{
    return (status == 401 || status == 403) && !RequestGate::instance().inspect(r);
}

QString BookBridgeClient::errorText(QNetworkReply *r) const
{
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (RequestGate::instance().inspect(r)) return QString::fromLatin1(RequestGate::kBlockedMessage);
    if (status) return QStringLiteral("Server returned HTTP %1").arg(status);
    return r->error() == QNetworkReply::OperationCanceledError ? QStringLiteral("Request timed out") : QStringLiteral("Cannot reach the ebook sync server");
}

void BookBridgeClient::fetchManifest()
{
    if (!isConfigured()) { emit failed(QStringLiteral("manifest"), {}, QStringLiteral("Ebook sync server is not configured"), false); return; }
    QNetworkReply *r = get(endpoint(QStringLiteral("/device-sync/manifest")));
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (r->error() != QNetworkReply::NoError) {
            emit failed(QStringLiteral("manifest"), {}, errorText(r), authRefused(r, status));
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(r->readAll());
        if (!doc.isObject()) { emit failed(QStringLiteral("manifest"), {}, QStringLiteral("Unexpected response from the ebook sync server"), false); return; }
        m_books.clear();
        for (const QJsonValue &v : doc.object().value(QStringLiteral("books")).toArray()) {
            const QJsonObject o = v.toObject();
            BookBridgeBook b;
            b.absId = o.value(QStringLiteral("abs_id")).toString();
            b.title = o.value(QStringLiteral("title")).toString();
            b.filename = o.value(QStringLiteral("filename")).toString();
            b.contentHash = o.value(QStringLiteral("content_hash")).toString();
            b.downloadPath = o.value(QStringLiteral("download_path")).toString();
            b.size = qint64(o.value(QStringLiteral("size")).toDouble());
            if (!b.absId.isEmpty()) m_books.insert(b.absId, b);
        }
        emit manifestReady();
    });
}

static QString safeName(const QString &s)
{
    QString o;
    for (QChar c : s) o += (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') || c == QLatin1Char('.')) ? c : QLatin1Char('_');
    return o.left(80);
}

void BookBridgeClient::fetchEpub(const QString &absId)
{
    const BookBridgeBook b = m_books.value(absId);
    if (b.absId.isEmpty() || b.downloadPath.isEmpty()) { emit noEbook(absId); return; }
    const QString file = m_cacheDir.isEmpty() ? QString() : QDir(m_cacheDir).filePath(QStringLiteral("epub-%1-%2.epub").arg(safeName(absId), safeName(b.contentHash)));
    if (!file.isEmpty()) {
        QFile f(file);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray data = f.readAll();
            if (b.size <= 0 || data.size() == b.size) { emit epubReady(absId, data); return; }
        }
    }
    QUrl u = m_base;
    u.setPath(b.downloadPath);
    QNetworkReply *r = get(u);
    connect(r, &QNetworkReply::finished, this, [this, r, absId, file] {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (r->error() != QNetworkReply::NoError) { emit failed(QStringLiteral("epub"), absId, errorText(r), authRefused(r, status)); return; }
        const QByteArray data = r->readAll();
        if (!file.isEmpty()) {
            QDir().mkpath(m_cacheDir);
            QSaveFile f(file);
            if (f.open(QIODevice::WriteOnly)) { f.write(data); f.commit(); }
        }
        emit epubReady(absId, data);
    });
}

QString BookBridgeClient::wordMapPath(const QString &absId) const
{
    return QDir(m_cacheDir).filePath(QStringLiteral("wordmap-%1").arg(safeName(absId)));
}

void BookBridgeClient::fetchWordMap(const QString &absId) { fetchWordMapAttempt(absId, 0); }

void BookBridgeClient::fetchWordMapAttempt(const QString &absId, int attempt)
{
    if (!isConfigured()) { emit failed(QStringLiteral("wordmap"), absId, QStringLiteral("Ebook sync server is not configured"), false); return; }
    // The cache holds the last good body and its ETag; the server answers 304 when it is still current.
    QByteArray cached, etag;
    if (!m_cacheDir.isEmpty()) {
        QFile body(wordMapPath(absId) + QStringLiteral(".json")), tag(wordMapPath(absId) + QStringLiteral(".etag"));
        if (body.open(QIODevice::ReadOnly) && tag.open(QIODevice::ReadOnly)) { cached = body.readAll(); etag = tag.readAll().trimmed(); }
    }
    QNetworkReply *r = get(endpoint(QStringLiteral("/device-sync/books/%1/word-map").arg(absId)), cached.isEmpty() ? QByteArray() : etag);
    connect(r, &QNetworkReply::finished, this, [this, r, absId, attempt, cached] {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 304 && !cached.isEmpty()) { emit wordMapReady(absId, cached); return; }
        if (status == 409) { emit noEbook(absId); return; }
        if (status == 202) {
            if (attempt + 1 >= m_retryAttempts) { emit failed(QStringLiteral("wordmap"), absId, QStringLiteral("The word map is still being built"), false); return; }
            emit wordMapPending(absId, attempt + 1);
            int delay = m_retryFirst;
            for (int i = 0; i < attempt && delay < m_retryMax; ++i) delay *= 2;
            QTimer::singleShot(qMin(delay, m_retryMax), this, [this, absId, attempt] { fetchWordMapAttempt(absId, attempt + 1); });
            return;
        }
        if (r->error() != QNetworkReply::NoError) { emit failed(QStringLiteral("wordmap"), absId, errorText(r), authRefused(r, status)); return; }
        const QByteArray data = r->readAll();
        if (!m_cacheDir.isEmpty()) {
            QDir().mkpath(m_cacheDir);
            const QByteArray tag = r->rawHeader("ETag");
            QSaveFile b(wordMapPath(absId) + QStringLiteral(".json"));
            if (!tag.isEmpty() && b.open(QIODevice::WriteOnly)) {
                b.write(data);
                if (b.commit()) {
                    QSaveFile t(wordMapPath(absId) + QStringLiteral(".etag"));
                    if (t.open(QIODevice::WriteOnly)) { t.write(tag); t.commit(); }
                }
            }
        }
        emit wordMapReady(absId, data);
    });
}

void BookBridgeClient::syncNow(const QString &absId)
{
    if (!isConfigured() || absId.isEmpty()) return;
    QNetworkRequest req(endpoint(QStringLiteral("/device-sync/books/%1/sync-now").arg(absId)));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("oriel"));
    req.setRawHeader("x-auth-user", m_user.toUtf8());
    req.setRawHeader("x-auth-key", m_key.toUtf8());
    req.setTransferTimeout(15000);
    prepareRedirects(req);
    QNetworkReply *r = m_nam->post(req, QByteArray());
    guardRedirects(r);
    connect(r, &QNetworkReply::finished, r, &QObject::deleteLater);
}

} // namespace abp
