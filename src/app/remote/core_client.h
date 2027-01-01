// SPDX-License-Identifier: MIT
// CoreClient: the UI process's side of the core IPC (docs/mobile/ipc-protocol.md). Owns proxy objects with the same
// QML-visible properties, invokables and model roles as the in-process objects (PlayerController, AppSession,
// DownloadsController, LibraryModel), so qml/ runs against them unchanged:
//   player     -> RemotePlayer      (properties pushed by the core; commands forwarded; position only while visible)
//   session    -> RemoteSession     (login state, libraries list, sign in/out, selectLibrary)
//   library    -> a real LibraryModel fed with the core's book list (same rows, roles, sort/filter/search, invokables)
//   downloads  -> RemoteDownloads   (properties, list model, commands)
//   catalog    -> RemoteCatalog     (refresh, selectLibrary, search over the replicated books)
// The proxies keep their identity across reconnects. The UI never writes audio progress and never refreshes the token:
// it asks for the token (authToken) for cover URLs and reports a 401 (reportUnauthorized) for the core to handle.
#pragma once
#include "api/library_model.h"
#include "protocol.h"
#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QLocalSocket>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace abp::remote {

class CoreClient;

// A list model that mirrors a core-side model: role names come from the core, rows are arrays in role order.
class RowsModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    explicit RowsModel(const CoreClient *owner, QObject *parent = nullptr) : QAbstractListModel(parent), m_owner(owner) {}
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE double timeAt(int row) const { return get(row).value(QStringLiteral("timeSec")).toDouble(); }   // bookmarks
    Q_INVOKABLE int indexAt(double sec) const;                                                                  // chapters
    int indexOfRole(const QString &name) const { return m_roles.indexOf(name); }
    void reset(const QStringList &roles, const QJsonArray &rows);
    void update(const QJsonArray &changes);
    void clear() { reset(m_roles, {}); }
    void refreshUrls();                      // the token changed: cover URLs get it
signals:
    void countChanged();
private:
    QVariant cell(int row, int roleIdx) const;
    const CoreClient *m_owner;
    QStringList m_roles;
    QVector<QJsonArray> m_rows;
};

class ProxyBase : public QObject {
    Q_OBJECT
public:
    ProxyBase(CoreClient *c, const QString &name, QObject *parent = nullptr) : QObject(parent), m_client(c), m_name(name) {}
    void apply(const QJsonObject &props);    // changed properties from the core
    void resetState();                       // back to defaults, notifying
    virtual void tokenChanged() {}
protected:
    virtual void propsChanged(const QSet<QString> &props) = 0;
    bool call(const QString &method, const QJsonArray &args = {});
    bool setRemote(const QString &prop, const QJsonValue &v);
    QString str(const char *k) const { return m_p.value(QLatin1String(k)).toString(); }
    double num(const char *k) const { return m_p.value(QLatin1String(k)).toDouble(); }
    int integer(const char *k) const { return m_p.value(QLatin1String(k)).toInt(); }
    bool flag(const char *k) const { return m_p.value(QLatin1String(k)).toBool(); }
    static bool any(const QSet<QString> &s, std::initializer_list<const char *> keys)
    {
        for (const char *k : keys) if (s.contains(QLatin1String(k))) return true;
        return false;
    }
    CoreClient *m_client;
    QString m_name;
    QVariantMap m_p;
    friend class CoreClient;
};

