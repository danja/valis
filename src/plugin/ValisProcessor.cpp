// src/plugin/ValisProcessor.cpp

#include "plugin/ValisProcessor.h"
#include "dsp/ResolveFile.h"

#include "ui/ValisEditor.h"
#include "valis/KnobReload.h"
#include "valis/AiProviders.h"
#include "valis/FileOption.h"
#include "valis/ProviderBudgets.h"
#include "valis/TurtleStore.h"
#include "valis/UiTheme.h"

namespace valis {

namespace {

/// Where one provider's API key is stored. Keys are per provider so the
/// console can move on to another when the chosen one will not serve a
/// request; an endpoint with no preset shares the legacy single-key slot.
juce::String aiKeyId(const juce::String& endpoint)
{
    if (const auto* preset = ai::findAiProvider(endpoint.toStdString()); preset != nullptr)
        return "aiApiKey." + juce::String(preset->name).retainCharacters(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
    return "aiApiKey";
}

juce::String slotId(int i)   { return "p" + juce::String(i).paddedLeft('0', 2); }
juce::String slotName(int i) { return "Param " + juce::String(i); }
}  // namespace

// ---------------------------------------------------------------------------
// ValisParameter
// ---------------------------------------------------------------------------

ValisParameter::ValisParameter(int slotIndex)
    : juce::AudioParameterFloat(juce::ParameterID{slotId(slotIndex), 1},
                                slotName(slotIndex),
                                juce::NormalisableRange<float>{0.0f, 1.0f},
                                0.0f),
      slot(slotIndex),
      label(slotName(slotIndex))
{
}

void ValisParameter::bind(std::string targetNodeId, std::string targetProperty,
                          juce::String displayName, double minimum, double maximum,
                          juce::String unit, bool logarithmic)
{
    node       = std::move(targetNodeId);
    property   = std::move(targetProperty);
    label      = displayName.isNotEmpty() ? displayName : juce::String(property);
    lo         = minimum;
    hi         = maximum > minimum ? maximum : minimum + 1.0;
    unitSymbol = std::move(unit);
    logScale   = logarithmic && lo > 0.0;   // log only valid when lo > 0
    bound      = true;
}

void ValisParameter::unbind()
{
    bound    = false;
    logScale = false;
    extraTargets.clear();
    node.clear();
    property.clear();
    label = slotName(slot);
    unitSymbol.clear();
    lo = 0.0;
    hi = 1.0;
}

double ValisParameter::realValue() const
{
    if (logScale)
        return lo * std::pow(hi / lo, static_cast<double>(get()));
    return lo + static_cast<double>(get()) * (hi - lo);
}

void ValisParameter::setRealValue(double v)
{
    const auto clamped = juce::jlimit(lo, hi, v);
    const float norm = logScale
        ? static_cast<float>(std::log(clamped / lo) / std::log(hi / lo))
        : static_cast<float>((clamped - lo) / (hi - lo));
    setValueNotifyingHost(norm);
}

juce::String ValisParameter::getName(int maximumLength) const
{
    return label.substring(0, maximumLength);
}

juce::String ValisParameter::getLabel() const
{
    return unitSymbol;
}

juce::String ValisParameter::getText(float normalised, int maximumLength) const
{
    if (! bound)
        return juce::String(normalised, 3).substring(0, maximumLength);

    const double real = logScale
        ? lo * std::pow(hi / lo, static_cast<double>(normalised))
        : lo + static_cast<double>(normalised) * (hi - lo);

    // A wide range reads better with fewer decimals; a 0-1 control needs them.
    const int decimals = (hi - lo) > 100.0 ? 0 : ((hi - lo) > 1.0 ? 2 : 3);
    return juce::String(real, decimals).substring(0, maximumLength);
}

juce::AudioProcessorValueTreeState::ParameterLayout ValisProcessor::makeParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // All slots are plain normalised 0-1. A val:Param binding supplies the name,
    // range and unit for display; unbound slots stay inert and hidden.
    for (int i = 0; i < kNumParamSlots; ++i)
        layout.add(std::make_unique<ValisParameter>(i));

