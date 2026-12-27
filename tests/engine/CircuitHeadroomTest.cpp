// tests/engine/CircuitHeadroomTest.cpp
//
// Every circuit in circuits/ played hard stays under full scale. A song's stems are 24-bit wavs, which cannot hold more, so a circuit that goes
// over is clipped before the mix can turn it down (MISTAKES.md, "Clipping that the stem check could not see"). A kit plays a busy beat and anything
// else four-note chords then a run and a roll of sixteenth notes, all at full velocity. The folder is walked, so a new circuit is held to it unasked.

#include "valis/CircuitCompiler.h"
#include "valis/CircuitModel.h"
#include "valis/DspElement.h"
#include "valis/Ontology.h"
#include "valis/TurtleStore.h"
#include "valis/ValisEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace valis;

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;
constexpr int kStep = 23;           // blocks to a sixteenth note, at about 122 beats a minute
constexpr int kBars = 3;

/// A bar or more of sixteenth notes, played round and round.
struct Lane { int note; std::string steps; };

const std::vector<Lane> kBeat = { { 36, "x...x...x...x..." }, { 38, "....x.......x..." }, { 39, "....x.......x..." }, { 42, "xxxxxxxxxxxxxxxx" },
                                  { 46, "..x...x...x...x." }, { 49, "x..............." }, { 41, "..............x." }, { 45, ".............x.." } };
// Chords, a run and a roll on one key, since a resonator struck again before it has died away builds up.
const std::vector<Lane> kChord = { { 45, "x.......x.......x...x...x...x...xxxxxxxxxxxxxxxx" }, { 57, "x.......x........x...x...x...x.................." }, { 64, "x.......x.........x...x...x...x................." }, { 69, "x.......x..........x...x...x...x................" } };

struct Played { bool ok = false; float peak = 0.0f; std::string error; };

Played play(const std::string& path, const Ontology& ontology, bool kit)
{
    Played result;
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    CircuitModel model;
    std::vector<Diagnostic> diagnostics;
    CompiledCircuit circuit;
    if (! store.parseFile(path, parseErrors) || ! model.build(store, ontology, diagnostics)
        || ! CircuitCompiler().compile(model, ontology, circuit, diagnostics))
    {
        result.error = diagnostics.empty() ? "it does not parse" : diagnostics.front().message;
        return result;
    }
    const auto registry = makeDefaultRegistry();
    ValisEngine engine;
    engine.prepare(kRate, kBlock);
    if (! engine.load(circuit, registry, result.error))
        return result;

    std::vector<float> left(kBlock), right(kBlock);
    const auto& lanes = kit ? kBeat : kChord;
    constexpr int held = 3;                             // steps a note lasts, unless it is struck again
    std::vector<int> sounding(lanes.size(), -1);        // the step each key was last struck on, -1 when it is up
    for (int at = 0; at < kBars * 16 * kStep; ++at)
    {
        if (at % kStep == 0)
            for (std::size_t k = 0; k < lanes.size(); ++k)
            {
                const int step = at / kStep;
                const auto& [note, steps] = lanes[k];
                const bool struck = steps[static_cast<std::size_t>(step) % steps.size()] == 'x';
                if (sounding[k] >= 0 && (struck || step - sounding[k] == held))
                {
                    engine.noteOff(note);
                    sounding[k] = -1;
                }
                if (struck)
                {
                    engine.noteOn(note, 1.0f);
                    sounding[k] = step;
                }
            }
        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);
        engine.process(nullptr, left.data(), right.data(), kBlock);
        for (int i = 0; i < kBlock; ++i)
            result.peak = std::max({ result.peak, std::abs(left[static_cast<std::size_t>(i)]), std::abs(right[static_cast<std::size_t>(i)]) });
    }
    result.ok = std::isfinite(result.peak);
    if (! result.ok)
        result.error = "it is not finite";
    return result;
}

} // namespace

int main()
{
    Ontology ontology;
    std::vector<std::string> errors;
    ontology.loadUnits(VALIS_VOCABS_DIR "/lv2/units.ttl", errors);
    if (! ontology.loadFile(VALIS_VOCABS_DIR "/valis.ttl", errors))
        return 1;

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(VALIS_CIRCUITS_DIR))
        if (entry.path().extension() == ".ttl")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());

    int over = 0, sounded = 0;
    for (const auto& file : files)
    {
        std::ifstream in(file);
        const std::string text{ std::istreambuf_iterator<char>(in), {} };
        const bool kit = text.find("a val:NoteGate") != std::string::npos;
        const auto played = play(file.string(), ontology, kit);
        const bool bad = ! played.ok || played.peak > 1.0f;
        std::printf("  %-32s %-6s %.3f%s %s\n", file.stem().string().c_str(), kit ? "beat" : "chord", static_cast<double>(played.peak), bad ? "  OVER OR UNPLAYABLE" : "", played.error.c_str());
        over += bad ? 1 : 0;
        sounded += played.peak > 1.0e-3f ? 1 : 0;
    }
    std::printf("%d circuits, %d sounded, %d failed\n", static_cast<int>(files.size()), sounded, over);
    // Most of the folder is instruments. Far fewer sounding would mean that the notes did not reach them.
    return over == 0 && sounded > 50 ? 0 : 1;
}
