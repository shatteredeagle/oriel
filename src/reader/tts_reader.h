// SPDX-License-Identifier: MIT
// TtsReader: "Listen to any ebook". Reads the open ebook aloud sentence by sentence (SentenceIndex), highlights the
// sentence being spoken, turns pages and chapters as the speech moves on, and stops when the user turns a page, closes
// the book or the chapter ends (when asked to). It never blocks: the engine is asynchronous and the next sentence is
// started from its `finished` signal. Only available for ebooks without audio (ReaderController::ebookOnly).
#pragma once
#include "sentence_index.h"
#include "tts_engine.h"
#include <QObject>
#include <QSettings>
#include <QStringList>
#include <memory>

namespace abp {

class ReaderController;

class TtsReader : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)            // an engine exists (the Listen button shows)
    Q_PROPERTY(QString state READ stateName NOTIFY stateChanged)                 // "stopped" | "speaking" | "paused"
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)                      // speaking or paused
    Q_PROPERTY(bool speaking READ speaking NOTIFY stateChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY stateChanged)
    Q_PROPERTY(double rate READ rate WRITE setRate NOTIFY settingsChanged)       // -1..1
    Q_PROPERTY(QString voice READ voice WRITE setVoice NOTIFY settingsChanged)
    Q_PROPERTY(QStringList voices READ voices NOTIFY settingsChanged)
    Q_PROPERTY(bool stopAtChapterEnd READ stopAtChapterEnd WRITE setStopAtChapterEnd NOTIFY settingsChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    enum State { Stopped, Speaking, Paused };
    // `engine` null: the system engine is created on first use (so nothing touches the speech service until the reader
    // is asked about it). A given engine is owned by this object.
    TtsReader(ReaderController *reader, QSettings *settings, std::unique_ptr<TtsEngine> engine = nullptr);
    ~TtsReader() override;

    bool available() const;
    State state() const { return m_state; }
    QString stateName() const;
    bool active() const { return m_state != Stopped; }
    bool speaking() const { return m_state == Speaking; }
    bool paused() const { return m_state == Paused; }
    double rate() const { return m_rate; }
    void setRate(double r);
    QString voice() const { return m_voice; }
    void setVoice(const QString &v);
    QStringList voices() const;
    bool stopAtChapterEnd() const { return m_stopAtEnd; }
    void setStopAtChapterEnd(bool on);
    QString error() const { return m_error; }

    Q_INVOKABLE void start();      // from the top of the current page
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void toggle();     // Space: start / pause / resume
    Q_INVOKABLE void stop();

signals:
    void availableChanged();
    void stateChanged();
    void settingsChanged();
    void errorChanged();

private:
    TtsEngine *engine() const;
    void setState(State s);
    void setError(const QString &e);
    void speakFrom(int index, TextRange first);
    void advance();
    void onFinished();
    void onBookChanged();

    ReaderController *m_reader;
    QSettings *m_settings;
    mutable std::unique_ptr<TtsEngine> m_engine;
    mutable bool m_engineTried = false, m_wired = false;
    State m_state = Stopped;
    int m_index = -1;                 // sentence being spoken
    bool m_awaitChapter = false;      // waiting for the next chapter to be built
    bool m_pendingAdvance = false;    // the sentence ended while paused
    double m_rate = 0;
    QString m_voice;
    bool m_stopAtEnd = false;
    QString m_error;
};

} // namespace abp