class RemotePlayer : public ProxyBase {
    Q_OBJECT
    Q_PROPERTY(bool hasBook READ hasBook NOTIFY hasBookChanged)
    Q_PROPERTY(QString title READ title NOTIFY metadataChanged)
    Q_PROPERTY(QString author READ author NOTIFY metadataChanged)
    Q_PROPERTY(QString narrator READ narrator NOTIFY metadataChanged)
    Q_PROPERTY(QUrl coverUrl READ coverUrl NOTIFY metadataChanged)
    Q_PROPERTY(QString chapterTitle READ chapterTitle NOTIFY chapterChanged)
    Q_PROPERTY(int chapterIndex READ chapterIndex NOTIFY chapterChanged)
    Q_PROPERTY(int chapterCount READ chapterCount NOTIFY chaptersChanged)
    Q_PROPERTY(double positionSec READ positionSec NOTIFY positionChanged)
    Q_PROPERTY(double durationSec READ durationSec NOTIFY durationChanged)
    Q_PROPERTY(double chapterStartSec READ chapterStartSec NOTIFY chapterChanged)
    Q_PROPERTY(double chapterEndSec READ chapterEndSec NOTIFY chapterChanged)
    Q_PROPERTY(double rate READ rate NOTIFY rateChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(bool buffering READ buffering NOTIFY bufferingChanged)
    Q_PROPERTY(int sleepRemainingSec READ sleepRemainingSec NOTIFY sleepChanged)
    Q_PROPERTY(QAbstractItemModel *chapters READ chapters CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString bookId READ bookId NOTIFY bookIdChanged)
    Q_PROPERTY(double serverPositionSec READ serverPositionSec NOTIFY serverPositionChanged)   // see PlayerController
    Q_PROPERTY(QString serverDevice READ serverDevice NOTIFY serverPositionChanged)
    Q_PROPERTY(QAbstractItemModel *bookmarks READ bookmarks CONSTANT)
    Q_PROPERTY(int defaultSleepMinutes READ defaultSleepMinutes WRITE setDefaultSleepMinutes NOTIFY defaultSleepMinutesChanged)
    Q_PROPERTY(QString headsetMode READ headsetMode WRITE setHeadsetMode NOTIFY headsetModeChanged)
    Q_PROPERTY(int skipBackSec READ skipBackSec WRITE setSkipBackSec NOTIFY skipSecondsChanged)
    Q_PROPERTY(int skipForwardSec READ skipForwardSec WRITE setSkipForwardSec NOTIFY skipSecondsChanged)
    Q_PROPERTY(bool pauseOnUnplug READ pauseOnUnplug WRITE setPauseOnUnplug NOTIFY pauseOnUnplugChanged)
    Q_PROPERTY(double defaultRate READ defaultRate WRITE setDefaultRate NOTIFY defaultRateChanged)
    Q_PROPERTY(QString eqPreset READ eqPreset WRITE setEqPreset NOTIFY eqPresetChanged)   // see PlayerController
    Q_PROPERTY(QVariantList eqPresets READ eqPresets CONSTANT)
    Q_PROPERTY(bool eqSupported READ eqSupported NOTIFY eqPresetChanged)
public:
    RemotePlayer(CoreClient *c, QObject *parent = nullptr);
    bool hasBook() const { return flag("hasBook"); }
    QString title() const { return str("title"); }
    QString author() const { return str("author"); }
    QString narrator() const { return str("narrator"); }
    QUrl coverUrl() const;
    QString chapterTitle() const { return str("chapterTitle"); }
    int chapterIndex() const { return integer("chapterIndex"); }
    int chapterCount() const { return integer("chapterCount"); }
    double positionSec() const { return num("positionSec"); }
    double durationSec() const { return num("durationSec"); }
    double chapterStartSec() const { return num("chapterStartSec"); }
    double chapterEndSec() const { return num("chapterEndSec"); }
    double rate() const { return m_p.contains("rate") ? num("rate") : 1.0; }
    double volume() const { return m_p.contains("volume") ? num("volume") : 1.0; }
    bool muted() const { return flag("muted"); }
    bool playing() const { return flag("playing"); }
    bool buffering() const { return flag("buffering"); }
    int sleepRemainingSec() const { return integer("sleepRemainingSec"); }
    QAbstractItemModel *chapters() const;
    QString error() const { return str("error"); }
    QString notice() const { return str("notice"); }
    bool loading() const { return flag("loading"); }
    QString bookId() const { return str("bookId"); }
    double serverPositionSec() const { return m_p.contains("serverPositionSec") ? num("serverPositionSec") : -1.0; }
    QString serverDevice() const { return str("serverDevice"); }
    QAbstractItemModel *bookmarks() const;
    int defaultSleepMinutes() const { return m_p.contains("defaultSleepMinutes") ? integer("defaultSleepMinutes") : 30; }
    void setDefaultSleepMinutes(int m);
    QString headsetMode() const { return m_p.contains("headsetMode") ? str("headsetMode") : QStringLiteral("chapter"); }
    int skipBackSec() const { return m_p.contains("skipBackSec") ? integer("skipBackSec") : 15; }
    int skipForwardSec() const { return m_p.contains("skipForwardSec") ? integer("skipForwardSec") : 30; }
    bool pauseOnUnplug() const { return m_p.contains("pauseOnUnplug") ? flag("pauseOnUnplug") : true; }
    double defaultRate() const { return num("defaultRate"); }
    QString eqPreset() const { return m_p.contains("eqPreset") ? str("eqPreset") : QStringLiteral("off"); }
    QVariantList eqPresets() const;
    bool eqSupported() const { return flag("eqSupported"); }
    void setEqPreset(const QString &id);
    void setHeadsetMode(const QString &mode);
    void setSkipBackSec(int s);
    void setSkipForwardSec(int s);
    void setPauseOnUnplug(bool on);
    void setDefaultRate(double r);
    void setVolume(double v);
    void setMuted(bool m);

    Q_INVOKABLE void loadBook(const QString &bookId) { call("loadBook", {bookId}); }   // the core starts playing when it has loaded
    Q_INVOKABLE void loadBookParked(const QString &bookId) { call("loadBookParked", {bookId}); }   // loads and stays paused
    Q_INVOKABLE void adoptPosition(double sec) { call("adoptPosition", {sec}); }       // continue between listening and reading: silent, paused only
    Q_INVOKABLE void undoAdoption(double prevSec) { call("undoAdoption", {prevSec}); }
    Q_INVOKABLE void togglePlay() { call("togglePlay"); }
    Q_INVOKABLE void play() { call("play"); }
    Q_INVOKABLE void pause() { call("pause"); }
    Q_INVOKABLE void seek(double sec) { call("seek", {sec}); }
    Q_INVOKABLE void skip(double sec) { call("skip", {sec}); }
    Q_INVOKABLE void setRate(double r) { call("setRate", {r}); }
    Q_INVOKABLE void toggleMute() { call("toggleMute"); }
    Q_INVOKABLE void nextChapter() { call("nextChapter"); }
    Q_INVOKABLE void prevChapter() { call("prevChapter"); }
    Q_INVOKABLE void seekToChapter(int i) { call("seekToChapter", {i}); }
    Q_INVOKABLE void startSleep(int minutes) { call("startSleep", {minutes}); }
    Q_INVOKABLE void startSleepEndOfChapter() { call("startSleepEndOfChapter"); }
    Q_INVOKABLE void cancelSleep() { call("cancelSleep"); }
    Q_INVOKABLE void addBookmark() { call("addBookmark"); }
    Q_INVOKABLE void removeBookmark(int row) { call("removeBookmark", {row}); }
    Q_INVOKABLE void renameBookmark(int row, const QString &title) { call("renameBookmark", {row, title}); }
    Q_INVOKABLE void stop() { call("stop"); }

    void tokenChanged() override { emit metadataChanged(); }
signals:
    void hasBookChanged();
    void metadataChanged();
    void chapterChanged();
    void chaptersChanged();
    void positionChanged();
    void durationChanged();
    void rateChanged();
    void volumeChanged();
    void mutedChanged();
    void playingChanged();
    void bufferingChanged();
    void sleepChanged();
    void errorChanged();
    void noticeChanged();
    void loadingChanged();
    void bookIdChanged();
    void serverPositionChanged();
    void defaultSleepMinutesChanged();
    void headsetModeChanged();
    void skipSecondsChanged();
    void pauseOnUnplugChanged();
    void defaultRateChanged();
    void eqPresetChanged();
    void seeked(double sec);
    void bookFinished();
protected:
    void propsChanged(const QSet<QString> &s) override;
};

class RemoteSession : public ProxyBase {
    Q_OBJECT
    Q_PROPERTY(QString serverUrl READ serverUrl NOTIFY changed)
    Q_PROPERTY(QString username READ username NOTIFY changed)
    Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)       // the core's state has arrived: loggedIn is its answer, not the empty default
    Q_PROPERTY(QAbstractItemModel *libraries READ libraries CONSTANT)
    Q_PROPERTY(QString currentLibraryId READ currentLibraryId NOTIFY currentLibraryChanged)
    Q_PROPERTY(bool remoteAccessConfigured READ remoteAccessConfigured NOTIFY accessChanged)
    Q_PROPERTY(QString remoteAccessHint READ remoteAccessHint NOTIFY accessChanged)
    Q_PROPERTY(bool remoteAccessBlocked READ remoteAccessBlocked NOTIFY accessChanged)
    Q_PROPERTY(QString remoteAccessError READ remoteAccessError NOTIFY accessChanged)
    Q_PROPERTY(QString gatewayJson READ gatewayJson NOTIFY gatewayChanged)
    Q_PROPERTY(QString probeJson READ probeJson NOTIFY probeChanged)
public:
    RemoteSession(CoreClient *c, QObject *parent = nullptr);
    QString serverUrl() const { return str("serverUrl"); }
    QString username() const { return str("username"); }
    bool loggedIn() const { return flag("loggedIn"); }
    QString error() const { return str("error"); }
    bool busy() const { return flag("busy"); }
    bool ready() const;
    QAbstractItemModel *libraries() const;
    QString currentLibraryId() const { return str("currentLibraryId"); }
    Q_INVOKABLE void login(const QString &url, const QString &user, const QString &password) { call("login", {url, user, password}); }
    Q_INVOKABLE void logout() { call("logout"); }
    Q_INVOKABLE void restore() { call("restore"); }
    Q_INVOKABLE void cancelRestore() { call("cancelRestore"); }
    Q_INVOKABLE void selectLibrary(const QString &id) { call("selectLibrary", {id}); }
    bool remoteAccessConfigured() const { return flag("remoteAccessConfigured"); }
    QString remoteAccessHint() const { return str("remoteAccessHint"); }
    bool remoteAccessBlocked() const { return flag("remoteAccessBlocked"); }
    QString remoteAccessError() const { return str("remoteAccessError"); }
    Q_INVOKABLE void setRemoteAccess(const QString &idOrToken, const QString &secret = {}) { call("setRemoteAccess", {idOrToken, secret}); }
    Q_INVOKABLE void clearRemoteAccess() { call("clearRemoteAccess"); }
    QString gatewayJson() const { return str("gatewayJson"); }
    Q_INVOKABLE void gatewayRequestAccess(const QString &url) { call("gatewayRequestAccess", {url}); }
    Q_INVOKABLE void gatewayCancel() { call("gatewayCancel"); }
    Q_INVOKABLE void gatewayClaim(const QString &code) { call("gatewayClaim", {code}); }
    Q_INVOKABLE void gatewayForget() { call("gatewayForget"); }
    Q_INVOKABLE void gatewayRetry() { call("gatewayRetry"); }
    Q_INVOKABLE void gatewayRedeemInvite(const QString &url, const QString &token, const QString &password) { call("gatewayRedeemInvite", {url, token, password}); }
    Q_INVOKABLE void gatewayInvitePassword(const QString &password) { call("gatewayInvitePassword", {password}); }
    Q_INVOKABLE void gatewayInviteRetry() { call("gatewayInviteRetry"); }
    Q_INVOKABLE void gatewayRefetchCredentials() { call("gatewayRefetchCredentials"); }
    Q_INVOKABLE void gatewayApprove(const QString &linkOrId, const QString &code) { call("gatewayApprove", {linkOrId, code}); }
    Q_INVOKABLE void gatewayRefreshDevices() { call("gatewayRefreshDevices"); }
    Q_INVOKABLE void gatewayDeny(const QString &deviceId) { call("gatewayDeny", {deviceId}); }
    Q_INVOKABLE void gatewayRevoke(const QString &deviceId) { call("gatewayRevoke", {deviceId}); }
    QString probeJson() const { return str("probeJson"); }
    Q_INVOKABLE void probeServer(const QString &address) { call("probeServer", {address}); }
    Q_INVOKABLE void probeReset() { call("probeReset"); }
signals:
    void changed();
    void accessChanged();
    void gatewayChanged();
    void probeChanged();
    // Events from the core (its gateway manager): the UI process owns the ebook reader, so the profile and the ebook sync login travel here.
    void profileReceived(const QString &url, const QString &user, const QString &lanUrl, bool personal = false);
    void bookbridgeReceived(const QString &url, const QString &user, const QString &lanUrl, const QString &key);
    void currentLibraryChanged();
protected:
    void propsChanged(const QSet<QString> &s) override;
};

