// src/ui/ValisEditor.cpp

#include "ui/ValisEditor.h"

#include "plugin/ValisProcessor.h"
#include "ui/ConsoleView.h"
#include "ui/ControlsView.h"
#include "ui/GraphView.h"
#include "ui/TurtleView.h"
#include "valis/AiProviders.h"
#include "valis/UiTheme.h"

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace valis {

ValisEditor::ValisEditor(ValisProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p)
{
    // The standalone's first run has no saved audio setup, and JUCE then takes whatever rate the device lists
    // first, which has been 8000 Hz. A rate under 32 kHz is never wanted here, so ask for 48000 once the window is up.
    juce::MessageManager::callAsync([]
    {
        if (auto* holder = juce::StandalonePluginHolder::getInstance())
        {
            auto setup = holder->deviceManager.getAudioDeviceSetup();
            if (setup.sampleRate > 0.0 && setup.sampleRate < 32000.0)
            {
                setup.sampleRate = 48000.0;
                const auto error = holder->deviceManager.setAudioDeviceSetup(setup, true);
                if (error.isNotEmpty())
                    juce::Logger::writeToLog("Valis: could not set 48 kHz: " + error);
            }
        }
    });

    const auto bg = juce::Colour(0xff1e1e22);
    // The panel is usually taller than the window, and the only sign of that is
    // its scrollbar, so it gets a visible one rather than the default hairline.
    auto* knobsPort = new juce::Viewport();
    knobsPort->setViewedComponent(new ControlsView(p), true);
    knobsPort->setScrollBarsShown(true, false);
    knobsPort->setScrollBarThickness(14);
    tabs.addTab("Controls", bg, knobsPort, true);

    auto* graphPort = new juce::Viewport();
    graphView = new GraphView(p);
    graphPort->setViewedComponent(graphView, true);
    graphPort->setScrollBarsShown(true, true);
    tabs.addTab("Circuit", bg, graphPort, true);

    tabs.addTab("Code", bg, new TurtleView(p), true);

    tabs.addTab("Console", bg, new ConsoleView(p), true);

    statusLabel.setFont(juce::FontOptions(13.0f));
    statusLabel.setJustificationType(juce::Justification::centredLeft);
    reloadButton.onClick    = [this] { reloadCircuit(); };
    revertButton.onClick    = [this] { processor.revert(); };
    keyboardButton.onClick  = [this]
    {
        keyboardVisible = !keyboardVisible;
        keyboard.setVisible(keyboardVisible);
        resized();
    };

    addAndMakeVisible(menuBar);
    addAndMakeVisible(tabs);
    addAndMakeVisible(statusLabel);
    mcpLabel.setFont(juce::FontOptions(13.0f));
    mcpLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(mcpLabel);
    addAndMakeVisible(reloadButton);
    addAndMakeVisible(revertButton);
    addAndMakeVisible(keyboardButton);
    addChildComponent(keyboard);  // starts hidden; toggled by the MIDI Kbd button

    // Route keyboard clicks to the processor's virtual MIDI queue.
    keyboardState.addListener(this);

    p.addChangeListener(this);
    addKeyListener(this);
    updateStatusBar();

    setResizable(true, true);
    setResizeLimits(600, 400, 4000, 3000);
    setSize(960, 640);
}

ValisEditor::~ValisEditor()
{
    keyboardState.removeListener(this);
    removeKeyListener(this);
    processor.removeChangeListener(this);
    menuBar.setModel(nullptr);
}

void ValisEditor::paint(juce::Graphics& g)
{
    g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));

    // Status bar background.
    auto bar = getLocalBounds().removeFromBottom(28);
    const bool hasErrors = ! processor.lastDiagnostics().empty();
    g.setColour(hasErrors ? juce::Colour(0xff3a2626) : juce::Colour(0xff1a2a1e));
    g.fillRect(bar);
}

void ValisEditor::resized()
{
    auto bounds = getLocalBounds();
    menuBar.setBounds(bounds.removeFromTop(getLookAndFeel().getDefaultMenuBarHeight()));

    auto bar = bounds.removeFromBottom(28).reduced(8, 4);
    revertButton.setBounds(bar.removeFromRight(64));
    bar.removeFromRight(6);
    reloadButton.setBounds(bar.removeFromRight(64));
    bar.removeFromRight(6);
    keyboardButton.setBounds(bar.removeFromRight(72));
    bar.removeFromRight(6);
    mcpLabel.setBounds(bar.removeFromRight(130));
    statusLabel.setBounds(bar);

    if (keyboardVisible)
        keyboard.setBounds(bounds.removeFromBottom(72));

    tabs.setBounds(bounds);
}