    return layout;
}

ValisProcessor::ValisProcessor()
    : juce::AudioProcessor(BusesProperties()
                               .withInput("Input", juce::AudioChannelSet::stereo(), true)
                               .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "VALIS", makeParameterLayout())
{
    registry = makeDefaultRegistry();

    std::vector<std::string> ontologyErrors;

    // Units first: named units such as units:hz get their symbols from here,
    // and they are resolved as the element ports are read.
    vocabulary.loadUnits(VALIS_VOCABS_DIR "/lv2/units.ttl", ontologyErrors);

    if (! vocabulary.loadFile(VALIS_VOCABS_DIR "/valis.ttl", ontologyErrors))
        for (const auto& e : ontologyErrors)
            diagnostics.push_back({e, {}});

    // Persist state across focus loss and crashes via platform settings file.
    juce::PropertiesFile::Options opts;
    opts.applicationName = "Valis";
    opts.filenameSuffix  = ".props";
    opts.folderName      = "Valis";
    appProperties.setStorageParameters(opts);

    // Restore the console's AI settings. The key never touches DAW state, so a
    // saved project cannot leak it; the environment wins over nothing stored.
    if (auto* settings = appProperties.getUserSettings())
    {
        aiEndpoint = settings->getValue("aiEndpoint", aiEndpoint);
        aiModel    = settings->getValue("aiModel", aiModel);
        aiApiKey   = settings->getValue("aiApiKey", aiApiKey);
        uiTheme    = settings->getValue("uiTheme", uiTheme);
        lastCircuitDir = settings->getValue("lastCircuitDir", lastCircuitDir);

        // Keys used to be one shared value. Whatever is stored belongs to the
        // endpoint that was selected when it was entered.
        if (aiApiKey.isNotEmpty() && settings->getValue(aiKeyId(aiEndpoint)).isEmpty())
            settings->setValue(aiKeyId(aiEndpoint), aiApiKey);
    }
    aiApiKey = getAiApiKeyFor(aiEndpoint);

    // Try to restore the last session; fall back to the bundled example.
    bool restored = false;
    if (auto* settings = appProperties.getUserSettings())
    {
        const auto saved = settings->getValue("turtle");
        if (saved.isNotEmpty())
        {
            restored = true;
            // Before the circuit is installed, so the chosen files load with it.
            samplesFromString(settings->getValue("samples"));
            setCircuitFile(settings->getValue("circuitFile"));
            setTurtle(saved);

            // Restore knob positions on top of the circuit's own defaults.
            // setTurtle already bound and initialised slots to Turtle values;
            // replaceState overwrites them with whatever the user had dialled in.
            const auto savedParams = settings->getValue("paramState");
            if (savedParams.isNotEmpty())
            {
                if (auto xml = juce::XmlDocument::parse(savedParams))
                {
                    if (xml->hasTagName(apvts.state.getType()))
                    {
                        auto tree = juce::ValueTree::fromXml(*xml);
                        apvts.replaceState(tree);
                        // parametersDirty will be set by the listener; the timer
                        // applies the restored values once it fires.
                    }
                }
            }
        }
    }
    if (! restored)
        setTurtle(juce::File(VALIS_CIRCUITS_DIR "/basic.ttl").loadFileAsString());

    for (int i = 0; i < kNumParamSlots; ++i)
        if (auto* parameter = apvts.getParameter(slotId(i)))
            parameter->addListener(this);

   #if VALIS_WITH_MCP
    // Created here and started below in the Standalone. In a host it waits for Settings, MCP Server: a host makes an
    // instance for each track, and one more whenever it scans its plug-ins.
    mcpServer = std::make_unique<McpServer>([this] { return ops(); });
    mcpServer->setIdentity([this]
    {
        const juce::ScopedLock lock(trackNameLock);
        return trackName.toStdString();
    });
   #endif

    // Retired graphs are freed here, and parameter changes are applied here.
    startTimerHz(30);

   #if VALIS_WITH_MCP
    if (wrapperType == wrapperType_Standalone)
        startMcp();
   #endif
}

OpDispatcher ValisProcessor::ops()
{
    OpContext ctx;
    ctx.ontology = &vocabulary;
    ctx.engine   = &engine;
    ctx.registry = &registry;     // render builds its own engine from it
    ctx.history  = &history;
    ctx.readTurtle = [this] { return getTurtle().toStdString(); };
    ctx.writeTurtle = [this](const std::string& turtle, std::vector<Diagnostic>& out)
    {
        return setTurtle(juce::String(turtle), out);
    };
    ctx.readCircuitFile  = [this] { return getCircuitFile().toStdString(); };
    ctx.writeCircuitFile = [this](const std::string& path) { setCircuitFile(juce::String(path)); };
    ctx.readModel = [this]() -> const CircuitModel* { return &model; };
    ctx.writeParam = [this](int index, double value)
    {
        if (auto* parameter = slot(index); parameter != nullptr && parameter->isBound())
            parameter->setRealValue(value);
    };
    ctx.readSample  = [this](const std::string& nodeId) { return sampleFor(nodeId); };
    ctx.writeSample = [this](const std::string& nodeId, const std::string& path,
                             std::string& error) { return setSample(nodeId, path, error); };
    return OpDispatcher(ctx);
}

ValisProcessor::~ValisProcessor()
{
   #if VALIS_WITH_MCP
    if (mcpServer != nullptr)
        mcpServer->stop();
   #endif

    for (int i = 0; i < kNumParamSlots; ++i)
        if (auto* parameter = apvts.getParameter(slotId(i)))
            parameter->removeListener(this);
}

void ValisProcessor::prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock)
{
    engine.prepare(sampleRate, maximumExpectedSamplesPerBlock);
    monoScratch.setSize(2, maximumExpectedSamplesPerBlock, false, true, true);

    // Reinstalling rebuilds every element against the new rate.
    setTurtle(getTurtle());
}

