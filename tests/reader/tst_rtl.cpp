// SPDX-License-Identifier: MIT
// Right-to-left books: detection in EpubBook (page-progression-direction rtl, dir=rtl), the controller's page order in a
// spread, text direction in a page, and that a left-to-right book is untouched. The books are built in memory (epub_maker.h).
// The mirrored arrow keys and swipes are in mockups/tests/tst_reader_keys.qml (they live in QML).
#include "epub_maker.h"
#include "epub_book.h"
#include "reader_controller.h"
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

struct MemStore : ITokenStore {
    void read(const QString &, std::function<void(const QString &, const QString &)> cb) override { cb({}, {}); }
    void write(const QString &, const QString &, std::function<void(const QString &)> cb) override { cb({}); }
    void remove(const QString &, std::function<void(const QString &)> cb) override { cb({}); }
};

static QString hebrew(int words)
{
    static const QStringList w = {QStringLiteral("שלום"), QStringLiteral("עולם"), QStringLiteral("ספר"), QStringLiteral("קטן"), QStringLiteral("לילה"), QStringLiteral("טוב")};
    QStringList out;
    for (int i = 0; i < words; ++i) out << w[(i * 5 + i / 4) % w.size()];
    return out.join(QLatin1Char(' ')) + QLatin1Char('.');
}

class TstRtl : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    MemStore m_store;
    std::unique_ptr<QSettings> m_settings;
    std::unique_ptr<ReaderController> m_r;

    static QByteArray book(bool rtl, bool longText, epubmaker::Options o = {})
    {
        QList<QPair<QString, QString>> ch;
        for (int c = 0; c < 2; ++c) {
            QString body;
            const int paras = longText ? 60 : 1;
            for (int p = 0; p < paras; ++p)
                body += QStringLiteral("<p>%1</p>").arg(rtl ? hebrew(longText ? 40 : 2) : epubmaker::lorem(longText ? 40 : 2, p));
            ch << qMakePair(QStringLiteral("C%1").arg(c), body);
        }
        return epubmaker::make(ch, o);
    }
    void open(const QByteArray &epub, const QString &mode, double w, double h)
    {
        m_r.reset();
        m_settings = std::make_unique<QSettings>(m_dir.filePath(QStringLiteral("s%1.ini").arg(QRandomGenerator::global()->generate())), QSettings::IniFormat);
        ReaderController::Options o;
        o.settings = m_settings.get();
        o.tokenStore = &m_store;
        o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
        o.annotationsPath = m_dir.filePath(QStringLiteral("a.json"));
        m_r = std::make_unique<ReaderController>(o);
        m_r->setModesEnabled(true);
        m_r->setLayoutMode(mode);
        m_r->setViewport(w, h, 1);
        m_r->openEbookItem(QStringLiteral("rtl"), QStringLiteral("epub"));
        m_r->onEbookData(QStringLiteral("rtl"), epub, QString());
        m_r->openReader();
        QVERIFY(m_r->isOpen());
    }
    // horizontal extent of the ink in an image
    static QPair<int, int> inkSpan(const QImage &img, const QColor &bg)
    {
        int lo = img.width(), hi = -1;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x)
                if (QColor(img.pixel(x, y)) != bg) { lo = qMin(lo, x); hi = qMax(hi, x); }
        return {lo, hi};
    }
private slots:
    void detectsPageProgressionDirection();
    void detectsDirOnHtml();
    void leftToRightBooksAreUntouched();
    void textRunsAndAlignsRightToLeft();
    void spreadHasItsFirstPageOnTheRight();
    void ltrSpreadHasItsFirstPageOnTheLeft();
};

void TstRtl::detectsPageProgressionDirection()
{
    epubmaker::Options o;
    o.rtlSpine = true;
    QString err;
    auto b = EpubBook::open(book(true, false, o), &err);
    QVERIFY2(b, qPrintable(err));
    QVERIFY(b->rtl());
    open(book(true, false, o), QStringLiteral("paged"), 400, 300);
    QVERIFY(m_r->rtl());
}

