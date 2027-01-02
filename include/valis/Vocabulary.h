// include/valis/Vocabulary.h
//
// The single source of IRI truth. Frozen string constants, no namespace-builder
// machinery. Only terms the C++ code names directly live here; element-specific
// properties (val:cutoff, val:wave, ...) are read dynamically from the ontology
// and never need a constant.

#pragma once

#include <string>
#include <string_view>

namespace valis::vocab {

// One namespace, trailing slash, decided once.
inline constexpr std::string_view VAL   = "http://purl.org/stuff/valis/";
inline constexpr std::string_view RDF   = "http://www.w3.org/1999/02/22-rdf-syntax-ns#";
inline constexpr std::string_view RDFS  = "http://www.w3.org/2000/01/rdf-schema#";
inline constexpr std::string_view OWL   = "http://www.w3.org/2002/07/owl#";
inline constexpr std::string_view XSD   = "http://www.w3.org/2001/XMLSchema#";
inline constexpr std::string_view LV2   = "http://lv2plug.in/ns/lv2core#";
inline constexpr std::string_view UNITS = "http://lv2plug.in/ns/extensions/units#";

// The transmissions vocabulary describes what a plugin is musically: its role,
// the signals it accepts and produces, and what it pairs with. A Valis circuit
// is a plugin, so it describes itself in the same terms rather than in new ones.
// Published at https://plugin-universe.com/ns
inline constexpr std::string_view TRN  = "http://purl.org/stuff/transmissions/";
inline constexpr std::string_view FOAF = "http://xmlns.com/foaf/0.1/";

// LV2's own spelling for a port carrying timed events rather than a signal.
// Reused rather than invented, as every other port property here is.
inline constexpr std::string_view ATOM = "http://lv2plug.in/ns/ext/atom#";
inline constexpr std::string_view MIDI = "http://lv2plug.in/ns/ext/midi#";

// Concatenating string_views needs a helper; these are consteval-friendly enough
// as std::string at namespace scope, and are only touched off the audio thread.
#define VALIS_TERM(ns, local) inline const std::string local = std::string(ns) + #local

namespace rdf {
  inline const std::string type  = std::string(RDF) + "type";
  inline const std::string value = std::string(RDF) + "value";
  inline const std::string Property = std::string(RDF) + "Property";
  inline const std::string first = std::string(RDF) + "first";
  inline const std::string rest  = std::string(RDF) + "rest";
  inline const std::string nil   = std::string(RDF) + "nil";
}

namespace rdfs {
  inline const std::string Class      = std::string(RDFS) + "Class";
  inline const std::string subClassOf = std::string(RDFS) + "subClassOf";
  inline const std::string label      = std::string(RDFS) + "label";
  inline const std::string comment    = std::string(RDFS) + "comment";
}

namespace owl {
  inline const std::string equivalentClass = std::string(OWL) + "equivalentClass";
}

// LV2 terms carry the port and control-range description, as the brief asks.
namespace lv2 {
  inline const std::string port         = std::string(LV2) + "port";
  inline const std::string symbol       = std::string(LV2) + "symbol";
  inline const std::string name         = std::string(LV2) + "name";
  inline const std::string index        = std::string(LV2) + "index";
  inline const std::string defaultV     = std::string(LV2) + "default";
  inline const std::string minimum      = std::string(LV2) + "minimum";
  inline const std::string maximum      = std::string(LV2) + "maximum";
  inline const std::string InputPort    = std::string(LV2) + "InputPort";
  inline const std::string OutputPort   = std::string(LV2) + "OutputPort";
  inline const std::string AudioPort    = std::string(LV2) + "AudioPort";
  inline const std::string ControlPort  = std::string(LV2) + "ControlPort";
  inline const std::string portProperty = std::string(LV2) + "portProperty";
  inline const std::string logarithmic  = std::string(LV2) + "logarithmic";
  inline const std::string enumeration  = std::string(LV2) + "enumeration";
  inline const std::string integer_     = std::string(LV2) + "integer";
  inline const std::string toggled      = std::string(LV2) + "toggled";
  inline const std::string scalePoint   = std::string(LV2) + "scalePoint";
}

namespace trn {
  inline const std::string PluginProfile = std::string(TRN) + "PluginProfile";

  inline const std::string role     = std::string(TRN) + "role";
  inline const std::string accepts  = std::string(TRN) + "accepts";
  inline const std::string produces = std::string(TRN) + "produces";
  inline const std::string genre    = std::string(TRN) + "genre";
  inline const std::string caution  = std::string(TRN) + "caution";
  inline const std::string vendor   = std::string(TRN) + "vendor";

  inline const std::string recommendedBefore = std::string(TRN) + "recommendedBefore";
  inline const std::string recommendedAfter  = std::string(TRN) + "recommendedAfter";
  inline const std::string companion         = std::string(TRN) + "companion";

