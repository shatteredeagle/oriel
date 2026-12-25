// SPDX-License-Identifier: MIT
#include "library_catalog.h"
#include "book_merge.h"
#include <QDateTime>
#include <QUrlQuery>

namespace abp {

const QString LibraryCatalog::AllLibrariesId = QStringLiteral("all");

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
    m_persistTimer.setSingleShot(true);
    m_persistTimer.setInterval(10000);
    connect(&m_persistTimer, &QTimer::timeout, this, &LibraryCatalog::saveNow);
    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, [this] {
        if (!m_client || !m_client->hasToken()) return;   // signed out meanwhile
        qInfo("library: trying the load again (%d of %d)", m_retries, int(m_retryDelays.size()));
        startLoad(false);
    });
    connect(books, &QAbstractItemModel::dataChanged, this, &LibraryCatalog::persistSoon);   // live progress
    connect(client, &AbsClient::librariesReady, this, [this](const QVector<LibraryInfo> &all) {
        QVector<LibraryInfo> libs;       // podcast libraries are not supported by the player
        for (const LibraryInfo &l : all)
            if (l.mediaType == QLatin1String("book"))
                libs.push_back(l);
        m_real.clear();
        for (const LibraryInfo &l : libs)
            m_real << l.id;
        if (libs.size() > 1)             // with several libraries the default is the whole collection
            libs.prepend({AllLibrariesId, tr("All libraries"), QStringLiteral("book")});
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
        fetchCurrent();
    });
    connect(client, &AbsClient::itemsReady, this, [this](const QString &id, const QVector<BookSummary> &books) {
        if (!m_waiting.contains(id))
            return;                       // a slower response for a library we already left
        m_waiting.remove(id);
        m_got.insert(id, books);
        publish();                        // partial results show as soon as a library arrives
        if (!m_waiting.isEmpty())
            return;
        setLoading(false);
        setError({});
        m_retries = 0;
        if (m_fromCache) { m_fromCache = false; emit fromCacheChanged(); }
        saveNow();
        emit itemsLoaded(m_current, m_books ? m_books->totalCount() : 0);
    });
    connect(client, &AbsClient::requestFailed, this, [this](const QString &op, const QString &err, bool authFailed) {
        if (m_loading && (op == QLatin1String("libraries") || op == QLatin1String("items"))) {
            m_waiting.clear();
            setLoading(false);
            setError(err);
            if (!authFailed) retryLater();   // a refused token is the session's business (sign in again), not ours
        }
    });
}

bool LibraryCatalog::applyState(const CatalogState &st)
{
    m_real.clear();
    for (const LibraryInfo &l : st.libraries)
        if (l.id != AllLibrariesId) m_real << l.id;
    m_list.setLibraries(st.libraries);
    m_current = m_list.indexOfId(st.currentLibraryId) >= 0 ? st.currentLibraryId : st.libraries.first().id;
    QVector<BookSummary> books = st.books;
    // The file holds a reference, never the token. Before the session has set the server address there is no url to build
    // (a relative one ended up as qrc:/api/... in QML): none for now, refreshCoverUrls() fills them in at sign-in.
    const bool haveServer = m_client && !m_client->serverUrl().isEmpty();
    for (BookSummary &b : books)
        b.coverUrl = haveServer ? m_client->coverUrl(b.bookId) : QUrl();
    m_books->setBooks(books);
    return true;
}

bool LibraryCatalog::setPersistPath(const QString &path)
{
    m_persistPath = path;
    m_fromCache = false;
    if (path.isEmpty() || m_books->totalCount() > 0) return false;
    const auto st = loadCatalogFile(path);
    if (!st || st->libraries.isEmpty()) return false;
    applyState(*st);
    m_fromCache = true;
    emit fromCacheChanged();
    emit currentChanged();
    emit restoredFromDisk();
    return true;
}

void LibraryCatalog::resetForAccountChange()
{
    m_persistTimer.stop();
    m_retryTimer.stop();
    m_retries = 0;
    m_waiting.clear();
    m_got.clear();
    m_real.clear();
    m_list.setLibraries({});
    m_books->setBooks({});
    const bool hadCurrent = !m_current.isEmpty();
    m_current.clear();
    if (m_fromCache) { m_fromCache = false; emit fromCacheChanged(); }
    setLoading(false);
    if (hadCurrent) emit currentChanged();
}