class RemoteDownloads : public ProxyBase {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *model READ model CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY revisionChanged)
    Q_PROPERTY(double totalBytes READ totalBytes NOTIFY revisionChanged)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY revisionChanged)
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(double cacheBytes READ cacheBytes NOTIFY cacheChanged)
    Q_PROPERTY(int cacheLimitMB READ cacheLimitMB WRITE setCacheLimitMB NOTIFY cacheChanged)
    Q_PROPERTY(double freeBytes READ freeBytes NOTIFY storageChanged)
    Q_PROPERTY(double deviceBytes READ deviceBytes NOTIFY storageChanged)
    Q_PROPERTY(bool wifiOnly READ wifiOnly WRITE setWifiOnly NOTIFY wifiOnlyChanged)
    Q_PROPERTY(bool waitingForWifi READ waitingForWifi NOTIFY waitingForWifiChanged)
public:
    RemoteDownloads(CoreClient *c, QObject *parent = nullptr);
    QAbstractItemModel *model() const;
    int count() const { return integer("count"); }
    double totalBytes() const { return num("totalBytes"); }
    int activeCount() const { return integer("activeCount"); }
    int revision() const { return integer("revision"); }
    double cacheBytes() const { return num("cacheBytes"); }
    int cacheLimitMB() const { return integer("cacheLimitMB"); }
    void setCacheLimitMB(int mb);
    double freeBytes() const { return num("freeBytes"); }
    double deviceBytes() const { return num("deviceBytes"); }
    bool wifiOnly() const { return m_p.contains("wifiOnly") ? flag("wifiOnly") : true; }
    void setWifiOnly(bool on);
    bool waitingForWifi() const { return flag("waitingForWifi"); }
    Q_INVOKABLE void download(const QString &bookId) { call("download", {bookId}); }
    Q_INVOKABLE void cancel(const QString &bookId) { call("cancel", {bookId}); }
    Q_INVOKABLE void pause(const QString &bookId) { call("pause", {bookId}); }
    Q_INVOKABLE void resume(const QString &bookId) { call("resume", {bookId}); }
    Q_INVOKABLE void pauseAll() { call("pauseAll"); }
    Q_INVOKABLE void retryFailed() { call("retryFailed"); }
    Q_INVOKABLE void remove(const QString &bookId) { call("remove", {bookId}); }
    Q_INVOKABLE void removeAll() { call("removeAll"); }
    Q_INVOKABLE void clearCache() { call("clearCache"); }
    Q_INVOKABLE QString stateOf(const QString &bookId) const;       // from the replicated list: "" when the book is not in it
    Q_INVOKABLE QString ebookKey(const QString &itemId) const;