  // The signals a role deals in, for validating what a circuit claims.
  inline const std::string Audio = std::string(TRN) + "Audio";
  inline const std::string Midi  = std::string(TRN) + "Midi";
}

namespace foaf {
  inline const std::string homepage = std::string(FOAF) + "homepage";
}

namespace atom {
  inline const std::string AtomPort = std::string(ATOM) + "AtomPort";
  inline const std::string Sequence = std::string(ATOM) + "Sequence";
  inline const std::string supports = std::string(ATOM) + "supports";
}

namespace midi {
  inline const std::string MidiEvent = std::string(MIDI) + "MidiEvent";
}

namespace units {
  inline const std::string unit   = std::string(UNITS) + "unit";
  inline const std::string render = std::string(UNITS) + "render";
  inline const std::string symbol = std::string(UNITS) + "symbol";
}

// A song: sections, the parts that play them, and how the parts are mixed (see docs/songs.md).
namespace song {
  inline const std::string Song    = std::string(VAL) + "Song";
  inline const std::string Section = std::string(VAL) + "Section";
  inline const std::string Part    = std::string(VAL) + "Part";
  inline const std::string Return  = std::string(VAL) + "Return";

  inline const std::string hasSection  = std::string(VAL) + "hasSection";
  inline const std::string hasPart     = std::string(VAL) + "hasPart";
  inline const std::string hasReturn   = std::string(VAL) + "hasReturn";
  inline const std::string Promise     = std::string(VAL) + "Promise";
  inline const std::string hasPromise  = std::string(VAL) + "hasPromise";
  inline const std::string measure     = std::string(VAL) + "measure";
  inline const std::string atLeast     = std::string(VAL) + "atLeast";
  inline const std::string atMost      = std::string(VAL) + "atMost";
  inline const std::string than        = std::string(VAL) + "than";
  inline const std::string section     = std::string(VAL) + "section";
  inline const std::string Move        = std::string(VAL) + "Move";
  inline const std::string hasMove     = std::string(VAL) + "hasMove";
  inline const std::string knob        = std::string(VAL) + "knob";
  inline const std::string fromValue   = std::string(VAL) + "fromValue";
  inline const std::string toValue     = std::string(VAL) + "toValue";
  inline const std::string toSection   = std::string(VAL) + "toSection";
  inline const std::string part        = std::string(VAL) + "part";
  inline const std::string title       = std::string(VAL) + "title";
  inline const std::string tempo       = std::string(VAL) + "tempo";
  inline const std::string beatsPerBar = std::string(VAL) + "beatsPerBar";
  inline const std::string loudness    = std::string(VAL) + "loudness";
  inline const std::string tailSeconds = std::string(VAL) + "tailSeconds";
  inline const std::string fadeSeconds = std::string(VAL) + "fadeSeconds";
  inline const std::string roomAmount  = std::string(VAL) + "roomAmount";
  inline const std::string drive       = std::string(VAL) + "drive";
  inline const std::string roomDecay   = std::string(VAL) + "roomDecay";
  inline const std::string roomLowpass = std::string(VAL) + "roomLowpass";
  inline const std::string tonality    = std::string(VAL) + "tonality";
  inline const std::string follows     = std::string(VAL) + "follows";
  inline const std::string silent      = std::string(VAL) + "silent";
  inline const std::string recorded    = std::string(VAL) + "recorded";
  inline const std::string soundsLike  = std::string(VAL) + "soundsLike";
  inline const std::string plugin      = std::string(VAL) + "plugin";
  inline const std::string singer      = std::string(VAL) + "singer";
  inline const std::string pluginSetting     = std::string(VAL) + "pluginSetting";
  inline const std::string pluginSettingFile = std::string(VAL) + "pluginSettingFile";
  inline const std::string score       = std::string(VAL) + "score";
  inline const std::string index       = std::string(VAL) + "index";
  inline const std::string bars        = std::string(VAL) + "bars";
  inline const std::string circuit     = std::string(VAL) + "circuit";
  inline const std::string midi        = std::string(VAL) + "midi";
  inline const std::string level       = std::string(VAL) + "level";
  inline const std::string pan         = std::string(VAL) + "pan";
  inline const std::string highpass    = std::string(VAL) + "highpass";
  inline const std::string source      = std::string(VAL) + "source";
}  // namespace song

// A score: the notes of a song as patterns, chords and a plan (see docs/songs.md).
namespace score {
  inline const std::string Score   = std::string(VAL) + "Score";
  inline const std::string Pattern = std::string(VAL) + "Pattern";
  inline const std::string Lane    = std::string(VAL) + "Lane";
  inline const std::string Chord   = std::string(VAL) + "Chord";
  inline const std::string Feel    = std::string(VAL) + "Feel";
  inline const std::string Play    = std::string(VAL) + "Play";
  inline const std::string Cue     = std::string(VAL) + "Cue";
  inline const std::string Fill    = std::string(VAL) + "Fill";

