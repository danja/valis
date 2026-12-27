// tests/engine/Tr808Test.cpp
//
// circuits/808.ttl against the TR-808 service manual's "Checking voices" table (page 14), as linux-808's
// MECHANICS.md gives it: the frequency and decay time (to a tenth of the peak) of every tuned voice, the
// decay of the noise and metal voices, and the voices' relative loudness. Also: every voice sounds at
// any velocity and rings past a short note, the closed hat chokes the open hat, the pitch holds at
// 44.1, 96 and 192 kHz, and with no note the kit is silent.

#include "valis/CircuitCompiler.h"
#include "valis/CircuitModel.h"
#include "valis/DspElement.h"
#include "valis/Ontology.h"
#include "valis/TurtleStore.h"
#include "valis/ValisEngine.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace valis;

namespace {

const Ontology& ontology()
{
    static const Ontology loaded = [] {
        Ontology o;
        std::vector<std::string> errors;
        o.loadUnits(VALIS_VOCABS_DIR "/lv2/units.ttl", errors);
        const bool ok = o.loadFile(VALIS_VOCABS_DIR "/valis.ttl", errors);
        assert(ok);
        return o;
    }();
    return loaded;
}

const CompiledCircuit& circuit()
{
    static const CompiledCircuit compiled = [] {
        rdf::TurtleStore store;
        std::vector<rdf::ParseError> parseErrors;
        const bool parsed = store.parseFile(VALIS_CIRCUITS_DIR "/808.ttl", parseErrors);
        for (const auto& e : parseErrors)
            std::printf("  parse: %s\n", e.message.c_str());
        assert(parsed);

        CircuitModel model;
        std::vector<Diagnostic> diagnostics;
        const bool built = model.build(store, ontology(), diagnostics);
        for (const auto& d : diagnostics)
            std::printf("  %s\n", d.message.c_str());
        assert(built);

        CompiledCircuit out;
        CircuitCompiler compiler;
        const bool ok = compiler.compile(model, ontology(), out, diagnostics);
        for (const auto& d : diagnostics)
            std::printf("  %s\n", d.message.c_str());
        assert(ok);
        return out;
    }();
    return compiled;
}

struct Hit { int note; float velocity; double at; };

/// The larger of the two channels' peaks in the last render: the level a voice reaches whatever its pan.
float channelPeak = 0.0f;

/// Left plus right of a render of `seconds`, with each hit a note 20 ms long. Events fire in the
/// block that contains them, and the blocks are 256 samples long.
std::vector<float> render(const std::vector<Hit>& hits, double seconds, double rate = 48000.0)
{
    channelPeak = 0.0f;
    const auto registry = makeDefaultRegistry();
    ValisEngine engine;
    constexpr int block = 256;
    engine.prepare(rate, block);
    std::string error;
    const bool loaded = engine.load(circuit(), registry, error);
    if (! loaded)
        std::printf("  load: %s\n", error.c_str());
    assert(loaded);

    const auto total = static_cast<long>(seconds * rate);
    std::vector<float> out;
    out.reserve(static_cast<std::size_t>(total + block));
    std::vector<float> left(block), right(block);
    for (long start = 0; start < total; start += block)
    {
        for (const auto& h : hits)
        {
            const auto on = static_cast<long>(h.at * rate), off = static_cast<long>((h.at + 0.020) * rate);
            if (on >= start && on < start + block)
                engine.noteOn(h.note, h.velocity);
            if (off >= start && off < start + block)
                engine.noteOff(h.note);
        }
        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);
        engine.process(nullptr, left.data(), right.data(), block);
        for (std::size_t i = 0; i < block; ++i)
        {
            out.push_back(left[i] + right[i]);
            channelPeak = std::max({ channelPeak, std::abs(left[i]), std::abs(right[i]) });
        }
    }
    return out;
}

