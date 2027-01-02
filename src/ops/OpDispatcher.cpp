// src/ops/OpDispatcher.cpp

#include "../dsp/ResolveFile.h"
#include "valis/Ops.h"

#include "valis/Analysis.h"
#include "valis/CircuitCompiler.h"
#include "valis/CircuitDiff.h"
#include "valis/CircuitHistory.h"
#include "valis/DspElement.h"
#include "valis/Freesound.h"
#include "valis/OfflineRender.h"
#include "valis/EffectTest.h"
#include "valis/KeyPitch.h"
#include "valis/Song.h"
#include "valis/Score.h"
#include "valis/ScoreCheck.h"
#include "valis/ScoreWrite.h"
#include "valis/SongBuild.h"
#include "valis/SongHearing.h"
#include "valis/SongCheck.h"
#include "valis/SongQuality.h"
#include "valis/SongMix.h"
#include "valis/SongReaper.h"
#include "valis/SongTransmission.h"
#include "valis/SongVoice.h"
#include "valis/SongTune.h"
#include "valis/SongRender.h"
#include "valis/Lint.h"
#include "valis/Loudness.h"
#include "valis/MidiScore.h"
#include "valis/ModalFit.h"
#include "valis/Search.h"
#include "valis/ShotReport.h"
#include "valis/SpectralDistance.h"
#include "valis/Suggest.h"
#include "valis/Ontology.h"
#include "valis/TurtleStore.h"
#include "valis/ValisEngine.h"
#include "valis/Vocabulary.h"

#include "dsp/Random.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <cstdio>

#include <algorithm>
#include <functional>
#include <sstream>

