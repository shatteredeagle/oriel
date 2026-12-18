// SPDX-License-Identifier: MIT
// Reads a real ebook-only item from a real Audiobookshelf server and checks the position round trip. Skipped unless
// ABP_LIVE_URL and ABP_LIVE_TOKEN_FILE are set. Cleans up the reading progress it creates.
#include "abs_client.h"
#include "cfi.h"
#include "reader_controller.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

struct NullStore : ITokenStore {
    void read(const QString &, std::function<void(const QString &, const QString &)> cb) override { cb({}, {}); }
    void write(const QString &, const QString &, std::function<void(const QString &)> cb) override { cb({}); }
    void remove(const QString &, std::function<void(const QString &)> cb) override { cb({}); }
};

class TstEbookLive : public QObject {
    Q_OBJECT
    AbsClient *c = nullptr;
    QTemporaryDir dir;
    NullStore store;
    QString item;
    QByteArray get(const QString &path)
    {
        QNetworkRequest rq(QUrl(qEnvironmentVariable("ABP_LIVE_URL") + path));
        rq.setRawHeader("Authorization", "Bearer " + c->token().toUtf8());
        QNetworkAccessManager nam;
        QNetworkReply *r = nam.get(rq);
        QEventLoop loop;
        connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const QByteArray b = r->readAll();
        r->deleteLater();
        return b;
    }
private slots:
    void initTestCase()
    {
        const QString url = qEnvironmentVariable("ABP_LIVE_URL");
        const QString tf = qEnvironmentVariable("ABP_LIVE_TOKEN_FILE");
        if (url.isEmpty() || tf.isEmpty()) QSKIP("set ABP_LIVE_URL and ABP_LIVE_TOKEN_FILE to run");
        QFile f(tf);
        QVERIFY2(f.open(QIODevice::ReadOnly), "cannot read token file");
        c = new AbsClient(this);
        c->setServerUrl(QUrl(url));
        c->setToken(QString::fromUtf8(f.readAll()).trimmed());
        // the first ebook-only item in any library
        QSignalSpy libs(c, &AbsClient::librariesReady);
        c->fetchLibraries();
        QVERIFY(libs.wait(15000));
        for (const LibraryInfo &l : libs.first().at(0).value<QVector<LibraryInfo>>()) {
            QSignalSpy items(c, &AbsClient::itemsReady);
            c->fetchItems(l.id);
            QVERIFY(items.wait(30000));
            for (const BookSummary &b : items.first().at(1).value<QVector<BookSummary>>())
                if (!b.hasAudio && b.ebookFormat == QLatin1String("epub") && item.isEmpty()) item = b.bookId;
        }
        if (item.isEmpty()) QSKIP("no ebook-only epub on this server");
    }
    void cleanupTestCase()
    {
        if (!c || item.isEmpty()) return;
        const QString id = QJsonDocument::fromJson(get(QStringLiteral("/api/me/progress/") + item)).object().value("id").toString();
        if (!id.isEmpty()) {
            QNetworkRequest rq(QUrl(qEnvironmentVariable("ABP_LIVE_URL") + QStringLiteral("/api/me/progress/") + id));
            rq.setRawHeader("Authorization", "Bearer " + c->token().toUtf8());
            QNetworkAccessManager nam;
            QNetworkReply *r = nam.deleteResource(rq);
            QEventLoop loop;
            connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
            loop.exec();
            r->deleteLater();
        }
    }
    void readSaveReopen()
    {
        QSettings settings(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        ReaderController::Options o;
        o.settings = &settings;
        o.tokenStore = &store;
        o.cacheDir = dir.filePath(QStringLiteral("cache"));
        ReaderController r(o);
        r.setViewport(600, 800, 1);
        connect(&r, &ReaderController::ebookRequested, c, &AbsClient::fetchEbook);
        connect(c, &AbsClient::ebookReady, &r, [&](const QString &id, const QByteArray &b) { r.onEbookData(id, b, c->progressFor(id).ebookLocation); });
        connect(&r, &ReaderController::progressChanged, c, [&](const QString &id, const QString &loc, double f, bool fin) { c->saveEbookProgress(id, loc, f, fin ? 1 : -1); });

        r.openEbookItem(item, QStringLiteral("epub"));
        QTRY_VERIFY_WITH_TIMEOUT(r.isOpen(), 30000);
        QVERIFY(r.pageCount() >= 1);
        for (int i = 0; i < 40; ++i) r.nextPage();
        const int spine = r.chapterSpine(), page = r.page();
        const double progress = r.readProgress();
        QVERIFY(progress > 0);
        QSignalSpy saved(c, &AbsClient::ebookProgressSaved);
        r.closeReader();
        QTRY_VERIFY_WITH_TIMEOUT(saved.size() == 1, 15000);

        // what the server now holds
        const QJsonObject p = QJsonDocument::fromJson(get(QStringLiteral("/api/me/progress/") + item)).object();
        const QString loc = p.value("ebookLocation").toString();
        qInfo() << "server holds" << loc << p.value("ebookProgress").toDouble();
        QVERIFY(cfi::parse(loc).valid());
        QVERIFY(qAbs(p.value("ebookProgress").toDouble() - progress) < 0.001);

        // a second session starts where the first stopped
        ReaderController r2(o);
        r2.setViewport(600, 800, 1);
        connect(&r2, &ReaderController::ebookRequested, c, &AbsClient::fetchEbook);
        connect(c, &AbsClient::ebookReady, &r2, [&](const QString &id, const QByteArray &b) { r2.onEbookData(id, b, c->progressFor(id).ebookLocation); });
        r2.openEbookItem(item, QStringLiteral("epub"));
        QTRY_VERIFY_WITH_TIMEOUT(r2.isOpen(), 30000);
        QCOMPARE(r2.chapterSpine(), spine);
        QCOMPARE(r2.page(), page);
    }
};

QTEST_MAIN(TstEbookLive)
#include "tst_ebook_live.moc"
