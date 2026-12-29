// SPDX-License-Identifier: MIT
#include "download_manager.h"
#include <algorithm>
#include "api/request_gate.h"
#include "api/safe_redirect.h"
#include <QPointer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrlQuery>

namespace abp {

using S = DownloadInfo;

static const char *stateName(S::State s)
{
    switch (s) {
    case S::Queued: return "queued";
    case S::Downloading: return "downloading";
    case S::Paused: return "paused";
    case S::Done: return "done";
    case S::Failed: return "failed";
    }
    return "queued";
}
static S::State stateFrom(const QString &n)
{
    for (S::State s : {S::Queued, S::Downloading, S::Paused, S::Done, S::Failed})
        if (n == QLatin1String(stateName(s))) return s;
    return S::Queued;
}

QString DownloadManager::defaultRootDir()
{
    const QByteArray env = qgetenv("ABP_DATA_DIR");
    if (!env.isEmpty()) return QDir(QString::fromLocal8Bit(env)).filePath("downloads");
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath("downloads");
}

DownloadManager::DownloadManager(IDownloadSource *source, const QString &rootDir, QObject *parent, QNetworkAccessManager *nam)
    : QObject(parent), m_source(source), m_root(rootDir), m_nam(nam)
{
    if (!m_nam) { m_nam = makeNam(this); m_ownNam = true; }
    m_freeSpace = [](const QString &path) { return storageBytes(path).free; };
    QDir().mkpath(m_root);
    connect(m_source, &IDownloadSource::planReady, this, &DownloadManager::onPlan);
    connect(m_source, &IDownloadSource::planFailed, this, &DownloadManager::onPlanFailed);
    load();
    connect(m_source, &IDownloadSource::readyChanged, this, [this] { if (m_autoResume && m_source->ready()) resumeAll(); });
    QTimer::singleShot(0, this, [this] { if (m_autoResume && m_source->ready()) resumeAll(); });
}

DownloadManager::~DownloadManager()
{
    for (Book *b : std::as_const(m_books)) {
        stopTransfer(*b);
        delete b;
    }
}

// ---- helpers -----------------------------------------------------------------------------------

QString DownloadManager::safeName(const QString &id)
{
    static const QRegularExpression ok("^[A-Za-z0-9_-]{1,80}$");
    if (ok.match(id).hasMatch()) return id;
    return QString::fromLatin1(QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha1).toHex());
}

QUrl DownloadManager::stripCredentials(QUrl u)
{
    u.setUserInfo(QString());
    if (u.hasQuery()) {
        QUrlQuery q(u);
        for (const char *k : {"token", "apikey", "api_key", "access_token"})
            q.removeAllQueryItems(QString::fromLatin1(k));
        u.setQuery(q);
    }
    u.setFragment(QString());
    return u;
}

