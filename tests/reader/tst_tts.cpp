// SPDX-License-Identifier: MIT
// "Listen to any ebook": TtsReader driven by a fake engine against the real reader on the tiny test EPUB.
#include "fake_tts.h"
#include "reader_controller.h"
#include "tts_reader.h"
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

static QByteArray fixture(const char *n)
{
    QFile f(QStringLiteral(ABP_FIXTURES_DIR "/") + QString::fromLatin1(n));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

struct MemStore : ITokenStore {
    void read(const QString &, std::function<void(const QString &, const QString &)> cb) override { cb({}, {}); }
    void write(const QString &, const QString &, std::function<void(const QString &)> cb) override { cb({}); }
    void remove(const QString &, std::function<void(const QString &)> cb) override { cb({}); }
};

class TstTts : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    MemStore m_store;
    std::unique_ptr<QSettings> m_settings;
    std::unique_ptr<ReaderController> m_r;
    FakeTtsEngine *m_fake = nullptr;
    TtsReader *m_tts = nullptr;

    void makeReader(bool withFake = true, double w = 260, double h = 120)
    {
        m_settings = std::make_unique<QSettings>(m_dir.filePath(QStringLiteral("s%1.ini").arg(QRandomGenerator::global()->generate())), QSettings::IniFormat);
        ReaderController::Options o;
        o.settings = m_settings.get();
        o.tokenStore = &m_store;
        o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
        m_fake = withFake ? new FakeTtsEngine : nullptr;
        o.ttsEngine = m_fake;
        m_r = std::make_unique<ReaderController>(o);
        m_r->setViewport(w, h, 1);
        m_tts = m_r->tts();
    }
    void openItem()
    {
        m_r->openEbookItem(QStringLiteral("item-1"), QStringLiteral("epub"));
        m_r->onEbookData(QStringLiteral("item-1"), fixture("tiny.epub"), QString());
        m_r->openReader();
        QVERIFY(m_r->isOpen());
    }
    QString plain(TextRange r) const { return m_r->chapterText().mid(r.start, r.end - r.start); }

private slots:
    void init() { m_tts = nullptr; }
    void unavailableWithoutAnEngine();
    void systemEngineSmoke();
    void startsAtTopOfPageAndHighlights();
    void sentenceDoneMovesOn();
    void pagesTurnWhenSpeechLeavesThePage();
    void continuesIntoNextChapter();
    void stopAtChapterEnd();
    void endOfBookStops();
    void pauseResume();
    void finishWhilePausedAdvancesOnResume();
    void manualPageTurnStops();
    void manualTocJumpStops();
    void closeStops();
    void rateAndVoiceSetters();
    void settingsPersist();
    void notForAudioFollowMode();
    void positionKeepsSaving();
    void highlightOffShowsNothing();
};

void TstTts::unavailableWithoutAnEngine()
{
    makeReader(false);
    if (systemTtsCompiledIn()) QSKIP("Qt TextToSpeech is compiled in; the compiled-out case is covered by an ABP_TTS=OFF build");
    QVERIFY(!m_tts->available());
    openItem();
    m_tts->start();
    QVERIFY(!m_tts->active());
    QVERIFY(m_tts->voices().isEmpty());
}

void TstTts::systemEngineSmoke()
{
    if (!systemTtsCompiledIn()) { QVERIFY(!createSystemTtsEngine(QStringLiteral("mock"))); return; }
    // the "mock" back end makes no sound; real speech is never started from a test
    auto e = createSystemTtsEngine(QStringLiteral("mock"));
    if (!e) QSKIP("Qt TextToSpeech has no mock back end here");
    e->setRate(0.5);
    QVERIFY(qFuzzyCompare(e->rate() + 2, 2.5));
    e->voices();
}

void TstTts::startsAtTopOfPageAndHighlights()
{
    makeReader();
    openItem();
    QVERIFY(m_tts->available());
    QCOMPARE(m_tts->stateName(), QStringLiteral("stopped"));
    QSignalSpy st(m_tts, &TtsReader::stateChanged);
    m_tts->start();
    QCOMPARE(m_tts->stateName(), QStringLiteral("speaking"));
    QCOMPARE(st.size(), 1);
    QCOMPARE(m_fake->spoken.size(), 1);
    QVERIFY(m_fake->speaking);
    const TextRange hl = m_r->currentSentenceRange();
    QVERIFY(hl.valid());
    // the first thing said is the sentence the highlight covers, and it starts on the page shown
    QCOMPARE(m_fake->spoken.first(), plain(hl).simplified());
    QVERIFY(hl.start >= m_r->pageStartOffset());
    QCOMPARE(m_r->currentSentence().simplified(), m_fake->spoken.first());
}

