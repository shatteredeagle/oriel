// SPDX-License-Identifier: MIT
// THROWAWAY A2 harness. The only Qt code path is the headless service; the launcher is plain Java. Command hooks for the
// on-device tests: the service polls <files>/a2-cmd.txt once a second (one command per file, deleted when read) and writes
// the answer to the log (tag ORIELA2C). Commands: status | record <bookId> <positionSec> | exit.
#include "app/android/core_host.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <android/log.h>
#include <malloc.h>

static void L(const QString &s) { __android_log_print(ANDROID_LOG_INFO, "ORIELA2C", "%s", qPrintable(s)); }

static long rssKb()
{
    QFile f("/proc/self/status");
    if (!f.open(QIODevice::ReadOnly)) return -1;
    for (const QByteArray &l : f.readAll().split('\n'))
        if (l.startsWith("VmRSS:")) return l.mid(6).trimmed().split(' ').value(0).toLong();
    return -1;
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        if (QByteArray(argv[i]) != "-service") continue;
        return abp::android::runServiceMain(argc, argv, [](QCoreApplication &app) {
            auto *poll = new QTimer(&app);
            QObject::connect(poll, &QTimer::timeout, &app, [] {
                const QString path = QDir(abp::android::defaultDataDir()).filePath("a2-cmd.txt");
                QFile f(path);
                if (!f.exists() || !f.open(QIODevice::ReadOnly)) return;
                const QString cmd = QString::fromUtf8(f.readAll()).trimmed();
                f.close();
                QFile::remove(path);
                const QStringList a = cmd.split(' ');
                abp::OrielCore *c = abp::android::core();
                if (a[0] == "status") {
                    L(QString("status pid=%1 rss=%2kB core=%3 writer=%4 loggedIn=%5 books=%6 hasBook=%7 playing=%8 last=%9")
                          .arg(QCoreApplication::applicationPid()).arg(rssKb()).arg(c != nullptr).arg(c && c->isWriter())
                          .arg(c && c->session()->loggedIn()).arg(c ? c->library()->totalCount() : -1)
                          .arg(c && c->player()->hasBook()).arg(c && c->player()->playing())
                          .arg(abp::android::lastPlayed().bookId));
                } else if (a[0] == "record" && a.size() >= 3 && abp::android::lastPlayedTracker()) {
                    abp::LastPlayedInfo i;
                    i.bookId = a[1]; i.title = "A2 harness book"; i.author = "A2"; i.positionSec = a[2].toDouble(); i.durationSec = 3600;
                    abp::android::lastPlayedTracker()->record(i);
                    L("recorded " + a[1]);
                } else if (a[0] == "exit") {
                    QCoreApplication::quit();
                } else {
                    L("unknown command " + cmd);
                }
            });
            poll->start(1000);
        });
    }
    L("not started with -service: nothing to do");
    return 1;
}