void ValisProcessor::releaseResources() {}

bool ValisProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainInputChannelSet() == out;
}

void ValisProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    // Drain any virtual-keyboard events posted from the editor.
    if (const int note = pendingNoteOn.exchange(-1, std::memory_order_acquire); note >= 0)
    {
        const float vel = pendingVelocity.load(std::memory_order_relaxed);
        engine.noteOn(note, vel);
    }
    if (const int note = pendingNoteOff.exchange(-1, std::memory_order_acquire); note >= 0)
        engine.noteOff(note);

    // Keep a copy of what the host sent, so a circuit that does not drive MIDI
    // output can pass it through unchanged at the end of the block.
    const juce::MidiBuffer incomingMidi = midi;

    // Each event carries its position within the block, so the engine can cut
    // a slice there and start the note on the sample the host sent it on.
    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();
        const int  at      = metadata.samplePosition;

        if (message.isNoteOn())
            engine.queueNoteOn(message.getNoteNumber(), message.getFloatVelocity(), at);
        else if (message.isNoteOff())
            engine.queueNoteOff(message.getNoteNumber(), at);
        else if (message.isAllNotesOff() || message.isAllSoundOff())
            engine.queueAllNotesOff(at);
        else if (message.isController())
            engine.setController(message.getControllerNumber(), static_cast<float>(message.getControllerValue()) / 127.0f);
    }

    // The host timeline, if this host offers one. A host that reports no
    // position leaves the engine's transport where it was, so an element
    // driving grains from it free-runs at the last known tempo.
    if (auto* host = getPlayHead())
    {
        if (const auto position = host->getPosition())
        {
            valis::TransportInfo info;
            info.playing     = position->getIsPlaying();
            info.tempoBpm    = position->getBpm().orFallback(120.0);
            info.ppqPosition = position->getPpqPosition().orFallback(0.0);
            info.ppqPositionOfBar = position->getPpqPositionOfLastBarStart().orFallback(0.0);

            if (const auto signature = position->getTimeSignature())
            {
                info.timeSigNumerator   = signature->numerator;
                info.timeSigDenominator = signature->denominator;
            }

            engine.setTransport(info);
        }
    }

    const int numSamples = buffer.getNumSamples();
    const int numIn      = getTotalNumInputChannels();
    const int numOut     = getTotalNumOutputChannels();

    for (int i = numIn; i < numOut; ++i)
        buffer.clear(i, 0, numSamples);

    if (! engine.hasCircuit() || numSamples > monoScratch.getNumSamples())
        return;

    // The engine writes its output over the host's buffer, so the input has to
    // be taken out of the way first. Elements are mono; the two channels stay
    // apart so a circuit that wires val:Input's "left" and "right" through two
    // chains keeps them separate, and "out" sums them for a mono circuit.
    float* inL = monoScratch.getWritePointer(0);
    float* inR = monoScratch.getWritePointer(1);

    if (numIn > 0)
    {
        juce::FloatVectorOperations::copy(inL, buffer.getReadPointer(0), numSamples);
        juce::FloatVectorOperations::copy(inR, buffer.getReadPointer(numIn > 1 ? 1 : 0),
                                          numSamples);

        // A host with more than two inputs folds the rest into the right side
        // rather than dropping them silently.
        for (int c = 2; c < numIn; ++c)
            juce::FloatVectorOperations::add(inR, buffer.getReadPointer(c), numSamples);
    }
    else
    {
        juce::FloatVectorOperations::clear(inL, numSamples);
        juce::FloatVectorOperations::clear(inR, numSamples);
    }

    float* left  = numOut > 0 ? buffer.getWritePointer(0) : nullptr;
    float* right = numOut > 1 ? buffer.getWritePointer(1) : nullptr;
    engine.process(inL, inR, left, right, numSamples);

    for (int c = 2; c < numOut; ++c)
        juce::FloatVectorOperations::copy(buffer.getWritePointer(c), left, numSamples);

    // Whatever is in the buffer on return is what the host sends on. A circuit
    // with a val:NoteOut replaces the input with the events it generates; any
    // other circuit passes the incoming MIDI through unchanged, so a plain audio
    // circuit does not swallow the host's MIDI.
    midi.clear();

    if (engine.hasMidiOutput())
    {
        for (int i = 0; i < engine.outputEventCount(); ++i)
        {
            const auto& event = engine.outputEvent(i);
            const int at = juce::jlimit(0, numSamples - 1, event.sampleOffset);

            midi.addEvent(event.noteOn
                              ? juce::MidiMessage::noteOn(event.channel, event.note, event.velocity)
                              : juce::MidiMessage::noteOff(event.channel, event.note),
                          at);
        }
    }
    else
    {
        for (const auto metadata : incomingMidi)
            midi.addEvent(metadata.getMessage(), metadata.samplePosition);
    }
}

