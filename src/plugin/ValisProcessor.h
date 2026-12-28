// src/plugin/ValisProcessor.h

#pragma once

#include "valis/CircuitCompiler.h"
#include "valis/CircuitModel.h"
#include "valis/DspElement.h"
#include "valis/Ontology.h"
#include "valis/CircuitHistory.h"
#include "valis/Ops.h"
#include "valis/ValisEngine.h"

#if VALIS_WITH_MCP
 #include "mcp/McpServer.h"
#endif

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <map>
#include <string>

namespace valis {

/// The plugin's parameter list is fixed at construction: VST3, LV2 and CLAP all
/// require a static list, so parameters cannot appear when a new circuit loads.
/// Turtle `val:Param` declarations bind a slot to an element property instead.
inline constexpr int kNumParamSlots = 64;

/// One host parameter slot. The host sees a fixed list of these; what each one
/// means is decided by the circuit's val:Param bindings and can change when a
/// new circuit loads, so the name, range and unit are mutable and the host is
/// told to re-read them.
class ValisParameter final : public juce::AudioParameterFloat
{
public:
    explicit ValisParameter(int slotIndex);

    /// Message thread. Points this slot at an element property.
    void bind(std::string node, std::string property,
              juce::String displayName, double minimum, double maximum,
              juce::String unit, bool logarithmic = false);
    void unbind();

    bool isBound() const { return bound; }
    const std::string& targetNode() const { return node; }

    /// The other ports this slot drives, when it is bound to a port of a
    /// polyphonic subcircuit: one knob moves every voice together.
    const std::vector<std::pair<std::string, std::string>>& alsoTargets() const
    {
        return extraTargets;
    }
    void setAlsoTargets(std::vector<std::pair<std::string, std::string>> targets)
    {
        extraTargets = std::move(targets);
    }
    const std::string& targetProperty() const { return property; }

    /// The slot's value in the property's own units.
    double realValue() const;
    /// What the circuit's text gives this knob, as against where it stands.
    double declaredValue() const { return declared; }
    void setDeclaredValue(double v) { declared = v; }
    void setRealValue(double value);

    juce::String getName(int maximumLength) const override;
    juce::String getLabel() const override;
    juce::String getText(float normalised, int maximumLength) const override;

private:
    int slot = 0;
    bool bound = false;
    bool logScale = false;
    std::string node, property;
    std::vector<std::pair<std::string, std::string>> extraTargets;
    juce::String label, unitSymbol;
    double lo = 0.0, hi = 1.0, declared = 0.0;
};

class ValisProcessor final : public juce::AudioProcessor,
                             public juce::ChangeBroadcaster,
                             private juce::Timer,
                             private juce::AudioProcessorParameter::Listener
{
public:
    ValisProcessor();
    ~ValisProcessor() override;

    void prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;  // keep the double-precision overload visible

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Valis"; }
    bool acceptsMidi() const override { return true; }
    // The plugin always forwards MIDI: a circuit with a val:NoteOut replaces the
    // input with the events it generates, and any other circuit passes the input
    // through unchanged, so the host can treat it as a MIDI producer.
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;

    /// The host's name for the track this instance is on, when it says. Reported by the MCP
    /// server's /health so a client can tell instances apart.
    void updateTrackProperties(const TrackProperties& properties) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& state() { return apvts; }

    /// The circuit's Turtle source. Saved verbatim in plugin state, so a session
    /// is self-contained. Message thread only.
    juce::String getTurtle() const;

    /// The file the circuit came from, as far as it is known: set when the editor loads or saves one and
    /// kept in the host's saved state. Empty when only the text is known.
    juce::String getCircuitFile() const;
    void setCircuitFile(const juce::String& path);

    /// Parses, validates, compiles and installs. Returns false and fills
    /// `diagnostics` if the circuit will not run; the previous circuit keeps
    /// playing in that case, so a typo never silences the plugin.
    bool setTurtle(const juce::String& turtle, std::vector<Diagnostic>& diagnostics);
    void setTurtle(const juce::String& turtle);

    /// Restore the last successfully compiled circuit, discarding any invalid edits.
    void revert();

    /// Diagnostics from the most recent setTurtle, for the editor's gutter.
    std::vector<Diagnostic> lastDiagnostics() const;

    const CircuitModel& circuit() const { return model; }
    const Ontology& ontology() const { return vocabulary; }

    /// Current value of an element's control output port (e.g. Oscilloscope
    /// peak/rms/frequency). Safe to call on the message thread; returns nullopt
    /// if the node or port is absent from the active circuit.
    std::optional<float> getControlOutput(const std::string& nodeId,
                                          const std::string& portSymbol) const
    {
        return engine.getControlOutput(nodeId, portSymbol);
    }

    /// Ids of the nodes carrying a waveform tap (Oscilloscope/FreqAnalyzer).
    /// Safe on the message thread; empty when no circuit is loaded.
    std::vector<std::string> tapNodes() const { return engine.tapNodes(); }

    /// Copies the most recent samples observed at the node's audio output.
    /// Returns how many were copied, or 0 when the node has no tap.
    int readTap(const std::string& nodeId, float* dest, int maxSamples) const
    {
        return engine.readTap(nodeId, dest, maxSamples);
    }

    /// Sample rate the engine is running at, for display scaling.
    double engineSampleRate() const { return engine.currentSampleRate(); }

    /// The sound file a node with a file slot (see hasFileSlot) is playing. The document declares
    /// one with val:file; choosing another from the Controls view overrides it
    /// for the session without rewriting the circuit, which is how a turned
    /// knob already treats a value the document declared. Message thread only.
    std::string sampleFor(const std::string& nodeId) const;

    /// Installs a different sound file on one node. Reinstalls the circuit, so
    /// the new file is read on this thread and handed over by the usual atomic
    /// swap. Returns false and leaves the previous file playing if it will not
    /// load; `error` then says why.
    bool setSample(const std::string& nodeId, const std::string& path, std::string& error);

    /// Drops the session's choice for a node, so the kit or file the document declares plays again.
    void clearSample(const std::string& nodeId);

    /// Why the node cannot use its file, if it cannot, though the circuit loaded.
    std::string problemWith(const std::string& nodeId) const { return engine.noteFor(nodeId); }

    /// Builds the op surface over this processor. The three views and the MCP
    /// server all go through here.
    OpDispatcher ops();

    /// Console AI settings. Kept in the local ApplicationProperties rather than
    /// in DAW state, so the API key never leaks into a saved project.
    juce::String getAiEndpoint() const { return aiEndpoint; }
    juce::String getAiModel() const { return aiModel; }
    juce::String getAiApiKey() { return getAiApiKeyFor(aiEndpoint); }

    /// The key for one endpoint. Keys are stored per provider so the console
    /// can fall through to another one when the chosen provider will not serve
    /// a request; a provider with no key is skipped rather than asked. Nothing
    /// stored falls back to the provider's own environment variable
    /// (MISTRAL_API_KEY, GROQ_API_KEY, ...), then to VALIS_MISTRAL_API_KEY,
    /// which earlier versions used for the single shared key.
    juce::String getAiApiKeyFor(const juce::String& endpoint);

    void setAiEndpoint(const juce::String& endpoint);
    void setAiModel(const juce::String& model);
    void setAiApiKey(const juce::String& key);

    /// Controls-tab faceplate scheme ("Dark" or "Light"). Same local-only
    /// persistence as the AI settings: never part of DAW state.
    juce::String getUiTheme() const { return uiTheme; }
    void setUiTheme(const juce::String& name);

    /// Last directory used by the Load/Save circuit dialogs. Persisted
    /// locally so the file chooser reopens where the user left off.
    juce::String getLastCircuitDir() const { return lastCircuitDir; }
    void setLastCircuitDir(const juce::String& dir);

   #if VALIS_WITH_MCP
    McpServer& mcp() { return *mcpServer; }

    /// Start or restart the MCP server. Port 0 means VALIS_MCP_PORT or 7676, and an empty token means VALIS_MCP_TOKEN
    /// or none. The Standalone starts it by itself. If that port
    /// is taken (another instance, usually) the next ones are tried, so every instance gets a
    /// server; `mcpPort()` says which it got.
    bool startMcp(int port = 0, const std::string& token = {});
    void stopMcp();
    bool isMcpRunning() const;
    int  mcpPort() const;
   #endif

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout();

    void timerCallback() override;
    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int, bool) override {}

