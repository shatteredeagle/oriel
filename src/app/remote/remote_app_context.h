// SPDX-License-Identifier: MIT
// The UI process of `oriel --remote` (and of the Android UI): the counterpart of AppContext when the core lives in another
// process. Publishes the same context properties (session, library, player, downloads, reader) backed by the CoreClient
// proxies, so qml/ runs unchanged, and wires the ebook reader to the replicated player (audio position for Read Along).
//
// What stays in this process: the reader (UI-only), and an AbsClient used for ebook reads and reading-position writes
// (ebooks only: never audio progress). It carries the token the core handed over and reports a 401 back instead of refreshing.
#pragma once
#include "api/abs_client.h"
#include "core_client.h"
#include "reader/reader_controller.h"
#include <QTimer>

class QQmlContext;

namespace abp::remote {

class RemoteAppContext : public QObject {
    Q_OBJECT
public:
    explicit RemoteAppContext(const CoreClient::Options &opts, QObject *parent = nullptr);
    CoreClient *client() const { return m_core; }
    ReaderController *reader() const { return m_reader; }
    AbsClient *abs() const { return m_abs; }
    void publish(QQmlContext *ctx);
    void start() { m_core->start(); }
private:
    void configureAbs();
    void syncChapters();
    CoreClient *m_core;
    AbsClient *m_abs;
    ReaderController *m_reader;
    QString m_openingEbook;
    // An ebook fetch the server refused with a 401 (the access token the core handed over had expired): this process cannot refresh,
    // so it waits for the core to renew it (reportUnauthorized -> new token) and asks once more, instead of showing an error.
    QString m_authWaiting, m_authRetried, m_authError, m_failedToken;
    QTimer m_authTimer;
};

} // namespace abp::remote