juce::AudioProcessorEditor* ValisProcessor::createEditor()
{
    return new ValisEditor(*this);
}

juce::String ValisProcessor::getTurtle() const
{
    const juce::ScopedLock sl(turtleLock);
    return turtleSource;
}

void ValisProcessor::setTurtle(const juce::String& turtle)
{
    std::vector<Diagnostic> ignored;
    setTurtle(turtle, ignored);
}

bool ValisProcessor::setTurtle(const juce::String& turtle, std::vector<Diagnostic>& out)
{
    // The editor's text is the user's text, kept verbatim even while it is
    // mid-edit and broken. What must not change on failure is the circuit.
    {
        const juce::ScopedLock sl(turtleLock);
        turtleSource = turtle;
    }

    out.clear();

    // The elements read their files as they are loaded, on this thread.
    const dsp::ScopedFileSearch search(dsp::foldersBeside(getCircuitFile().toStdString()));

    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    if (! store.parse(turtle.toStdString(), "urn:valis:circuit", parseErrors))
    {
        for (const auto& e : parseErrors)
            out.push_back({e.message, {}, e.line, e.col});
    }

    CircuitModel candidate;
    if (out.empty() && candidate.build(store, vocabulary, out))
    {
        CompiledCircuit compiled;
        CircuitCompiler compiler;

        if (compiler.compile(candidate, vocabulary, compiled, out))
        {
            // Whatever the session has chosen for a node with a file slot
            // replaces the file the document names. This happens on the compiled circuit, so
            // the file is read here and handed to the engine already loaded.
            for (auto& node : compiled.nodes)
            {
                const auto chosen = sampleOverrides.find(node.id);
                if (chosen == sampleOverrides.end())
                    continue;

                const std::string key(fileOptionKey(node.implementation));
                auto option = std::find_if(node.options.begin(), node.options.end(),
                                           [&](const auto& o) { return o.first == key; });
                if (option != node.options.end())
                    option->second = chosen->second;
                else
                    node.options.emplace_back(key, chosen->second);
            }

            std::string error;
            if (engine.load(compiled, registry, error))
            {
                model = std::move(candidate);
                setLatencySamples(engine.latencyInSamples());
                rebindParameters();

                {
                    const juce::ScopedLock sl(turtleLock);
                    diagnostics    = out;
                    lastGoodTurtle = turtle;
                }
                autoSaveTicks = 90;  // ~3 s at 30 Hz — save after brief idle
                sendChangeMessage();
                // Notify the VST3 host that non-realtime state has changed so
                // that Transmission (and similar hosts) can sync the audio
                // processor instance with the editor instance's new state.
                updateHostDisplay(ChangeDetails().withLatencyChanged(true));
                return true;
            }
            out.push_back({error, {}});
        }
    }

    // The previous circuit keeps playing: a typo must not silence the plugin.
    {
        const juce::ScopedLock sl(turtleLock);
        diagnostics = out;
    }
    sendChangeMessage();
    return false;
}