namespace valis {

namespace {

/// Minimal JSON emission. The MCP layer needs structured output and juce::var
/// is not available to valis_core's dependents at this level, so build it here
/// and keep the escaping in one place.
std::string escape(std::string_view text)
{
    std::string out;
    out.reserve(text.size() + 8);
    for (const char c : text)
    {
        switch (c)
        {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (static_cast<unsigned char>(c) < 0x20)
                {
                    char buffer[8];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", c);
                    out += buffer;
                }
                else
                {
                    out += c;
                }
        }
    }
    return out;
}

/// A JSON string literal. Named for what it makes rather than what it does
/// to it, because <iomanip>'s std::quoted would otherwise be found by
/// argument-dependent lookup and win for a std::string argument.
std::string jsonString(std::string_view text) { return "\"" + escape(text) + "\""; }

std::string number(double value)
{
    std::ostringstream out;
    out.precision(10);
    out << value;
    return out.str();
}

}  // namespace

// ---------------------------------------------------------------------------
// Circuit source
// ---------------------------------------------------------------------------

OpResult OpDispatcher::getTurtle() const
{
    if (! ctx.readTurtle)
        return OpResult::failure("no circuit source is attached");

    return OpResult::success(ctx.readTurtle());
}

OpResult OpDispatcher::setTurtleUnrecorded(const std::string& turtle)
{
    if (! ctx.writeTurtle)
        return OpResult::failure("this circuit is read only");

    OpResult result;
    result.ok = ctx.writeTurtle(turtle, result.diagnostics);
    return result;
}

OpResult OpDispatcher::validate(const std::string& turtle) const
{
    if (ctx.ontology == nullptr)
        return OpResult::failure("no ontology loaded");

    OpResult result;

    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    if (! store.parse(turtle, "urn:valis:circuit", parseErrors))
    {
        for (const auto& e : parseErrors)
            result.diagnostics.push_back({e.message, {}, e.line, e.col});
        return result;
    }

    CircuitModel model;
    if (! model.build(store, *ctx.ontology, result.diagnostics))
        return result;

    CompiledCircuit compiled;
    CircuitCompiler compiler;
    result.ok = compiler.compile(model, *ctx.ontology, compiled, result.diagnostics);

    if (result.ok)
        result.value = std::to_string(compiled.nodes.size()) + " nodes";

    return result;
}

// ---------------------------------------------------------------------------
// Introspection
// ---------------------------------------------------------------------------

std::vector<ElementTypeInfo> OpDispatcher::listElementTypes() const
{
    std::vector<ElementTypeInfo> result;
    if (ctx.ontology == nullptr)
        return result;

    for (const auto* type : ctx.ontology->types())
    {
        ElementTypeInfo info;
        info.classIri       = type->classIri;
        info.label          = type->label;
        info.implementation = type->implementation;
        info.linear         = type->linear;

        for (const auto& port : type->ports)
            info.ports.push_back({port.symbol, port.name, port.unitSymbol,
                                  port.input, port.control, port.event, port.buffer,
                                  port.defaultValue, port.minimum, port.maximum});

        result.push_back(std::move(info));
    }
    return result;
}

OpResult OpDispatcher::getGraph() const
{
    if (! ctx.readModel)
        return OpResult::failure("no circuit is loaded");

    const auto* model = ctx.readModel();
    if (model == nullptr)
        return OpResult::failure("no circuit is loaded");

    std::string json = "{\"id\":" + jsonString(model->id()) + ",\"elements\":[";

    bool first = true;
    for (const auto& element : model->elements())
    {
        if (! first) json += ",";
        first = false;

        json += "{\"id\":" + jsonString(element.id)
              + ",\"type\":" + jsonString(element.typeIri)
              + ",\"label\":" + jsonString(element.label);

        // An element the model expanded out of a val:Subcircuit says so, and
        // which voice of a pool it belongs to, so a caller can tell a written
        // element from a generated one.
        if (! element.instance.empty())
        {
            json += ",\"instance\":" + jsonString(element.instance)
                  + ",\"instanceType\":" + jsonString(element.instanceType);
            if (element.voice >= 0)
                json += ",\"voice\":" + std::to_string(element.voice);
        }

        if (! element.options.empty())
        {
            json += ",\"options\":{";
            bool firstOption = true;
            for (const auto& [key, value] : element.options)
            {
                if (! firstOption) json += ",";
                firstOption = false;
                json += jsonString(key) + ":" + jsonString(value);
            }
            json += "}";
        }

        json += ",\"properties\":{";

        bool firstProperty = true;
        for (const auto& [name, value] : element.properties)
        {
            if (! firstProperty) json += ",";
            firstProperty = false;
            json += jsonString(name) + ":" + number(value);
        }
        json += "}}";
    }

    json += "],\"arcs\":[";
    first = true;
    for (const auto& arc : model->arcs())
    {
        if (! first) json += ",";
        first = false;

        json += "{\"id\":" + jsonString(arc.id)
              + ",\"from\":{\"node\":" + jsonString(arc.fromNode) + ",\"port\":" + jsonString(arc.fromPort) + "}"
              + ",\"to\":{\"node\":"   + jsonString(arc.toNode)   + ",\"port\":" + jsonString(arc.toPort)   + "}"
              + ",\"depth\":" + number(arc.depth) + "}";
    }

    json += "]}";
    return OpResult::success(std::move(json));
}

// ---------------------------------------------------------------------------
// Graph editing
//
// Every edit is expressed as a change to the Turtle source, then re-validated
// through setTurtle. There is no second path into the model, so an edit made
// over MCP goes through exactly what the text editor goes through.
// ---------------------------------------------------------------------------

namespace {

/// Applies a structural edit, restoring the previous source if it will not
/// validate. Ops are atomic: an edit either happens or leaves nothing behind.
OpResult applyEdit(OpDispatcher& ops,
                   const std::function<std::string()>& readTurtle,
                   std::string edited)
{
    const auto previous = readTurtle();

    auto result = ops.setTurtle(std::move(edited));
    if (! result.ok)
    {
        std::vector<Diagnostic> ignored;
        ops.setTurtle(previous);
    }
    return result;
}

/// Appends a triple block before the end of the source. Structural edits
/// re-serialise, so hand formatting is not preserved - the text view stays
/// authoritative for prose.
std::string withCircuitMember(const std::string& turtle,
                              const std::string& circuitId,
                              const std::string& property,
                              const std::string& member)
{
    (void) circuitId;
    return turtle + "\n<" + circuitId + "> <" + property + "> <" + member + "> .\n";
}

}  // namespace

namespace {

/// The local names of every element class, for the nearest-name suggestions.
std::vector<std::string> elementNames(const Ontology& ontology)
{
    std::vector<std::string> names;
    for (const auto* type : ontology.types())
        names.push_back(vocab::shortName(type->classIri));
    return names;
}

}  // namespace

OpResult OpDispatcher::describeElement(const std::string& name) const
{
    if (ctx.ontology == nullptr)
        return OpResult::failure("no ontology loaded");

    // val:Ladder, Ladder, the full IRI and ladder all mean the same thing.
    std::string local = name;
    const auto startsWith = [&](std::string_view prefix)
    {
        return local.size() >= prefix.size() &&
               std::equal(prefix.begin(), prefix.end(), local.begin(),
                          [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
    };
    if (startsWith("val:"))
        local = local.substr(4);
    else if (local.rfind(vocab::VAL, 0) == 0)
        local = local.substr(vocab::VAL.size());

    const ElementType* type = ctx.ontology->find(vocab::valTerm(local));
    if (type == nullptr)
    {
        for (const auto* candidate : ctx.ontology->types())
        {
            const auto short_ = vocab::shortName(candidate->classIri);
            if (short_.size() == local.size() &&
                std::equal(short_.begin(), short_.end(), local.begin(),
                           [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); }))
            {
                type = candidate;
                break;
            }
        }
    }

    if (type == nullptr)
        return OpResult::failure("no element class '" + name + "'." +
                                 didYouMean("val:", closestNames(local, elementNames(*ctx.ontology))) +
                                 " list_element_types names every class.");

    std::string json = "{\"class\":" + jsonString(vocab::shortName(type->classIri))
                     + ",\"label\":" + jsonString(type->label)
                     + ",\"linear\":" + (type->linear ? "true" : "false")
                     + ",\"description\":" + jsonString(type->comment) + ",\"ports\":[";

    for (std::size_t i = 0; i < type->ports.size(); ++i)
    {
        const auto& port = type->ports[i];
        json += std::string(i ? "," : "") + "{\"symbol\":" + jsonString(port.symbol)
              + ",\"name\":" + jsonString(port.name)
              + ",\"direction\":" + (port.input ? "\"in\"" : "\"out\"")
              + ",\"rate\":" + jsonString(port.rateName());

        if (port.control && port.input)
        {
            json += ",\"default\":" + number(port.defaultValue) + ",\"minimum\":" + number(port.minimum)
                  + ",\"maximum\":" + number(port.maximum);
            if (! port.unitSymbol.empty())
                json += ",\"unit\":" + jsonString(port.unitSymbol);
            if (port.logarithmic)
                json += ",\"logarithmic\":true";
            if (port.isBinary())
                json += ",\"toggle\":true";
        }

        if (! port.scalePoints.empty())
        {
            json += ",\"choices\":[";
            for (std::size_t c = 0; c < port.scalePoints.size(); ++c)
                json += std::string(c ? "," : "") + "{\"value\":" + number(port.scalePoints[c].first)
                      + ",\"label\":" + jsonString(port.scalePoints[c].second) + "}";
            json += "]";
        }

        if (! port.comment.empty())
            json += ",\"description\":" + jsonString(port.comment);
        json += "}";
    }
    json += "],\"options\":[";

    // The options this class lists, then the one every element takes.
    std::vector<std::string> options = type->options;
    options.push_back("oversampling");
    bool first = true;
    for (const auto& option : options)
    {
        const auto* described = ctx.ontology->findOption(option);

        // The first paragraph only. An option such as oversampling carries a long essay in the
        // ontology, and sending it with every element would bury the ones that matter.
        std::string words = described != nullptr ? described->comment : "";
        if (const auto end = words.find("\n\n"); end != std::string::npos)
            words.resize(end);

        json += std::string(first ? "" : ",") + "{\"name\":" + jsonString(option)
              + ",\"type\":" + jsonString(described != nullptr ? described->range : "")
              + ",\"description\":" + jsonString(words) + "}";
        first = false;
    }
    json += "]}";

    return OpResult::success(std::move(json));
}

OpResult OpDispatcher::addNodeUnrecorded(const std::string& id, const std::string& classIri)
{
    if (ctx.ontology == nullptr)
        return OpResult::failure("no ontology loaded");

    const auto resolved = vocab::expand(classIri);
    if (ctx.ontology->find(resolved) == nullptr)
    {
        std::string local = classIri;
        if (local.rfind("val:", 0) == 0)
            local = local.substr(4);

        return OpResult::failure("unknown or abstract element class " + classIri + "." +
                                 didYouMean("val:", closestNames(local, elementNames(*ctx.ontology))));
    }

    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;
    if (model == nullptr)
        return OpResult::failure("no circuit is loaded");

    if (model->findElement(id) != nullptr)
        return OpResult::failure("an element with id " + id + " already exists");

    auto turtle = ctx.readTurtle();
    turtle += "\n<" + id + "> <" + vocab::rdf::type + "> <" + resolved + "> .\n";
    turtle = withCircuitMember(turtle, model->id(), vocab::val::element, id);

    return applyEdit(*this, ctx.readTurtle, std::move(turtle));
}

OpResult OpDispatcher::applyEditsUnrecorded(const std::vector<GraphEdit>& edits)
{
    if (ctx.ontology == nullptr)
        return OpResult::failure("no ontology loaded");
    if (edits.empty())
        return OpResult::failure("there are no edits to apply");
    if (edits.size() > 500)
        return OpResult::failure("at most 500 edits at a time; " + std::to_string(edits.size()) + " were sent");

    const auto* current = ctx.readModel ? ctx.readModel() : nullptr;
    if (current == nullptr || ! ctx.readTurtle || ! ctx.writeTurtle)
        return OpResult::failure("no circuit is loaded");

    // The private copy: the source text and the model built from it. Each edit reads the model and
    // writes the text, exactly as it would on the real circuit, and the copy only has to parse
    // and build, since a state between two edits need not be a circuit that could be installed
    // (the output may be gone until a new one is added).
    struct Scratch
    {
        std::string turtle;
        CircuitModel model;
    } scratch;
    scratch.turtle = ctx.readTurtle();

    {
        rdf::TurtleStore store;
        std::vector<rdf::ParseError> parseErrors;
        std::vector<Diagnostic> ignored;
        if (! store.parse(scratch.turtle, "urn:valis:circuit", parseErrors) ||
            ! scratch.model.build(store, *ctx.ontology, ignored))
            return OpResult::failure("the current circuit no longer builds");
    }

    OpContext inner;
    inner.ontology  = ctx.ontology;
    inner.registry  = ctx.registry;
    inner.readTurtle = [&scratch] { return scratch.turtle; };
    inner.readModel  = [&scratch]() -> const CircuitModel* { return &scratch.model; };
    inner.writeTurtle = [&scratch, this](const std::string& text, std::vector<Diagnostic>& diagnostics)
    {
        rdf::TurtleStore store;
        std::vector<rdf::ParseError> parseErrors;
        if (! store.parse(text, "urn:valis:circuit", parseErrors))
        {
            for (const auto& e : parseErrors)
                diagnostics.push_back({e.message, {}, e.line, e.col});
            return false;
        }

        CircuitModel built;
        if (! built.build(store, *ctx.ontology, diagnostics))
            return false;

        scratch.turtle = text;
        scratch.model = std::move(built);
        return true;
    };
    OpDispatcher trial(inner);

    // An id with no colon belongs to the circuit's own namespace.
    const auto base = [&]
    {
        const auto& id = scratch.model.id();
        const auto hash = id.find('#');
        return hash == std::string::npos ? std::string() : id.substr(0, hash + 1);
    }();
    const auto qualify = [&](const std::string& id)
    {
        return id.find(':') == std::string::npos && ! base.empty() ? base + id : id;
    };

    for (std::size_t i = 0; i < edits.size(); ++i)
    {
        const auto& edit = edits[i];
        OpResult result;
        std::string what;

        switch (edit.kind)
        {
            case GraphEdit::Kind::addNode:
                what = "add_node " + edit.id;
                result = trial.addNode(qualify(edit.id), edit.classIri);
                break;
            case GraphEdit::Kind::removeNode:
                what = "remove_node " + edit.id;
                result = trial.removeNode(qualify(edit.id));
                break;
            case GraphEdit::Kind::connect:
                what = "connect " + edit.fromNode + "." + edit.fromPort + " to " + edit.toNode + "." + edit.toPort;
                result = trial.connect(qualify(edit.fromNode), edit.fromPort, qualify(edit.toNode), edit.toPort, edit.depth);
                break;
            case GraphEdit::Kind::disconnect:
                what = "disconnect " + edit.fromNode + "." + edit.fromPort + " from " + edit.toNode + "." + edit.toPort;
                result = trial.disconnect(qualify(edit.fromNode), edit.fromPort, qualify(edit.toNode), edit.toPort);
                break;
        }

        if (! result.ok)
        {
            std::string why = result.diagnostics.empty() ? std::string("it failed") : result.diagnostics.front().message;
            OpResult failure = OpResult::failure("Edit " + std::to_string(i + 1) + " of " + std::to_string(edits.size())
                                                 + " (" + what + ") failed: " + why + " Nothing was changed.");
            for (std::size_t d = 1; d < result.diagnostics.size(); ++d)
                failure.diagnostics.push_back(result.diagnostics[d]);
            return failure;
        }
    }

    // All of them applied to the copy. Now the circuit as a whole has to compile and load, once.
    const auto previous = ctx.readTurtle();
    OpResult installed;
    installed.ok = ctx.writeTurtle(scratch.turtle, installed.diagnostics);
    if (! installed.ok)
    {
        // The host keeps the text of a refused circuit so that an editor can show it. Here nobody
        // typed it, so the text goes back to what it was, as with any single edit.
        std::vector<Diagnostic> ignored;
        ctx.writeTurtle(previous, ignored);

        std::string why = installed.diagnostics.empty() ? std::string("it was refused") : installed.diagnostics.front().message;
        OpResult failure = OpResult::failure("All " + std::to_string(edits.size()) + " edits applied, but the circuit they make "
                                             "could not be installed: " + why + " Nothing was changed.");
        for (std::size_t d = 1; d < installed.diagnostics.size(); ++d)
            failure.diagnostics.push_back(installed.diagnostics[d]);
        return failure;
    }

    return OpResult::success("{\"applied\":" + std::to_string(edits.size()) + "}");
}

OpResult OpDispatcher::removeNodeUnrecorded(const std::string& id)
{
    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;
    if (model == nullptr)
        return OpResult::failure("no circuit is loaded");

    const auto* element = model->findElement(id);
    if (element == nullptr)
        return OpResult::failure("no element with id " + id);

    // Removing a node removes the arcs that touch it, or the result would not
    // validate. Rebuild the source from the model rather than editing text.
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    if (! store.parse(ctx.readTurtle(), "urn:valis:circuit", parseErrors))
        return OpResult::failure("current circuit no longer parses");

    auto subject = store.uri(id);
    std::vector<std::pair<rdf::Node, rdf::Node>> toRemove;
    store.forEachProperty(subject, [&](const rdf::Node& p, const rdf::Node& o)
                          { toRemove.emplace_back(p, o); });

    for (const auto& [predicate, object] : toRemove)
        store.remove(subject, predicate, object);

    store.remove(store.uri(model->id()), store.uri(vocab::val::element), subject);

    for (const auto& arc : model->arcs())
    {
        if (arc.fromNode != id && arc.toNode != id)
            continue;

        auto arcNode = store.uri(arc.id);
        std::vector<std::pair<rdf::Node, rdf::Node>> arcTriples;
        store.forEachProperty(arcNode, [&](const rdf::Node& p, const rdf::Node& o)
                              { arcTriples.emplace_back(p, o); });
        for (const auto& [predicate, object] : arcTriples)
            store.remove(arcNode, predicate, object);

        store.remove(store.uri(model->id()), store.uri(vocab::val::arc), arcNode);
    }

    store.registerPrefix("val", vocab::VAL);
    return applyEdit(*this, ctx.readTurtle, store.serialise());
}

OpResult OpDispatcher::connectUnrecorded(const std::string& fromNode, const std::string& fromPort,
                               const std::string& toNode,   const std::string& toPort,
                               std::optional<double> depth)
{
    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;
    if (model == nullptr)
        return OpResult::failure("no circuit is loaded");

    if (model->findElement(fromNode) == nullptr)
        return OpResult::failure("no element with id " + fromNode);
    if (model->findElement(toNode) == nullptr)
        return OpResult::failure("no element with id " + toNode);

    const auto* source = model->findElement(fromNode);
    const auto* dest   = model->findElement(toNode);

    if (source->type == nullptr || dest->type == nullptr)
        return OpResult::failure("an element of this arc has no known class");

    const auto* sourcePort = source->type->findPort(fromPort);
    const auto* destPort   = dest->type->findPort(toPort);

    if (sourcePort == nullptr)
        return OpResult::failure(source->type->missingPortMessage(fromPort, false));
    if (destPort == nullptr)
        return OpResult::failure(dest->type->missingPortMessage(toPort, true));
    if (sourcePort->input)
        return OpResult::failure("'" + fromPort + "' is an input port; an arc starts at an output");
    if (! destPort->input)
        return OpResult::failure("'" + toPort + "' is an output port; an arc ends at an input");
    if (sourcePort->control != destPort->control)
        return OpResult::failure("cannot join a " + std::string(sourcePort->control ? "control" : "audio")
                                 + " output to a " + (destPort->control ? "control" : "audio") + " input");

    for (const auto& arc : model->arcs())
        if (arc.fromNode == fromNode && arc.fromPort == fromPort
            && arc.toNode == toNode && arc.toPort == toPort)
            return OpResult::failure("those ports are already connected");

    // A stable id derived from the endpoints, so disconnect can find it again.
    const std::string arcId = model->id() + "-arc-" + vocab::shortName(fromNode) + "-" +
                              fromPort + "-" + vocab::shortName(toNode) + "-" + toPort;

    auto turtle = ctx.readTurtle();
    turtle += "\n<" + arcId + "> <" + vocab::rdf::type + "> <" + vocab::val::Arc + "> ;\n"
              "    <" + vocab::val::from + "> [ <" + vocab::val::node + "> <" + fromNode + "> ; "
              "<" + vocab::val::port + "> \"" + fromPort + "\" ] ;\n"
              "    <" + vocab::val::to + "> [ <" + vocab::val::node + "> <" + toNode + "> ; "
              "<" + vocab::val::port + "> \"" + toPort + "\" ]";

    if (depth.has_value())
        turtle += " ;\n    <" + vocab::valTerm("depth") + "> " + number(*depth);

    turtle += " .\n";
    turtle = withCircuitMember(turtle, model->id(), vocab::val::arc, arcId);

    return applyEdit(*this, ctx.readTurtle, std::move(turtle));
}

OpResult OpDispatcher::disconnectUnrecorded(const std::string& fromNode, const std::string& fromPort,
                                  const std::string& toNode,   const std::string& toPort)
{
    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;
    if (model == nullptr)
        return OpResult::failure("no circuit is loaded");

    const auto match = std::find_if(model->arcs().begin(), model->arcs().end(),
                                    [&](const Arc& arc)
                                    {
                                        return arc.fromNode == fromNode && arc.fromPort == fromPort
                                            && arc.toNode == toNode && arc.toPort == toPort;
                                    });

    if (match == model->arcs().end())
        return OpResult::failure("those ports are not connected");

    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    if (! store.parse(ctx.readTurtle(), "urn:valis:circuit", parseErrors))
        return OpResult::failure("current circuit no longer parses");

    auto arcNode = store.uri(match->id);
    std::vector<std::pair<rdf::Node, rdf::Node>> triples;
    store.forEachProperty(arcNode, [&](const rdf::Node& p, const rdf::Node& o)
                          { triples.emplace_back(p, o); });
    for (const auto& [predicate, object] : triples)
        store.remove(arcNode, predicate, object);

    store.remove(store.uri(model->id()), store.uri(vocab::val::arc), arcNode);

    store.registerPrefix("val", vocab::VAL);
    return applyEdit(*this, ctx.readTurtle, store.serialise());
}


// ---------------------------------------------------------------------------
// History
// ---------------------------------------------------------------------------

bool OpDispatcher::syncHistory()
{
    if (ctx.history == nullptr || ! ctx.readTurtle)
        return false;

    const auto text = ctx.readTurtle();
    if (! ctx.history->empty() && ctx.history->current()->turtle == text)
        return true;

    // Text that is not a circuit (an editor mid-edit) is not a version to return to.
    if (! validate(text).ok)
        return false;

    ctx.history->sync(text, circuitFile());
    return true;
}

template <typename Run>
OpResult OpDispatcher::recorded(const std::string& label, Run&& run)
{
    if (ctx.history == nullptr || editDepth > 0 || ! ctx.readTurtle)
        return run();

    syncHistory();

    ++editDepth;
    auto result = run();
    --editDepth;

    if (result.ok)
        ctx.history->record(label, ctx.readTurtle(), circuitFile());
    return result;
}

std::string OpDispatcher::circuitFile() const
{
    return ctx.readCircuitFile ? ctx.readCircuitFile() : std::string();
}

bool OpDispatcher::install(const std::string& turtle, const std::string& file, std::vector<Diagnostic>& diagnostics)
{
    const auto before = circuitFile();
    if (ctx.writeCircuitFile)
        ctx.writeCircuitFile(file);
    if (ctx.writeTurtle(turtle, diagnostics))
        return true;
    if (ctx.writeCircuitFile)
        ctx.writeCircuitFile(before);
    return false;
}

OpResult OpDispatcher::loadFile(const std::string& path)
{
    if (! ctx.writeTurtle)
        return OpResult::failure("this circuit is read only");

    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(path));
    if (! file.existsAsFile())
        return OpResult::failure("file not found: " + path);

    return recorded("load " + file.getFileName().toStdString(), [&]
    {
        const auto before = ctx.readTurtle ? ctx.readTurtle() : std::string();
        OpResult result;
        result.ok = install(file.loadFileAsString().toStdString(), file.getFullPathName().toStdString(), result.diagnostics);
        if (! result.ok && ctx.readTurtle)                  // or Save would write the refused text over the file that is open
        {
            std::vector<Diagnostic> ignored;
            ctx.writeTurtle(before, ignored);
        }
        return result;
    });
}

OpResult OpDispatcher::setTurtle(const std::string& turtle)
{
    return recorded("set_turtle", [&] { return setTurtleUnrecorded(turtle); });
}

OpResult OpDispatcher::addNode(const std::string& id, const std::string& classIri)
{
    return recorded("add_node " + vocab::shortName(id) + " (" + classIri + ")", [&] { return addNodeUnrecorded(id, classIri); });
}

OpResult OpDispatcher::removeNode(const std::string& id)
{
    return recorded("remove_node " + vocab::shortName(id), [&] { return removeNodeUnrecorded(id); });
}

OpResult OpDispatcher::connect(const std::string& fromNode, const std::string& fromPort,
                               const std::string& toNode, const std::string& toPort, std::optional<double> depth)
{
    return recorded("connect " + vocab::shortName(fromNode) + "." + fromPort + " to " + vocab::shortName(toNode) + "." + toPort,
                    [&] { return connectUnrecorded(fromNode, fromPort, toNode, toPort, depth); });
}

OpResult OpDispatcher::disconnect(const std::string& fromNode, const std::string& fromPort,
                                  const std::string& toNode, const std::string& toPort)
{
    return recorded("disconnect " + vocab::shortName(fromNode) + "." + fromPort + " from " + vocab::shortName(toNode) + "." + toPort,
                    [&] { return disconnectUnrecorded(fromNode, fromPort, toNode, toPort); });
}

OpResult OpDispatcher::applyEdits(const std::vector<GraphEdit>& edits)
{
    return recorded("apply_edits (" + std::to_string(edits.size()) + " edits)", [&] { return applyEditsUnrecorded(edits); });
}

OpResult OpDispatcher::history() const
{
    if (ctx.history == nullptr)
        return OpResult::failure("no history is kept for this circuit");

    std::string json = "{\"current\":" + (ctx.history->empty() ? std::string("null") : std::to_string(ctx.history->current()->id))
                     + ",\"canUndo\":" + (ctx.history->canUndo() ? "true" : "false")
                     + ",\"canRedo\":" + (ctx.history->canRedo() ? "true" : "false") + ",\"versions\":[";

    bool first = true;
    for (const auto& version : ctx.history->versions())
    {
        json += std::string(first ? "" : ",") + "{\"version\":" + std::to_string(version.id)
              + ",\"label\":" + jsonString(version.label)
              + ",\"current\":" + (&version == ctx.history->current() ? "true" : "false") + "}";
        first = false;
    }
    return OpResult::success(json + "]}");
}

OpResult OpDispatcher::undo()
{
    if (ctx.history == nullptr || ! ctx.readTurtle || ! ctx.writeTurtle)
        return OpResult::failure("no history is kept for this circuit");

    // If the text now is not a version and does not compile (an editor mid-edit), the nearest thing to
    // undoing it is to go back to the last text that did: nothing else is lost.
    const bool synced = syncHistory();
    if (ctx.history->empty())
        return OpResult::failure("there is nothing to undo: no version of the circuit has been kept");

    if (! synced)
    {
        const auto& last = *ctx.history->current();
        std::vector<Diagnostic> diagnostics;
        if (! install(last.turtle, last.file, diagnostics))
            return OpResult::failure("the circuit's text does not compile and the last good version could not be restored");
        return OpResult::success("{\"version\":" + std::to_string(last.id) + ",\"restored\":" + jsonString(last.label)
                                 + ",\"note\":\"the circuit's text did not compile, so the last version that did was restored\"}");
    }

    if (! ctx.history->canUndo())
        return OpResult::failure("there is nothing to undo: this is the oldest version kept");

    const std::string undone = ctx.history->current()->label;
    const auto* target = ctx.history->undo();

    std::vector<Diagnostic> diagnostics;
    if (! install(target->turtle, target->file, diagnostics))
    {
        ctx.history->redo();
        OpResult failure = OpResult::failure("the earlier version could not be installed");
        failure.diagnostics.insert(failure.diagnostics.end(), diagnostics.begin(), diagnostics.end());
        return failure;
    }

    return OpResult::success("{\"version\":" + std::to_string(target->id) + ",\"undone\":" + jsonString(undone)
                             + ",\"canUndo\":" + (ctx.history->canUndo() ? "true" : "false")
                             + ",\"canRedo\":true}");
}

OpResult OpDispatcher::redo()
{
    if (ctx.history == nullptr || ! ctx.writeTurtle)
        return OpResult::failure("no history is kept for this circuit");

    if (! ctx.history->canRedo())
        return OpResult::failure("there is nothing to redo: nothing has been undone since the last change");

    // Text typed since the undo would be lost by moving forward; it becomes the new latest version
    // instead, which ends the redo as any new edit does.
    if (ctx.readTurtle && ! ctx.history->empty() && ctx.history->current()->turtle != ctx.readTurtle() && syncHistory())
        return OpResult::failure("the circuit was changed after the undo, so there is nothing to redo");

    const auto* target = ctx.history->redo();
    std::vector<Diagnostic> diagnostics;
    if (! install(target->turtle, target->file, diagnostics))
    {
        ctx.history->undo();
        OpResult failure = OpResult::failure("the later version could not be installed");
        failure.diagnostics.insert(failure.diagnostics.end(), diagnostics.begin(), diagnostics.end());
        return failure;
    }

    return OpResult::success("{\"version\":" + std::to_string(target->id) + ",\"label\":" + jsonString(target->label)
                             + ",\"canUndo\":true,\"canRedo\":" + (ctx.history->canRedo() ? "true" : "false") + "}");
}

OpResult OpDispatcher::diff(std::optional<int> from, std::optional<int> to) const
{
    if (ctx.history == nullptr || ctx.history->empty() || ctx.ontology == nullptr)
        return OpResult::failure("no versions have been kept to compare");

    const auto& versions = ctx.history->versions();
    const CircuitVersion* after = to ? ctx.history->find(*to) : ctx.history->current();
    if (after == nullptr)
        return OpResult::failure("there is no version " + std::to_string(*to) + "; history lists the versions kept");

    const CircuitVersion* before = nullptr;
    if (from)
    {
        before = ctx.history->find(*from);
        if (before == nullptr)
            return OpResult::failure("there is no version " + std::to_string(*from) + "; history lists the versions kept");
    }
    else
    {
        // The one just before `after`.
        for (std::size_t i = 1; i < versions.size(); ++i)
            if (&versions[i] == after)
                before = &versions[i - 1];
        if (before == nullptr)
            return OpResult::failure("version " + std::to_string(after->id) + " is the oldest kept, so there is nothing before it to compare with");
    }

    const auto build = [&](const std::string& text, CircuitModel& model) -> bool
    {
        rdf::TurtleStore store;
        std::vector<rdf::ParseError> parseErrors;
        std::vector<Diagnostic> ignored;
        return store.parse(text, "urn:valis:circuit", parseErrors) && model.build(store, *ctx.ontology, ignored);
    };

    CircuitModel a, b;
    if (! build(before->turtle, a) || ! build(after->turtle, b))
        return OpResult::failure("one of those versions no longer builds, so they cannot be compared");

    const auto changes = diffCircuits(a, b);

    std::string json = "{\"from\":" + std::to_string(before->id) + ",\"to\":" + std::to_string(after->id)
                     + ",\"label\":" + jsonString(after->label) + ",\"count\":" + std::to_string(changes.size()) + ",\"changes\":[";
    for (std::size_t i = 0; i < changes.size(); ++i)
        json += (i ? "," : "") + jsonString(changes[i]);
    return OpResult::success(json + "]}");
}

// ---------------------------------------------------------------------------
// Parameters
// ---------------------------------------------------------------------------

OpResult OpDispatcher::getSample(const std::string& nodeId) const
{
    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;
    if (model == nullptr)
        return OpResult::failure("no circuit is loaded");

    if (model->findElement(nodeId) == nullptr)
        return OpResult::failure("no element with id " + nodeId);

    if (! ctx.readSample)
        return OpResult::failure("this host cannot report sample files");

    return OpResult::success(ctx.readSample(nodeId));
}

OpResult OpDispatcher::setSample(const std::string& nodeId, const std::string& path)
{
    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;
    if (model == nullptr)
        return OpResult::failure("no circuit is loaded");

    const auto* element = model->findElement(nodeId);
    if (element == nullptr)
        return OpResult::failure("no element with id " + nodeId);

    if (! ctx.writeSample)
        return OpResult::failure("this host cannot load sample files");

    std::string error;
    if (! ctx.writeSample(nodeId, path, error))
        return OpResult::failure(error);

    return OpResult::success(path);
}

std::vector<ParamInfo> OpDispatcher::listParams() const
{
    std::vector<ParamInfo> result;

    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;
    if (model == nullptr)
        return result;

    for (const auto& binding : model->params())
    {
        ParamInfo info;
        info.slot       = binding.slot;
        info.name       = binding.name;
        info.symbol     = binding.symbol;
        info.targetNode = binding.targetNode;
        info.property   = binding.propertySymbol;
        info.morphA     = binding.morphA;
        info.morphB     = binding.morphB;

        if (const auto* element = model->findElement(binding.targetNode);
            element != nullptr && element->type != nullptr)
        {
            if (const auto* port = element->type->findProperty(binding.propertySymbol))
            {
                // The binding's own range, where it gives one, is the knob's range: it is what the
                // Controls view and the host parameter use, so it is what a caller must see and be clamped to.
                info.minimum = binding.rangeMinimum(port->minimum);
                info.maximum = binding.rangeMaximum(port->maximum);
                info.unit    = port->unitSymbol;

                // What is running, not what the Turtle declared: a host or an
                // MCP client may have moved it since the circuit loaded, and
                // set_param followed by get_param has to agree.
                info.value = element->valueOf(binding.propertySymbol);
                if (ctx.engine != nullptr)
                    if (const auto live = ctx.engine->getControl(binding.targetNode,
                                                                 binding.propertySymbol))
                        info.value = *live;
            }
        }

        result.push_back(std::move(info));
    }

    std::sort(result.begin(), result.end(),
              [](const ParamInfo& a, const ParamInfo& b) { return a.slot < b.slot; });
    return result;
}

OpResult OpDispatcher::getParam(int slot) const
{
    for (const auto& param : listParams())
        if (param.slot == slot)
            return OpResult::success(number(param.value));

    return OpResult::failure("no parameter bound to slot " + std::to_string(slot));
}

OpResult OpDispatcher::setParam(int slot, double value)
{
    if (ctx.engine == nullptr)
        return OpResult::failure("no engine attached");

    for (const auto& param : listParams())
    {
        if (param.slot != slot)
            continue;

        const auto clamped = std::clamp(value, param.minimum, param.maximum);
        // The engine at once, every voice of it, and the knob, which the host reads and saves.
        ctx.engine->setControl(param.targetNode, param.property, static_cast<float>(clamped));
        if (const auto* model = ctx.readModel ? ctx.readModel() : nullptr)
            for (const auto& binding : model->params())
                if (binding.slot == slot)
                    for (const auto& [node, port] : binding.alsoTargets)
                        ctx.engine->setControl(node, port, static_cast<float>(clamped));
        if (ctx.writeParam)
            ctx.writeParam(slot, clamped);

        OpResult result = OpResult::success(number(clamped));
        if (value < param.minimum || value > param.maximum)
            result.diagnostics.push_back(
                {"value clamped to [" + number(param.minimum) + ", " + number(param.maximum) + "]",
                 param.targetNode});
        return result;
    }

    return OpResult::failure("no parameter bound to slot " + std::to_string(slot));
}

OpResult OpDispatcher::morph(double position)
{
    const double t = std::clamp(position, 0.0, 1.0);

    std::string moved = "[";
    int count = 0;
    for (const auto& param : listParams())
    {
        if (! param.morphA || ! param.morphB)
            continue;

        const auto result = setParam(param.slot, *param.morphA + (*param.morphB - *param.morphA) * t);
        if (! result.ok)
            return result;

        moved += (count++ == 0 ? "" : ",") + std::to_string(param.slot);
    }

    if (count == 0)
        return OpResult::failure("no parameter declares both val:valueA and val:valueB");

    OpResult result = OpResult::success(moved + "]");
    if (!std::equal_to<>{}(t, position))
        result.diagnostics.push_back({"position clamped to [0, 1]", {}});
    return result;
}

OpResult OpDispatcher::randomize(unsigned seed, double amount, const std::vector<int>& keep)
{
    const double blend = std::clamp(amount, 0.0, 1.0);

    dsp::Random random(seed * 2654435761u + 0x9E3779B9u);

    std::string set = "[";
    int count = 0;
    for (const auto& param : listParams())
    {
        // Drawn for every parameter, kept or not, so keeping one does not
        // reshuffle the values of the rest.
        const double draw = param.minimum + (param.maximum - param.minimum) * random.next();

        if (std::find(keep.begin(), keep.end(), param.slot) != keep.end())
            continue;

        const auto result = setParam(param.slot, param.value + (draw - param.value) * blend);
        if (! result.ok)
            return result;

        set += (count++ == 0 ? "" : ",") + std::string("{\"slot\":") + std::to_string(param.slot)
             + ",\"value\":" + result.value + "}";
    }

    if (count == 0)
        return OpResult::failure("the circuit has no parameters to randomise");

    return OpResult::success(set + "]");
}

OpResult OpDispatcher::getProfile() const
{
    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;
    if (model == nullptr)
        return OpResult::failure("no circuit is loaded");

    const auto& profile = model->profile();

    const auto array = [](const std::vector<std::string>& values)
    {
        std::string json = "[";
        for (std::size_t i = 0; i < values.size(); ++i)
            json += (i == 0 ? "" : ",") + jsonString(values[i]);
        return json + "]";
    };

    std::string json = "{\"id\":" + jsonString(model->id())
                     + ",\"declared\":" + (profile.declared ? "true" : "false")
                     + ",\"label\":" + jsonString(profile.label)
                     + ",\"comment\":" + jsonString(profile.comment)
                     + ",\"vendor\":" + jsonString(profile.vendor)
                     + ",\"homepage\":" + jsonString(profile.homepage)
                     + ",\"caution\":" + jsonString(profile.caution)
                     + ",\"role\":" + array(profile.roles)
                     + ",\"accepts\":" + array(profile.accepts)
                     + ",\"produces\":" + array(profile.produces)
                     + ",\"genre\":" + array(profile.genres)
                     + ",\"recommendedBefore\":" + array(profile.recommendedBefore)
                     + ",\"recommendedAfter\":" + array(profile.recommendedAfter)
                     + ",\"companion\":" + array(profile.companions)
                     + "}";

    return OpResult::success(std::move(json));
}

OpResult OpDispatcher::getDiagnostics() const
{
    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;

    std::string json = "{\"loaded\":";
    json += model != nullptr ? "true" : "false";

    if (model != nullptr)
    {
        json += ",\"elements\":" + std::to_string(model->elements().size());
        json += ",\"arcs\":" + std::to_string(model->arcs().size());
        json += ",\"params\":" + std::to_string(model->params().size());

        // The size of a voice pool, where there is one: an element carries the
        // voice it belongs to, and this is how many there are.
        int voices = 0;
        for (const auto& element : model->elements())
            voices = std::max(voices, element.voice + 1);
        json += ",\"voices\":" + std::to_string(voices);
    }

    if (ctx.engine != nullptr)
    {
        json += ",\"latency\":" + std::to_string(ctx.engine->latencyInSamples());
        json += ",\"sampleRate\":" + number(ctx.engine->currentSampleRate());

        // A circuit can load and still have an element that could not do what it was asked,
        // such as a player whose sound file is missing. It plays on, silent or unchanged, so
        // without this list a caller would see a healthy circuit that makes no sound.
        json += ",\"problems\":[";
        bool first = true;
        for (const auto& [node, message] : ctx.engine->notes())
        {
            json += std::string(first ? "" : ",") + "{\"node\":" + jsonString(node)
                  + ",\"message\":" + jsonString(message) + "}";
            first = false;
        }
        json += "]";
    }

    json += "}";
    return OpResult::success(std::move(json));
}

// ---------------------------------------------------------------------------
// Playing, measuring, rendering, saving
// ---------------------------------------------------------------------------

OpResult OpDispatcher::noteOn(int noteNumber, double velocity)
{
    if (ctx.engine == nullptr)
        return OpResult::failure("no engine");
    if (noteNumber < 0 || noteNumber > 127)
        return OpResult::failure("note must be between 0 and 127");

    ctx.engine->noteOn(noteNumber, static_cast<float>(std::clamp(velocity, 0.0, 1.0)));
    return OpResult::success();
}

OpResult OpDispatcher::noteOff(int noteNumber)
{
    if (ctx.engine == nullptr)
        return OpResult::failure("no engine");
    if (noteNumber < 0 || noteNumber > 127)
        return OpResult::failure("note must be between 0 and 127");

    ctx.engine->noteOff(noteNumber);
    return OpResult::success();
}

OpResult OpDispatcher::allNotesOff()
{
    if (ctx.engine == nullptr)
        return OpResult::failure("no engine");

    ctx.engine->allNotesOff();
    return OpResult::success();
}

OpResult OpDispatcher::readOutputs(const std::string& nodeId) const
{
    if (ctx.engine == nullptr)
        return OpResult::failure("no engine");

    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;
    if (model == nullptr)
        return OpResult::failure("no circuit is loaded");

    if (! nodeId.empty() && model->findElement(nodeId) == nullptr)
        return OpResult::failure("no element '" + nodeId + "'");

    std::string json = "{\"nodes\":[";
    bool firstNode = true;

    for (const auto& element : model->elements())
    {
        if (! nodeId.empty() && element.id != nodeId)
            continue;
        if (element.type == nullptr)
            continue;

        const auto outputs = element.type->portsMatching(false, true);
        if (outputs.empty())
            continue;

        if (! firstNode) json += ",";
        firstNode = false;

        json += "{\"id\":" + jsonString(element.id)
              + ",\"type\":" + jsonString(element.typeIri)
              + ",\"outputs\":{";

        bool firstPort = true;
        for (const auto* port : outputs)
        {
            if (! firstPort) json += ",";
            firstPort = false;

            const auto value = ctx.engine->getControlOutput(element.id, port->symbol);
            json += jsonString(port->symbol) + ":";
            json += value ? number(static_cast<double>(*value)) : std::string("null");
        }

        json += "}}";
    }

    json += "]}";
    return OpResult::success(std::move(json));
}

namespace {

/// A model, a compiled circuit and an engine made from the circuit's current text, apart from the
/// one that is playing: for work that needs to run the circuit without touching it.
struct FreshRig
{
    CircuitModel model;
    CompiledCircuit compiled;
    ValisEngine engine;
};

/// Builds a private model, compiler and engine from `turtle`. Nothing live is read, so it is the message thread's
/// only because it parses and compiles; on a worker it works from a snapshot's text (see CircuitSnapshot). The files
/// it names are read here, and looked for first beside `circuitFile`.
OpResult buildFreshRig(const OpContext& ctx, const std::string& turtle, const std::string& circuitFile, double sampleRate, int block,
                       FreshRig& rig)
{
    const dsp::ScopedFileSearch search(dsp::foldersBeside(circuitFile));
    if (ctx.ontology == nullptr || ctx.registry == nullptr)
        return OpResult::failure("no ontology or registry");
    if (turtle.empty())
        return OpResult::failure("no circuit is loaded");

    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    if (! store.parse(turtle, "urn:valis:render", parseErrors))
    {
        OpResult result = OpResult::failure("the circuit will not parse");
        for (const auto& e : parseErrors)
            result.diagnostics.push_back({e.message, {}, e.line, e.col});
        return result;
    }

    std::vector<Diagnostic> diagnostics;
    if (! rig.model.build(store, *ctx.ontology, diagnostics))
    {
        OpResult result = OpResult::failure("the circuit will not build");
        result.diagnostics = std::move(diagnostics);
        return result;
    }

    CircuitCompiler compiler;
    if (! compiler.compile(rig.model, *ctx.ontology, rig.compiled, diagnostics))
    {
        OpResult result = OpResult::failure("the circuit will not compile");
        result.diagnostics = std::move(diagnostics);
        return result;
    }

    rig.engine.prepare(sampleRate, block);

    std::string error;
    if (! rig.engine.load(rig.compiled, *ctx.registry, error))
        return OpResult::failure("the circuit will not load: " + error);

    return OpResult::success();
}

}  // namespace

struct RenderJob::Impl
{
    std::string path;
    double seconds = 0.0, sampleRate = 0.0, velocity = 1.0, tempo = 120.0;
    int note = -1;
    bool rolling = false, hasMidi = false;
    std::vector<TimedNote> score;
    FreshRig rig;
};

RenderJob::RenderJob(std::unique_ptr<Impl> i) : impl(std::move(i)) {}
RenderJob::~RenderJob() = default;

std::unique_ptr<RenderJob> OpDispatcher::beginRender(const std::string& path, double seconds, double sampleRate,
                                                     int note, double velocity,
                                                     const std::string& midiPath, double tempo, bool rolling,
                                                     OpResult& failure) const
{
    if (path.empty())
    {
        failure = OpResult::failure("render needs an output path");
        return nullptr;
    }

    constexpr int kBlock = 512;

    auto impl = std::make_unique<RenderJob::Impl>();
    impl->path       = path;
    impl->tempo      = std::clamp(tempo, 20.0, 400.0);
    impl->seconds    = std::clamp(seconds, 0.05, 300.0);
    impl->sampleRate = std::clamp(sampleRate, 8000.0, 192000.0);
    impl->note       = note;
    impl->velocity   = velocity;
    impl->rolling    = rolling;
    impl->hasMidi    = ! midiPath.empty();

    if (impl->hasMidi)
    {
        std::string midiError;
        if (! readMidiScore(midiPath, impl->tempo, impl->sampleRate, impl->score, midiError))
        {
            failure = OpResult::failure(midiError);
            return nullptr;
        }
    }

    // A fresh model, compiler and engine, so rendering neither reads nor
    // disturbs whatever the plugin is currently playing.
    if (! ctx.readTurtle)
    {
        failure = OpResult::failure("no circuit is loaded");
        return nullptr;
    }
    if (auto built = buildFreshRig(ctx, ctx.readTurtle(), circuitFile(), impl->sampleRate, kBlock, impl->rig); ! built.ok)
    {
        failure = std::move(built);
        return nullptr;
    }

    return std::unique_ptr<RenderJob>(new RenderJob(std::move(impl)));
}

OpResult RenderJob::run()
{
    constexpr int kBlock = 512;

    const auto& path       = impl->path;
    const double seconds    = impl->seconds;
    const double sampleRate = impl->sampleRate;
    const double tempo      = impl->tempo;
    const bool rolling      = impl->rolling;
    const auto& score       = impl->score;
    auto& engine   = impl->rig.engine;
    auto& compiled = impl->rig.compiled;

    const auto total = static_cast<int>(seconds * sampleRate);

    // A single note is placed in the score like any other event: it fires at the start and is released with a fifth of
    // the render left, so an envelope's release is part of what is measured.
    std::vector<TimedNote> events = score;
    if (! impl->hasMidi && impl->note >= 0 && impl->note <= 127)
    {
        events.push_back({0, true, impl->note, static_cast<float>(std::clamp(impl->velocity, 0.0, 1.0))});
        events.push_back({static_cast<long long>(static_cast<double>(total) * 0.8), false, impl->note, 0.0f});
    }

    BlockRun run;
    run.sampleRate = sampleRate;
    run.tempo = tempo;
    run.rolling = rolling;
    run.blockSize = kBlock;
    StereoAudio audio;
    renderBlocks(engine, std::vector<float>(static_cast<std::size_t>(total), 0.0f), events, run, audio);
    auto& left = audio.left;
    auto& right = audio.right;

    juce::File outputFile(juce::File::isAbsolutePath(juce::String(path))
                              ? juce::File(juce::String(path))
                              : juce::File::getCurrentWorkingDirectory()
                                    .getChildFile(juce::String(path)));
    outputFile.deleteFile();

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream(outputFile.createOutputStream());
    if (stream == nullptr)
        return OpResult::failure("cannot write " + outputFile.getFullPathName().toStdString());

    const auto writerOptions = juce::AudioFormatWriterOptions()
                                   .withSampleRate(sampleRate)
                                   .withNumChannels(2)
                                   .withBitsPerSample(24);

    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream, writerOptions));
    if (writer == nullptr)
        return OpResult::failure("cannot create a wav writer");

    const float* channels[] = { left.data(), right.data() };
    writer->writeFromFloatArrays(channels, 2, total);
    writer.reset();

    // Measured over both channels, so a circuit that is silent on the left and loud on the
    // right is not reported as silent. The analysis says what kind of sound it is.
    const auto report = analyseSignal(left, right, sampleRate);
    const double peak = report.peak;
    const double rms = report.rms;
    const bool finite = report.nonFinite == 0;

    std::string json = "{\"path\":" + jsonString(outputFile.getFullPathName().toStdString())
                     + ",\"seconds\":" + number(seconds)
                     + ",\"sampleRate\":" + number(sampleRate)
                     + ",\"nodes\":" + std::to_string(compiled.nodes.size())
                     + ",\"latency\":" + std::to_string(engine.latencyInSamples())
                     + ",\"peak\":" + number(peak)
                     + ",\"rms\":" + number(rms)
                     + ",\"finite\":" + (finite ? "true" : "false")
                     + ",\"analysis\":" + reportToJson(report)
                     + "}";

    return OpResult::success(std::move(json));
}


