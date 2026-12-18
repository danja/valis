// src/ops/SongTransmission.cpp
#include "valis/SongTransmission.h"

#include "valis/DownspoutPlugin.h"
#include "valis/PluginState.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cstdlib>

namespace valis {

namespace {

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [key, value] : fields)
        o->setProperty(key, value);
    return juce::var(o);
}

juce::var audioLink(const std::string& from, const std::string& to, int fromPort, int toPort)
{
    return object({ { "from", juce::String(from) }, { "to", juce::String(to) }, { "kind", "audio" },
                    { "fromPort", fromPort }, { "toPort", toPort } });
}

std::string environment(const char* name, const std::string& otherwise)
{
    const char* value = std::getenv(name);
    return value != nullptr && *value != '\0' ? std::string(value) : otherwise;
}

std::string home()
{
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName().toStdString();
}

// The part's MIDI file as Transmission's notes, in beats from the start. Notes past `lengthBeats` are left out and
// those that run past it are shortened, since a clip holds its notes.
bool readNotes(const std::string& path, double lengthBeats, juce::Array<juce::var>& notes, std::string& error)
{
    juce::FileInputStream in{juce::File(juce::String(path))};
    juce::MidiFile file;
    if (! in.openedOk() || ! file.readFrom(in))
    {
        error = "could not read the MIDI file " + path;
        return false;
    }
    const int ticksPerBeat = file.getTimeFormat();
    if (ticksPerBeat <= 0)
    {
        error = path + " counts time in SMPTE frames, not beats";
        return false;
    }
    for (int t = 0; t < file.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence track(*file.getTrack(t));
        track.updateMatchedPairs();
        for (int e = 0; e < track.getNumEvents(); ++e)
        {
            const auto* event = track.getEventPointer(e);
            if (! event->message.isNoteOn())
                continue;
            const double start = event->message.getTimeStamp() / ticksPerBeat;
            if (start >= lengthBeats)
                continue;
            const double end = event->noteOffObject != nullptr
                ? event->noteOffObject->message.getTimeStamp() / ticksPerBeat : start + 0.25;
            const double duration = std::min(std::max(end - start, 1.0 / 64.0), lengthBeats - start);
            notes.add(object({ { "startBeat", start }, { "durationBeats", duration },
                               { "pitch", event->message.getNoteNumber() },
                               { "velocity", std::max<int>(1, event->message.getVelocity()) },
                               { "channel", event->message.getChannel() - 1 } }));
        }
    }
    return true;
}

} // namespace

