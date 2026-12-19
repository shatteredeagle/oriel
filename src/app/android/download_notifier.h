// SPDX-License-Identifier: MIT
// Tells the Android DownloadService (Java, foreground service type dataSync) what the download queue is doing, so the process
// stays in the foreground while books download and a progress notification with Pause and Cancel shows. The status maths and
// the throttling are plain Qt and build (and are tested) on a desktop; only the calls into Java are Android code.
#pragma once
#include "app/downloads_controller.h"
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <functional>

namespace abp {
class OrielCore;
}

namespace abp::android {

struct DownloadStatus {
    int active = 0;              // queued + downloading (+ waiting for a plan); paused, failed and done do not count
    QString title;               // the book being fetched (first downloading, else first queued)
    int percent = 0;             // bytes done / bytes total over the active books
    bool waitingWifi = false;    // held back by the Wi-Fi-only policy
    bool waitingNet = false;     // nothing transfers: every active book is backing off or stalled on the network
    bool operator==(const DownloadStatus &o) const
    { return active == o.active && title == o.title && percent == o.percent && waitingWifi == o.waitingWifi && waitingNet == o.waitingNet; }
};

DownloadStatus summarizeDownloads(const DownloadManager *mgr, bool waitingWifi);

// What a notifier tells the platform. The Android implementation calls Java; tests record.
struct DownloadSink {
    std::function<void(const DownloadStatus &)> update;                       // queue state changed (throttled)
    std::function<void(bool ok, const QString &title, const QString &msg)> result;   // one book finished or failed for good
};

class DownloadNotifier : public QObject {
    Q_OBJECT
public:
    DownloadNotifier(DownloadsController *c, DownloadSink sink, QObject *parent = nullptr, int throttleMs = 1000);
    const DownloadStatus &last() const { return m_last; }
    void flush();   // pushes now when something changed
private:
    void schedule();
    QPointer<DownloadsController> m_c;
    DownloadSink m_sink;
    DownloadStatus m_last;
    bool m_sent = false;
    QTimer m_timer;
};

#ifdef Q_OS_ANDROID
// Creates the notifier wired to org.oriel.DownloadService and registers its native command hook (Pause, Cancel).
void installDownloadNotifier(OrielCore *core);
#endif

} // namespace abp::android
