// SPDX-License-Identifier: MIT
#include "mediasession_android.h"
#include "jni_bridge.h"
#include "platform_android.h"

#include "api/chapter_model.h"
#include "audio/playercontroller.h"
#include "platform/mediasessionbridge.h"

#include <QJniEnvironment>
#include <QJniObject>
#include <QTimer>

namespace abp::android {

namespace {
constexpr const char *kSession = "org/oriel/SessionBridge";

QJniObject jstr(const QString &s) { return QJniObject::fromString(s); }
} // namespace

AndroidMediaSession::AndroidMediaSession(QObject *parent) : IPlatformMediaSession(parent) {}
AndroidMediaSession::~AndroidMediaSession() = default;

bool AndroidMediaSession::start()
{
    if (started_) return true;
    detail::Relay *r = detail::relay();
    using detail::Command;
    connect(r, &detail::Relay::command, this, [this](int cmd, double arg) {
        switch (cmd) {
        case Command::CmdPlay:
            // A Play with no book (a media button at a cold start, before the parked book has loaded) is not lost: play the
            // book that arrives next, once it has loaded (R3P-9). Pause, Stop and Toggle cancel it.
            if (player_ && !player_->hasBook()) { playWhenParked(); break; }
            emit playRequested(); break;
        case Command::CmdPause: cancelParkedPlay(); emit pauseRequested(); break;
        case Command::CmdToggle: cancelParkedPlay(); emit toggleRequested(); break;
        case Command::CmdStop: cancelParkedPlay(); emit stopRequested(); break;
        case Command::CmdNext: emit nextRequested(); break;
        case Command::CmdPrevious: emit previousRequested(); break;
        case Command::CmdSeekTo: emit seekRequested(arg); break;
        case Command::CmdSeekBy: emit seekByRequested(arg); break;
        case Command::CmdSetRate: if (player_) player_->setRate(arg); break;
        case Command::CmdSleep:   // > 0 minutes, < 0 end of chapter, 0 cancel
            if (!player_) break;
            if (arg > 0) player_->startSleep(int(arg));
            else if (arg < 0) player_->startSleepEndOfChapter();
            else player_->cancelSleep();
            break;
        case Command::CmdBookmark: if (player_) player_->addBookmark(); break;
        default: break;
        }
    }, Qt::QueuedConnection);
    // The system (focus loss to another app, headphones unplugged) paused ExoPlayer: it is a pause for the controller too.
    connect(r, &detail::Relay::systemPause, this, [this](int) { emit pauseRequested(); }, Qt::QueuedConnection);
    started_ = true;
    if (!player_ && parent()) attachPlayer(parent()->findChild<PlayerController *>());
    detail::replayPendingPlay();   // the receiver is connected now (a signal without one is dropped)
    return true;
}

void AndroidMediaSession::cancelParkedPlay()
{
    if (parkedPlay_) parkedPlay_->deleteLater();
    parkedPlay_ = nullptr;
}

void AndroidMediaSession::playWhenParked()
{
    cancelParkedPlay();
    auto *ctx = new QObject(this);
    parkedPlay_ = ctx;
    QPointer<PlayerController> p = player_;
    connect(p, &PlayerController::hasBookChanged, ctx, [this, p, ctx] {
        if (!p || !p->hasBook()) return;
        ctx->deleteLater();
        parkedPlay_ = nullptr;
        // hasBookChanged comes before the first file reaches the output: let the load finish (R3P-1).
        QTimer::singleShot(0, p, [this, p] { if (p && p->hasBook()) emit playRequested(); });
    });
    QTimer::singleShot(60000, ctx, [this, ctx] { if (parkedPlay_ == ctx) parkedPlay_ = nullptr; ctx->deleteLater(); });
}

void AndroidMediaSession::attachPlayer(PlayerController *player)
{
    if (!player || player_ == player) return;
    player_ = player;
    connect(player, &PlayerController::chaptersChanged, this, &AndroidMediaSession::pushChapters);
    connect(player, &PlayerController::hasBookChanged, this, &AndroidMediaSession::pushChapters);
    // Car extras: the book id (cover and browse-item match), the sleep timer label, errors and the end of the book.
    connect(player, &PlayerController::bookIdChanged, this, &AndroidMediaSession::pushBookId);
    connect(player, &PlayerController::sleepChanged, this, &AndroidMediaSession::pushSleep);
    connect(player, &PlayerController::errorChanged, this, &AndroidMediaSession::pushError);
    connect(player, &PlayerController::bookFinished, this, [] {
        QJniObject::callStaticMethod<void>(kSession, "setEnded", "(Z)V", jboolean(true));
    });
    connect(player, &PlayerController::playingChanged, this, [this] {
        if (player_ && player_->playing()) QJniObject::callStaticMethod<void>(kSession, "setEnded", "(Z)V", jboolean(false));
    });
    pushChapters();
    pushBookId();
    pushSleep();
    pushError();
}

void AndroidMediaSession::pushBookId()
{
    if (!player_) return;
    QJniObject::callStaticMethod<void>(kSession, "setBookId", "(Ljava/lang/String;)V", jstr(player_->bookId()).object<jstring>());
    QJniObject::callStaticMethod<void>(kSession, "setEnded", "(Z)V", jboolean(false));
}

void AndroidMediaSession::pushSleep()
{
    if (!player_) return;
    const int mode = !player_->sleepActive() ? 0 : player_->sleepEndOfChapter() ? 2 : 1;
    const int remaining = mode == 1 ? player_->sleepRemainingSec() : 0;
    // The countdown ticks every second; the car label only needs the minute.
    const int key = mode * 100000 + (remaining + 59) / 60;
    if (key == lastSleepKey_) return;
    lastSleepKey_ = key;
    QJniObject::callStaticMethod<void>(kSession, "setSleep", "(II)V", jint(mode), jint(remaining));
}

void AndroidMediaSession::pushError()
{
    if (!player_) return;
    QJniObject::callStaticMethod<void>(kSession, "setError", "(Ljava/lang/String;)V", jstr(player_->error()).object<jstring>());
}

void AndroidMediaSession::pushChapters()
{
    if (!player_) return;
    auto *model = qobject_cast<ChapterModel *>(player_->chapters());
    const QVector<Chapter> chapters = model ? model->chapters() : QVector<Chapter>();
    QJniEnvironment env;
    const jsize n = jsize(chapters.size());
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray titles = env->NewObjectArray(n, strCls, nullptr);
    jdoubleArray starts = env->NewDoubleArray(n);
    jdoubleArray ends = env->NewDoubleArray(n);
    for (jsize i = 0; i < n; ++i) {
        const QJniObject t = jstr(chapters[i].title);
        env->SetObjectArrayElement(titles, i, t.object<jstring>());
        const jdouble s = chapters[i].startSec, e = chapters[i].endSec;
        env->SetDoubleArrayRegion(starts, i, 1, &s);
        env->SetDoubleArrayRegion(ends, i, 1, &e);
    }
    QJniObject::callStaticMethod<void>(kSession, "setChapters", "([Ljava/lang/String;[D[D)V", titles, starts, ends);
    env->DeleteLocalRef(titles);
    env->DeleteLocalRef(starts);
    env->DeleteLocalRef(ends);
    env->DeleteLocalRef(strCls);
}

void AndroidMediaSession::updateMetadata(const MediaMetadata &m)
{
    // Art only from a local file, and only when it passes the same check the bridge applies. A token url is never sent.
    QString art;
    if (MediaSessionBridge::isSafeArtUrl(m.artUrl) && m.artUrl.isLocalFile()) art = m.artUrl.toLocalFile();
    QJniObject::callStaticMethod<void>(kSession, "setMetadata",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;DLjava/lang/String;)V",
        jstr(m.title).object<jstring>(), jstr(m.artist).object<jstring>(), jstr(m.album).object<jstring>(),
        jstr(m.chapterTitle).object<jstring>(), jdouble(m.durationSec), jstr(art).object<jstring>());
}

