// SPDX-License-Identifier: MIT
// QA: download manager security edges.
#include "download_manager.h"
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

using namespace abp;

namespace {
class Probe : public QObject {
public:
    QByteArray reply = "HTTP/1.1 200 OK\r\nContent-Length: 4\r\nConnection: close\r\n\r\nabcd";
    QList<QByteArray> heads;
    Probe()
    {
        connect(&srv, &QTcpServer::newConnection, this, [this] {
            while (auto *s = srv.nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, this, [this, s] {
                    heads << s->readAll();
                    s->write(reply);
                    s->disconnectFromHost();
                });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
        srv.listen(QHostAddress::LocalHost, 0);
    }
    quint16 port() const { return srv.serverPort(); }
    bool sawAuth() const
    {
        for (const auto &x : heads)
            if (x.toLower().contains("authorization")) return true;
        return false;
    }
    QTcpServer srv;
};

class Src : public IDownloadSource {
public:
    DownloadPlan plan;
    void requestPlan(const QString &id) override
    {
        QTimer::singleShot(0, this, [this, id] { emit planReady(plan); });
    }
    void authorize(QNetworkRequest &req) const override { req.setRawHeader("Authorization", "Bearer SECRET-TOKEN-123"); }
};
} // namespace

class TstQaDownloads : public QObject {
    Q_OBJECT
private slots:
    // BUG (security, high): the bearer token must not follow a redirect to another origin.
    void redirectDoesNotLeakBearer()
    {
        Probe other, origin;
        origin.reply = "HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:" + QByteArray::number(other.port())
                       + "/x.mp3\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        Src src;
        src.plan.bookId = "b1";
        PlanTrack t;
        t.track.index = 1;
        t.track.url = QUrl(QStringLiteral("http://127.0.0.1:%1/t.mp3").arg(origin.port()));
        t.sizeBytes = 4;
        t.fileName = "t.mp3";
        src.plan.tracks.push_back(t);
        QTemporaryDir dir;
        DownloadManager m(&src, dir.path());
        m.setMinFreeBytes(0);
        m.enqueue("b1");
        QTRY_VERIFY_WITH_TIMEOUT(!origin.heads.isEmpty(), 5000);
        QTest::qWait(700);                      // time for a (wrongly) followed redirect to arrive
        QVERIFY2(!other.sawAuth(), "Authorization header sent to a different origin after a redirect");
    }

    // A hostile or corrupted index must not make the manager touch files outside its folder.
    void indexWithTraversalFileNameIsIgnored()
    {
        QTemporaryDir dir;
        QFile f(dir.filePath("index.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"version":1,"books":[{"id":"../../evil","state":"done","tracks":[{"index":1,"fileName":"../../x.mp3","sizeBytes":1}]}]})");
        f.close();
        Src src;
        DownloadManager m(&src, dir.path());
        m.cancel("../../evil");                 // removeRecursively on the book dir must stay inside root
        QVERIFY(QDir(dir.path()).exists());
        QVERIFY(QFileInfo(dir.filePath("index.json")).exists());
    }
};

QTEST_MAIN(TstQaDownloads)
#include "tst_downloads.moc"
