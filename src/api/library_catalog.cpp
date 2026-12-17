// SPDX-License-Identifier: MIT
#include "library_catalog.h"

namespace abp {

QVariant LibraryListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_libs.size())
        return {};
    const LibraryInfo &l = m_libs.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole: return l.name;
    case LibraryIdRole: return l.id;
    case MediaTypeRole: return l.mediaType;
    }
    return {};
}

QHash<int, QByteArray> LibraryListModel::roleNames() const
{
    return {{LibraryIdRole, "libraryId"}, {NameRole, "name"}, {MediaTypeRole, "mediaType"}};
}

void LibraryListModel::setLibraries(const QVector<LibraryInfo> &libs)
{
    beginResetModel();
    m_libs = libs;
    endResetModel();
}

int LibraryListModel::indexOfId(const QString &id) const
{
    for (int i = 0; i < m_libs.size(); ++i)
        if (m_libs.at(i).id == id)
            return i;
    return -1;
}

LibraryCatalog::LibraryCatalog(AbsClient *client, LibraryModel *books, QObject *parent)
    : QObject(parent), m_client(client), m_books(books)
{
    connect(client, &AbsClient::librariesReady, this, [this](const QVector<LibraryInfo> &all) {
        QVector<LibraryInfo> libs;       // podcast libraries are not supported by the player
        for (const LibraryInfo &l : all)
            if (l.mediaType == QLatin1String("book"))
                libs.push_back(l);
        m_list.setLibraries(libs);
        const QString before = m_current;
        if (m_list.indexOfId(m_current) < 0)
            m_current = m_list.indexOfId(m_preferred) >= 0 ? m_preferred : (libs.isEmpty() ? QString() : libs.first().id);
        if (m_current != before || m_loading)
            emit currentChanged();
        if (m_current.isEmpty()) {
            setLoading(false);
            setError(QStringLiteral("No book libraries on this server"));
            m_books->setBooks({});
            return;
        }
        m_client->fetchItems(m_current);
    });
    connect(client, &AbsClient::itemsReady, this, [this](const QString &id, const QVector<BookSummary> &books) {
        if (id != m_current)
            return;                       // a slower response for a library we already left
        m_books->setBooks(books);
        setLoading(false);
        setError({});
        emit itemsLoaded(id, books.size());
    });
    connect(client, &AbsClient::requestFailed, this, [this](const QString &op, const QString &err, bool) {
        if (m_loading && (op == QLatin1String("libraries") || op == QLatin1String("items"))) {
            setLoading(false);
            setError(err);
        }
    });
}

QString LibraryCatalog::currentLibraryName() const
{
    const int i = currentIndex();
    return i < 0 ? QString() : m_list.at(i).name;
}

void LibraryCatalog::setPreferredLibraryId(const QString &id)
{
    if (id == m_preferred)
        return;
    m_preferred = id;
    emit preferredChanged();
}

void LibraryCatalog::refresh()
{
    setLoading(true);
    setError({});
    m_client->fetchLibraries();
}

void LibraryCatalog::selectLibrary(const QString &id)
{
    if (m_list.indexOfId(id) < 0)
        return;
    const bool changed = id != m_current;
    m_current = id;
    m_preferred = id;
    emit preferredChanged();
    if (changed) {
        m_books->setBooks({});            // do not show the previous library's books while the new one loads
        emit currentChanged();
    }
    reloadItems();
}

void LibraryCatalog::selectIndex(int row)
{
    if (row >= 0 && row < m_list.rowCount())
        selectLibrary(m_list.at(row).id);
}

void LibraryCatalog::reloadItems()
{
    if (m_current.isEmpty())
        return refresh();
    setLoading(true);
    setError({});
    m_client->fetchItems(m_current);
}

void LibraryCatalog::setLoading(bool l)
{
    if (m_loading == l)
        return;
    m_loading = l;
    emit loadingChanged();
}

void LibraryCatalog::setError(const QString &e)
{
    if (m_error == e)
        return;
    m_error = e;
    emit errorChanged();
}

} // namespace abp