TransmissionResult renderPluginParts(const Song& song, const std::string& songDirectory, const std::string& wavDirectory,
                                     const TransmissionOptions& options)
{
    TransmissionResult result;
    const auto inSong = [&](const std::string& p) { return p.empty() || p.front() == '/' ? p : songDirectory + "/" + p; };
    const auto transmission = ! options.transmission.empty() ? options.transmission
                                                              : environment("TRANSMISSION_DIR", home() + "/github/transmission");
    const auto addon = ! options.nativeAddon.empty() ? options.nativeAddon : environment("TRANSMISSION_NATIVE_ADDON", {});
    const auto vst3 = ! options.vst3Directory.empty() ? options.vst3Directory : home() + "/.vst3";
    const auto catalog = options.catalogPath.empty() ? defaultDownspoutCatalog() : options.catalogPath;
    const double lengthBeats = song.renderSeconds() * song.tempo / 60.0;
    const auto renderer = transmission + "/scripts/render-project.js";
    if (options.render && ! juce::File(juce::String(renderer)).existsAsFile())
    {
        result.error = "Transmission's renderer is not at " + renderer + " (set TRANSMISSION_DIR)";
        return result;
    }

    for (const auto& part : song.stems)
    {
        if (part.isReturn || part.plugin.empty())
            continue;
        if (! options.only.empty() && std::find(options.only.begin(), options.only.end(), part.name) == options.only.end())
            continue;
        const auto fail = [&](const std::string& why) { result.error = "part " + part.name + ": " + why; return result; };

        std::vector<PluginSetting> settings;
        for (auto s : part.pluginSettings)
        {
            if (s.fromFile)
            {
                const juce::File file{juce::String(inSong(s.value))};
                if (! file.existsAsFile())
                    return fail("takes " + s.name + " from " + inSong(s.value) + ", which is not there");
                s.value = file.loadFileAsString().trimEnd().toStdString();
                s.fromFile = false;
            }
            settings.push_back(s);
        }
        const auto fx = downspoutFx(catalog, part.plugin, settings);
        if (! fx.ok)
            return fail(fx.error);
        // A generator plays MIDI, not sound: the part's circuit is then the instrument it plays.
        if (fx.generator && part.circuit.empty())
            return fail(part.plugin + " plays MIDI, not sound: give the part a val:circuit for it to play");
        if (! fx.generator && fx.audioOutputs == 0)
            return fail(part.plugin + " plays no audio");

        TransmissionPart done;
        done.name = part.name;
        juce::Array<juce::var> nodes, connections, clips, notes;
        const auto bundle = juce::String(vst3 + "/" + fx.bundle);
        if (! juce::File(bundle).isDirectory())
            return fail(fx.bundle + " is not installed in " + vst3);
        nodes.add(object({ { "id", "plugin" }, { "type", "VST3Plugin" },
                           { "ports", object({ { "audioInputs", fx.audioInputs }, { "audioOutputs", fx.audioOutputs },
                                               { "midiInputs", fx.midiInput ? 1 : 0 },
                                               { "midiOutputs", fx.generator ? 1 : 0 } }) },
                           { "settings", object({ { "pluginPath", bundle } }) },
                           { "state", object({ { "component", juce::String(base64(fx.state)) } }) } }));
        nodes.add(object({ { "id", "output" }, { "type", "AudioOutput" }, { "ports", object({ { "audioInputs", 2 } }) } }));

        // The plugin's first two outputs, or its one output to both sides, through the circuit if there is one.
        std::string last = "plugin";
        if (! part.circuit.empty())
        {
            const auto turtle = juce::File(juce::String(inSong(part.circuit))).loadFileAsString().toStdString();
            if (turtle.empty())
                return fail("could not read its circuit " + inSong(part.circuit));
            const auto valis = juce::String(vst3 + "/Valis.vst3");
            if (! juce::File(valis).isDirectory())
                return fail("its circuit needs the Valis plugin, which is not installed in " + vst3);
            nodes.add(object({ { "id", "circuit" }, { "type", "VST3Plugin" },
                               { "ports", object({ { "audioInputs", 2 }, { "audioOutputs", 2 }, { "midiInputs", 1 } }) },
                               { "settings", object({ { "pluginPath", valis } }) },
                               { "state", object({ { "component", juce::String(base64(valisComponentState(turtle, 0))) } }) } }));
            if (fx.generator)
                connections.add(object({ { "from", "plugin" }, { "to", "circuit" }, { "kind", "midi" },
                                         { "fromPort", 0 }, { "toPort", 0 } }));
            else
                for (int side = 0; side < 2; ++side)
                    connections.add(audioLink("plugin", "circuit", std::min(side, fx.audioOutputs - 1), side));
            last = "circuit";
        }
        for (int side = 0; side < 2; ++side)
            connections.add(audioLink(last, "output", last == "plugin" ? std::min(side, fx.audioOutputs - 1) : side, side));

        // A generator's notes are written to the part's MIDI file (midi/<part>.mid if it names none), not played into it.
        const auto midi = inSong(part.midi);
        if (fx.generator)
            done.midiPath = part.midi.empty() ? songDirectory + "/midi/" + part.name + ".mid" : midi;
        else if (! part.midi.empty() && juce::File(juce::String(midi)).existsAsFile())
        {
            if (! fx.midiInput)
                return fail(part.plugin + " takes no MIDI, but the part names " + midi);
            std::string error;
            if (! readNotes(midi, lengthBeats, notes, error))
                return fail(error);
            done.notes = notes.size();
            clips.add(object({ { "id", "part" }, { "targetNodeId", "plugin" }, { "startBeat", 0 },
                               { "lengthBeats", lengthBeats }, { "notes", notes } }));
        }

        const auto project = object({
            { "id", juce::String("http://purl.org/stuff/transmissions/valis/" + part.name) },
            { "nodes", nodes }, { "connections", connections },
            { "transport", object({ { "sampleRate", 48000 },
                                    { "tempoMap", juce::Array<juce::var>{ object({ { "beat", 0 }, { "bpm", song.tempo } }) } },
                                    { "positionBeats", 0 }, { "loop", juce::var() } }) },
            { "arrangement", object({ { "lengthBeats", lengthBeats }, { "midiClips", clips }, { "gainLanes", juce::Array<juce::var>() } }) } });

        const juce::File projectFile{juce::String(songDirectory + "/transmission/" + part.name + ".json")};
        if (! projectFile.getParentDirectory().createDirectory()
            || ! projectFile.replaceWithText(juce::JSON::toString(project) + "\n"))
            return fail("could not write " + projectFile.getFullPathName().toStdString());
        done.projectPath = projectFile.getFullPathName().toStdString();

        if (options.render)
        {
            juce::File(juce::String(wavDirectory)).createDirectory();
            const auto wav = wavDirectory + "/" + part.name + ".wav";
            juce::StringArray command{ "node", juce::String(renderer), juce::String(done.projectPath), juce::String(wav),
                                       "--beats", juce::String(lengthBeats, 6) };
            if (! addon.empty())
                command.addArray({ "--native-addon", juce::String(addon) });
            if (! done.midiPath.empty())
                command.addArray({ "--midi-out", juce::String(done.midiPath), "--midi-node", "plugin" });
            juce::ChildProcess child;
            if (! child.start(command, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
                return fail("could not run node");
            const auto output = child.readAllProcessOutput();
            child.waitForProcessToFinish(-1);
            if (child.getExitCode() != 0)
                return fail("Transmission did not render it: " + output.trim().toStdString());
            // The renderer prints one JSON line last; the plugins may print before it.
            juce::var reply;
            for (const auto& line : juce::StringArray::fromLines(output))
                if (line.startsWith("{\"outputPath\""))
                    reply = juce::JSON::parse(line);
            done.wavPath = wav;
            done.peak = static_cast<double>(reply.getProperty("peak", 0.0));
            if (! done.midiPath.empty())
                done.midiEvents = static_cast<int>(reply.getProperty("midiEvents", 0));
        }
        result.parts.push_back(done);
    }
    if (result.parts.empty())
    {
        result.error = options.only.empty() ? "no part is played by a plugin (val:plugin)" : "no plugin part matches --only";
        return result;
    }
    result.ok = true;
    return result;
}

} // namespace valis
