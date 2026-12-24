// SPDX-License-Identifier: MIT
// Reader relayout speed on a big book (a window resize or a phone rotation lays the chapter out again).
// The thresholds are generous (several times what a slow CI box needs); they catch "relayout became quadratic" or
// "the cache stopped working", not small drifts.
#include "epub_maker.h"
#include "reader_controller.h"
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

struct MemStore : ITokenStore {
    void read(const QString &, std::function<void(const QString &, const QString &)> cb) override { cb({}, {}); }
    void write(const QString &, const QString &, std::function<void(const QString &)> cb) override { cb({}); }
    void remove(const QString &, std::function<void(const QString &)> cb) override { cb({}); }
};

class TstPerf : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    MemStore m_store;
    std::unique_ptr<QSettings> m_settings;
    std::unique_ptr<ReaderController> m_r;
    QByteArray m_book;

    // 3 chapters; the middle one is big (about 90 000 words, hundreds of pages on a phone)
    static QByteArray bigBook()
    {
        QList<QPair<QString, QString>> ch;
        for (int c = 0; c < 3; ++c) {
            QString body = QStringLiteral("<h1>Chapter %1</h1>").arg(c);
            const int paras = c == 1 ? 1500 : 40;
            for (int p = 0; p < paras; ++p) body += QStringLiteral("<p>%1</p>").arg(epubmaker::lorem(60, p));
            ch << qMakePair(QStringLiteral("Chapter %1").arg(c), body);
        }
        return epubmaker::make(ch);
    }
    void open(const QString &mode, double w, double h)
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
        m_r->openEbookItem(QStringLiteral("big"), QStringLiteral("epub"));
        m_r->onEbookData(QStringLiteral("big"), m_book, QString());
        m_r->openReader();
        QVERIFY(m_r->isOpen());
    }
    // Wall-clock budgets are generous on a developer machine and 5x wider on shared CI runners (CI is set by GitHub Actions);
    // ABP_PERF_SCALE overrides the factor.
    static int budgetScale()
    {
        bool ok = false;
        const int v = qEnvironmentVariableIntValue("ABP_PERF_SCALE", &ok);
        if (ok && v > 0) return v;
        return qEnvironmentVariableIsSet("CI") ? 5 : 1;
    }
    // resize and wait until the new layout is on show; returns milliseconds from the call
    qint64 resizeAndWait(double w, double h)
    {
        QElapsedTimer t;
        t.start();
        const int rev = m_r->revision();
        m_r->setViewport(w, h, 1);
        for (int i = 0; i < 500 && m_r->revision() == rev; ++i) QTest::qWait(10);
        return t.elapsed();
    }
private slots:
    void initTestCase() { m_book = bigBook(); QVERIFY(m_book.size() > 100000); }
    void rotateBackAndForth();
    void dragResizeDebounces();
};

void TstPerf::rotateBackAndForth()
{
    open(QStringLiteral("paged"), 390, 800);
    m_r->nextChapter();
    QTRY_VERIFY(m_r->pageCount() > 100);
    const int pages = m_r->pageCount();
    qInfo() << "pages portrait" << pages;
    QVERIFY(pages > 100);
    m_r->chapterStart();
    const int keep = m_r->viewStart();
    const qint64 first = resizeAndWait(800, 390);       // new size: has to lay out
    qInfo() << "rotate to landscape ms" << first << "pages" << m_r->pageCount();
    const qint64 back = resizeAndWait(390, 800);        // back: the laid-out chapter is cached
    qInfo() << "rotate back ms" << back;
    QCOMPARE(m_r->pageCount(), pages);
    QVERIFY(qAbs(m_r->viewStart() - keep) < 400);        // the place is kept (within a page)
    QVERIFY2(first < 6000 * budgetScale(), qPrintable(QString::number(first)));
    QVERIFY2(back < 1500 * budgetScale(), qPrintable(QString::number(back)));
}

void TstPerf::dragResizeDebounces()
{
    open(QStringLiteral("paged"), 390, 800);
    m_r->nextChapter();
    QTRY_VERIFY(m_r->pageCount() > 100);
    QElapsedTimer t;
    t.start();
    for (int i = 0; i < 40; ++i) { m_r->setViewport(390 + i * 3, 800, 1); QTest::qWait(8); }   // a drag: many sizes, 8 ms apart
    QTest::qWait(600);
    qInfo() << "drag resize total ms" << t.elapsed();
    QVERIFY2(t.elapsed() < 6000 * budgetScale(), qPrintable(QString::number(t.elapsed())));
    QVERIFY(m_r->pageCount() > 0);
}

QTEST_MAIN(TstPerf)
#include "tst_perf.moc"