QString DownloadManager::scrub(QString s)
{
    static const QRegularExpression tok("(token|apikey|api_key|access_token)=[^&\\s\"']*", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bearer("Bearer\\s+\\S+", QRegularExpression::CaseInsensitiveOption);
    s.replace(tok, "\\1=***");
    s.replace(bearer, "Bearer ***");
    return s;
}

QString DownloadManager::bookDir(const QString &bookId) const
{
    return QDir(m_root).filePath("books/" + safeName(bookId));
}

QString DownloadManager::trackPath(const Book &b, const Track &t) const
{
    return QDir(bookDir(b.id)).filePath(t.fileName);
}

qint64 DownloadManager::bytesTotal(const Book &b) const
{
    qint64 n = 0;
    for (const Track &t : b.tracks) n += t.sizeBytes;
    return n;
}
qint64 DownloadManager::bytesDone(const Book &b) const
{
    qint64 n = 0;
    for (const Track &t : b.tracks) n += t.complete && t.sizeBytes > 0 ? t.sizeBytes : t.doneBytes;
    return n;
}

DownloadInfo DownloadManager::infoOf(const Book &b) const
{
    DownloadInfo i;
    i.valid = true;
    i.bookId = b.id; i.title = b.title; i.author = b.author; i.narrator = b.narrator;
    for (const Track &t : b.tracks) i.durationSec = qMax(i.durationSec, t.startOffsetSec + t.durationSec);
    i.state = b.state; i.error = b.error;
    i.bytesTotal = bytesTotal(b);
    i.bytesDone = bytesDone(b);
    if (b.state == S::Done) i.progress = 1;
    else if (i.bytesTotal > 0) i.progress = qBound(0.0, double(i.bytesDone) / double(i.bytesTotal), 1.0);
    return i;
}

DownloadInfo DownloadManager::info(const QString &id) const
{
    const Book *b = find(id);
    return b ? infoOf(*b) : DownloadInfo{};
}

bool DownloadManager::isDownloaded(const QString &id) const
{
    const Book *b = find(id);
    return b && b->state == S::Done;
}

qint64 DownloadManager::bytesOnDisk() const
{
    qint64 n = 0;
    for (const Book *b : m_books)
        for (const Track &t : b->tracks) n += t.doneBytes;
    return n;
}

// ---- persistence -------------------------------------------------------------------------------

void DownloadManager::save()
{
    QJsonArray books;
    for (const QString &id : m_order) {
        const Book *b = find(id);
        if (!b) continue;
        QJsonArray tracks;
        for (const Track &t : b->tracks) {
            tracks.append(QJsonObject{{"index", t.index}, {"startOffsetSec", t.startOffsetSec},
                                      {"durationSec", t.durationSec}, {"mime", t.mime}, {"fileName", t.fileName},
                                      {"url", stripCredentials(t.url).toString()}, {"sizeBytes", double(t.sizeBytes)}, {"validator", t.validator}});
        }
        // A book that was downloading when we stop is stored as queued: it resumes on the next start.
        const S::State st = b->state == S::Downloading ? S::Queued : b->state;
        books.append(QJsonObject{{"id", b->id}, {"title", b->title}, {"author", b->author}, {"narrator", b->narrator},
                                 {"coverUrl", stripCredentials(b->coverUrl).toString()}, {"coverFile", b->coverFile},
                                 {"coverTried", b->coverTried}, {"state", stateName(st)}, {"error", scrub(b->error)},
                                 {"addedAt", double(b->addedAt)}, {"planPending", b->planPending}, {"tracks", tracks}});
    }
    QSaveFile f(QDir(m_root).filePath("index.json"));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"version", kIndexVersion}, {"books", books}}).toJson(QJsonDocument::Compact));
    f.commit();
}

void DownloadManager::load()
{
    const QString path = QDir(m_root).filePath("index.json");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    QJsonParseError pe;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &pe);
    f.close();
    const int ver = d.object().value("version").toInt();
    if (pe.error != QJsonParseError::NoError || !d.isObject() || ver < 1 || ver > kIndexVersion) {
        // Unreadable or from a newer build: keep it aside, never overwrite it.
        QFile::rename(path, path + ".unreadable-" + QString::number(QDateTime::currentSecsSinceEpoch()));
        return;
    }
    for (const QJsonValue &v : d.object().value("books").toArray()) {
        const QJsonObject o = v.toObject();
        const QString id = o.value("id").toString();
        if (id.isEmpty() || m_books.contains(id)) continue;
        auto *b = new Book;
        b->id = id;
        b->title = o.value("title").toString();
        b->author = o.value("author").toString();
        b->narrator = o.value("narrator").toString();
        b->coverUrl = QUrl(o.value("coverUrl").toString());
        b->coverFile = o.value("coverFile").toString();
        b->coverTried = o.value("coverTried").toBool();
        b->state = stateFrom(o.value("state").toString());
        b->error = o.value("error").toString();
        b->addedAt = static_cast<qint64>(o.value("addedAt").toDouble());
        b->planPending = o.value("planPending").toBool();
        for (const QJsonValue &tv : o.value("tracks").toArray()) {
            const QJsonObject to = tv.toObject();
            Track t;
            t.index = to.value("index").toInt();
            t.startOffsetSec = to.value("startOffsetSec").toDouble();
            t.durationSec = to.value("durationSec").toDouble();
            t.mime = to.value("mime").toString();
            t.fileName = to.value("fileName").toString();
            t.url = QUrl(to.value("url").toString());
            t.sizeBytes = static_cast<qint64>(to.value("sizeBytes").toDouble());
            t.validator = to.value("validator").toString();
            if (t.fileName.isEmpty() || t.fileName.contains('/') || t.fileName.contains('\\')) continue;
            b->tracks.push_back(t);
        }
        m_books.insert(id, b);
        m_order.append(id);
        b->seq = m_nextSeq++;
        if (b->state == S::Queued) m_candidates.insert(id);
        if (b->state == S::Downloading) ++m_active;
        sizeFromDisk(*b);
        if (b->state == S::Done) {
            bool ok = !b->tracks.isEmpty();
            for (const Track &t : b->tracks) ok = ok && t.complete;
            if (!ok) {
                b->state = S::Failed;
                b->error = QStringLiteral("Downloaded files are missing or damaged");
            }
        }
    }
}

