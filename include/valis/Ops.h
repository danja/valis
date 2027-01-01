// include/valis/Ops.h
//
// The headless command surface. Every key operation the plugin can perform is
// one Op, so the three views and the HTTP MCP server are thin adapters over the
// same thing rather than parallel implementations. Nothing here knows about a
// UI, a host, or a socket.
//
// Message thread only.

#pragma once

#include "valis/SongTune.h"
#include "valis/SoundTrace.h"
#include "valis/CircuitModel.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace valis {

class Ontology;
class ValisEngine;
class ElementRegistry;

/// Every op returns one of these. `ok` says whether the operation happened;
/// `diagnostics` explains why not, and may also carry warnings on success.
struct OpResult
{
    bool ok = false;
    std::string value;                    ///< the op's payload, when it has one
    std::vector<Diagnostic> diagnostics;

    static OpResult failure(std::string message)
    {
        return {false, {}, {Diagnostic{std::move(message), {}}}};
    }

    static OpResult success(std::string value = {})
    {
        return {true, std::move(value), {}};
    }
};

/// Describes one port for listElementTypes and the knobs view.
struct PortInfo
{
    std::string symbol, name, unit;
    bool input = true, control = false;

    /// An atom:AtomPort carrying events rather than a signal. It has no buffer
    /// and no range, so a caller reading this list has to know not to treat it
    /// as one it can connect a signal to.
    bool event = false;

    /// A val:BufferPort: it hands material to another element and takes no signal.
    bool buffer = false;

    double defaultValue = 0.0, minimum = 0.0, maximum = 1.0;

    /// "audio", "control", "event" or "buffer", for the tools that list ports.
    const char* rateName() const
    {
        return event ? "event" : buffer ? "buffer" : control ? "control" : "audio";
    }
};

struct ElementTypeInfo
{
    std::string classIri, label, implementation;
    bool linear = true;
    std::vector<PortInfo> ports;
};

struct ParamInfo
{
    int slot = -1;
    std::string name, symbol, unit, targetNode, property;
    double minimum = 0.0, maximum = 1.0, value = 0.0;
    std::optional<double> morphA, morphB;   ///< val:valueA and val:valueB, if declared
};

/// What OpDispatcher::tuneCircuit is to do.
struct CircuitTuneRequest
{
    TuneWish wish;
    std::vector<std::string> knobs;
    TuneOptions options;
    int note = -1;              ///< MIDI note to play, or none
    double velocity = 1.0;
    std::string input;          ///< a sound file to send through the circuit, or none
    double seconds = 4.0;       ///< length of each render, or how long to listen after the click of the effect test
    bool dryRun = false;
};

/// One structural edit for OpDispatcher::applyEdits.
struct GraphEdit
{
    enum class Kind { addNode, removeNode, connect, disconnect };

    Kind kind = Kind::connect;
    std::string id, classIri;                       ///< addNode, removeNode
    std::string fromNode, fromPort, toNode, toPort; ///< connect, disconnect
    std::optional<double> depth;                    ///< connect, control arcs
};

/// Anything the ops need to reach. Injected rather than owned, so the same ops
/// serve the plugin, the CLI and the tests.
class CircuitHistory;

struct OpContext
{
    const Ontology* ontology = nullptr;
    ValisEngine* engine      = nullptr;
    const ElementRegistry* registry = nullptr;

    /// Reads and replaces the circuit's Turtle source. Supplied by whoever owns
    /// it - the plugin, or a test.
    std::function<std::string()> readTurtle;
    std::function<bool(const std::string&, std::vector<Diagnostic>&)> writeTurtle;

    /// The full path of the file the circuit came from, empty if it came from none. A file that the circuit names is
    /// looked for beside it, so it is set before the circuit is written.
    std::function<std::string()> readCircuitFile;
    std::function<void(const std::string&)> writeCircuitFile;

    /// The model matching the Turtle currently installed.
    std::function<const CircuitModel*()> readModel;

    /// Moves the host's knob for a slot, in the port's own unit, so that a value set by an operation is saved with the
    /// project and outlives the next touch of another knob. Null where there are no knobs, as in a test.
    std::function<void(int slot, double value)> writeParam;

    /// The versions the circuit has had, lent by whoever owns the circuit. Null means no history is
    /// kept, and the history ops say so. Every Op that changes the circuit adds a version to it.
    CircuitHistory* history = nullptr;

