// src/ops/OfflineRender.cpp
#include "valis/OfflineRender.h"

#include "valis/CircuitCompiler.h"
#include "valis/DspElement.h"
#include "valis/MidiScore.h"
#include "valis/Ontology.h"
#include "valis/TurtleStore.h"
#include "valis/ValisEngine.h"

#include "dsp/ResolveFile.h"

#include <algorithm>
#include <cmath>

namespace valis {

void renderBlocks(ValisEngine& engine, const std::vector<float>& input, const std::vector<TimedNote>& score,
                  const BlockRun& run, StereoAudio& out, std::vector<TimedNote>* eventsOut)
{
    out.sampleRate = run.sampleRate;
    out.left.assign(input.size(), 0.0f);
    out.right.assign(input.size(), 0.0f);

    std::size_t nextEvent = 0;
    for (std::size_t at = 0; at < input.size(); at += static_cast<std::size_t>(run.blockSize))
    {
        const auto n = static_cast<int>(std::min(static_cast<std::size_t>(run.blockSize), input.size() - at));
        const auto sample = static_cast<long long>(at);

        // The first block after an event also takes any that an earlier block skipped; never equality with a block start.
        while (nextEvent < score.size() && score[nextEvent].sample < sample + n)
        {
            const auto& e = score[nextEvent++];
            const int offset = static_cast<int>(std::max<long long>(0, e.sample - sample));
            if (e.controller >= 0) engine.setController(e.controller, e.velocity);
            else if (e.on) engine.queueNoteOn(e.note, e.velocity, offset);
            else      engine.queueNoteOff(e.note, offset);
        }

        if (run.beforeBlock)
            run.beforeBlock(sample);

        TransportInfo transport;
        transport.playing = run.rolling;
        transport.tempoBpm = run.tempo;
        transport.ppqPosition = run.rolling ? static_cast<double>(at) / run.sampleRate * run.tempo / 60.0 : 0.0;
        engine.setTransport(transport);

        engine.process(input.data() + at, out.left.data() + at, out.right.data() + at, n);

        if (eventsOut != nullptr)
            for (int i = 0; i < engine.outputEventCount(); ++i)
            {
                const auto& e = engine.outputEvent(i);
                TimedNote note;
                note.sample   = sample + std::clamp(e.sampleOffset, 0, n - 1);
                note.on       = e.noteOn;
                note.note     = e.note;
                note.velocity = e.velocity;
                note.channel  = e.channel;
                eventsOut->push_back(note);
            }
    }
}

OfflineRenderResult renderCircuitFile(const Ontology& ontology, const ElementRegistry& registry,
                                      const OfflineRenderRequest& request)
{
    OfflineRenderResult result;
    const auto fail = [&](const std::string& message)
    {
        result.error = request.circuitPath + ": " + message;
        return result;
    };

    const double rate = std::clamp(request.sampleRate, 8000.0, 192000.0);
    const double tempo = std::clamp(request.tempo, 20.0, 400.0);
    // A knob is set once a block. The engine sets its own controls every 32 samples, so a moving knob is set as often.
    constexpr int kMovingBlock = 32;
    const int block = request.moves.empty() ? std::clamp(request.blockSize, 16, 4096) : kMovingBlock;

    // A file the circuit names is found beside the circuit first, then in the folders the request adds. The circuit is
    // loaded and played on this thread, so the search holds for exactly this render.
    std::vector<juce::File> folders{juce::File::getCurrentWorkingDirectory()
                                        .getChildFile(juce::String(request.circuitPath)).getParentDirectory()};
    for (const auto& f : request.searchFolders)
        folders.push_back(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(f)));
    const dsp::ScopedFileSearch search(std::move(folders));

    // -- the circuit, on a private copy of everything
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    if (! store.parseFile(request.circuitPath, parseErrors))
    {
        std::string message = "does not parse";
        for (const auto& e : parseErrors)
            message += "\n  " + e.toString();
        return fail(message);
    }

    CircuitModel model;
    if (! model.build(store, ontology, result.diagnostics))
        return fail("will not build: " + (result.diagnostics.empty() ? std::string("no reason given")
                                                                     : result.diagnostics.front().message));

    std::vector<KnobLane> lanes;
    if (std::string why; ! readKnobLanes(model, request.moves, lanes, why))
        return fail(why);

    CompiledCircuit compiled;
    CircuitCompiler compiler;
    if (! compiler.compile(model, ontology, compiled, result.diagnostics))
        return fail("will not compile: " + (result.diagnostics.empty() ? std::string("no reason given")
                                                                       : result.diagnostics.front().message));

    ValisEngine engine;
    engine.prepare(rate, block);
    std::string error;
    if (! engine.load(compiled, registry, error))
        return fail("will not load: " + error);
    result.nodes = compiled.nodes.size();

    // -- what plays it
    std::vector<float> input;
    if (! request.inputPath.empty())
    {
        StereoAudio source;
        if (! readAudioFile(request.inputPath, source, error))
            return fail(error);
        if (std::abs(source.sampleRate - rate) > 0.5)
            return fail("the input " + request.inputPath + " is at " + std::to_string(source.sampleRate)
                        + " Hz, not " + std::to_string(rate));
        input.resize(source.frames());
        for (std::size_t i = 0; i < input.size(); ++i)
            input[i] = 0.5f * (source.left[i] + source.right[i]);
    }
    else
        input.assign(static_cast<std::size_t>(std::clamp(request.seconds, 0.05, 1200.0) * rate), 0.0f);

    std::vector<TimedNote> score;
    if (! request.midiPath.empty() && ! readMidiScore(request.midiPath, tempo, rate, score, error, true))
        return fail(error);

    BlockRun run;
    run.sampleRate = rate;
    run.tempo = tempo;
    run.rolling = request.rolling;
    run.blockSize = block;
    if (! lanes.empty())
        run.beforeBlock = [&](long long sample)
        {
            for (const auto& lane : lanes)
                for (const auto& [node, port] : lane.targets)
                    engine.setControl(node, port, static_cast<float>(lane.valueAt(static_cast<double>(sample) / rate)));
        };
    std::vector<TimedNote> sent;
    renderBlocks(engine, input, score, run, result.audio, request.midiOutPath.empty() ? nullptr : &sent);
    for (const auto& lane : lanes)
        if (lane.isFader())
            for (std::size_t i = 0; i < input.size(); ++i)
            {
                const auto gain = static_cast<float>(std::pow(10.0, lane.valueAt(static_cast<double>(i) / rate) / 20.0));
                result.audio.left[i] *= gain;
                result.audio.right[i] *= gain;
            }
    if (! request.midiOutPath.empty())
    {
        if (! writeMidiScore(request.midiOutPath, sent, tempo, rate, error))
            return fail(error);
        result.midiEventsOut = sent.size();
    }

    double sum = 0.0;
    for (std::size_t i = 0; i < input.size(); ++i)
    {
        const float s = 0.5f * (result.audio.left[i] + result.audio.right[i]);
        if (! std::isfinite(s))
        {
            ++result.nonFinite;
            continue;
        }
        result.peak = std::max(result.peak, static_cast<double>(std::abs(s)));
        sum += static_cast<double>(s) * s;
    }
    result.rms = input.empty() ? 0.0 : std::sqrt(sum / static_cast<double>(input.size()));
    result.ok = true;
    return result;
}

} // namespace valis
