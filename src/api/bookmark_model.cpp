// SPDX-License-Identifier: MIT
#include "bookmark_model.h"

namespace abp {

BookmarkModel::BookmarkModel(AbsClient *client, QObject *parent) : QAbstractListModel(parent), m_client(client)
{
    if (m_client)
        connect(m_client, &AbsClient::bookmarksReady, this, [this](const QString &id, const QVector<Bookmark> &l) {
            if (id == m_bookId)
                setBookmarks(l);
        });
}

int BookmarkModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_list.size(); }

QVariant BookmarkModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_list.size())
        return {};
    const Bookmark &b = m_list.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole: return b.title;
    case TimeSecRole: return b.timeSec;
    case CreatedAtRole: return b.createdAt;
    }
    return {};
}

QHash<int, QByteArray> BookmarkModel::roleNames() const
{
    return {{TitleRole, "title"}, {TimeSecRole, "timeSec"}, {CreatedAtRole, "createdAt"}};
}

void BookmarkModel::setBookmarks(const QVector<Bookmark> &list)
{
    beginResetModel();
    m_list = list;
    endResetModel();
    emit countChanged();
}

void BookmarkModel::setBookId(const QString &id)
{
    if (id == m_bookId)
        return;
    m_bookId = id;
    setBookmarks(m_client && !id.isEmpty() ? m_client->bookmarksFor(id) : QVector<Bookmark>());
    emit bookIdChanged();
    reload();
}

void BookmarkModel::reload()
{
    if (m_client && !m_bookId.isEmpty())
        m_client->fetchBookmarks(m_bookId);
}

QString BookmarkModel::defaultTitle(double timeSec)
{
    const qint64 s = qint64(timeSec);
    return QStringLiteral("Bookmark at %1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
}

void BookmarkModel::add(const QString &title, double timeSec)
{
    if (m_client && !m_bookId.isEmpty())
        m_client->createBookmark(m_bookId, timeSec, title.trimmed().isEmpty() ? defaultTitle(timeSec) : title.trimmed());
}

void BookmarkModel::rename(int row, const QString &title)
{
    if (m_client && row >= 0 && row < m_list.size() && !title.trimmed().isEmpty())
        m_client->renameBookmark(m_bookId, m_list.at(row).timeSec, title.trimmed());
}

void BookmarkModel::remove(int row)
{
    if (m_client && row >= 0 && row < m_list.size())
        m_client->deleteBookmark(m_bookId, m_list.at(row).timeSec);
}

double BookmarkModel::timeAt(int row) const { return row >= 0 && row < m_list.size() ? m_list.at(row).timeSec : -1; }

QVariantMap BookmarkModel::get(int row) const
{
    if (row < 0 || row >= m_list.size())
        return {};
    const Bookmark &b = m_list.at(row);
    return {{QStringLiteral("title"), b.title}, {QStringLiteral("timeSec"), b.timeSec}, {QStringLiteral("createdAt"), b.createdAt}};
}

} // namespace abp
