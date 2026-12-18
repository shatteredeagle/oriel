// SPDX-License-Identifier: MIT
// TtsEngine: the speech back end behind "Listen to any ebook". One utterance at a time; everything is asynchronous
// (calls return at once, `finished` arrives from the event loop). TtsReader only talks to this interface, so tests use a
// fake. The real one (SystemTtsEngine) wraps Qt TextToSpeech and exists only when that module was found at build time.
#pragma once
#include <QObject>
#include <QStringList>
#include <memory>

namespace abp {

class TtsEngine : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual QStringList voices() const = 0;          // display names, for the current locale
    virtual QString voice() const = 0;               // "" = engine default
    virtual void setVoice(const QString &name) = 0;  // unknown names are ignored
    virtual double rate() const = 0;                 // -1 (slow) .. 1 (fast), 0 = normal
    virtual void setRate(double rate) = 0;           // applies from the next utterance
    virtual void speak(const QString &text) = 0;     // replaces whatever is being spoken
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void stop() = 0;                         // silent: no `finished` follows

signals:
    void finished();                                 // the last speak() was spoken to its end
    void failed(const QString &message);
};

// The system speech engine, or null when the build has no Qt TextToSpeech or no back end starts. `backend` names a Qt
// TextToSpeech plugin ("" = default; "mock" is silent and useful in tests).
std::unique_ptr<TtsEngine> createSystemTtsEngine(const QString &backend = QString());
bool systemTtsCompiledIn();

} // namespace abp
