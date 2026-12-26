// SPDX-License-Identifier: MIT
#include "tts_reader.h"
#include "reader_controller.h"
#include <QRegularExpression>

namespace abp {

TtsReader::TtsReader(ReaderController *reader, QSettings *settings, std::unique_ptr<TtsEngine> engine)
    : QObject(reader), m_reader(reader), m_settings(settings), m_engine(std::move(engine)), m_engineTried(m_engine != nullptr)
{
    m_rate = qBound(-1.0, m_settings->value(QStringLiteral("reader/tts/rate"), 0.0).toDouble(), 1.0);
    m_voice = m_settings->value(QStringLiteral("reader/tts/voice")).toString();
    m_stopAtEnd = m_settings->value(QStringLiteral("reader/tts/stopAtChapterEnd"), false).toBool();
    connect(m_reader, &ReaderController::userNavigated, this, &TtsReader::stop);   // never fight a manual page turn
    connect(m_reader, &ReaderController::openChanged, this, &TtsReader::onBookChanged);
    connect(m_reader, &ReaderController::ebookOnlyChanged, this, &TtsReader::onBookChanged);
    // The next chapter is built in the background: reading goes on from its first sentence when it is on show.
    connect(m_reader, &ReaderController::chapterLoaded, this, [this] {
        if (!m_awaitChapter) return;
        m_awaitChapter = false;
        m_index = -1;
        if (m_state == Speaking) advance();
        else if (m_state == Paused) m_pendingAdvance = true;
    });
}

TtsReader::~TtsReader() = default;

TtsEngine *TtsReader::engine() const
{
    TtsReader *self = const_cast<TtsReader *>(this);
    if (!m_engineTried) {
        m_engineTried = true;
        m_engine = createSystemTtsEngine();
    }
    if (m_engine && !m_wired) {   // wire up on first use
        m_wired = true;
        m_engine->setParent(self);
        connect(m_engine.get(), &TtsEngine::finished, self, &TtsReader::onFinished);
        connect(m_engine.get(), &TtsEngine::failed, self, [self](const QString &msg) { self->setError(msg); self->stop(); });
        m_engine->setRate(m_rate);
        if (!m_voice.isEmpty()) m_engine->setVoice(m_voice);
    }
    return m_engine.get();
}

bool TtsReader::available() const { return engine() != nullptr; }

QString TtsReader::stateName() const
{
    return m_state == Speaking ? QStringLiteral("speaking") : m_state == Paused ? QStringLiteral("paused") : QStringLiteral("stopped");
}

QStringList TtsReader::voices() const { return available() ? m_engine->voices() : QStringList(); }

void TtsReader::setRate(double r)
{
    r = qBound(-1.0, r, 1.0);
    if (qFuzzyCompare(r + 2, m_rate + 2)) return;
    m_rate = r;
    m_settings->setValue(QStringLiteral("reader/tts/rate"), r);
    if (available()) m_engine->setRate(r);   // takes effect from the next sentence
    emit settingsChanged();
}

void TtsReader::setVoice(const QString &v)
{
    if (v == m_voice) return;
    m_voice = v;
    m_settings->setValue(QStringLiteral("reader/tts/voice"), v);
    if (available()) m_engine->setVoice(v);
    emit settingsChanged();
}

void TtsReader::setStopAtChapterEnd(bool on)
{
    if (on == m_stopAtEnd) return;
    m_stopAtEnd = on;
    m_settings->setValue(QStringLiteral("reader/tts/stopAtChapterEnd"), on);
    emit settingsChanged();
}

void TtsReader::setState(State s)
{
    if (s == m_state) return;
    m_state = s;
    emit stateChanged();
}

void TtsReader::setError(const QString &e)
{
    if (e == m_error) return;
    m_error = e;
    emit errorChanged();
}

void TtsReader::start()
{
    if (!available() || !m_reader->isOpen() || !m_reader->ebookOnly()) return;
    if (m_state != Stopped) stop();
    setError({});
    const SentenceIndex &s = m_reader->sentenceIndex();
    const QString &text = m_reader->chapterText();
    int off = m_reader->pageStartOffset();
    while (off < text.size() && text[off].isSpace()) ++off;
    int idx = s.indexAt(off);
    if (idx < 0) idx = 0;
    TextRange first = s.at(idx);
    if (first.end <= off) { ++idx; first = s.at(idx); }          // only whitespace of this sentence is on the page
    else if (first.start < off) first.start = off;                // a sentence that began on the previous page: its tail
    setState(Speaking);
    m_pendingAdvance = false;
    if (!first.valid()) { m_index = idx - 1; advance(); return; }
    speakFrom(idx, first);
}

void TtsReader::speakFrom(int index, TextRange r)
{
    m_index = index;
    m_reader->speakAt(r);
    m_engine->speak(m_reader->chapterText().mid(r.start, r.end - r.start).simplified());
}

// Next sentence with something to say; crosses into the next chapter, or stops.
void TtsReader::advance()
{
    static const QRegularExpression speakable(QStringLiteral("[\\p{L}\\p{N}]"));
    for (;;) {
        ++m_index;
        while (m_index >= m_reader->sentenceIndex().count()) {
            if (m_stopAtEnd || !m_reader->advanceChapterForSpeech()) { stop(); return; }
            if (m_reader->chapterLoading()) { m_awaitChapter = true; return; }   // continues from the chapterLoaded signal
            m_index = 0;
        }
        const TextRange r = m_reader->sentenceIndex().at(m_index);
        if (r.valid() && m_reader->chapterText().mid(r.start, r.end - r.start).contains(speakable)) {
            speakFrom(m_index, r);
            return;
        }
    }
}

void TtsReader::onFinished()
{
    if (m_state == Paused) { m_pendingAdvance = true; return; }
    if (m_state == Speaking) advance();
}

void TtsReader::pause()
{
    if (m_state != Speaking) return;
    setState(Paused);
    m_engine->pause();
}

void TtsReader::resume()
{
    if (m_state != Paused) return;
    setState(Speaking);
    if (m_pendingAdvance) { m_pendingAdvance = false; advance(); }
    else m_engine->resume();
}

void TtsReader::toggle()
{
    if (m_state == Stopped) start();
    else if (m_state == Speaking) pause();
    else resume();
}

void TtsReader::stop()
{
    if (m_state == Stopped) return;
    setState(Stopped);
    m_pendingAdvance = false;
    m_awaitChapter = false;
    m_index = -1;
    if (m_engine) m_engine->stop();
    m_reader->clearSpoken();
}

void TtsReader::onBookChanged()
{
    if (!m_reader->isOpen() || !m_reader->ebookOnly()) stop();
    emit availableChanged();
}

} // namespace abp
