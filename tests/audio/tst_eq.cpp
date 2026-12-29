// SPDX-License-Identifier: MIT
// The EQ model (src/audio/eq): RBJ coefficient maths against closed-form reference values and a time-domain simulation,
// preset sanity (boost cap, no clipping after pre-gain), serialisation round trips.
#include "eq/eqprofile.h"
#include <QJsonDocument>
#include <QtTest>
#include <cmath>

using namespace abp::eq;

namespace {
constexpr double kPi = 3.14159265358979323846;

// Steady-state gain of the difference equation on a sine, measured over whole periods after the transient has died.
double simulateDb(const BiquadCoeffs &c, double f, double fs)
{
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0, sum = 0;
    int cnt = 0;
    const int n = int(fs * 2);
    for (int i = 0; i < n; ++i) {
        const double x = std::sin(2 * kPi * f * i / fs);
        const double y = c.b0 * x + c.b1 * x1 + c.b2 * x2 - c.a1 * y1 - c.a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        if (i > n / 2) { sum += y * y; ++cnt; }
    }
    return 20 * std::log10(std::sqrt(2 * sum / cnt));   // rms of a sine times sqrt(2): immune to where the samples fall
}
} // namespace

class TstEq : public QObject {
    Q_OBJECT
private slots:
    // Closed-form RBJ values: peaking is exactly gainDb at f0, a shelf reaches gainDb at its far end, a Butterworth
    // high-pass is -3.01 dB at its corner.
    void peakingHitsItsGainAtTheCentre_data()
    {
        QTest::addColumn<double>("fs"); QTest::addColumn<double>("f0"); QTest::addColumn<double>("gain"); QTest::addColumn<double>("q");
        QTest::newRow("boost 44.1k") << 44100.0 << 3000.0 << 2.5 << 0.8;
        QTest::newRow("cut 48k") << 48000.0 << 300.0 << -4.0 << 0.7;
        QTest::newRow("boost 22.05k") << 22050.0 << 2800.0 << 4.0 << 1.0;
        QTest::newRow("wide 16k") << 16000.0 << 1000.0 << 3.0 << 0.4;
    }
    void peakingHitsItsGainAtTheCentre()
    {
        QFETCH(double, fs); QFETCH(double, f0); QFETCH(double, gain); QFETCH(double, q);
        const BiquadCoeffs c = designBiquad({FilterType::Peaking, f0, gain, q}, fs);
        QVERIFY(qAbs(magnitudeDb(c, f0, fs) - gain) < 1e-9);
        QVERIFY(qAbs(magnitudeDb(c, 20, fs)) < 0.2);                       // far below: flat
        QVERIFY(qAbs(magnitudeDb(c, fs * 0.4, fs)) < 0.8);                 // far above: nearly flat
    }
    void shelvesReachTheirGainAtTheFarEnd()
    {
        const double fs = 48000;
        const BiquadCoeffs ls = designBiquad({FilterType::LowShelf, 180, 2.5, 0.707}, fs);
        QVERIFY(qAbs(magnitudeDb(ls, 1, fs) - 2.5) < 0.01);                // DC side: full gain
        QVERIFY(qAbs(magnitudeDb(ls, 10000, fs)) < 0.05);                  // far side: flat
        QVERIFY(qAbs(magnitudeDb(ls, 180, fs) - 1.25) < 0.05);             // the corner is at half the dB gain
        const BiquadCoeffs hs = designBiquad({FilterType::HighShelf, 5500, -2.0, 0.707}, fs);
        QVERIFY(qAbs(magnitudeDb(hs, 22000, fs) + 2.0) < 0.1);
        QVERIFY(qAbs(magnitudeDb(hs, 100, fs)) < 0.01);
        QVERIFY(qAbs(magnitudeDb(hs, 5500, fs) + 1.0) < 0.05);
    }
    void highPassIsButterworth()
    {
        const double fs = 44100;
        const BiquadCoeffs c = designBiquad({FilterType::HighPass, 80, 0, 0.70710678}, fs);
        QVERIFY(qAbs(magnitudeDb(c, 80, fs) + 3.0103) < 0.01);
        QVERIFY(qAbs(magnitudeDb(c, 40, fs) + 12.30) < 0.05);              // 2nd order: -10 log10(1 + 2^4)
        QVERIFY(qAbs(magnitudeDb(c, 2000, fs)) < 0.01);
        QVERIFY(magnitudeDb(c, 5, fs) < -40);
    }
    void coefficientsMatchTheCookbookFormulaForAKnownCase()
    {
        // f0 = fs/4, Q = 1, peaking +6.0206 dB (A = 2): w0 = pi/2, cos = 0, sin = 1, alpha = 0.5.
        // b0 = 1 + alpha*A = 2, b2 = 1 - 1 = 0, a0 = 1 + alpha/A = 1.25, a2 = 1 - 0.25 = 0.75, b1 = a1 = 0.
        // gainDb = 40*log10(A): A = 2 is 12.0412 dB
        const BiquadCoeffs d = designBiquad({FilterType::Peaking, 11025, 40 * std::log10(2.0), 1.0}, 44100);
        QVERIFY(qAbs(d.b0 - 2.0 / 1.25) < 1e-12);
        QVERIFY(qAbs(d.b1) < 1e-12 && qAbs(d.a1) < 1e-12);
        QVERIFY(qAbs(d.b2) < 1e-12);
        QVERIFY(qAbs(d.a2 - 0.75 / 1.25) < 1e-12);
    }
    void timeDomainMatchesTheAnalyticResponse()
    {
        const double fs = 48000;
        const BiquadCoeffs pk = designBiquad({FilterType::Peaking, 3000, 3.0, 0.8}, fs);
        const BiquadCoeffs hp = designBiquad({FilterType::HighPass, 110, 0, 0.707}, fs);
        const BiquadCoeffs hs = designBiquad({FilterType::HighShelf, 5500, 1.5, 0.707}, fs);
        const BiquadCoeffs ls = designBiquad({FilterType::LowShelf, 180, 2.5, 0.707}, fs);
        for (double f : {60.0, 110.0, 300.0, 1000.0, 3000.0, 5500.0, 9000.0})
            for (const BiquadCoeffs &c : {pk, hp, hs, ls})
                QVERIFY2(qAbs(simulateDb(c, f, fs) - magnitudeDb(c, f, fs)) < 0.05, qPrintable(QString::number(f)));
    }
    void anyInputGivesAStableFilter()
    {
        // Out-of-range frequency and Q are clamped; the poles stay inside the unit circle.
        for (FilterType t : {FilterType::HighPass, FilterType::LowShelf, FilterType::HighShelf, FilterType::Peaking})
            for (double f : {0.0, 5.0, 1e6})
                for (double q : {0.0, 0.05, 100.0}) {
                    const BiquadCoeffs c = designBiquad({t, f, 6.0, q}, 44100);
                    QVERIFY(std::isfinite(c.b0) && std::isfinite(c.a1) && std::isfinite(c.a2));
                    QVERIFY(std::fabs(c.a2) < 1.0 && std::fabs(c.a1) < 1.0 + c.a2);   // stability triangle
                }
    }

