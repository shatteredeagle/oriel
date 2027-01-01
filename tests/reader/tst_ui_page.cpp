// SPDX-License-Identifier: MIT
// The real ReaderView.qml on the real ReaderController and image provider (software renderer, offscreen): the page
// shows text, a tap turns it, the follow/jump controls appear, the theme changes the pixels.
#include "mock_bb.h"
#include "reader_controller.h"
#include "reader_image_provider.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

static QByteArray fixture(const char *n)
{
    QFile f(QStringLiteral(ABP_FIXTURES_DIR "/") + QString::fromLatin1(n));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

struct MemStore : ITokenStore {
    QHash<QString, QString> d;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(d.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { d[a] = t; cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { d.remove(a); cb({}); }
};

class TstUiPage : public QObject {
    Q_OBJECT
    static QQuickItem *findByText(QQuickItem *root, const QString &text)
    {
        if (root->property("text").toString() == text && root->isVisible() && root->metaObject()->indexOfSignal("clicked()") >= 0) return root;
        for (QQuickItem *c : root->childItems())
            if (QQuickItem *r = findByText(c, text)) return r;
        return nullptr;
    }
    static int nonBackground(const QImage &img, QColor bg)
    {
        int n = 0;
        for (int y = 0; y < img.height(); y += 2)
            for (int x = 0; x < img.width(); x += 2) n += QColor(img.pixel(x, y)) != bg;
        return n;
    }
private slots:
    void realViewShowsAndTurnsPages();
    void realViewScrollsAndAnswersKeys();
};

void TstUiPage::realViewShowsAndTurnsPages()
{
    QQuickStyle::setStyle(QStringLiteral("Fusion"));
    MockBb srv;
    const QByteArray epub = fixture("tiny.epub");
    srv.routes["GET /koreader/device-sync/manifest"] = {{200, QJsonDocument(QJsonObject{{"books", QJsonArray{QJsonObject{
        {"abs_id", "b"}, {"title", "T"}, {"size", epub.size()}, {"content_hash", "h"}, {"download_path", "/koreader/device-sync/books/b/download"}}}}}).toJson()}};
    srv.routes["GET /koreader/device-sync/books/b/download"] = {{200, epub, "application/epub+zip"}};
    srv.routes["GET /koreader/device-sync/books/b/word-map"] = {{200, fixture("tiny-wordmap.json")}};
    QTemporaryDir dir;
    MemStore store;
    QSettings settings(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
    ReaderController::Options o;
    o.settings = &settings;
    o.tokenStore = &store;
    o.cacheDir = dir.filePath(QStringLiteral("c"));
    ReaderController reader(o);
    reader.saveServer(srv.base().toString(), QStringLiteral("u"), QStringLiteral("p"));
    reader.setFontSize(16);
    reader.setTheme(QStringLiteral("light"));
    reader.probe(QStringLiteral("b"));
    QTRY_VERIFY(reader.available());
    const WordMap map = WordMap::parse(fixture("tiny-wordmap.json"));

    QQmlEngine engine;
    engine.addImageProvider(QStringLiteral("reader"), new ReaderImageProvider(&reader));
    engine.addImportPath(QStringLiteral(ABP_QML_DIR));
    QQuickView view(&engine, nullptr);
    view.setInitialProperties({{QStringLiteral("reader"), QVariant::fromValue(&reader)}});
    view.setSource(QUrl::fromLocalFile(QStringLiteral(ABP_QML_DIR "/views/ReaderView.qml")));
    QVERIFY2(view.status() == QQuickView::Ready, qPrintable(view.errors().value(0).toString()));
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(420, 360);   // narrow and short: several pages even for the tiny book
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    // the view opens the reader when it becomes visible (the app does this by switching page); here we do it directly
    reader.openReader();
    QTRY_VERIFY(reader.isOpen());
    reader.onAudioPosition(map.timeAt(0));
    QTRY_VERIFY(reader.pageCount() > 1);
    QImage shot;
    // text pixels exist on the page area: more than a handful differ from the page colour (wait for the scene graph to paint it)
    QTRY_VERIFY2(!(shot = view.grabWindow()).isNull() && nonBackground(shot, reader.pageColor()) > 400, "the page has visible content");
    QQuickItem *root = view.rootObject();
    QVERIFY(!findByText(root, QStringLiteral("Jump to audio")));

    // tap on the right of the page: next page, follow pauses, "Jump to audio" shows
    const int rev = reader.revision();
    QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(view.width() * 3 / 4, view.height() / 2));
    QTRY_COMPARE(reader.page(), 1);
    QVERIFY(reader.revision() > rev);
    QVERIFY(!reader.following());
    QTRY_VERIFY(findByText(root, QStringLiteral("Jump to audio")));
    const QImage shot2 = view.grabWindow();
    QVERIFY(shot2 != shot);

    // tap on the left edge: back to the audio's page, follow resumes by itself
    QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(view.width() / 2 - 150, view.height() / 2));
    QTRY_COMPARE(reader.page(), 0);
    QVERIFY(reader.following());
    QTRY_VERIFY(!findByText(root, QStringLiteral("Jump to audio")));

    // the highlight shows up in the real window, and the theme changes the pixels
    reader.onAudioPosition(map.timeAt(2));
    auto markPixels = [&view] {
        const QImage img = view.grabWindow();
        int n = 0;
        for (int y = 0; y < img.height(); y += 2)
            for (int x = 0; x < img.width(); x += 2) n += QColor(img.pixel(x, y)) == QColor("#ffe98a");
        return n;
    };
    QTRY_VERIFY2(markPixels() > 100, "sentence highlight visible in the window");
    reader.setHighlight(false);
    QTRY_COMPARE(markPixels(), 0);
    reader.setTheme(QStringLiteral("dark"));
    QTRY_VERIFY(nonBackground(view.grabWindow(), QColor("#1d1e20")) > 300);
    const QString out = qEnvironmentVariable("ABP_UI_SHOT");
    if (!out.isEmpty()) { reader.setTheme(QStringLiteral("sepia")); reader.setHighlight(true); QTest::qWait(80); view.grabWindow().save(out); }
    reader.closeReader();
}

// The real view in scroll mode on a plain ebook: the wheel moves the text pixel by pixel, the keys (Down, End, Home, Space,
// Ctrl+End) move it, nothing turns on a click, and the window shows what the controller drew.
void TstUiPage::realViewScrollsAndAnswersKeys()
{
    QTemporaryDir dir;
    MemStore store;
    QSettings settings(dir.filePath(QStringLiteral("s2.ini")), QSettings::IniFormat);
    ReaderController::Options o;
    o.settings = &settings;
    o.tokenStore = &store;
    o.cacheDir = dir.filePath(QStringLiteral("c2"));
    o.annotationsPath = dir.filePath(QStringLiteral("a2.json"));
    ReaderController reader(o);
    reader.setFontSize(16);
    reader.setTheme(QStringLiteral("light"));
    reader.setLayoutMode(QStringLiteral("scroll"));

    QQmlEngine engine;
    engine.addImageProvider(QStringLiteral("reader"), new ReaderImageProvider(&reader));
    engine.addImportPath(QStringLiteral(ABP_QML_DIR));
    QQuickView view(&engine, nullptr);
    view.setInitialProperties({{QStringLiteral("reader"), QVariant::fromValue(&reader)}});
    view.setSource(QUrl::fromLocalFile(QStringLiteral(ABP_QML_DIR "/views/ReaderView.qml")));
    QVERIFY2(view.status() == QQuickView::Ready, qPrintable(view.errors().value(0).toString()));
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(420, 300);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    view.requestActivate();

    reader.openEbookItem(QStringLiteral("e1"), QStringLiteral("epub"));
    reader.onEbookData(QStringLiteral("e1"), fixture("links.epub"), {});
    QTRY_VERIFY(reader.isOpen());
    QTRY_COMPARE(reader.effectiveMode(), QStringLiteral("scroll"));     // the desktop view turns the modes on
    QTRY_VERIFY(reader.scrollSize() < 1);
    QTest::qWait(150);
    QCOMPARE(reader.scrollPosition(), 0.0);
    const QImage top = view.grabWindow();
    QVERIFY(nonBackground(top, reader.pageColor()) > 400);

    // wheel: three notches down
    QQuickItem *stage = view.rootObject()->property("stage").value<QQuickItem *>();
    QVERIFY(stage);
    const QPointF inStage = stage->mapToScene(QPointF(stage->width() / 2, stage->height() / 2));
    for (int i = 0; i < 3; ++i) {
        QWheelEvent w(inStage, view.mapToGlobal(inStage), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&view, &w);
    }
    QTRY_VERIFY(reader.scrollPosition() > 0);
    const double afterWheel = reader.scrollPosition();
    QTRY_VERIFY(view.grabWindow() != top);                              // the window shows the scrolled text
    QCOMPARE(reader.page() >= 0, true);

    // let the wheel scroll finish before measuring: on a slow runner it is still animating here, and that is not the click's doing
    {
        double last = -1; int stable = 0;
        for (int i = 0; i < 100 && stable < 6; ++i) { QTest::qWait(50); const double p = reader.scrollPosition(); stable = (p == last) ? stable + 1 : 0; last = p; }
    }

    // a click does nothing in scroll mode (it would turn the page in the others)
    const int startBefore = reader.viewStart();
    QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(view.width() * 3 / 4, view.height() / 2));
    QTest::qWait(350);
    QCOMPARE(reader.viewStart(), startBefore);

    // keys
    QTest::keyClick(&view, Qt::Key_Down);
    QTRY_VERIFY(reader.scrollPosition() > afterWheel);
    QTest::keyClick(&view, Qt::Key_End);
    QTRY_VERIFY(reader.atChapterEnd());
    QTest::keyClick(&view, Qt::Key_Home);
    QTRY_VERIFY(reader.atChapterStart());
    QTest::keyClick(&view, Qt::Key_PageDown);                 // Space is the player's play/pause, never a page key
    QTRY_VERIFY(reader.scrollPosition() > 0);
    QTest::keyClick(&view, Qt::Key_PageUp);
    QTRY_VERIFY(reader.atChapterStart());
    const int spine = reader.chapterSpine();
    QTest::keyClick(&view, Qt::Key_End, Qt::ControlModifier);
    QTRY_VERIFY(reader.chapterSpine() > spine);
    QVERIFY(reader.atChapterEnd());
    // while a text field has focus the page keys are quiet
    QQuickItem *root = view.rootObject();
    QVERIFY(QMetaObject::invokeMethod(root, "openSearch"));
    QTest::qWait(50);
    const int sp2 = reader.chapterSpine();
    const double pos2 = reader.scrollPosition();
    QTest::keyClick(&view, Qt::Key_Home);
    QTest::keyClick(&view, Qt::Key_PageUp);
    QTest::qWait(60);
    QCOMPARE(reader.chapterSpine(), sp2);
    QCOMPARE(reader.scrollPosition(), pos2);
    reader.closeReader();
}

QTEST_MAIN(TstUiPage)
#include "tst_ui_page.moc"