    /// Reads and replaces the sound file a val:SampleLoad or val:TimeStretch node is
    /// playing, or the model a val:NamModel runs. The
    /// document declares one with val:file; this is the session's choice on top
    /// of it, exactly as a turned knob sits on top of a declared value.
    std::function<std::string(const std::string& nodeId)> readSample;
    std::function<bool(const std::string& nodeId, const std::string& path,
                       std::string& error)> writeSample;
};

/// The operations. Each is deliberately small and total: it either does the
/// thing or explains why it could not.
/// A render that has been parsed, built, compiled and loaded into a private engine, and now only has audio to make.
/// Preparing one belongs on the message thread; `run` touches no live state and may take as long as the audio does,
/// so it can go on any other thread. Made by `OpDispatcher::beginRender`.
class RenderJob
{
public:
    ~RenderJob();
    RenderJob(const RenderJob&) = delete;
    RenderJob& operator=(const RenderJob&) = delete;

    /// Renders, writes the wav and measures it. Once only.
    OpResult run();

private:
    friend class OpDispatcher;
    struct Impl;
    explicit RenderJob(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl;
};

/// What a long operation needs from the live circuit, taken once so the operation can run on another thread: the
/// Turtle source and the list of bound parameters, with the values they have now. Taken by `OpDispatcher::snapshot`
/// on the message thread; the operations that accept one read nothing live. They do read the ontology and the
/// element registry, which are never written once loaded, and the ontology's store takes a lock for every lookup.
struct CircuitSnapshot
{
    bool loaded = false;
    std::string turtle;
    std::string circuitFile;
    std::vector<ParamInfo> params;
};

class OpDispatcher
{
public:
    explicit OpDispatcher(OpContext context) : ctx(std::move(context)) {}

    // -- circuit source ----------------------------------------------------
    OpResult getTurtle() const;
    OpResult setTurtle(const std::string& turtle);

    /// Installs the circuit in a file and remembers the file, so that the sounds, models and traces it names are found
    /// beside it. Refused, with the circuit and its file left as they were, if it will not compile.
    OpResult loadFile(const std::string& path);
    OpResult validate(const std::string& turtle) const;

    // -- introspection -----------------------------------------------------
    std::vector<ElementTypeInfo> listElementTypes() const;
    OpResult getGraph() const;                     ///< the circuit as JSON

    /// Everything about one element class in one call: what it is for and how to use it, in
    /// the ontology's own words; every port with its range, unit, choices and description; and
    /// the options it takes besides its ports (a file, a pattern), which no port list shows.
    /// `name` is val:Ladder, Ladder, a full IRI, or any capitalisation of the name. An unknown
    /// name fails with the nearest real ones.
    OpResult describeElement(const std::string& name) const;

    // -- graph editing -----------------------------------------------------
    OpResult addNode(const std::string& id, const std::string& classIri);
    OpResult removeNode(const std::string& id);
    OpResult connect(const std::string& fromNode, const std::string& fromPort,
                     const std::string& toNode,   const std::string& toPort,
                     std::optional<double> depth = std::nullopt);
    OpResult disconnect(const std::string& fromNode, const std::string& fromPort,
                        const std::string& toNode,   const std::string& toPort);

    /// Several of the edits above as one: all of them take effect, or none do. They are applied
    /// in order to a private copy, so a later edit can refer to a node an earlier one added, and
    /// the circuit is installed once, as a whole, so what plays never passes through a half-built
    /// state. The first edit that cannot be applied stops the batch and is named by its position,
    /// and the circuit is left as it was. A circuit that is wrong only as a whole (two arcs into
    /// one audio input, no output) is reported when the result is installed, not before.
    ///
    /// An id without a colon is taken to be in the circuit's own namespace, so "osc" means
    /// the same as "urn:valis:new#osc" in a circuit whose id is "urn:valis:new#main".
    OpResult applyEdits(const std::vector<GraphEdit>& edits);

    // -- history -------------------------------------------------------------
    /// The versions the circuit has had, oldest first, with what made each and which is current.
    OpResult history() const;

    /// Takes back the last change: the circuit goes back to the version before this one, and the
    /// version it left stays, to `redo`. If the circuit's text was changed somewhere that does not
    /// record (the editor), that state is kept as a version first, so nothing is lost.
    OpResult undo();
    OpResult redo();

    /// What changed between two versions, in plain sentences: elements added and removed, values
    /// and options set, arcs made and broken, parameters bound. By default the version before the
    /// current one against the current one. `from` and `to` are version numbers from `history`.
    OpResult diff(std::optional<int> from = std::nullopt, std::optional<int> to = std::nullopt) const;