void AndroidMediaSession::updatePlayback(PlaybackStatus s, double rate)
{
    const jint st = s == PlaybackStatus::Playing ? 2 : s == PlaybackStatus::Paused ? 1 : 0;
    QJniObject::callStaticMethod<void>(kSession, "setPlayback", "(ID)V", st, jdouble(rate));
}

void AndroidMediaSession::updatePosition(double absSec)
{
    QJniObject::callStaticMethod<void>(kSession, "setPosition", "(D)V", jdouble(absSec));
}

void AndroidMediaSession::notifySeeked(double absSec)
{
    QJniObject::callStaticMethod<void>(kSession, "notifySeeked", "(D)V", jdouble(absSec));
}

void AndroidMediaSession::setCapabilities(bool canGoNext, bool canGoPrevious)
{
    QJniObject::callStaticMethod<void>(kSession, "setCapabilities", "(ZZ)V", jboolean(canGoNext), jboolean(canGoPrevious));
}

IPlatformMediaSession *createAndroidMediaSession(QObject *parent) { return new AndroidMediaSession(parent); }

void attachPlayerToSession(IPlatformMediaSession *session, PlayerController *player)
{
    if (auto *s = qobject_cast<AndroidMediaSession *>(session)) s->attachPlayer(player);
}

} // namespace abp::android