OpResult OpDispatcher::render(const std::string& path, double seconds, double sampleRate,
                              int note, double velocity,
                              const std::string& midiPath, double tempo, bool rolling) const
{
    OpResult failure;
    auto job = beginRender(path, seconds, sampleRate, note, velocity, midiPath, tempo, rolling, failure);
    return job != nullptr ? job->run() : failure;
}

OpResult OpDispatcher::lint() const
{
    const auto* model = ctx.readModel ? ctx.readModel() : nullptr;
    if (model == nullptr)
        return OpResult::failure("no circuit is loaded");

    return OpResult::success(lintToJson(lintCircuit(*model)));
}

namespace {
OpResult fromShot(const ShotResult& r)
{
    return r.ok ? OpResult::success(r.json) : OpResult::failure(r.error);
}
}  // namespace

OpResult OpDispatcher::measure(const std::string& path, bool brief) const
{
    return fromShot(shotMeasure(path, brief));
}

OpResult OpDispatcher::compare(const std::string& pathA, const std::string& pathB) const
{
    return fromShot(shotCompare(pathA, pathB));
}

OpResult OpDispatcher::listen(const std::string& path, const std::vector<std::string>& queries) const
{
    return fromShot(shotListen(path, queries));
}

OpResult OpDispatcher::soundsLike(const std::string& path, const std::string& sentence) const
{
    return fromShot(shotIs(path, sentence));
}

