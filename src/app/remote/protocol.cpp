// SPDX-License-Identifier: MIT
#include "protocol.h"
#include <QJsonDocument>
#include <QUrlQuery>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace abp::remote {

QString defaultSocketName()
{
#ifdef Q_OS_UNIX
    return QStringLiteral("oriel-core-%1").arg(int(::getuid()));
#else
    return QStringLiteral("oriel-core-%1").arg(qEnvironmentVariable("USERNAME"));
#endif
}

QByteArray encodeFrame(const QJsonObject &msg)
{
    const QByteArray body = QJsonDocument(msg).toJson(QJsonDocument::Compact);
    QByteArray f;
    f.reserve(4 + body.size());
    const quint32 n = quint32(body.size());
    f.append(char(n >> 24)).append(char(n >> 16)).append(char(n >> 8)).append(char(n));
    f.append(body);
    return f;
}

bool FrameDecoder::next(QJsonObject &out)
{
    if (m_bad || m_buf.size() < 4) return false;
    const auto *p = reinterpret_cast<const uchar *>(m_buf.constData());
    const quint32 n = (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]);
    if (n > quint32(kMaxFrameBytes)) { m_bad = true; return false; }
    if (m_buf.size() < qsizetype(4 + n)) return false;
    QJsonParseError err;
    const QJsonDocument d = QJsonDocument::fromJson(m_buf.mid(4, n), &err);
    m_buf.remove(0, qsizetype(4 + n));
    if (err.error != QJsonParseError::NoError || !d.isObject()) { m_bad = true; return false; }
    out = d.object();
    return true;
}

QUrl stripToken(const QUrl &u)
{
    if (!u.hasQuery()) return u;
    QUrlQuery q(u);
    if (!q.hasQueryItem(QStringLiteral("token"))) return u;
    q.removeAllQueryItems(QStringLiteral("token"));
    QUrl r = u;
    r.setQuery(q);
    if (q.isEmpty()) r.setQuery(QString());
    return r;
}

QUrl withToken(const QUrl &u, const QString &token)
{
    if (token.isEmpty() || u.isEmpty() || (u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("https"))) return u;
    QUrlQuery q(u);
    q.removeAllQueryItems(QStringLiteral("token"));
    q.addQueryItem(QStringLiteral("token"), token);
    QUrl r = u;
    r.setQuery(q);
    return r;
}

QJsonObject bookToJson(const abp::BookSummary &b)
{
    return {{"id", b.bookId}, {"title", b.title}, {"author", b.author}, {"narrator", b.narrator}, {"series", b.series},
            {"dur", b.durationSec}, {"cover", stripToken(b.coverUrl).toString(QUrl::FullyEncoded)}, {"prog", b.progress},
            {"fin", b.isFinished}, {"added", double(b.addedAt)}, {"audio", b.hasAudio}, {"efmt", b.ebookFormat},
            {"eprog", b.ebookProgress}, {"eloc", b.ebookLocation}, {"eid", b.ebookItemId}, {"upd", double(b.lastUpdate)}};
}

abp::BookSummary bookFromJson(const QJsonObject &o)
{
    abp::BookSummary b;
    b.bookId = o["id"].toString(); b.title = o["title"].toString(); b.author = o["author"].toString();
    b.narrator = o["narrator"].toString(); b.series = o["series"].toString(); b.durationSec = o["dur"].toDouble();
    b.coverUrl = QUrl(o["cover"].toString(), QUrl::TolerantMode); b.progress = o["prog"].toDouble();
    b.isFinished = o["fin"].toBool(); b.addedAt = qint64(o["added"].toDouble()); b.hasAudio = o["audio"].toBool(true);
    b.ebookFormat = o["efmt"].toString(); b.ebookProgress = o["eprog"].toDouble(); b.ebookLocation = o["eloc"].toString();
    b.ebookItemId = o["eid"].toString();
    b.lastUpdate = qint64(o["upd"].toDouble());
    return b;
}

} // namespace abp::remote
