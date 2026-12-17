// tests/ops/SongReaperTest.cpp
//
// The Reaper project written from a song: a track for each stem that has a wav, volumes that keep the mix's balance with
// the loudest at 0 dB, the pan and the tempo from the song, and no replacing a project that exists.

#include "valis/AudioFile.h"
#include "valis/Song.h"
#include "valis/SongReaper.h"
#include "valis/TurtleStore.h"

#include <juce_core/juce_core.h>

#include <cassert>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <string>

using namespace valis;

namespace {

constexpr double kRate = 48000.0;

StereoAudio sine(double amplitude)
{
    StereoAudio audio;
    audio.sampleRate = kRate;
    audio.left.resize(static_cast<std::size_t>(4.0 * kRate));
    for (std::size_t i = 0; i < audio.left.size(); ++i)
        audio.left[i] = static_cast<float>(amplitude * std::sin(2.0 * 3.14159265358979 * 300.0 * static_cast<double>(i) / kRate));
    audio.right = audio.left;
    return audio;
}

// The bytes of the state under the <VST> line that starts at `at` in a project.
std::string chunkAt(const std::string& body, std::size_t at)
{
    const auto first = body.find('\n', at) + 1;
    const auto last = body.find("      >", first);
    static const std::string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string raw;
    std::uint32_t group = 0;
    int bits = 0;
    for (auto i = first; i < last; ++i)
    {
        const char c = body[i];
        if (c == ' ' || c == '\n' || c == '\r') continue;
        if (c == '=') break;
        const auto v = alphabet.find(c);
        assert(v != std::string::npos);
        group = group << 6 | static_cast<std::uint32_t>(v);
        bits += 6;
        if (bits >= 8) { bits -= 8; raw += static_cast<char>((group >> bits) & 0xff); }
    }
    return raw;
}

std::uint32_t wordAt(const std::string& raw, std::size_t o)
{
    std::uint32_t v = 0;
    for (int k = 3; k >= 0; --k)
        v = v << 8 | static_cast<unsigned char>(raw[o + static_cast<std::size_t>(k)]);
    return v;
}

// A catalog with one plugin, shaped like the one the downspout repository generates.
const char* kCatalog = R"json({"plugins": [{
  "id": "sam", "bundle": "sam.vst3",
  "reaper": {"fx_name": "VST3i: Sam (danja)", "vst3_class_id": "2046504473616C63766D615370536E44", "reaper_plugin_id": "1013446258"},
  "ports": {"audio_in": 0, "sidechain_in": 0, "audio_out": 2},
  "state": {"text": {"default": "Hello world."}},
  "parameters": [
    {"index": 0, "symbol": "mode", "output": false, "trigger": false, "integer": true, "toggle": false, "minimum": 0, "maximum": 1,
     "values": [{"value": 0, "label": "Keys"}, {"value": 1, "label": "Transport"}]},
    {"index": 1, "symbol": "speed", "output": false, "trigger": false, "integer": false, "toggle": false, "minimum": 0.25, "maximum": 4},
    {"index": 2, "symbol": "word", "output": true, "trigger": false, "integer": true, "toggle": false, "minimum": 0, "maximum": 512}]
}]})json";

} // namespace