void TstRtl::detectsDirOnHtml()
{
    epubmaker::Options o;
    o.rtlHtml = true;
    auto b = EpubBook::open(book(true, false, o));
    QVERIFY(b && b->rtl());
}

void TstRtl::leftToRightBooksAreUntouched()
{
    auto b = EpubBook::open(book(false, false));
    QVERIFY(b && !b->rtl());
    // an explicit ltr progression wins over a stray dir attribute; with none stated the document's dir counts
    epubmaker::Options o;
    o.rtlHtml = true;
    o.ltrSpine = true;
    QVERIFY(!EpubBook::open(book(false, false, o))->rtl());
    o.ltrSpine = false;
    QVERIFY(EpubBook::open(book(false, false, o))->rtl());
    open(book(false, false), QStringLiteral("paged"), 400, 300);
    QVERIFY(!m_r->rtl());
}

void TstRtl::textRunsAndAlignsRightToLeft()
{
    epubmaker::Options o;
    o.rtlSpine = true;
    open(book(true, false, o), QStringLiteral("paged"), 400, 300);
    const QImage img = m_r->renderPage();
    const auto span = inkSpan(img, m_r->pageColor());
    QVERIFY2(span.second > 380 && span.first > 200, qPrintable(QStringLiteral("%1..%2").arg(span.first).arg(span.second)));   // a short line sits at the right edge
    open(book(false, false), QStringLiteral("paged"), 400, 300);
    const auto ltr = inkSpan(m_r->renderPage(), m_r->pageColor());
    QVERIFY2(ltr.first < 20 && ltr.second < 200, qPrintable(QStringLiteral("%1..%2").arg(ltr.first).arg(ltr.second)));
}

void TstRtl::spreadHasItsFirstPageOnTheRight()
{
    epubmaker::Options o;
    o.rtlSpine = true;
    open(book(true, true, o), QStringLiteral("spread"), 1000, 200);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->pageCount() > 3, 2000);
    QCOMPARE(m_r->effectiveMode(), QStringLiteral("spread"));
    const double colW = (1000 - ReaderController::kSpreadGap) / 2;
    const int first = m_r->viewStart();
    QVERIFY2(m_r->offsetRect(first).x() >= colW, "the first page of the pair is the right one");
    QVERIFY2(m_r->offsetRect(m_r->viewEnd() - 2).x() < colW, "the second page is on the left");
    const QColor bg = m_r->pageColor();
    const QImage img = m_r->renderPage();
    QVERIFY(inkSpan(img.copy(0, 0, 450, 200), bg).second >= 0);
    QVERIFY(inkSpan(img.copy(550, 0, 450, 200), bg).second >= 0);
    // a click in the right column picks text from the first page, one in the left column from the second
    m_r->selectWordAt(colW + ReaderController::kSpreadGap + 200, 8);
    QVERIFY(m_r->hasSelection());
    const int rightPick = m_r->selectionRange().start;
    m_r->clearSelection();
    m_r->selectWordAt(200, 8);
    QVERIFY(m_r->hasSelection());
    const int leftPick = m_r->selectionRange().start;
    QVERIFY2(rightPick < leftPick, qPrintable(QStringLiteral("%1 %2").arg(rightPick).arg(leftPick)));
    QVERIFY(m_r->selectionRect().right() <= colW + 1);
    // the pair still moves by two
    const int p = m_r->page();
    m_r->nextPage();
    QCOMPARE(m_r->page(), p + 2);
}

void TstRtl::ltrSpreadHasItsFirstPageOnTheLeft()
{
    open(book(false, true), QStringLiteral("spread"), 1000, 200);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->pageCount() > 3, 2000);
    const double colW = (1000 - ReaderController::kSpreadGap) / 2;
    QVERIFY(m_r->offsetRect(m_r->viewStart()).x() < colW);
    QVERIFY(m_r->offsetRect(m_r->viewEnd() - 2).x() >= colW);
}

QTEST_MAIN(TstRtl)
#include "tst_rtl.moc"