OpResult OpDispatcher::findSounds(const std::vector<std::string>& folders, const std::string& sentence, const std::string& like, int limit,
                                  double maxSeconds, double budgetSeconds) const
{
    return fromShot(shotFind(folders, sentence, like, limit, maxSeconds, budgetSeconds));
}

namespace {

/// Reads a song file; `file` is the song file itself, whose directory the song's relative paths are read against.
OpResult loadSongFile(const std::string& path, Song& song, juce::File& file)
{
    file = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(path));
    if (! file.existsAsFile())
        return OpResult::failure("no song file at " + file.getFullPathName().toStdString());

    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    if (! store.parseFile(file.getFullPathName().toStdString(), parseErrors))
    {
        std::string message = "the song file does not parse:";
        for (const auto& e : parseErrors)
            message += "\n  " + e.toString();
        return OpResult::failure(message);
    }

    std::vector<Diagnostic> diagnostics;
    if (! Song::read(store, song, diagnostics))
    {
        std::string message = "not a usable song:";
        for (const auto& d : diagnostics)
            message += "\n  " + d.message;
        return OpResult::failure(message);
    }
    return OpResult::success();
}

/// Reads the score a song names (val:score), checked against the song.
OpResult loadScoreFile(const Song& song, const juce::File& songFile, Score& score)
{
    if (song.score.empty())
        return OpResult::failure("the song names no score (val:score); its notes are written elsewhere");
    const auto file = songFile.getParentDirectory().getChildFile(juce::String(song.score));
    if (! file.existsAsFile())
        return OpResult::failure("no score file at " + file.getFullPathName().toStdString());

    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    if (! store.parseFile(file.getFullPathName().toStdString(), parseErrors))
    {
        std::string message = "the score file does not parse:";
        for (const auto& e : parseErrors)
            message += "\n  " + e.toString();
        return OpResult::failure(message);
    }
    std::vector<Diagnostic> diagnostics;
    if (! Score::read(store, song, score, diagnostics))
    {
        std::string message = "not a usable score:";
        for (const auto& d : diagnostics)
            message += "\n  " + d.message;
        return OpResult::failure(message);
    }
    return OpResult::success();
}

juce::String inSongDirectory(const juce::File& songFile, const std::string& given, const char* fallback)
{
    if (given.empty())
        return songFile.getParentDirectory().getChildFile(fallback).getFullPathName();
    return juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(given)).getFullPathName();
}

/// The sound files in a song's samples/ folder, each with the credit record beside it (the same name with .json, as
/// Valis's freesound_download and the freesound MCP server's fetch_sound write it), and what stands in the way of a
/// release: a file with no record, a record with no licence, a CC BY sound with no author to credit, and a licence that
/// forbids commercial use (CC BY-NC) or allows only sampling (Sampling+).
void sampleCredits(const juce::File& songDirectory, juce::Array<juce::var>& credits, juce::Array<juce::var>& warnings)
{
    const auto folder = songDirectory.getChildFile("samples");
    if (! folder.isDirectory())
        return;
    auto files = folder.findChildFiles(juce::File::findFiles, true, "*.wav;*.flac;*.ogg;*.aif;*.aiff;*.mp3");
    files.sort();
    for (const auto& file : files)
    {
        const auto name = file.getRelativePathFrom(songDirectory);
        const auto record = file.withFileExtension("json");
        auto* o = new juce::DynamicObject();
        o->setProperty("file", name);
        credits.add(juce::var(o));
        if (! record.existsAsFile())
        {
            warnings.add(name + ": no credit record (" + record.getFileName()
                         + ") beside it, so nothing says where it came from or under what licence");
            continue;
        }
        const auto json = juce::JSON::parse(record.loadFileAsString());
        if (! json.isObject())
        {
            warnings.add(name + ": its credit record " + record.getFileName() + " is not a JSON object");
            continue;
        }
        const auto text = [&](const char* key) { return json.getProperty(key, {}).toString().trim(); };
        const auto licence = text("license"), author = text("author"), page = text("page");
        o->setProperty("record", record.getRelativePathFrom(songDirectory));
        for (const auto* key : {"name", "author", "license", "page", "attribution"})
            if (text(key).isNotEmpty())
                o->setProperty(key, text(key));

        const auto lower = (licence + " " + text("license_name")).toLowerCase();
        if (licence.isEmpty())
            warnings.add(name + ": its credit record names no licence");
        else if (lower.contains("by-nc") || lower.contains("noncommercial") || lower.contains("non-commercial"))
            warnings.add(name + ": licensed " + licence + ", which forbids commercial use; replace it before a release "
                         "that is sold or earns money");
        else if (lower.contains("sampling+") || lower.contains("sampling-plus") || lower.contains("sampling plus"))
            warnings.add(name + ": licensed " + licence + " (Sampling+), which allows a sound only as part of a new work "
                         "and not for advertising; check it before a release");
        if (author.isEmpty() && licence.isNotEmpty() && ! lower.contains("zero") && ! lower.contains("cc0"))
            warnings.add(name + ": its licence needs the author credited, and its record names none");
    }
}

} // namespace

OpResult OpDispatcher::readSong(const std::string& path) const
{
    Song song;
    juce::File file;
    if (auto loaded = loadSongFile(path, song, file); ! loaded.ok)
        return loaded;

    const auto resolve = [&](const std::string& relative)
    {
        return juce::File::isAbsolutePath(juce::String(relative))
                   ? juce::File(juce::String(relative))
                   : file.getParentDirectory().getChildFile(juce::String(relative));
    };

    auto* root = new juce::DynamicObject();
    root->setProperty("title", juce::String(song.title));
    root->setProperty("tempo", song.tempo);
    root->setProperty("beatsPerBar", song.beatsPerBar);
    root->setProperty("bars", song.totalBars());
    root->setProperty("seconds", song.seconds());
    root->setProperty("renderSeconds", song.renderSeconds());
    if (song.loudness)
        root->setProperty("loudness", *song.loudness);
    root->setProperty("tailSeconds", song.tailSeconds);
    root->setProperty("fadeSeconds", song.fadeSeconds);
    root->setProperty("roomAmount", song.roomAmount);
    root->setProperty("drive", song.drive);
    root->setProperty("roomDecay", song.roomDecay);
    root->setProperty("roomLowpass", song.roomLowpass);
    root->setProperty("slug", juce::String(song.slug()));

    juce::Array<juce::var> sections;
    for (const auto& s : song.sections)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", juce::String(s.name));
        o->setProperty("label", juce::String(s.label));
        o->setProperty("index", s.index);
        o->setProperty("bars", s.bars);
        o->setProperty("firstBar", s.firstBar);
        o->setProperty("startSeconds", s.firstBar * song.barSeconds());
        o->setProperty("level", s.level);
        sections.add(juce::var(o));
    }
    root->setProperty("sections", sections);

    juce::Array<juce::var> stems, problems;
    for (const auto& s : song.stems)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", juce::String(s.name));
        o->setProperty("kind", s.isReturn ? "return" : "part");
        const auto circuit = resolve(s.circuit);
        if (s.recorded)
            o->setProperty("recorded", true);
        if (! s.plugin.empty())
            o->setProperty("plugin", juce::String(s.plugin));
        if (! s.singer.empty())
            o->setProperty("singer", juce::String(s.singer));
        if (! s.circuit.empty())
            o->setProperty("circuit", circuit.getFullPathName());
        if (! s.circuit.empty() && ! circuit.existsAsFile())
            problems.add(juce::String(s.name) + ": no circuit at " + circuit.getFullPathName());
        if (! s.follows.empty())
            o->setProperty("follows", juce::String(s.follows));
        if (s.silent)
            o->setProperty("silent", true);
        if (! s.soundsLike.empty())
            o->setProperty("soundsLike", juce::String::fromUTF8(s.soundsLike.c_str()));
        if (s.isReturn)
        {
            o->setProperty("source", juce::String(s.source));
            if (! s.midi.empty())
            {
                const auto midi = resolve(s.midi);
                o->setProperty("midi", midi.getFullPathName());
                if (! midi.existsAsFile())
                    problems.add(juce::String(s.name) + ": no MIDI file at " + midi.getFullPathName());
            }
        }
        else if (! s.recorded)
        {
            const auto midi = resolve(s.midi);
            o->setProperty("midi", midi.getFullPathName());
            if (! midi.existsAsFile())
                problems.add(juce::String(s.name) + ": no MIDI file at " + midi.getFullPathName());
        }
        o->setProperty("level", s.level);
        o->setProperty("pan", s.pan);
        o->setProperty("highpass", s.highpass);
        stems.add(juce::var(o));
    }
    root->setProperty("stems", stems);
    if (! song.moves.empty())
    {
        juce::Array<juce::var> moves;
        for (const auto& m : song.moves)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty("part", juce::String(m.stem));
            o->setProperty("knob", juce::String(m.knob));
            o->setProperty("section", juce::String(m.section));
            o->setProperty("toSection", juce::String(m.toSection));
            o->setProperty("from", m.fromValue);
            o->setProperty("to", m.toValue);
            moves.add(juce::var(o));
        }
        root->setProperty("moves", moves);
    }
    root->setProperty("problems", problems);

    juce::Array<juce::var> credits, warnings;
    sampleCredits(file.getParentDirectory(), credits, warnings);
    root->setProperty("samples", credits);
    root->setProperty("warnings", warnings);
    return OpResult::success(juce::JSON::toString(juce::var(root)).toStdString());
}

OpResult OpDispatcher::renderSong(const std::string& path, const std::vector<std::string>& only, int workers,
                                  const std::string& wavDirectory) const
{
    if (ctx.ontology == nullptr || ctx.registry == nullptr)
        return OpResult::failure("no ontology or registry");

    Song song;
    juce::File file;
    if (auto loaded = loadSongFile(path, song, file); ! loaded.ok)
        return loaded;

    for (const auto& name : only)
    {
        const auto* stem = song.findStem(name);
        if (stem == nullptr || stem->isReturn)
            return OpResult::failure("'" + name + "' is not a part of this song");
    }

    SongRenderOptions options;
    options.only = only;
    options.workers = std::clamp(workers, 1, 8);
    const auto result = renderSongStems(*ctx.ontology, *ctx.registry, song,
                                        file.getParentDirectory().getFullPathName().toStdString(),
                                        inSongDirectory(file, wavDirectory, "wavs").toStdString(), options);

    juce::Array<juce::var> stems;
    std::string failures;
    for (const auto& e : result.stems)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", juce::String(e.name));
        o->setProperty("ok", e.ok);
        if (e.ok)
        {
            o->setProperty("path", juce::String(e.path));
            o->setProperty("seconds", e.seconds);
            o->setProperty("peak", e.peak);
            o->setProperty("rms", e.rms);
            o->setProperty("clipped", e.clipped);
        }
        else
        {
            o->setProperty("error", juce::String(e.error));
            failures += "\n  " + e.name + ": " + e.error;
        }
        stems.add(juce::var(o));
    }

    if (! result.ok)
        return OpResult::failure(result.stems.empty() ? std::string("there is nothing to render")
                                                      : "not every stem was rendered:" + failures);

    auto* root = new juce::DynamicObject();
    root->setProperty("stems", stems);
    return OpResult::success(juce::JSON::toString(juce::var(root)).toStdString());
}

OpResult OpDispatcher::checkSongStems(const std::string& path, const std::string& wavDirectory, bool brief) const
{
    Song song;
    juce::File file;
    if (auto loaded = loadSongFile(path, song, file); ! loaded.ok)
        return loaded;

    const auto result = valis::checkSongStems(song, file.getParentDirectory().getFullPathName().toStdString(),
                                              inSongDirectory(file, wavDirectory, "wavs").toStdString());
    juce::Array<juce::var> stems;
    std::string failures;
    for (const auto& r : result.stems)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", juce::String(r.name));
        o->setProperty("found", r.found);
        if (r.found)
        {
            o->setProperty("notes", r.notes);
            o->setProperty("peak", r.peak);
            o->setProperty("rmsDb", r.rmsDb);
            juce::Array<juce::var> bars;
            for (const auto& b : r.bars)
            {
                auto* bo = new juce::DynamicObject();
                bo->setProperty("bar", b.bar);
                bo->setProperty("section", juce::String(b.section));
                bo->setProperty("notes", b.notes);
                bo->setProperty("rmsDb", b.rmsDb);
                bars.add(juce::var(bo));
            }
            if (! brief)
                o->setProperty("bars", bars);
        }
        juce::Array<juce::var> problems;
        for (const auto& p : r.problems)
        {
            problems.add(juce::String(p));
            failures += "\n  " + r.name + ": " + p;
        }
        o->setProperty("problems", problems);
        stems.add(juce::var(o));
    }

    juce::Array<juce::var> clashes;
    for (const auto& c : result.clashes)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("parts", juce::Array<juce::var>{ juce::String(c.first), juce::String(c.second) });
        o->setProperty("band", juce::String(c.band));
        o->setProperty("bars", c.bars);
        juce::Array<juce::var> sections;
        for (const auto& name : c.sections)
            sections.add(juce::String(name));
        o->setProperty("sections", sections);
        if (c.sharedOnsets >= 0.0)
            o->setProperty("sharedOnsets", std::round(c.sharedOnsets * 1000.0) / 1000.0);
        clashes.add(juce::var(o));
    }

    auto* root = new juce::DynamicObject();
    root->setProperty("ok", result.ok);
    root->setProperty("stems", stems);
    root->setProperty("clashes", clashes);
    const auto json = juce::JSON::toString(juce::var(root), brief).toStdString();
    if (! result.ok)
        return OpResult::failure("the stems have problems:" + failures + "\n" + json);
    return OpResult::success(json);
}

