// SPDX-License-Identifier: MIT
#include "eqprofile.h"

#include <QJsonArray>
#include <QStringList>
#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <complex>

namespace abp::eq {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxFilters = 12;

const char *typeName(FilterType t)
{
    switch (t) {
    case FilterType::HighPass: return "hp";
    case FilterType::LowShelf: return "ls";
    case FilterType::HighShelf: return "hs";
    case FilterType::Peaking: return "pk";
    }
    return "pk";
}
bool typeFromName(const QString &s, FilterType *t)
{
    static const FilterType all[] = {FilterType::HighPass, FilterType::LowShelf, FilterType::HighShelf, FilterType::Peaking};
    for (FilterType x : all)
        if (s == QLatin1String(typeName(x))) { *t = x; return true; }
    return false;
}
bool finite(double v) { return std::isfinite(v); }
} // namespace

BiquadCoeffs designBiquad(const Filter &f, double fs)
{
    const double freq = std::clamp(f.freqHz, 1.0, 0.45 * fs);
    const double q = std::clamp(f.q, 0.1, 20.0);
    const double w0 = 2 * kPi * freq / fs, cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2 * q);
    const double A = std::pow(10.0, f.gainDb / 40.0);
    double b0, b1, b2, a0, a1, a2;
    switch (f.type) {
    case FilterType::HighPass:
        b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
        break;
    case FilterType::Peaking:
        b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
        a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A;
        break;
    case FilterType::LowShelf: {
        const double t = 2 * std::sqrt(A) * alpha;
        b0 = A * ((A + 1) - (A - 1) * cw + t);
        b1 = 2 * A * ((A - 1) - (A + 1) * cw);
        b2 = A * ((A + 1) - (A - 1) * cw - t);
        a0 = (A + 1) + (A - 1) * cw + t;
        a1 = -2 * ((A - 1) + (A + 1) * cw);
        a2 = (A + 1) + (A - 1) * cw - t;
        break;
    }
    case FilterType::HighShelf: {
        const double t = 2 * std::sqrt(A) * alpha;
        b0 = A * ((A + 1) + (A - 1) * cw + t);
        b1 = -2 * A * ((A - 1) + (A + 1) * cw);
        b2 = A * ((A + 1) + (A - 1) * cw - t);
        a0 = (A + 1) - (A - 1) * cw + t;
        a1 = 2 * ((A - 1) - (A + 1) * cw);
        a2 = (A + 1) - (A - 1) * cw - t;
        break;
    }
    default: return {};
    }
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

double magnitudeDb(const BiquadCoeffs &c, double freqHz, double fs)
{
    const double w = 2 * kPi * freqHz / fs;
    const std::complex<double> z1 = std::polar(1.0, -w), z2 = std::polar(1.0, -2 * w);
    const std::complex<double> num = c.b0 + c.b1 * z1 + c.b2 * z2, den = 1.0 + c.a1 * z1 + c.a2 * z2;
    return 20 * std::log10(std::max(std::abs(num / den), 1e-12));
}

double profileResponseDb(const EqProfile &p, double freqHz, double fs)
{
    double db = p.preGainDb;
    for (const Filter &f : p.filters) db += magnitudeDb(designBiquad(f, fs), freqHz, fs);
    return db;
}

double peakResponseDb(const EqProfile &p, double fs, bool includePreGain)
{
    double peak = -1e9;
    for (int i = 0; i <= 600; ++i) {
        const double f = 20.0 * std::pow(1000.0, i / 600.0);   // 20 Hz .. 20 kHz
        if (f >= 0.5 * fs) break;
        peak = std::max(peak, profileResponseDb(p, f, fs) - (includePreGain ? 0 : p.preGainDb));
    }
    return peak;
}

// Starting values are blog-sourced rules of thumb for spoken word (high-pass near 80 Hz, a wide 2.5 to 4 dB cut around
// 250 to 350 Hz for mud, a wide +2 to +3 dB lift at 2 to 4 kHz for clarity, care with 5 to 8 kHz sibilance), NOT
// measured against real recordings. They are to be tuned by ear on a device; docs/eq.md says the same.
// Every summed boost stays at or below +4 dB (tst_eq checks it) and each preset carries a pre-gain that cancels its
// highest summed boost, so a full-scale input cannot clip.
const QList<EqProfile> &builtinPresets()
{
    using T = FilterType;
    static const QList<EqProfile> presets = {
        {QStringLiteral("off"), QStringLiteral("Off"), QStringLiteral("No processing. The book sounds as recorded."), 0, {}},
        {QStringLiteral("car"), QStringLiteral("Car"),
         QStringLiteral("Cuts road rumble and lifts speech above the noise, for the car and Android Auto."), -3.0,
         {{T::HighPass, 110, 0, 0.707}, {T::Peaking, 2800, 2.5, 0.8}, {T::Peaking, 5000, 1.0, 1.0}}},
        {QStringLiteral("voice"), QStringLiteral("Voice clarity"),
         QStringLiteral("Thins out muddiness and brings the narrator forward."), -2.5,
         {{T::HighPass, 80, 0, 0.707}, {T::Peaking, 300, -3.0, 0.8}, {T::Peaking, 3000, 2.5, 0.8}}},
        {QStringLiteral("muffled"), QStringLiteral("Muffled recording"),
         QStringLiteral("Rescue for dull or boxy recordings: stronger mud cut and presence lift."), -3.0,
         {{T::HighPass, 80, 0, 0.707}, {T::Peaking, 300, -4.0, 0.7}, {T::Peaking, 3000, 3.0, 0.7}, {T::HighShelf, 6500, 1.0, 0.707}}},
        {QStringLiteral("warm"), QStringLiteral("Warm narrator"),
         QStringLiteral("Adds body to thin voices and softens a harsh top end."), -2.0,
         {{T::HighPass, 70, 0, 0.707}, {T::LowShelf, 180, 2.5, 0.707}, {T::Peaking, 3500, -1.5, 1.0}, {T::HighShelf, 8000, -2.0, 0.707}}},
        {QStringLiteral("fast"), QStringLiteral("Fast listening"),
         QStringLiteral("Keeps consonants crisp at 2x speed and above."), -3.0,
         {{T::HighPass, 90, 0, 0.707}, {T::Peaking, 250, -2.0, 0.8}, {T::Peaking, 3000, 2.5, 0.8}, {T::HighShelf, 5500, 1.5, 0.707}}},
    };
    return presets;
}

