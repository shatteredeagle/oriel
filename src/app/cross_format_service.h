// SPDX-License-Identifier: MIT
// CrossFormatService: the core's side of "continue between listening and reading" (docs/sync.md, section "Listening and
// reading"). It watches every position that moves (server rows from the socket and pulls, listening and reading done here),
// keeps the per-format movement history (CrossFormatStore), and answers "which format moved last?" for a title.
// The UI side (qml/components/Continuity.qml) asks resolve(), converts the winner's position with the word map
// (ReaderController::convertPosition) and parks the other format there; it tells this service when the user undid it.
// Nothing here talks to the server or moves a player.
#pragma once
#include "api/cross_format.h"
#include "api/library_model.h"
#include "api/types.h"
#include <QHash>
#include <QObject>
#include <QSettings>
#include <functional>

namespace abp {

class AbsClient;
struct BookProgress;

class CrossFormatService : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)   // Settings: Continue between listening and reading
public:
    CrossFormatService(const QString &file, LibraryModel *library, AbsClient *client, QSettings *settings, QObject *parent = nullptr);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    CrossFormatStore *store() const { return m_store; }

    // The entry (merged title) an item id belongs to: its audio id, or "" when the id is no entry's audio or ebook item.
    QString entryFor(const QString &itemId, bool *isAudioItem = nullptr, bool *isEbookItem = nullptr) const;
    // A server row arrived (socket, pull). Counts as a move only when the position differs from the one seen before.
    void observeRow(const QString &itemId, const BookProgress &bp);
    // Positions reached on this device (listening that played, reading that turned a page).
    void noteLocalAudio(const QString &audioId, double sec, bool finished);
    void noteLocalEbook(const QString &ebookItemId, const QString &cfi, bool finished);

    // The decision for one title right now (pure data, no I/O).
    CrossResult resolveNow(const QString &bookId) const;

    // Converting an ebook position into an audio position FROM THE CORE, for the entry points that have no UI in the loop (the
    // notification, Bluetooth and car Play buttons). The word map and the EPUB live with the reader, not here, so whoever has
    // them registers a converter: it gets (tag, bookId, cfi), returns false when it cannot even try (no UI process connected),
    // and later answers with convertAnswer(tag, ok, sec, chapter). No converter, a refusal, or no answer in `timeoutMs` all end
    // in done(false, ...): the caller then plays from the audio position as before.
    using Converter = std::function<bool(const QString &tag, const QString &bookId, const QString &cfi)>;
    using ConvertDone = std::function<void(bool ok, double sec, const QString &chapter)>;
    void setConverter(Converter c) { m_converter = std::move(c); }
    bool hasConverter() const { return bool(m_converter); }
    void requestAudioPosition(const QString &bookId, const QString &cfi, ConvertDone done, int timeoutMs = 6000);

public slots:
    // Asynchronous in name only (the remote UI gets the answer as an event): emits resolved(tag, result).
    void resolve(const QString &bookId, const QString &tag);
    // The user undid an adoption of `winner` ("audio" | "ebook") for this title.
    void decline(const QString &bookId, const QString &winner);
    // The converter's answer (a UI process calls it over the IPC; tags that are not ours are ignored).
    void convertAnswer(const QString &tag, bool ok, double sec, const QString &chapter);

signals:
    void enabledChanged();
    void resolved(const QString &tag, const QVariantMap &result);

private:
    struct Pending { ConvertDone done; };
    void finishConversion(const QString &tag, bool ok, double sec, const QString &chapter);
    Converter m_converter;
    QHash<QString, Pending> m_pending;
    quint64 m_seq = 0;
    LibraryModel *m_library;
    AbsClient *m_client;
    QSettings *m_settings;
    CrossFormatStore *m_store;
    bool m_enabled = true;
};

} // namespace abp