signals:
    void revisionChanged();
    void cacheChanged();
    void storageChanged();
    void wifiOnlyChanged();
    void waitingForWifiChanged();
protected:
    void propsChanged(const QSet<QString> &s) override;
};

// The core's CrossFormatService: the setting, "which format moved last?" and the Undo bookkeeping (docs/sync.md).
class RemoteCross : public ProxyBase {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
public:
    RemoteCross(CoreClient *c, QObject *parent = nullptr);
    bool enabled() const { return !m_p.contains("enabled") || flag("enabled"); }
    void setEnabled(bool on);
    Q_INVOKABLE void resolve(const QString &bookId, const QString &tag) { call("resolve", {bookId, tag}); }
    Q_INVOKABLE void decline(const QString &bookId, const QString &winner) { call("decline", {bookId, winner}); }
    // The core asks this UI to convert an ebook position (the media buttons have no UI in the loop): answer with convertAnswer.
    Q_INVOKABLE void convertAnswer(const QString &tag, bool ok, double sec, const QString &chapter) { call("convertAnswer", {tag, ok, sec, chapter}); }
signals:
    void enabledChanged();
    void resolved(const QString &tag, const QVariantMap &result);
    void convertRequested(const QString &tag, const QString &bookId, const QString &cfi);
protected:
    void propsChanged(const QSet<QString> &s) override;
};

