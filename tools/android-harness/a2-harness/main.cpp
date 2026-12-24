// SPDX-License-Identifier: MIT
// THROWAWAY A2 harness. Headless Qt service: PlayerController + Media3AudioOutput + MediaSessionBridge +
// AndroidMediaSession against a fake backend. Commands are lines appended to <appdata>/cmd:
//   load <urlA> <secA> <urlB> <secB>   (two files, 3 chapters over the whole book)
//   play | pause | seek <sec> | skip <sec> | next | prev | rate <x> | vol <0..1> | ui <0|1> | status | quit
// Log tag ORIELA2. Stream urls are never logged (they carry a token).
#include "platform/android/platform_android.h"
#include "audio/playercontroller.h"
#include "audio/platform/mediasessionbridge.h"

#include <QCoreApplication>
#include <QFile>
#include <QStandardPaths>
#include <QTimer>
#include <android/log.h>

using namespace abp;

static void L(const QString &s) { __android_log_print(ANDROID_LOG_INFO, "ORIELA2", "%s", qPrintable(s)); }

class HarnessBackend : public IPlaybackBackend {
public:
    using IPlaybackBackend::IPlaybackBackend;
    PlaybackSession pending;
    void startSession(const QString &) override { QTimer::singleShot(0, this, [this] { emit sessionStarted(pending); }); }
    void syncSession(const QString &, double cur, double l) override { L(QString("sync cur=%1 listened=%2").arg(cur, 0, 'f', 1).arg(l, 0, 'f', 1)); }
    void closeSession(const QString &, double cur, double l) override { L(QString("close cur=%1 listened=%2").arg(cur, 0, 'f', 1).arg(l, 0, 'f', 1)); }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    L("harness main entered");
    QObject root;   // the media session finds the PlayerController among its siblings, like OrielCore's children
    auto *backend = new HarnessBackend(&root);
    PlayerController::Options o;
    o.autoPlayOnLoad = false;
    o.syncIntervalMs = 30000;
    IAudioOutput *output = android::createMedia3AudioOutput(&root);
    static int reports = 0;
    QObject::connect(output, &IAudioOutput::positionChanged, [](qint64) { ++reports; });
    auto *player = new PlayerController(backend, output, o, &root);
    IPlatformMediaSession *ms = createPlatformMediaSession(&root);
    if (!ms || !ms->start()) L("media session start FAILED");
    new MediaSessionBridge(player, ms, &root);

    QObject::connect(player, &PlayerController::playingChanged, [&] { L(QString("player playing=%1").arg(player->playing())); });
    QObject::connect(player, &PlayerController::bufferingChanged, [&] { L(QString("player buffering=%1").arg(player->buffering())); });
    QObject::connect(player, &PlayerController::chapterChanged, [&] { L(QString("player chapter=%1 %2").arg(player->chapterIndex()).arg(player->chapterTitle())); });
    QObject::connect(player, &PlayerController::errorChanged, [&] { L(QString("player error=%1").arg(player->error())); });
    QObject::connect(player, &PlayerController::bookFinished, [&] { L("player book finished"); });
    QObject::connect(player, &PlayerController::hasBookChanged, [&] { L(QString("player hasBook=%1").arg(player->hasBook())); });
    QObject::connect(ms, &IPlatformMediaSession::playRequested, [] { L("session playRequested"); });
    QObject::connect(ms, &IPlatformMediaSession::pauseRequested, [] { L("session pauseRequested"); });
    QObject::connect(ms, &IPlatformMediaSession::toggleRequested, [] { L("session toggleRequested"); });
    QObject::connect(ms, &IPlatformMediaSession::stopRequested, [] { L("session stopRequested"); });
    QObject::connect(ms, &IPlatformMediaSession::nextRequested, [] { L("session nextRequested"); });
    QObject::connect(ms, &IPlatformMediaSession::previousRequested, [] { L("session previousRequested"); });
    QObject::connect(ms, &IPlatformMediaSession::seekRequested, [](double s) { L(QString("session seekRequested %1").arg(s)); });
    QObject::connect(ms, &IPlatformMediaSession::seekByRequested, [](double s) { L(QString("session seekByRequested %1").arg(s)); });

    QTimer posLog;
    posLog.setInterval(5000);
    QObject::connect(&posLog, &QTimer::timeout, [&] {
        if (player->hasBook()) L(QString("tick pos=%1 playing=%2 buffering=%3 chapter=%4 reports=%5").arg(player->positionSec(), 0, 'f', 1)
                                     .arg(player->playing()).arg(player->buffering()).arg(player->chapterIndex()).arg(reports));
        reports = 0;
    });
    posLog.start();

    const QString cmdFile = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/cmd";
    QTimer poll;
    poll.setInterval(400);
    QObject::connect(&poll, &QTimer::timeout, [&] {
        QFile f(cmdFile);
        if (!f.exists() || !f.open(QIODevice::ReadWrite)) return;
        const QList<QByteArray> lines = f.readAll().split('\n');
        f.resize(0);
        f.close();
        for (const QByteArray &raw : lines) {
            const QStringList a = QString::fromUtf8(raw).trimmed().split(' ', Qt::SkipEmptyParts);
            if (a.isEmpty()) continue;
            L("cmd " + a[0]);
            if (a[0] == "load" && a.size() >= 5) {
                PlaybackSession s;
                s.sessionId = "harness";
                s.bookId = "harness-book";
                s.title = "A2 Harness Book";
                s.author = "Oriel Test";
                const double da = a[2].toDouble(), db = a[4].toDouble();
                s.tracks = {{0, 0, da, QUrl(a[1]), "audio/mpeg"}, {1, da, db, QUrl(a[3]), "audio/mpeg"}};
                s.durationSec = da + db;
                const double third = s.durationSec / 3;
                s.chapters = {{0, "Chapter One", 0, third}, {1, "Chapter Two", third, 2 * third}, {2, "Chapter Three", 2 * third, s.durationSec}};
                backend->pending = s;
                player->loadBook("harness-book");
            } else if (a[0] == "play") player->play();
            else if (a[0] == "pause") player->pause();
            else if (a[0] == "seek" && a.size() > 1) player->seek(a[1].toDouble());
            else if (a[0] == "skip" && a.size() > 1) player->skip(a[1].toDouble());
            else if (a[0] == "next") player->nextChapter();
            else if (a[0] == "prev") player->prevChapter();
            else if (a[0] == "rate" && a.size() > 1) player->setRate(a[1].toDouble());
            else if (a[0] == "vol" && a.size() > 1) player->setVolume(a[1].toDouble());
            else if (a[0] == "ui" && a.size() > 1) android::setUiClientVisible(a[1] == "1");
            else if (a[0] == "status")
                L(QString("status hasBook=%1 playing=%2 buffering=%3 pos=%4 chapter=%5 rate=%6 err=%7").arg(player->hasBook())
                      .arg(player->playing()).arg(player->buffering()).arg(player->positionSec(), 0, 'f', 1)
                      .arg(player->chapterIndex()).arg(player->rate()).arg(player->error()));
            else if (a[0] == "quit") { player->stop(); QTimer::singleShot(300, &app, &QCoreApplication::quit); }
        }
    });
    poll.start();
    L("harness ready, command file " + cmdFile);
    return app.exec();
}
