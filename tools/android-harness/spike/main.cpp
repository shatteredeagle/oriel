// SPDX-License-Identifier: MIT
// THROWAWAY A0 spike. One binary, two modes: UI (QGuiApplication) and headless core (-service, QCoreApplication).
// Log tag ORIELSPIKE. No secrets are logged: only HTTP status codes and sizes.
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QRemoteObjectHost>
#include <QRemoteObjectNode>
#include <QRemoteObjectDynamicReplica>
#include <QSslSocket>
#include <QSslConfiguration>
#include <QStandardPaths>
#include <QTimer>
#include <android/log.h>

static void L(const QString &s)
{
    __android_log_print(ANDROID_LOG_INFO, "ORIELSPIKE", "[%lld] %s", (long long)QDateTime::currentMSecsSinceEpoch(), qPrintable(s));
}

static long rssKb()
{
    QFile f("/proc/self/status");
    if (!f.open(QIODevice::ReadOnly)) return -1;
    for (const QByteArray &l : f.readAll().split('\n'))
        if (l.startsWith("VmRSS:")) return l.mid(6).trimmed().split(' ').value(0).toLong();
    return -1;
}

static QString filesDir() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation); }
static QByteArray readFile(const QString &n) { QFile f(filesDir() + "/" + n); return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray(); }

static void tlsInfo(const char *who)
{
    L(QString("%1 tls: supportsSsl=%2 build=%3 runtime=%4 backends=%5 active=%6").arg(who).arg(QSslSocket::supportsSsl())
          .arg(QSslSocket::sslLibraryBuildVersionString(), QSslSocket::sslLibraryVersionString(),
               QSslSocket::availableBackends().join(','), QSslSocket::activeBackend()));
    L(QString("%1 tls: default CA count=%2").arg(who).arg(QSslConfiguration::defaultConfiguration().caCertificates().size()));
}

static void httpGet(QNetworkAccessManager *nam, const QString &label, const QUrl &url, const QByteArray &bearer = {})
{
    QNetworkRequest r(url);
    if (!bearer.isEmpty()) r.setRawHeader("Authorization", "Bearer " + bearer);
    r.setTransferTimeout(20000);
    QElapsedTimer *t = new QElapsedTimer; t->start();
    auto *rep = nam->get(r);
    QObject::connect(rep, &QNetworkReply::finished, [=] {
        L(QString("http %1 -> status=%2 err=%3 bytes=%4 ms=%5").arg(label).arg(rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt())
              .arg(rep->error() == QNetworkReply::NoError ? QString("none") : rep->errorString()).arg(rep->size()).arg(t->elapsed()));
        for (const auto &e : rep->sslConfiguration().peerCertificate().isNull() ? QList<int>{} : QList<int>{1}) { Q_UNUSED(e) }
        delete t; rep->deleteLater();
    });
    QObject::connect(rep, &QNetworkReply::sslErrors, [=](const QList<QSslError> &errs) {
        for (const auto &e : errs) L(QString("ssl error for %1: %2").arg(label, e.errorString()));
    });
}

// Object exposed with Qt Remote Objects from the core process.
class Counter : public QObject {
    Q_OBJECT
    Q_PROPERTY(int ticks MEMBER ticks NOTIFY ticksChanged)
public:
    int ticks = 0;
signals:
    void ticksChanged();
};