// The core's SyncNow (docs/sync.md): replicated state, and syncNow() as a command.
class RemoteSync : public ProxyBase {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(qint64 lastSyncedMs READ lastSyncedMs NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY changed)
    Q_PROPERTY(QVariantList heldQueues READ heldQueues NOTIFY changed)
public:
    RemoteSync(CoreClient *c, QObject *parent = nullptr);
    QString state() const { return m_p.contains("state") ? str("state") : QStringLiteral("idle"); }
    bool busy() const { return state() == QLatin1String("syncing"); }
    qint64 lastSyncedMs() const { return qint64(m_p.value("lastSyncedMs").toDouble()); }
    QString error() const { return str("error"); }
    int pendingCount() const { return m_p.value("pendingCount").toInt(); }
    QVariantList heldQueues() const { return m_p.value("heldQueues").toList(); }
    Q_INVOKABLE void refreshPending() {}   // the core re-counts by itself and replicates the number
    Q_INVOKABLE void syncNow();
signals:
    void changed();
protected:
    void propsChanged(const QSet<QString> &s) override;
};

// The core's CastController (docs/cast-design.md 5.6): replicated state, the device list as a model, and commands. A core without
// casting never sends any of it: `available` stays false and the UI hides the cast button.
class RemoteCast : public ProxyBase {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool discoveryAvailable READ discoveryAvailable NOTIFY changed)
    Q_PROPERTY(bool discovering READ discovering NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY changed)
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QAbstractItemModel *devices READ devices CONSTANT)
public:
    RemoteCast(CoreClient *c, QObject *parent = nullptr);
    bool available() const { return flag("available"); }
    bool discoveryAvailable() const { return flag("discoveryAvailable"); }
    bool discovering() const { return flag("discovering"); }
    QString state() const { return m_p.contains("state") ? str("state") : QStringLiteral("idle"); }
    QString deviceName() const { return str("deviceName"); }
    QString deviceId() const { return str("deviceId"); }
    QString error() const { return str("error"); }
    QAbstractItemModel *devices() const;
    Q_INVOKABLE void startDiscovery() { call("startDiscovery"); }
    Q_INVOKABLE void stopDiscovery() { call("stopDiscovery"); }
    Q_INVOKABLE void connectDevice(const QString &id) { call("connectDevice", {id}); }
    Q_INVOKABLE void connectHost(const QString &host) { call("connectHost", {host}); }
    Q_INVOKABLE void stopCasting() { call("stopCasting"); }
    Q_INVOKABLE void clearError() { call("clearError"); }
