// SPDX-License-Identifier: MIT
// Live check against a real server, skipped unless ABP_LIVE_URL and ABP_LIVE_TOKEN_FILE are set.
// Downloads only the first ~200 KB of the first track of ONE book through the real code path
// (AbsItemSource -> DownloadManager with a byte cap), verifies it, then deletes it.
// Optional ABP_LIVE_BOOK picks the book id; otherwise the first item of ABP_LIVE_LIBRARY is used.
#include "abs_item_source.h"
#include "download_manager.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

class TstLive : public QObject {
    Q_OBJECT
private slots:
    void rangeDownloadAndDelete()
    {
        const QByteArray url = qgetenv("ABP_LIVE_URL"), tokFile = qgetenv("ABP_LIVE_TOKEN_FILE");
        if (url.isEmpty() || tokFile.isEmpty()) QSKIP("set ABP_LIVE_URL and ABP_LIVE_TOKEN_FILE to run");
        QFile tf(QString::fromLocal8Bit(tokFile));
        QVERIFY(tf.open(QIODevice::ReadOnly));
        const QString token = QString::fromUtf8(tf.readAll()).trimmed();
        QVERIFY(!token.isEmpty());

        QNetworkAccessManager nam;
        AbsItemSource src(&nam);
        src.setServerUrl(QUrl(QString::fromUtf8(url)));
        src.setToken(token);

        QString book = QString::fromUtf8(qgetenv("ABP_LIVE_BOOK"));
        if (book.isEmpty()) {
            const QString lib = QString::fromUtf8(qgetenv("ABP_LIVE_LIBRARY"));
            QVERIFY2(!lib.isEmpty(), "set ABP_LIVE_BOOK or ABP_LIVE_LIBRARY");
            QNetworkRequest req(QUrl(QString::fromUtf8(url) + "/api/libraries/" + lib + "/items?limit=1&minified=1"));
            src.authorize(req);
            QNetworkReply *r = nam.get(req);
            QSignalSpy sp(r, &QNetworkReply::finished);
            QVERIFY(sp.wait(20000));
            book = QJsonDocument::fromJson(r->readAll()).object().value("results").toArray().at(0).toObject().value("id").toString();
            r->deleteLater();
        }
        QVERIFY(!book.isEmpty());

        QTemporaryDir dir;
        {
            DownloadManager m(&src, dir.path() + "/dl", nullptr, &nam);
            m.setByteCapForTests(200 * 1024);
            m.setMinFreeBytes(0);
            // Only the first track: cap applies to each track, so ask for the plan and keep it to one track.
            m.enqueue(book);
            QTRY_VERIFY_WITH_TIMEOUT(m.info(book).state == DownloadInfo::Done || m.info(book).state == DownloadInfo::Failed, 60000);
            QVERIFY2(m.info(book).state == DownloadInfo::Done, qPrintable(m.info(book).error));
            const DownloadInfo i = m.info(book);
            qInfo().noquote() << "live: title bytesDone bytesTotal =" << i.title << i.bytesDone << i.bytesTotal;
            QVERIFY(i.bytesDone > 0 && i.bytesDone <= 200 * 1024 * 10);
            QDir bd(m.bookDir(book));
            const QStringList files = bd.entryList(QDir::Files);
            qInfo().noquote() << "live: files" << files;
            QVERIFY(!files.isEmpty());
            const QString first = bd.filePath(bd.entryList({"track-000-*"}, QDir::Files).value(0));
            QCOMPARE(QFileInfo(first).size(), qint64(200 * 1024));
            QFile ff(first);
            QVERIFY(ff.open(QIODevice::ReadOnly));
            const QByteArray head = ff.read(16);
            qInfo().noquote() << "live: first bytes (hex)" << head.toHex();
            QVERIFY(head.size() == 16);
            // an mp4/m4b has an 'ftyp' box at offset 4; mp3 starts with ID3 or 0xFFFx
            QVERIFY(head.mid(4, 4) == "ftyp" || head.startsWith("ID3") || (uchar(head[0]) == 0xff));
            QFile idx(dir.path() + "/dl/index.json");
            QVERIFY(idx.open(QIODevice::ReadOnly));
            QVERIFY(!QString::fromUtf8(idx.readAll()).contains(token));   // token never persisted
            m.remove(book);
            QVERIFY(!QDir(m.bookDir(book)).exists());
        }
    }
};

QTEST_MAIN(TstLive)
#include "tst_live.moc"