static int runCore(int argc, char **argv)
{
    QElapsedTimer boot; boot.start();
    // SPIKE_GUI_CORE: QGuiApplication in the service (attempt 2 for the blocked Java main thread)
#ifdef SPIKE_GUI_CORE
    QGuiApplication app(argc, argv);
#else
    QCoreApplication app(argc, argv);
#endif
    L(QString("CORE main() entered pid=%1 rss=%2kB uid-files=%3").arg(QCoreApplication::applicationPid()).arg(rssKb()).arg(filesDir()));
    tlsInfo("core");
    static QNetworkAccessManager nam;
    const QString base = QString::fromUtf8(readFile("spike.conf"));
    const QByteArray tok = readFile("abs.tok");

    static QLocalServer srv;
    QLocalServer::removeServer("oriel-spike-core");
    L(QString("CORE QLocalServer listen=%1 path=%2").arg(srv.listen("oriel-spike-core")).arg(srv.fullServerName()));
    QObject::connect(&srv, &QLocalServer::newConnection, [] {
        auto *c = srv.nextPendingConnection();
        QObject::connect(c, &QLocalSocket::readyRead, [c] {
            const QByteArray m = c->readAll();
            c->write("pong " + QByteArray::number(QCoreApplication::applicationPid()) + " " + m);
            c->flush();
        });
    });

    static Counter counter;
    static QRemoteObjectHost host(QUrl("local:oriel-spike-ro"));
    L(QString("CORE RemoteObjects enableRemoting=%1").arg(host.enableRemoting(&counter, "Counter")));

    static int beats = 0;
    static QElapsedTimer up; up.start();
    auto *hb = new QTimer(&app);
    QObject::connect(hb, &QTimer::timeout, [] {
        ++beats; counter.ticks = beats; emit counter.ticksChanged();
        L(QString("CORE heartbeat #%1 uptime=%2s rss=%3kB").arg(beats).arg(up.elapsed() / 1000).arg(rssKb()));
    });
    hb->start(10000);

    auto *poll = new QTimer(&app);
    QObject::connect(poll, &QTimer::timeout, [=] {
        if (!base.isEmpty()) httpGet(&nam, "abs /api/me", QUrl(base + "/api/me"), tok);
    });
    poll->start(60000);
    QTimer::singleShot(1500, [=] {
        if (!base.isEmpty()) httpGet(&nam, "abs /api/me (first)", QUrl(base + "/api/me"), tok);
        httpGet(&nam, "https example.com", QUrl("https://example.com/"));
        const QByteArray extra = readFile("https.url");
        if (!extra.isEmpty()) httpGet(&nam, "https extra", QUrl(QString::fromUtf8(extra)));
    });
    L(QString("CORE ready after %1 ms in main() rss=%2kB").arg(boot.elapsed()).arg(rssKb()));
    return app.exec();
}

static int runUi(int argc, char **argv)
{
    QElapsedTimer boot; boot.start();
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    L(QString("UI main() entered pid=%1 rss=%2kB").arg(QCoreApplication::applicationPid()).arg(rssKb()));
    tlsInfo("ui");
    static QNetworkAccessManager nam;
    QTimer::singleShot(1500, [] {
        httpGet(&nam, "ui https example.com", QUrl("https://example.com/"));
        const QByteArray extra = readFile("https.url");
        if (!extra.isEmpty()) httpGet(&nam, "ui https extra", QUrl(QString::fromUtf8(extra)));
    });
    // IPC probes against the core process.
    static QElapsedTimer pt;
    static QLocalSocket sock;
    QObject::connect(&sock, &QLocalSocket::readyRead, [] { L(QString("UI QLocalSocket reply '%1' rtt=%2ms").arg(QString::fromUtf8(sock.readAll()).trimmed()).arg(pt.elapsed())); });
    auto *ping = new QTimer(&app);
    QObject::connect(ping, &QTimer::timeout, [] {
        if (sock.state() != QLocalSocket::ConnectedState) { sock.abort(); sock.connectToServer("oriel-spike-core"); if (!sock.waitForConnected(500)) { L("UI QLocalSocket not connected (core not running?)"); return; } }
        pt.start(); sock.write("hello"); sock.flush();
    });
    ping->start(5000);
    static QRemoteObjectNode node;
    node.connectToNode(QUrl("local:oriel-spike-ro"));
    auto *rep = node.acquireDynamic("Counter");
    QObject::connect(rep, &QRemoteObjectDynamicReplica::initialized, [rep] { L("UI RemoteObjects replica initialized ticks=" + rep->property("ticks").toString()); });
    auto *rot = new QTimer(&app);
    QObject::connect(rot, &QTimer::timeout, [rep] { L(QString("UI RemoteObjects state=%1 ticks=%2").arg(rep->state()).arg(rep->property("ticks").toString())); });
    rot->start(15000);

    QQmlApplicationEngine engine;
    engine.loadFromModule("Spike", "Main");
    L(QString("UI QML loaded after %1 ms rss=%2kB roots=%3").arg(boot.elapsed()).arg(rssKb()).arg(engine.rootObjects().size()));
    return app.exec();
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i)
        if (QByteArray(argv[i]) == "-service") return runCore(argc, argv);
    return runUi(argc, argv);
}
#include "main.moc"