juce::StringArray ValisEditor::getMenuBarNames()
{
    return { "File", "Settings" };
}

juce::PopupMenu ValisEditor::getMenuForIndex(int menuIndex, const juce::String&)
{
    juce::PopupMenu menu;

    if (menuIndex == 0)  // File
    {
        menu.addItem(fileLoad, "Load Circuit...");
        menu.addItem(fileSave, "Save Circuit...");
    }
    else if (menuIndex == 1)  // Settings
    {
       #if VALIS_WITH_MCP
        const bool running = processor.isMcpRunning();
        menu.addItem(settingsMcpToggle,
                     running ? "MCP Server (port " + juce::String(processor.mcpPort()) + ")" : juce::String("MCP Server"),
                     true, running);
       #else
        menu.addItem(settingsMcpToggle, "MCP Server (not built)", false, false);
       #endif

        menu.addSeparator();
        menu.addItem(settingsAutolayout, "Autolayout Graph");

        menu.addSeparator();
        juce::PopupMenu providers;
        const auto& all = ai::aiProviders();
        for (int i = 0; i < static_cast<int>(all.size()); ++i)
        {
            const bool active = processor.getAiEndpoint() == juce::String(all[static_cast<std::size_t>(i)].endpoint);
            providers.addItem(settingsAiProvider + i, all[static_cast<std::size_t>(i)].name,
                              true, active);
        }
        menu.addSubMenu("AI Provider", providers);
        menu.addItem(settingsAiKey, "Set API Key...");
        menu.addItem(settingsAiModel, "Set AI Model...");
        menu.addItem(settingsAiEndpoint, "Set AI Endpoint...");

        menu.addSeparator();
        juce::PopupMenu look;
        const auto& schemes = equipmentThemes();
        for (int i = 0; i < static_cast<int>(schemes.size()); ++i)
        {
            const bool active = processor.getUiTheme() ==
                juce::String(schemes[static_cast<std::size_t>(i)].name);
            look.addItem(settingsTheme + i, schemes[static_cast<std::size_t>(i)].name,
                         true, active);
        }
        menu.addSubMenu("Theme", look);

        if (standaloneOptionsButton != nullptr)
        {
            menu.addSeparator();
            menu.addItem(settingsAudioMidi, "Audio/MIDI Settings...");
        }
    }

    return menu;
}

void ValisEditor::menuItemSelected(int menuItemID, int)
{
    // Provider presets set endpoint and model together. The key is left
    // alone: it belongs to the active provider, so set it next when the
    // preset needs one (the console says so when it is missing).
    const auto& presets = ai::aiProviders();
    if (menuItemID >= settingsAiProvider &&
        menuItemID < settingsAiProvider + static_cast<int>(presets.size()))
    {
        const auto& preset = presets[static_cast<std::size_t>(menuItemID - settingsAiProvider)];
        processor.setAiEndpoint(juce::String(preset.endpoint));
        processor.setAiModel(juce::String(preset.model));
        return;
    }

    // Faceplate schemes for the Controls tab.
    const auto& schemes = equipmentThemes();
    if (menuItemID >= settingsTheme &&
        menuItemID < settingsTheme + static_cast<int>(schemes.size()))
    {
        processor.setUiTheme(juce::String(schemes[static_cast<std::size_t>(menuItemID - settingsTheme)].name));
        return;
    }

    switch (menuItemID)
    {
        case fileLoad: loadCircuit(); break;
        case fileSave: saveCircuit(); break;
       #if VALIS_WITH_MCP
        case settingsMcpToggle:
            if (processor.isMcpRunning())
                processor.stopMcp();
            else if (! processor.startMcp())
                juce::AlertWindow::showMessageBoxAsync(
                    juce::MessageBoxIconType::WarningIcon, "MCP Server",
                    "Could not bind a port. Every port from the first one tried upward was in use.");
            break;
       #endif
        case settingsAutolayout:
            if (graphView != nullptr) graphView->autolayout();
            break;
        case settingsAiKey:
        {
            juce::String message = "Stored locally, never saved into a DAW project.";
            if (const auto* preset = ai::findAiProvider(processor.getAiEndpoint().toStdString());
                preset != nullptr && ! preset->keyHint.empty())
                message = "Get one at " + juce::String(preset->keyHint) + ". " + message;
            promptForAiSetting("API Key", processor.getAiApiKey(),
                               [this](const juce::String& v) { processor.setAiApiKey(v); },
                               message);
            break;
        }
        case settingsAiModel:
            promptForAiSetting("AI Model", processor.getAiModel(),
                               [this](const juce::String& v) { processor.setAiModel(v); });
            break;
        case settingsAiEndpoint:
            promptForAiSetting("AI Endpoint", processor.getAiEndpoint(),
                               [this](const juce::String& v) { processor.setAiEndpoint(v); });
            break;
        case settingsAudioMidi:
            if (auto* holder = juce::StandalonePluginHolder::getInstance())
                holder->showAudioSettingsDialog();
            break;
        default: break;
    }
}