QString defaultPresetId() { return QStringLiteral("off"); }

EqProfile presetById(const QString &id)
{
    for (const EqProfile &p : builtinPresets())
        if (p.id == id) return p;
    return builtinPresets().first();
}

QVariantList presetsForUi()
{
    QVariantList l;
    for (const EqProfile &p : builtinPresets())
        l.append(QVariantMap{{QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name}, {QStringLiteral("description"), p.description}});
    return l;
}

QJsonObject toJson(const EqProfile &p)
{
    QJsonArray fs;
    for (const Filter &f : p.filters)
        fs.append(QJsonObject{{QStringLiteral("type"), QString::fromLatin1(typeName(f.type))}, {QStringLiteral("freq"), f.freqHz},
                              {QStringLiteral("gain"), f.gainDb}, {QStringLiteral("q"), f.q}});
    return {{QStringLiteral("id"), p.id}, {QStringLiteral("name"), p.name}, {QStringLiteral("description"), p.description},
            {QStringLiteral("preGain"), p.preGainDb}, {QStringLiteral("filters"), fs}};
}

bool fromJson(const QJsonObject &o, EqProfile *out)
{
    if (!out || !o.value(QStringLiteral("id")).isString() || !o.value(QStringLiteral("filters")).isArray()) return false;
    EqProfile p;
    p.id = o.value(QStringLiteral("id")).toString();
    p.name = o.value(QStringLiteral("name")).toString();
    p.description = o.value(QStringLiteral("description")).toString();
    p.preGainDb = o.value(QStringLiteral("preGain")).toDouble(0);
    if (!finite(p.preGainDb)) return false;
    const QJsonArray fs = o.value(QStringLiteral("filters")).toArray();
    if (fs.size() > kMaxFilters) return false;
    for (const QJsonValue &v : fs) {
        const QJsonObject f = v.toObject();
        Filter x;
        if (!typeFromName(f.value(QStringLiteral("type")).toString(), &x.type)) return false;
        x.freqHz = f.value(QStringLiteral("freq")).toDouble(-1);
        x.gainDb = f.value(QStringLiteral("gain")).toDouble(0);
        x.q = f.value(QStringLiteral("q")).toDouble(0.707);
        if (!(x.freqHz > 0) || !finite(x.freqHz) || !finite(x.gainDb) || !finite(x.q)) return false;
        p.filters.append(x);
    }
    *out = p;
    return true;
}

QString toWire(const EqProfile &p)
{
    QString s = QStringLiteral("1|") + QString::number(p.preGainDb, 'g', 6);
    for (const Filter &f : p.filters)
        s += QStringLiteral("|%1,%2,%3,%4").arg(QLatin1String(typeName(f.type)), QString::number(f.freqHz, 'g', 6),
                                               QString::number(f.gainDb, 'g', 6), QString::number(f.q, 'g', 6));
    return s;
}

bool fromWire(const QString &s, EqProfile *out)
{
    const QStringList parts = s.split(QLatin1Char('|'));
    if (!out || parts.size() < 2 || parts.size() - 2 > kMaxFilters || parts.first() != QLatin1String("1")) return false;
    EqProfile p;
    bool ok = false;
    p.preGainDb = parts.at(1).toDouble(&ok);
    if (!ok || !finite(p.preGainDb)) return false;
    for (int i = 2; i < parts.size(); ++i) {
        const QStringList f = parts.at(i).split(QLatin1Char(','));
        Filter x;
        if (f.size() != 4 || !typeFromName(f.at(0), &x.type)) return false;
        bool a = false, b = false, c = false;
        x.freqHz = f.at(1).toDouble(&a); x.gainDb = f.at(2).toDouble(&b); x.q = f.at(3).toDouble(&c);
        if (!a || !b || !c || !(x.freqHz > 0) || !finite(x.freqHz) || !finite(x.gainDb) || !finite(x.q)) return false;
        p.filters.append(x);
    }
    *out = p;
    return true;
}

} // namespace abp::eq
