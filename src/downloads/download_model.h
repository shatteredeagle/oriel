// SPDX-License-Identifier: MIT
// List model over DownloadManager for the Downloads page.
// Roles: bookId title author state(queued|downloading|paused|done|failed) progress(0..1) bytesDone bytesTotal error
#pragma once
#include "download_manager.h"
#include <QAbstractListModel>

namespace abp {

class DownloadModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Role { BookIdRole = Qt::UserRole + 1, TitleRole, AuthorRole, StateRole, ProgressRole, BytesDoneRole, BytesTotalRole, ErrorRole };
    explicit DownloadModel(DownloadManager *manager, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // For QML delegates.
    Q_INVOKABLE void enqueue(const QString &bookId) { m_mgr->enqueue(bookId); }
    Q_INVOKABLE void pause(const QString &bookId) { m_mgr->pause(bookId); }
    Q_INVOKABLE void resume(const QString &bookId) { m_mgr->resume(bookId); }
    Q_INVOKABLE void cancel(const QString &bookId) { m_mgr->cancel(bookId); }
    Q_INVOKABLE void remove(const QString &bookId) { m_mgr->remove(bookId); }
    Q_INVOKABLE bool isDownloaded(const QString &bookId) const { return m_mgr->isDownloaded(bookId); }
    Q_INVOKABLE QString stateOf(const QString &bookId) const;

    static QString stateName(DownloadInfo::State s);

signals:
    void countChanged();

private:
    void reset();
    DownloadManager *m_mgr;
    QStringList m_ids;
};

} // namespace abp
