// include/valis/CircuitModel.h
//
// The in-memory picture of a circuit, resolved against the ontology. Built on
// the message thread from Turtle; the engine never sees this type.

#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace valis {

class Ontology;
struct ElementType;
namespace rdf { class TurtleStore; }

/// A diagnostic that points at the thing that is wrong, so the editor can say
/// which node the user needs to look at.
struct Diagnostic
{
    std::string message;
    std::string subject;   ///< IRI of the offending element or arc, may be empty

    /// Source position, when the problem came from the parser rather than from
    /// validation. Zero means "no position", not line zero.
    unsigned line = 0;
    unsigned col  = 0;

    std::string toString() const;
};

struct ElementInstance
{
    std::string id;                       ///< the instance IRI
    std::string typeIri;
    const ElementType* type = nullptr;
    std::string label;

    /// Control-input values set in the Turtle, keyed by port symbol. Ports the
    /// circuit does not mention keep the ontology's lv2:default.
    std::unordered_map<std::string, double> properties;

    /// val: properties that are not control ports - val:antialiasing and the
    /// like. Passed to the element through DspElement::setOption.
    std::unordered_map<std::string, std::string> options;

    /// When this element came out of a val:Subcircuit instance rather than
    /// being declared by the circuit directly: the instance IRI it belongs to,
    /// and the subcircuit class that instance is of. The Circuit view groups by
    /// `instance` so a subcircuit can be drawn closed; nothing below the model
    /// reads either field.
    std::string instance;
    std::string instanceType;

    /// Which voice of a polyphonic subcircuit this element belongs to, or -1
    /// for an element that is not in a voice pool. The engine gives each voice
    /// its own note, so two copies of one element sound different notes.
    int voice = -1;

    double valueOf(const std::string& portSymbol) const;
};

struct Arc
{
    std::string id;
    std::string fromNode, fromPort;
    std::string toNode,   toPort;
    double depth   = 1.0;   ///< val:depth, meaningful on control arcs only
    bool   control = false; ///< resolved from the port rates, not declared
};

/// A value written on an element inside a subcircuit that never plays, because the subcircuit's port for it has a
/// default of its own. Not an error: the port is meant to win. But an edit to the value does nothing.
struct ReplacedValue
{
    std::string definition, element, port;   ///< the subcircuit class, the element's IRI in this copy, the element's port
    std::string face;                        ///< the subcircuit port that replaces it
    double written = 0.0, used = 0.0;        ///< what the element says, and the port's default
};

struct ParamBinding
{
    int slot = -1;
    std::string targetNode;
    std::string propertySymbol;
    std::string name, symbol, unitSymbol;
    /// When set, overrides the port's lv2:minimum / lv2:maximum for this
    /// particular binding — useful when the same element port (e.g. Scale.min)
    /// is used in circuits where the physical range differs.
    std::optional<double> minimum, maximum;

    /// The knob's range: the binding's own where it gives one, else the port's. The Controls view, the host
    /// parameter and the ops all ask here, so there is one answer.
    double rangeMinimum(double portMinimum) const noexcept { return minimum.value_or(portMinimum); }
    double rangeMaximum(double portMaximum) const noexcept { return maximum.value_or(portMaximum); }

    /// The two ends of an A/B morph, in the property's own units. A binding that
    /// declares both moves between them when the morph position changes.
    std::optional<double> morphA, morphB;

    /// Optional heading for the Controls panel. Bindings with the same section string
    /// are grouped together under that label.
    std::string section;

    /// The other ports this binding drives, when it names a port of a
    /// polyphonic subcircuit: one knob has to move every voice together.
    std::vector<std::pair<std::string, std::string>> alsoTargets;
};

/// What a circuit says it is, in the terms a plugin catalogue already uses.
///
/// A Valis circuit is a plugin: a complete instrument or effect, described by a
/// document rather than compiled in. So it describes itself with the
/// transmissions vocabulary the catalogue at plugin-universe.com is built on,
/// rather than with terms invented here, and a circuit can be listed alongside
/// native plugins without translation.
///
/// Nothing below the model reads any of it. A circuit that declares no profile
/// runs exactly as before; the profile says what it is for, not what it does.
struct CircuitProfile
{
    bool declared = false;   ///< whether the circuit calls itself a trn:PluginProfile

    std::string label;
    std::string comment;
    std::string vendor;
    std::string homepage;
    std::string caution;     ///< what to watch out for, in the author's words

    std::vector<std::string> roles;      ///< trn:role, e.g. trn:AudioInstrument
    std::vector<std::string> accepts;    ///< trn:accepts, e.g. trn:Midi
    std::vector<std::string> produces;   ///< trn:produces
    std::vector<std::string> genres;     ///< trn:genre, plain strings

    /// What it is usually put with. IRIs of other plugins or circuits.
    std::vector<std::string> recommendedBefore, recommendedAfter, companions;

    bool empty() const
    {
        return ! declared && label.empty() && comment.empty() && roles.empty();
    }
};

class CircuitModel
{
public:
    /// Reads the single val:Circuit in `store`, resolving every element against
    /// `ontology`. Returns false and fills `diagnostics` if the circuit cannot
    /// be understood at all; recoverable problems are reported by validate().
    ///
    /// Any val:Subcircuit instance is expanded here, so elements() and arcs()
    /// are always flat. The compiler and the engine never learn that
    /// subcircuits exist.
    bool build(const rdf::TurtleStore& store,
               const Ontology& ontology,
               std::vector<Diagnostic>& diagnostics);

    const std::string& id() const { return circuitId; }
    const std::vector<ElementInstance>& elements() const { return elementList; }
    const std::vector<Arc>& arcs() const { return arcList; }
    const std::vector<ParamBinding>& params() const { return paramList; }
    const std::vector<ReplacedValue>& replacedValues() const { return replacedList; }

    /// What the circuit says it is. Empty when it says nothing.
    const CircuitProfile& profile() const { return circuitProfile; }

    const ElementInstance* findElement(const std::string& iri) const;

private:
    std::string circuitId;
    std::vector<ElementInstance> elementList;
    std::vector<Arc> arcList;
    std::vector<ParamBinding> paramList;
    std::vector<ReplacedValue> replacedList;
    CircuitProfile circuitProfile;
};

}  // namespace valis
