// SPDX-License-Identifier: MIT
// The `downloads` object the QML Downloads page, library menus and Settings talk to
// (shape from docs/contract-requests.md), over DownloadManager and CoverCache.
#pragma once
#include "api/cover_cache.h"
#include "downloads/download_manager.h"
#include "network_monitor.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QAbstractListModel>
#include <QPointer>
#include <QSettings>
#include <QVariantMap>

namespace abp {

// Roles: bookId title author coverUrl sizeBytes progress(0..1) status("queued"|"downloading"|"paused"|"done"|"failed"), error (text, failed or retrying),
// itemId (the library item; differs from bookId for an ebook download), isEbook.
class DownloadsListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Roles { BookIdRole = Qt::UserRole + 1, TitleRole, AuthorRole, CoverUrlRole, SizeBytesRole, ProgressRole, StatusRole, ItemIdRole, IsEbookRole, ErrorRole };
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
    // Device storage of the volume the downloads live on (bytes; refreshed at most every 2 s; 0 when unknown), for the phone's storage bar.
    Q_PROPERTY(double freeBytes READ freeBytes NOTIFY storageChanged)
    Q_PROPERTY(double deviceBytes READ deviceBytes NOTIFY storageChanged)
    // Wi-Fi-only policy: with wifiOnly on, downloads wait while the network is metered. waitingForWifi is true while that
    // holds something back (a queued or interrupted download). Persisted as "downloads/wifiOnly" (default true; the desktop
    // network is never metered, so the default changes nothing there).
    Q_PROPERTY(bool wifiOnly READ wifiOnly WRITE setWifiOnly NOTIFY wifiOnlyChanged)
    Q_PROPERTY(bool waitingForWifi READ waitingForWifi NOTIFY waitingForWifiChanged)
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
    double freeBytes() const { refreshStorage(); return m_free; }
    double deviceBytes() const { refreshStorage(); return m_device; }
    bool wifiOnly() const { return m_wifiOnly; }
    void setWifiOnly(bool on);
    bool waitingForWifi() const { return m_waiting; }
    // The network monitor behind the policy; the controller does not own it. Null (the default) means unmetered.
    void setNetworkMonitor(INetworkMonitor *m);
    INetworkMonitor *networkMonitor() const { return m_net; }

    Q_INVOKABLE void download(const QString &bookId);
    Q_INVOKABLE void cancel(const QString &bookId) { m_mgr->cancel(bookId); }
    Q_INVOKABLE void pause(const QString &bookId) { m_mgr->pause(bookId); }
    Q_INVOKABLE void resume(const QString &bookId) { m_mgr->resume(bookId); }
    Q_INVOKABLE void pauseAll();
    Q_INVOKABLE void cancelActive();                 // deletes every queued or downloading book (the notification's Cancel); finished books stay
    Q_INVOKABLE void retryFailed();                  // every failed book is queued again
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
    void storageChanged();
    void wifiOnlyChanged();
    void waitingForWifiChanged();

private:
    void applyPolicy();
    void refreshStorage() const;
    QPointer<DownloadManager> m_mgr;
    QPointer<CoverCache> m_covers;
    QSettings *m_settings;
    DownloadsListModel m_model;
    int m_revision = 0;
    QPointer<INetworkMonitor> m_net;
    bool m_wifiOnly = true, m_waiting = false;
    QTimer m_netPoll;
    QTimer m_bumpTimer;
    bool m_bumpPending = false;
    mutable QElapsedTimer m_storageAge;
    mutable double m_free = 0, m_device = 0;
};

} // namespace abp
