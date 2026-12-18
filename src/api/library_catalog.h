// SPDX-License-Identifier: MIT
// Multi-library support: the list of book libraries on the server, the selected one, and loading its items into a LibraryModel.
#pragma once
#include "abs_client.h"
#include "library_model.h"
#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QSet>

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

    Q_INVOKABLE void refresh();                      // libraries, then the items of the current (or preferred, or first) one
    Q_INVOKABLE void selectLibrary(const QString &libraryId);
    Q_INVOKABLE void selectIndex(int row);
    Q_INVOKABLE void reloadItems();

signals:
    void currentChanged();
    void loadingChanged();
    void errorChanged();
    void preferredChanged();
    void itemsLoaded(const QString &libraryId, int count);

private:
    void fetchCurrent();                 // one fetch per library in scope; results are merged as they arrive
    void publish();
    void setLoading(bool l);
    void setError(const QString &e);

    QPointer<AbsClient> m_client;
    QPointer<LibraryModel> m_books;
    LibraryListModel m_list;
    QString m_current, m_preferred, m_error;
    bool m_loading = false;
    QStringList m_real;                          // ids of the real book libraries (not the "all" entry)
    QSet<QString> m_waiting;                     // libraries whose items are still in flight
    QHash<QString, QVector<BookSummary>> m_got;  // libraries already received for this load
};

} // namespace abp