namespace {

// A sampler's table has line breaks, and the saved form is one override to a line.
juce::String escapeLine(const juce::String& text)
{
    return text.replace("%", "%25").replace("\n", "%0A").replace("\r", "%0D");
}

juce::String unescapeLine(const juce::String& text)
{
    return text.replace("%0D", "\r").replace("%0A", "\n").replace("%25", "%");
}

}  // namespace

juce::String ValisProcessor::samplesAsString() const
{
    juce::String out;
    for (const auto& [nodeId, path] : sampleOverrides)
        out << juce::String(nodeId) << "\t" << escapeLine(juce::String(path)) << "\n";
    return out;
}

void ValisProcessor::samplesFromString(const juce::String& text)
{
    sampleOverrides.clear();
    for (const auto& line : juce::StringArray::fromLines(text))
    {
        const auto tab = line.indexOfChar('\t');
        if (tab > 0)
            sampleOverrides[line.substring(0, tab).toStdString()] =
                unescapeLine(line.substring(tab + 1)).toStdString();
    }
}

void ValisProcessor::clearSample(const std::string& nodeId)
{
    if (sampleOverrides.erase(nodeId) == 0)
        return;
    std::vector<Diagnostic> ignored;
    setTurtle(getTurtle(), ignored);
}

std::string ValisProcessor::sampleFor(const std::string& nodeId) const
{
    if (const auto chosen = sampleOverrides.find(nodeId); chosen != sampleOverrides.end())
        return chosen->second;

    if (const auto* element = model.findElement(nodeId); element != nullptr && element->type != nullptr)
        if (const auto declared = element->options.find(std::string(fileOptionKey(element->type->implementation)));
            declared != element->options.end())
            return declared->second;

    return {};
}

