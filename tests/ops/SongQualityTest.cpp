// tests/ops/SongQualityTest.cpp
//
// The file a song is checked from: each stem at the gain, pan and high-pass the mix gives it, sections where they are, and what is not in the mix left out. The check itself
// is Jiggy's and tested there.

#include "valis/AudioFile.h"
#include "valis/SongQuality.h"
#include "valis/TurtleStore.h"

#include <juce_core/juce_core.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

using namespace valis;

int main()
{
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> errors;
    assert(store.parse(R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:quality#> .
:song a val:Song ; val:tempo 120 ; val:hasPromise :low ; val:beatsPerBar 3 ; val:hasSection :verse, :chorus ; val:hasPart :bass, :voice, :feed, :gone ; val:hasReturn :hall .
:verse val:index 1 ; val:bars 2 ; val:level -4 .
:chorus val:index 2 ; val:bars 1 .
:bass val:circuit "a.ttl" ; val:level -20 ; val:highpass 30 ; val:pan -1 .
:voice val:recorded true ; val:level -26 .
:feed val:circuit "a.ttl" ; val:silent true .
:gone val:recorded true .
:low a val:Promise ; val:part "bass" ; val:section "verse" ; val:measure "attacksPerBeat" ; val:atMost 0.3 .
:hall val:source :feed ; val:circuit "h.ttl" ; val:level -20 .
)", "urn:test:quality", errors));
    Song song;
    std::vector<Diagnostic> diagnostics;
    assert(Song::read(store, song, diagnostics));

    const auto folder = juce::File::createTempFile("quality");
    folder.createDirectory();
    const auto wavs = folder.getChildFile("wavs");
    wavs.createDirectory();
    std::vector<std::string> missing;
    std::string json, error;
    const auto root = folder.getFullPathName().toStdString(), wavPath = wavs.getFullPathName().toStdString();
    assert(! songQualityFile(song, root, wavPath, {}, json, missing, error));
    assert(error.find("render the song first") != std::string::npos);

    StereoAudio tone;
    tone.sampleRate = 48000.0;
    for (int i = 0; i < 48000; ++i)
        tone.left.push_back(0.1f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 440.0 * i / 48000.0)));
    tone.right = tone.left;
    for (const char* name : { "bass", "voice", "feed", "hall" })
        assert(writeWavFile(wavPath + "/" + name + ".wav", tone, error));
    folder.getChildFile("midi").createDirectory();
    folder.getChildFile("midi/bass.mid").replaceWithText("x");

    missing.clear();
    SongQualityOptions options;
    options.arc = true;
    assert(songQualityFile(song, root, wavPath, options, json, missing, error));
    assert(missing == std::vector<std::string>{ "gone" });
    const auto file = juce::JSON::parse(juce::String(json));
    assert(std::abs(static_cast<double>(file["endSeconds"]) - 4.5) < 1e-9);
    assert(file["bars"].size() == 3 && static_cast<int>(file["bars"][1]["beats"]) == 3);
    assert(std::abs(static_cast<double>(file["bars"][2]["seconds"]) - 3.0) < 1e-9);
    assert(static_cast<int>(file["sections"][1]["fromBar"]) == 3 && std::abs(static_cast<double>(file["sections"][0]["gainDb"]) + 4.0) < 1e-9);
    assert(! file.hasProperty("mix"));

    const auto parts = file["parts"];
    assert(parts.size() == 3);                                      // not the silent one, nor the missing one
    const auto bass = parts[0], voice = parts[1], hall = parts[2];
    assert(bass["name"] == "bass" && bass["midi"].toString().endsWith("midi/bass.mid"));
    assert(static_cast<double>(bass["highpassHz"]) == 30.0);
    // A tone of peak 0.1 has an rms of -23 dB, so -20 is 3 dB up; hard left is another 3 up on that side and nothing on the other.
    assert(std::abs(20.0 * std::log10(static_cast<double>(bass["gain"][0])) - 6.0) < 0.2 && std::abs(static_cast<double>(bass["gain"][1])) < 1e-9);
    assert(std::abs(20.0 * std::log10(static_cast<double>(voice["gain"][0])) + 3.0) < 0.2);
    assert(! voice.hasProperty("midi") && ! voice.hasProperty("derived"));
    assert(static_cast<bool>(hall["derived"]) && ! hall.hasProperty("midi"));

    // Promises go over with only what they say, and nothing is saved, compared or shortened unasked.
    const auto promise = file["promises"][0];
    assert(file["promises"].size() == 1 && promise["part"] == "bass" && promise["section"] == "verse" && promise["measure"] == "attacksPerBeat");
    assert(std::abs(static_cast<double>(promise["atMost"]) - 0.3) < 1e-9 && ! promise.hasProperty("atLeast") && ! promise.hasProperty("than"));
    assert(! file.hasProperty("before") && ! file.hasProperty("save") && ! file.hasProperty("brief"));
    auto kept = options;
    kept.before = "/tmp/v1.json";
    kept.save = "/tmp/v2.json";
    kept.brief = true;
    assert(songQualityFile(song, root, wavPath, kept, json, missing, error));
    const auto asked = juce::JSON::parse(juce::String(json));
    assert(asked["before"] == "/tmp/v1.json" && asked["save"] == "/tmp/v2.json" && static_cast<bool>(asked["brief"]));

    options.arc = false;
    options.mixPath = "/tmp/mix.wav";
    assert(songQualityFile(song, root, wavPath, options, json, missing, error));
    const auto finished = juce::JSON::parse(juce::String(json));
    assert(finished["mix"] == "/tmp/mix.wav" && ! finished["sections"][0].hasProperty("gainDb"));

    options.jiggy = root;
    const auto absent = checkSongQuality(song, root, wavPath, options);
    assert(! absent.ok && absent.error.find("JIGGY_DIR") != std::string::npos);

    folder.deleteRecursively();
    std::puts("SongQualityTest passed");
    return 0;
}
