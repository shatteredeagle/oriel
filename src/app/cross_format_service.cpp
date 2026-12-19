// SPDX-License-Identifier: MIT
#include "cross_format_service.h"
#include "api/abs_client.h"
#include <QDateTime>

namespace abp {

static const QString kEnabledKey = QStringLiteral("sync/continueBetweenFormats");

CrossFormatService::CrossFormatService(const QString &file, LibraryModel *library, AbsClient *client, QSettings *settings, QObject *parent)
    : QObject(parent), m_library(library), m_client(client), m_settings(settings)
{
    m_store = new CrossFormatStore(file, this);
    m_enabled = !m_settings || m_settings->value(kEnabledKey, true).toBool();
}

void CrossFormatService::setEnabled(bool on)
{
    if (on == m_enabled) return;
    m_enabled = on;
    if (m_settings) m_settings->setValue(kEnabledKey, on);
    emit enabledChanged();
}

QString CrossFormatService::entryFor(const QString &itemId, bool *isAudioItem, bool *isEbookItem) const
{
    if (isAudioItem) *isAudioItem = false;
    if (isEbookItem) *isEbookItem = false;
    if (itemId.isEmpty() || !m_library) return {};
    for (const BookSummary &b : m_library->allBooks()) {
        const bool a = b.hasAudio && b.bookId == itemId;
        const bool e = !b.ebookItemId.isEmpty() && b.ebookItemId == itemId;
        if (!a && !e) continue;
        if (!b.hasAudio) return {};                       // ebook only: nothing to continue between
        if (isAudioItem) *isAudioItem = a;
        if (isEbookItem) *isEbookItem = e;
        return b.bookId;
    }
    return {};
}

void CrossFormatService::observeRow(const QString &itemId, const BookProgress &bp)
{
    bool a = false, e = false;
    const QString id = entryFor(itemId, &a, &e);
    if (id.isEmpty()) return;
    const qint64 at = bp.lastUpdate > 0 ? bp.lastUpdate : QDateTime::currentMSecsSinceEpoch() + (m_client ? m_client->skewMs() : 0);
    if (a) m_store->observeAudio(id, bp.currentSec, at, bp.isFinished);
    if (e && !bp.ebookLocation.isEmpty()) m_store->observeEbook(id, bp.ebookLocation, at, bp.isFinished && !a);
}

void CrossFormatService::noteLocalAudio(const QString &audioId, double sec, bool finished)
{
    if (entryFor(audioId).isEmpty()) return;
    m_store->observeAudio(audioId, sec, QDateTime::currentMSecsSinceEpoch() + (m_client ? m_client->skewMs() : 0), finished);
}

void CrossFormatService::noteLocalEbook(const QString &ebookItemId, const QString &cfi, bool finished)
{
    bool e = false;
    const QString id = entryFor(ebookItemId, nullptr, &e);
    if (id.isEmpty() || !e) return;
    m_store->observeEbook(id, cfi, QDateTime::currentMSecsSinceEpoch() + (m_client ? m_client->skewMs() : 0), finished);
}

CrossResult CrossFormatService::resolveNow(const QString &bookId) const
{
    CrossResult none;
    if (!m_enabled) { none.reason = QStringLiteral("disabled"); return none; }
    bool merged = false;
    for (const BookSummary &b : m_library->allBooks())
        if (b.bookId == bookId) { merged = b.hasAudio && !b.ebookItemId.isEmpty() && b.ebookFormat.compare(QLatin1String("epub"), Qt::CaseInsensitive) == 0; break; }
    if (!merged) { none.reason = QStringLiteral("not-merged"); return none; }
    return CrossFormatPosition::decide(m_store->get(bookId), true);   // whether a word map exists is the converter's answer
}

void CrossFormatService::resolve(const QString &bookId, const QString &tag)
{
    const CrossResult r = resolveNow(bookId);
    qInfo("continue: resolve book=%s winner=%s convert=%d margin=%lld reason=%s", qPrintable(bookId), qPrintable(formatName(r.winner)), int(r.convert),
          static_cast<long long>(r.marginMs), qPrintable(r.reason));
    emit resolved(tag, r.toMap());
}

void CrossFormatService::decline(const QString &bookId, const QString &winner)
{
    m_store->decline(bookId, formatFromName(winner));
    qInfo("continue: declined book=%s winner=%s", qPrintable(bookId), qPrintable(winner));
}

} // namespace abp