bool ValisProcessor::setSample(const std::string& nodeId, const std::string& path,
                               std::string& error)
{
    if (model.findElement(nodeId) == nullptr)
    {
        error = "no element with id " + nodeId;
        return false;
    }

    const auto previous = sampleOverrides.find(nodeId) != sampleOverrides.end()
        ? std::optional<std::string>(sampleOverrides[nodeId])
        : std::nullopt;

    sampleOverrides[nodeId] = path;

    std::vector<Diagnostic> installErrors;
    if (setTurtle(getTurtle(), installErrors))
    {
        // An element can load and still say it could not use the file. That is
        // a refusal here, even though a document that names such a file loads.
        const auto problem = engine.noteFor(nodeId);
        if (problem.empty())
            return true;

        installErrors.clear();
        installErrors.push_back({problem, {}});
    }

    // The file would not load. Put back what was playing before, and reinstall
    // so the circuit is not left holding a file it could not read.
    if (previous.has_value())
        sampleOverrides[nodeId] = *previous;
    else
        sampleOverrides.erase(nodeId);

    std::vector<Diagnostic> ignored;
    setTurtle(getTurtle(), ignored);

    error = installErrors.empty() ? "the file could not be loaded"
                                  : installErrors.front().message;
    return false;
}

void ValisProcessor::revert()
{
    juce::String good;
    {
        const juce::ScopedLock sl(turtleLock);
        good = lastGoodTurtle;
    }
    if (good.isNotEmpty())
        setTurtle(good);
}

void ValisProcessor::setAiEndpoint(const juce::String& endpoint)
{
    aiEndpoint = endpoint.trim();
    if (aiEndpoint.isEmpty())
        aiEndpoint = "https://api.mistral.ai/v1/chat/completions";
    // The key belongs to the provider, not to the console: switching provider
    // must never send one provider's key to another.
    aiApiKey = getAiApiKeyFor(aiEndpoint);
    saveAiSettings();
}

void ValisProcessor::setAiModel(const juce::String& name)
{
    aiModel = name.trim();
    if (aiModel.isEmpty())
        aiModel = "mistral-small-latest";
    saveAiSettings();
}

juce::String ValisProcessor::getAiApiKeyFor(const juce::String& endpoint)
{
    const auto* preset = ai::findAiProvider(endpoint.toStdString());

    if (auto* settings = appProperties.getUserSettings())
        if (preset != nullptr)
            if (const auto stored = settings->getValue(aiKeyId(endpoint)); stored.isNotEmpty())
                return stored;

    if (preset != nullptr && ! preset->keyEnvVar.empty())
        if (const auto fromEnv = juce::SystemStats::getEnvironmentVariable(
                juce::String(preset->keyEnvVar), {}); fromEnv.isNotEmpty())
            return fromEnv;

    if (endpoint == aiEndpoint)
        return juce::SystemStats::getEnvironmentVariable("VALIS_MISTRAL_API_KEY", {});
    return {};
}

void ValisProcessor::setAiApiKey(const juce::String& key)
{
    aiApiKey = key.trim();
    if (auto* settings = appProperties.getUserSettings())
        settings->setValue(aiKeyId(aiEndpoint), aiApiKey);
    // A new key may fix whatever made a provider refuse to serve us.
    ai::ProviderBudgets::instance().clearDisabled();
    saveAiSettings();
}

void ValisProcessor::setUiTheme(const juce::String& name)
{
    // Unknown names fall back to the default rather than persisting junk.
    uiTheme = juce::String(themeByName(name.trim().toStdString()).name);
    saveAiSettings();
    sendChangeMessage();
}

void ValisProcessor::setLastCircuitDir(const juce::String& dir)
{
    lastCircuitDir = dir;
    saveAiSettings();
}