// Reads the real state of each file: final file with the right size = complete, else the .part size.
void DownloadManager::sizeFromDisk(Book &b)
{
    for (Track &t : b.tracks) {
        const QString p = trackPath(b, t);
        QFileInfo fi(p);
        t.complete = false;
        t.doneBytes = 0;
        if (fi.exists()) {
            if (t.sizeBytes <= 0 || fi.size() == t.sizeBytes) { t.complete = true; t.doneBytes = fi.size(); continue; }
            QFile::remove(p);   // wrong size: damaged, not usable
        }
        QFileInfo part(p + ".part");
        if (part.exists()) t.doneBytes = part.size();
    }
}

bool DownloadManager::verify(const QString &id)
{
    Book *b = find(id);
    if (!b || b->state != S::Done) return b != nullptr;
    sizeFromDisk(*b);
    for (const Track &t : b->tracks)
        if (!t.complete) {
            setState(*b, S::Failed, QStringLiteral("Downloaded files are missing or damaged"));
            emit failed(b->id, b->error);
            return false;
        }
    return true;
}

void DownloadManager::saveChaptersFile(const QString &bookId, const QVector<Chapter> &chapters) const
{
    QJsonArray a;
    for (const Chapter &ch : chapters)
        a.append(QJsonObject{{"title", ch.title}, {"start", ch.startSec}, {"end", ch.endSec}});
    QSaveFile f(QDir(bookDir(bookId)).filePath(QStringLiteral("chapters.json")));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(a).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

QVector<Chapter> DownloadManager::chapters(const QString &bookId) const
{
    QVector<Chapter> out;
    QFile f(QDir(bookDir(bookId)).filePath(QStringLiteral("chapters.json")));
    if (!f.open(QIODevice::ReadOnly)) return out;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const QJsonObject o = v.toObject();
        Chapter ch;
        ch.index = out.size();
        ch.title = o.value("title").toString();
        ch.startSec = o.value("start").toDouble();
        ch.endSec = o.value("end").toDouble();
        out.append(ch);
    }
    return out;
}

bool DownloadManager::hasWork() const
{
    for (const Book *b : m_books)
        if (b->planPending || b->state == S::Downloading || b->state == S::Queued) return true;
    return false;
}

void DownloadManager::resumeAll()
{
    for (Book *b : std::as_const(m_books))
        if (b->planPending && b->state == S::Queued) m_source->requestPlan(b->id);
    retryNow();
}

void DownloadManager::retryNow()
{
    for (Book *b : std::as_const(m_books)) {
        b->notBefore = 0; b->stalled = false; b->retries = 0; b->firstFailAt = 0;
        if (b->state == S::Queued && b->tracks.isEmpty() && !b->planPending) { b->planPending = true; m_source->requestPlan(b->id); }
    }
    pump();
}

void DownloadManager::releaseAll()
{
    const QStringList ids = m_order;
    for (const QString &id : ids) {
        Book *b = find(id);
        if (!b) continue;
        stopTransfer(*b);
        if (b->state == S::Downloading) --m_active;
        m_candidates.remove(id);
        m_books.remove(id);
        m_order.removeAll(id);
        delete b;
        emit bookRemoved(id);
    }
}

void DownloadManager::reload()
{
    load();
    for (const QString &id : std::as_const(m_order)) emit bookAdded(id);
    if (m_autoResume && m_source->ready()) resumeAll();
}

// ---- commands ----------------------------------------------------------------------------------

void DownloadManager::enqueue(const QString &id)
{
    if (id.isEmpty()) return;
    if (find(id)) {
        resume(id);   // no-op unless paused or failed
        return;
    }
    auto *b = new Book;
    b->id = id;
    b->addedAt = QDateTime::currentMSecsSinceEpoch();
    b->planPending = true;
    b->seq = m_nextSeq++;
    m_books.insert(id, b);
    m_order.append(id);
    m_candidates.insert(id);
    save();
    emit bookAdded(id);
    m_source->requestPlan(id);
}

