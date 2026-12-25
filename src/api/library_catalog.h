// SPDX-License-Identifier: MIT
// Multi-library support: the list of book libraries on the server, the selected one, and loading its items into a LibraryModel.
#pragma once
#include "abs_client.h"
#include "catalog_search.h"
#include "library_model.h"
#include "catalog_store.h"
#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVariantList>

namespace abp {

class LibraryListModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles { LibraryIdRole = Qt::UserRole + 1, NameRole, MediaTypeRole };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_libs.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void setLibraries(const QVector<LibraryInfo> &libs);
    int indexOfId(const QString &id) const;
    LibraryInfo at(int row) const { return m_libs.value(row); }
private:
    QVector<LibraryInfo> m_libs;
};

class LibraryCatalog : public QObject {
    Q_OBJECT
    Q_PROPERTY(abp::LibraryListModel *libraries READ libraries CONSTANT)
    Q_PROPERTY(QString currentLibraryId READ currentLibraryId NOTIFY currentChanged)
    Q_PROPERTY(QString currentLibraryName READ currentLibraryName NOTIFY currentChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool fromCache READ fromCache NOTIFY fromCacheChanged)
    Q_PROPERTY(QString preferredLibraryId READ preferredLibraryId WRITE setPreferredLibraryId NOTIFY preferredChanged)
public:
    // Pseudo library id: the items of every book library, merged into one entry per title (shown when there are 2+).
    static const QString AllLibrariesId;
    // `books` receives the items of the selected library, or of all of them (setBooks). Both pointers must outlive the catalog.
    LibraryCatalog(AbsClient *client, LibraryModel *books, QObject *parent = nullptr);

    LibraryListModel *libraries() { return &m_list; }
    QString currentLibraryId() const { return m_current; }
    QString currentLibraryName() const;
    int currentIndex() const { return m_list.indexOfId(m_current); }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    QString preferredLibraryId() const { return m_preferred; }
    void setPreferredLibraryId(const QString &id);   // the app stores the last choice; used on the next refresh()

    // Disk copy of the merged library (JSON). Set once, before the first refresh: a valid file is loaded at once (the
    // libraries, the current one and its books, with covers rebuilt from the client), so a browse tree can be served
    // before the network answers. A finished load replaces the file atomically; a corrupt or foreign file is ignored.
    // Empty path: no persistence (the default). Returns true when a file was loaded.
    bool setPersistPath(const QString &path);
    QString persistPath() const { return m_persistPath; }
    // Only the single writer (OrielCore) may touch the file; a read-only catalog still loads it. Default true.
    void setPersistWritable(bool w) { m_persistWritable = w; }
    bool fromCache() const { return m_fromCache; }   // the books shown came from disk and no refresh has completed yet
    // The signed-in account changed: forget libraries and books (memory only; the file is the caller's business). A later
    // setPersistPath() loads whatever file now sits at the path.
    void resetForAccountChange();
    bool saveNow();                               // writes the current state; false when disabled, read-only or on failure

    // Ranked matches over the whole loaded library (see searchBooks); at most `limit` (<= 0: all). Each map has
    // bookId, title, author, series, narrator, score, field ("title"|"author"|"series"|"narrator"|"mixed").
    Q_INVOKABLE QVariantList search(const QString &query, int limit = 0) const;
    QVector<SearchHit> searchHits(const QString &query, int limit = 0) const;

    Q_INVOKABLE void refresh();                      // libraries, then the items of the current (or preferred, or first) one
    Q_INVOKABLE void selectLibrary(const QString &libraryId);
    Q_INVOKABLE void selectIndex(int row);
    Q_INVOKABLE void reloadItems();

    // A load that failed for a reason other than the credentials (timeout, 5xx, a dropped or reused connection) is tried
    // again on its own after each of these delays, so one bad answer at start-up never leaves an empty library behind.
    // A new load (refresh, another library, an account change) starts the sequence over. Tests shorten it.
    void setRetryDelays(const QList<int> &ms) { m_retryDelays = ms; }
    bool retryPending() const { return m_retryTimer.isActive(); }
    // Rebuilds every book's cover url from the client: a library restored from disk before the server address was known
    // has relative urls (QML resolved them against qrc:). Called when the session is signed in. No-op when none changed.
    void refreshCoverUrls();

signals:
    void currentChanged();
    void loadingChanged();
    void errorChanged();
    void preferredChanged();
    void itemsLoaded(const QString &libraryId, int count);
    void fromCacheChanged();
    void restoredFromDisk();             // setPersistPath loaded a file
    void saved();                        // the file was (re)written

private:
    void fetchCurrent();                 // one fetch per library in scope; results are merged as they arrive
    void startLoad(bool userRequested);  // refresh() or reloadItems(): libraries first when none are known
    void retryLater();
    void publish();
    void setLoading(bool l);
    void setError(const QString &e);

    void persistSoon();
    bool applyState(const CatalogState &st);

    QPointer<AbsClient> m_client;
    QString m_persistPath;
    bool m_persistWritable = true;
    bool m_fromCache = false;
    QTimer m_persistTimer;
    QPointer<LibraryModel> m_books;
    LibraryListModel m_list;
    QString m_current, m_preferred, m_error;
    bool m_loading = false;
    QStringList m_real;                          // ids of the real book libraries (not the "all" entry)
    QSet<QString> m_waiting;                     // libraries whose items are still in flight
    QHash<QString, QVector<BookSummary>> m_got;  // libraries already received for this load
    QTimer m_retryTimer;
    QList<int> m_retryDelays{2000, 5000, 15000};
    int m_retries = 0;                           // automatic retries used by the current load
};

} // namespace abp
