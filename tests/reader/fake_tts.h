// SPDX-License-Identifier: MIT
// A speech engine that speaks nothing: utterances queue up in `spoken`, and the test says when one is done.
#pragma once
#include "tts_engine.h"

namespace abp {

class FakeTtsEngine : public TtsEngine {
public:
    QStringList voiceNames{QStringLiteral("Ada"), QStringLiteral("Grace")};
    QString voiceName;
    double rateValue = 0;
    QStringList spoken;           // every speak() call, in order
    bool speaking = false;        // an utterance is in flight (not stopped, not finished)
    bool isPaused = false;
    int stops = 0, pauses = 0, resumes = 0;
    QList<double> ratesAtSpeak;
    QStringList voicesAtSpeak;

    QStringList voices() const override { return voiceNames; }
    QString voice() const override { return voiceName; }
    void setVoice(const QString &n) override { if (voiceNames.contains(n)) voiceName = n; }
    double rate() const override { return rateValue; }
    void setRate(double r) override { rateValue = r; }
    void speak(const QString &t) override { spoken << t; speaking = true; isPaused = false; ratesAtSpeak << rateValue; voicesAtSpeak << voiceName; }
    void pause() override { ++pauses; isPaused = true; }
    void resume() override { ++resumes; isPaused = false; }
    void stop() override { ++stops; speaking = false; isPaused = false; }
    // the utterance in flight reaches its end
    void finishCurrent() { speaking = false; emit finished(); }
};

} // namespace abp
