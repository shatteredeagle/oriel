// SPDX-License-Identifier: MIT
// CoreServer: hosts an existing OrielCore over a local socket (docs/mobile/ipc-protocol.md). Lives in the process that owns
// the core (the Android playback service; a `--core` process on the desktop). It
//   - mirrors the QML-visible properties of the player, session, downloads and catalog objects, the chapter, bookmark,
//     library-list and download-list models, and the book list, to every connected UI client as change notifications;
//   - accepts a whitelisted set of commands (play, seek, sleep timer, bookmarks, downloads, sign in/out, library refresh);
//   - pushes positionSec (and download progress) at 4 Hz, and only while a client reports itself visible;
//   - hands the auth token to a client on request only (never inside pushed state) and turns a client's 401 report into
//     a refresh by the core, which stays the single writer: no message can make the core write audio progress.
#pragma once
#include "oriel_core.h"
#include "protocol.h"
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QElapsedTimer>
#include <QLocalServer>
#include <QSet>
#include <QTimer>
#include <QVector>

class QLocalSocket;
class QAbstractItemModel;

namespace abp::remote {

class CoreServer : public QObject {
    Q_OBJECT
public:
    explicit CoreServer(OrielCore *core, QObject *parent = nullptr);
    ~CoreServer() override;

    // Starts accepting UI clients; removes a stale socket file. False (see errorString) when the name is taken by a live core.
    bool listen(const QString &name = defaultSocketName());
    void close();
    QString serverName() const { return m_server.fullServerName(); }
    QString errorString() const { return m_server.errorString(); }
    quint64 epoch() const { return m_epoch; }          // random per CoreServer: a changed epoch tells a client the core restarted

    int clientCount() const;
    bool anyClientVisible() const;
    // Test hooks. positionFrames: frames sent that carried positionSec; rejected: commands refused (not whitelisted, bad args).
    int positionFrames() const { return m_positionFrames; }
    int rejectedCommands() const { return m_rejected; }

signals:
    void clientConnected();
    void clientDisconnected();
    void visibilityChanged(bool anyVisible);
    void unauthorizedReported();                       // a UI client got a 401 and told the core
    void versionRejected(int clientProto, int clientMinProto);

private slots:
    void scheduleFlush();

private:
    struct Peer;
    struct PropMirror {
        QString name;
        QObject *obj = nullptr;
        QStringList props;                             // QML-visible properties mirrored
        QSet<QString> hot;                             // pushed at 4 Hz while visible only
        QSet<QString> commands;                        // invokable names a client may call
        QSet<QString> writable;                        // properties a client may set
    };
    struct Rows { QStringList roles; QVector<QJsonArray> rows; };
    struct ModelMirror {
        QString name;
        QAbstractItemModel *model = nullptr;
        bool hot = false;                              // sent only while visible, at 4 Hz
        bool dirty = true;
        Rows cache;
    };

    void setupMirrors();
    void watch(QObject *obj, const QStringList &props);
    void onNewConnection();
    void onReadyRead(Peer *p);
    void onMessage(Peer *p, const QJsonObject &m);
    void onHello(Peer *p, const QJsonObject &m);
    void onCall(Peer *p, const QJsonObject &m);
    void playWhenLoaded(const QString &bookId);
    void drop(Peer *p);
    void send(Peer *p, const QJsonObject &m);
    void flush();
    void flushPeer(Peer *p, qint64 now, bool &hotPending);
    void sendBooks(Peer *p);
    Rows readRows(const ModelMirror &m) const;
    QJsonValue readProp(QObject *o, const QString &prop) const;
    void broadcast(const QJsonObject &m);
    void noteTokenChanged();
    QString accessKey() const;

    OrielCore *m_core;
    QLocalServer m_server;
    QVector<PropMirror> m_objs;
    QVector<ModelMirror> m_models;
    QVector<Peer *> m_peers;
    QHash<QObject *, QSet<int>> m_wired;               // signals already connected per object (a notify signal covers many props)
    QTimer m_hotTimer;
    QElapsedTimer m_clock;
    QVector<QJsonObject> m_books;                      // the unfiltered book list as last read, token stripped
    bool m_booksDirty = true;
    bool m_flushQueued = false;
    bool m_wasVisible = false;
    quint64 m_epoch;
    int m_positionFrames = 0;
    int m_rejected = 0;
    QByteArray m_lastTokenHash;
};

} // namespace abp::remote
