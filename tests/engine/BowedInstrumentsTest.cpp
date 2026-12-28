// tests/engine/BowedInstrumentsTest.cpp
//
// The violins and the cello play the octave they are asked for. A bowed string can settle towards its second mode, which
// weakens the odd harmonics and leaves the even ones: the tuning and the level still look right, so the harmonics are weighed.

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

constexpr double kRate = 48000.0;

/// Kept for the whole run: a compiled circuit points into it.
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

CompiledCircuit load(const std::string& name)
{
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    bool ok = store.parseFile(VALIS_CIRCUITS_DIR "/" + name, parseErrors);
    assert(ok);
    CircuitModel model;
    std::vector<Diagnostic> diagnostics;
    ok = model.build(store, ontology(), diagnostics);
    assert(ok);
    CompiledCircuit out;
    ok = CircuitCompiler().compile(model, ontology(), out, diagnostics);
    assert(ok);
    return out;
}

/// A quarter of a second of a held note, once it has settled.
std::vector<double> held(const CompiledCircuit& circuit, int note, float velocity)
{
    const auto registry = makeDefaultRegistry();
    ValisEngine engine;
    constexpr int block = 256;
    engine.prepare(kRate, block);
    std::string error;
    const bool loaded = engine.load(circuit, registry, error);
    assert(loaded);
    engine.noteOn(note, velocity);

    constexpr int from = 38400, length = 12000;
    std::vector<double> out;
    std::vector<float> left(block), right(block);
    for (int start = 0; start < from + length; start += block)
    {
        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);
        engine.process(nullptr, left.data(), right.data(), block);
        if (start >= from)
            for (std::size_t i = 0; i < block; ++i)
                out.push_back(0.5 * (left[i] + right[i]));
    }
    return out;
}

double powerAt(const std::vector<double>& x, double hz)
{
    const double step = 2.0 * M_PI * hz / kRate;
    double re = 0.0, im = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const double w = x[i] * (0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i) / static_cast<double>(x.size())));
        re += w * std::cos(step * static_cast<double>(i));
        im += w * std::sin(step * static_cast<double>(i));
    }
    return re * re + im * im;
}

void testOddHarmonicsAreThere(const std::string& name, int low, int high)
{
    const auto circuit = load(name);
    double worst = 100.0;
    int worstNote = 0;
    for (int note = low; note <= high; ++note)
        for (const float velocity : { 0.2f, 1.0f })
        {
            const auto x = held(circuit, note, velocity);
            const double f0 = 440.0 * std::exp2((note - 69) / 12.0);
            double odd = 0.0, even = 0.0;
            for (int h = 1; h <= 10; ++h)
                (h % 2 == 1 ? odd : even) += powerAt(x, f0 * h);
            if (!(odd + even > 1.0e-3))
                std::printf("  %s: key %d at %.1f: power %g\n", name.c_str(), note, velocity, odd + even);
            assert(odd + even > 1.0e-3);   // it sounds
            const double lean = 10.0 * std::log10(odd / even);
            if (lean < worst)
            {
                worst = lean;
                worstNote = note;
            }
        }
    std::printf("  %s: odd harmonics at least %+.1f dB against the even ones (key %d)\n", name.c_str(), worst, worstNote);
    std::fflush(stdout);
    // A plain sawtooth is about +4 dB. The settings this guards against reached -10 in the cello and -31 in the violins.
    assert(worst > -4.0);
}

} // namespace

int main()
{
    testOddHarmonicsAreThere("violins.ttl", 55, 83);
    testOddHarmonicsAreThere("cello.ttl", 36, 76);
    std::printf("BowedInstrumentsTest passed\n");
    return 0;
}