int main()
{
    const auto directory = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("valis-song-reaper-test");
    directory.deleteRecursively();
    directory.createDirectory();
    const auto root = directory.getFullPathName().toStdString();

    const char* text = R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:reaper#> .
:s a val:Song ; val:title "Reaper Test" ; val:tempo 90 ; val:beatsPerBar 3 ; val:hasSection :a ;
    val:hasPart :loud , :quiet , :gone , :dry .
:a a val:Section ; val:index 1 ; val:bars 2 .
:loud  a val:Part ; val:index 1 ; val:circuit "x.ttl" ; val:level -20 ; val:pan -0.5 .
:quiet a val:Part ; val:index 2 ; val:circuit "x.ttl" ; val:level -26 ; val:pan 0.25 .
:gone  a val:Part ; val:index 3 ; val:circuit "x.ttl" .
:dry   a val:Part ; val:index 4 ; val:circuit "x.ttl" ; val:level -30 ; val:silent true .
)";
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> errors;
    const bool parsed = store.parse(text, "urn:test:reaper", errors);
    assert(parsed);
    Song song;
    std::vector<Diagnostic> diagnostics;
    const bool read = Song::read(store, song, diagnostics);
    assert(read);

    // The same signal in each, so the gains differ by exactly the difference of the levels.
    std::string error;
    for (const char* name : {"loud", "quiet", "dry"})
    {
        const bool written = writeWavFile(root + "/wavs/" + name + ".wav", sine(0.2), error);
        assert(written);
    }

    const auto project = root + "/test.rpp";
    const auto result = writeReaperProject(song, root + "/wavs", project, false);
    if (! result.ok)
        std::printf("  %s\n", result.error.c_str());
    assert(result.ok && result.tracks.size() == 3);
    assert(result.missing.size() == 1 && result.missing[0] == "gone");

    // loud is at -20, quiet at -26, dry at -30, from one signal: 0, -6 and -10 dB below the loudest
    assert(result.tracks[0].name == "loud" && std::abs(result.tracks[0].volumeDb) < 1.0e-9);
    assert(std::abs(result.tracks[1].volumeDb + 6.0) < 1.0e-6 && std::abs(result.tracks[2].volumeDb + 10.0) < 1.0e-6);
    assert(result.tracks[2].muted && ! result.tracks[0].muted);
    assert(std::abs(result.tracks[0].seconds - 4.0) < 1.0e-6);

    const auto body = juce::File(juce::String(project)).loadFileAsString().toStdString();
    assert(body.find("TEMPO 90 3 4") != std::string::npos);
    assert(body.find("SAMPLERATE 48000") != std::string::npos);
    assert(body.find("NAME \"quiet\"") != std::string::npos && body.find("VOLPAN 0.501187 0.25") != std::string::npos);
    assert(body.find("VOLPAN 1 -0.5") != std::string::npos);
    assert(body.find("MUTESOLO 1 0 0") != std::string::npos);
    assert(body.find("FILE \"" + root + "/wavs/loud.wav\"") != std::string::npos);
    assert(body.find("gone") == std::string::npos);

    // A project that exists is not replaced, unless asked.
    const auto again = writeReaperProject(song, root + "/wavs", project, false);
    assert(! again.ok && again.error.find("not replaced") != std::string::npos);
    assert(writeReaperProject(song, root + "/wavs", project, true).ok);

    // MIDI mode: a track for each part that has a MIDI file, holding that file; volumes still come from the stems
    for (const char* name : {"loud", "quiet"})
        directory.getChildFile("midi").getChildFile(juce::String(name) + ".mid").create();      // only its existence matters here
    const auto midiProject = root + "/midi-test.rpp";

    // The circuit is read from the song's directory; a part whose circuit is missing is an error.
    const auto missingCircuit = writeReaperProject(song, root + "/wavs", midiProject, false, true, root);
    assert(! missingCircuit.ok && missingCircuit.error.find("circuit of part loud") != std::string::npos);
    directory.getChildFile("x.ttl").replaceWithText("# a <circuit> & \"quoted\"\n", false, false, "\n");
    const auto midi = writeReaperProject(song, root + "/wavs", midiProject, false, true, root);
    if (! midi.ok)
        std::printf("  %s\n", midi.error.c_str());
    assert(midi.ok && midi.tracks.size() == 2);                              // dry and gone have no MIDI file
    assert(midi.missing.size() == 2);
    assert(midi.tracks[0].midiPath == root + "/midi/loud.mid" && midi.tracks[0].circuit == "x.ttl");
    assert(std::abs(midi.tracks[1].volumeDb + 6.0) < 1.0e-6);
    const auto midiBody = juce::File(juce::String(midiProject)).loadFileAsString().toStdString();
    assert(midiBody.find("<SOURCE MIDI") != std::string::npos && midiBody.find("WAVE") == std::string::npos);
    assert(midiBody.find("FILE \"" + root + "/midi/quiet.mid\"") != std::string::npos);
    assert(midiBody.find("LENGTH 14") != std::string::npos);                  // 4 s of bars and the 10 s tail

    // Each track carries the plugin's state: the circuit, and the MCP server switched on at its own port.
    assert(midiBody.find("<VST \"VST3: Valis (danja)\"") != std::string::npos);
    {
        const auto at = midiBody.find("<VST");
        const auto first = midiBody.find('\n', at) + 1;
        const auto last = midiBody.find("      >", first);
        std::string encoded;
        for (auto i = first; i < last; ++i)
            if (midiBody[i] != ' ' && midiBody[i] != '\n' && midiBody[i] != '\r') encoded += midiBody[i];

        std::string raw;
        std::uint32_t group = 0;
        int bits = 0;
        for (const char c : encoded)
        {
            if (c == '=') break;
            const std::string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            const auto v = alphabet.find(c);
            if (v == std::string::npos) std::printf("  bad base64 character %d\n", static_cast<int>(c));
            assert(v != std::string::npos);
            group = group << 6 | static_cast<std::uint32_t>(v);
            bits += 6;
            if (bits >= 8) { bits -= 8; raw += static_cast<char>((group >> bits) & 0xff); }
        }
        auto word = [&](std::size_t o) {
            return static_cast<std::uint32_t>(static_cast<unsigned char>(raw[o]))
                 | static_cast<std::uint32_t>(static_cast<unsigned char>(raw[o + 1])) << 8
                 | static_cast<std::uint32_t>(static_cast<unsigned char>(raw[o + 2])) << 16
                 | static_cast<std::uint32_t>(static_cast<unsigned char>(raw[o + 3])) << 24;
        };
        assert(word(48) == raw.size() - 60 && word(60) == raw.size() - 76);     // the sizes Reaper wrote
        assert(raw.compare(68, 4, "VC2!") == 0 && raw.compare(76, 5, "<?xml") == 0);
        assert(76 + word(72) < raw.size() && raw.compare(76 + word(72) - 8, 8, "</VALIS>") == 0);
        assert(raw.find("mcpEnabled=\"1\" mcpPort=\"7677\"") != std::string::npos);
        assert(midiBody.find("<VST", midiBody.find("<VST") + 1) != std::string::npos);   // one for each track
        assert(raw.find("# a &lt;circuit&gt; &amp; &quot;quoted&quot;&#10;") != std::string::npos);
    }

    // A part played by a Downspout plugin: the plugin from the catalog with its settings, then the part's circuit as
    // an effect after it. With no MIDI file named, the track has no item.
    {
        const char* voiceText = R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:reaper-voice#> .
:s a val:Song ; val:title "Voice" ; val:tempo 120 ; val:hasSection :a ; val:hasPart :voice , :bare .
:a a val:Section ; val:index 1 ; val:bars 2 .
:voice a val:Part ; val:index 1 ; val:plugin "sam" ; val:circuit "x.ttl" ;
    val:pluginSetting "speed=0.75" , "mode=transport" ; val:pluginSettingFile "text=voice.txt" .
:bare a val:Part ; val:index 2 ; val:plugin "sam" .
)";
        rdf::TurtleStore voiceStore;
        const bool voiceParsed = voiceStore.parse(voiceText, "urn:test:reaper-voice", errors);
        assert(voiceParsed);
        Song voice;
        const bool voiceRead = Song::read(voiceStore, voice, diagnostics);
        assert(voiceRead);
        directory.getChildFile("voice.txt").replaceWithText("Ring a ring o roses\n", false, false, "\n");
        const auto catalog = root + "/catalog.json";
        const auto voiceProject = root + "/voice.rpp";

        const auto noCatalog = writeReaperProject(voice, root + "/wavs", voiceProject, true, true, root, root + "/none.json");
        assert(! noCatalog.ok && noCatalog.error.find("no Downspout catalog") != std::string::npos);

        directory.getChildFile("catalog.json").replaceWithText(kCatalog);
        const auto played = writeReaperProject(voice, root + "/wavs", voiceProject, true, true, root, catalog);
        if (! played.ok)
            std::printf("  %s\n", played.error.c_str());
        assert(played.ok && played.tracks.size() == 2 && played.missing.empty());
        assert(played.tracks[0].plugin == "sam" && played.tracks[0].midiPath.empty() && played.tracks[0].circuit == "x.ttl");

        const auto body = juce::File(juce::String(voiceProject)).loadFileAsString().toStdString();
        const auto samAt = body.find("<VST \"VST3i: Sam (danja)\" sam.vst3 0 \"\" 1013446258{2046504473616C63766D615370536E44} \"\"");
        assert(samAt != std::string::npos);
        const auto valisAt = body.find("<VST \"VST3: Valis (danja)\"", samAt);
        assert(valisAt != std::string::npos && valisAt < body.find("NAME \"bare\""));     // the circuit after the plugin
        assert(body.find("<ITEM") == std::string::npos);

        // Reaper's header (Reaper's id, the magic number, no input pins, two output pins, the sizes), DPF's state, 14 zeros.
        const auto raw = chunkAt(body, samAt);
        std::string dpf;
        for (const char* field : {"__dpf_state_begin__", "text", "Ring a ring o roses", "__dpf_state_end__",
                                  "__dpf_parameters_begin__", "mode", "1", "speed", "0.75", "__dpf_parameters_end__", "\xfe"})
            dpf += std::string(field) + '\0';
        assert(wordAt(raw, 0) == 1013446258u && wordAt(raw, 4) == 0xfeed5eeeu);
        assert(wordAt(raw, 8) == 0 && wordAt(raw, 12) == 2 && wordAt(raw, 16) == 1 && wordAt(raw, 24) == 2);
        assert(wordAt(raw, 32) == dpf.size() + 16 && wordAt(raw, 36) == 1 && wordAt(raw, 40) == 0xffff);
        assert(wordAt(raw, 44) == dpf.size() && wordAt(raw, 48) == 1);
        assert(raw.compare(52, dpf.size(), dpf) == 0);
        assert(raw.size() == 52 + dpf.size() + 14 && raw.find_first_not_of('\0', 52 + dpf.size()) == std::string::npos);

        // The plugin with no settings: only the terminator.
        const auto bareAt = body.find("<VST \"VST3i: Sam", samAt + 1);
        assert(bareAt != std::string::npos);
        const auto bare = chunkAt(body, bareAt);
        assert(wordAt(bare, 44) == 2 && bare.compare(52, 2, std::string("\xfe\0", 2)) == 0);

        // Settings the plugin cannot take are refused, naming the part.
        const auto refused = [&](const std::string& setting, const std::string& reason)
        {
            Song changed = voice;
            for (auto& s : changed.stems)
                if (s.name == "bare") s.pluginSettings = {{setting.substr(0, setting.find('=')), setting.substr(setting.find('=') + 1), false}};
            const auto r = writeReaperProject(changed, root + "/wavs", voiceProject, true, true, root, catalog);
            if (r.ok || r.error.find(reason) == std::string::npos || r.error.find("part bare") == std::string::npos)
                std::printf("  %s: %s\n", setting.c_str(), r.error.c_str());
            return ! r.ok && r.error.find(reason) != std::string::npos;
        };
        assert(refused("pitch=3", "no state key or parameter called 'pitch'"));
        assert(refused("word=3", "is an output"));
        assert(refused("speed=9", "outside its range"));
        assert(refused("mode=Loud", "or one of 'Keys' 'Transport'"));
        Song missingFile = voice;
        missingFile.stems[0].pluginSettings.back().value = "gone.txt";
        const auto noFile = writeReaperProject(missingFile, root + "/wavs", voiceProject, true, true, root, catalog);
        assert(! noFile.ok && noFile.error.find("gone.txt, which is not there") != std::string::npos);
    }

    // No stems at all.
    const auto none = writeReaperProject(song, root + "/nothing", root + "/none.rpp", false);
    assert(! none.ok && none.error.find("render the song first") != std::string::npos);

    directory.deleteRecursively();
    std::puts("SongReaperTest passed");
    return 0;
}
