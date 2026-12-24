// SPDX-License-Identifier: MIT
// Hostile and broken input: deeply nested XML, deflate bombs, oversized entries, and the BookBridge client's limits and cache.
#include "bookbridge_client.h"
#include "chapter_document.h"
#include "dom.h"
#include "epub_book.h"
#include "epub_maker.h"
#include "mock_bb.h"
#include "zip_reader.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

namespace {

struct Entry { QString name; QByteArray data; bool deflate = false; qint64 claimedSize = -1; };

QByteArray rawDeflate(const QByteArray &src)
{
    const QByteArray z = qCompress(src, 9);   // 4-byte length, 2-byte zlib header, deflate, 4-byte adler
    return z.mid(6, z.size() - 10);
}

QByteArray makeZip(const QList<Entry> &files)
{
    using namespace epubmaker;
    QByteArray out, dir;
    for (const Entry &f : files) {
        const QByteArray name = f.name.toUtf8();
        const QByteArray stored = f.deflate ? rawDeflate(f.data) : f.data;
        const quint32 usize = quint32(f.claimedSize >= 0 ? f.claimedSize : f.data.size()), csize = quint32(stored.size());
        const quint32 off = quint32(out.size()), crc = crc32(f.data);
        const quint16 method = f.deflate ? 8 : 0;
        put32(out, 0x04034b50); put16(out, 20); put16(out, 0); put16(out, method); put16(out, 0); put16(out, 0x21);
        put32(out, crc); put32(out, csize); put32(out, usize);
        put16(out, quint16(name.size())); put16(out, 0);
        out += name; out += stored;
        put32(dir, 0x02014b50); put16(dir, 20); put16(dir, 20); put16(dir, 0); put16(dir, method); put16(dir, 0); put16(dir, 0x21);
        put32(dir, crc); put32(dir, csize); put32(dir, usize);
        put16(dir, quint16(name.size())); put16(dir, 0); put16(dir, 0); put16(dir, 0); put16(dir, 0); put32(dir, 0); put32(dir, off);
        dir += name;
    }
    const quint32 dirOff = quint32(out.size());
    out += dir;
    put32(out, 0x06054b50); put16(out, 0); put16(out, 0); put16(out, quint16(files.size())); put16(out, quint16(files.size()));
    put32(out, quint32(dir.size())); put32(out, dirOff); put16(out, 0);
    return out;
}

const char *kContainer = "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
                         "<rootfiles><rootfile full-path=\"c.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>";
const char *kOpf = "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\"><metadata/>"
                   "<manifest><item id=\"c0\" href=\"c0.xhtml\" media-type=\"application/xhtml+xml\"/></manifest><spine><itemref idref=\"c0\"/></spine></package>";

QByteArray chapterXhtml(const QByteArray &body)
{
    return "<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>t</title></head><body>" + body + "</body></html>";
}

QByteArray bookWithChapter(const QByteArray &chapter, bool deflate)
{
    return makeZip({{QStringLiteral("META-INF/container.xml"), kContainer}, {QStringLiteral("c.opf"), kOpf}, {QStringLiteral("c0.xhtml"), chapter, deflate}});
}

int depthOf(const DomNode *n)
{
    int best = 0;
    for (const DomNode *cur = n; cur;) {   // follows the first element child: the shape the tests build
        ++best;
        const DomNode *next = nullptr;
        for (const auto &c : cur->children) if (!c->isText) { next = c.get(); break; }
        cur = next;
    }
    return best;
}

QByteArray nested(int depth)
{
    QByteArray b;
    b.reserve(depth * 12);
    for (int i = 0; i < depth; ++i) b += "<div>";
    b += "deep text";
    for (int i = 0; i < depth; ++i) b += "</div>";
    return b;
}

QByteArray manifestFor(const QString &id, qint64 size, const QString &hash)
{
    return QJsonDocument(QJsonObject{{"books", QJsonArray{QJsonObject{{"abs_id", id}, {"title", "T"}, {"filename", "t.epub"}, {"size", double(size)},
        {"content_hash", hash}, {"download_path", "/koreader/device-sync/books/" + id + "/download"}}}}}).toJson();
}

} // namespace