void DownloadManager::onPlan(const DownloadPlan &plan)
{
    Book *b = find(plan.bookId);
    if (!b || !b->planPending) return;
    if (plan.tracks.isEmpty()) { onPlanFailed(plan.bookId, isEbookKey(plan.bookId) ? QStringLiteral("No ebook file to download") : QStringLiteral("No audio files to download")); return; }
    b->title = plan.title; b->author = plan.author; b->narrator = plan.narrator;
    b->coverUrl = stripCredentials(plan.coverUrl);
    b->tracks.clear();
    int n = 0;
    for (const PlanTrack &pt : plan.tracks) {
        Track t;
        t.index = pt.track.index;
        t.startOffsetSec = pt.track.startOffsetSec;
        t.durationSec = pt.track.durationSec;
        t.mime = pt.track.mime;
        t.url = stripCredentials(pt.track.url);
        t.sizeBytes = pt.sizeBytes;
        if (m_cap > 0 && (t.sizeBytes == 0 || t.sizeBytes > m_cap)) t.sizeBytes = m_cap;
        QString ext = isEbookKey(plan.bookId) ? QStringLiteral("epub") : QFileInfo(pt.fileName).suffix().toLower();
        static const QRegularExpression okExt("^[a-z0-9]{1,5}$");
        if (!okExt.match(ext).hasMatch()) ext = QStringLiteral("audio");
        t.fileName = QStringLiteral("track-%1-%2.%3").arg(n, 3, 10, QChar('0')).arg(t.index).arg(ext);
        b->tracks.push_back(t);
        ++n;
    }
    b->planPending = false;
    b->authRetried = false;   // the plan fetch may have used the one refresh; the files get their own
    if (!plan.chapters.isEmpty() && !isEbookKey(plan.bookId)) {
        QDir().mkpath(bookDir(b->id));
        saveChaptersFile(b->id, plan.chapters);
    }
    sizeFromDisk(*b);
    if (b->state == S::Failed) { b->state = S::Queued; b->error.clear(); m_candidates.insert(b->id); }
    QDir().mkpath(bookDir(b->id));
    save();
    emit bookChanged(b->id);
    pump();
}

void DownloadManager::onPlanFailed(const QString &id, const QString &err)
{
    Book *b = find(id);
    if (!b || !b->planPending) return;
    if (m_authRetry && !b->authRetried && err.startsWith(QLatin1String("Not authorised"))) {
        // The access token may simply have expired (nothing else asked the server since): refresh once and ask for the plan again,
        // as a file does (R3P-2). Found in the emulator: a download started after the token had expired failed at once.
        b->authRetried = true;
        QPointer<DownloadManager> self(this);
        m_authRetry([self, id, err](bool ok) {
            if (!self) return;
            Book *bb = self->find(id);
            if (!bb || !bb->planPending) return;   // cancelled or removed while the refresh ran
            if (ok) self->m_source->requestPlan(id);
            else self->fail(*bb, self->scrub(err));
        });
        return;
    }
    fail(*b, scrub(err));
}

void DownloadManager::pause(const QString &id)
{
    Book *b = find(id);
    if (!b || (b->state != S::Queued && b->state != S::Downloading)) return;
    stopTransfer(*b);
    setState(*b, S::Paused);
    pump();
}

void DownloadManager::resume(const QString &id)
{
    Book *b = find(id);
    if (!b || (b->state != S::Paused && b->state != S::Failed)) return;
    b->retriedFull = false; b->replanned = false;
    b->authRetried = false;
    b->notBefore = 0; b->stalled = false; b->retries = 0; b->firstFailAt = 0;
    if (b->tracks.isEmpty()) {
        b->planPending = true;
        setState(*b, S::Queued);
        m_source->requestPlan(id);
        return;
    }
    sizeFromDisk(*b);
    setState(*b, S::Queued);
    pump();
}

void DownloadManager::cancel(const QString &id)
{
    Book *b = find(id);
    if (!b) return;
    emit aboutToRemove(id);
    stopTransfer(*b);
    if (b->state == S::Downloading) --m_active;
    m_candidates.remove(id);
    m_books.remove(id);
    m_order.removeAll(id);
    QDir(bookDir(id)).removeRecursively();
    delete b;
    save();
    emit bookRemoved(id);
    pump();
}

// ---- scheduling and transfer -------------------------------------------------------------------

int DownloadManager::activeCount() const
{
    return m_active;
}

void DownloadManager::setHold(bool hold)
{
    if (hold == m_hold) return;
    m_hold = hold;
    if (hold) {
        const QStringList order = m_order;
        for (const QString &id : order) {
            Book *b = find(id);
            if (!b || b->state != S::Downloading) continue;
            stopTransfer(*b);
            setState(*b, S::Queued);
        }
    } else {
        for (Book *b : std::as_const(m_books)) { b->notBefore = 0; b->stalled = false; b->retries = 0; b->firstFailAt = 0; }
        pump();
    }
}

