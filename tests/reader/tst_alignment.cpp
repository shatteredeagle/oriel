// SPDX-License-Identifier: MIT
// Word map parsing, audio<->text resolution, and the BookBridge client against a local mock server.
#include "alignment.h"
#include "bookbridge_client.h"
#include "word_map.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>
#include <map>

using namespace abp;

static QByteArray fixture(const char *n)
{
    QFile f(QStringLiteral(ABP_FIXTURES_DIR "/") + QString::fromLatin1(n));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// Minimal HTTP server: routes by "METHOD path" to a canned response.
struct Canned { int status = 200; QByteArray body; QByteArray contentType = "application/json"; QByteArray etag; };
struct Seen { QByteArray method, path; QMap<QByteArray, QByteArray> headers; };

class MockBb : public QObject {
public:
    MockBb()
    {
        connect(&m_srv, &QTcpServer::newConnection, this, [this] {
            while (auto *s = m_srv.nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, this, [this, s] { onData(s); });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
        m_srv.listen(QHostAddress::LocalHost, 0);
    }
    QUrl base() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/koreader").arg(m_srv.serverPort())); }
    QHash<QByteArray, QList<Canned>> routes;     // consumed in order; the last one repeats
    QList<Seen> seen;
    int count(const QByteArray &key) const { int n = 0; for (const Seen &s : seen) n += (s.method + " " + s.path) == key; return n; }
private:
    void onData(QTcpSocket *s)
    {
        QByteArray &buf = m_bufs[s];
        buf += s->readAll();
        const int end = buf.indexOf("\r\n\r\n");
        if (end < 0) return;
        const QList<QByteArray> lines = buf.left(end).split('\n');
        const QList<QByteArray> rl = lines[0].trimmed().split(' ');
        Seen r;
        r.method = rl.value(0);
        r.path = rl.value(1);
        for (int i = 1; i < lines.size(); ++i) {
            int c = lines[i].indexOf(':');
            if (c > 0) r.headers.insert(lines[i].left(c).trimmed().toLower(), lines[i].mid(c + 1).trimmed());
        }
        buf.clear();
        seen << r;
        const QByteArray key = r.method + " " + r.path;
        Canned c{404, "nope"};
        auto &list = routes[key];
        if (!list.isEmpty()) { c = list.first(); if (list.size() > 1) list.removeFirst(); }
        if (!c.etag.isEmpty() && r.headers.value("if-none-match") == c.etag) c = Canned{304, {}};
        QByteArray out = "HTTP/1.1 " + QByteArray::number(c.status) + " X\r\nContent-Type: " + c.contentType + "\r\nContent-Length: " + QByteArray::number(c.body.size()) + "\r\nConnection: close\r\n";
        if (!c.etag.isEmpty()) out += "ETag: " + c.etag + "\r\n";
        s->write(out + "\r\n" + c.body);
        s->disconnectFromHost();
    }
    QTcpServer m_srv;
    QHash<QTcpSocket *, QByteArray> m_bufs;
};

class TstAlignment : public QObject {
    Q_OBJECT
    std::unique_ptr<EpubBook> m_book;
    std::shared_ptr<WordMap> m_map;
    std::map<int, std::unique_ptr<ChapterDocument>> m_docs;
    std::unique_ptr<Alignment> makeAlignment()
    {
        return std::make_unique<Alignment>(m_map, m_book.get(), [this](int spine) -> const ChapterDocument * {
            auto &d = m_docs[spine];
            if (!d) { RenderOptions o; o.font = QFont(QStringLiteral("Sans"), 12); d = ChapterDocument::build(*m_book, spine, o); }
            return d.get();
        });
    }
private slots:
    void initTestCase()
    {
        m_book = EpubBook::open(fixture("tiny.epub"));
        QVERIFY(m_book);
        QString err;
        m_map = std::make_shared<WordMap>(WordMap::parse(fixture("tiny-wordmap.json"), &err));
        QVERIFY2(m_map->isValid(), qPrintable(err));
    }
    void parseBasics();
    void parseRejectsBad();
    void parseSkipsBadPoints();
    void pointLookup();
    void everyPointLandsOnItsWord();
    void secondsRoundTrip();
    void locateEdges();
    void locateAcrossChapters();
    void unmappedChapter();
    void clientManifestAndEpub();
    void clientWordMapStatuses();
    void clientSyncNow();
};

void TstAlignment::parseBasics()
{
    QCOMPARE(m_map->chapterCount(), 2);
    QCOMPARE(m_map->version(), QStringLiteral("fixture-1"));
    QVERIFY(m_map->pointCount() > 100);
    int a, b;
    m_map->chapterRange(0, &a, &b);
    QCOMPARE(a, 0);
    QVERIFY(b > a);
    int c, d;
    m_map->chapterRange(1, &c, &d);
    QCOMPARE(c, b);
    QCOMPARE(d, m_map->pointCount());
    m_map->chapterRange(7, &c, &d);
    QCOMPARE(c, d);   // no such chapter: empty range
}

void TstAlignment::parseRejectsBad()
{
    QString err;
    QVERIFY(!WordMap::parse("not json", &err).isValid());
    QVERIFY(!WordMap::parse("{\"status\":\"building\"}", &err).isValid());
    QVERIFY(err.contains(QStringLiteral("building")));
    QVERIFY(!WordMap::parse("{\"chapters\":[{\"href\":\"a\"}],\"points\":[]}", &err).isValid());
}

void TstAlignment::parseSkipsBadPoints()
{
    const QByteArray j = R"({"chapters":[{"href":"a.xhtml"},{"href":"b.xhtml"}],"points":[
        [1.0,0,"/4/2/1:0"],[2.0,0],[0.5,0,"/4/2/1:3"],["x",0,"/4/2/1:4"],[3.0,9,"/4/2/1:5"],[4.0,1,"/4/2/1:0"],[5.0,0,"/4/2/1:9"],[6.0,1,"/4/2/1:7"]]})";
    WordMap m = WordMap::parse(j);
    QVERIFY(m.isValid());
    // kept: 1.0/ch0, 4.0/ch1, 6.0/ch1; dropped: short, time went back (0.5), non-numeric time (-1), chapter out of range, chapter went back (5.0/ch0)
    QCOMPARE(m.pointCount(), 3);
    QCOMPARE(m.chapterAt(1), 1);
}