class TstRobust : public QObject {
    Q_OBJECT
private slots:
    void deepNestingIsCapped();
    void deepNestingBookStillOpens();
    void oversizedTextEntryIsRefused();
    void bombWithLyingHeaderIsRefused();
    void normalDeflatedBookReads();
    void schemeLessAddressIsHttps();
    void explicitHttpIsKept();
    void downloadAboveTheLimitFails();
    void cacheEvictsOldBooksAndClears();
};

void TstRobust::deepNestingIsCapped()
{
    // 300 000 levels: parsing is iterative, but the old tree destructor (and the walkers) recursed once per level.
    auto dom = parseXml(chapterXhtml(nested(300000)));
    QVERIFY(dom);
    QVERIFY(depthOf(dom.get()) <= kMaxXmlDepth + 2);
    dom.reset();   // must not overflow the stack
}

void TstRobust::deepNestingBookStillOpens()
{
    const QByteArray epub = bookWithChapter(chapterXhtml("<p>before</p>" + nested(300000)), false);
    QString err;
    auto book = EpubBook::open(epub, &err);
    QVERIFY2(book, qPrintable(err));
    auto doc = ChapterDocument::build(*book, 0, RenderOptions());
    QVERIFY(doc);
    QVERIFY(doc->plainText().contains(QLatin1String("before")));
}

void TstRobust::oversizedTextEntryIsRefused()
{
    // 17 MB of text compresses to a few KB: a small file that would inflate past the per-entry cap.
    const QByteArray big = chapterXhtml("<p>" + QByteArray(17 * 1024 * 1024, 'a') + "</p>");
    const QByteArray epub = bookWithChapter(big, true);
    QVERIFY(epub.size() < 200 * 1024);
    auto book = EpubBook::open(epub);
    QVERIFY(book);
    QVERIFY(book->readText(QStringLiteral("c0.xhtml")).isEmpty());
    auto doc = ChapterDocument::build(*book, 0, RenderOptions());
    QVERIFY(!doc || doc->plainText().isEmpty());
    auto ok = EpubBook::open(bookWithChapter(chapterXhtml("<p>" + QByteArray(2 * 1024 * 1024, 'b') + "</p>"), true));
    QVERIFY(ok);
    QVERIFY(!ok->readText(QStringLiteral("c0.xhtml")).isEmpty());
}

void TstRobust::bombWithLyingHeaderIsRefused()
{
    // The header claims 1 KB, the stream inflates to 20 MB: inflation stops at the header's size.
    ZipReader z(makeZip({{QStringLiteral("a.txt"), QByteArray(20 * 1024 * 1024, 'x'), true, 1024}}));
    QVERIFY(z.ok());
    bool ok = true;
    QVERIFY(z.read(QStringLiteral("a.txt"), &ok).isEmpty());
    QVERIFY(!ok);
    // an honest header over the caller's limit
    ZipReader z2(makeZip({{QStringLiteral("b.txt"), QByteArray(5 * 1024 * 1024, 'y'), true}}));
    QVERIFY(z2.read(QStringLiteral("b.txt"), &ok, 1024 * 1024).isEmpty());
    QVERIFY(!z2.read(QStringLiteral("b.txt"), &ok).isEmpty());
}

void TstRobust::normalDeflatedBookReads()
{
    auto book = EpubBook::open(bookWithChapter(chapterXhtml("<p>hello world</p>"), true));
    QVERIFY(book);
    auto doc = ChapterDocument::build(*book, 0, RenderOptions());
    QVERIFY(doc->plainText().contains(QLatin1String("hello world")));
}

void TstRobust::schemeLessAddressIsHttps()
{
    BookBridgeClient c;
    c.configure(QUrl(QStringLiteral("books.example.com:5758/koreader")), QStringLiteral("u"), QStringLiteral("p"));
    QCOMPARE(c.baseUrl().scheme(), QStringLiteral("https"));
    QCOMPARE(c.baseUrl().host(), QStringLiteral("books.example.com"));
    QCOMPARE(c.baseUrl().port(), 5758);
    c.configure(QUrl(QStringLiteral("books.example.com")), QStringLiteral("u"), QStringLiteral("p"));
    QCOMPARE(c.baseUrl().scheme(), QStringLiteral("https"));
}

void TstRobust::explicitHttpIsKept()
{
    BookBridgeClient c;
    c.configure(QUrl(QStringLiteral("http://192.168.1.5:5758/koreader/")), QStringLiteral("u"), QStringLiteral("p"));
    QCOMPARE(c.baseUrl().scheme(), QStringLiteral("http"));
    QCOMPARE(c.baseUrl().path(), QStringLiteral("/koreader"));
}