    // -- samples -----------------------------------------------------------
    /// The sound file a node is playing, or a failure if it is not a node that
    /// plays one.
    OpResult getSample(const std::string& nodeId) const;
    OpResult setSample(const std::string& nodeId, const std::string& path);

    // -- parameters --------------------------------------------------------
    std::vector<ParamInfo> listParams() const;
    OpResult getParam(int slot) const;
    OpResult setParam(int slot, double value);

    /// Moves every parameter that declares both val:valueA and val:valueB to its
    /// place between them: 0 is every A, 1 is every B. The result lists the slots
    /// moved. A circuit with no morph bindings is a failure, not a silent no-op.
    OpResult morph(double position);

    /// Gives every parameter a new random value within its range, from a seed, so
    /// the same seed on the same circuit gives the same patch. `amount` is how far
    /// each moves from where it is toward its random value: 1 replaces it, 0.1
    /// nudges it. Parameters named in `keep` (by slot) are left alone. Surfaces
    /// the values it set.
    OpResult randomize(unsigned seed, double amount = 1.0, const std::vector<int>& keep = {});

    // -- playing -----------------------------------------------------------
    /// What the editor's virtual keyboard does. A caller driving Valis from
    /// outside needs this to hear what it has built.
    OpResult noteOn(int noteNumber, double velocity);
    OpResult noteOff(int noteNumber);
    OpResult allNotesOff();

    // -- measuring ---------------------------------------------------------
    /// Every control output the circuit currently carries, or just one node's.
    /// This is what the Controls view shows live for val:Oscilloscope and
    /// val:FreqAnalyzer, and it is how a caller measures what it built.
    OpResult readOutputs(const std::string& nodeId = {}) const;

    /// Runs the circuit on a fresh engine with random settings of its own parameters, every one of
    /// them jumping partway through, and reports any run that goes non-finite, blows up (a peak
    /// above +40 dBFS), clips or falls silent. `trials` runs, the first on the declared settings and
    /// the rest from seeds 1 and up, so a result can be repeated; each is `seconds` long, with a note
    /// held if `note` is not negative, and a noise-and-tone input for an effect to process. What is
    /// playing is not touched. For a run that is not ok the settings are returned.
    OpResult checkStability(int trials = 8, double seconds = 1.5, int note = 60) const;
    /// The same on a snapshot, which touches nothing live and may run on any thread.
    OpResult checkStability(const CircuitSnapshot& snapshot, int trials, double seconds, int note) const;

    /// Reads the live circuit for the operations that take a snapshot. Message thread.
    CircuitSnapshot snapshot() const;

    /// Plays each of `notes` at each of `velocities` alone on a fresh engine, `seconds` long with the note released at 80% of
    /// it, and reports one row for each: peak, loudness, pitch and brightness, and with a `sentence` how far it is that sound
    /// (as soundsLike). Then what the rows say together: how far apart the loudest and quietest keys are, and keys that
    /// sound exactly alike. With a `folder` each is kept there as key60-v1.wav. At most kMostKeyRenders renders.
    static constexpr std::size_t kMostKeyRenders = 64;
    OpResult playKeys(const CircuitSnapshot& snapshot, const std::vector<int>& notes, const std::vector<double>& velocities,
                      double seconds, const std::string& sentence, const std::string& folder) const;

    /// Sends signals made for the purpose through the circuit as an effect and reports what it does to them (see EffectTest.h):
    /// the dry sound, each echo, the decay, the response, a delay that moves, gain and distortion by level, and its own noise.
    /// `seconds` is how long to listen after the click. With `knobs`, every bound parameter is tried at both ends of its
    /// range, and the figures that move are given for each; at most kMostKnobs of them.
    static constexpr std::size_t kMostKnobs = 16;
    OpResult testEffect(const CircuitSnapshot& snapshot, double seconds, bool knobs) const;

    /// Turns one to three of the circuit's own parameters toward an aim or toward values for figures (see Tune.h), and reports
    /// the best settings it measured; it changes nothing. With a note or a sound file the figures are those of Balance.h. With
    /// neither, targets are the figures of EffectReport::figures(), and an aim is measured on noise bursts fed to the circuit.
    /// Each entry of `knobs` is a parameter's symbol, name or slot, alone or followed by its lowest and highest value.
    OpResult tuneCircuit(const CircuitSnapshot& snapshot, const CircuitTuneRequest& request) const;