void ValisProcessor::saveAiSettings()
{
    if (auto* settings = appProperties.getUserSettings())
    {
        settings->setValue("aiEndpoint", aiEndpoint);
        settings->setValue("aiModel", aiModel);
        settings->setValue("aiApiKey", aiApiKey);
        settings->setValue("uiTheme", uiTheme);
        settings->setValue("lastCircuitDir", lastCircuitDir);
        settings->saveIfNeeded();
    }
}

std::vector<Diagnostic> ValisProcessor::lastDiagnostics() const
{
    const juce::ScopedLock sl(turtleLock);
    return diagnostics;
}

ValisParameter* ValisProcessor::slot(int index)
{
    if (index < 0 || index >= kNumParamSlots)
        return nullptr;

    return dynamic_cast<ValisParameter*>(apvts.getParameter(slotId(index)));
}

void ValisProcessor::rebindParameters()
{
    // Snapshot current bindings so a sampleRate-change (prepareToPlay → setTurtle)
    // does not clobber whatever the user has dialled in. See KnobReload.h.
    std::array<KnobState, kNumParamSlots> snap{};
    for (int i = 0; i < kNumParamSlots; ++i)
        if (auto* p = slot(i); p != nullptr && p->isBound())
            snap[static_cast<std::size_t>(i)] = { p->targetNode(), p->targetProperty(), p->declaredValue(), p->realValue() };

    for (int i = 0; i < kNumParamSlots; ++i)
        if (auto* parameter = slot(i))
            parameter->unbind();

    for (const auto& binding : model.params())
    {
        auto* parameter = slot(binding.slot);
        if (parameter == nullptr)
            continue;

        const auto* element = model.findElement(binding.targetNode);
        if (element == nullptr || element->type == nullptr)
            continue;

        const auto* port = element->type->findProperty(binding.propertySymbol);
        if (port == nullptr)
            continue;

        parameter->setAlsoTargets(binding.alsoTargets);
        parameter->bind(binding.targetNode, binding.propertySymbol,
                        binding.name.empty() ? juce::String(port->name) : juce::String(binding.name),
                        binding.rangeMinimum(port->minimum),
                        binding.rangeMaximum(port->maximum),
                        juce::String(port->unitSymbol),
                        port->logarithmic);

        const double declared = element->valueOf(binding.propertySymbol);
        parameter->setDeclaredValue(declared);
        parameter->setRealValue(knobAfterReload(snap[static_cast<std::size_t>(binding.slot)],
                                                binding.targetNode, binding.propertySymbol, declared));
    }

    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}
                          .withParameterInfoChanged(true));

    applyParameterBindings();
}

void ValisProcessor::applyParameterBindings()
{
    // Push each bound slot's current value into the engine, so a reload keeps
    // whatever the host has already automated.
    for (int i = 0; i < kNumParamSlots; ++i)
    {
        auto* parameter = slot(i);
        if (parameter == nullptr || ! parameter->isBound())
            continue;

        const auto value = static_cast<float>(parameter->realValue());
        engine.setControl(parameter->targetNode(), parameter->targetProperty(), value);

        // A knob bound to a polyphonic subcircuit's port drives every voice,
        // or the voices would drift apart the moment it was turned.
        for (const auto& [node, port] : parameter->alsoTargets())
            engine.setControl(node, port, value);
    }
}

void ValisProcessor::parameterValueChanged(int, float)
{
    // Called from the host's automation thread. Flag it and let the timer do
    // the work: setControl walks the graph, which is not for this thread.
    parametersDirty.store(true, std::memory_order_release);
}

void ValisProcessor::timerCallback()
{
    engine.collectGarbage();

    if (parametersDirty.exchange(false, std::memory_order_acq_rel))
        applyParameterBindings();

    if (autoSaveTicks > 0 && --autoSaveTicks == 0)
    {
        if (auto* settings = appProperties.getUserSettings())
        {
            settings->setValue("turtle", getTurtle());
            settings->setValue("samples", samplesAsString());
            settings->setValue("circuitFile", getCircuitFile());

            // Save the APVTS state so knob positions survive focus loss.
            if (const auto xml = apvts.copyState().createXml())
                settings->setValue("paramState", xml->toString());

            settings->saveIfNeeded();
        }
    }
}

