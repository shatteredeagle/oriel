// SPDX-License-Identifier: MIT
#include "abs_item_source.h"
#include "api/request_gate.h"
#include "api/safe_redirect.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>

namespace abp {

static QUrl under(const QUrl &base, const QString &path)
{
    QUrl u = base;
    QString p = u.path();
    if (p.endsWith('/')) p.chop(1);
    u.setPath(p + path);
    u.setQuery(QString());
    return u;
}

AbsItemSource::AbsItemSource(QNetworkAccessManager *nam, QObject *parent) : IDownloadSource(parent), m_nam(nam) {}

void AbsItemSource::authorize(QNetworkRequest &req) const
{
    if (!m_token.isEmpty())
        req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    for (const auto &h : m_extra) req.setRawHeader(h.first, h.second);
}

DownloadPlan AbsItemSource::parseItem(const QJsonObject &item, const QUrl &base, QString *error)
{
    DownloadPlan plan;
    plan.bookId = item.value("id").toString();
    const QJsonObject media = item.value("media").toObject();
    const QJsonObject meta = media.value("metadata").toObject();
    plan.title = meta.value("title").toString();
    plan.author = meta.value("authorName").toString();
    plan.narrator = meta.value("narratorName").toString();
    plan.coverUrl = under(base, "/api/items/" + plan.bookId + "/cover");

    double offset = 0;
    const QJsonArray tracks = media.value("tracks").toArray();
    const QJsonArray files = tracks.isEmpty() ? media.value("audioFiles").toArray() : tracks;
    int n = 0;
    for (const QJsonValue &v : files) {
        const QJsonObject o = v.toObject();
        if (o.value("exclude").toBool()) continue;
        const QString ino = o.value("ino").toString();
        if (ino.isEmpty()) continue;
        PlanTrack t;
        t.track.index = o.contains("index") ? o.value("index").toInt() : n + 1;
        t.track.durationSec = o.value("duration").toDouble();
        t.track.startOffsetSec = o.contains("startOffset") ? o.value("startOffset").toDouble() : offset;
        t.track.mime = o.value("mimeType").toString();
        t.track.url = under(base, "/api/items/" + plan.bookId + "/file/" + ino);
        const QJsonObject fm = o.value("metadata").toObject();
        t.sizeBytes = static_cast<qint64>(fm.value("size").toDouble());
        t.fileName = fm.value("filename").toString();
        offset = t.track.startOffsetSec + t.track.durationSec;
        plan.tracks.push_back(t);
        ++n;
    }
    for (const QJsonValue &cv : media.value("chapters").toArray()) {
        const QJsonObject co = cv.toObject();
        Chapter c;
        c.index = plan.chapters.size();
        c.title = co.value("title").toString();
        c.startSec = co.value("start").toDouble();
        c.endSec = co.value("end").toDouble();
        plan.chapters.push_back(c);
    }
    if (plan.bookId.isEmpty() || plan.tracks.isEmpty()) {
        if (error) *error = QStringLiteral("This item has no downloadable audio files");
        return {};
    }
    return plan;
}

DownloadPlan AbsItemSource::parseEbookItem(const QJsonObject &item, const QUrl &base, QString *error)
{
    DownloadPlan plan;
    const QString id = item.value("id").toString();
    const QJsonObject media = item.value("media").toObject();
    const QJsonObject meta = media.value("metadata").toObject();
    const QJsonObject file = media.value("ebookFile").toObject();
    const QJsonObject fm = file.value("metadata").toObject();
    const QString ext = fm.value("ext").toString().mid(1).toLower();
    if (id.isEmpty() || file.isEmpty()) {
        if (error) *error = QStringLiteral("This item has no ebook file");
        return {};
    }
    if (!ext.isEmpty() && ext != QLatin1String("epub")) {
        if (error) *error = QStringLiteral("Only EPUB books can be downloaded (this one is %1)").arg(ext.toUpper());
        return {};
    }
    plan.bookId = ebookKey(id);
    plan.title = meta.value("title").toString();
    plan.author = meta.value("authorName").toString();
    plan.coverUrl = under(base, "/api/items/" + id + "/cover");
    PlanTrack t;
    t.track.index = 1;
    t.track.mime = QStringLiteral("application/epub+zip");
    t.track.url = under(base, "/api/items/" + id + "/ebook");
    t.sizeBytes = static_cast<qint64>(fm.value("size").toDouble());
    t.fileName = QStringLiteral("book.epub");
    plan.tracks.push_back(t);
    return plan;
}

void AbsItemSource::requestPlan(const QString &requested)
{
    const bool ebook = isEbookKey(requested);
    const QString bookId = ebookItemId(requested);
    if (!m_base.isValid() || m_base.isEmpty()) {
        emit planFailed(requested, QStringLiteral("No server configured"));
        return;
    }
    QUrl u = under(m_base, "/api/items/" + bookId);
    u.setQuery(QStringLiteral("expanded=1"));
    QNetworkRequest req(u);
    authorize(req);
    req.setTransferTimeout(20000);
    prepareRedirects(req);
    QNetworkReply *r = m_nam->get(req);
    guardRedirects(r);
    connect(r, &QNetworkReply::finished, this, [this, r, requested, ebook] {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (RequestGate::instance().inspect(r)) { emit planFailed(requested, QString::fromLatin1(RequestGate::kBlockedMessage)); return; }
        if (r->error() != QNetworkReply::NoError && status == 0) {
            emit planFailed(requested, QStringLiteral("Server unreachable"));
            return;
        }
        if (status == 401 || status == 403) { emit planFailed(requested, QStringLiteral("Not authorised (HTTP %1)").arg(status)); return; }
        if (status >= 400) { emit planFailed(requested, QStringLiteral("Server error (HTTP %1)").arg(status)); return; }
        const QJsonDocument d = QJsonDocument::fromJson(r->readAll());
        QString err;
        const DownloadPlan plan = ebook ? parseEbookItem(d.object(), m_base, &err) : parseItem(d.object(), m_base, &err);
        if (plan.tracks.isEmpty()) { emit planFailed(requested, err.isEmpty() ? QStringLiteral("Unexpected server reply") : err); return; }
        emit planReady(plan);
    });
}

} // namespace abp
