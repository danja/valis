// tests/ops/EffectTestTest.cpp
//
// test_effect against effects whose answers are known because they are written here: an echo, a tape that wavers, a
// compressor, a clipper, a reverb, a tremolo and a filter. Then a circuit, with its knobs.

#include "dsp/Random.h"
#include "valis/DspElement.h"
#include "valis/EffectTest.h"
#include "valis/Ontology.h"
#include "valis/Ops.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

using namespace valis;

namespace {

constexpr double kRate = 48000.0;
using Signal = std::vector<float>;

StereoAudio mono(Signal x) { StereoAudio a; a.left = x; a.right = std::move(x); a.sampleRate = kRate; return a; }
bool near(double a, double b, double by) { if (std::abs(a - b) <= by) return true; std::printf("  %g is not within %g of %g\n", a, by, b); return false; }
bool says(const EffectReport& r, const char* text) { for (const auto& s : r.remarks()) if (s.find(text) != std::string::npos) return true; return false; }

/// A delay line with feedback through a one-pole low-pass, its time moved by a sine.
EffectRun echo(double ms, double level, double feedback, double cutoff, double moveMs, double moveHz, double dry)
{
    return [=](const Signal& in)
    {
        Signal line(in.size(), 0.0f), out(in.size());
        const double c = 1.0 - std::exp(-2.0 * 3.14159265358979 * cutoff / kRate);
        double low = 0.0;
        for (std::size_t n = 0; n < in.size(); ++n)
        {
            const double at = static_cast<double>(n) - (ms + moveMs * std::sin(2.0 * 3.14159265358979 * moveHz * static_cast<double>(n) / kRate)) * kRate / 1000.0;
            double read = 0.0;
            if (at >= 0.0)
            {
                const auto i = static_cast<std::size_t>(at);
                read = line[i] + (at - static_cast<double>(i)) * (line[i + 1] - line[i]);
            }
            low += c * (read - low);
            line[n] = static_cast<float>(in[n] + feedback * low);
            out[n] = static_cast<float>(dry * in[n] + level * low);
        }
        return mono(out);
    };
}

void testNothingAndNoInput()
{
    const auto through = testEffect([](const Signal& in) { return mono(in); });
    assert(through.dry && near(through.dryDb, 0.0, 0.01) && says(through, "passes unchanged"));
    assert(through.echoes.empty() && ! through.tail && ! through.delayFound && ! through.stereo);
    for (const auto& b : through.response) assert(near(b.db, 0.0, 0.01));
    for (const auto& l : through.levels) assert(near(l.gainDb, 0.0, 0.01) && l.distortionPercent < 0.01);
    assert(through.attackMs == 0.0 && through.tremoloDb == 0.0);

    // Half a sample late, as an anti-aliased clipper is, and 30 samples late, as a limiter that looks ahead is: both are the dry sound.
    // Half a sample costs the match itself 0.56 dB: the average of 8 samples overlaps its neighbour by 15 parts in 16.
    const auto half = testEffect([](const Signal& in) { Signal o(in.size()); for (std::size_t n = 1; n < o.size(); ++n) o[n] = 0.25f * (in[n] + in[n - 1]); return mono(o); });
    assert(half.dry && near(half.dryDb, -6.6, 0.2) && half.dryLate <= 1);
    const auto ahead = testEffect([](const Signal& in) { Signal o(in.size(), 0.0f); for (std::size_t n = 30; n < o.size(); ++n) o[n] = in[n - 30]; return mono(o); });
    assert(ahead.dry && ahead.dryLate == 30 && near(ahead.dryDb, 0.0, 0.01) && says(ahead, "passes unchanged"));

    assert(testEffect([](const Signal& in) { return mono(Signal(in.size(), 0.0f)); }).silent);
    const auto deaf = testEffect([](const Signal& in) { return mono(Signal(in.size(), 0.1f)); });
    assert(deaf.ignoresInput && ! deaf.silent);
    const auto broken = testEffect([](const Signal& in) { return mono(Signal(in.size(), std::nanf(""))); });
    assert(broken.nonFinite > 0 && says(broken, "not numbers"));
}

void testAnEcho()
{
    const auto r = testEffect(echo(380.0, 0.5, 0.5, 20000.0, 0.0, 0.0, 1.0));
    assert(says(r, "passes unchanged") && r.echoes.size() >= 4);
    for (std::size_t i = 0; i < 4; ++i)
        assert(near(r.echoes[i].ms, 380.0 * static_cast<double>(i + 1), 1.0));
    assert(near(r.spacingMs, 380.0, 0.5) && near(r.echoes[0].levelDb, -6.0, 1.0) && near(r.echoes[0].bodyDb, -6.0, 1.0));
    assert(r.delayFound && near(r.delayMs, 380.0, 0.5) && r.wobbleCents == 0.0);

    const auto dark = testEffect(echo(380.0, 0.5, 0.6, 2000.0, 0.0, 0.0, 1.0));
    assert(says(dark, "darker") && dark.echoes[1].centroidHz < dark.echoes[0].centroidHz && dark.echoes[2].centroidHz < dark.echoes[1].centroidHz);
    assert(! says(r, "do not get quieter") && says(testEffect(echo(300.0, 0.5, 1.0, 1.0e6, 0.0, 0.0, 1.0)), "do not get quieter"));
    assert(dark.echoes[0].levelDb < -12.0 && dark.echoes[0].bodyDb > -9.0);
    // An effect that hisses at -50 dBFS: its hiss is reported, and is not taken for echoes.
    const auto clean = echo(380.0, 0.5, 0.1, 20000.0, 0.0, 0.0, 1.0);
    const auto hissy = testEffect([&](const Signal& in) { auto out = clean(in); dsp::Random hiss(99u); for (std::size_t n = 0; n < in.size(); ++n) out.left[n] = out.right[n] += 0.0055f * hiss.bipolar(); return out; });
    std::printf("  hiss %.1f dB, %zu echoes\n", hissy.noiseDb, hissy.echoes.size());
    assert(near(hissy.noiseDb, -50.0, 0.5) && hissy.echoes.size() <= 2 && ! hissy.echoes.empty() && says(hissy, "noise of its own"));
    const auto send = testEffect(echo(200.0, 1.0, 0.0, 20000.0, 0.0, 0.0, 0.0));
    assert(! send.dry && send.echoes.size() == 1 && says(send, "right for a send"));
}

void testAWaveringDelay()
{
    // A delay moved by m ms at f Hz bends the pitch by 2 pi f m / 1000 at most.
    for (const auto& [ms, move, hz] : {std::tuple{380.0, 1.0, 0.8}, {380.0, 0.3, 1.5}, {8.0, 1.5, 1.0}, {6.0, 0.8, 5.5}})
    {
        const double cents = 1200.0 * std::log2(1.0 + 2.0 * 3.14159265358979 * hz * move / 1000.0);
        const auto r = testEffect(echo(ms, 0.6, ms > 50.0 ? 0.4 : 0.0, 5000.0, move, hz, 1.0));
        std::printf("  %g ms moved %g ms at %g Hz: %.1f cents, measured %.1f at %.2f Hz\n", ms, move, hz, cents, r.wobbleCents, r.wobbleHz);
        assert(r.delayFound && near(r.delayMs, ms, 0.4) && near(r.wobbleCents, cents, 0.15 * cents + 1.0) && near(r.wobbleHz, hz, 0.1));
    }
}

void testDynamicsAndDistortion()
{
    // 4 to 1 above -20 dBFS (peak), 10 ms up and 200 ms down in the gain's own decibels.
    const EffectRun compress = [](const Signal& in)
    {
        Signal out(in.size());
        double level = 0.0, cut = 0.0;
        for (std::size_t n = 0; n < in.size(); ++n)
        {
            level = std::max(static_cast<double>(std::abs(in[n])), level * std::exp(-1.0 / (0.002 * kRate)));
            const double want = std::max(0.0, 20.0 * std::log10(level + 1.0e-9) + 20.0) * 0.75;
            cut += (want - cut) * (1.0 - std::exp(-1.0 / ((want > cut ? 0.010 : 0.200) * kRate)));
            out[n] = static_cast<float>(in[n] * std::pow(10.0, -cut / 20.0));
        }
        return mono(out);
    };
    const auto squash = testEffect(compress);
    assert(near(squash.levels[0].gainDb, 0.0, 0.1) && near(squash.levels[4].gainDb, -12.75, 1.5) && says(squash, "gain follows the level"));
    for (const auto& b : squash.response) assert(near(b.db, 0.0, 0.2));       // the noise lies under the threshold
    std::printf("  attack %.0f ms, release %.0f ms\n", squash.attackMs, squash.releaseMs);
    assert(near(squash.attackMs, 10.0, 2.5) && near(squash.releaseMs, 200.0, 25.0));

    // The same compressor 5 samples late, as one with an oversampled stage is, has the same times. The release once read 0.
    const auto late = testEffect([&](const Signal& in)
    {
        const auto out = compress(in).left;
        Signal o(out.size(), 0.0f);
        std::copy(out.begin(), out.end() - 5, o.begin() + 5);
        return mono(o);
    });
    std::printf("  5 samples late: attack %.0f ms, release %.0f ms\n", late.attackMs, late.releaseMs);
    assert(near(late.attackMs, squash.attackMs, 1.0) && near(late.releaseMs, squash.releaseMs, 2.0));

    const auto clip = testEffect([](const Signal& in) { Signal o(in.size()); for (std::size_t n = 0; n < o.size(); ++n) o[n] = std::clamp(in[n], -0.1f, 0.1f); return mono(o); });
    assert(clip.levels[0].distortionPercent < 0.05 && clip.levels[4].distortionPercent > 30.0 && clip.levels[4].strongestHarmonic == 3);

    const auto trem = testEffect([](const Signal& in) { Signal o(in.size()); for (std::size_t n = 0; n < o.size(); ++n) o[n] = in[n] * static_cast<float>(0.75 + 0.25 * std::sin(2.0 * 3.14159265358979 * 4.0 * static_cast<double>(n) / kRate)); return mono(o); });
    assert(near(trem.tremoloDb, 6.0, 0.6) && near(trem.tremoloHz, 4.0, 0.1));
}

void testAFilterAndARoom()
{
    const auto filter = testEffect([](const Signal& in) { Signal o(in.size()); double y = 0.0; const double c = 1.0 - std::exp(-2.0 * 3.14159265358979 * 1000.0 / kRate);
        for (std::size_t n = 0; n < o.size(); ++n) { y += c * (in[n] - y); o[n] = static_cast<float>(y); } return mono(o); });
    for (const auto& b : filter.response)
        if (b.hz < 4100.0) assert(near(b.db, -10.0 * std::log10(1.0 + b.hz * b.hz / 1.0e6), 0.6));
    assert(filter.echoes.empty() && ! filter.delayFound);

    // Four steep all-passes, as in a crossover: late by a millisecond and more at their corner, and not a delay.
    const auto late = testEffect([](const Signal& in) { Signal o = in; for (int k = 0; k < 4; ++k) { const double w = 2.0 * 3.14159265358979 * 300.0 / kRate, q = 0.7, a = std::sin(w) / (2.0 * q);
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0; for (auto& v : o) { const double y = ((1 - a) * v - 2 * std::cos(w) * x1 + (1 + a) * x2 + 2 * std::cos(w) * y1 - (1 - a) * y2) / (1 + a); x2 = x1; x1 = v; y2 = y1; y1 = y; v = static_cast<float>(y); } } return mono(o); });
    assert(late.wobbleCents == 0.0);

    // Noise that decays by 60 dB in 1.5 s, a different one each side.
    const auto room = testEffect([](const Signal& in)
    {
        StereoAudio out;
        for (auto* side : {&out.left, &out.right})
        {
            dsp::Random random(side == &out.left ? 5u : 6u);
            side->assign(in.size(), 0.0f);
            std::vector<std::pair<std::size_t, float>> taps;
            for (std::size_t n = 300; n < 96000; n += 149) taps.push_back({n, random.bipolar() * static_cast<float>(std::pow(10.0, -3.0 * static_cast<double>(n) / kRate / 1.5)) * 0.2f});
            for (std::size_t n = 0; n < in.size(); ++n)
                if (in[n] != 0.0f)
                    for (const auto& [lag, g] : taps)
                        if (n + lag < in.size()) (*side)[n + lag] += g * in[n];
        }
        return out;
    });
    std::printf("  decay %.2f s, %zu echoes, width %.1f dB\n", room.decaySeconds, room.echoes.size(), room.widthDb);
    assert(near(room.decaySeconds, 1.5, 0.15) && room.echoes.size() <= 1 && room.stereo && ! room.dry);
}

void testACircuitAndItsKnobs()
{
    Ontology ontology;
    ElementRegistry registry = makeDefaultRegistry();
    std::vector<std::string> errors;
    ontology.loadUnits(VALIS_VOCABS_DIR "/lv2/units.ttl", errors);
    const bool loaded = ontology.loadFile(VALIS_VOCABS_DIR "/valis.ttl", errors);
    assert(loaded);
    OpContext context;
    context.ontology = &ontology;
    context.registry = &registry;

    const OpDispatcher ops(context);
    const auto read = [](const char* name)
    {
        std::ifstream file(std::string(VALIS_CIRCUITS_DIR "/") + name);
        std::ostringstream text;
        text << file.rdbuf();
        CircuitSnapshot s;
        s.loaded = true;
        s.turtle = text.str();
        return s;
    };
    auto snapshot = read("dd3.ttl");

    // Crossovers and a dense room are full of small delays, and none of them moves.
    for (const char* name : {"multiband.ttl", "split-reverb.ttl"})
        assert(! juce::JSON::parse(juce::String(ops.testEffect(read(name), 4.0, false).value)).hasProperty("movingDelay"));

    // Two knobs: one that acts, and one bound to a node that nothing leads out of.
    snapshot.turtle = R"(@prefix val: <http://purl.org/stuff/valis/> . @prefix : <urn:valis:k#> .
:c a val:Circuit ; val:element :in , :g , :idle , :out ; val:arc :a1 , :a2 , :a3 .
:in a val:Input . :g a val:Gain ; val:gain -6.0 . :idle a val:Gain . :out a val:Output .
:a1 a val:Arc ; val:from [ val:node :in ; val:port "out" ] ; val:to [ val:node :g ; val:port "in" ] .
:a2 a val:Arc ; val:from [ val:node :g ; val:port "out" ] ; val:to [ val:node :out ; val:port "in" ] .
:a3 a val:Arc ; val:from [ val:node :in ; val:port "out" ] ; val:to [ val:node :idle ; val:port "in" ] .)";
    ParamInfo level, lost;
    level.slot = 0; level.name = "Level"; level.targetNode = "urn:valis:k#g"; level.property = "gain"; level.minimum = -12.0; level.maximum = 0.0; level.value = -6.0;
    lost = level; lost.slot = 1; lost.name = "Lost"; lost.targetNode = "urn:valis:k#idle";
    snapshot.params = {level, lost};
    const auto turned = juce::JSON::parse(juce::String(ops.testEffect(snapshot, 1.0, true).value));
    assert(turned["knobsThatDoNothing"].toString() == "Lost");
    assert(near(static_cast<double>(turned["knobs"][0]["atMinimum"]["dryDb"]), -12.0, 0.05) && near(static_cast<double>(turned["knobs"][0]["atMaximum"]["dryDb"]), 0.0, 0.05));
    snapshot = read("dd3.ttl");

    const auto plain = ops.testEffect(snapshot, 4.0, false);
    assert(plain.ok);
    const auto json = juce::JSON::parse(juce::String(plain.value));
    assert(json["echoes"].size() >= 2 && static_cast<double>(json["dry"]["gainDb"]) > -0.2 && ! json.hasProperty("knobs"));

    CircuitSnapshot none;
    assert(! ops.testEffect(none, 4.0, false).ok);
}

} // namespace

int main()
{
    testNothingAndNoInput();
    testAnEcho();
    testAWaveringDelay();
    testDynamicsAndDistortion();
    testAFilterAndARoom();
    testACircuitAndItsKnobs();
    std::printf("EffectTestTest passed\n");
    return 0;
}