signals:
    void changed();
protected:
    void propsChanged(const QSet<QString> &) override { emit changed(); }
};

class RemoteCatalog : public ProxyBase {
    Q_OBJECT
    Q_PROPERTY(QString currentLibraryId READ currentLibraryId NOTIFY currentChanged)
    Q_PROPERTY(QString currentLibraryName READ currentLibraryName NOTIFY currentChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool fromCache READ fromCache NOTIFY fromCacheChanged)
    Q_PROPERTY(QString preferredLibraryId READ preferredLibraryId WRITE setPreferredLibraryId NOTIFY preferredChanged)
public:
    RemoteCatalog(CoreClient *c, QObject *parent = nullptr);
    QString currentLibraryId() const { return str("currentLibraryId"); }
    QString currentLibraryName() const { return str("currentLibraryName"); }
    int currentIndex() const { return m_p.contains("currentIndex") ? integer("currentIndex") : -1; }
    bool loading() const { return flag("loading"); }
    QString error() const { return str("error"); }
    bool fromCache() const { return flag("fromCache"); }
    QString preferredLibraryId() const { return str("preferredLibraryId"); }
    void setPreferredLibraryId(const QString &id) { setRemote("preferredLibraryId", id); }
    Q_INVOKABLE QVariantList search(const QString &query, int limit = 0) const;   // over the replicated books, same maps as LibraryCatalog::search
    Q_INVOKABLE void refresh() { call("refresh"); }
    Q_INVOKABLE void selectLibrary(const QString &id) { call("selectLibrary", {id}); }
    Q_INVOKABLE void selectIndex(int row) { call("selectIndex", {row}); }
    Q_INVOKABLE void reloadItems() { call("reloadItems"); }
signals:
    void currentChanged();
    void loadingChanged();
    void errorChanged();
    void fromCacheChanged();
    void preferredChanged();
protected:
    void propsChanged(const QSet<QString> &s) override;
};

class CoreClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ isConnected NOTIFY connectedChanged)
    Q_PROPERTY(bool incompatible READ isIncompatible NOTIFY connectedChanged)