    ValisParameter* slot(int index);
    void rebindParameters();

    /// Sample choices as one saved string, "node id, tab, path" per line.
    juce::String samplesAsString() const;
    void samplesFromString(const juce::String&);

    void applyParameterBindings();

    std::atomic<bool> parametersDirty{false};
    int autoSaveTicks = -1;   // counts down to 0 then saves; -1 = idle

    juce::ApplicationProperties appProperties;

    Ontology vocabulary;
    ElementRegistry registry;
    ValisEngine engine;
    CircuitModel model;

    /// Per-node sound file overrides, applied to the compiled circuit before it
    /// is installed. Kept beside the model rather than in it: the document is
    /// what the circuit is, and this is what the session has chosen.
    std::map<std::string, std::string> sampleOverrides;

    std::vector<Diagnostic> diagnostics;
    juce::AudioBuffer<float> monoScratch;

    // Virtual keyboard state. The editor writes these atomics from the message
    // thread; processBlock reads and clears them on the audio thread. At most
    // one pending note-on and one pending note-off per block — sufficient for
    // a click-to-play keyboard where only one key is held at a time.
    std::atomic<int> pendingNoteOn{-1};   // note number, or -1 if none
    std::atomic<int> pendingNoteOff{-1};
    std::atomic<float> pendingVelocity{1.0f};

public:
    /// Message thread. Schedule a note-on or note-off for the next audio block.
    void injectNoteOn(int note, float vel)
    {
        pendingVelocity.store(vel, std::memory_order_relaxed);
        pendingNoteOn.store(note, std::memory_order_release);
    }
    void injectNoteOff(int note)
    {
        pendingNoteOff.store(note, std::memory_order_release);
    }

private:

   #if VALIS_WITH_MCP
    std::unique_ptr<McpServer> mcpServer;
   #endif

    juce::CriticalSection trackNameLock;   // the host sets it; the MCP thread reads it
    juce::String trackName;

    juce::AudioProcessorValueTreeState apvts;

    // Guards turtleSource / lastGoodTurtle against the editor and the MCP thread.
    // Never taken on the audio callback.
    mutable juce::CriticalSection turtleLock;

    /// The versions the circuit has had, for undo and diff. Message thread only.
    CircuitHistory history;
    juce::String turtleSource;
    juce::String circuitFile;   // under turtleLock
    juce::String lastGoodTurtle;

    // Console AI settings. Message thread only; persisted to ApplicationProperties.
    juce::String aiEndpoint = "https://api.mistral.ai/v1/chat/completions";
    juce::String aiModel = "mistral-small-latest";
    juce::String aiApiKey;
    // Controls theme. Message thread only; persisted to ApplicationProperties.
    juce::String uiTheme = "Dark";
    // Last circuit file directory. Message thread only; same persistence.
    juce::String lastCircuitDir;
    void saveAiSettings();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ValisProcessor)
};

}  // namespace valis