void ValisEditor::parentHierarchyChanged()
{
    if (standaloneOptionsButton != nullptr)
        return;

    // Walk up the component tree to find the JUCE standalone Options button
    // and hide it — our Settings menu provides the same functionality.
    for (auto* c = getParentComponent(); c != nullptr; c = c->getParentComponent())
    {
        for (int i = 0; i < c->getNumChildComponents(); ++i)
        {
            if (auto* b = dynamic_cast<juce::Button*>(c->getChildComponent(i)))
            {
                if (b->getButtonText() == "Options")
                {
                    standaloneOptionsButton = b;
                    b->setVisible(false);
                    return;
                }
            }
        }
    }
}

void ValisEditor::changeListenerCallback(juce::ChangeBroadcaster*)
{
    // An agent may have loaded another file since: Save and Reload must not go on working on the one opened here.
    if (const auto current = processor.getCircuitFile(); loadedFile != juce::File{} && loadedFile.getFullPathName() != current)
    {
        loadedFile       = juce::File::isAbsolutePath(current) ? juce::File(current) : juce::File{};
        loadedFileTurtle = loadedFile.loadFileAsString();
        fileModified     = false;
    }
    if (loadedFile != juce::File{})
        fileModified = (processor.getTurtle() != loadedFileTurtle);
    updateStatusBar();
}

void ValisEditor::updateStatusBar()
{
   #if VALIS_WITH_MCP
    const bool mcpOn = processor.isMcpRunning();
    mcpLabel.setText(mcpOn ? "MCP on, port " + juce::String(processor.mcpPort()) : juce::String("MCP off"), juce::dontSendNotification);
    mcpLabel.setColour(juce::Label::textColourId, juce::Colour(mcpOn ? 0xff98c379 : 0xffabb2bf));
   #endif

    const auto diags = processor.lastDiagnostics();
    if (diags.empty())
    {
        const auto& elems = processor.circuit().elements();
        bool hasMidi  = false;
        bool hasInput = false;
        for (const auto& e : elems)
        {
            if (e.typeIri.find("/Midi") != std::string::npos)
                hasMidi = true;
            if (e.typeIri.ends_with("/Input"))
                hasInput = true;
        }

        reloadButton.setEnabled(loadedFile != juce::File{});
        keyboardButton.setEnabled(hasMidi && !hasInput);
        keyboardButton.setButtonText(keyboardVisible ? "MIDI Kbd ON" : "MIDI Kbd");

        juce::String msg;
        const auto name = circuitDisplayName();
        if (name.isNotEmpty())
        {
            msg = name;
            if (fileModified)
                msg += "*";
            msg += "  \u2014  ";
        }
        msg += "Circuit OK";
        if (hasMidi && !hasInput)
            msg += "  \u2014  Synthesizer";

        const auto textColour = fileModified ? juce::Colour(0xffe5c07b)
                                             : juce::Colour(0xff98c379);
        statusLabel.setColour(juce::Label::textColourId, textColour);
        statusLabel.setText(msg, juce::dontSendNotification);
    }
    else
    {
        reloadButton.setEnabled(loadedFile != juce::File{});
        keyboardButton.setEnabled(false);
        statusLabel.setColour(juce::Label::textColourId, juce::Colour(0xffe06c75));
        juce::String text = diags.front().toString();
        if (diags.size() > 1)
            text += "   (+" + juce::String(diags.size() - 1) + " more)";
        statusLabel.setText(text, juce::dontSendNotification);
    }
    repaint();
}