void TstTts::sentenceDoneMovesOn()
{
    makeReader();
    openItem();
    m_tts->start();
    const TextRange first = m_r->currentSentenceRange();
    m_fake->finishCurrent();
    QCOMPARE(m_fake->spoken.size(), 2);
    const TextRange second = m_r->currentSentenceRange();
    QVERIFY(second.start >= first.end);
    QCOMPARE(m_fake->spoken.last(), plain(second).simplified());
    QCOMPARE(m_r->currentSentence().simplified(), m_fake->spoken.last());
}

void TstTts::pagesTurnWhenSpeechLeavesThePage()
{
    makeReader(true, 260, 60);   // a very small page: a few lines
    openItem();
    QVERIFY(m_r->pageCount() > 2);
    QSignalSpy pages(m_r.get(), &ReaderController::pageChanged);
    m_tts->start();
    QCOMPARE(m_r->page(), 0);
    int guard = 0;
    while (m_r->page() == 0 && m_tts->speaking() && ++guard < 100) m_fake->finishCurrent();
    QVERIFY(m_r->page() >= 1);
    QVERIFY(m_tts->speaking());
    QVERIFY(pages.size() >= 1);
    // the spoken sentence starts on the page now showing
    QVERIFY(m_r->currentSentenceRange().start >= m_r->pageStartOffset());
    QCOMPARE(m_tts->stateName(), QStringLiteral("speaking"));   // a speech-driven turn is not a manual one
}

void TstTts::continuesIntoNextChapter()
{
    makeReader();
    openItem();
    const int spine0 = m_r->chapterSpine();
    QSignalSpy ch(m_r.get(), &ReaderController::chapterChanged);
    m_tts->start();
    int guard = 0;
    while (m_r->chapterSpine() == spine0 && m_tts->speaking() && ++guard < 200) m_fake->finishCurrent();
    QVERIFY(m_r->chapterSpine() > spine0);
    QVERIFY(m_tts->speaking());
    QVERIFY(ch.size() >= 1);
    QCOMPARE(m_r->page(), 0);
    QVERIFY(m_fake->spoken.last().contains(QLatin1String("Morning")) || m_fake->spoken.last().contains(QLatin1String("Two")));
    QVERIFY(m_r->currentSentenceRange().valid());
}

void TstTts::stopAtChapterEnd()
{
    makeReader();
    openItem();
    m_tts->setStopAtChapterEnd(true);
    const int spine0 = m_r->chapterSpine();
    m_tts->start();
    int guard = 0;
    while (m_tts->active() && ++guard < 200) m_fake->finishCurrent();
    QVERIFY(!m_tts->active());
    QCOMPARE(m_r->chapterSpine(), spine0);                  // did not go on
    QVERIFY(!m_r->currentSentenceRange().valid());          // highlight gone
}

void TstTts::endOfBookStops()
{
    makeReader();
    openItem();
    m_tts->start();
    int guard = 0;
    while (m_tts->active() && ++guard < 400) m_fake->finishCurrent();
    QVERIFY(!m_tts->active());
    QVERIFY(m_r->chapterSpine() > 0);
    QVERIFY(!m_fake->speaking);
}

void TstTts::pauseResume()
{
    makeReader();
    openItem();
    m_tts->start();
    m_tts->pause();
    QCOMPARE(m_tts->stateName(), QStringLiteral("paused"));
    QCOMPARE(m_fake->pauses, 1);
    QVERIFY(m_fake->isPaused);
    const TextRange r = m_r->currentSentenceRange();
    QVERIFY(r.valid());                                     // highlight stays while paused
    m_tts->toggle();                                        // Space
    QCOMPARE(m_tts->stateName(), QStringLiteral("speaking"));
    QCOMPARE(m_fake->resumes, 1);
    QCOMPARE(m_fake->spoken.size(), 1);                     // resumed, not restarted
    m_tts->toggle();
    QCOMPARE(m_tts->stateName(), QStringLiteral("paused"));
    m_tts->stop();
    QCOMPARE(m_tts->stateName(), QStringLiteral("stopped"));
    QVERIFY(m_fake->stops >= 1);
    QVERIFY(!m_r->currentSentenceRange().valid());
    m_tts->toggle();                                        // starts again
    QCOMPARE(m_tts->stateName(), QStringLiteral("speaking"));
}

void TstTts::finishWhilePausedAdvancesOnResume()
{
    makeReader();
    openItem();
    m_tts->start();
    m_tts->pause();
    m_fake->finishCurrent();                                // the engine had just finished when we paused
    QCOMPARE(m_fake->spoken.size(), 1);                     // nothing new while paused
    m_tts->resume();
    QCOMPARE(m_fake->spoken.size(), 2);
    QCOMPARE(m_tts->stateName(), QStringLiteral("speaking"));
}

