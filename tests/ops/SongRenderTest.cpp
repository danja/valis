// tests/ops/SongRenderTest.cpp
//
// Rendering and mixing a song through the operations, as the MCP tools and valis-song call them: a song file, a MIDI
// file per part and the example circuits go in, and a wav per stem comes out. The notes are placed by stream position,
// so a train of notes that do not fall on block boundaries must come out as exactly that many notes.

#include "valis/AudioFile.h"
#include "valis/DspElement.h"
#include "valis/KnobMoves.h"
#include "valis/Ontology.h"
#include "valis/Ops.h"
#include "valis/ShotReport.h"
#include "valis/SongHearing.h"
#include "valis/TurtleStore.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace valis;

namespace {

constexpr double kRate = 48000.0;

struct Note { double beat, beats; int key; };

void writeMidi(const juce::File& file, const std::vector<Note>& notes)
{
    constexpr int ppq = 480;
    juce::MidiMessageSequence sequence;
    for (const auto& n : notes)
    {
        sequence.addEvent(juce::MidiMessage::noteOn(1, n.key, static_cast<juce::uint8>(100)), n.beat * ppq);
        sequence.addEvent(juce::MidiMessage::noteOff(1, n.key), (n.beat + n.beats) * ppq);
    }
    sequence.updateMatchedPairs();
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(ppq);
    midi.addTrack(sequence);
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream out(file);
    assert(out.openedOk());
    midi.writeTo(out);
}

void writeText(const juce::File& file, const std::string& text)
{
    file.getParentDirectory().createDirectory();
    std::ofstream(file.getFullPathName().toStdString()) << text;
}

struct Rig
{
    Ontology ontology;
    ElementRegistry registry = makeDefaultRegistry();
    juce::File directory = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("valis-songrender-test");

    Rig()
    {
        std::vector<std::string> errors;
        ontology.loadUnits(VALIS_VOCABS_DIR "/lv2/units.ttl", errors);
        const bool loaded = ontology.loadFile(VALIS_VOCABS_DIR "/valis.ttl", errors);
        assert(loaded);
        directory.deleteRecursively();
        directory.createDirectory();
    }
    ~Rig() { directory.deleteRecursively(); }

    OpDispatcher ops()
    {
        OpContext context;
        context.ontology = &ontology;
        context.registry = &registry;
        return OpDispatcher(context);
    }

    std::string song() const { return directory.getChildFile("song.ttl").getFullPathName().toStdString(); }

    juce::File wav(const std::string& stem) const { return directory.getChildFile("wavs").getChildFile(juce::String(stem) + ".wav"); }
};

std::string songText(const std::string& leadMidi = "midi/lead.mid")
{
    return R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:songrender#> .
:s a val:Song ; val:title "Render Test" ; val:tempo 120 ; val:tailSeconds 2 ; val:roomAmount 0 ; val:loudness -20 ;
    val:hasSection :a , :b ; val:hasPart :lead , :pad ; val:hasReturn :lead-verb .
:a a val:Section ; val:index 1 ; val:bars 2 .
:b a val:Section ; val:index 2 ; val:bars 1 ; val:level -3 .
:lead a val:Part ; val:index 1 ; val:circuit ")" + std::string(VALIS_CIRCUITS_DIR) + R"(/subsynth.ttl" ; val:midi ")" + leadMidi + R"(" ; val:level -18 ; val:pan -0.3 ; val:highpass 80 .
:pad  a val:Part ; val:index 2 ; val:circuit ")" + std::string(VALIS_CIRCUITS_DIR) + R"(/subsynth.ttl" ; val:midi "midi/pad.mid" ; val:level -24 ; val:pan 0.3 .
:lead-verb a val:Return ; val:source :lead ; val:circuit ")" + std::string(VALIS_CIRCUITS_DIR) + R"(/reverb-return.ttl" ; val:level -30 .
)";
}

/// Three short notes two seconds apart, each starting between block boundaries (512 samples is 0.0107 s).
void writeScore(const Rig& rig)
{
    writeMidi(rig.directory.getChildFile("midi/lead.mid"), {{0.6, 0.5, 60}, {4.6, 0.5, 64}, {8.6, 0.5, 67}});
    writeMidi(rig.directory.getChildFile("midi/pad.mid"), {{0.0, 4.0, 48}});
}

bool read(const juce::File& file, StereoAudio& audio)
{
    std::string error;
    const bool ok = readAudioFile(file.getFullPathName().toStdString(), audio, error);
    if (! ok)
        std::printf("  %s\n", error.c_str());
    return ok;
}

/// The number of separate sounds: stretches where the 10 ms RMS is within 20 dB of the loudest, separated by at
/// least 0.2 s below that.
int countNotes(const StereoAudio& audio)
{
    const std::size_t w = 480;
    const auto windowRms = [&](std::size_t at)
    {
        double e = 0.0;
        for (std::size_t i = at; i < at + w; ++i)
            e += 0.5 * (static_cast<double>(audio.left[i]) * audio.left[i] + static_cast<double>(audio.right[i]) * audio.right[i]);
        return std::sqrt(e / static_cast<double>(w));
    };
    double loudest = 0.0;
    for (std::size_t at = 0; at + w <= audio.frames(); at += w)
        loudest = std::max(loudest, windowRms(at));

    int notes = 0;
    bool sounding = false;
    std::size_t quiet = 0;
    for (std::size_t at = 0; at + w <= audio.frames(); at += w)
    {
        const bool loud = windowRms(at) > 0.1 * loudest;
        if (loud)
        {
            if (! sounding) ++notes;
            sounding = true;
            quiet = 0;
        }
        else if (sounding && ++quiet * w > static_cast<std::size_t>(0.2 * kRate))
            sounding = false;
    }
    return notes;
}