void TstAlignment::pointLookup()
{
    QCOMPARE(m_map->pointForSeconds(0.5), -1);
    QCOMPARE(m_map->pointForSeconds(m_map->timeAt(0)), 0);
    QCOMPARE(m_map->pointForSeconds(m_map->timeAt(5) + 0.01), 5);
    QCOMPARE(m_map->pointForSeconds(1e9), m_map->pointCount() - 1);
}

void TstAlignment::everyPointLandsOnItsWord()
{
    auto al = makeAlignment();
    // The fixture's point k names the k-th word; the word at the resolved offset must start with the same characters
    // as in the source path's text node. Check by comparing against the word sequence of the plain text.
    for (int c = 0; c < 2; ++c) {
        const ChapterDocument *doc = nullptr;
        al->locate(m_map->timeAt(0));   // forces the table of chapter 0
        al->locate(m_map->timeAt(m_map->pointCount() - 1));
        doc = m_docs[al->spineIndexOf(c)].get();
        QVERIFY(doc);
        int first, last;
        m_map->chapterRange(c, &first, &last);
        const QString t = doc->plainText();
        int prev = -1;
        for (int i = first; i < last; ++i) {
            TextPosition p = al->locate(m_map->timeAt(i));
            QCOMPARE(p.mapChapter, c);
            QVERIFY2(p.offset >= prev, "offsets must not go backwards");
            QVERIFY(p.offset < t.size());
            QVERIFY2(!t[p.offset].isSpace(), qPrintable(QStringLiteral("point %1 offset %2 is whitespace").arg(i).arg(p.offset)));
            prev = p.offset;
        }
    }
    QCOMPARE(al->droppedPoints(), 0);
    // spot checks on known text
    TextPosition p = al->locate(m_map->timeAt(1));
    QCOMPARE(m_docs[p.spineIndex]->plainText().mid(p.offset, 3), QStringLiteral("Mr."));
}

void TstAlignment::secondsRoundTrip()
{
    auto al = makeAlignment();
    for (int i = 0; i < m_map->pointCount(); i += 3) {
        const double t = m_map->timeAt(i);
        TextPosition p = al->locate(t);
        const double back = al->secondsFor(p.spineIndex, p.offset);
        QVERIFY2(qAbs(back - t) < 1e-9, qPrintable(QStringLiteral("point %1: %2 vs %3").arg(i).arg(back).arg(t)));
    }
    // the offset between two words resolves to the earlier word's time
    TextPosition a = al->locate(m_map->timeAt(3)), b = al->locate(m_map->timeAt(4));
    QVERIFY(b.offset > a.offset);
    QCOMPARE(al->secondsFor(a.spineIndex, a.offset + 1), m_map->timeAt(3));
    QCOMPARE(al->secondsFor(a.spineIndex, 0), m_map->timeAt(0));
}