void DownloadManager::pump()
{
    if (m_hold || !m_source->ready()) return;
    if (m_active >= m_maxConcurrent) return;      // the common case while transfers run: constant time
    // Only the books that can be Queued are looked at (not the whole library), in enqueue order.
    QVector<Book *> cand;
    for (auto it = m_candidates.begin(); it != m_candidates.end();) {
        Book *b = find(*it);
        if (!b || b->state != S::Queued) { it = m_candidates.erase(it); continue; }
        cand.push_back(b);
        ++it;
    }
    std::sort(cand.begin(), cand.end(), [](const Book *x, const Book *y) { return x->seq < y->seq; });
    QStringList order;                                // ids: startBook may fail or remove a book and re-enter pump
    for (const Book *b : std::as_const(cand)) order << b->id;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    qint64 wake = 0;
    for (const QString &id : order) {
        if (m_active >= m_maxConcurrent) return;
        Book *b = find(id);
        if (!b || b->state != S::Queued || b->planPending || b->tracks.isEmpty() || b->stalled) continue;
        if (b->notBefore > now) { wake = wake ? qMin(wake, b->notBefore) : b->notBefore; continue; }
        startBook(*b);
    }
    if (wake) QTimer::singleShot(int(qMax<qint64>(50, wake - now)), this, [this] { pump(); });
}

qint64 DownloadManager::remainingBytes(const Book &b) const
{
    qint64 need = 0;
    for (const Track &t : b.tracks)
        if (!t.complete && t.sizeBytes > 0) need += qMax<qint64>(0, t.sizeBytes - t.doneBytes);
    return need;
}

bool DownloadManager::enoughSpace(Book &b)
{
    // What the books already downloading still have to write is not free either: two books may not claim the same space.
    qint64 need = remainingBytes(b);
    for (const Book *o : std::as_const(m_books))
        if (o != &b && o->state == S::Downloading) need += remainingBytes(*o);
    QDir().mkpath(bookDir(b.id));
    const qint64 free = m_freeSpace(bookDir(b.id));
    if (free >= 0 && free < need + m_minFree) {
        auto mb = [](qint64 v) { return v >= 1024LL * 1024 * 1024 ? QStringLiteral("%1 GB").arg(double(v) / (1024.0 * 1024 * 1024), 0, 'f', 1)
                                                                  : QStringLiteral("%1 MB").arg(v / (1024 * 1024)); };
        fail(b, QStringLiteral("Not enough storage: this needs %1 (including %2 kept free), the device has %3 free")
                    .arg(mb(need + m_minFree), mb(m_minFree), mb(free)));
        return false;
    }
    return true;
}

void DownloadManager::startBook(Book &b)
{
    if (!enoughSpace(b)) return;
    setState(b, S::Downloading);
    next(b);
}

void DownloadManager::next(Book &b)
{
    if (b.state != S::Downloading) return;
    for (int i = 0; i < b.tracks.size(); ++i) {
        Track &t = b.tracks[i];
        if (t.complete) continue;
        b.cur = i;
        startTransfer(b, t.url, trackPath(b, t) + ".part", t.sizeBytes);
        return;
    }
    if (!b.coverTried && b.coverUrl.isValid() && !b.coverUrl.isEmpty()) {
        b.cur = -2;
        startTransfer(b, b.coverUrl, QDir(bookDir(b.id)).filePath("cover.jpg.part"), 0);
        return;
    }
    b.cur = -1;
    setState(b, S::Done);
    emit finished(b.id);
    pump();
}

void DownloadManager::startTransfer(Book &b, const QUrl &url, const QString &partPath, qint64 expected)
{
    QDir().mkpath(QFileInfo(partPath).absolutePath());
    if (b.cur == -2) QFile::remove(partPath);
    qint64 existing = QFileInfo::exists(partPath) ? QFileInfo(partPath).size() : 0;
    if (expected > 0 && existing > expected) { QFile::remove(partPath); existing = 0; }
    auto *file = new QFile(partPath);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Append)) {
        delete file;
        fail(b, QStringLiteral("Cannot write to the download folder"));
        return;
    }
    b.file = file;
    b.existing = existing;
    b.headerChecked = false;
    if (b.cur >= 0) b.tracks[b.cur].doneBytes = existing;

    if (expected > 0 && existing == expected) {   // already fully fetched, only the rename is missing
        finishTrack(b);
        return;
    }
    QNetworkRequest req(url);
    m_source->authorize(req);
    req.setTransferTimeout(m_stallMs);
    prepareRedirects(req);
    if (m_cap > 0 && expected == m_cap)
        req.setRawHeader("Range", "bytes=" + QByteArray::number(existing) + "-" + QByteArray::number(m_cap - 1));
    else if (existing > 0)
        req.setRawHeader("Range", "bytes=" + QByteArray::number(existing) + "-");
    // With a validator the server answers a changed file with the whole new body (200) instead of the tail of a different file.
    if (existing > 0 && b.cur >= 0 && !b.tracks[b.cur].validator.isEmpty())
        req.setRawHeader("If-Range", b.tracks[b.cur].validator.toLatin1());
    b.lastEmit.start();
    b.reply = m_nam->get(req);
    guardRedirects(b.reply);
    const QString id = b.id;
    connect(b.reply, &QNetworkReply::readyRead, this, [this, id] { if (Book *x = find(id)) onReadyRead(*x); });
    connect(b.reply, &QNetworkReply::finished, this, [this, id] { if (Book *x = find(id)) onFinished(*x); });
}