bool LibraryCatalog::saveNow()
{
    m_persistTimer.stop();
    if (m_persistPath.isEmpty() || !m_persistWritable || m_loading) return false;
    if (m_current.isEmpty() || m_list.rowCount() == 0 || m_books->totalCount() == 0) return false;   // never overwrite a good file with nothing
    CatalogState st;
    for (int i = 0; i < m_list.rowCount(); ++i) st.libraries.push_back(m_list.at(i));
    st.currentLibraryId = m_current;
    st.books = m_books->allBooks();
    st.savedAt = QDateTime::currentMSecsSinceEpoch();
    if (!saveCatalogFile(m_persistPath, st)) return false;
    emit saved();
    return true;
}

void LibraryCatalog::persistSoon()
{
    if (m_persistPath.isEmpty() || !m_persistWritable) return;   // also while the books are the cached copy: progress made then must survive
    if (!m_persistTimer.isActive()) m_persistTimer.start();
}

QVector<SearchHit> LibraryCatalog::searchHits(const QString &query, int limit) const
{
    return searchBooks(m_books->allBooks(), query, limit);
}

QVariantList LibraryCatalog::search(const QString &query, int limit) const
{
    static const char *const names[] = {"title", "author", "series", "narrator", "mixed"};
    QVariantList out;
    const QVector<BookSummary> &all = m_books->allBooks();
    for (const SearchHit &h : searchHits(query, limit)) {
        const BookSummary &b = all.at(h.index);
        out.push_back(QVariantMap{{"bookId", b.bookId}, {"title", b.title}, {"author", b.author}, {"series", b.series},
                                  {"narrator", b.narrator}, {"score", h.score}, {"field", QString::fromLatin1(names[h.field])}});
    }
    return out;
}

void LibraryCatalog::fetchCurrent()
{
    m_got.clear();
    m_waiting.clear();
    const QStringList ids = m_current == AllLibrariesId ? m_real : QStringList{m_current};
    for (const QString &id : ids)
        m_waiting.insert(id);
    for (const QString &id : ids)
        m_client->fetchItems(id);
}

// Libraries in server order, so the merge input (and with it the pairing) does not depend on which answered first.
void LibraryCatalog::publish()
{
    QVector<BookSummary> all;
    const QStringList ids = m_current == AllLibrariesId ? m_real : QStringList{m_current};
    for (const QString &id : ids)
        all += m_got.value(id);
    m_books->setBooks(mergeEditions(all));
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

void LibraryCatalog::refresh() { startLoad(true); }

void LibraryCatalog::startLoad(bool userRequested)
{
    if (userRequested) {   // a new load gets the whole retry sequence again
        m_retryTimer.stop();
        m_retries = 0;
    }
    setLoading(true);
    setError({});
    m_client->fetchLibraries();
}

void LibraryCatalog::retryLater()
{
    if (m_retryTimer.isActive() || m_retries >= m_retryDelays.size()) return;
    const int delay = m_retryDelays.at(m_retries++);
    qInfo("library: the load failed (%s), trying again in %d ms", qPrintable(m_error), delay);
    m_retryTimer.start(delay);
}

void LibraryCatalog::refreshCoverUrls()
{
    if (!m_client || !m_books || m_client->serverUrl().isEmpty()) return;
    const bool token = m_client->hasToken();
    QVector<BookSummary> books = m_books->allBooks();
    bool changed = false;
    for (BookSummary &b : books) {
        if (!b.coverUrl.isRelative() && (!token || QUrlQuery(b.coverUrl).hasQueryItem(QStringLiteral("token")))) continue;
        b.coverUrl = m_client->coverUrl(b.bookId);
        changed = true;
    }
    if (changed) m_books->setBooks(books);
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
    m_retryTimer.stop();
    m_retries = 0;
    setLoading(true);
    setError({});
    fetchCurrent();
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
