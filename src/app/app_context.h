// SPDX-License-Identifier: MIT
// The QML-facing glue: owns one OrielCore (all backend objects, no QML) and adds what needs the UI side: the ebook
// reader and its wiring, and the context properties. main.cpp and the end-to-end test run the same wiring.
#pragma once
#include "oriel_core.h"
#include "reader/reader_controller.h"
#include <QObject>
#include <QSet>

class QQmlContext;

namespace abp {

using AppOptions = CoreOptions;

class AppContext : public QObject {
    Q_OBJECT
public:
    explicit AppContext(const AppOptions &opts = {}, QObject *parent = nullptr);
    ~AppContext() override;

    OrielCore *core() const { return m_core; }
    AbsClient *client() const { return m_core->client(); }
    AppSession *session() const { return m_core->session(); }
    LibraryModel *library() const { return m_core->library(); }
    LibraryCatalog *catalog() const { return m_core->catalog(); }
    CoverCache *covers() const { return m_core->covers(); }
    DownloadManager *downloadManager() const { return m_core->downloadManager(); }
    DownloadsController *downloads() const { return m_core->downloads(); }
    PlayerController *player() const { return m_core->player(); }
    ReaderController *reader() const { return m_reader; }
    EbookPendingStore *ebookPositions() const { return m_core->ebookPositions(); }
    // Uploads reading positions that could not be sent yet (also runs on sign-in and once a minute).
    void syncPendingEbookPositions() { m_core->syncPendingEbookPositions(); }

    // Context properties: session, library, player, downloads, reader.
    void publish(QQmlContext *ctx);
    // Final sync and session close; call before the event loop ends.
    void shutdown();

private:
    void setupReader(const AppOptions &o);
    void openLocalEbook(const QString &id, bool serverAnswered);

    OrielCore *m_core;
    ReaderController *m_reader = nullptr;
    QSet<QString> m_localOpens;               // ebooks opened from a download, waiting for the saved position
};

} // namespace abp