    /// Searches the circuit's own parameters for the settings whose render is nearest a recording. Plays `note`
    /// on a fresh engine at the recording's sample rate for up to `seconds` of it, scores each render against the
    /// recording with the spectral distance in dB (include/valis/SpectralDistance.h), and moves the parameters
    /// by a seeded evolution strategy, so a result can be repeated. `evaluations` renders at most; `slots`
    /// limits the search to those parameters, and empty searches all. Reports the distance before and after and
    /// the value found for each parameter. It changes nothing: set the values with setParam or in the Turtle.
    /// The distance is measured, not heard; a small one means the spectra agree, not that the sound is right.
    ///
    /// `holdSeconds` is how long the note was held in the recording. Below zero (the default) the note is released
    /// at 80% of the recording when all of it is matched, and not at all inside the window when only the start of a
    /// longer recording is, since its release came later. With 24 renders or more the search first tries a seeded
    /// spread of starting points and climbs from the best two or three, so one poor start does not trap it; the
    /// result says how many it climbed from and, if the best match is still far off, why that may be.
    OpResult fitParams(const std::string& targetPath, int note, double velocity, double seconds,
                       int evaluations, const std::vector<int>& slots = {}, double holdSeconds = -1.0) const;
    /// The same on a snapshot, which touches nothing live and may run on any thread.
    OpResult fitParams(const CircuitSnapshot& snapshot, const std::string& targetPath, int note, double velocity,
                       double seconds, int evaluations, const std::vector<int>& slots, double holdSeconds = -1.0) const;

    /// Turns a recording of a struck object (a bell, a cowbell, a conga) into the modes of a val:FreeModalBank
    /// (include/valis/ModalFit.h): up to `modes` damped sines, each with a frequency, a ring time and a level.
    /// Reports them as a val:modes string and a Turtle line to paste, and how far the bank, struck by an
    /// impulse, is from the recording in dB of spectral distance. Reads up to `seconds` of the file. Measured,
    /// not heard: it matches the spectrum and ring times, not the attack or the way the sound is played.
    OpResult fitModes(const std::string& path, int modes = 12, double seconds = 2.0) const;

    /// Follows the partials and noise of a recording and writes them to `output`, a trace that val:Partials plays (include/valis/SoundTrace.h).
    /// Each stretch that stands out from the background becomes a call on a key of its own. With `append` the calls join those of a trace that
    /// exists, on the keys after its last. A file that is not a trace is never replaced. Says of each call how near the trace played back is.
    OpResult traceRecording(const std::string& path, const std::string& output, const TraceOptions& options, bool append) const;

    /// Static checks on the loaded circuit: values a control arc overwrites, knobs that move
    /// nothing, parts that cannot be heard, effects with nothing to process, nothing wired to
    /// the output. See include/valis/Lint.h. A circuit that compiles can still earn findings.
    OpResult lint() const;

    /// The valis-shot measurements (include/valis/ShotReport.h), the same code the command line tool runs.
    /// `measure` is the signal analysis (level, clipping, DC, pitch, octave levels, brightness, onsets, plain notes) plus BS.1770 loudness and attack and decay times; `compare` is how far apart two
    /// renders are in dB; `listen` names the sound with neural models and scores sentences against it, and fails
    /// with the reason in a build without them or before scripts/shot/fetch-models.sh has been run.
    /// `brief` is the balance in thirteen figures and the notes, for a caller that can hold little.
    OpResult measure(const std::string& path, bool brief = false) const;
    OpResult compare(const std::string& pathA, const std::string& pathB) const;
    OpResult listen(const std::string& path, const std::vector<std::string>& queries) const;
    /// The one-question form of listen: yes, maybe or no, and what the sound is closest to.
    OpResult soundsLike(const std::string& path, const std::string& sentence) const;
    /// The sound files in some folders nearest a sentence or another file (see shotFind). One of the two is given, the other empty.
    OpResult findSounds(const std::vector<std::string>& folders, const std::string& sentence, const std::string& like, int limit = 10,
                        double maxSeconds = 0.0, double budgetSeconds = 0.0) const;

    /// Reads a song file (a Turtle file with one val:Song, see docs/songs.md) and reports it as JSON: tempo, bars,
    /// length, each section with the bar and time it starts, and each stem with its resolved circuit and MIDI paths.
    /// `problems` lists files it names that are not there. Fails with the located reasons if it is not a usable song.
    /// Reads a file only, so it needs no circuit and can run on any thread.
    OpResult readSong(const std::string& path) const;