double rms(const StereoAudio& a, double from, double to)
{
    const auto i0 = static_cast<std::size_t>(from * kRate), i1 = std::min(a.frames(), static_cast<std::size_t>(to * kRate));
    double sum = 0.0;
    for (std::size_t i = i0; i < i1; ++i)
        sum += static_cast<double>(a.left[i]) * a.left[i] + static_cast<double>(a.right[i]) * a.right[i];
    return std::sqrt(sum / 2.0 / static_cast<double>(i1 - i0));
}

void testEveryStemIsRenderedWhereTheScoreSaysAndNowhereElse()
{
    Rig rig;
    writeScore(rig);
    writeText(rig.directory.getChildFile("song.ttl"), songText());

    const auto result = rig.ops().renderSong(rig.song(), {}, 3);
    if (! result.ok)
        for (const auto& d : result.diagnostics) std::printf("  %s\n", d.message.c_str());
    assert(result.ok);
    assert(result.value.find("\"lead-verb\"") != std::string::npos);

    StereoAudio lead, pad, verb;
    assert(read(rig.wav("lead"), lead) && read(rig.wav("pad"), pad) && read(rig.wav("lead-verb"), verb));

    // 3 bars of 2 s and a 2 s tail; the return is as long as the stem it is fed
    assert(lead.frames() == static_cast<std::size_t>(8 * kRate) && pad.frames() == lead.frames());
    assert(verb.frames() == lead.frames() && lead.sampleRate == kRate);

    // Silent until the first note, which is at 0.3 s, and then sounding; the onset is within a few
    // milliseconds of it and not at the next block boundary (0.3 s is sample 14400, 28.1 blocks in).
    assert(rms(lead, 0.0, 0.29) == 0.0);
    std::size_t onset = 0;
    while (onset < lead.frames() && std::abs(lead.left[onset]) < 1.0e-5f && std::abs(lead.right[onset]) < 1.0e-5f) ++onset;
    if (onset < 14400 || onset > 14400 + 1200)
        std::printf("  first sound at sample %zu, the note is at 14400\n", onset);
    assert(onset >= 14400 && onset <= 14400 + 1200);
    assert(rms(lead, 0.35, 0.6) > 0.01);

    // Three notes were played, so three come out.
    const int count = countNotes(lead);
    if (count != 3)
        std::printf("  counted %d notes in the lead, wanted 3\n", count);
    assert(count == 3);

    // The pad's one long note holds across the first 4 beats (2 s) and has ended by 4 s.
    assert(rms(pad, 0.3, 1.8) > 0.01);
    assert(rms(pad, 3.5, 4.0) < 0.001);

    // The return is the lead through the reverb circuit: not silent, not the same
    assert(rms(verb, 0.0, 8.0) > 1.0e-4 && lead.left != verb.left);
}

void testRenderingTwiceGivesTheSameSamples()
{
    Rig rig;
    writeScore(rig);
    writeText(rig.directory.getChildFile("song.ttl"), songText());
    assert(rig.ops().renderSong(rig.song(), {}, 3).ok);
    StereoAudio first, again;
    assert(read(rig.wav("lead"), first));
    assert(rig.ops().renderSong(rig.song(), {}, 1).ok);       // and on one thread rather than three
    assert(read(rig.wav("lead"), again));
    assert(first.left == again.left && first.right == again.right);
}

void testOnlyRedoesThePartsNamedAndTheirReturns()
{
    Rig rig;
    writeScore(rig);
    writeText(rig.directory.getChildFile("song.ttl"), songText());

    assert(rig.ops().renderSong(rig.song(), {"pad"}, 3).ok);
    assert(rig.wav("pad").existsAsFile() && ! rig.wav("lead").existsAsFile() && ! rig.wav("lead-verb").existsAsFile());

    assert(rig.ops().renderSong(rig.song(), {"lead"}, 3).ok);
    assert(rig.wav("lead").existsAsFile() && rig.wav("lead-verb").existsAsFile());

    const auto unknown = rig.ops().renderSong(rig.song(), {"nothing"}, 3);
    assert(! unknown.ok && unknown.diagnostics.front().message.find("nothing") != std::string::npos);
    const auto asReturn = rig.ops().renderSong(rig.song(), {"lead-verb"}, 3);
    assert(! asReturn.ok);
}

void testAStemThatCannotBeRenderedIsNamedAndTheOthersStillAre()
{
    Rig rig;
    writeScore(rig);
    writeText(rig.directory.getChildFile("song.ttl"), songText("midi/missing.mid"));

    const auto result = rig.ops().renderSong(rig.song(), {}, 3);
    assert(! result.ok);
    const auto message = result.diagnostics.front().message;
    if (message.find("missing.mid") == std::string::npos)
        std::printf("  the failure should name the file: %s\n", message.c_str());
    assert(message.find("lead") != std::string::npos && message.find("missing.mid") != std::string::npos);
    assert(rig.wav("pad").existsAsFile());              // the others went ahead
    assert(! rig.wav("lead").existsAsFile());

    // A circuit that is not there is also a located failure, not a crash.
    writeText(rig.directory.getChildFile("bad.ttl"), "this is not turtle");
    auto text = songText();
    const auto at = text.find(std::string(VALIS_CIRCUITS_DIR) + "/subsynth.ttl");
    text.replace(at, std::string(VALIS_CIRCUITS_DIR).size() + 13, rig.directory.getChildFile("bad.ttl").getFullPathName().toStdString());
    writeText(rig.directory.getChildFile("song.ttl"), text);
    const auto broken = rig.ops().renderSong(rig.song(), {}, 3);
    assert(! broken.ok && broken.diagnostics.front().message.find("bad.ttl") != std::string::npos);

    assert(! rig.ops().renderSong(rig.directory.getChildFile("nothing.ttl").getFullPathName().toStdString(), {}, 3).ok);
}

