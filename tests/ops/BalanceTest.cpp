// tests/ops/BalanceTest.cpp
//
// The figures of Balance.h on signals whose answers are known: tones inside each band, the same sound louder, a bass that is
// opposite in the two sides, and a sound that is there for a twentieth of the time.

#include "valis/Analysis.h"
#include "valis/Balance.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace valis;

namespace {

constexpr double kRate = 48000.0;

std::vector<float> tone(double hz, double amplitude, double seconds, double from = 0.0, double to = 1.0e9)
{
    std::vector<float> x(static_cast<std::size_t>(seconds * kRate), 0.0f);
    for (std::size_t i = 0; i < x.size(); ++i)
        if (const double t = static_cast<double>(i) / kRate; t >= from && t < to)
            x[i] = static_cast<float>(amplitude * std::sin(2.0 * 3.14159265358979 * hz * t));
    return x;
}

std::vector<float> plus(std::vector<float> a, const std::vector<float>& b)
{
    for (std::size_t i = 0; i < a.size(); ++i) a[i] += b[i];
    return a;
}

bool near(double a, double b, double within)
{
    if (std::abs(a - b) <= within) return true;
    std::printf("  %g is not within %g of %g\n", a, within, b);
    return false;
}

void testEachBandHoldsItsOwnTone()
{
    const double tones[] = { 60.0, 250.0, 1000.0, 3000.0, 9000.0 };
    for (std::size_t z = 0; z < Balance::kZones; ++z)
    {
        const auto x = tone(tones[z], 0.2, 2.0);
        const auto b = measureBalance(x, x, kRate);
        for (std::size_t other = 0; other < Balance::kZones; ++other)
            assert(other == z ? near(b.zoneDb[other], 0.0, 0.05) : b.zoneDb[other] < -30.0);
        assert(near(b.centroidHz, tones[z], tones[z] * 0.02));
        assert(near(b.widthDb, -60.0, 0.01) && near(b.correlation, 1.0, 1.0e-6));
    }
    // Twice the amplitude is four times the power: 0.8 and 0.2 of the whole.
    const auto two = plus(tone(250.0, 0.2, 2.0), tone(3000.0, 0.1, 2.0));
    const auto b = measureBalance(two, {}, kRate);
    assert(near(b.zoneDb[1], 10.0 * std::log10(0.8), 0.05) && near(b.zoneDb[3], 10.0 * std::log10(0.2), 0.05));
    assert(! b.stereo && b.figures().count("widthDb") == 0 && b.figures().count("lowMidDb") == 1);
}

void testLouderMovesNothingButLoudness()
{
    const auto left = plus(tone(80.0, 0.1, 4.0), tone(3000.0, 0.05, 4.0, 1.0, 1.5)), right = plus(tone(80.0, 0.1, 4.0), tone(700.0, 0.04, 4.0));
    auto louderLeft = left, louderRight = right;
    for (auto& v : louderLeft) v *= 4.0f;
    for (auto& v : louderRight) v *= 4.0f;
    const auto change = figureChanges(measureBalance(left, right, kRate).figures(), measureBalance(louderLeft, louderRight, kRate).figures());
    assert(change.size() == balanceFigureNames().size());
    for (const auto& [name, v] : change)
        assert(name == "integratedLufs" || name == "truePeakDbtp" ? near(v, 12.04, 0.02) : near(v, 0.0, 0.01));
}

void testABassThatIsOppositeInTheSides()
{
    const auto bass = tone(60.0, 0.2, 3.0), top = tone(1000.0, 0.2, 3.0);
    auto other = bass;
    for (auto& v : other) v = -v;
    const auto b = measureBalance(plus(bass, top), plus(other, top), kRate);
    assert(near(b.lowCorrelation, -1.0, 0.01) && near(b.correlation, 0.0, 0.01) && near(b.widthDb, 0.0, 0.05));
    assert(near(b.zoneDb[0], -3.01, 0.05));                 // a mono sum would have lost it
    assert(! b.remarks().empty() && b.remarks().front().find("mono") != std::string::npos);

    const auto noBass = measureBalance(top, top, kRate);
    assert(! noBass.lowFound && noBass.figures().count("lowCorrelation") == 0);
}

/// A bright sound that is there for 0.1 s of every 2 s, over a quiet one that never stops. Reading one frame in fifty misses most of it.
void testASparseSoundIsCounted()
{
    auto x = tone(500.0, 0.02, 60.0);
    for (int k = 0; k < 30; ++k)
        x = plus(x, tone(8000.0, 0.4, 60.0, 0.37 + 2.0 * k, 0.47 + 2.0 * k));
    const double bright = 0.16 * 3.0, dark = 0.0004 * 60.0;
    const auto b = measureBalance(x, {}, kRate);
    assert(near(b.zoneDb[4], 10.0 * std::log10(bright / (bright + dark)), 0.1));
    const auto r = analyseSignal(x, {}, kRate);
    assert(near(r.highShare, bright / (bright + dark), 0.01));
}

void testNothingToMeasure()
{
    assert(measureBalance({}, {}, kRate).silent);
    const std::vector<float> quiet(48000, 0.0f);
    assert(measureBalance(quiet, quiet, kRate).silent && measureBalance(quiet, quiet, kRate).toJson() == "{}");
    // A click too short for a loudness has a spectrum and a peak and no loudness.
    const auto click = tone(1000.0, 0.5, 0.05);
    const auto f = measureBalance(click, {}, kRate).figures();
    assert(f.count("plrDb") == 0 && f.count("midDb") == 1);
    assert(figuresToJson({ { "zulu", 1.5 }, { "subDb", -3.25 }, { "centroidHz", 1234.56 }, { "correlation", 0.5 } })
           == "{\"subDb\":-3.25,\"centroidHz\":1235,\"correlation\":0.50,\"zulu\":1.5}");
}

} // namespace

int main()
{
    testEachBandHoldsItsOwnTone();
    testLouderMovesNothingButLoudness();
    testABassThatIsOppositeInTheSides();
    testASparseSoundIsCounted();
    testNothingToMeasure();
    std::printf("BalanceTest passed\n");
    return 0;
}