    /// Renders the stems of a song file (see docs/songs.md) into its `wavs` directory (or `wavDirectory`): each part is
    /// its circuit played by its MIDI file at the song's tempo, each return is its source stem through the return's
    /// circuit. `only` names the parts to redo, with their returns; empty renders all. Each render is a private copy of
    /// the circuit, so it reads nothing live and runs on any thread, `workers` at a time. A stem that fails, or holds a NaN,
    /// is named in the failure; the rest are still written. Returns, for each stem, the file, length, peak and rms.
    OpResult renderSong(const std::string& path, const std::vector<std::string>& only, int workers,
                        const std::string& wavDirectory = {}) const;

    /// Turns up to three knobs of a song's mix toward an aim or toward figures of Balance.h, from the stems as they were last
    /// rendered: STEM.level, STEM.pan, STEM.highpass, room or drive (see SongTune.h). Reports the best settings it measured,
    /// to be written in the song file; it writes nothing itself. With `dryRun` it only says what it would try.
    OpResult tuneMix(const std::string& path, const SongTuneRequest& request, bool dryRun, const std::string& wavDirectory = {}) const;

    /// Mixes the stems in a song's wav directory to `mixes/<title>-<version>.wav` (or `outputPath`), levelled, panned and
    /// summed as the song file says; `arc` applies each section's level, and `loudness` replaces the song's LUFS target.
    /// Refuses to overwrite a mix, so every version is kept, unless `overwrite`. Returns the loudness, each section's
    /// level, each stem's gain, and any stem whose wav was missing. Reads and writes files only.
    OpResult mixSong(const std::string& path, const std::string& version, bool arc, std::optional<double> loudness,
                     bool overwrite = false, const std::string& wavDirectory = {},
                     const std::string& outputPath = {}) const;

    /// Checks a song's rendered stems against its score (see SongCheck.h): per stem the notes and level, the bars that
    /// have notes and no sound, non-finite samples, clipping, and a stem that is silent throughout or has no notes. Fails
    /// when any stem has a problem, and names it. Reads files only.
    /// `brief` leaves out the bar by bar figures, for a caller that can hold little.
    OpResult checkSongStems(const std::string& path, const std::string& wavDirectory = {}, bool brief = false) const;

    /// The musical checks of the song from its rendered stems (see SongQuality.h): contrast between sections, attacks per beat, how much of each part the others
    /// cover, repetition and loudness, with hints in words. `mix` is a finished mix to measure; without one the stems are added up, and `arc` applies the sections'
    /// levels. The song's promises are tested against the figures. `save` keeps the whole report as checks/NAME.json beside the song, and `compare` names one kept
    /// earlier and adds what changed since. `brief` gives a shorter reply. Needs Jiggy ($JIGGY_DIR, else ~/github/jiggy) and node. A hint is not a failure.
    OpResult songQuality(const std::string& path, const std::string& wavDirectory = {}, const std::string& mix = {}, bool arc = false,
                         const std::string& save = {}, const std::string& compare = {}, bool brief = false) const;

    /// Score, render and check in one step: plays the score if the song has one, renders the parts that changed since they were last rendered here (all of them
    /// with `all`), and then does checkSongStems and songQuality with the sections' levels, in brief. Stops with the reason at the first of these that finds a problem.
    /// After `seconds` it starts no more renders and replies with the parts `left`; calling it again goes on from there, so a caller that cannot wait long can
    /// still build a long song. `save` and `compare` are songQuality's. `sounds` in the reply says whether each stem with a val:soundsLike is taken for that
    /// (see SongHearing.h); it stops nothing, and without the neural models it gives the reason instead.
    OpResult buildSong(const std::string& path, const std::string& save = {}, const std::string& compare = {}, bool all = false, int workers = 3,
                       double seconds = 1.0e9) const;

    /// Plays the song's score (the file named by `val:score`: patterns, chords and a plan, see docs/songs.md) into notes and
    /// writes the MIDI file of each part it plays, or of those in `only`. A part the score does not play is left alone, so its
    /// notes can come from a script. The same score gives the same notes every time. Returns, for each part, the file and
    /// the number of notes. Reads and writes files only.
    OpResult scoreSong(const std::string& path, const std::vector<std::string>& only = {}) const;

