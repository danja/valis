// tests/ops/SongTransmissionTest.cpp
//
// The Transmission project written for a part a Downspout plugin plays: the plugin set up from the part's settings,
// the part's notes in beats, the part's circuit after it as the Valis plugin with the circuit in its saved state, and
// the refusals. Rendering needs Transmission and the plugins, so it is not run here: these tests write projects only.

#include "valis/DownspoutPlugin.h"
#include "valis/PluginState.h"
#include "valis/Song.h"
#include "valis/SongTransmission.h"
#include "valis/TurtleStore.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

using namespace valis;

namespace {

const char* kCatalog = R"json({"plugins": [{
  "id": "sam", "bundle": "sam.vst3",
  "reaper": {"fx_name": "VST3i: Sam (danja)", "vst3_class_id": "2046504473616C63766D615370536E44", "reaper_plugin_id": "1013446258"},
  "ports": {"audio_in": 0, "sidechain_in": 0, "audio_out": 2, "midi_in": true},
  "state": {"text": {"default": "Hello world."}},
  "parameters": [
    {"index": 0, "symbol": "mode", "output": false, "trigger": false, "integer": true, "toggle": false, "minimum": 0, "maximum": 1,
     "values": [{"value": 0, "label": "Keys"}, {"value": 1, "label": "Transport"}]}]
}, {
  "id": "spray", "bundle": "spray.vst3",
  "reaper": {"fx_name": "VST3i: Spray (danja)", "vst3_class_id": "2046504473616C63766D615370536E45", "reaper_plugin_id": "1013446259"},
  "roles": ["MidiGenerator"],
  "ports": {"audio_in": 0, "sidechain_in": 0, "audio_out": 2, "midi_in": false, "midi_out": true},
  "parameters": [
    {"index": 0, "symbol": "seed", "output": false, "trigger": false, "integer": true, "toggle": false, "minimum": 0,
     "maximum": 65535, "default": 7},
    {"index": 1, "symbol": "root_note", "output": false, "trigger": false, "integer": true, "toggle": false, "minimum": 0,
     "maximum": 127, "default": 36},
    {"index": 2, "symbol": "scale", "output": false, "trigger": false, "integer": true, "toggle": false, "minimum": 0,
     "maximum": 3, "default": 0, "values": [{"value": 0, "label": "Major"}, {"value": 1, "label": "Ionian #5"},
     {"value": 2, "label": "Minor"}, {"value": 3, "label": "Dorian"}]}]
}]})json";

std::string decode(const juce::var& text)
{
    juce::MemoryOutputStream out;
    const bool decoded = juce::Base64::convertFromBase64(out, text.toString());
    assert(decoded);
    return std::string(static_cast<const char*>(out.getData()), out.getDataSize());
}

juce::var node(const juce::var& project, const char* id)
{
    for (const auto& n : *project["nodes"].getArray())
        if (n["id"].toString() == id)
            return n;
    return {};
}

Song readSong(const char* text)
{
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> errors;
    const bool parsed = store.parse(text, "urn:test:transmission", errors);
    assert(parsed);
    Song song;
    std::vector<Diagnostic> diagnostics;
    const bool read = Song::read(store, song, diagnostics);
    assert(read);
    return song;
}

} // namespace