void DownloadManager::stopTransfer(Book &b)
{
    if (b.reply) {
        QNetworkReply *r = b.reply;
        b.reply = nullptr;          // handlers see no reply and ignore the abort
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
    if (b.file) {
        b.file->close();
        delete b.file;
        b.file = nullptr;
    }
    b.cur = -1;
}

void DownloadManager::onReadyRead(Book &b)
{
    if (!b.reply || !b.file) return;
    const int status = b.reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 0 || status >= 400) {
        b.reply->readAll();         // error body; reported in finished
        return;
    }
    if (!b.headerChecked) {
        b.headerChecked = true;
        if (b.cur >= 0 && (status == 200 || status == 206)) {
            // A strong ETag, else Last-Modified, identifies these bytes (weak ETags are not allowed in If-Range).
            QString v = QString::fromLatin1(b.reply->rawHeader("ETag")).trimmed();
            if (v.startsWith(QLatin1String("W/"))) v.clear();
            if (v.isEmpty()) v = QString::fromLatin1(b.reply->rawHeader("Last-Modified")).trimmed();
            Track &vt = b.tracks[b.cur];
            if ((status == 200 || vt.validator.isEmpty()) && vt.validator != v) { vt.validator = v; save(); }
        }
        if (status == 200 && b.existing > 0) {
            // The server ignored our Range: start the file over.
            b.file->resize(0);
            b.file->seek(0);
            b.existing = 0;
            if (b.cur >= 0) b.tracks[b.cur].doneBytes = 0;
        } else if (status == 206) {
            const QString cr = QString::fromLatin1(b.reply->rawHeader("Content-Range"));   // bytes START-END/TOTAL
            const QRegularExpressionMatch m = QRegularExpression("bytes\\s+(\\d+)-").match(cr);
            if (!m.hasMatch() || m.captured(1).toLongLong() != b.existing) {
                fail(b, QStringLiteral("The server answered with a different byte range than requested"));
                return;
            }
        }
    }
    const QByteArray data = b.reply->readAll();
    if (data.isEmpty()) return;
    if (b.file->write(data) != data.size()) {
        fail(b, QStringLiteral("Cannot write to disk (is it full?)"));
        return;
    }
    b.retries = 0; b.firstFailAt = 0;
    if (b.cur >= 0) {
        Track &t = b.tracks[b.cur];
        t.doneBytes += data.size();
        // Stop a server that keeps sending past the reported size.
        if (t.sizeBytes > 0 && t.doneBytes > t.sizeBytes) {
            const QString part = trackPath(b, t) + ".part";
            fail(b, QStringLiteral("Corrupt download: more data than the server reported"));
            QFile::remove(part);
            sizeFromDisk(b);
            return;
        }
    }
    emitProgress(b, false);
}

void DownloadManager::emitProgress(Book &b, bool force)
{
    if (force || !b.lastEmit.isValid() || b.lastEmit.elapsed() >= 100) {
        b.lastEmit.restart();
        emit bookChanged(b.id);
    }
}

