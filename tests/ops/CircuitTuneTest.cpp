// tests/ops/CircuitTuneTest.cpp
//
// tune_circuit: a gain whose answer is known, an echo that ships with Valis, and an instrument played by a note.

#include "valis/CircuitCompiler.h"
#include "valis/DspElement.h"
#include "valis/Ontology.h"
#include "valis/Ops.h"
#include "valis/TurtleStore.h"

#include <juce_core/juce_core.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

using namespace valis;

namespace {

struct Rig
{
    Ontology ontology;
    ElementRegistry registry = makeDefaultRegistry();
    Rig()
    {
        std::vector<std::string> errors;
        const bool ok = ontology.loadFile(VALIS_VOCABS_DIR "/valis.ttl", errors);
        assert(ok);
    }

    /// The snapshot the plugin would take of this circuit: its text, and its knobs where the text puts them.
    CircuitSnapshot of(const std::string& turtle) const
    {
        CircuitSnapshot s;
        s.loaded = true;
        s.turtle = turtle;
        rdf::TurtleStore store;
        std::vector<rdf::ParseError> parseErrors;
        std::vector<Diagnostic> diagnostics;
        CircuitModel model;
        const bool ok = store.parse(turtle, "urn:valis:tune", parseErrors) && model.build(store, ontology, diagnostics);
        assert(ok);
        OpContext context;
        context.ontology = &ontology;
        context.registry = &registry;
        context.readModel = [&model] { return &model; };
        s.params = OpDispatcher(context).listParams();
        return s;
    }
    CircuitSnapshot file(const char* name) const
    {
        std::ifstream in(std::string(VALIS_CIRCUITS_DIR "/") + name);
        std::ostringstream text;
        text << in.rdbuf();
        return of(text.str());
    }
    OpDispatcher ops() const
    {
        OpContext context;
        context.ontology = &ontology;
        context.registry = &registry;
        return OpDispatcher(context);
    }
};

juce::var parsed(const OpResult& r)
{
    if (! r.ok) for (const auto& d : r.diagnostics) std::printf("  %s\n", d.message.c_str());
    assert(r.ok);
    std::printf("  %s\n", r.value.c_str());
    return juce::JSON::parse(juce::String(r.value));
}

const char* kGain = R"(@prefix val: <http://purl.org/stuff/valis/> . @prefix lv2: <http://lv2plug.in/ns/lv2core#> . @prefix : <urn:valis:k#> .
:c a val:Circuit ; val:element :in , :g , :out ; val:arc :a1 , :a2 ; val:param :p0 .
:in a val:Input . :g a val:Gain ; val:gain -3.0 . :out a val:Output .
:p0 a val:Param ; val:slot 0 ; val:target :g ; val:property val:gain ; lv2:name "Trim" ; lv2:symbol "trim" ; lv2:minimum -24.0 ; lv2:maximum 0.0 .
:a1 a val:Arc ; val:from [ val:node :in ; val:port "out" ] ; val:to [ val:node :g ; val:port "in" ] .
:a2 a val:Arc ; val:from [ val:node :g ; val:port "out" ] ; val:to [ val:node :out ; val:port "in" ] .)";

void testAGain()
{
    const Rig rig;
    const auto snapshot = rig.of(kGain);
    CircuitTuneRequest request;
    request.knobs = { "trim" };
    request.wish.targets = { { "dryDb", -9.0 } };
    request.seconds = 1.0;
    const auto r = parsed(rig.ops().tuneCircuit(snapshot, request));
    assert(r["result"].toString() == "met" && std::abs(static_cast<double>(r["set"][0]["to"]) + 9.0) < 0.6);

    request.dryRun = true;
    assert(parsed(rig.ops().tuneCircuit(snapshot, request))["knobs"][0]["now"].equals(-3.0));
    request.dryRun = false;

    const auto refused = [&](CircuitTuneRequest q) { const auto t = rig.ops().tuneCircuit(snapshot, q); return ! t.ok ? t.diagnostics.front().message : std::string(); };
    auto q = request; q.knobs = { "nothing" };             assert(refused(q).find("trim") != std::string::npos);
    q = request; q.knobs = { "trim", "Trim" };             assert(! refused(q).empty());
    q = request; q.wish.targets = { { "firstEchoMs", 3 } };assert(refused(q).find("dryDb") != std::string::npos);
    q = request; q.input = "/no/such/file.wav";            assert(! refused(q).empty());
    q = request; q.seconds = 90.0;                         assert(! refused(q).empty());
    assert(! rig.ops().tuneCircuit({}, request).ok);
}

void testAnInstrumentAndAnAim()
{
    const Rig rig;
    const auto snapshot = rig.file("subsynth.ttl");
    CircuitTuneRequest request;
    request.wish.aim = "brighter";
    request.note = 48;
    request.seconds = 1.0;
    request.knobs = { "filt_depth" };
    request.dryRun = true;
    assert(parsed(rig.ops().tuneCircuit(snapshot, request))["knobs"][0]["highest"].equals(18000.0));     // the knob's own range
    request.dryRun = false;
    const auto r = parsed(rig.ops().tuneCircuit(snapshot, request));
    assert(r["result"].toString() == "met" && static_cast<double>(r["set"][0]["to"]) > static_cast<double>(r["set"][0]["from"]));

    request.note = -1;      // unplayed, it is silent, and the message says what it wants
    const auto silent = rig.ops().tuneCircuit(snapshot, request);
    assert(! silent.ok && silent.diagnostics.front().message.find("note") != std::string::npos);
}

void testAnEcho()
{
    const Rig rig;
    const auto snapshot = rig.file("tape-echo.ttl");
    CircuitTuneRequest request;
    request.seconds = 2.0;
    request.wish.targets = { { "firstEchoBodyDb", -14.0 } };
    request.knobs = { "mix" };
    const auto r = parsed(rig.ops().tuneCircuit(snapshot, request));
    assert(r["result"].toString() == "met");
}

} // namespace

int main()
{
    testAGain();
    testAnInstrumentAndAnAim();
    testAnEcho();
    std::printf("CircuitTuneTest passed\n");
    return 0;
}