namespace {

/// What the stems were taken for, as build_song tells it: only the names of those that passed, to keep the reply short. Void when no
/// stem says what it should be.
juce::var soundsOf(const SongHearing& hearing)
{
    if (hearing.heard.empty() && hearing.notHeard.empty())
        return {};
    juce::Array<juce::var> yes, doubtful, notHeard;
    for (const auto& h : hearing.heard)
    {
        if (h.verdict == "yes")
        {
            yes.add(juce::String(h.name));
            continue;
        }
        auto* o = new juce::DynamicObject();
        o->setProperty("part", juce::String(h.name));
        o->setProperty("asked", juce::String::fromUTF8(h.asked.c_str()));
        o->setProperty("verdict", juce::String(h.verdict));
        o->setProperty("share", h.share);
        if (h.closest != h.asked)
            o->setProperty("closest", juce::String::fromUTF8(h.closest.c_str()));
        doubtful.add(juce::var(o));
    }
    for (const auto& name : hearing.notHeard)
        notHeard.add(juce::String(name));
    auto* root = new juce::DynamicObject();
    root->setProperty("yes", yes);
    root->setProperty("doubtful", doubtful);
    if (! notHeard.isEmpty())
    {
        root->setProperty("notHeard", notHeard);
        root->setProperty("why", juce::String::fromUTF8(hearing.why.c_str()));
    }
    return juce::var(root);
}

} // namespace

OpResult OpDispatcher::buildSong(const std::string& path, const std::string& save, const std::string& compare, bool all, int workers, double seconds) const
{
    const auto began = juce::Time::getMillisecondCounterHiRes();
    const auto spent = [&] { return (juce::Time::getMillisecondCounterHiRes() - began) / 1000.0; };

    Song song;
    juce::File file;
    if (auto loaded = loadSongFile(path, song, file); ! loaded.ok)
        return loaded;
    juce::Array<juce::var> warnings;
    if (! song.score.empty())
    {
        const auto scored = scoreSong(path);
        if (! scored.ok)
            return scored;
        const auto notes = juce::JSON::parse(juce::String::fromUTF8(scored.value.c_str()));
        if (const auto* list = notes["warnings"].getArray())
            warnings = *list;
    }

    const auto layout = readSong(path);
    if (! layout.ok)
        return layout;
    const auto read = juce::JSON::parse(juce::String::fromUTF8(layout.value.c_str()));
    if (read["problems"].size() > 0)
    {
        std::string missing;
        for (const auto& problem : *read["problems"].getArray())
            missing += "\n  " + problem.toString().toStdString();
        return OpResult::failure("the song names files that are not there:" + missing);
    }

    const auto directory = file.getParentDirectory().getFullPathName().toStdString();
    const auto wavs = inSongDirectory(file, {}, "wavs").toStdString();
    std::vector<std::string> waiting;
    if (all)
    {
        for (const auto& stem : song.stems)
            if (! stem.isReturn)
                waiting.push_back(stem.name);
    }
    else
        waiting = staleParts(song, directory, wavs);

    juce::Array<juce::var> rendered, left;
    const auto together = static_cast<std::size_t>(std::clamp(workers, 1, 8));
    while (! waiting.empty() && spent() < seconds)
    {
        const auto count = static_cast<std::ptrdiff_t>(std::min(together, waiting.size()));
        const std::vector<std::string> now(waiting.begin(), waiting.begin() + count);
        waiting.erase(waiting.begin(), waiting.begin() + count);
        // A recorded part that nothing returns has nothing to render.
        if (std::none_of(song.stems.begin(), song.stems.end(), [&](const SongStem& s)
                         { return ! s.recorded && std::find(now.begin(), now.end(), s.isReturn ? s.source : s.name) != now.end(); }))
            continue;
        if (auto result = renderSong(path, now, workers, wavs); ! result.ok)
            return result;
        if (! recordStems(song, directory, wavs, now))
            return OpResult::failure("could not write to " + wavs);
        for (const auto& name : now)
            rendered.add(juce::String(name));
    }
    if (! waiting.empty() || spent() >= seconds)
    {
        for (const auto& name : waiting)
            left.add(juce::String(name));
        auto* root = new juce::DynamicObject();
        root->setProperty("unfinished", "This takes longer than one call may. Call build_song again with the same arguments, and it goes on from here.");
        root->setProperty("rendered", rendered);
        root->setProperty("left", left);
        return OpResult::success(juce::JSON::toString(juce::var(root), true).toStdString());
    }

    const auto stems = valis::checkSongStems(song, directory, wavs);
    if (! stems.ok)
    {
        std::string problems;
        for (const auto& stem : stems.stems)
            for (const auto& problem : stem.problems)
                problems += "\n  " + stem.name + ": " + problem;
        return OpResult::failure("the stems are rendered and have problems, so the song was not checked further:" + problems);
    }

    const auto quality = songQuality(path, {}, {}, true, save, compare, true);
    if (! quality.ok)
        return quality;
    auto* root = new juce::DynamicObject();
    root->setProperty("rendered", rendered);
    if (const auto* list = read["warnings"].getArray())
        warnings.addArray(*list);
    for (const auto& unheard : unheardMoves(song, directory))
        warnings.add(juce::String(unheard));
    if (! warnings.isEmpty())
        root->setProperty("warnings", warnings);
    // Before the report, which is long: an agent may keep only the start of a reply.
    if (const auto sounds = soundsOf(hearStems(song, wavs, std::max(15.0, seconds - spent()))); ! sounds.isVoid())
        root->setProperty("sounds", sounds);
    const auto report = juce::JSON::parse(juce::String::fromUTF8(quality.value.c_str()));
    for (const auto& property : report.getDynamicObject()->getProperties())
        root->setProperty(property.name, property.value);
    return OpResult::success(juce::JSON::toString(juce::var(root), true, 2).toStdString());
}

OpResult OpDispatcher::songQuality(const std::string& path, const std::string& wavDirectory, const std::string& mix, bool arc,
                                   const std::string& save, const std::string& compare, bool brief) const
{
    Song song;
    juce::File file;
    if (auto loaded = loadSongFile(path, song, file); ! loaded.ok)
        return loaded;

    SongQualityOptions options;
    options.arc = arc;
    options.brief = brief;
    // Reports are kept beside the song under a name, so that a revision can be compared with what was there before it.
    const auto reportFile = [&](const std::string& name) { return file.getParentDirectory().getChildFile("checks").getChildFile(juce::String(name) + ".json"); };
    for (const auto& name : { save, compare })
        if (! name.empty() && ! juce::String(name).containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_."))
            return OpResult::failure("a report's name is letters, digits, hyphens and dots, as in v1, and not '" + name + "'");
    if (! save.empty())
        options.save = reportFile(save).getFullPathName().toStdString();
    if (! compare.empty())
    {
        const auto earlier = reportFile(compare);
        if (! earlier.existsAsFile())
            return OpResult::failure("there is no report " + compare + " to compare with (" + earlier.getFullPathName().toStdString()
                                     + "); a check run with save " + compare + " writes one");
        options.before = earlier.getFullPathName().toStdString();
    }
    if (! mix.empty())
    {
        const auto finished = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(mix));
        if (! finished.existsAsFile())
            return OpResult::failure("no mix at " + finished.getFullPathName().toStdString());
        options.mixPath = finished.getFullPathName().toStdString();
    }
    const auto result = checkSongQuality(song, file.getParentDirectory().getFullPathName().toStdString(),
                                         inSongDirectory(file, wavDirectory, "wavs").toStdString(), options);
    if (! result.ok)
        return OpResult::failure(result.error);

    auto report = juce::JSON::parse(juce::String::fromUTF8(result.json.c_str()));
    if (report.getDynamicObject() == nullptr)
        return OpResult::failure("the song check gave no result");
    juce::Array<juce::var> missing;
    for (const auto& name : result.missing)
        missing.add(juce::String(name));
    report.getDynamicObject()->setProperty("missing", missing);
    // On one line and without the digits a double adds, since an agent may keep only so many characters of a reply.
    return OpResult::success(juce::JSON::toString(report, true, 2).toStdString());
}

OpResult OpDispatcher::scoreSong(const std::string& path, const std::vector<std::string>& only) const
{
    Song song;
    juce::File file;
    if (auto loaded = loadSongFile(path, song, file); ! loaded.ok)
        return loaded;
    Score score;
    if (auto loaded = loadScoreFile(song, file, score); ! loaded.ok)
        return loaded;

    const auto result = writeScoreMidi(song, score, file.getParentDirectory().getFullPathName().toStdString(), only);
    if (! result.ok)
        return OpResult::failure(result.error);

    juce::Array<juce::var> parts;
    for (const auto& p : result.parts)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("part", juce::String(p.part));
        o->setProperty("path", juce::String(p.path));
        o->setProperty("notes", p.notes);
        parts.add(juce::var(o));
    }
    juce::Array<juce::var> warnings;
    std::map<std::string, std::set<int>> sounds;
    std::map<std::string, KeyRange> ranges;
    for (const auto& stem : song.stems)
        if (! stem.singer.empty())
        {
            if (const auto range = voiceRange())
                ranges[stem.name] = *range;
            for (const auto& written : result.parts)
            {
                if (written.part != stem.name)
                    continue;
                std::vector<VoiceWord> sung;
                std::string error;
                if (! readVoiceWords(written.path, song.tempo, sung, error))
                    return OpResult::failure(error);
                const auto check = checkVoiceWords(sung);
                if (! check.problems.empty())
                {
                    std::string problems;
                    for (const auto& problem : check.problems)
                        problems += "\n  " + problem;
                    return OpResult::failure("the voice cannot sing some words of " + stem.name + " on the syllables val:words gives them:" + problems);
                }
                std::string guessed;
                for (const auto& word : check.guessed)
                    guessed += (guessed.empty() ? "" : ", ") + word;
                if (! guessed.empty())
                    warnings.add(juce::String(stem.name + " sings words that are not in the voice's dictionary, so it guesses how they are said: " + guessed
                                              + ". Where that is wrong, put a hyphen between the words inside it (grave-shift) or spell it as it sounds"));
            }
        }
        else if (! stem.isReturn && ! stem.circuit.empty())
        {
            const auto circuit = file.getParentDirectory().getChildFile(juce::String(stem.circuit)).loadFileAsString().toStdString();
            sounds[stem.name] = soundKeys(circuit);
            if (const auto range = keyRange(circuit))
                ranges[stem.name] = *range;
        }
    for (const auto& weak : weakSpots(song, score, sounds))
        warnings.add(juce::String(weak));
    for (const auto& outside : outOfRange(song, score, ranges))
        warnings.add(juce::String(outside));
    auto* root = new juce::DynamicObject();
    root->setProperty("parts", parts);
    if (! warnings.isEmpty())
        root->setProperty("warnings", warnings);
    return OpResult::success(juce::JSON::toString(juce::var(root)).toStdString());
}

OpResult OpDispatcher::transmissionParts(const std::string& path, const std::vector<std::string>& only,
                                         const std::string& wavDirectory, bool render, int takes) const
{
    Song song;
    juce::File file;
    if (auto loaded = loadSongFile(path, song, file); ! loaded.ok)
        return loaded;

    TransmissionOptions options;
    options.only = only;
    options.render = render;
    options.takes = takes;
    const auto result = renderPluginParts(song, file.getParentDirectory().getFullPathName().toStdString(),
                                          inSongDirectory(file, wavDirectory, "wavs").toStdString(), options);
    if (! result.ok)
        return OpResult::failure(result.error);

    juce::Array<juce::var> parts;
    for (const auto& p : result.parts)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", juce::String(p.name));
        o->setProperty("project", juce::String(p.projectPath));
        o->setProperty("notes", p.notes);
        if (! p.midiPath.empty())
            o->setProperty("midi", juce::String(p.midiPath));
        if (! p.wavPath.empty() && ! p.midiPath.empty())
            o->setProperty("midiEvents", p.midiEvents);
        if (! p.wavPath.empty())
        {
            o->setProperty("wav", juce::String(p.wavPath));
            o->setProperty("peak", p.peak);
        }
        if (! p.key.empty())
            o->setProperty("key", juce::String(p.key));
        if (! p.keyMissing.empty())
            o->setProperty("keyMissing", juce::String(p.keyMissing));
        if (p.take > 0)
        {
            o->setProperty("take", p.take);
            o->setProperty("setting", juce::String(p.setting));
            const auto& m = p.measures;
            o->setProperty("playedNotes", m.notes);
            o->setProperty("notesPerBar", std::round(m.notesPerBar * 100.0) / 100.0);
            if (m.notes > 0)
            {
                o->setProperty("lowest", m.lowest);
                o->setProperty("highest", m.highest);
                o->setProperty("meanVelocity", std::round(m.meanVelocity * 10.0) / 10.0);
            }
            o->setProperty("sharedOnsets", std::round(m.sharedOnsets * 1000.0) / 1000.0);
        }
        parts.add(juce::var(o));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty("parts", parts);
    return OpResult::success(juce::JSON::toString(juce::var(root)).toStdString());
}

OpResult OpDispatcher::reaperProject(const std::string& path, const std::string& wavDirectory,
                                     const std::string& outputPath, bool overwrite, bool midi) const
{
    Song song;
    juce::File file;
    if (auto loaded = loadSongFile(path, song, file); ! loaded.ok)
        return loaded;

    const auto output = outputPath.empty()
        ? file.getParentDirectory().getChildFile(juce::String(song.slug()) + ".rpp").getFullPathName()
        : juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(outputPath)).getFullPathName();
    const auto result = writeReaperProject(song, inSongDirectory(file, wavDirectory, "wavs").toStdString(),
                                           output.toStdString(), overwrite, midi,
                                           file.getParentDirectory().getFullPathName().toStdString());
    if (! result.ok)
        return OpResult::failure(result.error);

    juce::Array<juce::var> tracks, missing;
    for (const auto& t : result.tracks)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", juce::String(t.name));
        o->setProperty("volumeDb", t.volumeDb);
        o->setProperty("pan", t.pan);
        o->setProperty("muted", t.muted);
        o->setProperty("seconds", t.seconds);
        if (! t.midiPath.empty())
            o->setProperty("midi", juce::String(t.midiPath));
        if (! t.circuit.empty())
            o->setProperty("circuit", file.getParentDirectory().getChildFile(juce::String(t.circuit)).getFullPathName());
        if (! t.plugin.empty())
            o->setProperty("plugin", juce::String(t.plugin));
        tracks.add(juce::var(o));
    }
    for (const auto& m : result.missing)
        missing.add(juce::String(m));
    auto* root = new juce::DynamicObject();
    root->setProperty("path", juce::String(result.outputPath));
    root->setProperty("tracks", tracks);
    root->setProperty("missing", missing);
    // In a wav a move is already heard. A circuit that Reaper plays has its knobs where the circuit file sets them.
    juce::Array<juce::var> warnings;
    if (midi)
        for (const auto& t : result.tracks)
            if (! song.movesOf(t.name).empty())
                warnings.add(juce::String(t.name) + ": its val:Move is not in this project, since Reaper plays the circuit itself; automate the knob in Reaper");
    root->setProperty("warnings", warnings);
    return OpResult::success(juce::JSON::toString(juce::var(root)).toStdString());
}

OpResult OpDispatcher::tuneMix(const std::string& path, const SongTuneRequest& request, bool dryRun, const std::string& wavDirectory) const
{
    Song song;
    juce::File file;
    if (auto loaded = loadSongFile(path, song, file); ! loaded.ok)
        return loaded;
    const auto result = tuneSong(song, inSongDirectory(file, wavDirectory, "wavs").toStdString(), request, dryRun);
    if (! result.tuned.error.empty())
        return OpResult::failure(result.tuned.error);
    if (! dryRun)
        return OpResult::success(result.toJson());

    std::string json = tunePlanJson(result.tuned.knobs, request.wish, request.options);
    json.pop_back();
    if (! result.holders.empty())
        json += "," + result.holdersJson();
    return OpResult::success(json + "}");
}

