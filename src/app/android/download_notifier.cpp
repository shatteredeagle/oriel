// SPDX-License-Identifier: MIT
#include "download_notifier.h"
#include "app/oriel_core.h"
#include <QPointer>

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <android/log.h>
#endif

namespace abp::android {

DownloadStatus summarizeDownloads(const DownloadManager *mgr, bool waitingWifi)
{
    DownloadStatus s;
    s.waitingWifi = waitingWifi;
    qint64 done = 0, total = 0;
    bool anyDownloading = false;
    QString firstQueued;
    for (const QString &id : mgr->bookIds()) {
        const DownloadInfo i = mgr->info(id);
        if (i.state != DownloadInfo::Queued && i.state != DownloadInfo::Downloading) continue;
        ++s.active;
        done += i.bytesDone;
        total += i.bytesTotal;
        if (i.state == DownloadInfo::Downloading) {
            anyDownloading = true;
            if (s.title.isEmpty()) s.title = i.title;
        } else if (firstQueued.isEmpty()) {
            firstQueued = i.title;
        }
    }
    if (s.title.isEmpty()) s.title = firstQueued;
    s.percent = total > 0 ? int(qBound<qint64>(0LL, done * 100 / total, 100LL)) : 0;
    s.waitingNet = s.active > 0 && !anyDownloading && !waitingWifi;
    return s;
}

DownloadNotifier::DownloadNotifier(DownloadsController *c, DownloadSink sink, QObject *parent, int throttleMs)
    : QObject(parent), m_c(c), m_sink(std::move(sink))
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(throttleMs);
    connect(&m_timer, &QTimer::timeout, this, [this] { flush(); });
    connect(c, &DownloadsController::revisionChanged, this, [this] { schedule(); });
    connect(c, &DownloadsController::waitingForWifiChanged, this, [this] { schedule(); });
    DownloadManager *m = c->manager();
    connect(m, &DownloadManager::finished, this, [this, m](const QString &id) {
        if (m_sink.result) m_sink.result(true, m->info(id).title, {});
        flush();
    });
    connect(m, &DownloadManager::failed, this, [this, m](const QString &id, const QString &err) {
        if (m_sink.result) m_sink.result(false, m->info(id).title, err);
        flush();
    });
    schedule();
}

void DownloadNotifier::schedule()
{
    if (!m_timer.isActive()) m_timer.start();
}

void DownloadNotifier::flush()
{
    if (!m_c) return;
    const DownloadStatus s = summarizeDownloads(m_c->manager(), m_c->waitingForWifi());
    if (m_sent && s == m_last) return;
    // Nothing active and nothing was ever active: stay quiet (the service is not running).
    if (!m_sent && s.active == 0) { m_last = s; m_sent = true; return; }
    m_last = s;
    m_sent = true;
    if (m_sink.update) m_sink.update(s);
}

#ifdef Q_OS_ANDROID
namespace {
QPointer<DownloadsController> g_controller;

void logi(const QString &s) { __android_log_print(ANDROID_LOG_INFO, "OrielDownloads", "%s", qPrintable(s)); }

void nCommand(JNIEnv *, jclass, jint cmd)
{
    QPointer<DownloadsController> c = g_controller;
    if (!c) return;
    QMetaObject::invokeMethod(c, [c, cmd] {
        if (!c) return;
        if (cmd == 0) c->pauseAll(); else c->cancelActive();
    }, Qt::QueuedConnection);
}

void callUpdate(const DownloadStatus &s, bool wifiOnly)
{
    const QJniObject ctx = QNativeInterface::QAndroidApplication::context();
    if (!ctx.isValid()) return;
    QJniObject::callStaticMethod<void>("org/oriel/DownloadService", "update",
        "(Landroid/content/Context;ILjava/lang/String;IZZZ)V", ctx.object(), jint(s.active),
        QJniObject::fromString(s.title).object<jstring>(), jint(s.percent), jboolean(s.waitingWifi), jboolean(s.waitingNet), jboolean(wifiOnly));
    QJniEnvironment().checkAndClearExceptions();
}

void callResult(bool ok, const QString &title, const QString &msg)
{
    const QJniObject ctx = QNativeInterface::QAndroidApplication::context();
    if (!ctx.isValid()) return;
    QJniObject::callStaticMethod<void>("org/oriel/DownloadService", "result",
        "(Landroid/content/Context;ZLjava/lang/String;Ljava/lang/String;)V", ctx.object(), jboolean(ok),
        QJniObject::fromString(title).object<jstring>(), QJniObject::fromString(msg).object<jstring>());
    QJniEnvironment().checkAndClearExceptions();
}
} // namespace

void installDownloadNotifier(OrielCore *core)
{
    g_controller = core->downloads();
    static const JNINativeMethod methods[] = {{"nativeCommand", "(I)V", reinterpret_cast<void *>(nCommand)}};
    QJniEnvironment env;
    if (!env.registerNativeMethods("org/oriel/DownloadService", methods, 1)) qWarning("downloads: registering the DownloadService natives failed");
    DownloadSink sink;
    DownloadsController *dc = core->downloads();
    sink.update = [dc](const DownloadStatus &s) {
        logi(QStringLiteral("update active=%1 pct=%2 wifi=%3 net=%4 \"%5\"").arg(s.active).arg(s.percent).arg(s.waitingWifi).arg(s.waitingNet).arg(s.title));
        callUpdate(s, dc->wifiOnly());
    };
    sink.result = [](bool ok, const QString &title, const QString &msg) {
        logi(QStringLiteral("result ok=%1 \"%2\" %3").arg(ok).arg(title, msg));
        callResult(ok, title, msg);
    };
    new DownloadNotifier(core->downloads(), sink, core);
}
#endif

} // namespace abp::android