void TstRobust::downloadAboveTheLimitFails()
{
    MockBb srv;
    QTemporaryDir cache;
    const QByteArray blob(300 * 1024, 'z');
    srv.routes["GET /koreader/device-sync/manifest"] = {{200, manifestFor(QStringLiteral("b"), blob.size(), QStringLiteral("h"))}};
    srv.routes["GET /koreader/device-sync/books/b/download"] = {{200, blob, "application/epub+zip"}};
    BookBridgeClient c;
    c.configure(srv.base(), QStringLiteral("u"), QStringLiteral("p"));
    c.setCacheDir(cache.path());
    c.setMaxEpubBytes(100 * 1024);
    QSignalSpy man(&c, &BookBridgeClient::manifestReady), fail(&c, &BookBridgeClient::failed), ep(&c, &BookBridgeClient::epubReady);
    c.fetchManifest();
    QTRY_COMPARE(man.count(), 1);
    c.fetchEpub(QStringLiteral("b"));          // the manifest already says it is too big
    QCOMPARE(fail.count(), 1);
    QCOMPARE(srv.count("GET /koreader/device-sync/books/b/download"), 0);
    // a server that understates the size in the manifest is caught while downloading
    srv.routes["GET /koreader/device-sync/manifest"] = {{200, manifestFor(QStringLiteral("b"), 10, QStringLiteral("h"))}};
    c.fetchManifest();
    QTRY_COMPARE(man.count(), 2);
    c.fetchEpub(QStringLiteral("b"));
    QTRY_COMPARE(fail.count(), 2);
    QCOMPARE(ep.count(), 0);
    QVERIFY(QDir(cache.path()).entryList({QStringLiteral("epub-*")}, QDir::Files).isEmpty());
}

void TstRobust::cacheEvictsOldBooksAndClears()
{
    MockBb srv;
    QTemporaryDir cache;
    BookBridgeClient c;
    c.configure(srv.base(), QStringLiteral("u"), QStringLiteral("p"));
    c.setCacheDir(cache.path());
    c.setCacheLimits(2, 1LL << 30, 24);
    const QByteArray blob(2000, 'q');
    QSignalSpy man(&c, &BookBridgeClient::manifestReady), ep(&c, &BookBridgeClient::epubReady);
    int fetched = 0;
    for (const QString &id : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}) {
        srv.routes["GET /koreader/device-sync/manifest"] = {{200, manifestFor(id, blob.size(), QStringLiteral("h") + id)}};
        srv.routes["GET /koreader/device-sync/books/" + id.toLatin1() + "/download"] = {{200, blob}};
        c.fetchManifest();
        ++fetched;
        QTRY_COMPARE(man.count(), fetched);
        c.fetchEpub(id);
        QTRY_COMPARE(ep.count(), fetched);
        QTest::qWait(1100);   // distinct modification times
    }
    const QStringList left = QDir(cache.path()).entryList({QStringLiteral("epub-*")}, QDir::Files);
    QCOMPARE(left.size(), 2);                                   // the oldest is gone
    QVERIFY(!left.join(QLatin1Char(' ')).contains(QLatin1String("epub-a-")));
    // a new content hash for the same book replaces the old copy
    srv.routes["GET /koreader/device-sync/manifest"] = {{200, manifestFor(QStringLiteral("c"), blob.size(), QStringLiteral("hc2"))}};
    c.fetchManifest();
    QTRY_COMPARE(man.count(), 4);
    c.fetchEpub(QStringLiteral("c"));
    QTRY_COMPARE(ep.count(), 4);
    const QStringList after = QDir(cache.path()).entryList({QStringLiteral("epub-c-*")}, QDir::Files);
    QCOMPARE(after.size(), 1);
    QVERIFY(after[0].contains(QLatin1String("hc2")));
    // sign-out
    QFile other(QDir(cache.path()).filePath(QStringLiteral("annotations.json")));
    QVERIFY(other.open(QIODevice::WriteOnly));
    other.close();
    c.clearCache();
    QVERIFY(QDir(cache.path()).entryList({QStringLiteral("epub-*"), QStringLiteral("wordmap-*")}, QDir::Files).isEmpty());
    QVERIFY(other.exists());
}

QTEST_MAIN(TstRobust)
#include "tst_robust.moc"