OpResult OpDispatcher::mixSong(const std::string& path, const std::string& version, bool arc,
                               std::optional<double> loudness, bool overwrite, const std::string& wavDirectory,
                               const std::string& outputPath) const
{
    Song song;
    juce::File file;
    if (auto loaded = loadSongFile(path, song, file); ! loaded.ok)
        return loaded;

    juce::String output;
    if (outputPath.empty())
    {
        // a name that cannot climb out of the mixes directory
        juce::String tag = version.empty() ? juce::String("v1") : juce::String(version).retainCharacters(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-");
        if (tag.isEmpty())
            return OpResult::failure("the version must hold letters, digits, '.', '_' or '-'");
        output = file.getParentDirectory().getChildFile("mixes").getChildFile(juce::String(song.slug()) + "-" + tag + ".wav")
                     .getFullPathName();
    }
    else
        output = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(outputPath)).getFullPathName();

    if (! overwrite && juce::File(output).existsAsFile())
        return OpResult::failure(output.toStdString() + " already exists; choose a new version so the old mix is kept, or overwrite it");

    MixOptions options;
    options.arc = arc;
    options.loudness = loudness;
    const auto result = mixSongFiles(song, inSongDirectory(file, wavDirectory, "wavs").toStdString(), output.toStdString(), options);
    if (! result.ok)
        return OpResult::failure(result.error);

    const auto& r = result.report;
    auto* root = new juce::DynamicObject();
    root->setProperty("path", juce::String(result.outputPath));
    root->setProperty("seconds", static_cast<double>(r.mix.frames()) / r.mix.sampleRate);
    auto* loud = new juce::DynamicObject();
    loud->setProperty("integratedLufs", r.loudness.integratedLufs);
    loud->setProperty("rangeLu", r.loudness.rangeLu);
    loud->setProperty("shortTermMaxLufs", r.loudness.shortTermMaxLufs);
    loud->setProperty("momentaryMaxLufs", r.loudness.momentaryMaxLufs);
    loud->setProperty("truePeakDbtp", r.loudness.truePeakDbtp);
    root->setProperty("loudness", juce::var(loud));
    root->setProperty("balance", juce::JSON::parse(juce::String(
        measureBalance(r.mix.left, r.mix.right, r.mix.sampleRate, &r.loudness).toJson())));
    if (r.targetLufs)
    {
        root->setProperty("targetLufs", *r.targetLufs);
        root->setProperty("gainDb", r.loudnessGainDb);
        root->setProperty("limitedByPeak", r.limitedByPeak);
    }
    root->setProperty("arc", arc);

    juce::Array<juce::var> sections, stems, missing;
    for (const auto& [name, level] : r.sections)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", juce::String(name));
        o->setProperty("level", level);
        sections.add(juce::var(o));
    }
    for (const auto& s : r.stems)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", juce::String(s.name));
        o->setProperty("measuredDb", s.measuredDb);
        o->setProperty("gainDb", s.gainDb);
        stems.add(juce::var(o));
    }
    for (const auto& m : result.missing)
        missing.add(juce::String(m));
    root->setProperty("sections", sections);
    root->setProperty("stems", stems);
    root->setProperty("missing", missing);
    return OpResult::success(juce::JSON::toString(juce::var(root)).toStdString());
}

namespace {

/// The API key: the environment first, then .env in the working directory, then in the source root.
std::string freesoundKey()
{
    if (const auto fromEnvironment = juce::SystemStats::getEnvironmentVariable("FREESOUND_API_KEY", {}); fromEnvironment.isNotEmpty())
        return fromEnvironment.toStdString();

    for (const auto& dir : {juce::File::getCurrentWorkingDirectory(), juce::File(VALIS_ROOT_DIR)})
        if (const auto file = dir.getChildFile(".env"); file.existsAsFile())
            if (const auto key = Freesound::keyFromEnv(file.loadFileAsString().toStdString()); ! key.empty())
                return key;
    return {};
}

Freesound makeFreesound()
{
#if VALIS_WITH_FREESOUND
    return Freesound(freesoundKey(), httpsFetch);
#else
    return Freesound({}, [](const std::string&, const std::string&, std::string&, std::string& error)
    {
        error = "this build has no Freesound support (configure with VALIS_WITH_FREESOUND=ON and OpenSSL)";
        return false;
    });
#endif
}

juce::var soundVar(const FreesoundSound& s)
{
    auto* o = new juce::DynamicObject();
    o->setProperty("id", s.id);
    o->setProperty("name", juce::String(s.name));
    o->setProperty("author", juce::String(s.username));
    o->setProperty("license", juce::String(s.license));
    o->setProperty("seconds", s.seconds);
    o->setProperty("tags", juce::String(s.tags));
    o->setProperty("page", juce::String(s.pageUrl));
    return juce::var(o);
}

} // namespace

OpResult OpDispatcher::freesoundSearch(const std::string& text, const std::string& license, double minSeconds,
                                       double maxSeconds, int pageSize, const std::string& sort) const
{
    FreesoundQuery query;
    query.text = text;
    if (! license.empty()) query.license = license;
    query.minSeconds = minSeconds;
    query.maxSeconds = maxSeconds;
    query.pageSize = pageSize;
    if (! sort.empty()) query.sort = sort;

    std::vector<FreesoundSound> sounds;
    std::string error;
    if (! makeFreesound().search(query, sounds, error))
        return OpResult::failure(error);

    juce::Array<juce::var> list;
    for (const auto& s : sounds)
        list.add(soundVar(s));
    auto* o = new juce::DynamicObject();
    o->setProperty("count", static_cast<int>(sounds.size()));
    o->setProperty("sounds", list);
    return OpResult::success(juce::JSON::toString(juce::var(o)).toStdString());
}

OpResult OpDispatcher::freesoundDownload(int id, const std::string& directory, const std::string& name) const
{
    std::string path, error;
    FreesoundSound sound;
    if (! makeFreesound().download(id, directory.empty() ? "audio/freesound" : directory, name, path, sound, error))
        return OpResult::failure(error);

    auto var = soundVar(sound);
    var.getDynamicObject()->setProperty("path", juce::String(path));
    return OpResult::success(juce::JSON::toString(var).toStdString());
}

/// A sound file mixed to mono, up to `maxSeconds` of it, at the file's own sample rate (held to 8 kHz to 192 kHz).
bool readMonoFile(const std::string& path, double maxSeconds, double& rate, std::vector<float>& mono, std::string& error,
                  double* fileSeconds = nullptr)
{
    const juce::File file(juce::File::isAbsolutePath(juce::String(path))
                              ? juce::File(juce::String(path))
                              : juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(path)));
    if (! file.existsAsFile())
    {
        error = "no such file: " + file.getFullPathName().toStdString();
        return false;
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr)
    {
        error = "not an audio file this build can read: " + file.getFullPathName().toStdString();
        return false;
    }

    rate = std::clamp(reader->sampleRate, 8000.0, 192000.0);
    if (fileSeconds != nullptr)
        *fileSeconds = static_cast<double>(reader->lengthInSamples) / std::max(1.0, reader->sampleRate);
    const auto frames = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples,
                                                               static_cast<juce::int64>(maxSeconds * rate)));
    if (frames <= 0)
    {
        error = "the file holds no audio";
        return false;
    }

    juce::AudioBuffer<float> recorded(static_cast<int>(std::min<unsigned>(reader->numChannels, 2u)), frames);
    reader->read(&recorded, 0, frames, 0, true, recorded.getNumChannels() > 1);
    mono.assign(static_cast<std::size_t>(frames), 0.0f);
    for (int i = 0; i < frames; ++i)
    {
        float sum = 0.0f;
        for (int c = 0; c < recorded.getNumChannels(); ++c)
            sum += recorded.getSample(c, i);
        mono[static_cast<std::size_t>(i)] = sum / static_cast<float>(recorded.getNumChannels());
    }
    return true;
}

CircuitSnapshot OpDispatcher::snapshot() const
{
    CircuitSnapshot snap;
    snap.loaded = ctx.readModel && ctx.readModel() != nullptr && ctx.readTurtle;
    if (snap.loaded)
    {
        snap.turtle = ctx.readTurtle();
        snap.circuitFile = circuitFile();
        snap.params = listParams();
    }
    return snap;
}

OpResult OpDispatcher::fitParams(const std::string& targetPath, int note, double velocity, double seconds,
                                 int evaluations, const std::vector<int>& slots, double holdSeconds) const
{
    return fitParams(snapshot(), targetPath, note, velocity, seconds, evaluations, slots, holdSeconds);
}

OpResult OpDispatcher::fitParams(const CircuitSnapshot& snap, const std::string& targetPath, int note, double velocity,
                                 double seconds, int evaluations, const std::vector<int>& slots,
                                 double holdSeconds) const
{
    if (targetPath.empty())
        return OpResult::failure("fit needs the path of the recording to match");
    if (note < 0 || note > 127)
        return OpResult::failure("fit needs a MIDI note to play, 0 to 127");

    seconds     = std::clamp(seconds, 0.25, 10.0);
    evaluations = std::clamp(evaluations, 2, 400);

    // The recording, mixed to mono, as much of it as will be rendered.
    double rate = 0.0;
    std::vector<float> target;
    std::string readError;
    double fileSeconds = 0.0;
    if (! readMonoFile(targetPath, seconds, rate, target, readError, &fileSeconds))
        return OpResult::failure(readError);
    const auto total = static_cast<int>(target.size());
    if (total < 2048)
        return OpResult::failure("the recording is too short to match (under 2048 samples)");
    const juce::File file(juce::File::isAbsolutePath(juce::String(targetPath))
                              ? juce::File(juce::String(targetPath))
                              : juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(targetPath)));

    const auto& all = snap.params;
    if (all.empty())
        return OpResult::failure("the circuit has no val:Param to search; bind the settings that matter first");

    // Which parameters move. The search is over the unit interval for each, evenly in the logarithm where the
    // range spans decades, as a person sweeps a frequency; a bound of plus or minus a million means \"unbounded\" and is
    // held to a thousand.
    struct Axis { ParamInfo param; double lo = 0.0, hi = 1.0; bool logScale = false; };
    std::vector<Axis> axes;
    for (const auto& p : all)
    {
        if (! slots.empty() && std::find(slots.begin(), slots.end(), p.slot) == slots.end())
            continue;
        Axis a{p, p.minimum <= -1.0e5 ? -1000.0 : p.minimum, p.maximum >= 1.0e5 ? 1000.0 : p.maximum, false};
        if (! (a.hi > a.lo))
            continue;
        a.logScale = a.lo > 0.0 && a.hi / a.lo >= 50.0;
        axes.push_back(a);
    }
    if (axes.empty())
        return OpResult::failure("none of the requested slots is a parameter with a range to search");

    const auto toValue = [](const Axis& a, double u)
    {
        return a.logScale ? a.lo * std::pow(a.hi / a.lo, u) : a.lo + (a.hi - a.lo) * u;
    };
    const auto toUnit = [](const Axis& a, double v)
    {
        v = std::clamp(v, a.lo, a.hi);
        return a.logScale ? std::log(v / a.lo) / std::log(a.hi / a.lo) : (v - a.lo) / (a.hi - a.lo);
    };

    constexpr int kBlock = 512;
    const std::vector<float> silence(kBlock, 0.0f);
    // When the recording's note was released. Named by the caller; else at 80% of a whole recording, as render does;
    // else not at all inside the window, because only the start of a longer recording is being matched and its
    // release came after that.
    const bool partOfLonger = fileSeconds > static_cast<double>(total) / rate + 0.05;
    const int noteOffAt = holdSeconds >= 0.0 ? static_cast<int>(holdSeconds * rate)
                        : partOfLonger       ? total + 2 * kBlock
                                             : static_cast<int>(static_cast<double>(total) * 0.8);

    // One render of the circuit with every searched parameter at the given unit position.
    const auto distanceAt = [&](const std::vector<double>& unit, OpResult& failure) -> double
    {
        FreshRig rig;
        if (auto built = buildFreshRig(ctx, snap.turtle, snap.circuitFile, rate, kBlock, rig); ! built.ok)
        {
            failure = built;
            return -1.0;
        }

        for (std::size_t i = 0; i < axes.size(); ++i)
        {
            const auto value = static_cast<float>(toValue(axes[i], unit[i]));
            rig.engine.setControl(axes[i].param.targetNode, axes[i].param.property, value);
            for (const auto& binding : rig.model.params())
                if (binding.slot == axes[i].param.slot)
                    for (const auto& [node, port] : binding.alsoTargets)
                        rig.engine.setControl(node, port, value);
        }

        std::vector<float> left(static_cast<std::size_t>(total), 0.0f), right(static_cast<std::size_t>(total), 0.0f);
        for (int at = 0; at < total; at += kBlock)
        {
            const int n = std::min(kBlock, total - at);
            if (at == 0)
                rig.engine.queueNoteOn(note, static_cast<float>(std::clamp(velocity, 0.0, 1.0)), 0);
            if (noteOffAt >= at && noteOffAt < at + n)
                rig.engine.queueNoteOff(note, noteOffAt - at);
            rig.engine.process(silence.data(), left.data() + at, right.data() + at, n);
        }

        std::vector<float> mono(static_cast<std::size_t>(total));
        for (std::size_t i = 0; i < mono.size(); ++i)
        {
            mono[i] = 0.5f * (left[i] + right[i]);
            if (! std::isfinite(mono[i]))
                return 1.0e6;   // a diverged render is as far from the target as it gets
        }
        return spectralDistance(target, mono, rate).meanDb;
    };

    std::vector<double> startPoint;
    for (const auto& a : axes)
        startPoint.push_back(toUnit(a, a.param.value));

    OpResult failure;
    const auto search = evolve([&](const UnitPoint& unit) { return distanceAt(unit, failure); }, startPoint, evaluations);
    if (! search.ok)
        return failure;
    const double startDistance = search.startCost, best = search.cost;
    const auto& parent = search.point;

    std::string found = "[";
    for (std::size_t i = 0; i < axes.size(); ++i)
        found += std::string(i ? "," : "") + "{\"slot\":" + std::to_string(axes[i].param.slot)
               + ",\"name\":" + jsonString(axes[i].param.name)
               + ",\"node\":" + jsonString(axes[i].param.targetNode)
               + ",\"property\":" + jsonString(axes[i].param.property)
               + ",\"start\":" + number(axes[i].param.value)
               + ",\"best\":" + number(toValue(axes[i], parent[i])) + "}";
    found += "]";

    // A match that is still far off may be a poor search, or a circuit that cannot make this sound with these knobs.
    std::string notes;
    if (best > 1.0)
        notes = ",\"notes\":[" + jsonString("The best match is still " + number(best) + " dB from the recording. The search may be stuck "
                                             "(try more evaluations or fewer slots), the note may have been held for a different time "
                                             "(try hold), or these parameters may not be able to make this sound.") + "]";

    return OpResult::success("{\"target\":" + jsonString(file.getFullPathName().toStdString())
                             + ",\"note\":" + std::to_string(note)
                             + ",\"seconds\":" + number(static_cast<double>(total) / rate)
                             + ",\"evaluations\":" + std::to_string(search.evaluations)
                             + ",\"startDistanceDb\":" + number(startDistance)
                             + ",\"bestDistanceDb\":" + number(best)
                             + ",\"startsClimbed\":" + std::to_string(search.startsClimbed)
                             + ",\"releaseAtSeconds\":" + (noteOffAt >= total ? std::string("null") : number(static_cast<double>(noteOffAt) / rate))
                             + ",\"params\":" + found + notes + "}");
}

OpResult OpDispatcher::fitModes(const std::string& path, int modes, double seconds) const
{
    if (path.empty())
        return OpResult::failure("fit_modes needs the path of a recording of a struck sound");

    modes   = std::clamp(modes, 1, 64);
    seconds = std::clamp(seconds, 0.25, 10.0);

    double rate = 0.0;
    std::vector<float> mono;
    std::string error;
    if (! readMonoFile(path, seconds, rate, mono, error))
        return OpResult::failure(error);

    const auto fitted = valis::fitModes(mono, rate, modes);
    if (fitted.empty())
        return OpResult::failure("no modes found: the recording is silent, shorter than 4096 samples, or has no "
                                 "tonal peaks. It should be a struck sound, a bell or a drum, not a held note or noise.");

    // How near the fitted bank, struck by an impulse, is to the recording from its onset.
    float loudest = 0.0f;
    for (const float x : mono)
        loudest = std::max(loudest, std::abs(x));
    std::size_t onset = 0;
    while (onset < mono.size() && std::abs(mono[onset]) < loudest * 0.1f)
        ++onset;
    const std::vector<float> heard(mono.begin() + static_cast<std::ptrdiff_t>(onset), mono.end());
    const auto distance = spectralDistance(heard, renderModes(fitted, rate, heard.size()), rate).meanDb;

    const auto text = modesToString(fitted);
    return OpResult::success("{\"file\":" + jsonString(path)
                             + ",\"sampleRate\":" + number(rate)
                             + ",\"count\":" + std::to_string(fitted.size())
                             + ",\"modes\":" + jsonString(text)
                             + ",\"distanceDb\":" + number(distance)
                             + ",\"turtle\":" + jsonString(":bank a val:FreeModalBank ; val:modes \"" + text + "\" .")
                             + "}");
}

