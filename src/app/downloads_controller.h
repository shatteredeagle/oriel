// SPDX-License-Identifier: MIT
// The `downloads` object the QML Downloads page, library menus and Settings talk to
// (shape from docs/contract-requests.md), over DownloadManager and CoverCache.
#pragma once
#include "api/cover_cache.h"
#include "downloads/download_manager.h"
#include <QAbstractListModel>
#include <QPointer>
#include <QSettings>
#include <QVariantMap>

namespace abp {

// Roles: bookId title author coverUrl sizeBytes progress(0..1) status("queued"|"downloading"|"done"|"failed"),
// itemId (the library item; differs from bookId for an ebook download), isEbook.
class DownloadsListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Roles { BookIdRole = Qt::UserRole + 1, TitleRole, AuthorRole, CoverUrlRole, SizeBytesRole, ProgressRole, StatusRole, ItemIdRole, IsEbookRole };
    DownloadsListModel(DownloadManager *mgr, AbsClient *client, QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_ids.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE QVariantMap get(int row) const;
    static QString statusName(DownloadInfo::State s);
signals:
    void countChanged();
private:
    QPointer<DownloadManager> m_mgr;
    QPointer<AbsClient> m_client;
    QStringList m_ids;
};

class DownloadsController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *model READ model CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY revisionChanged)
    Q_PROPERTY(double totalBytes READ totalBytes NOTIFY revisionChanged)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY revisionChanged)
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(double cacheBytes READ cacheBytes NOTIFY cacheChanged)
    Q_PROPERTY(int cacheLimitMB READ cacheLimitMB WRITE setCacheLimitMB NOTIFY cacheChanged)
public:
    DownloadsController(DownloadManager *mgr, AbsClient *client, CoverCache *covers, QSettings *settings,
                        QObject *parent = nullptr);

    QAbstractItemModel *model() { return &m_model; }
    int count() const { return m_model.rowCount(); }
    double totalBytes() const;
    int activeCount() const;
    int revision() const { return m_revision; }
    double cacheBytes() const { return m_covers ? double(m_covers->totalBytes()) : 0; }
    int cacheLimitMB() const { return m_covers ? int(m_covers->maxBytes() / (1024 * 1024)) : 0; }
    void setCacheLimitMB(int mb);

    Q_INVOKABLE void download(const QString &bookId);
    Q_INVOKABLE void cancel(const QString &bookId) { m_mgr->cancel(bookId); }
    Q_INVOKABLE void remove(const QString &bookId) { m_mgr->remove(bookId); }
    Q_INVOKABLE void removeAll();
    Q_INVOKABLE QString stateOf(const QString &bookId) const;   // "" when the book is not in the list
    // The download key of an item's ebook (pass it to download/cancel/remove/stateOf); the item's audio uses the plain id.
    Q_INVOKABLE QString ebookKey(const QString &itemId) const { return abp::ebookKey(itemId); }
    Q_INVOKABLE void clearCache();

    DownloadManager *manager() const { return m_mgr; }

signals:
    void revisionChanged();
    void cacheChanged();

private:
    QPointer<DownloadManager> m_mgr;
    QPointer<CoverCache> m_covers;
    QSettings *m_settings;
    DownloadsListModel m_model;
    int m_revision = 0;
};

} // namespace abp
