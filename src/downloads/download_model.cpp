// SPDX-License-Identifier: MIT
#include "download_model.h"

namespace abp {

QString DownloadModel::stateName(DownloadInfo::State s)
{
    switch (s) {
    case DownloadInfo::Queued: return QStringLiteral("queued");
    case DownloadInfo::Downloading: return QStringLiteral("downloading");
    case DownloadInfo::Paused: return QStringLiteral("paused");
    case DownloadInfo::Done: return QStringLiteral("done");
    case DownloadInfo::Failed: return QStringLiteral("failed");
    }
    return {};
}

DownloadModel::DownloadModel(DownloadManager *manager, QObject *parent) : QAbstractListModel(parent), m_mgr(manager)
{
    m_ids = m_mgr->bookIds();
    connect(m_mgr, &DownloadManager::bookAdded, this, [this](const QString &id) {
        if (m_ids.contains(id)) return;
        beginInsertRows({}, m_ids.size(), m_ids.size());
        m_ids.append(id);
        endInsertRows();
        emit countChanged();
    });
    connect(m_mgr, &DownloadManager::bookRemoved, this, [this](const QString &id) {
        const int r = m_ids.indexOf(id);
        if (r < 0) return;
        beginRemoveRows({}, r, r);
        m_ids.removeAt(r);
        endRemoveRows();
        emit countChanged();
    });
    connect(m_mgr, &DownloadManager::bookChanged, this, [this](const QString &id) {
        const int r = m_ids.indexOf(id);
        if (r >= 0) emit dataChanged(index(r), index(r));
    });
}

int DownloadModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_ids.size(); }

QString DownloadModel::stateOf(const QString &bookId) const
{
    const DownloadInfo i = m_mgr->info(bookId);
    return i.valid ? stateName(i.state) : QString();
}

QVariant DownloadModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_ids.size()) return {};
    const DownloadInfo i = m_mgr->info(m_ids.at(index.row()));
    if (!i.valid) return {};
    switch (role) {
    case BookIdRole: return i.bookId;
    case TitleRole: return i.title;
    case AuthorRole: return i.author;
    case StateRole: return stateName(i.state);
    case ProgressRole: return i.progress;
    case BytesDoneRole: return i.bytesDone;
    case BytesTotalRole: return i.bytesTotal;
    case ErrorRole: return i.error;
    }
    return {};
}

QHash<int, QByteArray> DownloadModel::roleNames() const
{
    return {{BookIdRole, "bookId"}, {TitleRole, "title"}, {AuthorRole, "author"}, {StateRole, "state"},
            {ProgressRole, "progress"}, {BytesDoneRole, "bytesDone"}, {BytesTotalRole, "bytesTotal"}, {ErrorRole, "error"}};
}

} // namespace abp
