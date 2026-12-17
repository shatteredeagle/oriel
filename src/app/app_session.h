// SPDX-License-Identifier: MIT
// The `session` object QML sees: abp::Session (login state) plus the library switcher
// (`libraries` with roles id and name, `currentLibraryId`, `selectLibrary(id)`).
#pragma once
#include "api/library_catalog.h"
#include "api/session.h"
#include <QAbstractListModel>
#include <QVariantMap>

namespace abp {

// Read-only view of LibraryCatalog's list with the role names and ListModel-style helpers the UI uses.
class LibrariesView : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Roles { IdRole = Qt::UserRole + 1, NameRole };
    explicit LibrariesView(LibraryListModel *src, QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() || !m_src ? 0 : m_src->rowCount(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{IdRole, "id"}, {NameRole, "name"}}; }
    Q_INVOKABLE QVariantMap get(int row) const;
signals:
    void countChanged();
private:
    QPointer<LibraryListModel> m_src;
};

class AppSession : public Session {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *libraries READ libraries CONSTANT)
    Q_PROPERTY(QString currentLibraryId READ currentLibraryId NOTIFY currentLibraryChanged)
public:
    AppSession(LibraryCatalog *catalog, QObject *parent, AbsClient *client, ITokenStore *store, QSettings *settings);
    QAbstractItemModel *libraries() { return &m_view; }
    QString currentLibraryId() const { return m_catalog->currentLibraryId(); }
    Q_INVOKABLE void selectLibrary(const QString &id) { m_catalog->selectLibrary(id); }
signals:
    void currentLibraryChanged();
private:
    LibraryCatalog *m_catalog;
    LibrariesView m_view;
};

} // namespace abp