void testTheMixIsWrittenOnceAndEveryVersionKept()
{
    Rig rig;
    writeScore(rig);
    writeText(rig.directory.getChildFile("song.ttl"), songText());

    // nothing rendered yet
    assert(! rig.ops().mixSong(rig.song(), "v1", false, std::nullopt).ok);

    assert(rig.ops().renderSong(rig.song(), {}, 3).ok);
    const auto mixed = rig.ops().mixSong(rig.song(), "v1", true, std::nullopt);
    assert(mixed.value.find("\"lowMidDb\"") != std::string::npos);     // the balance, which is what an aim for tune_mix is chosen from
    if (! mixed.ok)
        for (const auto& d : mixed.diagnostics) std::printf("  %s\n", d.message.c_str());
    assert(mixed.ok);
    assert(mixed.value.find("render-test-v1.wav") != std::string::npos);
    assert(mixed.value.find("\"sections\"") != std::string::npos && mixed.value.find("\"targetLufs\"") != std::string::npos);

    const auto file = rig.directory.getChildFile("mixes/render-test-v1.wav");
    assert(file.existsAsFile());
    StereoAudio mix;
    assert(read(file, mix));
    assert(mix.frames() == static_cast<std::size_t>(10 * kRate));          // 6 s of bars and 4 s after them

    // asking again does not replace it, unless told to
    const auto again = rig.ops().mixSong(rig.song(), "v1", true, std::nullopt);
    assert(! again.ok && again.diagnostics.front().message.find("already exists") != std::string::npos);
    assert(rig.ops().mixSong(rig.song(), "v1", true, std::nullopt, true).ok);
    assert(rig.ops().mixSong(rig.song(), "v2", true, -18.0).ok && rig.directory.getChildFile("mixes/render-test-v2.wav").existsAsFile());

    // a version cannot name a place outside the mixes directory
    assert(rig.ops().mixSong(rig.song(), "../../escape", false, std::nullopt).ok);
    assert(! rig.directory.getParentDirectory().getChildFile("escape-render-test.wav").existsAsFile());
    assert(! rig.ops().mixSong(rig.song(), "///", false, std::nullopt).ok);
}

/// A one second 440 Hz tone, as a sample a circuit can name.
void writeTone(const juce::File& file)
{
    StereoAudio tone;
    tone.sampleRate = kRate;
    tone.left.resize(static_cast<std::size_t>(kRate));
    for (std::size_t i = 0; i < tone.left.size(); ++i)
        tone.left[i] = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 440.0 * static_cast<double>(i) / kRate));
    tone.right = tone.left;
    file.getParentDirectory().createDirectory();
    std::string error;
    const bool written = writeWavFile(file.getFullPathName().toStdString(), tone, error);
    assert(written);
}

std::string samplerCircuit(const std::string& sample)
{
    return R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:sampleplayer#> .
:circuit a val:Circuit ; val:element :sampler , :out ; val:arc :a .
:sampler a val:Sampler ; val:oneshot 1.0 ; val:samples "file=)" + sample + R"( root=60 keys=0-127" .
:out a val:Output .
:a a val:Arc ; val:from [ val:node :sampler ; val:port "out" ] ; val:to [ val:node :out ; val:port "in" ] .
)";
}

std::string samplerSong()
{
    return R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:samplesong#> .
:s a val:Song ; val:title "Sample Test" ; val:tempo 120 ; val:tailSeconds 1 ; val:roomAmount 0 ;
    val:hasSection :a ; val:hasPart :fromsong , :beside .
:a a val:Section ; val:index 1 ; val:bars 1 .
:fromsong a val:Part ; val:index 1 ; val:circuit "circuits/fromsong.ttl" ; val:midi "midi/lead.mid" .
:beside a val:Part ; val:index 2 ; val:circuit "circuits/beside.ttl" ; val:midi "midi/lead.mid" .
)";
}

/// A song keeps its sounds in its own folder, and its circuits name them by a relative path: from the song's folder
/// (samples/tone.wav) or from the circuit's (beside.wav). Both are found wherever the render is run from; the
/// working directory here is the build folder, where neither is.
void testASongsSamplesAreFoundFromAnyWorkingDirectory()
{
    Rig rig;
    assert(! juce::File::getCurrentWorkingDirectory().getChildFile("samples/tone.wav").existsAsFile());
    writeMidi(rig.directory.getChildFile("midi/lead.mid"), {{0.0, 1.0, 60}});
    writeTone(rig.directory.getChildFile("samples/tone.wav"));
    writeTone(rig.directory.getChildFile("circuits/beside.wav"));
    writeText(rig.directory.getChildFile("circuits/fromsong.ttl"), samplerCircuit("samples/tone.wav"));
    writeText(rig.directory.getChildFile("circuits/beside.ttl"), samplerCircuit("beside.wav"));
    writeText(rig.directory.getChildFile("song.ttl"), samplerSong());

    const auto result = rig.ops().renderSong(rig.song(), {}, 2);
    if (! result.ok)
        for (const auto& d : result.diagnostics) std::printf("  %s\n", d.message.c_str());
    assert(result.ok);
    StereoAudio fromSong, beside;
    assert(read(rig.wav("fromsong"), fromSong) && read(rig.wav("beside"), beside));
    assert(rms(fromSong, 0.05, 0.4) > 0.01 && rms(beside, 0.05, 0.4) > 0.01);

    // A file that is in neither folder still fails the part, and the failure names it.
    writeText(rig.directory.getChildFile("circuits/beside.ttl"), samplerCircuit("nowhere.wav"));
    const auto missing = rig.ops().renderSong(rig.song(), {"beside"}, 1);
    assert(! missing.ok && missing.diagnostics.front().message.find("nowhere.wav") != std::string::npos);
}