public:
    struct Options {
        QString socketName;                 // empty: defaultSocketName()
        int protocol = kProtocol;           // overridable so tests can speak another version
        int minProtocol = kMinProtocol;
        int retryMs = 250;                  // reconnect delay, doubling up to maxRetryMs
        int maxRetryMs = 2000;
        bool visible = true;                // reported in hello; call setVisible(false) when the window goes to the background
        int pingMs = 5000;                  // while connected: ping this often (0 turns the watchdog off)
        int watchdogMs = 15000;             // no frame at all (not even a pong) for this long: the core is hung or frozen, drop the socket and reconnect
    };
    explicit CoreClient(QObject *parent = nullptr) : CoreClient(Options(), parent) {}
    explicit CoreClient(const Options &opts, QObject *parent = nullptr);
    ~CoreClient() override;

    RemotePlayer *player() const { return m_player; }
    RemoteSession *session() const { return m_session; }
    LibraryModel *library() const { return m_library; }
    RemoteDownloads *downloads() const { return m_downloads; }
    RemoteCatalog *catalog() const { return m_catalog; }
    RemoteCross *cross() const { return m_cross; }
    RemoteSync *sync() const { return m_sync; }
    RemoteCast *cast() const { return m_cast; }

    void start();                           // connect, and keep reconnecting until stop()
    void stop();
    bool isConnected() const { return m_synced; }    // connected, negotiated and the full state received
    bool isIncompatible() const { return m_incompatible; }
    int negotiatedProtocol() const { return m_proto; }
    QString coreEpoch() const { return m_epoch; }
    bool visible() const { return m_visible; }
    void setVisible(bool v);

    // The auth token for cover and media URLs: empty until the core answered (requestToken), never persisted.
    QString authToken() const { return m_token; }
    void requestToken();
    // The UI's request got a 401: tell the core, which refreshes (or drops) the token. The UI never refreshes it itself.
    void reportUnauthorized();

    // Used by the proxies.
    bool sendCall(const QString &obj, const QString &method, const QJsonArray &args);
    bool sendSet(const QString &obj, const QString &prop, const QJsonValue &v);
    RowsModel *model(const QString &name) const { return m_models.value(name); }
    bool sendRaw(const QJsonObject &m);     // tests

signals:
    void connectedChanged();
    void synced();                          // the full state of a (re)connection has arrived
    void coreUnresponsive();                // the watchdog dropped a silent connection (the owner may restart the core service)
    void coreRestarted();                   // reconnected to a core with a different epoch: state was reset
    void versionMismatch(int coreProto, int coreMinProto);
    void tokenReceived();
    void commandFailed(const QString &obj, const QString &method, const QString &error);
    void positionFramesSeen(int n);         // number of props frames that carried positionSec so far (tests)

private:
    void connectNow();
    void onConnected();
    void onReadyRead();
    void onDisconnected();
    void onMessage(const QJsonObject &m);
    void resetAll();
    void applyBooks(const QJsonObject &m);
    void rebuildLibrary();
    ProxyBase *proxy(const QString &name) const;

    Options m_opts;
    QLocalSocket m_sock;
    FrameDecoder m_dec;
    QTimer m_retry;
    QTimer m_watch;                         // ping + silence check (see Options::pingMs)
    QElapsedTimer m_lastRx;
    QElapsedTimer m_lastTick;               // when the watchdog last ran: a long gap means THIS process was frozen, not the core
    int m_delay;
    bool m_running = false, m_synced = false, m_incompatible = false, m_visible = true, m_welcomed = false;
    int m_proto = 0, m_nextId = 1, m_posFrames = 0;
    QString m_epoch, m_lastEpoch, m_token;
    struct DeferredSet { QString obj, prop; QJsonValue v; };
    QHash<QString, DeferredSet> m_deferredSets;   // "object.property" -> settings written while disconnected
    QHash<QString, QString> m_pendingCalls;     // id -> "object.method"
    RemotePlayer *m_player;
    RemoteSession *m_session;
    LibraryModel *m_library;
    RemoteDownloads *m_downloads;
    RemoteCatalog *m_catalog;
    RemoteCross *m_cross;
    RemoteSync *m_sync;
    RemoteCast *m_cast;
    QHash<QString, RowsModel *> m_models;
    QVector<BookSummary> m_books;               // as replicated, without tokens
    friend class RemotePlayer;
};

} // namespace abp::remote
