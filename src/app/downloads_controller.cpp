// SPDX-License-Identifier: MIT
#include "downloads_controller.h"

namespace abp {

DownloadsListModel::DownloadsListModel(DownloadManager *mgr, AbsClient *client, QObject *parent)
    : QAbstractListModel(parent), m_mgr(mgr), m_client(client), m_ids(mgr->bookIds())
{
    connect(mgr, &DownloadManager::bookAdded, this, [this](const QString &id) {
        if (m_ids.contains(id)) return;
        beginInsertRows({}, m_ids.size(), m_ids.size());
        m_ids.append(id);
        endInsertRows();
        emit countChanged();
    });
    connect(mgr, &DownloadManager::bookRemoved, this, [this](const QString &id) {
        const int row = m_ids.indexOf(id);
        if (row < 0) return;
        beginRemoveRows({}, row, row);
        m_ids.removeAt(row);
        endRemoveRows();
        emit countChanged();
    });
    connect(mgr, &DownloadManager::bookChanged, this, [this](const QString &id) {
        const int row = m_ids.indexOf(id);
        if (row >= 0) emit dataChanged(index(row), index(row));
    });
}

QString DownloadsListModel::statusName(DownloadInfo::State s)
{
    switch (s) {
    case DownloadInfo::Downloading: return QStringLiteral("downloading");
    case DownloadInfo::Done: return QStringLiteral("done");
    case DownloadInfo::Failed: return QStringLiteral("failed");
    case DownloadInfo::Queued:
    case DownloadInfo::Paused: break;   // the page has no paused state; it reads as waiting
    }
    return QStringLiteral("queued");
}

QHash<int, QByteArray> DownloadsListModel::roleNames() const
{
    return {{BookIdRole, "bookId"}, {TitleRole, "title"}, {AuthorRole, "author"}, {CoverUrlRole, "coverUrl"},
            {SizeBytesRole, "sizeBytes"}, {ProgressRole, "progress"}, {StatusRole, "status"},
            {ItemIdRole, "itemId"}, {IsEbookRole, "isEbook"}};
}

QVariant DownloadsListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_ids.size() || !m_mgr) return {};
    const QString &id = m_ids.at(index.row());
    const DownloadInfo i = m_mgr->info(id);
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole: return i.title;
    case BookIdRole: return id;
    case AuthorRole: return i.author;
    case CoverUrlRole: {
        const QUrl local = m_mgr->localCoverUrl(id);
        return local.isValid() ? local : (m_client ? m_client->coverUrl(ebookItemId(id), 240) : QUrl());
    }
    case SizeBytesRole: return double(i.bytesTotal > 0 ? i.bytesTotal : i.bytesDone);
    case ProgressRole: return i.progress;
    case StatusRole: return statusName(i.state);
    case ItemIdRole: return ebookItemId(id);
    case IsEbookRole: return isEbookKey(id);
    }
    return {};
}

QVariantMap DownloadsListModel::get(int row) const
{
    QVariantMap m;
    if (row < 0 || row >= m_ids.size()) return m;
    const auto names = roleNames();
    for (auto it = names.begin(); it != names.end(); ++it) m.insert(QString::fromLatin1(it.value()), data(index(row), it.key()));
    return m;
}

DownloadsController::DownloadsController(DownloadManager *mgr, AbsClient *client, CoverCache *covers,
                                         QSettings *settings, QObject *parent)
    : QObject(parent), m_mgr(mgr), m_covers(covers), m_settings(settings), m_model(mgr, client, this)
{
    auto bump = [this] { ++m_revision; emit revisionChanged(); };
    connect(mgr, &DownloadManager::bookAdded, this, bump);
    connect(mgr, &DownloadManager::bookRemoved, this, bump);
    connect(mgr, &DownloadManager::bookChanged, this, bump);
    if (covers) {
        if (settings && settings->contains(QStringLiteral("cache/limitMB")))
            covers->setMaxBytes(qint64(qMax(16, settings->value(QStringLiteral("cache/limitMB")).toInt())) * 1024 * 1024);
        connect(covers, &CoverCache::coverReady, this, &DownloadsController::cacheChanged);
        connect(covers, &CoverCache::maxBytesChanged, this, &DownloadsController::cacheChanged);
    }
}

double DownloadsController::totalBytes() const
{
    double n = 0;
    for (const QString &id : m_mgr->bookIds()) {
        const DownloadInfo i = m_mgr->info(id);
        if (i.state == DownloadInfo::Done) n += double(i.bytesTotal > 0 ? i.bytesTotal : i.bytesDone);
    }
    return n;
}

int DownloadsController::activeCount() const
{
    int n = 0;
    for (const QString &id : m_mgr->bookIds()) {
        const auto s = m_mgr->info(id).state;
        n += s == DownloadInfo::Queued || s == DownloadInfo::Downloading;
    }
    return n;
}

void DownloadsController::setCacheLimitMB(int mb)
{
    if (!m_covers || mb < 16 || mb == cacheLimitMB()) return;
    m_covers->setMaxBytes(qint64(mb) * 1024 * 1024);
    if (m_settings) m_settings->setValue(QStringLiteral("cache/limitMB"), mb);
}

void DownloadsController::download(const QString &id)
{
    const QString st = stateOf(id);
    if (st == QLatin1String("failed")) m_mgr->resume(id);        // retry
    else if (st.isEmpty()) m_mgr->enqueue(id);
}

void DownloadsController::removeAll()
{
    for (const QString &id : m_mgr->bookIds()) m_mgr->remove(id);
}

QString DownloadsController::stateOf(const QString &id) const
{
    const DownloadInfo i = m_mgr->info(id);
    return i.valid ? DownloadsListModel::statusName(i.state) : QString();
}

void DownloadsController::clearCache()
{
    if (m_covers) m_covers->clear();
    emit cacheChanged();
}

} // namespace abp