  inline const std::string hasPattern    = std::string(VAL) + "hasPattern";
  inline const std::string hasLane       = std::string(VAL) + "hasLane";
  inline const std::string hasChord      = std::string(VAL) + "hasChord";
  inline const std::string hasFeel       = std::string(VAL) + "hasFeel";
  inline const std::string hasPlay       = std::string(VAL) + "hasPlay";
  inline const std::string hasCue        = std::string(VAL) + "hasCue";
  inline const std::string hasFill       = std::string(VAL) + "hasFill";
  inline const std::string amount        = std::string(VAL) + "amount";
  inline const std::string vary          = std::string(VAL) + "vary";
  inline const std::string before        = std::string(VAL) + "before";
  inline const std::string at            = std::string(VAL) + "at";
  inline const std::string beats         = std::string(VAL) + "beats";
  inline const std::string seed          = std::string(VAL) + "seed";
  inline const std::string progression   = std::string(VAL) + "progression";
  inline const std::string barsPerChord  = std::string(VAL) + "barsPerChord";
  inline const std::string root          = std::string(VAL) + "root";
  inline const std::string pickup        = std::string(VAL) + "pickup";
  inline const std::string tones         = std::string(VAL) + "tones";
  inline const std::string stepsPerBeat  = std::string(VAL) + "stepsPerBeat";
  inline const std::string key           = std::string(VAL) + "key";
  inline const std::string voice         = std::string(VAL) + "voice";
  inline const std::string steps         = std::string(VAL) + "steps";
  inline const std::string velocity      = std::string(VAL) + "velocity";
  inline const std::string accent        = std::string(VAL) + "accent";
  inline const std::string length        = std::string(VAL) + "length";
  inline const std::string gate          = std::string(VAL) + "gate";
  inline const std::string octave        = std::string(VAL) + "octave";
  inline const std::string transpose     = std::string(VAL) + "transpose";
  inline const std::string part          = std::string(VAL) + "part";
  inline const std::string section       = std::string(VAL) + "section";
  inline const std::string pattern       = std::string(VAL) + "pattern";
  inline const std::string fromBar       = std::string(VAL) + "fromBar";
  inline const std::string toBar         = std::string(VAL) + "toBar";
  inline const std::string every         = std::string(VAL) + "every";
  inline const std::string timing        = std::string(VAL) + "timing";
  inline const std::string swing         = std::string(VAL) + "swing";
  inline const std::string words         = std::string(VAL) + "words";
}  // namespace score


namespace val {
  // Classes
  inline const std::string Circuit    = std::string(VAL) + "Circuit";
  inline const std::string Element    = std::string(VAL) + "Element";
  inline const std::string Filter     = std::string(VAL) + "Filter";
  inline const std::string Transfer   = std::string(VAL) + "Transfer";
  inline const std::string NonLinear  = std::string(VAL) + "NonLinear";  // alias of Transfer
  inline const std::string Source     = std::string(VAL) + "Source";
  inline const std::string Arc        = std::string(VAL) + "Arc";
  inline const std::string Param      = std::string(VAL) + "Param";
  inline const std::string Subcircuit = std::string(VAL) + "Subcircuit";
  inline const std::string BufferPort = std::string(VAL) + "BufferPort";
  inline const std::string hasOption  = std::string(VAL) + "hasOption";

  // Structure
  inline const std::string element        = std::string(VAL) + "element";
  inline const std::string arc            = std::string(VAL) + "arc";
  inline const std::string from           = std::string(VAL) + "from";
  inline const std::string to             = std::string(VAL) + "to";
  inline const std::string node           = std::string(VAL) + "node";
  inline const std::string port           = std::string(VAL) + "port";
  inline const std::string implementation = std::string(VAL) + "implementation";
  inline const std::string linear         = std::string(VAL) + "linear";
  inline const std::string option         = std::string(VAL) + "option";

  // Parameter binding
  inline const std::string slot     = std::string(VAL) + "slot";
  inline const std::string target   = std::string(VAL) + "target";
  inline const std::string property = std::string(VAL) + "property";
  inline const std::string section  = std::string(VAL) + "section";
  inline const std::string valueA   = std::string(VAL) + "valueA";
  inline const std::string valueB   = std::string(VAL) + "valueB";

  // Editor metadata. Kept in a separate graph from execution metadata: moving a
  // node must never invalidate the compiled circuit.
  inline const std::string x = std::string(VAL) + "x";
  inline const std::string y = std::string(VAL) + "y";
}

#undef VALIS_TERM

/// Builds a `val:` term IRI from its local name. The dynamic property lookup
/// path uses this constantly, since `val:cutoff` and the name "cutoff" are the
/// same thing. Inverse of shortName() for terms in our own namespace.
std::string valTerm(std::string_view localName);

/// The local part of an IRI - everything after the last '/' or '#'.
/// `val:cutoff` and the C++ property name "cutoff" are thereby the same thing.
std::string shortName(std::string_view iri);

/// Expands a `prefix:local` name against the namespaces above. Returns the input
/// unchanged if the prefix is unknown, so absolute IRIs pass through untouched.
std::string expand(std::string_view curie);

}  // namespace valis::vocab
