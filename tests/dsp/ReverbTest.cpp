// tests/dsp/ReverbTest.cpp
//
// val:Reverb. A reverb is judged by its tail, so these measure the tail: it falls
// at the rate val:decay asks for, it cannot grow at the longest setting, damping
// takes the highs first, and a smaller room fills in sooner. Mix 0 must be the
// input untouched.

#include "valis/DspElement.h"
#include "valis/ElementTestFixture.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <vector>

using namespace valis;

namespace {

constexpr double kRate  = 48000.0;
constexpr int    kBlock = 4096;

/// The response to a unit impulse, `seconds` long, run a block at a time.
std::vector<float> impulseResponse(ElementTestFixture& rig, double seconds)
{
    const int total = static_cast<int>(seconds * kRate);
    std::vector<float> out;
    out.reserve(static_cast<std::size_t>(total));

    for (int done = 0; done < total; done += kBlock)
    {
        const int n = std::min(kBlock, total - done);
        auto block = rig.run(done == 0 ? ElementTestFixture::generateImpulse(n)
                                       : std::vector<float>(static_cast<std::size_t>(n), 0.0f));
        out.insert(out.end(), block.begin(), block.end());
    }
    return out;
}

/// Energy between two times, in decibels.
double windowDb(const std::vector<float>& signal, double from, double to)
{
    double sum = 0.0;
    const auto a = static_cast<std::size_t>(from * kRate);
    const auto b = std::min(static_cast<std::size_t>(to * kRate), signal.size());
    for (std::size_t i = a; i < b; ++i)
        sum += static_cast<double>(signal[i]) * signal[i];
    return 10.0 * std::log10(std::max(sum / static_cast<double>(b - a), 1.0e-30));
}

void testMixZeroIsDry()
{
    ElementTestFixture rig("Reverb", kRate);
    rig.set("mix", 0.0f);

    const auto in  = ElementTestFixture::generateSine(440.0, kRate, kBlock, 0.5f);
    const auto out = rig.run(in);
    for (std::size_t i = 0; i < in.size(); ++i)
        assert(out[i] == in[i]);
}

void testTailFallsAtTheDecayAsked()
{
    // Damping 0 leaves the lines at their set gain, so 60 dB in `decay` seconds
    // means 30 dB in half of it.
    for (const float decay : { 1.0f, 2.0f })
    {
        ElementTestFixture rig("Reverb", kRate);
        rig.set("mix", 1.0f);
        rig.set("damping", 0.0f);
        rig.set("decay", decay);

        const auto tail = impulseResponse(rig, decay + 0.5);
        const double early = windowDb(tail, 0.2, 0.3);
        const double late  = windowDb(tail, 0.2 + 0.5 * decay, 0.3 + 0.5 * decay);
        const double fall  = early - late;
        const double expected = 60.0 * (0.5 * decay) / decay;

        std::printf("  decay %.1f s: fell %.1f dB in half the time (expected %.1f)\n",
                    decay, fall, expected);
        assert(std::abs(fall - expected) < 4.0);
    }
}

void testDecayIsExactAtAnySize()
{
    // At a size that makes the delays fractional, the tail used to fall faster than
    // asked, because interpolating between samples is a lowpass.
    for (const float size : { 1.0f, 1.37f, 0.63f })
    {
        ElementTestFixture rig("Reverb", kRate);
        rig.set("mix", 1.0f);
        rig.set("damping", 0.0f);
        rig.set("decay", 2.0f);
        rig.set("size", size);

        const auto tail = impulseResponse(rig, 2.5);
        const double fall = windowDb(tail, 0.4, 0.5) - windowDb(tail, 1.4, 1.5);
        std::printf("  size %.2f: fell %.1f dB in 1 s (expected 30)\n", size, fall);
        assert(std::abs(fall - 30.0) < 3.0);
    }
}

void testLongestSettingCannotGrow()
{
    ElementTestFixture rig("Reverb", kRate);
    rig.set("mix", 1.0f);
    rig.set("damping", 0.0f);
    rig.set("decay", 20.0f);
    rig.set("size", 2.0f);

    const auto tail = impulseResponse(rig, 12.0);
    for (float s : tail)
        assert(std::isfinite(s));

    assert(windowDb(tail, 11.0, 12.0) < windowDb(tail, 0.5, 1.5));
    assert(ElementTestFixture::measurePeak(tail) < 2.0f);
}

void testDampingTakesTheHighsFirst()
{
    // A decaying tail through a lowpass loses brightness as it goes: the same
    // moment in the tail is quieter with more damping.
    ElementTestFixture open("Reverb", kRate);
    open.set("mix", 1.0f);
    open.set("damping", 0.0f);
    open.set("decay", 3.0f);

    ElementTestFixture damped("Reverb", kRate);
    damped.set("mix", 1.0f);
    damped.set("damping", 1.0f);
    damped.set("decay", 3.0f);

    const auto a = impulseResponse(open, 1.5);
    const auto b = impulseResponse(damped, 1.5);

    std::printf("  tail at 1 s: open %.1f dB, damped %.1f dB\n",
                windowDb(a, 1.0, 1.2), windowDb(b, 1.0, 1.2));
    assert(windowDb(b, 1.0, 1.2) < windowDb(a, 1.0, 1.2) - 3.0);
}

void testSmallerRoomFillsInSooner()
{
    ElementTestFixture small("Reverb", kRate);
    small.set("mix", 1.0f);
    small.set("size", 0.2f);

    ElementTestFixture large("Reverb", kRate);
    large.set("mix", 1.0f);
    large.set("size", 2.0f);

    const auto a = impulseResponse(small, 0.2);
    const auto b = impulseResponse(large, 0.2);

    // The shortest line of the large room is about 45 ms, so its first 20 ms
    // hold no echo yet; the small room's are already sounding.
    std::printf("  first 20 ms: small %.1f dB, large %.1f dB\n",
                windowDb(a, 0.0, 0.02), windowDb(b, 0.0, 0.02));
    assert(windowDb(a, 0.0, 0.02) > windowDb(b, 0.0, 0.02));
}

void testResizingStaysFinite()
{
    ElementTestFixture rig("Reverb", kRate);
    rig.set("mix", 1.0f);
    rig.set("decay", 10.0f);

    auto in = ElementTestFixture::generateSine(220.0, kRate, kBlock, 0.5f);
    float size = 0.1f;
    for (int block = 0; block < 40; ++block)
    {
        size = size < 1.0f ? 2.0f : 0.1f;
        rig.set("size", size);
        for (float s : rig.run(in))
            assert(std::isfinite(s) && std::abs(s) < 20.0f);
    }
}

void testStereoTailsAreAlikeButNotCopies()
{
    // The same impulse through two identical rigs, one read at each output.
    const auto tail = [](std::string_view port)
    {
        ElementTestFixture rig("Reverb", kRate);
        rig.set("mix", 1.0f);
        rig.set("damping", 0.0f);
        rig.set("decay", 2.0f);

        const int total = static_cast<int>(1.5 * kRate);
        std::vector<float> out;
        for (int done = 0; done < total; done += kBlock)
        {
            const int n = std::min(kBlock, total - done);
            const auto block = rig.run(done == 0 ? ElementTestFixture::generateImpulse(n)
                                                 : std::vector<float>(static_cast<std::size_t>(n), 0.0f),
                                       port);
            out.insert(out.end(), block.begin(), block.end());
        }
        return out;
    };

    const auto l = tail("out");
    const auto r = tail("right");

    // Same decay: the two tails fall together.
    const double fallL = windowDb(l, 0.2, 0.3) - windowDb(l, 1.0, 1.1);
    const double fallR = windowDb(r, 0.2, 0.3) - windowDb(r, 1.0, 1.1);

    // Not copies: the correlation between them is small.
    double lr = 0.0, ll = 0.0, rr = 0.0;
    for (std::size_t i = static_cast<std::size_t>(0.1 * kRate); i < l.size(); ++i)
    {
        lr += static_cast<double>(l[i]) * r[i];
        ll += static_cast<double>(l[i]) * l[i];
        rr += static_cast<double>(r[i]) * r[i];
    }
    const double correlation = lr / std::sqrt(ll * rr);
    std::printf("  left fell %.1f dB, right %.1f dB, correlation %.3f\n", fallL, fallR, correlation);
    assert(std::abs(fallL - fallR) < 3.0);
    assert(std::abs(correlation) < 0.2);
}

/// The lines of a reverb that stands still ring at fixed frequencies, so a held note is loud or quiet by where it falls.
/// Moving them must even the notes out, at the same loudness overall.
void testMovementEvensOutTheNotes()
{
    const auto levels = [](float movement)
    {
        std::vector<double> db;
        for (int key = 48; key < 72; ++key)
        {
            ElementTestFixture rig("Reverb", kRate);
            rig.set("mix", 1.0f);
            rig.set("movement", movement);
            const int total = static_cast<int>(5.0 * kRate);
            std::vector<float> out;
            const auto in = ElementTestFixture::generateSine(440.0 * std::pow(2.0, (key - 69) / 12.0), kRate, total, 0.2f);
            for (int done = 0; done < total; done += kBlock)
            {
                const int n = std::min(kBlock, total - done);
                const auto block = rig.run({ in.begin() + done, in.begin() + done + n });
                out.insert(out.end(), block.begin(), block.end());
            }
            db.push_back(windowDb(out, 2.0, 5.0));
        }
        return db;
    };
    const auto spread = [](const std::vector<double>& db)
    {
        double mean = 0.0, sum = 0.0;
        for (double d : db) mean += d / static_cast<double>(db.size());
        for (double d : db) sum += (d - mean) * (d - mean);
        return std::sqrt(sum / static_cast<double>(db.size()));
    };
    const double still = spread(levels(0.0f));
    for (const float ms : { 0.25f, 0.5f, 1.0f, 2.0f })
        std::printf("  movement %.2f ms: notes vary by %.2f dB (still %.2f)\n", ms, spread(levels(ms)), still);
    assert(still > 3.0);
    assert(spread(levels(1.0f)) < 0.5 * still);
}

/// Moving lines are read between samples. The tail must still last as long as asked, and still not grow.
void testMovementKeepsTheDecay()
{
    for (const float ms : { 0.0f, 1.0f, 2.0f })
    {
        ElementTestFixture rig("Reverb", kRate);
        rig.set("mix", 1.0f);
        rig.set("damping", 0.0f);
        rig.set("decay", 2.0f);
        rig.set("movement", ms);
        const auto tail = impulseResponse(rig, 2.5);
        const double fall = windowDb(tail, 0.4, 0.5) - windowDb(tail, 1.4, 1.5);
        std::printf("  movement %.0f ms: fell %.1f dB in 1 s (expected 30)\n", ms, fall);
        assert(std::abs(fall - 30.0) < 4.0);

        ElementTestFixture longest("Reverb", kRate);
        longest.set("mix", 1.0f);
        longest.set("damping", 0.0f);
        longest.set("decay", 20.0f);
        longest.set("size", 2.0f);
        longest.set("movement", ms);
        const auto held = impulseResponse(longest, 12.0);
        assert(windowDb(held, 11.0, 12.0) < windowDb(held, 0.5, 1.5));
    }
}

}  // namespace