    // ---- presets -----------------------------------------------------------------------------
    void presetOrderAndIds()
    {
        const auto &p = builtinPresets();
        QCOMPARE(p.size(), 6);
        QStringList ids;
        for (const auto &x : p) ids << x.id;
        QCOMPARE(ids, (QStringList{"off", "car", "voice", "muffled", "warm", "fast"}));   // Off first, Car second
        QCOMPARE(p.at(1).name, QStringLiteral("Car"));
        QVERIFY(p.first().isOff());
        QCOMPARE(defaultPresetId(), QStringLiteral("off"));
        QCOMPARE(presetById("nope").id, QStringLiteral("off"));
        QCOMPARE(presetById("").id, QStringLiteral("off"));
        for (const auto &x : p) { QVERIFY(!x.name.isEmpty()); QVERIFY(!x.description.isEmpty()); QVERIFY(x.description.size() < 100); }
    }
    void presetsStayWithinTheBoostCapAndCannotClip_data()
    {
        QTest::addColumn<double>("fs");
        for (double fs : {16000.0, 22050.0, 44100.0, 48000.0, 96000.0}) QTest::newRow(qPrintable(QString::number(fs))) << fs;
    }
    void presetsStayWithinTheBoostCapAndCannotClip()
    {
        QFETCH(double, fs);
        for (const auto &p : builtinPresets()) {
            const double raw = peakResponseDb(p, fs, false), withPre = peakResponseDb(p, fs, true);
            QVERIFY2(raw <= 4.0, qPrintable(p.id + " raw boost " + QString::number(raw)));
            QVERIFY2(p.preGainDb <= 0, qPrintable(p.id));
            QVERIFY2(withPre <= 0.1, qPrintable(p.id + " peak after pre-gain " + QString::number(withPre)));   // full-scale in stays under full scale
            QVERIFY2(withPre >= -1.5, qPrintable(p.id + " pre-gain is needlessly low: " + QString::number(withPre)));
            for (const auto &f : p.filters) QVERIFY(f.gainDb <= 4.0);
        }
    }
    void aFullScaleSineStaysUnderFullScaleThroughEveryPreset()
    {
        const double fs = 48000;
        for (const auto &p : builtinPresets())
            for (double f : {100.0, 300.0, 1000.0, 2800.0, 3000.0, 5000.0, 6500.0, 9000.0}) {
                double db = p.preGainDb;
                for (const auto &flt : p.filters) db += simulateDb(designBiquad(flt, fs), f, fs);
                QVERIFY2(db <= 0.15, qPrintable(p.id + "@" + QString::number(f)));
            }
    }
    void offDoesNothing()
    {
        const EqProfile off = presetById("off");
        for (double f : {50.0, 1000.0, 10000.0}) QVERIFY(qAbs(profileResponseDb(off, f, 48000)) < 1e-12);
    }
    void carCutsRumbleAndLiftsSpeech()
    {
        const EqProfile car = presetById("car");
        const double fs = 48000;
        const double ref = profileResponseDb(car, 1000, fs);
        QVERIFY(profileResponseDb(car, 50, fs) < ref - 12);                // road rumble well down
        QVERIFY(profileResponseDb(car, 110, fs) < ref - 2.5);              // the corner
        QVERIFY(profileResponseDb(car, 2800, fs) > ref + 2.0);
        QVERIFY(profileResponseDb(car, 5000, fs) > ref + 0.5);
    }

