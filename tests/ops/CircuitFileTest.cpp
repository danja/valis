// tests/ops/CircuitFileTest.cpp
//
// A circuit loaded from a file finds what it names beside that file, wherever the program was started: when it is loaded,
// when it is rendered, when it is put through a check on another thread's copy, and when undo brings it back.

#include "../../src/dsp/ResolveFile.h"
#include "valis/CircuitHistory.h"
#include "valis/CircuitModel.h"
#include "valis/DspElement.h"
#include "valis/Ontology.h"
#include "valis/Ops.h"
#include "valis/TurtleStore.h"

#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

using namespace valis;

namespace {

/// An owner of a circuit, as the plugin is.
struct Owner
{
    Ontology ontology;
    ElementRegistry registry = makeDefaultRegistry();
    CircuitHistory history;
    CircuitModel model;
    std::string turtle, file;
    std::vector<std::string> foldersAtWrite;          ///< where the circuit's files would have been looked for, a write

    Owner()
    {
        std::vector<std::string> errors;
        ontology.loadUnits(VALIS_VOCABS_DIR "/lv2/units.ttl", errors);
        const bool ok = ontology.loadFile(VALIS_VOCABS_DIR "/valis.ttl", errors);
        assert(ok);
    }

    OpDispatcher ops()
    {
        OpContext ctx;
        ctx.ontology = &ontology;
        ctx.registry = &registry;
        ctx.history  = &history;
        ctx.readTurtle = [this] { return turtle; };
        ctx.writeTurtle = [this](const std::string& text, std::vector<Diagnostic>& out)
        {
            turtle = text;                            // kept even when it is refused, as the plugin does
            foldersAtWrite.push_back(file);
            rdf::TurtleStore store;
            std::vector<rdf::ParseError> errors;
            CircuitModel candidate;
            if (! store.parse(text, "urn:valis:t", errors) || ! candidate.build(store, ontology, out))
                return false;
            model = std::move(candidate);
            return true;
        };
        ctx.readModel = [this]() -> const CircuitModel* { return &model; };
        ctx.readCircuitFile  = [this] { return file; };
        ctx.writeCircuitFile = [this](const std::string& path) { file = path; };
        return OpDispatcher(ctx);
    }
};

std::string circuit(const char* name)
{
    return "@prefix val: <http://purl.org/stuff/valis/> .\n@prefix : <urn:valis:" + std::string(name) + "#> .\n"
           ":c a val:Circuit ; val:element :calls , :out ; val:arc :a .\n:calls a val:Partials ; val:file \"tone.partials\" ; val:vary 0.0 .\n"
           ":out a val:Output .\n:a a val:Arc ; val:from [ val:node :calls ; val:port \"out\" ] ; val:to [ val:node :out ; val:port \"in\" ] .\n";
}

double peakOf(const OpResult& r)
{
    assert(r.ok);
    return static_cast<double>(juce::JSON::parse(juce::String(r.value))["peak"]);
}

} // namespace

int main()
{
    const auto root = juce::File::createTempFile("");
    const auto a = root.getChildFile("a"), b = root.getChildFile("b");
    const bool made = a.createDirectory().wasOk() && b.createDirectory().wasOk();
    assert(made);
    const auto path = [](const juce::File& folder, const char* name) { return folder.getChildFile(name).getFullPathName().toStdString(); };
    const bool wrote = a.getChildFile("a.ttl").replaceWithText(juce::String(circuit("a")))
                    && a.getChildFile("tone.partials").replaceWithText("call 60 0.4 loud\np 0 0.0:1000:0.5 0.4:1000:0.5\n")
                    && b.getChildFile("b.ttl").replaceWithText(juce::String(circuit("b")))
                    && b.getChildFile("tone.partials").replaceWithText("call 60 0.4 soft\np 0 0.0:1000:0.1 0.4:1000:0.1\n")
                    && b.getChildFile("broken.ttl").replaceWithText("this is not Turtle");
    assert(wrote);

    Owner owner;
    auto ops = owner.ops();
    const auto wav = path(root, "x.wav");
    const auto peak = [&] { return peakOf(ops.render(wav, 0.4, 48000.0, 60, 1.0)); };

    // The same name, beside each circuit a different sound.
    assert(ops.loadFile(path(a, "a.ttl")).ok && owner.file == path(a, "a.ttl") && owner.foldersAtWrite.back() == owner.file);
    std::printf("  loud %.3f\n", peak());
    std::fflush(stdout);
    assert(std::abs(peak() - 0.5) < 0.02);
    assert(ops.snapshot().circuitFile == owner.file);
    assert(ops.loadFile(path(b, "b.ttl")).ok && std::abs(peak() - 0.1) < 0.02);

    // An edit stays with its file; undo goes back to the other, and redo returns.
    assert(ops.setTurtle(owner.turtle + "# a remark\n").ok && owner.file == path(b, "b.ttl"));
    assert(ops.undo().ok && owner.file == path(b, "b.ttl"));
    assert(ops.undo().ok && owner.file == path(a, "a.ttl") && owner.foldersAtWrite.back() == owner.file && std::abs(peak() - 0.5) < 0.02);
    assert(ops.redo().ok && owner.file == path(b, "b.ttl") && std::abs(peak() - 0.1) < 0.02);

    // A file that will not load changes nothing, neither the text nor the file it is saved to.
    const auto kept = owner.turtle;
    const auto refused = ops.loadFile(path(b, "broken.ttl"));
    assert(! refused.ok && owner.turtle == kept && owner.file == path(b, "b.ttl"));
    const auto missing = ops.loadFile(path(b, "none.ttl"));
    assert(! missing.ok && missing.diagnostics.front().message.find("not found") != std::string::npos && owner.turtle == kept);

    // From no file, nothing is looked for beside one.
    assert(dsp::foldersBeside("").empty() && dsp::threadSearchFolders().empty());

    const bool gone = root.deleteRecursively();
    assert(gone);
    std::printf("CircuitFileTest passed\n");
    return 0;
}