OpResult OpDispatcher::traceRecording(const std::string& path, const std::string& output, const TraceOptions& options, bool append) const
{
    if (path.empty() || output.empty())
        return OpResult::failure("trace_sound needs the path of a recording and an output file, such as calls.partials");
    if (options.firstKey < 0 || options.firstKey > 127 || options.maxCalls < 1 || options.lowHz < 20.0 || options.highHz <= options.lowHz
        || (options.endSeconds > 0.0 && options.endSeconds <= options.startSeconds))
        return OpResult::failure("first_key lies in 0 to 127, calls is at least 1, low is at least 20 and below high, and end is after start");

    // The calls already there, which also says whether the file is a trace.
    const juce::File target(juce::File::isAbsolutePath(juce::String(output)) ? juce::File(juce::String(output))
                                                                             : juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(output)));
    std::vector<TraceCall> calls;
    std::string error;
    if (target.exists() && ! (target.existsAsFile() && parseTraces(target.loadFileAsString().toStdString(), calls, error)))
        return OpResult::failure(target.getFullPathName().toStdString() + " exists and is not a trace, so it was left alone");
    if (! append)
        calls.clear();
    TraceOptions asked = options;
    for (const auto& call : calls)
        asked.firstKey = std::max(asked.firstKey, call.key + 1);

    double rate = 0.0;
    std::vector<float> mono;
    if (! readMonoFile(path, 120.0, rate, mono, error))
        return OpResult::failure(error);
    const auto traced = traceSound(mono, rate, asked);
    if (traced.empty())
        return OpResult::failure("nothing stands out from the background between " + number(options.lowHz) + " and " + number(options.highHz)
                                 + " Hz. Lower threshold, or widen low and high, or choose a cleaner recording.");
    if (asked.firstKey + static_cast<int>(traced.size()) > 128)
        return OpResult::failure("the keys run out: " + std::to_string(traced.size()) + " calls from key " + std::to_string(asked.firstKey));

    std::string rows;
    const auto stem = juce::File::createFileWithoutCheckingPath(juce::String(path)).getFileNameWithoutExtension().replaceCharacter(' ', '-').toStdString();
    for (const auto& t : traced)
    {
        calls.push_back(t.call);
        calls.back().name = stem + "@" + number(std::round(t.startSeconds * 100.0) / 100.0);
        rows += std::string(rows.empty() ? "" : ",") + "{\"key\":" + std::to_string(t.call.key) + ",\"startSeconds\":" + number(t.startSeconds)
              + ",\"seconds\":" + number(t.call.seconds) + ",\"partials\":" + std::to_string(t.call.partials.size())
              + ",\"toneHz\":[" + number(std::round(t.lowestHz)) + "," + number(std::round(t.highestHz)) + "]"
              + ",\"aboveBackgroundDb\":" + number(t.aboveBackgroundDb) + ",\"noiseShare\":" + number(t.noiseShare)
              + ",\"agreement\":" + number(std::round(t.agreement * 1000.0) / 1000.0) + "}";
    }
    target.getParentDirectory().createDirectory();
    if (! target.replaceWithText("# Traced by trace_sound. val:Partials plays it; include/valis/SoundTrace.h in Valis says how to read it.\n" + juce::String(tracesToString(calls)), false, false, "\n"))
        return OpResult::failure("cannot write " + target.getFullPathName().toStdString());
    return OpResult::success("{\"file\":" + jsonString(target.getFullPathName().toStdString()) + ",\"calls\":[" + rows + "],\"callsInFile\":" + std::to_string(calls.size())
                             + ",\"turtle\":" + jsonString(":calls a val:Partials ; val:file \"" + target.getFileName().toStdString() + "\" .") + "}");
}

OpResult OpDispatcher::testEffect(const CircuitSnapshot& snap, double seconds, bool knobs) const
{
    if (! snap.loaded)
        return OpResult::failure("no circuit is loaded");
    if (! (seconds >= 1.0 && seconds <= 20.0))
        return OpResult::failure("seconds lies in 1 to 20");
    if (knobs && snap.params.size() > kMostKnobs)
        return OpResult::failure("the circuit has " + std::to_string(snap.params.size()) + " parameters and " + std::to_string(kMostKnobs) + " is the most that can be tried in one call");

    constexpr double kRate = 48000.0;
    OpResult built = OpResult::success();
    // `mark` tells one setting from another without keeping the sound: a knob that leaves it alone does nothing at all.
    const auto measure = [&](const ParamInfo* knob, double value, std::uint64_t& mark)
    {
        mark = 1469598103934665603ull;
        return valis::testEffect([&](const std::vector<float>& input)
        {
            StereoAudio audio;
            FreshRig rig;
            if (auto made = buildFreshRig(ctx, snap.turtle, snap.circuitFile, kRate, 512, rig); ! made.ok)
            {
                built = std::move(made);
                audio.left.assign(input.size(), 0.0f);
                audio.right = audio.left;
                return audio;
            }
            if (knob != nullptr)
            {
                rig.engine.setControl(knob->targetNode, knob->property, static_cast<float>(value));
                for (const auto& binding : rig.model.params())
                    if (binding.slot == knob->slot)
                        for (const auto& [node, port] : binding.alsoTargets)
                            rig.engine.setControl(node, port, static_cast<float>(value));
            }
            BlockRun run;
            run.sampleRate = kRate;
            renderBlocks(rig.engine, input, {}, run, audio);
            for (const auto* side : {&audio.left, &audio.right})
                for (const float v : *side)
                    mark = (mark ^ static_cast<std::uint64_t>(static_cast<std::int64_t>(std::isfinite(v) ? std::clamp(v, -8.0f, 8.0f) * 1.0e6f : 9.0e6f))) * 1099511628211ull;
            return audio;
        }, seconds);
    };

    std::uint64_t asIs = 0;
    const auto report = measure(nullptr, 0.0, asIs);
    if (! built.ok)
        return built;
    std::string json = report.toJson();
    if (! knobs)
        return OpResult::success(std::move(json));

    json.pop_back();
    json += ",\"knobs\":[";
    std::string idle;
    for (std::size_t i = 0; i < snap.params.size(); ++i)
    {
        const auto& knob = snap.params[i];
        json += std::string(i > 0 ? "," : "") + "{\"slot\":" + std::to_string(knob.slot) + ",\"name\":" + jsonString(knob.name) + ",\"now\":" + number(knob.value);
        bool acts = false;
        for (const bool low : {true, false})
        {
            const double value = low ? knob.minimum : knob.maximum;
            std::uint64_t mark = 0;
            const auto there = measure(&knob, value, mark);
            if (! built.ok)
                return built;
            acts = acts || mark != asIs;
            json += std::string(",\"") + (low ? "atMinimum" : "atMaximum") + "\":{\"value\":" + number(value);
            for (const auto& [name, figure] : changedFigures(report, there))
                json += "," + jsonString(name) + ":" + number(std::round(figure * 100.0) / 100.0);
            if (there.nonFinite > 0) json += ",\"fault\":\"not a number\"";
            else if (there.silent) json += ",\"fault\":\"silent\"";
            json += "}";
        }
        json += "}";
        if (! acts)
            idle += (idle.empty() ? "" : ", ") + knob.name;
    }
    json += "]";
    if (! idle.empty())
        json += ",\"knobsThatDoNothing\":" + jsonString(idle);
    return OpResult::success(json + "}");
}

namespace {

/// Bursts of pink noise, two a second, each falling 30 dB: every band is in it, and transients to squash. The same every time.
std::vector<float> noiseBursts(double seconds, double sampleRate)
{
    std::vector<float> x(static_cast<std::size_t>(seconds * sampleRate));
    dsp::Random random(0x51A7u);
    double a = 0.0, b = 0.0, c = 0.0;       // Paul Kellet's three-pole pinking filter
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const double white = random.bipolar();
        a = 0.99765 * a + 0.0990460 * white;
        b = 0.96300 * b + 0.2965164 * white;
        c = 0.57000 * c + 1.0526913 * white;
        const double t = std::fmod(static_cast<double>(i) / sampleRate, 0.5);
        x[i] = static_cast<float>(0.08 * (a + b + c + 0.1848 * white) * std::pow(10.0, -3.0 * t));
    }
    return x;
}

} // namespace

OpResult OpDispatcher::tuneCircuit(const CircuitSnapshot& snap, const CircuitTuneRequest& request) const
{
    if (! snap.loaded)
        return OpResult::failure("no circuit is loaded");
    if (request.note > 127)
        return OpResult::failure("a MIDI note lies in 0 to 127");
    if (! (request.seconds >= 1.0 && request.seconds <= 20.0))
        return OpResult::failure("seconds lies in 1 to 20");

    std::vector<TuneKnob> knobs;
    std::vector<ParamInfo> params;
    for (const auto& text : request.knobs)
    {
        TuneKnobText wanted;
        std::string error;
        if (! readTuneKnobText(text, wanted, error))
            return OpResult::failure(error);
        const auto is = [&](const ParamInfo& p)
        {
            return p.symbol == wanted.name || juce::String(p.name).equalsIgnoreCase(juce::String(wanted.name)) || std::to_string(p.slot) == wanted.name;
        };
        const auto at = std::find_if(snap.params.begin(), snap.params.end(), is);
        if (at == snap.params.end())
        {
            std::string names;
            for (const auto& p : snap.params)
                names += (names.empty() ? "" : ", ") + (p.symbol.empty() ? std::to_string(p.slot) : p.symbol);
            return OpResult::failure("the circuit has no knob " + wanted.name + "; it has " + (names.empty() ? "none (bind one with val:Param)" : names));
        }
        if (std::any_of(params.begin(), params.end(), [&](const ParamInfo& p) { return p.slot == at->slot; }))
            return OpResult::failure(wanted.name + " is named twice");
        // A bound of plus or minus a million means "unbounded", and that alone is held to a thousand, as in fitParams: a cutoff goes to 18000.
        const double lowest = at->minimum <= -1.0e5 ? -1000.0 : at->minimum, highest = at->maximum >= 1.0e5 ? 1000.0 : at->maximum;
        TuneKnob k;
        k.name = at->symbol.empty() ? wanted.name : at->symbol;
        k.start = at->value;
        k.lowest = lowest;
        k.highest = highest;
        k.logarithmic = lowest > 0.0 && highest / lowest >= 50.0;
        if (! limitTuneKnob(wanted, lowest, highest, k, error))
            return OpResult::failure(error);
        knobs.push_back(k);
        params.push_back(*at);
    }
    if (request.dryRun)
        return OpResult::success(tunePlanJson(knobs, request.wish, request.options));

    constexpr double kRate = 48000.0;
    constexpr int kBlock = 512;
    const bool asEffect = request.note < 0 && request.input.empty() && ! request.wish.targets.empty();
    double rate = kRate;
    std::vector<float> input;
    if (! request.input.empty())
    {
        std::string error;
        if (! readMonoFile(request.input, request.seconds, rate, input, error))
            return OpResult::failure(error);
    }
    else if (request.note >= 0)
        input.assign(static_cast<std::size_t>(request.seconds * kRate), 0.0f);
    else
        input = noiseBursts(request.seconds, kRate);

    OpResult built = OpResult::success();
    const auto play = [&](const std::vector<double>& values, const std::vector<float>& in) -> StereoAudio
    {
        StereoAudio audio;
        audio.left.assign(in.size(), 0.0f);
        audio.right = audio.left;
        FreshRig rig;
        if (auto made = buildFreshRig(ctx, snap.turtle, snap.circuitFile, rate, kBlock, rig); ! made.ok)
        {
            built = std::move(made);
            return audio;
        }
        for (std::size_t i = 0; i < params.size(); ++i)
        {
            const auto value = static_cast<float>(values[i]);
            rig.engine.setControl(params[i].targetNode, params[i].property, value);
            for (const auto& binding : rig.model.params())
                if (binding.slot == params[i].slot)
                    for (const auto& [node, port] : binding.alsoTargets)
                        rig.engine.setControl(node, port, value);
        }
        std::vector<TimedNote> score;
        if (request.note >= 0)
        {
            TimedNote on;
            on.sample = 0; on.on = true; on.note = request.note;
            on.velocity = static_cast<float>(std::clamp(request.velocity, 0.0, 1.0));
            TimedNote off = on;
            off.on = false;
            off.sample = static_cast<long long>(0.8 * static_cast<double>(in.size()));      // as render does
            score = { on, off };
        }
        BlockRun run;
        run.sampleRate = rate;
        run.blockSize = kBlock;
        renderBlocks(rig.engine, in, score, run, audio);
        return audio;
    };
    const auto measure = [&](const std::vector<double>& values, std::string& why) -> std::optional<Figures>
    {
        Figures figures;
        if (asEffect)
        {
            const auto report = valis::testEffect([&](const std::vector<float>& in) { return play(values, in); }, request.seconds);
            if (! report.silent && report.nonFinite == 0)
                figures = report.figures();
        }
        else
        {
            const auto audio = play(values, input);
            const auto finite = [](const std::vector<float>& x) { return std::all_of(x.begin(), x.end(), [](float v) { return std::isfinite(v); }); };
            if (finite(audio.left) && finite(audio.right))
                figures = measureBalance(audio.left, audio.right, rate).figures();
        }
        if (! built.ok)
        {
            why = built.diagnostics.empty() ? "the circuit will not play" : built.diagnostics.front().message;
            return std::nullopt;
        }
        return figures;         // none for a setting that is silent or blows up, which is then as far off as can be
    };
    auto result = tune(knobs, request.wish, measure, request.options);
    if (result.outcome == TuneResult::Outcome::failed)
        return OpResult::failure(result.before.empty() && result.tries == 1 && built.ok && request.note < 0
                                     ? result.error + " (an instrument needs a note)" : result.error);
    return OpResult::success(result.toJson());
}