float peakOf(const std::vector<float>& x)
{
    float p = 0.0f;
    for (const float v : x)
        p = std::max(p, std::abs(v));
    return p;
}

/// Milliseconds from the peak until the sound stays under a tenth of it, measured on a 1 ms envelope.
double decayMs(const std::vector<float>& x, double rate)
{
    const auto win = static_cast<std::size_t>(rate * 0.001);
    std::vector<float> env;
    for (std::size_t i = 0; i + win <= x.size(); i += win)
    {
        float m = 0.0f;
        for (std::size_t j = i; j < i + win; ++j)
            m = std::max(m, std::abs(x[j]));
        env.push_back(m);
    }
    const auto top = static_cast<std::size_t>(std::max_element(env.begin(), env.end()) - env.begin());
    std::size_t last = top;
    for (std::size_t i = top; i < env.size(); ++i)
        if (env[i] > env[top] * 0.1f)
            last = i;
    return static_cast<double>(last - top);
}

/// Frequency from upward zero crossings between 20 % and 60 % of the decay, as linux-808 measures it.
double frequency(const std::vector<float>& x, double rate)
{
    const auto d = static_cast<std::size_t>(decayMs(x, rate) * rate * 0.001);
    const std::size_t a = d / 5, b = std::min(x.size(), d * 3 / 5);
    std::vector<double> crossings;
    for (std::size_t i = a + 1; i < b; ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
            crossings.push_back(static_cast<double>(i - 1) + x[i - 1] / (x[i - 1] - x[i]));
    if (crossings.size() < 3)
        return 0.0;
    return rate * static_cast<double>(crossings.size() - 1) / (crossings.back() - crossings.front());
}

} // namespace