void ValisProcessor::updateTrackProperties(const TrackProperties& properties)
{
    const juce::ScopedLock lock(trackNameLock);
    trackName = properties.name.has_value() ? *properties.name : juce::String();
}

juce::String ValisProcessor::getCircuitFile() const
{
    const juce::ScopedLock lock(turtleLock);
    return circuitFile;
}

void ValisProcessor::setCircuitFile(const juce::String& path)
{
    const juce::ScopedLock lock(turtleLock);
    circuitFile = path;
}

void ValisProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto tree = apvts.copyState();
    tree.setProperty("turtle", getTurtle(), nullptr);
    tree.setProperty("samples", samplesAsString(), nullptr);
    tree.setProperty("circuitFile", getCircuitFile(), nullptr);
   #if VALIS_WITH_MCP
    tree.setProperty("mcpEnabled", isMcpRunning(), nullptr);
    tree.setProperty("mcpPort",    mcpPort(),       nullptr);
   #endif
    if (auto xml = tree.createXml())
        copyXmlToBinary(*xml, destData);
}

void ValisProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName(apvts.state.getType()))
        return;

    auto tree = juce::ValueTree::fromXml(*xml);
    // Before the circuit is installed, so the chosen files are read with it.
    samplesFromString(tree.getProperty("samples", juce::String()).toString());
    setCircuitFile(tree.getProperty("circuitFile", juce::String()).toString());
    setTurtle(tree.getProperty("turtle", juce::String()).toString());
    // A state with no parameter values (one written by a tool, such as valis-song reaper) keeps the
    // defaults setTurtle just took from the circuit; replacing the tree would reset every slot to zero.
    if (tree.getChildWithName("PARAM").isValid())
        apvts.replaceState(tree);
    autoSaveTicks = -1;  // setTurtle already scheduled save; don't double-fire

   #if VALIS_WITH_MCP
    // A state that does not say leaves the server as it is.
    if (tree.hasProperty("mcpEnabled"))
    {
        const int savedPort = (int) tree.getProperty("mcpPort", 0);
        if (! (bool) tree.getProperty("mcpEnabled"))
            stopMcp();
        else if (! isMcpRunning() || mcpPort() != savedPort)
            startMcp(savedPort);
    }
   #endif
}

#if VALIS_WITH_MCP
bool ValisProcessor::startMcp(int requestedPort, const std::string& token)
{
    if (mcpServer == nullptr) return false;
    if (mcpServer->isRunning()) mcpServer->stop();

    const int portToUse = requestedPort > 0 ? requestedPort
        : juce::SystemStats::getEnvironmentVariable("VALIS_MCP_PORT", "7676").getIntValue();

    // One server per instance: a host with several tracks of Valis loads several instances into
    // one process, and they cannot all bind the same port.
    constexpr int kPortsToTry = 32;
    const auto tokenToUse = ! token.empty() ? token
        : juce::SystemStats::getEnvironmentVariable("VALIS_MCP_TOKEN", {}).toStdString();
    const bool started = mcpServer->start(portToUse, tokenToUse, kPortsToTry);
    sendChangeMessage();    // the editor shows whether it runs
    return started;
}

void ValisProcessor::stopMcp()
{
    if (mcpServer != nullptr)
        mcpServer->stop();
    sendChangeMessage();
}

bool ValisProcessor::isMcpRunning() const
{
    return mcpServer != nullptr && mcpServer->isRunning();
}

int ValisProcessor::mcpPort() const
{
    return mcpServer != nullptr ? mcpServer->boundPort() : 0;
}
#endif

}  // namespace valis

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new valis::ValisProcessor();
}
