// SPDX-License-Identifier: MIT
// Bookmarks of one book for the Now Playing view. Roles: title, timeSec, createdAt.
#pragma once
#include "abs_client.h"
#include <QAbstractListModel>
#include <QPointer>
#include <QVariantMap>

namespace abp {

class BookmarkModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString bookId READ bookId WRITE setBookId NOTIFY bookIdChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Roles { TitleRole = Qt::UserRole + 1, TimeSecRole, CreatedAtRole };
    explicit BookmarkModel(AbsClient *client = nullptr, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString bookId() const { return m_bookId; }
    void setBookId(const QString &id);           // shows the cached list at once, then refreshes from the server
    void setBookmarks(const QVector<Bookmark> &list);

    Q_INVOKABLE void reload();
    Q_INVOKABLE void add(const QString &title, double timeSec);   // empty title -> "Bookmark at h:mm:ss"
    Q_INVOKABLE void rename(int row, const QString &title);
    Q_INVOKABLE void remove(int row);
    Q_INVOKABLE double timeAt(int row) const;
    Q_INVOKABLE QVariantMap get(int row) const;   // {title, timeSec, createdAt}; empty when out of range (ListModel-style access from QML)
    static QString defaultTitle(double timeSec);

signals:
    void bookIdChanged();
    void countChanged();

private:
    QPointer<AbsClient> m_client;
    QString m_bookId;
    QVector<Bookmark> m_list;
};

} // namespace abp
