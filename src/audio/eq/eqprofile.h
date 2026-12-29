// SPDX-License-Identifier: MIT
// Audiobook EQ model: an ordered list of biquad filters plus a pre-gain, a few built-in presets, the RBJ
// ("Audio EQ Cookbook") coefficient maths and (de)serialisation. Qt Core only: no Qt Multimedia, no GUI, so it
// builds on every target and is unit-tested (tests/audio/tst_eq.cpp). Each backend (Android AudioProcessor now,
// AVAudioEngine later) applies the profile itself; see docs/eq.md.
#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantList>

namespace abp::eq {

enum class FilterType { HighPass, LowShelf, HighShelf, Peaking };

struct Filter {
    FilterType type = FilterType::Peaking;
    double freqHz = 1000;
    double gainDb = 0;      // ignored by HighPass
    double q = 0.707;       // shelves: the RBJ "Q" form (0.707 = maximally flat)
    bool operator==(const Filter &o) const { return type == o.type && freqHz == o.freqHz && gainDb == o.gainDb && q == o.q; }
};

struct EqProfile {
    QString id;               // stable key, stored in the settings
    QString name;             // shown in the UI
    QString description;      // one line
    double preGainDb = 0;     // <= 0: sized so the summed boost cannot clip a full-scale input
    QList<Filter> filters;
    bool isOff() const { return filters.isEmpty() && preGainDb == 0; }
    bool operator==(const EqProfile &o) const
    { return id == o.id && name == o.name && description == o.description && preGainDb == o.preGainDb && filters == o.filters; }
};

// Normalised biquad (a0 == 1): y = b0 x + b1 x1 + b2 x2 - a1 y1 - a2 y2.
struct BiquadCoeffs { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

// RBJ cookbook coefficients. freq is clamped to 1 Hz..0.45 * sampleRate and q to 0.1..20, so any input is stable.
BiquadCoeffs designBiquad(const Filter &f, double sampleRate);
// |H(e^jw)| in dB at `freqHz`.
double magnitudeDb(const BiquadCoeffs &c, double freqHz, double sampleRate);
// Response of the whole profile in dB, pre-gain included.
double profileResponseDb(const EqProfile &p, double freqHz, double sampleRate);
// Highest response over 20 Hz..20 kHz (log grid), with or without the pre-gain.
double peakResponseDb(const EqProfile &p, double sampleRate, bool includePreGain);

// Built-in presets, in UI order: Off, Car, Voice clarity, Muffled recording, Warm narrator, Fast listening.
const QList<EqProfile> &builtinPresets();
QString defaultPresetId();                          // "off"
// The preset with this id; Off for an unknown or empty id.
EqProfile presetById(const QString &id);

// The presets as the pickers want them: [{id, name, description}], in UI order.
QVariantList presetsForUi();

// JSON round trip (settings, tests). fromJson returns false and leaves `out` untouched on bad input.
QJsonObject toJson(const EqProfile &p);
bool fromJson(const QJsonObject &o, EqProfile *out);

// Compact wire form for a backend that cannot share C++ types (the JNI call into the Java AudioProcessor):
//   "1|<preGainDb>|<type>,<freqHz>,<gainDb>,<q>|..."   type: hp, ls, hs, pk. Parsed by org.oriel.EqSpec.
QString toWire(const EqProfile &p);
bool fromWire(const QString &s, EqProfile *out);

} // namespace abp::eq