int main()
{
    // The saved state of Valis: JUCE's "VC2!" block, the XML's length, the XML, then the private data.
    {
        const auto state = valisComponentState("# a <circuit> & \"quoted\"\n", 0);
        assert(state.compare(0, 4, "VC2!") == 0);
        std::uint32_t length = 0;
        for (int k = 3; k >= 0; --k)
            length = length << 8 | static_cast<unsigned char>(state[4 + static_cast<std::size_t>(k)]);
        assert(state.size() == 8 + length + 61);
        const auto xml = state.substr(8, length);
        assert(xml.find("turtle=\"# a &lt;circuit&gt; &amp; &quot;quoted&quot;&#10;\"") != std::string::npos);
        assert(xml.find("mcpEnabled=\"0\"") != std::string::npos);
        assert(xml.substr(xml.size() - 8) == "</VALIS>");
        assert(state.substr(state.size() - 15) == "JUCEPrivateData");
        assert(valisComponentState("x", 7680).find("mcpEnabled=\"1\" mcpPort=\"7680\"") != std::string::npos);

        assert(base64("Man") == "TWFu" && base64("Ma") == "TWE=" && base64("M") == "TQ==" && base64("") == "");
    }

    const auto directory = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("valis-song-transmission-test");
    directory.deleteRecursively();
    directory.createDirectory();
    const auto root = directory.getFullPathName().toStdString();
    directory.getChildFile("catalog.json").replaceWithText(kCatalog);
    directory.getChildFile("voice.txt").replaceWithText("Ring a ring o roses\n", false, false, "\n");
    directory.getChildFile("x.ttl").replaceWithText("# the circuit\n", false, false, "\n");
    for (const char* bundle : { "plugins/sam.vst3", "plugins/Valis.vst3", "plugins/spray.vst3" })
        directory.getChildFile(bundle).createDirectory();

    // Two notes: one on beat 1 for a beat, one starting past the end of the song, which is left out.
    {
        juce::MidiMessageSequence track;
        track.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 480);
        track.addEvent(juce::MidiMessage::noteOff(1, 60), 960);
        track.addEvent(juce::MidiMessage::noteOn(2, 62, static_cast<juce::uint8>(90)), 480 * 400);
        track.addEvent(juce::MidiMessage::noteOff(2, 62), 480 * 401);
        juce::MidiFile file;
        file.setTicksPerQuarterNote(480);
        file.addTrack(track);
        juce::FileOutputStream out(directory.getChildFile("voice.mid"));
        file.writeTo(out);
    }

    const auto song = readSong(R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:transmission#> .
:s a val:Song ; val:title "Voice" ; val:tempo 120 ; val:hasSection :a ; val:hasPart :voice , :bare , :kit .
:a a val:Section ; val:index 1 ; val:bars 2 .
:voice a val:Part ; val:index 1 ; val:plugin "sam" ; val:circuit "x.ttl" ; val:midi "voice.mid" ;
    val:pluginSetting "mode=Transport" ; val:pluginSettingFile "text=voice.txt" .
:bare a val:Part ; val:index 2 ; val:plugin "sam" .
:kit a val:Part ; val:index 3 ; val:circuit "x.ttl" .
)");

    TransmissionOptions options;
    options.render = false;
    options.catalogPath = root + "/catalog.json";
    options.vst3Directory = root + "/plugins";
    const auto written = renderPluginParts(song, root, root + "/wavs", options);
    if (! written.ok)
        std::printf("  %s\n", written.error.c_str());
    assert(written.ok && written.parts.size() == 2);    // the circuit part is Valis's own to render
    assert(written.parts[0].name == "voice" && written.parts[0].notes == 1 && written.parts[0].wavPath.empty());
    assert(! directory.getChildFile("wavs").exists());

    const auto project = juce::JSON::parse(juce::File(juce::String(written.parts[0].projectPath)));
    assert(written.parts[0].projectPath == root + "/transmission/voice.json");

    // The plugin, set up from the part's settings as DPF's state text.
    const auto plugin = node(project, "plugin");
    assert(plugin["type"].toString() == "VST3Plugin" && plugin["settings"]["pluginPath"].toString() == juce::String(root + "/plugins/sam.vst3"));
    assert(static_cast<int>(plugin["ports"]["audioOutputs"]) == 2 && static_cast<int>(plugin["ports"]["midiInputs"]) == 1);
    const auto dpf = decode(plugin["state"]["component"]);
    assert(dpf.find(std::string("__dpf_state_begin__\0text\0Ring a ring o roses\0", 41)) == 0);
    assert(dpf.find(std::string("mode\0" "1\0", 7)) != std::string::npos);

    // The circuit after it: Valis holding the circuit, with no MCP server, between the plugin and the output.
    const auto circuit = node(project, "circuit");
    assert(circuit["settings"]["pluginPath"].toString() == juce::String(root + "/plugins/Valis.vst3"));
    const auto valis = decode(circuit["state"]["component"]);
    assert(valis.compare(0, 4, "VC2!") == 0 && valis.find("turtle=\"# the circuit&#10;\"") != std::string::npos);
    assert(valis.find("mcpEnabled=\"0\"") != std::string::npos);
    juce::StringArray links;
    for (const auto& c : *project["connections"].getArray())
        links.add(c["from"].toString() + ">" + c["to"].toString() + ":" + c["fromPort"].toString() + c["toPort"].toString());
    assert(links.joinIntoString(" ") == "plugin>circuit:00 plugin>circuit:11 circuit>output:00 circuit>output:11");

    // The notes in beats, the clip the length of the song with its tail, at the song's tempo.
    const double lengthBeats = song.renderSeconds() * 2.0;
    assert(std::fabs(static_cast<double>(project["arrangement"]["lengthBeats"]) - lengthBeats) < 1e-9);
    const auto clip = project["arrangement"]["midiClips"][0];
    assert(clip["targetNodeId"].toString() == "plugin" && clip["notes"].size() == 1);
    const auto note = clip["notes"][0];
    assert(static_cast<double>(note["startBeat"]) == 1.0 && static_cast<double>(note["durationBeats"]) == 1.0);
    assert(static_cast<int>(note["pitch"]) == 60 && static_cast<int>(note["velocity"]) == 100 && static_cast<int>(note["channel"]) == 0);
    assert(static_cast<double>(project["transport"]["tempoMap"][0]["bpm"]) == 120.0);

    // A part with no circuit goes straight to the output, and with no MIDI file has no clip.
    const auto bare = juce::JSON::parse(juce::File(juce::String(written.parts[1].projectPath)));
    assert(node(bare, "circuit").isVoid() && bare["arrangement"]["midiClips"].size() == 0);
    assert(bare["connections"][0]["to"].toString() == "output");

    // Refusals, each naming why.
    const auto fails = [&](TransmissionOptions o, const Song& s, const char* why)
    {
        const auto r = renderPluginParts(s, root, root + "/wavs", o);
        if (r.ok || r.error.find(why) == std::string::npos)
            std::printf("  expected \"%s\", got \"%s\"\n", why, r.error.c_str());
        return ! r.ok && r.error.find(why) != std::string::npos;
    };
    auto only = options;
    only.only = { "kit" };
    assert(fails(only, song, "no plugin part matches --only"));
    auto elsewhere = options;
    elsewhere.vst3Directory = root + "/nowhere";
    assert(fails(elsewhere, song, "part voice: sam.vst3 is not installed in"));
    auto noTransmission = options;
    noTransmission.render = true;
    noTransmission.transmission = root + "/no-transmission";
    assert(fails(noTransmission, song, "set TRANSMISSION_DIR"));
    const auto generator = readSong(R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:transmission#> .
:s a val:Song ; val:title "Gen" ; val:tempo 120 ; val:hasSection :a ; val:hasPart :g , :h .
:a a val:Section ; val:index 1 ; val:bars 2 .
:g a val:Part ; val:index 1 ; val:plugin "spray" .
:h a val:Part ; val:index 2 ; val:plugin "spray" ; val:circuit "x.ttl" .
)");
    // A generator plays MIDI, not sound: alone it is refused, and with a circuit the circuit plays its MIDI.
    auto onlyG = options;
    onlyG.only = { "g" };
    assert(fails(onlyG, generator, "give the part a val:circuit"));
    auto onlyH = options;
    onlyH.only = { "h" };
    const auto played = renderPluginParts(generator, root, root + "/wavs", onlyH);
    if (! played.ok) std::printf("  %s\n", played.error.c_str());
    assert(played.ok && played.parts.size() == 1);
    const auto gen = juce::JSON::parse(juce::File(juce::String(played.parts[0].projectPath)));
    assert(static_cast<int>(node(gen, "plugin")["ports"]["midiOutputs"]) == 1);
    assert(played.parts[0].midiPath == root + "/midi/h.mid" && gen["arrangement"]["midiClips"].size() == 0);
    juce::StringArray genLinks;
    for (const auto& c : *gen["connections"].getArray())
        genLinks.add(c["from"].toString() + ">" + c["to"].toString() + ":" + c["kind"].toString());
    assert(genLinks.joinIntoString(" ") == "plugin>circuit:midi circuit>output:audio circuit>output:audio");

    // Takes: take 1 is the part as written (the plugin's default seed here), the others count up from it, each in
    // takes/ with its own MIDI file, and the part's own project and MIDI file are left alone.
    auto takes = onlyH;
    takes.takes = 3;
    juce::File(juce::String(root + "/transmission/h.json")).deleteFile();
    const auto taken = renderPluginParts(generator, root, root + "/wavs", takes);
    if (! taken.ok) std::printf("  %s\n", taken.error.c_str());
    assert(taken.ok && taken.parts.size() == 3);
    for (int t = 0; t < 3; ++t)
    {
        const auto& part = taken.parts[static_cast<std::size_t>(t)];
        const auto n = std::to_string(t + 1);
        assert(part.take == t + 1 && part.setting == "seed=" + std::to_string(7 + t));
        assert(part.projectPath == root + "/takes/h-" + n + ".json" && part.midiPath == root + "/takes/h-" + n + ".mid");
        const auto project = juce::JSON::parse(juce::File(juce::String(part.projectPath)));
        const auto state = decode(node(project, "plugin")["state"]["component"]);
        assert(state.find(std::string("seed") + '\0' + std::to_string(7 + t) + '\0') != std::string::npos);
    }
    assert(! juce::File(juce::String(root + "/transmission/h.json")).exists());

    // A seed the part sets is take 1's, and the count wraps at the parameter's maximum.
    const auto seeded = readSong(R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:transmission#> .
:s a val:Song ; val:title "Gen" ; val:tempo 120 ; val:hasSection :a ; val:hasPart :h .
:a a val:Section ; val:index 1 ; val:bars 2 .
:h a val:Part ; val:index 1 ; val:plugin "spray" ; val:circuit "x.ttl" ; val:pluginSetting "seed=65535" .
)");
    auto two = takes;
    two.takes = 2;
    const auto wrapped = renderPluginParts(seeded, root, root + "/wavs", two);
    assert(wrapped.ok && wrapped.parts.size() == 2);
    assert(wrapped.parts[0].setting == "seed=65535" && wrapped.parts[1].setting == "seed=0");

    // A plugin with no seed would give the same take every time.
    auto samTakes = options;
    samTakes.only = { "voice" };
    samTakes.takes = 2;
    assert(fails(samTakes, song, "has no seed parameter"));

    // The song's key. Scale names as plugins spell them come to one canonical name each.
    assert(canonicalScale("Nat Min") == "minor" && canonicalScale("Minor") == "minor" && canonicalScale("aeolian") == "minor");
    assert(canonicalScale("Pent Minor") == "pentMinor" && canonicalScale("minor pentatonic") == "pentMinor");
    assert(canonicalScale("Ionian #5") == "ionianSharp5" && canonicalScale("Ionian") == "major");
    assert(canonicalScale("Half-Whole Dim") == "halfWholeDiminished" && canonicalScale("W-H Dim") == "wholeHalfDiminished");
    assert(canonicalScale("Phryg Dom") == "phrygianDominant" && canonicalScale("Pentatonic") == "pentatonic");
    assert(canonicalScale("Penta Min") == "pentMinor" && canonicalScale("Half-Wh Dim") == "halfWholeDiminished");
    assert(canonicalScale("Wh-Half Dim") == "wholeHalfDiminished" && canonicalScale("Triad Maj") == "triadMajor");
    assert(canonicalScale("Neapolitan Min") == "neapolitanMinor");
    assert(canonicalScale("Lydian Augmented").empty());
    int tonic = -1;
    std::string scale, why;
    assert(parseTonality("D minor", tonic, scale, why) && tonic == 2 && scale == "minor");
    assert(parseTonality("F# dorian", tonic, scale, why) && tonic == 6 && scale == "dorian");
    assert(parseTonality("Bb harmonic minor", tonic, scale, why) && tonic == 10 && scale == "harmonicMinor");
    assert(parseTonality("Cb major", tonic, scale, why) && tonic == 11);
    assert(! parseTonality("H minor", tonic, scale, why) && why.find("note name") != std::string::npos);
    assert(! parseTonality("D weird", tonic, scale, why) && why.find("\"weird\" is not a scale") != std::string::npos);

    // A MIDI-note root moves to the nearest note of the tonic (the lower on a tie), a pitch-class root takes it, and the
    // scale is the value whose label names it.
    DownspoutFx bass;
    bass.rootParameter = "root_note"; bass.rootMinimum = 0; bass.rootMaximum = 127; bass.rootDefault = 36;
    bass.scaleParameter = "scale";
    bass.scaleValues = { { 0, "Chrom" }, { 1, "Major" }, { 2, "Nat Min" }, { 3, "Dorian" } };
    std::string missing;
    auto set = keySettings(bass, 2, "minor", missing);
    assert(missing.empty() && set.size() == 2 && set[0].value == "38" && set[1].name == "scale" && set[1].value == "2");
    assert(keySettings(bass, 10, "major", missing)[0].value == "34");    // B flat: 34 is 2 below 36, 46 is 10 above
    assert(keySettings(bass, 6, "major", missing)[0].value == "30");     // F#: 30 and 42 are both 6 away
    bass.rootDefault = 126;
    assert(keySettings(bass, 11, "major", missing)[0].value == "119");   // 131 is out of range
    set = keySettings(bass, 2, "blues", missing);
    assert(set.size() == 1 && missing == "it has no blues scale");
    bass.quantizeParameter = "quantize";
    set = keySettings(bass, 2, "minor", missing);
    assert(set.size() == 3 && set[2].name == "quantize" && set[2].value == "1");
    assert(keySettings(bass, 2, "blues", missing).size() == 1);     // no scale set, so nothing to snap to
    DownspoutFx atlas;
    atlas.rootParameter = "root"; atlas.rootMaximum = 11;
    set = keySettings(atlas, 9, "minor", missing);
    assert(set.size() == 1 && set[0].value == "9" && missing == "the catalog names none of its scales");

    // In a song: each plugin part is set to the key, except what the part sets itself.
    const auto keyed = readSong(R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:transmission#> .
:s a val:Song ; val:title "Gen" ; val:tempo 120 ; val:tonality "D minor" ; val:hasSection :a ; val:hasPart :h , :k .
:a a val:Section ; val:index 1 ; val:bars 2 .
:h a val:Part ; val:index 1 ; val:plugin "spray" ; val:circuit "x.ttl" .
:k a val:Part ; val:index 2 ; val:plugin "spray" ; val:circuit "x.ttl" ; val:pluginSetting "scale=Dorian" .
)");
    auto both = options;
    both.only = {};
    const auto inKey = renderPluginParts(keyed, root, root + "/wavs", both);
    if (! inKey.ok) std::printf("  %s\n", inKey.error.c_str());
    assert(inKey.ok && inKey.parts.size() == 2);
    assert(inKey.parts[0].key == "root_note=38 scale=2" && inKey.parts[0].keyMissing.empty());
    assert(inKey.parts[1].key == "root_note=38");
    const auto keyState = [&](std::size_t i) {
        return decode(node(juce::JSON::parse(juce::File(juce::String(inKey.parts[i].projectPath))), "plugin")["state"]["component"]);
    };
    assert(keyState(0).find(std::string("root_note") + '\0' + "38" + '\0' + "scale" + '\0' + "2" + '\0') != std::string::npos);
    assert(keyState(1).find(std::string("scale") + '\0' + "3" + '\0') != std::string::npos);
    // With no val:tonality nothing is added.
    const auto unkeyed = renderPluginParts(seeded, root, root + "/wavs", options);
    assert(unkeyed.ok && unkeyed.parts.size() == 1 && unkeyed.parts[0].key.empty());

    directory.deleteRecursively();
    std::puts("SongTransmissionTest passed");
    return 0;
}
