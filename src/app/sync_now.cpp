// SPDX-License-Identifier: MIT
#include "sync_now.h"
#include "api/audio_sync.h"
#include "oriel_core.h"
#include "api/ebook_pending.h"
#include "api/finished_marks.h"
#include "api/audio_pending.h"
#include <QDateTime>

namespace abp {

SyncNow::SyncNow(OrielCore *core) : QObject(core), m_core(core)
{
    m_guard.setSingleShot(true);
    m_guard.setInterval(90000);   // requests have their own timeouts; this only keeps the button from sticking
    connect(&m_guard, &QTimer::timeout, this, [this] { if (busy()) fail(tr("The server did not answer in time.")); });

    m_pendingTimer.setInterval(3000);
    connect(&m_pendingTimer, &QTimer::timeout, this, &SyncNow::refreshPending);
    m_pendingTimer.start();

    connect(core->catalog(), &LibraryCatalog::itemsLoaded, this, [this] { if (busy()) { m_libDone = true; finishIfDone(); } });
    connect(core->catalog(), &LibraryCatalog::errorChanged, this, [this] {
        if (busy() && !m_libDone && !m_core->catalog()->error().isEmpty()) fail(m_core->catalog()->error());
    });
    connect(core->client(), &AbsClient::progressPulled, this, [this] {
        if (busy()) { m_pullDone = true; finishIfDone(); return; }
        // The core pulls on its own at start and on reconnect: that is a real sync of the progress, so the Settings line
        // shows its time instead of "not synced" until the first manual pass.
        m_last = QDateTime::currentMSecsSinceEpoch();
        emit changed();
    });
    connect(core->client(), &AbsClient::requestFailed, this, [this](const QString &op, const QString &err, bool) {
        if (busy() && op == QLatin1String("pull")) { m_pullFailed = true; fail(err); }
    });
    if (core->audioSync())
        connect(core->audioSync(), &AudioPositionSync::bookSettled, this, [this](const QString &id) {
            if (busy() && m_upWaiting.remove(id)) finishIfDone();
        });
}

void SyncNow::refreshPending()
{
    int n = 0;
    if (m_core->audioSync()) n += int(m_core->audioSync()->store()->dirtyIds().size());
    if (m_core->finishedMarks()) n += int(m_core->finishedMarks()->dirtyIds().size());
    if (m_core->ebookPositions()) n += int(m_core->ebookPositions()->dirtyIds().size());
    if (n == m_pendingCount) return;
    m_pendingCount = n;
    emit changed();
}

void SyncNow::setState(const QString &s, const QString &err)
{
    m_state = s;
    m_error = err;
    if (s != QLatin1String("syncing")) m_guard.stop();
    refreshPending();
    emit changed();
}

void SyncNow::fail(const QString &why)
{
    if (!busy()) return;
    qInfo("sync: sync now failed: %s", qPrintable(why));
    setState(QStringLiteral("error"), why.isEmpty() ? tr("Could not sync.") : why);
}

void SyncNow::syncNow()
{
    if (busy()) return;
    if (!m_core->isWriter() || !m_core->session()->loggedIn() || !m_core->client()->hasToken()) {
        setState(QStringLiteral("error"), tr("Sign in to sync."));
        return;
    }
    qInfo("sync: sync now");
    m_libDone = m_pullDone = m_pullFailed = false;
    m_upWaiting.clear();
    setState(QStringLiteral("syncing"));
    m_guard.start();
    // Push what is queued here first (each book settles whatever the outcome), then library and progress.
    if (m_core->audioSync()) {
        const QStringList dirty = m_core->audioSync()->store()->dirtyIds();
        for (const QString &id : dirty) m_upWaiting.insert(id);
        m_core->audioSync()->syncAll();
    }
    m_core->syncPendingEbookPositions();
    m_core->catchUp("manual");
    m_core->catalog()->refresh();
}

void SyncNow::finishIfDone()
{
    if (!busy() || !m_libDone || !m_pullDone || !m_upWaiting.isEmpty() || m_pullFailed) return;
    if (m_core->audioSync() && !m_core->audioSync()->store()->dirtyIds().isEmpty()) {
        fail(tr("Some listening progress could not be sent yet."));
        return;
    }
    m_last = QDateTime::currentMSecsSinceEpoch();
    setState(QStringLiteral("synced"));
}

} // namespace abp