    // ---- serialisation -----------------------------------------------------------------------
    void jsonRoundTripsEveryPreset()
    {
        for (const auto &p : builtinPresets()) {
            const QByteArray bytes = QJsonDocument(toJson(p)).toJson();
            EqProfile back;
            QVERIFY(fromJson(QJsonDocument::fromJson(bytes).object(), &back));
            QVERIFY2(back == p, qPrintable(p.id));
        }
    }
    void wireRoundTripsEveryPresetAndHasTheDocumentedShape()
    {
        for (const auto &p : builtinPresets()) {
            EqProfile back;
            QVERIFY(fromWire(toWire(p), &back));
            QCOMPARE(back.filters, p.filters);
            QCOMPARE(back.preGainDb, p.preGainDb);
        }
        QCOMPARE(toWire(presetById("off")), QStringLiteral("1|0"));
        QCOMPARE(toWire(presetById("car")), QStringLiteral("1|-3|hp,110,0,0.707|pk,2800,2.5,0.8|pk,5000,1,1"));
    }
    void badInputIsRejectedAndLeavesTheTargetAlone()
    {
        EqProfile keep = presetById("car"), t = keep;
        QVERIFY(!fromWire(QString(), &t));
        QVERIFY(!fromWire("2|0", &t));                      // unknown version
        QVERIFY(!fromWire("1|abc", &t));
        QVERIFY(!fromWire("1|0|xx,100,0,1", &t));           // unknown type
        QVERIFY(!fromWire("1|0|pk,100,0", &t));             // too few fields
        QVERIFY(!fromWire("1|0|pk,-5,0,1", &t));            // non-positive frequency
        QVERIFY(!fromWire("1|0|pk,100,nan,1", &t));
        QVERIFY(!fromJson(QJsonObject(), &t));
        QVERIFY(!fromJson(QJsonDocument::fromJson(R"({"id":"x","filters":[{"type":"zz","freq":100}]})").object(), &t));
        QVERIFY(!fromJson(QJsonDocument::fromJson(R"({"id":"x","filters":[{"type":"pk","freq":0}]})").object(), &t));
        QCOMPARE(t, keep);
        QString many = "1|0";
        for (int i = 0; i < 13; ++i) many += "|pk,100,0,1";
        QVERIFY(!fromWire(many, &t));
    }
};

QTEST_GUILESS_MAIN(TstEq)
#include "tst_eq.moc"