void DownloadManager::onFinished(Book &b)
{
    if (!b.reply) return;
    onReadyRead(b);                 // drains the tail and does the header check for short bodies
    QNetworkReply *r = b.reply;
    if (!r) return;                 // onReadyRead failed the book
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError err = r->error();
    const QString errText = scrub(r->errorString());
    const bool gateway = RequestGate::instance().inspect(r);   // Cloudflare Access refused us: wait, do not give up on the book
    b.reply = nullptr;
    r->deleteLater();
    if (b.file) { b.file->flush(); b.file->close(); delete b.file; b.file = nullptr; }
    const QString coverPart = QDir(bookDir(b.id)).filePath("cover.jpg.part");

    if (status == 416 && b.cur >= 0) {
        // Our resume offset is not satisfiable: if the file is complete finish it, otherwise start over once.
        Track &t = b.tracks[b.cur];
        const QString part = trackPath(b, t) + ".part";
        if (t.sizeBytes > 0 && QFileInfo(part).size() == t.sizeBytes) { finishTrack(b); return; }
        QFile::remove(part);
        t.doneBytes = 0;
        if (!b.retriedFull) { b.retriedFull = true; next(b); return; }
        fail(b, QStringLiteral("The server rejected the byte range"));
        return;
    }
    if (gateway) {
        QFile::remove(coverPart);
        transientFail(b, QString::fromLatin1(RequestGate::kBlockedMessage));
        return;
    }
    if (status >= 400 || err != QNetworkReply::NoError) {
        // Connection-level errors (codes below 100: refused, closed, timeout, no host, network session lost ...) even after a 200 header,
        // and the server-busy statuses. TLS failures and our own aborts are not transient.
        const bool connError = err != QNetworkReply::NoError && int(err) < 100 && err != QNetworkReply::OperationCanceledError
                               && err != QNetworkReply::SslHandshakeFailedError;
        const bool transient = connError || status == 502 || status == 503 || status == 504 || status == 429;
        if (b.cur == -2) {
            if (transient && (status == 0 || connError)) { QFile::remove(coverPart); transientFail(b, errText); return; }   // the cover waits for the network too
            b.coverTried = true; QFile::remove(coverPart); next(b); return;   // a missing cover is not fatal
        }
        if (transient) { transientFail(b, errText); return; }
        if ((status == 401 || status == 403) && m_authRetry && !b.authRetried && b.cur != -2) {
            // R3P-2: the token the file was asked with may simply have expired: refresh once, then ask again.
            b.authRetried = true;
            const QString id = b.id;
            QPointer<DownloadManager> self(this);
            m_authRetry([self, id](bool ok) {
                if (!self) return;
                Book *bb = self->find(id);
                if (!bb || bb->state != S::Downloading) return;   // paused, cancelled or removed while the refresh ran
                if (ok) self->next(*bb);
                else self->fail(*bb, QStringLiteral("Not authorised (HTTP 401)"));
            });
            return;
        }
        if (status >= 400) {
            const QString what = (status == 401 || status == 403) ? QStringLiteral("Not authorised (HTTP %1)") : QStringLiteral("Server error (HTTP %1)");
            fail(b, what.arg(status));
        } else {
            fail(b, errText.isEmpty() ? QStringLiteral("Network error") : errText);
        }
        return;
    }
    finishTrack(b);
}

void DownloadManager::finishTrack(Book &b)
{
    if (b.file) { b.file->close(); delete b.file; b.file = nullptr; }
    if (b.cur == -2) {
        const QString part = QDir(bookDir(b.id)).filePath("cover.jpg.part");
        const QString fin = QDir(bookDir(b.id)).filePath("cover.jpg");
        QFile::remove(fin);
        if (QFileInfo(part).size() > 0 && QFile::rename(part, fin)) b.coverFile = QStringLiteral("cover.jpg");
        else QFile::remove(part);
        b.coverTried = true;
        save();
        next(b);
        return;
    }
    Track &t = b.tracks[b.cur];
    const QString fin = trackPath(b, t), part = fin + ".part";
    const qint64 got = QFileInfo(part).size();
    if (t.sizeBytes > 0 && got != t.sizeBytes && !b.replanned && b.cur >= 0) {
        // The file on the server is not the one the plan described (replaced with a different size): ask for a new plan once.
        QFile::remove(part);
        b.replanned = true;
        b.planPending = true;
        stopTransfer(b);
        setState(b, S::Queued);
        m_source->requestPlan(b.id);
        return;
    }
    if (t.sizeBytes > 0 && got != t.sizeBytes) {
        if (got > t.sizeBytes) {   // corrupt: cannot be resumed
            QFile::remove(part);
            t.doneBytes = 0;
            fail(b, QStringLiteral("Corrupt download: %1 bytes received, server reported %2").arg(got).arg(t.sizeBytes));
        } else {                   // short: keep the part, a retry resumes
            t.doneBytes = got;
            fail(b, QStringLiteral("Incomplete download: %1 of %2 bytes received").arg(got).arg(t.sizeBytes));
        }
        return;
    }
    QFile::remove(fin);
    if (!QFile::rename(part, fin)) {
        fail(b, QStringLiteral("Could not finalize the downloaded file"));
        return;
    }
    t.complete = true;
    t.doneBytes = QFileInfo(fin).size();
    b.retriedFull = false; b.replanned = false;
    b.authRetried = false;
    save();
    emitProgress(b, true);
    next(b);
}