int main()
{
    constexpr double rate = 48000.0;

    struct Voice { int note; const char* name; double hz; double ms; float vpp; };
    // Service manual p.14: frequency at the tuning knob's middle, decay time to a tenth, Vpp at full accent.
    // A frequency of 0 is a voice with no single pitch.
    const Voice voices[] = {
        { 36, "bass drum", 56.0, 300.0, 10.0f }, { 38, "snare", 0.0, 60.0, 10.0f },
        { 41, "low tom", 90.0, 200.0, 12.0f },   { 43, "mid tom", 135.0, 130.0, 11.0f },
        { 50, "high tom", 185.0, 100.0, 12.0f }, { 64, "low conga", 185.0, 180.0, 12.0f },
        { 63, "mid conga", 280.0, 100.0, 10.0f }, { 62, "high conga", 400.0, 80.0, 12.0f },
        { 37, "rim shot", 0.0, 10.0, 10.0f },    { 75, "claves", 2500.0, 25.0, 8.0f },
        { 39, "hand clap", 0.0, 0.0, 12.0f },    { 70, "maracas", 0.0, 30.0, 5.0f },
        { 56, "cowbell", 0.0, 50.0, 12.0f },     { 49, "cymbal", 0.0, 800.0, 7.0f },
        { 46, "open hat", 0.0, 450.0, 7.0f },    { 42, "closed hat", 0.0, 50.0, 6.0f },
    };

    std::printf("  %-11s %7s %7s %8s %8s %6s %9s\n", "voice", "peak", "want", "hz", "manual", "ms", "manual");
    for (const auto& v : voices)
    {
        const auto x = render({ { v.note, 1.0f, 0.0 } }, 2.5, rate);
        const float peak = channelPeak;
        const double ms = decayMs(x, rate), hz = v.hz > 0.0 ? frequency(x, rate) : 0.0;
        // Full velocity is the accented hit; the loudest voice (12 Vpp) peaks at 0.4 of full scale, which leaves room for the kit played
        // together (CircuitHeadroomTest.cpp).
        const float want = 0.4f * v.vpp / 12.0f;
        std::printf("  %-11s %7.3f %7.3f %8.1f %8.1f %6.0f %9.0f\n", v.name, peak, want, hz, v.hz, ms, v.ms);
        for (const float s : x)
            assert(std::isfinite(s));
        assert(peak > 0.7f * want && peak < 1.3f * want);
        if (v.hz > 0.0)
            assert(std::abs(hz / v.hz - 1.0) < 0.05);   // the diode glide keeps a tom a little sharp while loud
        if (v.ms > 0.0)
            assert(std::abs(ms / v.ms - 1.0) < 0.3);
    }

    // Every voice sounds at a low velocity, quieter in proportion, and rings past its 20 ms note.
    for (const auto& v : voices)
    {
        const float loud = peakOf(render({ { v.note, 1.0f, 0.0 } }, 0.5, rate));
        const float soft = peakOf(render({ { v.note, 0.3f, 0.0 } }, 0.5, rate));
        std::printf("  %-11s soft/loud %.2f\n", v.name, soft / loud);
        assert(soft > 0.2f * loud && soft < 0.5f * loud);   // the bass drum's saturation squeezes the loud hit
        assert(peakOf(render({ { v.note, 0.05f, 0.0 } }, 0.5, rate)) > 1.0e-3f);
    }

    // The clap is three strikes 10 ms apart, then the tail: three peaks in its first 30 ms.
    {
        const auto x = render({ { 39, 1.0f, 0.0 } }, 0.1, rate);
        const auto ms = static_cast<std::size_t>(rate * 0.001);
        float strike[3] = {};
        for (int k = 0; k < 3; ++k)
            for (std::size_t i = k * 10 * ms; i < (k * 10 + 2) * ms; ++i)
                strike[k] = std::max(strike[k], std::abs(x[i]));
        float gap = 0.0f;   // the quietest millisecond just before the second strike
        gap = peakOf(std::vector<float>(x.begin() + static_cast<long>(8 * ms), x.begin() + static_cast<long>(9 * ms)));
        std::printf("  clap strikes %.3f %.3f %.3f, gap %.3f\n", strike[0], strike[1], strike[2], gap);
        for (const float s : strike)
            assert(s > 2.0f * gap);
    }

    // A closed hat 50 ms after an open one cuts it: the open hat's tail, 200 to 450 ms, is gone.
    {
        const auto tail = [&](bool choke) {
            std::vector<Hit> hits { { 46, 1.0f, 0.0 } };
            if (choke)
                hits.push_back({ 42, 1.0f, 0.05 });
            const auto x = render(hits, 0.45, rate);
            return peakOf(std::vector<float>(x.begin() + static_cast<long>(0.2 * rate), x.end()));
        };
        const float ringing = tail(false), choked = tail(true);
        std::printf("  open hat tail: ringing %.4f, choked %.4f\n", ringing, choked);
        assert(ringing > 0.02f && choked < 0.05f * ringing);

        // And the next open hat plays in full.
        const auto x = render({ { 46, 1.0f, 0.0 }, { 42, 1.0f, 0.05 }, { 46, 1.0f, 0.5 } }, 1.2, rate);
        const float again = peakOf(std::vector<float>(x.begin() + static_cast<long>(0.7 * rate),
                                                      x.begin() + static_cast<long>(0.95 * rate)));
        assert(again > 0.5f * ringing);
    }

    // The tuned voices keep their pitch at other rates.
    for (const double r : { 44100.0, 96000.0, 192000.0 })
        for (const int note : { 36, 41, 62, 75 })
        {
            const auto at48 = frequency(render({ { note, 1.0f, 0.0 } }, 1.0, rate), rate);
            const auto atR  = frequency(render({ { note, 1.0f, 0.0 } }, 1.0, r), r);
            assert(at48 > 0.0 && std::abs(atR / at48 - 1.0) < 0.01);
        }

    // With no note, the kit is silent.
    assert(peakOf(render({}, 1.0, rate)) == 0.0f);

    std::puts("Tr808Test: ok");
    return 0;
}