OpResult OpDispatcher::playKeys(const CircuitSnapshot& snap, const std::vector<int>& notes, const std::vector<double>& velocities,
                                double seconds, const std::string& sentence, const std::string& folder) const
{
    constexpr double kRate = 48000.0;
    constexpr double kSilentDb = -90.0;
    constexpr std::size_t kMostWrongNotes = 8;   // named in the remark; the rows have them all

    if (! snap.loaded)
        return OpResult::failure("no circuit is loaded");
    if (notes.empty() || velocities.empty())
        return OpResult::failure("play_keys needs at least one key and one velocity");
    if (notes.size() * velocities.size() > kMostKeyRenders)
        return OpResult::failure("that is " + std::to_string(notes.size() * velocities.size()) + " renders and " + std::to_string(kMostKeyRenders)
                                 + " is the most for one call: give fewer keys or velocities");
    for (const int note : notes)
        if (note < 0 || note > 127)
            return OpResult::failure("a key lies in 0 to 127, and " + std::to_string(note) + " does not");
    for (const double velocity : velocities)
        if (! (velocity > 0.0 && velocity <= 1.0))
            return OpResult::failure("a velocity lies above 0 and up to 1, and " + number(velocity) + " does not");
    if (! (seconds >= 0.25 && seconds <= 20.0))
        return OpResult::failure("seconds lies in 0.25 to 20");
    if (! sentence.empty())
        if (std::string reason; ! shotCanListen(reason))
            return OpResult::failure(reason);

    const auto decibels = [](double x) { return x > 0.0 ? 20.0 * std::log10(x) : -120.0; };
    const auto tenth = [](double x) { return number(std::round(x * 10.0) / 10.0); };

    struct Row { int note; double velocity, lufs, hz; bool silent, steady; StereoAudio audio; };
    std::vector<Row> played;
    std::string rows;
    const auto total = static_cast<std::size_t>(seconds * kRate);

    for (const double velocity : velocities)
        for (const int note : notes)
        {
            FreshRig rig;
            if (auto built = buildFreshRig(ctx, snap.turtle, snap.circuitFile, kRate, 512, rig); ! built.ok)
                return built;

            BlockRun run;
            run.sampleRate = kRate;
            Row row{note, velocity, -120.0, 0.0, false, false, {}};
            renderBlocks(rig.engine, std::vector<float>(total, 0.0f),
                         {{0, true, note, static_cast<float>(velocity)}, {static_cast<long long>(static_cast<double>(total) * 0.8), false, note, 0.0f}},
                         run, row.audio);
            row.audio.sampleRate = kRate;

            const auto report = analyseSignal(row.audio.left, row.audio.right, kRate);
            row.lufs = measureLoudness(row.audio.left, row.audio.right, kRate).integratedLufs;
            row.silent = decibels(report.peak) < kSilentDb;
            row.hz = report.pitch.found && ! row.silent ? report.pitch.hz : 0.0;
            row.steady = report.pitch.voicedFraction > 0.5 && report.pitch.stability > 0.7;

            rows += std::string(rows.empty() ? "" : ",") + "{\"key\":" + std::to_string(note) + ",\"name\":" + jsonString(noteName(note)) + ",\"velocity\":" + number(velocity)
                  + ",\"peakDb\":" + tenth(decibels(report.peak)) + ",\"lufs\":" + tenth(row.lufs)
                  + ",\"pitch\":" + (report.pitch.found ? jsonString(noteName(report.pitch.midiNote)) : std::string("null"))
                  + ",\"pitchHz\":" + (report.pitch.found ? tenth(report.pitch.hz) : std::string("null"))
                  + ",\"centroidHz\":" + number(std::round(report.centroidHz));
            if (report.clipped > 0)
                rows += ",\"clipped\":" + std::to_string(report.clipped);
            if (report.nonFinite > 0)
                rows += ",\"nonFinite\":" + std::to_string(report.nonFinite);

            if (! folder.empty() || ! sentence.empty())
            {
                const auto name = juce::String("key") + juce::String(note) + "-v" + juce::String(number(velocity));
                const juce::TemporaryFile scratch(".wav");
                const auto file = folder.empty() ? scratch.getFile()
                                                 : juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(folder)).getChildFile(name + ".wav");
                std::string error;
                if (! writeWavFile(file.getFullPathName().toStdString(), row.audio, error))
                    return OpResult::failure(error);
                if (! folder.empty())
                    rows += ",\"path\":" + jsonString(file.getFullPathName().toStdString());
                if (! sentence.empty())
                {
                    const auto heard = shotIs(file.getFullPathName().toStdString(), sentence);
                    if (! heard.ok)
                        return OpResult::failure(heard.error);
                    const auto answer = juce::JSON::parse(juce::String::fromUTF8(heard.json.c_str()));
                    rows += ",\"verdict\":" + jsonString(answer["verdict"].toString().toStdString())
                          + ",\"share\":" + number(std::round(static_cast<double>(answer["share"]) * 1000.0) / 1000.0);
                }
            }
            rows += "}";
            played.push_back(std::move(row));
        }

    // What the rows say together. Loudness is compared at the hardest velocity, where the instrument is at its fullest.
    std::vector<std::string> remarks;
    const double hardest = *std::max_element(velocities.begin(), velocities.end());
    const Row* loudest = nullptr;
    const Row* quietest = nullptr;
    std::string silent;
    for (const auto& row : played)
    {
        if (row.silent)
        {
            silent += (silent.empty() ? "" : ", ") + std::to_string(row.note) + " at " + number(row.velocity);
            continue;
        }
        if (row.velocity < hardest)
            continue;
        if (loudest == nullptr || row.lufs > loudest->lufs) loudest = &row;
        if (quietest == nullptr || row.lufs < quietest->lufs) quietest = &row;
    }
    if (! silent.empty())
        remarks.push_back("silent: key " + silent);

    // Keys a semitone apart are the same object a little larger, so a jump between them is a fault of the circuit.
    constexpr double kUnevenLu = 3.0;
    const Row *from = nullptr, *to = nullptr;
    for (const auto& a : played)
        for (const auto& b : played)
            if (a.velocity >= hardest && b.velocity >= hardest && ! a.silent && ! b.silent && b.note == a.note + 1
                && std::abs(b.lufs - a.lufs) > kUnevenLu && (from == nullptr || std::abs(b.lufs - a.lufs) > std::abs(to->lufs - from->lufs)))
                from = &a, to = &b;
    if (from != nullptr)
        remarks.push_back("uneven: keys " + std::to_string(from->note) + " and " + std::to_string(to->note) + " are " + tenth(std::abs(to->lufs - from->lufs))
                          + " LU apart, though neighbours. Usual causes: a reverb with a held note (try val:mix 0 to see, then keep it low or set val:movement to 1), a body of fixed resonances that some keys "
                          "land on (widen or lower them), a burst of noise for a strike (use val:Mallet)");

    // A transposed instrument: most keys are off by one interval, whatever the octave, which an estimator may mistake.
    int off[12] = {}, pitched = 0;
    for (const auto& row : played)
        if (row.hz > 0.0)
        {
            const double semitones = 12.0 * std::log2(row.hz / 440.0) + 69.0 - row.note;
            ++off[((static_cast<int>(std::lround(semitones)) % 12) + 12) % 12];
            ++pitched;
        }
    const int common = static_cast<int>(std::max_element(off, off + 12) - off);
    if (common != 0 && off[common] >= 3 && 2 * off[common] > pitched)
        remarks.push_back("out of tune with the keys: on " + std::to_string(off[common]) + " of " + std::to_string(pitched) + " the pitch heard is "
                          + std::to_string(common) + " semitones above the key's (or " + std::to_string(12 - common)
                          + " below), octaves aside. If a key should sound its own note, multiply the pitch by " + number(std::round(std::pow(2.0, -common / 12.0) * 1.0e4) / 1.0e4)
                          + ", or by twice that");

    // Keys that break the pattern of the rest. Each velocity is its own set: one may tip a string over and another not.
    std::string wrong;
    std::size_t howMany = 0;
    for (const double velocity : velocities)
    {
        std::vector<KeyHeard> heard;
        std::vector<const Row*> of;
        for (const auto& row : played)
            if (std::equal_to<>{}(row.velocity, velocity) && ! row.silent)
            {
                heard.push_back({row.note, row.steady ? row.hz : 0.0, &row.audio.left});
                of.push_back(&row);
            }
        for (const auto& [index, expected] : findWrongNotes(heard, kRate))
            if (++howMany <= kMostWrongNotes)
                wrong += (wrong.empty() ? "" : ", ") + std::string("key ") + std::to_string(of[index]->note) + " at " + number(velocity) + " sounds "
                       + noteName(static_cast<int>(std::lround(69.0 + 12.0 * std::log2(of[index]->hz / 440.0)))) + " and not " + noteName(expected);
    }
    if (howMany > 0)
        remarks.push_back("wrong note: " + wrong + (howMany > kMostWrongNotes ? ", and " + std::to_string(howMany - kMostWrongNotes) + " more" : std::string())
                          + ", going by the other keys. Mend this before any uneven loudness, which may come from it. Usual causes: a string or pipe that settled into another mode "
                          "(for val:Bow try more val:pressure or a slower val:velocity), or a frequency at the end of its range");

    const auto alike = [](const Row& a, const Row& b) { return ! a.silent && a.audio.left == b.audio.left && a.audio.right == b.audio.right; };
    for (std::size_t i = 0; i < played.size(); ++i)
        for (std::size_t j = i + 1; j < played.size(); ++j)
        {
            const auto &a = played[i], &b = played[j];
            if (a.velocity == b.velocity && a.note != b.note && alike(a, b))
                remarks.push_back("keys " + std::to_string(a.note) + " and " + std::to_string(b.note) + " sound exactly the same: the note does not reach the pitch there, or a port has reached the end of its range");
            else if (a.note == b.note && a.velocity != b.velocity && alike(a, b))
                remarks.push_back("key " + std::to_string(a.note) + " sounds exactly the same at velocities " + number(a.velocity) + " and " + number(b.velocity));
        }

    std::string json = "{\"seconds\":" + number(seconds) + ",\"rows\":[" + rows + "]";
    if (loudest != nullptr && loudest != quietest)
        json += ",\"loudness\":{\"velocity\":" + number(hardest) + ",\"spreadLu\":" + tenth(loudest->lufs - quietest->lufs)
              + ",\"loudestKey\":" + std::to_string(loudest->note) + ",\"quietestKey\":" + std::to_string(quietest->note) + "}";
    json += ",\"remarks\":[";
    for (std::size_t i = 0; i < remarks.size() && i < 12; ++i)
        json += (i == 0 ? "" : ",") + jsonString(remarks[i]);
    return OpResult::success(json + "]}");
}

OpResult OpDispatcher::checkStability(int trials, double seconds, int note) const
{
    return checkStability(snapshot(), trials, seconds, note);
}

OpResult OpDispatcher::checkStability(const CircuitSnapshot& snap, int trials, double seconds, int note) const
{
    trials  = std::clamp(trials, 1, 32);
    seconds = std::clamp(seconds, 0.25, 10.0);

    constexpr double kRate = 48000.0;
    constexpr int    kBlock = 512;

    const auto& params = snap.params;
    if (! snap.loaded)
        return OpResult::failure("no circuit is loaded");

    // One input for every trial: noise and a tone, quiet enough that gain is what is being tested.
    const auto total = static_cast<int>(seconds * kRate);
    std::vector<float> input(static_cast<std::size_t>(total));
    {
        dsp::Random noise(0xC0FFEEu);
        for (int i = 0; i < total; ++i)
            input[static_cast<std::size_t>(i)] = 0.15f * noise.bipolar()
                + 0.15f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 220.0 * i / kRate));
    }

    // A setting for each parameter: spread evenly, or evenly in the logarithm where the range spans
    // decades, as a person sweeps a frequency. A range of plus or minus a million means "unbounded"
    // and is held to a thousand.
    const auto draw = [](dsp::Random& random, const ParamInfo& p)
    {
        const double lo = std::max(p.minimum, -1000.0), hi = std::min(p.maximum, 1000.0);
        if (! (hi > lo))
            return lo;
        const double t = static_cast<double>(random.next());
        if (lo > 0.0 && hi / lo >= 50.0)
            return lo * std::pow(hi / lo, t);
        return lo + (hi - lo) * t;
    };

    struct Trial
    {
        int seed = 0;
        std::string verdict;
        double peak = 0.0, rms = 0.0;
        long nonFinite = 0;
        std::vector<double> before, after;
    };
    std::vector<Trial> results;

    int blewUp = 0, nonFiniteRuns = 0, clipping = 0, silent = 0;

    for (int t = 0; t < trials; ++t)
    {
        Trial trial;
        trial.seed = t;   // 0 is the declared settings

        FreshRig rig;
        if (auto built = buildFreshRig(ctx, snap.turtle, snap.circuitFile, kRate, kBlock, rig); ! built.ok)
            return built;

        dsp::Random random(static_cast<std::uint32_t>(t) * 2654435761u + 0x9E3779B9u);
        if (t > 0)
        {
            for (const auto& p : params) trial.before.push_back(draw(random, p));
            for (const auto& p : params) trial.after.push_back(draw(random, p));
        }

        const auto apply = [&](const std::vector<double>& values)
        {
            for (std::size_t i = 0; i < params.size() && i < values.size(); ++i)
            {
                rig.engine.setControl(params[i].targetNode, params[i].property, static_cast<float>(values[i]));

                for (const auto& binding : rig.model.params())
                    if (binding.slot == params[i].slot)
                        for (const auto& [node, port] : binding.alsoTargets)
                            rig.engine.setControl(node, port, static_cast<float>(values[i]));
            }
        };
        apply(trial.before);

        std::vector<float> left(static_cast<std::size_t>(kBlock)), right(static_cast<std::size_t>(kBlock));
        const int jumpAt = total / 2;
        const int noteOffAt = static_cast<int>(static_cast<double>(total) * 0.8);
        double sumSquares = 0.0;
        long counted = 0;

        for (int at = 0; at < total; at += kBlock)
        {
            const int n = std::min(kBlock, total - at);

            if (note >= 0 && note <= 127)
            {
                if (at == 0)
                    rig.engine.queueNoteOn(note, 0.9f, 0);
                if (noteOffAt >= at && noteOffAt < at + n)
                    rig.engine.queueNoteOff(note, noteOffAt - at);
            }

            // Every parameter at once, as a preset change or a scene would.
            if (t > 0 && jumpAt >= at && jumpAt < at + n)
                apply(trial.after);

            rig.engine.process(input.data() + at, left.data(), right.data(), n);

            for (int i = 0; i < n; ++i)
                for (const float s : {left[static_cast<std::size_t>(i)], right[static_cast<std::size_t>(i)]})
                {
                    if (! std::isfinite(s)) { ++trial.nonFinite; continue; }
                    trial.peak = std::max(trial.peak, static_cast<double>(std::abs(s)));
                    sumSquares += static_cast<double>(s) * s;
                    ++counted;
                }
        }
        trial.rms = counted > 0 ? std::sqrt(sumSquares / static_cast<double>(counted)) : 0.0;

        if (trial.nonFinite > 0)      { trial.verdict = "non-finite"; ++nonFiniteRuns; }
        else if (trial.peak > 100.0)  { trial.verdict = "blows-up";   ++blewUp; }
        else if (trial.peak > 1.0)    { trial.verdict = "clips";      ++clipping; }
        else if (trial.peak < 1.0e-6) { trial.verdict = "silent";     ++silent; }
        else                          { trial.verdict = "ok"; }

        results.push_back(std::move(trial));
    }

    const auto db = [](double v) { return 20.0 * std::log10(std::max(v, 1.0e-6)); };

    std::string json = "{\"trials\":" + std::to_string(trials) + ",\"seconds\":" + number(seconds)
                     + ",\"parameters\":" + std::to_string(params.size())
                     + ",\"blowUps\":" + std::to_string(blewUp) + ",\"nonFinite\":" + std::to_string(nonFiniteRuns)
                     + ",\"clipping\":" + std::to_string(clipping) + ",\"silent\":" + std::to_string(silent)
                     + ",\"results\":[";

    for (std::size_t i = 0; i < results.size(); ++i)
    {
        const auto& r = results[i];
        json += std::string(i ? "," : "") + "{\"seed\":" + std::to_string(r.seed) + ",\"verdict\":" + jsonString(r.verdict)
              + ",\"peakDb\":" + number(db(r.peak)) + ",\"rmsDb\":" + number(db(r.rms));
        if (r.nonFinite > 0)
            json += ",\"nonFiniteSamples\":" + std::to_string(r.nonFinite);

        // The settings, for a run that is not fine, so that it can be set up again.
        if (r.verdict != "ok" && ! r.before.empty())
        {
            json += ",\"settings\":[";
            for (std::size_t p = 0; p < params.size(); ++p)
                json += std::string(p ? "," : "") + "{\"slot\":" + std::to_string(params[p].slot)
                      + ",\"name\":" + jsonString(params[p].name)
                      + ",\"start\":" + number(r.before[p]) + ",\"afterJump\":" + number(r.after[p]) + "}";
            json += "]";
        }
        json += "}";
    }
    json += "],\"notes\":[";

    std::vector<std::string> notes;
    const auto count = [&](int n) { return std::to_string(n) + " of " + std::to_string(trials); };
    if (params.empty())
        notes.push_back("No parameters are bound, so only the declared settings were tried. Bind the controls a player would reach "
                        "with val:Param to test them.");
    if (nonFiniteRuns > 0)
        notes.push_back(count(nonFiniteRuns) + " runs produced values that are not numbers (NaN or infinity): something becomes "
                        "unstable at some setting. The settings are listed for each.");
    if (blewUp > 0)
        notes.push_back(count(blewUp) + " runs peaked above +40 dBFS: a combination of settings multiplies gain without limit. "
                        "Put a val:Limiter before the output, or narrow the parameter ranges.");
    if (clipping > 0)
        notes.push_back(count(clipping) + " runs clipped (peak above 0 dBFS) but stayed bounded.");
    if (silent > 0)
        notes.push_back(count(silent) + " runs were silent: some setting closes the sound off entirely.");
    if (nonFiniteRuns == 0 && blewUp == 0)
        notes.push_back("Every run stayed finite and below +40 dBFS, with every parameter changing at once partway through.");
    for (std::size_t i = 0; i < notes.size(); ++i)
        json += (i ? "," : "") + jsonString(notes[i]);

    return OpResult::success(json + "]}");
}

OpResult OpDispatcher::saveFile(const std::string& path) const
{
    if (! ctx.readTurtle)
        return OpResult::failure("no circuit is loaded");
    if (path.empty())
        return OpResult::failure("save needs a path");

    juce::File file(juce::File::isAbsolutePath(juce::String(path))
                        ? juce::File(juce::String(path))
                        : juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(path)));

    if (! file.getParentDirectory().isDirectory())
        return OpResult::failure("no directory " +
                                 file.getParentDirectory().getFullPathName().toStdString());

    // Line endings explicitly: replaceWithText defaults to CRLF, which would
    // rewrite every line of a document the user wrote.
    if (! file.replaceWithText(juce::String(ctx.readTurtle()), false, false, "\n"))
        return OpResult::failure("cannot write " + file.getFullPathName().toStdString());

    return OpResult::success(file.getFullPathName().toStdString());
}

}  // namespace valis