    /// Writes a Reaper project beside the song file (`<title>.rpp`, or `outputPath`) with one track per rendered stem: its wav
    /// at the start, volume and pan from the song's mix (the loudest stem at 0 dB), tempo and meter from the song. The
    /// high-pass is not written. Refuses to replace a project that exists unless `overwrite`. With `midi` each part's track holds its MIDI
    /// file instead of its stem, for an instrument to play; each track's circuit is returned. Reads and writes files only.
    OpResult reaperProject(const std::string& path, const std::string& wavDirectory = {}, const std::string& outputPath = {},
                           bool overwrite = false, bool midi = false) const;

    /// Renders the parts a Downspout plugin plays with Transmission, to their stems (SongTransmission.h). With `render`
    /// false, writes the Transmission projects only. With `takes` above 1, renders that many versions of each part to
    /// takes/, each with another seed, and measures each one's notes.
    OpResult transmissionParts(const std::string& path, const std::vector<std::string>& only = {},
                               const std::string& wavDirectory = {}, bool render = true, int takes = 1) const;

    /// Freesound (https://freesound.org/docs/api/) with the API key in FREESOUND_API_KEY, from the environment or a
    /// .env file in the working directory or the source root. Search returns JSON; download saves the Ogg preview and
    /// a .json with author, licence and page beside it, and returns their paths. Network I/O: not for the message thread.
    OpResult freesoundSearch(const std::string& text, const std::string& license, double minSeconds, double maxSeconds,
                             int pageSize, const std::string& sort) const;
    OpResult freesoundDownload(int id, const std::string& directory, const std::string& name) const;

    /// Renders the circuit offline into a wav file and reports what came out.
    /// A fresh engine, so it neither touches nor is touched by whatever the
    /// plugin is playing. `note` below zero renders without a note event. A `midiPath` plays every note of that MIDI
    /// file at `tempo` in place of `note`; `rolling` reports the transport as playing from zero at that tempo.
    OpResult render(const std::string& path, double seconds, double sampleRate,
                    int note, double velocity,
                    const std::string& midiPath = {}, double tempo = 120.0, bool rolling = false) const;

    /// The first half of `render`, which is the part that reads the circuit: checks the arguments, then parses, builds
    /// and compiles the circuit into a private engine. Null means it failed, and `failure` says why. Run the result
    /// with `RenderJob::run`, on this thread or another: `render` is exactly the two in a row. `seconds` is held to
    /// 0.05 to 300.
    std::unique_ptr<RenderJob> beginRender(const std::string& path, double seconds, double sampleRate,
                                           int note, double velocity, const std::string& midiPath,
                                           double tempo, bool rolling, OpResult& failure) const;

    // -- files -------------------------------------------------------------
    /// Writes the current Turtle to a path. The editor's Save, for a caller
    /// that has none.
    OpResult saveFile(const std::string& path) const;

    // -- profile -----------------------------------------------------------
    /// What the circuit says it is: its role, the signals it deals in, what it
    /// pairs with. The terms are the transmissions vocabulary a plugin
    /// catalogue already uses, so a listing needs no translation.
    OpResult getProfile() const;

    // -- diagnostics -------------------------------------------------------
    OpResult getDiagnostics() const;

private:
    // The edits above, before a version is recorded. Public ones call these through `recorded`.
    OpResult setTurtleUnrecorded(const std::string& turtle);
    OpResult addNodeUnrecorded(const std::string& id, const std::string& classIri);
    OpResult removeNodeUnrecorded(const std::string& id);
    OpResult connectUnrecorded(const std::string& fromNode, const std::string& fromPort,
                               const std::string& toNode, const std::string& toPort, std::optional<double> depth);
    OpResult disconnectUnrecorded(const std::string& fromNode, const std::string& fromPort,
                                  const std::string& toNode, const std::string& toPort);
    OpResult applyEditsUnrecorded(const std::vector<GraphEdit>& edits);

    /// Runs an edit and, if it worked, records the circuit it made as a version. Only the outermost
    /// edit records: one that is built from others (a connect is a set_turtle underneath) is one version.
    template <typename Run>
    OpResult recorded(const std::string& label, Run&& run);

    /// Makes the history's current version match the circuit's text, if that text is a circuit.
    /// Returns whether the history now ends at the circuit's text.
    bool syncHistory();

    std::string circuitFile() const;

    /// Writes a circuit that came from `file`, or from none, and leaves the file as it was if the circuit is refused.
    bool install(const std::string& turtle, const std::string& file, std::vector<Diagnostic>& diagnostics);

    OpContext ctx;
    int editDepth = 0;
};

}  // namespace valis