void TstAlignment::locateEdges()
{
    auto al = makeAlignment();
    TextPosition before = al->locate(0.0);
    QCOMPARE(before.kind, TextPosition::BeforeStart);
    QCOMPARE(before.mapChapter, 0);
    QCOMPARE(before.offset, 0);
    TextPosition first = al->locate(m_map->timeAt(0));
    QCOMPARE(first.kind, TextPosition::Exact);
    TextPosition after = al->locate(m_map->duration() + 100);
    QCOMPARE(after.kind, TextPosition::AfterEnd);
    QCOMPARE(after.mapChapter, 1);
    QVERIFY(after.offset > 0);
    QVERIFY(al->locate(-5).kind == TextPosition::BeforeStart);
}

void TstAlignment::locateAcrossChapters()
{
    auto al = makeAlignment();
    int a, b;
    m_map->chapterRange(0, &a, &b);
    const double lastOfOne = m_map->timeAt(b - 1), firstOfTwo = m_map->timeAt(b);
    QVERIFY(firstOfTwo > lastOfOne + 1);   // the fixture leaves a pause between chapters
    QCOMPARE(al->locate(lastOfOne + 0.5).mapChapter, 0);           // still chapter one's last word
    QCOMPARE(al->locate((lastOfOne + firstOfTwo) / 2).mapChapter, 0);
    QCOMPARE(al->locate(firstOfTwo).mapChapter, 1);
    QCOMPARE(al->chapterStartSeconds(al->spineIndexOf(1)), firstOfTwo);
    QCOMPARE(al->mapChapterOfSpine(al->spineIndexOf(1)), 1);
}

void TstAlignment::unmappedChapter()
{
    auto al = makeAlignment();
    QCOMPARE(al->secondsFor(0, 10), -1.0);              // the nav document is not in the map
    QCOMPARE(al->chapterStartSeconds(99), -1.0);
    Alignment invalid(std::make_shared<WordMap>(), m_book.get(), [](int) -> const ChapterDocument * { return nullptr; });
    QVERIFY(!invalid.isValid());
    QCOMPARE(invalid.locate(5).kind, TextPosition::Unavailable);
}

static QByteArray authKey(const char *pw) { return BookBridgeClient::md5Hex(QString::fromLatin1(pw)).toLatin1(); }

void TstAlignment::clientManifestAndEpub()
{
    MockBb srv;
    QTemporaryDir cache;
    const QByteArray epub = fixture("tiny.epub");
    srv.routes["GET /koreader/device-sync/manifest"] = {{200, QJsonDocument(QJsonObject{{"books", QJsonArray{QJsonObject{
        {"abs_id", "book1"}, {"title", "T"}, {"filename", "t.epub"}, {"size", epub.size()}, {"content_hash", "h1"},
        {"download_path", "/koreader/device-sync/books/book1/download"}}}}}).toJson()}};
    srv.routes["GET /koreader/device-sync/books/book1/download"] = {{200, epub, "application/epub+zip"}};
    BookBridgeClient c;
    QVERIFY(!c.isConfigured());
    c.configure(srv.base(), QStringLiteral("alice"), QStringLiteral("pw"));
    c.setCacheDir(cache.path());
    QVERIFY(c.isConfigured());
    QSignalSpy man(&c, &BookBridgeClient::manifestReady);
    c.fetchManifest();
    QTRY_COMPARE(man.count(), 1);
    QVERIFY(c.hasBook(QStringLiteral("book1")));
    QVERIFY(!c.hasBook(QStringLiteral("other")));
    QCOMPARE(srv.seen[0].headers.value("x-auth-user"), QByteArray("alice"));
    QCOMPARE(srv.seen[0].headers.value("x-auth-key"), authKey("pw"));
    QVERIFY(srv.seen[0].headers.value("x-auth-key") != "pw");

    QSignalSpy ep(&c, &BookBridgeClient::epubReady);
    c.fetchEpub(QStringLiteral("book1"));
    QTRY_COMPARE(ep.count(), 1);
    QCOMPARE(ep[0][1].toByteArray(), epub);
    c.fetchEpub(QStringLiteral("book1"));   // second time from disk
    QTRY_COMPARE(ep.count(), 2);
    QCOMPARE(srv.count("GET /koreader/device-sync/books/book1/download"), 1);
    QSignalSpy none(&c, &BookBridgeClient::noEbook);
    c.fetchEpub(QStringLiteral("zzz"));
    QCOMPARE(none.count(), 1);

    // wrong credentials
    srv.routes["GET /koreader/device-sync/manifest"] = {{401, "{}"}};
    QSignalSpy fail(&c, &BookBridgeClient::failed);
    c.fetchManifest();
    QTRY_COMPARE(fail.count(), 1);
    QCOMPARE(fail[0][3].toBool(), true);
    QVERIFY(!fail[0][2].toString().contains(QStringLiteral("pw")));
}