void ValisEditor::handleNoteOn(juce::MidiKeyboardState*, int, int noteNumber, float velocity)
{
    processor.injectNoteOn(noteNumber, velocity);
}

void ValisEditor::handleNoteOff(juce::MidiKeyboardState*, int, int noteNumber, float)
{
    processor.injectNoteOff(noteNumber);
}

bool ValisEditor::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    if (key == juce::KeyPress('s', juce::ModifierKeys::commandModifier, 0))
    {
        if (loadedFile != juce::File{})
        {
            const auto turtle = processor.getTurtle();
            loadedFile.replaceWithText(turtle);
            loadedFileTurtle = turtle;
            fileModified     = false;
            updateStatusBar();
        }
        else
        {
            saveCircuit();
        }
        return true;
    }
    return false;
}

void ValisEditor::reloadCircuit()
{
    if (loadedFile == juce::File{} || !loadedFile.existsAsFile())
        return;
    const auto turtle = loadedFile.loadFileAsString();
    processor.setTurtle(turtle);
    loadedFileTurtle = turtle;
    fileModified     = false;
    updateStatusBar();
}

void ValisEditor::promptForAiSetting(const juce::String& title, const juce::String& current,
                                     std::function<void(const juce::String&)> apply,
                                     const juce::String& message)
{
    auto* window = new juce::AlertWindow(title, message,
                                         juce::MessageBoxIconType::NoIcon);
    window->addTextEditor("value", current);
    window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<ValisEditor> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, apply, window](int result)
    {
        if (result != 0 && safe != nullptr)
            apply(window->getTextEditorContents("value"));
    }), true);
}

// The file's name if the editor loaded it, else the one the processor remembers from the host's
// state, else the file a circuit's header comment names ("# circuits/foo.ttl ...").
juce::String ValisEditor::circuitDisplayName() const
{
    if (loadedFile != juce::File{})
        return loadedFile.getFileName();
    if (const auto remembered = processor.getCircuitFile(); remembered.isNotEmpty())
        return juce::File(remembered).getFileName();

    const auto turtle = processor.getTurtle();
    const auto firstLine = turtle.upToFirstOccurrenceOf("\n", false, false).trim();
    if (firstLine.startsWith("#"))
        for (auto word : juce::StringArray::fromTokens(firstLine.substring(1), " \t", ""))
            if (word.endsWithIgnoreCase(".ttl"))
                return word.fromLastOccurrenceOf("/", false, false);
    return {};
}

void ValisEditor::loadCircuit()
{
    fileChooser = std::make_unique<juce::FileChooser>("Load Circuit",
                                                      circuitDialogStart(false), "*.ttl");
    fileChooser->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& chooser)
        {
            const auto f = chooser.getResult();
            if (f.existsAsFile())
            {
                const auto turtle = f.loadFileAsString();
                processor.setCircuitFile(f.getFullPathName());    // first: the circuit's files are looked for beside it
                processor.setTurtle(turtle);
                loadedFile       = f;
                loadedFileTurtle = turtle;
                fileModified     = false;
                processor.setLastCircuitDir(f.getParentDirectory().getFullPathName());
            }
        });
}

void ValisEditor::saveCircuit()
{
    fileChooser = std::make_unique<juce::FileChooser>("Save Circuit",
                                                      circuitDialogStart(true), "*.ttl");
    fileChooser->launchAsync(
        juce::FileBrowserComponent::saveMode |
        juce::FileBrowserComponent::canSelectFiles |
        juce::FileBrowserComponent::warnAboutOverwriting,
        [this](const juce::FileChooser& chooser)
        {
            auto f = chooser.getResult().withFileExtension("ttl");
            if (f.getFullPathName().isNotEmpty())
            {
                const auto turtle = processor.getTurtle();
                f.replaceWithText(turtle);
                loadedFile       = f;
                loadedFileTurtle = turtle;
                fileModified     = false;
                processor.setCircuitFile(f.getFullPathName());
                processor.setLastCircuitDir(f.getParentDirectory().getFullPathName());
                updateStatusBar();
            }
        });
}

juce::File ValisEditor::circuitDialogStart(bool forSave) const
{
    // Prefer the active file so Save suggests its name in its own folder.
    if (loadedFile != juce::File{})
        return forSave ? loadedFile : loadedFile.getParentDirectory();

    const juce::File remembered(processor.getLastCircuitDir());
    if (remembered != juce::File{} && remembered.isDirectory())
        return remembered;

    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
}

}  // namespace valis