/// valis-song check lists the sounds in the song's samples/ folder with their credits, and warns about each one that
/// is not ready for a release: no record, CC BY with no author, CC BY-NC, Sampling+. A CC0 sound with a record has none.
void testCheckWarnsAboutSamplesThatAreNotCleared()
{
    Rig rig;
    writeMidi(rig.directory.getChildFile("midi/lead.mid"), {{0.0, 1.0, 60}});
    writeText(rig.directory.getChildFile("circuits/fromsong.ttl"), samplerCircuit("samples/tone.wav"));
    writeText(rig.directory.getChildFile("circuits/beside.ttl"), samplerCircuit("samples/tone.wav"));
    writeText(rig.directory.getChildFile("song.ttl"), samplerSong());

    const auto samples = rig.directory.getChildFile("samples");
    const auto record = [&](const char* stem, const std::string& json)
    {
        writeTone(samples.getChildFile(juce::String(stem) + ".wav"));
        if (! json.empty())
            writeText(samples.getChildFile(juce::String(stem) + ".json"), json);
    };
    record("clear", R"({"id":1,"name":"clear","author":"someone","license":"http://creativecommons.org/publicdomain/zero/1.0/","page":"https://freesound.org/s/1/"})");
    record("uncredited", "");
    record("noncommercial", R"({"id":2,"author":"someone","license":"https://creativecommons.org/licenses/by-nc/4.0/"})");
    record("anonymous", R"({"id":3,"license":"https://creativecommons.org/licenses/by/4.0/"})");
    record("sampling", R"({"id":4,"author":"someone","license":"http://creativecommons.org/licenses/sampling+/1.0/"})");
    record("credited", R"({"id":5,"author":"someone","license":"https://creativecommons.org/licenses/by/4.0/"})");

    const auto result = rig.ops().readSong(rig.song());
    assert(result.ok);
    const auto json = juce::JSON::parse(juce::String(result.value));
    const auto* listed = json.getProperty("samples", {}).getArray();
    const auto* warnings = json.getProperty("warnings", {}).getArray();
    assert(listed != nullptr && warnings != nullptr);
    assert(listed->size() == 6);

    const auto warned = [&](const char* stem)
    {
        int n = 0;
        for (const auto& w : *warnings)
            if (w.toString().startsWith("samples/" + juce::String(stem) + ".wav"))
                ++n;
        return n;
    };
    for (const auto& w : *warnings)
        std::printf("  warning: %s\n", w.toString().toRawUTF8());
    assert(warned("clear") == 0 && warned("credited") == 0);
    assert(warned("uncredited") == 1 && warned("noncommercial") == 1 && warned("anonymous") == 1 && warned("sampling") == 1);
    assert(warnings->size() == 4);

    // The credit is carried through for the release notes.
    bool found = false;
    for (const auto& s : *listed)
        if (s.getProperty("file", {}).toString() == "samples/clear.wav")
            found = s.getProperty("author", {}).toString() == "someone"
                 && s.getProperty("page", {}).toString() == "https://freesound.org/s/1/";
    assert(found);
}

/// The song in scripts/song/starter, which an agent copies and changes: it reads with nothing missing, and its score
/// plays every part it has.
void testTheStarterSongIsCompleteAndItsScorePlaysEveryPart()
{
    Rig rig;
    const juce::File repository(VALIS_ROOT_DIR);
    for (const auto* name : { "song.ttl", "score.ttl" })
        writeText(rig.directory.getChildFile(name),
                  repository.getChildFile("scripts/song/starter").getChildFile(name).loadFileAsString().toStdString());
    const bool copied = repository.getChildFile("circuits").copyDirectoryTo(rig.directory.getChildFile("circuits"));
    assert(copied);

    const auto scored = rig.ops().scoreSong(rig.song());
    assert(scored.ok);
    const auto read = rig.ops().readSong(rig.song());
    assert(read.ok);
    const auto song = juce::JSON::parse(juce::String(read.value));
    assert(song["problems"].getArray() != nullptr && song["problems"].getArray()->isEmpty());
    const auto played = juce::JSON::parse(juce::String(scored.value));
    assert(played["parts"].getArray() != nullptr && played["parts"].getArray()->size() == 5);
}

/// A slip in the score is told by the call that scores it and by the build, beside what the song itself is warned of.
void testASlipInTheScoreIsWarnedOfAndStopsNothing()
{
    Rig rig;
    writeText(rig.directory.getChildFile("jiggy/bin/song-check.js"), "console.log('{\"hints\": []}')");
    setenv("JIGGY_DIR", rig.directory.getChildFile("jiggy").getFullPathName().toRawUTF8(), 1);
    writeText(rig.directory.getChildFile("song.ttl"), juce::String(songText()).replace("val:tempo 120", "val:tempo 120 ; val:score \"score.ttl\" ; val:hasMove :m").toStdString()
        + ":m a val:Move ; val:part \"pad\" ; val:knob \"fader\" ; val:section \"b\" ; val:fromValue -20 ; val:toValue 0 .\n");
    const auto write = [&](const std::string& hats)
    {
        writeText(rig.directory.getChildFile("score.ttl"), "@prefix val: <http://purl.org/stuff/valis/> .\n@prefix : <urn:test:slip#> .\n"
            ":score a val:Score ; val:hasPattern :one ; val:hasPlay :p , :q .\n"
            ":one a val:Pattern ; val:hasLane [ val:key 48 ; val:steps \"x...x...........\" ] , [ val:key 60 ; val:steps \"" + hats + "\" ] .\n"
            ":p a val:Play ; val:section \"a\" ; val:part \"lead\" ; val:pattern :one . :q a val:Play ; val:section \"a\" ; val:part \"pad\" ; val:pattern :one .\n");
    };
    const auto warnings = [](const OpResult& result)
    {
        assert(result.ok);
        const auto reply = juce::JSON::parse(juce::String(result.value));
        juce::String all;
        for (int i = 0; i < reply["warnings"].size(); ++i)
            all += reply["warnings"][i].toString() + "\n";
        return all;
    };
    write("................");
    assert(warnings(rig.ops().scoreSong(rig.song())).contains("pattern one has a lane with no hits (key 60)"));
    const auto built = warnings(rig.ops().buildSong(rig.song(), {}, {}, false, 2));
    assert(built.contains("pattern one has a lane with no hits (key 60)") && built.contains("is not heard"));
    write("........x.......");
    assert(warnings(rig.ops().scoreSong(rig.song())).isEmpty());
    assert(! warnings(rig.ops().buildSong(rig.song(), {}, {}, false, 2)).contains("no hits"));

    // The pad's circuit states a range from key 50, and the pattern plays 48; the lead's states none.
    writeText(rig.directory.getChildFile("ranged.ttl"), ":pad a val:Circuit ; val:lowestKey 50 ; val:highestKey 72 .\n");
    const auto song = rig.directory.getChildFile("song.ttl").loadFileAsString();
    const auto from = song.indexOf(":pad  a val:Part"), quote = song.indexOf(from, "val:circuit \"") + 13;
    writeText(rig.directory.getChildFile("song.ttl"), (song.substring(0, quote) + "ranged.ttl" + song.substring(song.indexOf(quote, "\""))).toStdString());
    const auto low = warnings(rig.ops().scoreSong(rig.song()));
    assert(low.startsWith("pad plays ") && low.contains("D3 to C5 (keys 50 to 72): key 48") && ! low.contains("lead plays"));
}

/// Whether a key is a note or a drum is read from the part's own circuit.
void testAClashIsWarnedOfUnlessTheCircuitGivesTheKeyASound()
{
    Rig rig;
    const auto song = juce::String(songText()).replace("val:tempo 120", "val:tempo 120 ; val:score \"score.ttl\" ; val:tonality \"C major\"");
    writeText(rig.directory.getChildFile("score.ttl"), "@prefix val: <http://purl.org/stuff/valis/> .\n@prefix : <urn:test:clash#> .\n"
        ":score a val:Score ; val:progression \"C\" ; val:hasChord :C ; val:hasPattern :held , :tune ; val:hasPlay :p , :q .\n"
        ":C a val:Chord ; val:root 36 ; val:tones \"60 64 67\" .\n"
        ":held a val:Pattern ; val:hasLane [ val:voice \"chord\" ; val:steps \"x...............\" ; val:length 16 ] .\n"
        ":tune a val:Pattern ; val:hasLane [ val:key 63 ; val:steps \"x...............\" ; val:length 8 ] .\n"
        ":p a val:Play ; val:section \"a\" ; val:part \"pad\" ; val:pattern :held . :q a val:Play ; val:section \"a\" ; val:part \"lead\" ; val:pattern :tune .\n");
    const auto clashes = [&](const char* circuit)
    {
        writeText(rig.directory.getChildFile("own.ttl"), circuit);
        writeText(rig.directory.getChildFile("song.ttl"), song.replaceFirstOccurrenceOf(juce::String(VALIS_CIRCUITS_DIR) + "/subsynth.ttl", "own.ttl").toStdString());
        const auto result = rig.ops().scoreSong(rig.song());
        assert(result.ok);
        return juce::String(result.value).contains("holds key 63 (Eb) against the chord C");
    };
    assert(clashes(":lead val:something 63 ."));
    assert(! clashes(":gate val:note 63 ."));
}

void testTheBriefStemCheckLeavesOutTheBars()
{
    Rig rig;
    writeText(rig.directory.getChildFile("song.ttl"), songText());
    writeMidi(rig.directory.getChildFile("midi/lead.mid"), {{0.0, 1.0, 60}});
    writeMidi(rig.directory.getChildFile("midi/pad.mid"), {{0.0, 1.0, 48}});
    const auto rendered = rig.ops().renderSong(rig.song(), {}, 2);
    assert(rendered.ok);
    const auto stem = [](const OpResult& result)
    {
        assert(result.ok);
        return (*juce::JSON::parse(juce::String(result.value))["stems"].getArray())[0];
    };
    const auto full = stem(rig.ops().checkSongStems(rig.song())), brief = stem(rig.ops().checkSongStems(rig.song(), {}, true));
    assert(full.hasProperty("bars") && ! brief.hasProperty("bars"));
    assert(brief.hasProperty("problems") && brief["notes"] == full["notes"]);
}

/// The first build renders everything and the next nothing. After that only what an edit reaches, or a wav that something else wrote.
void testABuildRendersOnlyWhatChanged()
{
    Rig rig;
    // A folder with a Jiggy that says it was called: the check itself is Jiggy's own.
    writeText(rig.directory.getChildFile("jiggy/bin/song-check.js"), "console.log('{\"hints\": [], \"seconds\": 1.5}')");
    setenv("JIGGY_DIR", rig.directory.getChildFile("jiggy").getFullPathName().toRawUTF8(), 1);
    writeText(rig.directory.getChildFile("song.ttl"), songText());
    writeScore(rig);
    juce::String warned;
    const auto build = [&](bool all = false)
    {
        const auto result = rig.ops().buildSong(rig.song(), {}, {}, all, 2);
        if (! result.ok)
            std::printf("  %s\n", result.diagnostics.front().message.c_str());
        assert(result.ok);
        const auto reply = juce::JSON::parse(juce::String(result.value));
        assert(reply.hasProperty("hints") && static_cast<double>(reply["seconds"]) == 1.5);
        warned = reply["warnings"].size() > 0 ? reply["warnings"][0].toString() : juce::String();
        juce::StringArray names;
        for (const auto& name : *reply["rendered"].getArray())
            names.add(name.toString());
        return names.joinIntoString(" ");
    };
    assert(build() == "lead pad");
    assert(rig.wav("lead-verb").existsAsFile());
    assert(build() == "");
    writeMidi(rig.directory.getChildFile("midi/pad.mid"), {{0.0, 4.0, 50}});
    assert(build() == "pad");
    // The same notes written again are no change.
    writeMidi(rig.directory.getChildFile("midi/pad.mid"), {{0.0, 4.0, 50}});
    assert(build() == "");
    // A level is the mix's business. A return's circuit is rendered with its source.
    auto text = songText();
    writeText(rig.directory.getChildFile("song.ttl"), juce::String(text).replace("val:level -24", "val:level -26").toStdString());
    assert(build() == "");
    writeText(rig.directory.getChildFile("song.ttl"), juce::String(text).replace("/reverb-return.ttl", "/dub-delay.ttl").toStdString());
    assert(build() == "lead");
    writeText(rig.directory.getChildFile("song.ttl"), juce::String(text).replace("/reverb-return.ttl", "/dub-delay.ttl").replace("val:tempo 120", "val:tempo 121").toStdString());
    assert(build() == "lead pad");
    rig.wav("pad").copyFileTo(rig.wav("lead"));
    assert(build() == "lead");
    const auto moved = [&](const char* to)
    {
        writeText(rig.directory.getChildFile("song.ttl"), juce::String(text).replace("/reverb-return.ttl", "/dub-delay.ttl").replace("val:tempo 120", "val:tempo 121 ; val:hasMove :m").toStdString()
            + ":m a val:Move ; val:part \"pad\" ; val:knob \"fader\" ; val:section \"a\" ; val:fromValue -20 ; val:toValue " + to + " .\n");
        return build();
    };
    assert(moved("0") == "pad" && moved("0") == "" && moved("-3") == "pad");
    // The pad plays for the first four beats only: nobody hears its knob turn in section b.
    assert(! warned.contains("is not heard"));
    writeText(rig.directory.getChildFile("song.ttl"), rig.directory.getChildFile("song.ttl").loadFileAsString().replace(
        "val:knob \"fader\" ; val:section \"a\"", "val:knob \"fader\" ; val:section \"b\"").toStdString());
    assert(build() == "pad" && warned.contains("fader from b to b is not heard: pad plays no note there"));
    writeText(rig.directory.getChildFile("song.ttl"), rig.directory.getChildFile("song.ttl").loadFileAsString().replace("val:part \"pad\"", "val:part \"lead-verb\"").toStdString());
    assert(build() == "lead pad" && ! warned.contains("is not heard"));     // the lead does play there, so its return is heard
    rig.wav("lead-verb").deleteFile();
    assert(build() == "lead");
    assert(build(true) == "lead pad");

    // With no time it renders nothing, says so, and names what is left.
    writeMidi(rig.directory.getChildFile("midi/pad.mid"), {{0.0, 4.0, 52}});
    const auto cut = rig.ops().buildSong(rig.song(), {}, {}, false, 2, 0.0);
    assert(cut.ok);
    const auto reply = juce::JSON::parse(juce::String(cut.value));
    assert(reply.hasProperty("unfinished") && reply["left"].size() == 1 && reply["left"][0].toString() == "pad" && ! reply.hasProperty("hints"));
    assert(build() == "pad");
}

/// A part that says what it should sound like is listened to, or the reply says why it was not; neither stops the build.
void testABuildSaysWhatItsStemsAreTakenFor()
{
    Rig rig;
    writeText(rig.directory.getChildFile("jiggy/bin/song-check.js"), "console.log('{\"hints\": []}')");
    setenv("JIGGY_DIR", rig.directory.getChildFile("jiggy").getFullPathName().toRawUTF8(), 1);
    writeScore(rig);
    const auto build = [&](const juce::String& song)
    {
        writeText(rig.directory.getChildFile("song.ttl"), song.toStdString());
        const auto result = rig.ops().buildSong(rig.song(), {}, {}, false, 2);
        assert(result.ok);
        return juce::JSON::parse(juce::String(result.value));
    };
    const juce::String plain(songText());
    assert(! build(plain).hasProperty("sounds"));

    const auto asking = plain.replace(":lead a val:Part ;", ":lead a val:Part ; val:soundsLike \"a pure sine tone\" ;")
                             .replace(":pad  a val:Part ;", ":pad  a val:Part ; val:soundsLike \"a dog barking\" ;");
    assert(asking.contains("a pure sine tone") && asking.contains("a dog barking"));
    const auto reply = build(asking);
    assert(reply["rendered"].size() == 0 && reply.hasProperty("hints"));        // a sentence renders nothing again
    const auto sounds = reply["sounds"];
    std::string reason;
    if (shotCanListen(reason))
    {
        assert(sounds["yes"].size() + sounds["doubtful"].size() == 2 && ! sounds.hasProperty("notHeard"));
        const auto pad = sounds["doubtful"][sounds["doubtful"].size() - 1];
        assert(pad["part"].toString() == "pad" && pad["asked"].toString() == "a dog barking");
        std::printf("  %s\n", juce::JSON::toString(sounds, true).toRawUTF8());
        assert(pad["verdict"].toString() == "no" && pad["closest"].toString().isNotEmpty() && pad["closest"].toString() != "a dog barking");
    }
    else
    {
        assert(sounds["yes"].size() == 0 && sounds["doubtful"].size() == 0 && sounds["notHeard"].size() == 2 && sounds["why"].toString().isNotEmpty());
        std::printf("  not heard: %s\n", sounds["why"].toString().toRawUTF8());
    }

    // Out of time, no stem is begun and both are named.
    rdf::TurtleStore store;
    std::vector<Diagnostic> diagnostics;
    std::vector<rdf::ParseError> errors;
    const bool parsed = store.parse(asking.toStdString(), "urn:test:asking", errors);
    assert(parsed);
    Song song;
    const bool read = Song::read(store, song, diagnostics);
    assert(read);
    const auto late = hearStems(song, rig.directory.getChildFile("wavs").getFullPathName().toStdString(), 0.0);
    assert(late.heard.empty() && late.notHeard.size() == 2 && ! late.why.empty());
}

void testABuildStopsAtWhatIsWrong()
{
    Rig rig;
    const auto fails = [&](const std::string& reason)
    {
        const auto result = rig.ops().buildSong(rig.song(), {}, {}, false, 2);
        const bool said = ! result.ok && result.diagnostics.front().message.find(reason) != std::string::npos;
        if (! said)
            std::printf("  wanted '%s'\n", reason.c_str());
        return said;
    };
    writeText(rig.directory.getChildFile("song.ttl"), songText());
    assert(fails("no MIDI file at"));
    writeScore(rig);
    writeMidi(rig.directory.getChildFile("midi/pad.mid"), {});
    assert(fails("pad: "));
    assert(rig.wav("lead").existsAsFile());
}

/// The energy of the signal's slope as a share of its own, which grows with the square of frequency: how open a filter is.
double brightness(const StereoAudio& a, double from, double to)
{
    double slope = 0.0, whole = 0.0;
    for (auto i = static_cast<std::size_t>(from * kRate) + 1; i < static_cast<std::size_t>(to * kRate); ++i)
    {
        const double step = static_cast<double>(a.left[i]) - a.left[i - 1];
        slope += step * step;
        whole += static_cast<double>(a.left[i]) * a.left[i];
    }
    return 1000.0 * slope / whole;
}

/// One note held for the whole song, so that only the moves change it. Sections a and b are 0 to 4 s and 4 to 6 s.
void testAMoveIsHeardWhereTheSongSays()
{
    Rig rig;
    writeMidi(rig.directory.getChildFile("midi/lead.mid"), {{0.0, 11.5, 48}});
    writeMidi(rig.directory.getChildFile("midi/pad.mid"), {{0.0, 11.5, 48}});
    // A sawtooth held through a filter whose cutoff is a knob.
    writeText(rig.directory.getChildFile("circuits/drone.ttl"),
        "@prefix val: <http://purl.org/stuff/valis/> .\n@prefix lv2: <http://lv2plug.in/ns/lv2core#> .\n@prefix : <urn:drone#> .\n"
        ":c a val:Circuit ; val:element :pitch , :osc , :vcf , :out ; val:arc :a1 , :a2 , :a3 .\n"
        ":pitch a val:MidiPitch . :osc a val:Oscillator ; val:shape 1 . :vcf a val:Ladder . :out a val:Output .\n"
        ":a1 a val:Arc ; val:from [ val:node :pitch ; val:port \"out\" ] ; val:to [ val:node :osc ; val:port \"frequency\" ] .\n"
        ":a2 a val:Arc ; val:from [ val:node :osc ; val:port \"out\" ] ; val:to [ val:node :vcf ; val:port \"in\" ] .\n"
        ":a3 a val:Arc ; val:from [ val:node :vcf ; val:port \"out\" ] ; val:to [ val:node :out ; val:port \"in\" ] .\n"
        ":p a val:Param ; val:slot 0 ; val:target :vcf ; val:property val:cutoff ; lv2:name \"Cutoff\" ; lv2:symbol \"cutoff\" .\n");
    const auto render = [&](const std::string& moves, const std::string& names)
    {
        writeText(rig.directory.getChildFile("song.ttl"), juce::String(songText()).replace(VALIS_CIRCUITS_DIR "/subsynth.ttl", "circuits/drone.ttl").replace("val:roomAmount 0", "val:roomAmount 0 ; val:hasMove " + juce::String(names)).toStdString() + moves);
        return rig.ops().renderSong(rig.song(), {}, 2);
    };
    const std::string pad = " a val:Move ; val:part \"pad\" ; val:section \"a\" ; ";
    const std::string fade = ":f a val:Move ; val:part \"lead\" ; val:section \"a\" ; val:knob \"fader\" ; val:fromValue -40 ; val:toValue 0 .\n";
    const auto good = render(":m" + pad + "val:knob \"cutoff\" ; val:fromValue 100 ; val:toValue 8000 .\n" + fade, ":m , :f");
    if (! good.ok)
        for (const auto& d : good.diagnostics) std::printf("  %s\n", d.message.c_str());
    assert(good.ok);
    StereoAudio lead, filtered;
    assert(read(rig.wav("lead"), lead) && read(rig.wav("pad"), filtered));
    const double closed = brightness(filtered, 0.5, 1.0), half = brightness(filtered, 2.0, 2.5), open = brightness(filtered, 3.5, 4.0),
                 after = brightness(filtered, 4.8, 5.3);
    std::printf("  brightness %.4f, %.4f, %.4f, then %.4f\n", closed, half, open, after);
    assert(half > 1.3 * closed && open > 3.0 * half);       // in equal ratios, half way is still dark: in equal steps it would not be
    assert(after > open);                                   // it stays where the move ended

    // The fader is 20 dB down half way, at 2 s, and at its end from 4 s on.
    const double atHalf = 20.0 * std::log10(rms(lead, 1.9, 2.1) / rms(lead, 4.8, 5.0));
    std::printf("  fader %.2f dB at half way\n", atHalf);
    assert(std::abs(atHalf + 20.0) < 1.5);

    // Reaper plays the wavs as they are, and the circuits without the moves, which it says.
    const auto live = rig.ops().reaperProject(rig.song(), {}, rig.directory.getChildFile("live.rpp").getFullPathName().toStdString(), false, true);
    assert(live.ok && live.value.find("pad: its val:Move is not in this project") != std::string::npos);
    const auto wavs = rig.ops().reaperProject(rig.song(), {}, rig.directory.getChildFile("wavs.rpp").getFullPathName().toStdString(), false, false);
    assert(wavs.ok && wavs.value.find("val:Move") == std::string::npos);

    const auto refused = [&](const std::string& move, const std::string& reason)
    {
        const auto result = render(":m" + pad + move + " .\n", ":m");
        std::string said;
        for (const auto& d : result.diagnostics) said += d.message + "\n";
        if (result.ok || said.find(reason) == std::string::npos)
            std::printf("  wanted '%s' in: %s\n", reason.c_str(), said.c_str());
        return ! result.ok && said.find(reason) != std::string::npos;
    };
    assert(refused("val:knob \"wobble\" ; val:fromValue 1 ; val:toValue 2", "has no knob 'wobble'"));
    assert(refused("val:knob \"wobble\" ; val:fromValue 1 ; val:toValue 2", "cutoff ("));
    assert(refused("val:knob \"fader\" ; val:fromValue 0 ; val:toValue 40", "it goes from -60 to 12"));
}

void testKnobLanes()
{
    KnobLane lane;
    lane.moves = {{"x", 2.0, 4.0, 100.0, 400.0}, {"x", 6.0, 8.0, 1000.0, 0.0}};
    assert(lane.valueAt(0.0) == 100.0 && lane.valueAt(3.0) == 250.0 && lane.valueAt(5.0) == 400.0);
    assert(lane.valueAt(6.0) == 1000.0 && lane.valueAt(7.0) == 500.0 && lane.valueAt(99.0) == 0.0);
    lane.byRatio = true;
    assert(std::abs(lane.valueAt(3.0) - 200.0) < 1.0e-9);
    assert(lane.valueAt(7.0) == 500.0);                     // to 0 there is no ratio, so it goes in equal steps

    Rig rig;
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> parseErrors;
    std::vector<Diagnostic> diagnostics;
    CircuitModel model;
    const auto circuit = [&](const std::string& extra)
    {
        store = {};
        const bool parsed = store.parse("@prefix val: <http://purl.org/stuff/valis/> .\n@prefix lv2: <http://lv2plug.in/ns/lv2core#> .\n@prefix : <urn:c#> .\n"
            ":c a val:Circuit ; val:element :osc , :vcf , :lfo , :out ; val:arc :a1 , :a2 " + extra + " .\n"
            ":osc a val:Oscillator . :vcf a val:Ladder . :lfo a val:LFO . :out a val:Output .\n"
            ":a1 a val:Arc ; val:from [ val:node :osc ; val:port \"out\" ] ; val:to [ val:node :vcf ; val:port \"in\" ] .\n"
            ":a2 a val:Arc ; val:from [ val:node :vcf ; val:port \"out\" ] ; val:to [ val:node :out ; val:port \"in\" ] .\n"
            ":a3 a val:Arc ; val:from [ val:node :lfo ; val:port \"out\" ] ; val:to [ val:node :vcf ; val:port \"cutoff\" ] .\n"
            ":p a val:Param ; val:slot 0 ; val:target :vcf ; val:property val:cutoff ; lv2:name \"Cutoff\" ; lv2:symbol \"cutoff\" .\n", "urn:c", parseErrors);
        for (const auto& e : parseErrors) std::printf("  %s\n", e.message.c_str());
        assert(parsed);
        diagnostics.clear();
        model = {};
        const bool built = model.build(store, rig.ontology, diagnostics);
        for (const auto& d : diagnostics) std::printf("  %s\n", d.message.c_str());
        assert(built);
    };
    std::vector<KnobLane> lanes;
    std::string error;
    circuit("");
    assert(readKnobLanes(model, {{"cutoff", 5.0, 6.0, 300.0, 400.0}, {"cutoff", 1.0, 5.0, 200.0, 300.0}}, lanes, error));
    assert(lanes.size() == 1 && lanes[0].moves[0].startSeconds == 1.0 && lanes[0].byRatio && ! lanes[0].isFader());
    assert(! readKnobLanes(model, {{"cutoff", 1.0, 5.0, 200.0, 300.0}, {"cutoff", 4.0, 6.0, 300.0, 400.0}}, lanes, error));
    assert(error.find("two moves of the knob 'cutoff'") != std::string::npos);
    circuit(", :a3");
    assert(! readKnobLanes(model, {{"cutoff", 1.0, 5.0, 200.0, 300.0}}, lanes, error));
    assert(error.find("sets the knob 'cutoff' itself") != std::string::npos);
}

} // namespace

int main()
{
    testEveryStemIsRenderedWhereTheScoreSaysAndNowhereElse();
    testRenderingTwiceGivesTheSameSamples();
    testOnlyRedoesThePartsNamedAndTheirReturns();
    testAStemThatCannotBeRenderedIsNamedAndTheOthersStillAre();
    testTheMixIsWrittenOnceAndEveryVersionKept();
    testASongsSamplesAreFoundFromAnyWorkingDirectory();
    testCheckWarnsAboutSamplesThatAreNotCleared();
    testTheStarterSongIsCompleteAndItsScorePlaysEveryPart();
    testASlipInTheScoreIsWarnedOfAndStopsNothing();
    testAClashIsWarnedOfUnlessTheCircuitGivesTheKeyASound();
    testTheBriefStemCheckLeavesOutTheBars();
    testABuildRendersOnlyWhatChanged();
    testABuildSaysWhatItsStemsAreTakenFor();
    testABuildStopsAtWhatIsWrong();
    testAMoveIsHeardWhereTheSongSays();
    testKnobLanes();
    std::printf("SongRenderTest: passed\n");
    return 0;
}
