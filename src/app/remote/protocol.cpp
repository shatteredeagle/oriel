// SPDX-License-Identifier: MIT
#include "protocol.h"
#include <QJsonDocument>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QUrlQuery>
#ifdef Q_OS_UNIX
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace abp::remote {

#if defined(Q_OS_UNIX) && !defined(Q_OS_ANDROID)
// A directory only this user can enter, so no other account can create the socket's name first (R3S-11): the runtime directory
// (XDG_RUNTIME_DIR, 0700 and per user), else a per-uid directory under the temporary one. Created 0700 and checked: owned by us, not a link,
// no group or other access. Empty when it cannot be made safe; the caller then has no endpoint and fails closed.
static QString privateSocketDirUnder(const QString &base)
{
    const QString dir = base + QStringLiteral("/oriel");
    ::mkdir(QFile::encodeName(base).constData(), 0700);   // an existing one is checked below
    ::mkdir(QFile::encodeName(dir).constData(), 0700);
    for (const QString &d : {base, dir}) {
        struct stat st;
        if (::lstat(QFile::encodeName(d).constData(), &st) != 0) return {};
        if (!S_ISDIR(st.st_mode) || st.st_uid != ::geteuid() || (st.st_mode & 077) != 0) return {};
    }
    return dir;
}

static QString privateSocketDir()
{
#ifndef Q_OS_DARWIN
    // XDG_RUNTIME_DIR (0700, per user). Not on macOS: Qt maps RuntimeLocation there to ~/Library/Application Support, which is 0755.
    const QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!run.isEmpty()) {
        const QString d = privateSocketDirUnder(run);
        if (!d.isEmpty()) return d;
    }
#endif
    // A per-uid directory under the temporary one. The temporary directory itself is shared and may sit behind a link
    // (macOS: TMPDIR is /var/folders/..., /var -> /private/var), so resolve it first; only the directories we create are
    // then required not to be links, to be ours and to be 0700.
    const QString tmp = QFileInfo(QDir::tempPath()).canonicalFilePath();
    if (tmp.isEmpty()) return {};
    return privateSocketDirUnder(tmp + QStringLiteral("/oriel-%1").arg(int(::geteuid())));
}
#endif

QString defaultSocketName()
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_ANDROID)
    const QString dir = privateSocketDir();
    return dir.isEmpty() ? QString() : dir + QStringLiteral("/core-%1").arg(int(::geteuid()));
#elif defined(Q_OS_UNIX)
    return QStringLiteral("oriel-core-%1").arg(int(::getuid()));
#else
    return QStringLiteral("oriel-core-%1").arg(qEnvironmentVariable("USERNAME"));
#endif
}

bool peerIsCurrentUser(QLocalSocket *s)
{
#ifdef Q_OS_UNIX
    if (!s) return false;
    const int fd = int(s->socketDescriptor());
    if (fd < 0) return false;
    uid_t uid = uid_t(-1);
#if defined(Q_OS_LINUX) || defined(Q_OS_ANDROID)
    struct ucred cred;
    socklen_t len = sizeof cred;
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) return false;
    uid = cred.uid;
#else
    gid_t gid;
    if (::getpeereid(fd, &uid, &gid) != 0) return false;
#endif
    return uid == ::getuid();
#else
    Q_UNUSED(s);
    return true;   // Windows: the pipe is created with owner-only access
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
