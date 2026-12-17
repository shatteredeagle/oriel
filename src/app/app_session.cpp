// SPDX-License-Identifier: MIT
#include "app_session.h"

namespace abp {

LibrariesView::LibrariesView(LibraryListModel *src, QObject *parent) : QAbstractListModel(parent), m_src(src)
{
    // The source resets as a whole whenever the server list is (re)loaded.
    connect(src, &QAbstractItemModel::modelReset, this, [this] { beginResetModel(); endResetModel(); emit countChanged(); });
}

QVariant LibrariesView::data(const QModelIndex &index, int role) const
{
    if (!m_src || !index.isValid() || index.row() >= m_src->rowCount()) return {};
    const LibraryInfo l = m_src->at(index.row());
    return role == IdRole ? QVariant(l.id) : role == NameRole || role == Qt::DisplayRole ? QVariant(l.name) : QVariant();
}

QVariantMap LibrariesView::get(int row) const
{
    if (!m_src || row < 0 || row >= m_src->rowCount()) return {};
    const LibraryInfo l = m_src->at(row);
    return {{QStringLiteral("id"), l.id}, {QStringLiteral("name"), l.name}};
}

AppSession::AppSession(LibraryCatalog *catalog, QObject *parent, AbsClient *client, ITokenStore *store, QSettings *settings)
    : Session(parent, client, store, settings), m_catalog(catalog), m_view(catalog->libraries(), this)
{
    connect(catalog, &LibraryCatalog::currentChanged, this, &AppSession::currentLibraryChanged);
}

} // namespace abp