/// The loop lowpass was a fixed pole per sample, so its corner rose with the rate: at 192 kHz the highs lasted
/// far longer than at 48 kHz (the 8 kHz band 32 dB higher half a second in). The high band of the tail, against
/// the low band, must fall at the same pace at any rate.
void testDampingHoldsAtOtherRates()
{
    const auto tilt = [](double rate)
    {
        ElementTestFixture rig("Reverb", rate);
        rig.set("mix", 1.0f);
        rig.set("damping", 0.6f);
        rig.set("decay", 2.0f);
        const int total = static_cast<int>(rate * 1.2);
        std::vector<float> in(static_cast<std::size_t>(total), 0.0f);
        std::uint32_t seed = 12345u;
        for (int i = 0; i < static_cast<int>(rate * 0.25); ++i)
        {
            seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
            in[static_cast<std::size_t>(i)] = 0.3f * static_cast<float>(static_cast<std::int32_t>(seed)) * 4.6566129e-10f;
        }
        const auto out = rig.run(in);
        // Level of a band over 0.5 s to 1.1 s, by a Hann-windowed transform at a few frequencies in it.
        const auto band = [&](double centre)
        {
            double power = 0.0;
            const auto a = static_cast<std::size_t>(0.5 * rate), b = static_cast<std::size_t>(1.1 * rate);
            for (double f = centre * 0.8; f <= centre * 1.25; f += centre * 0.05)
            {
                double re = 0.0, im = 0.0;
                for (std::size_t i = a; i < b; ++i)
                {
                    const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i - a) / static_cast<double>(b - a));
                    re += out[i] * w * std::cos(2.0 * M_PI * f * static_cast<double>(i) / rate);
                    im += out[i] * w * std::sin(2.0 * M_PI * f * static_cast<double>(i) / rate);
                }
                power += re * re + im * im;
            }
            return 10.0 * std::log10(power + 1.0e-30);
        };
        return band(6000.0) - band(500.0);
    };
    const double reference = tilt(48000.0);
    for (const double rate : {44100.0, 96000.0, 192000.0})
    {
        std::printf("  reverb: high band %.1f dB under the low at %.0f Hz (%.1f at 48 kHz)\n", tilt(rate), rate, reference);
        assert(std::abs(tilt(rate) - reference) < 4.0);
    }
}

int main()
{
    testMixZeroIsDry();
    testTailFallsAtTheDecayAsked();
    testDecayIsExactAtAnySize();
    testLongestSettingCannotGrow();
    testDampingTakesTheHighsFirst();
    testSmallerRoomFillsInSooner();
    testResizingStaysFinite();
    testStereoTailsAreAlikeButNotCopies();
    testDampingHoldsAtOtherRates();
    testMovementEvensOutTheNotes();
    testMovementKeepsTheDecay();

    std::printf("ReverbTest PASSED\n");
    return 0;
}