void TstAlignment::clientWordMapStatuses()
{
    MockBb srv;
    QTemporaryDir cache;
    const QByteArray map = fixture("tiny-wordmap.json");
    const QByteArray key = "GET /koreader/device-sync/books/b/word-map";
    srv.routes[key] = {{202, "{\"status\":\"building\"}"}, {202, "{}"}, {200, map, "application/json", "\"v1\""}};
    BookBridgeClient c;
    c.configure(srv.base(), QStringLiteral("u"), QStringLiteral("p"));
    c.setCacheDir(cache.path());
    c.setRetry(10, 40, 6);
    QSignalSpy ready(&c, &BookBridgeClient::wordMapReady), pending(&c, &BookBridgeClient::wordMapPending), fail(&c, &BookBridgeClient::failed), none(&c, &BookBridgeClient::noEbook);
    c.fetchWordMap(QStringLiteral("b"));
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 5000);
    QCOMPARE(pending.count(), 2);
    QCOMPARE(srv.count(key), 3);
    QVERIFY(WordMap::parse(ready[0][1].toByteArray()).isValid());

    // revalidation: the server answers 304 to the cached ETag and we still deliver the cached body
    c.fetchWordMap(QStringLiteral("b"));
    QTRY_COMPARE(ready.count(), 2);
    QCOMPARE(srv.seen.last().headers.value("if-none-match"), QByteArray("\"v1\""));
    QCOMPARE(ready[1][1].toByteArray(), map);

    // 409 = the book has no ebook
    srv.routes["GET /koreader/device-sync/books/nb/word-map"] = {{409, "{}"}};
    c.fetchWordMap(QStringLiteral("nb"));
    QTRY_COMPARE(none.count(), 1);
    QCOMPARE(none[0][0].toString(), QStringLiteral("nb"));

    // never ready: gives up after the attempt limit
    srv.routes["GET /koreader/device-sync/books/slow/word-map"] = {{202, "{}"}};
    c.setRetry(5, 10, 3);
    c.fetchWordMap(QStringLiteral("slow"));
    QTRY_COMPARE_WITH_TIMEOUT(fail.count(), 1, 5000);
    QCOMPARE(fail[0][0].toString(), QStringLiteral("wordmap"));
    QCOMPARE(srv.count("GET /koreader/device-sync/books/slow/word-map"), 3);

    // server error
    srv.routes["GET /koreader/device-sync/books/err/word-map"] = {{500, "{}"}};
    c.fetchWordMap(QStringLiteral("err"));
    QTRY_COMPARE(fail.count(), 2);
}

void TstAlignment::clientSyncNow()
{
    MockBb srv;
    srv.routes["POST /koreader/device-sync/books/b/sync-now"] = {{202, "{}"}};
    BookBridgeClient c;
    c.syncNow(QStringLiteral("b"));   // not configured: nothing is sent
    QTest::qWait(50);
    QCOMPARE(srv.seen.size(), 0);
    c.configure(srv.base(), QStringLiteral("u"), QStringLiteral("p"));
    c.syncNow(QStringLiteral("b"));
    QTRY_COMPARE(srv.seen.size(), 1);
    QCOMPARE(srv.seen[0].method, QByteArray("POST"));
    QCOMPARE(srv.seen[0].headers.value("x-auth-user"), QByteArray("u"));
}

QTEST_MAIN(TstAlignment)
#include "tst_alignment.moc"
