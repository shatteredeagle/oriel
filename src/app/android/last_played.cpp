// SPDX-License-Identifier: MIT
#include "last_played.h"
#include "audio/playercontroller.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

namespace abp {

QString LastPlayedTracker::filePath(const QString &dataDir) { return QDir(dataDir).filePath(QStringLiteral("lastplayed.json")); }

LastPlayedTracker::LastPlayedTracker(PlayerController *player, const QString &dataDir, bool writable, QObject *parent)
    : QObject(parent), m_player(player), m_dir(dataDir), m_writable(writable)
{
    m_cur = load(dataDir);
    m_timer.setInterval(kIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, [this] { flush(); });
    // Pause and stop write at once (the book is still loaded when playingChanged(false) fires); a new book too.
    connect(player, &PlayerController::playingChanged, this, [this] {
        if (m_player->playing()) m_timer.start(); else { m_timer.stop(); flush(); }
    });
    connect(player, &PlayerController::bookIdChanged, this, [this] { if (m_player->hasBook()) flush(); });
    if (m_player->playing()) m_timer.start();
}

void LastPlayedTracker::capture()
{
    if (!m_player->hasBook() || m_player->bookId().isEmpty()) return;
    m_cur.bookId = m_player->bookId();
    m_cur.title = m_player->title();
    m_cur.author = m_player->author();
    m_cur.positionSec = m_player->positionSec();
    m_cur.durationSec = m_player->durationSec();
    m_cur.savedAtMs = QDateTime::currentMSecsSinceEpoch();
}

void LastPlayedTracker::flush()
{
    if (!m_player->hasBook() || m_player->bookId().isEmpty()) return;   // never erase the record
    capture();
    write();
}

void LastPlayedTracker::record(const LastPlayedInfo &info)
{
    m_cur = info;
    if (m_cur.savedAtMs == 0) m_cur.savedAtMs = QDateTime::currentMSecsSinceEpoch();
    write();
}

void LastPlayedTracker::write()
{
    if (!m_writable || !m_cur.isValid()) return;
    QDir().mkpath(m_dir);
    QSaveFile f(filePath(m_dir));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"bookId", m_cur.bookId}, {"title", m_cur.title}, {"author", m_cur.author},
                                      {"positionSec", m_cur.positionSec}, {"durationSec", m_cur.durationSec},
                                      {"savedAt", double(m_cur.savedAtMs)}}).toJson(QJsonDocument::Compact));
    f.commit();
}

LastPlayedInfo LastPlayedTracker::load(const QString &dataDir)
{
    LastPlayedInfo best;
    {
        QFile f(filePath(dataDir));
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            best.bookId = o.value("bookId").toString();
            best.title = o.value("title").toString();
            best.author = o.value("author").toString();
            best.positionSec = o.value("positionSec").toDouble();
            best.durationSec = o.value("durationSec").toDouble();
            best.savedAtMs = qint64(o.value("savedAt").toDouble());
        }
    }
    QFile q(QDir(dataDir).filePath(QStringLiteral("downloads/audio-positions.json")));
    if (q.open(QIODevice::ReadOnly)) {
        const QJsonArray a = QJsonDocument::fromJson(q.readAll()).object().value("positions").toArray();
        for (const QJsonValue &v : a) {
            const QJsonObject o = v.toObject();
            const qint64 saved = qint64(o.value("savedAt").toDouble());
            if (o.value("id").toString().isEmpty() || (best.isValid() && saved <= best.savedAtMs)) continue;
            best.bookId = o.value("id").toString();
            best.title = o.value("title").toString();
            best.author = o.value("author").toString();
            best.positionSec = o.value("pos").toDouble();
            best.durationSec = o.value("dur").toDouble();
            best.savedAtMs = saved;
        }
    }
    return best;
}

} // namespace abp
