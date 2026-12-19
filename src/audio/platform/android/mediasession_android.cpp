// SPDX-License-Identifier: MIT
#include "mediasession_android.h"
#include "jni_bridge.h"
#include "platform_android.h"

#include "api/chapter_model.h"
#include "audio/playercontroller.h"
#include "platform/mediasessionbridge.h"

#include <QJniEnvironment>
#include <QJniObject>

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
        case Command::CmdPlay: emit playRequested(); break;
        case Command::CmdPause: emit pauseRequested(); break;
        case Command::CmdToggle: emit toggleRequested(); break;
        case Command::CmdStop: emit stopRequested(); break;
        case Command::CmdNext: emit nextRequested(); break;
        case Command::CmdPrevious: emit previousRequested(); break;
        case Command::CmdSeekTo: emit seekRequested(arg); break;
        case Command::CmdSeekBy: emit seekByRequested(arg); break;
        default: break;
        }
    }, Qt::QueuedConnection);
    // The system (focus loss to another app, headphones unplugged) paused ExoPlayer: it is a pause for the controller too.
    connect(r, &detail::Relay::systemPause, this, [this](int) { emit pauseRequested(); }, Qt::QueuedConnection);
    started_ = true;
    if (!player_ && parent()) attachPlayer(parent()->findChild<PlayerController *>());
    return true;
}

void AndroidMediaSession::attachPlayer(PlayerController *player)
{
    if (!player || player_ == player) return;
    player_ = player;
    connect(player, &PlayerController::chaptersChanged, this, &AndroidMediaSession::pushChapters);
    connect(player, &PlayerController::hasBookChanged, this, &AndroidMediaSession::pushChapters);
    pushChapters();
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