// The network went away or the server hiccuped: keep the .part file, try again later without bothering the user.
void DownloadManager::transientFail(Book &b, const QString &why)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    stopTransfer(b);
    sizeFromDisk(b);
    if (!b.firstFailAt) b.firstFailAt = now;
    ++b.retries;
    if (now - b.firstFailAt >= m_giveUpMs) {
        b.stalled = true;
        setState(b, S::Queued, QStringLiteral("Waiting for the network"));
        pump();
        return;
    }
    const qint64 delay = qMin<qint64>(m_retryMax, qint64(m_retryBase) << qMin(b.retries - 1, 10));
    b.notBefore = now + delay;
    setState(b, S::Queued, QStringLiteral("Connection lost, retrying (%1)").arg(scrub(why)));
    pump();
}

void DownloadManager::setState(Book &b, State s, const QString &err)
{
    if (b.state == S::Downloading) --m_active;
    if (s == S::Downloading) ++m_active;
    if (s == S::Queued) m_candidates.insert(b.id);
    b.state = s;
    b.error = err;
    save();
    emit bookChanged(b.id);
}

void DownloadManager::fail(Book &b, const QString &msg)
{
    stopTransfer(b);
    b.planPending = false;
    setState(b, S::Failed, scrub(msg));
    emit failed(b.id, b.error);
    pump();
}

// ---- offline resolution ------------------------------------------------------------------------

QUrl DownloadManager::localCoverUrl(const QString &id) const
{
    const Book *b = find(id);
    if (!b || b->coverFile.isEmpty()) return {};
    const QString p = QDir(bookDir(id)).filePath(b->coverFile);
    return QFileInfo::exists(p) ? QUrl::fromLocalFile(p) : QUrl();
}

QString DownloadManager::ebookPath(const QString &itemId) const
{
    const Book *b = find(ebookKey(itemId));
    if (!b || b->state != S::Done || b->tracks.size() != 1) return {};
    const QString p = trackPath(*b, b->tracks.first());
    const QFileInfo fi(p);
    if (!fi.exists() || (b->tracks.first().sizeBytes > 0 && fi.size() != b->tracks.first().sizeBytes)) return {};
    return p;
}

PlaybackSession DownloadManager::offlineSession(const QString &id) const
{
    const Book *b = find(id);
    if (!b || b->state != S::Done || b->tracks.isEmpty()) return {};
    PlaybackSession s;
    s.bookId = b->id;
    s.title = b->title;
    s.author = b->author;
    s.narrator = b->narrator;
    for (const Track &t : b->tracks) {
        const QString p = trackPath(*b, t);
        const QFileInfo fi(p);
        if (!fi.exists() || (t.sizeBytes > 0 && fi.size() != t.sizeBytes)) return {};
        AudioTrack a;
        a.index = t.index;
        a.startOffsetSec = t.startOffsetSec;
        a.durationSec = t.durationSec;
        a.mime = t.mime;
        a.url = QUrl::fromLocalFile(p);
        s.tracks.append(a);
        s.durationSec = qMax(s.durationSec, t.startOffsetSec + t.durationSec);
    }
    s.coverUrl = localCoverUrl(id);
    s.chapters = chapters(id);
    return s;
}

PlaybackSession DownloadManager::resolveOffline(const PlaybackSession &session) const
{
    const Book *b = find(session.bookId);
    if (!b || b->state != S::Done || b->tracks.isEmpty() || session.tracks.isEmpty()) return session;
    if (b->tracks.size() != session.tracks.size()) return session;

    // Pair by track index; if the indexes do not line up, fall back to position (same count, same order).
    QVector<const Track *> pair(session.tracks.size(), nullptr);
    bool byIndex = true;
    for (int i = 0; i < session.tracks.size(); ++i) {
        for (const Track &t : b->tracks)
            if (t.index == session.tracks[i].index) { pair[i] = &t; break; }
        byIndex = byIndex && pair[i];
    }
    if (!byIndex)
        for (int i = 0; i < pair.size(); ++i) pair[i] = &b->tracks[i];

    PlaybackSession out = session;
    for (int i = 0; i < out.tracks.size(); ++i) {
        const QString p = trackPath(*b, *pair[i]);
        const QFileInfo fi(p);
        if (!fi.exists() || (pair[i]->sizeBytes > 0 && fi.size() != pair[i]->sizeBytes)) return session;
        out.tracks[i].url = QUrl::fromLocalFile(p);
    }
    const QUrl cover = localCoverUrl(session.bookId);
    if (cover.isValid()) out.coverUrl = cover;
    return out;
}

} // namespace abp