void TstTts::manualPageTurnStops()
{
    makeReader(true, 260, 60);
    openItem();
    m_tts->start();
    QVERIFY(m_tts->speaking());
    m_r->nextPage();
    QCOMPARE(m_tts->stateName(), QStringLiteral("stopped"));
    QVERIFY(m_fake->stops >= 1);
    QCOMPARE(m_r->page(), 1);                               // the turn the user asked for stands
    QVERIFY(!m_r->currentSentenceRange().valid());
    const int n = m_fake->spoken.size();
    m_fake->finishCurrent();                                // a late callback from the engine does nothing
    QCOMPARE(m_fake->spoken.size(), n);
    m_tts->start();                                         // listening again starts at the top of the new page
    QVERIFY(m_r->currentSentenceRange().start >= m_r->pageStartOffset());
    m_r->prevPage();
    QVERIFY(!m_tts->active());
}

void TstTts::manualTocJumpStops()
{
    makeReader();
    openItem();
    m_tts->start();
    m_r->goToToc(1);
    QVERIFY(!m_tts->active());
}

void TstTts::closeStops()
{
    makeReader();
    openItem();
    m_tts->start();
    m_r->closeReader();
    QVERIFY(!m_tts->active());
    QVERIFY(!m_fake->speaking);
    m_tts->start();                                         // closed reader: refuses
    QVERIFY(!m_tts->active());
}

void TstTts::rateAndVoiceSetters()
{
    makeReader();
    openItem();
    QCOMPARE(m_tts->voices(), (QStringList{QStringLiteral("Ada"), QStringLiteral("Grace")}));
    m_tts->setRate(0.6);
    m_tts->setVoice(QStringLiteral("Grace"));
    QCOMPARE(m_fake->rateValue, 0.6);
    QCOMPARE(m_fake->voiceName, QStringLiteral("Grace"));
    m_tts->setRate(7);                                      // clamped
    QCOMPARE(m_tts->rate(), 1.0);
    m_tts->setRate(0.6);
    m_tts->start();
    QCOMPARE(m_fake->ratesAtSpeak.last(), 0.6);
    QCOMPARE(m_fake->voicesAtSpeak.last(), QStringLiteral("Grace"));
    m_tts->setRate(-0.4);                                   // mid-speech: the next sentence uses it
    m_fake->finishCurrent();
    QCOMPARE(m_fake->ratesAtSpeak.last(), -0.4);
    QVERIFY(m_tts->speaking());
}

void TstTts::settingsPersist()
{
    makeReader();
    m_tts->setRate(0.3);
    m_tts->setVoice(QStringLiteral("Ada"));
    m_tts->setStopAtChapterEnd(true);
    m_settings->sync();
    ReaderController::Options o;
    o.settings = m_settings.get();
    o.tokenStore = &m_store;
    o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
    auto *fake2 = new FakeTtsEngine;
    o.ttsEngine = fake2;
    ReaderController r2(o);
    QCOMPARE(r2.tts()->rate(), 0.3);
    QCOMPARE(r2.tts()->voice(), QStringLiteral("Ada"));
    QVERIFY(r2.tts()->stopAtChapterEnd());
    QVERIFY(r2.tts()->available());                         // applies them to the engine on first use
    QCOMPARE(fake2->rateValue, 0.3);
    QCOMPARE(fake2->voiceName, QStringLiteral("Ada"));
}

void TstTts::notForAudioFollowMode()
{
    makeReader();
    QVERIFY(!m_r->ebookOnly());
    m_tts->start();                                         // nothing open, not an ebook item
    QVERIFY(!m_tts->active());
    QCOMPARE(m_fake->spoken.size(), 0);
}

void TstTts::positionKeepsSaving()
{
    makeReader(true, 260, 60);
    openItem();
    m_tts->start();
    int guard = 0;
    while (m_r->page() == 0 && m_tts->speaking() && ++guard < 100) m_fake->finishCurrent();
    QVERIFY(m_r->page() >= 1);
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    m_r->closeReader();                                     // flushes the debounced save
    QCOMPARE(saved.size(), 1);
    QVERIFY(saved.first().at(1).toString().startsWith(QLatin1String("epubcfi(")));
    QVERIFY(saved.first().at(2).toDouble() > 0.0);
}

void TstTts::highlightOffShowsNothing()
{
    makeReader();
    openItem();
    m_r->setHighlight(false);
    m_tts->start();
    QVERIFY(m_tts->speaking());
    QVERIFY(!m_r->currentSentenceRange().valid());
    QCOMPARE(m_fake->spoken.size(), 1);                     // still reads aloud
}

QTEST_MAIN(TstTts)
#include "tst_tts.moc"
