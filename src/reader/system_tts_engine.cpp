// SPDX-License-Identifier: MIT
#include "tts_engine.h"
#ifdef ABP_HAVE_TTS
#include <QTextToSpeech>
#include <QVoice>
#endif

namespace abp {

#ifdef ABP_HAVE_TTS
namespace {
class SystemTtsEngine : public TtsEngine {
public:
    explicit SystemTtsEngine(const QString &backend) : m_tts(backend.isEmpty() ? new QTextToSpeech(this) : new QTextToSpeech(backend, this))
    {
        connect(m_tts, &QTextToSpeech::stateChanged, this, &SystemTtsEngine::onState);
        m_canPause = m_tts->engineCapabilities().testFlag(QTextToSpeech::Capability::PauseResume);
    }
    bool ok() const { return m_tts->state() != QTextToSpeech::Error; }

    QStringList voices() const override
    {
        QStringList out;
        for (const QVoice &v : m_tts->availableVoices()) out << v.name();
        return out;
    }
    QString voice() const override { return m_tts->voice().name(); }
    void setVoice(const QString &name) override
    {
        for (const QVoice &v : m_tts->availableVoices())
            if (v.name() == name) { m_tts->setVoice(v); return; }
    }
    double rate() const override { return m_tts->rate(); }
    void setRate(double r) override { m_tts->setRate(qBound(-1.0, r, 1.0)); }
    void speak(const QString &text) override
    {
        m_active = true;
        m_started = false;   // a Ready left over from stop() or the previous sentence must not end this one
        m_last = text;
        m_tts->say(text);
    }
    void pause() override
    {
        if (m_canPause) { m_tts->pause(); return; }
        m_active = false;    // no native pause: stop, and say the sentence again on resume
        m_tts->stop();
    }
    void resume() override
    {
        if (m_canPause) m_tts->resume();
        else if (!m_last.isEmpty()) speak(m_last);
    }
    void stop() override
    {
        m_active = false;
        m_tts->stop();
    }

private:
    void onState(QTextToSpeech::State s)
    {
        if (s == QTextToSpeech::Speaking || s == QTextToSpeech::Synthesizing) m_started = true;
        else if (s == QTextToSpeech::Error) { m_active = false; emit failed(m_tts->errorString()); }
        else if (s == QTextToSpeech::Ready && m_active && m_started) { m_active = false; emit finished(); }
    }
    QTextToSpeech *m_tts;
    bool m_canPause = false, m_active = false, m_started = false;
    QString m_last;
};
} // namespace

std::unique_ptr<TtsEngine> createSystemTtsEngine(const QString &backend)
{
    auto e = std::make_unique<SystemTtsEngine>(backend);
    if (!e->ok()) return nullptr;
    return e;
}
bool systemTtsCompiledIn() { return true; }
#else
std::unique_ptr<TtsEngine> createSystemTtsEngine(const QString &) { return nullptr; }
bool systemTtsCompiledIn() { return false; }
#endif

} // namespace abp
