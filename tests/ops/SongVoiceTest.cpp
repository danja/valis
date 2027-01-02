// tests/ops/SongVoiceTest.cpp
//
// A sung part (val:singer): the words of the score go on the notes as lyric events, and the voice sings them from the MIDI file.
// The reading and the refusals are tested in every build; the sound only in one that can sing (VALIS_WITH_GECKO).

#include "valis/AudioFile.h"
#include "valis/DspElement.h"
#include "valis/Ontology.h"
#include "valis/Ops.h"
#include "valis/SongBuild.h"
#include "valis/SongReaper.h"
#include "valis/SongVoice.h"
#include "valis/TurtleStore.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace valis;

namespace {

const std::string kPrefix = "@prefix val: <http://purl.org/stuff/valis/> .\n@prefix : <urn:t#> .\n";

// 120 bpm: a beat is half a second and a bar two. The tune has four notes in its first bar and two in its second.
std::string songText(const std::string& voice)
{
    return kPrefix + ":s a val:Song ; val:title \"T\" ; val:tempo 120 ; val:score \"score.ttl\" ; val:tailSeconds 1 ; val:hasSection :verse ; val:hasPart :voice , :bass .\n"
           ":verse a val:Section ; val:index 1 ; val:bars 4 .\n"
           ":voice a val:Part ; val:index 1 ; " + voice + " .\n"
           ":bass a val:Part ; val:index 2 ; val:circuit \"bass.ttl\" .\n";
}

std::string scoreText(const std::string& words, const std::string& extra = {}, int key = 52)
{
    return kPrefix + ":score a val:Score ; val:hasPattern :tune , :low ; val:hasPlay :p1 , :p2" + extra + " .\n"
           ":tune a val:Pattern ; val:bars 2 ; val:hasLane\n"
           "  [ val:key " + std::to_string(key) + " ; val:length 4 ; val:steps \"x...|....|x...|....|x...|....|....|....\" ] ,\n"
           "  [ val:key " + std::to_string(key + 2) + " ; val:length 4 ; val:steps \"....|x...|....|x...|....|....|x...|....\" ] .\n"
           ":low a val:Pattern ; val:hasLane [ val:key 28 ; val:steps \"x...|....|....|....\" ] .\n"
           ":p1 a val:Play ; val:section \"verse\" ; val:part \"voice\" ; val:pattern :tune" + (words.empty() ? "" : " ; val:words \"" + words + "\"") + " .\n"
           ":p2 a val:Play ; val:section \"verse\" ; val:part \"bass\" ; val:pattern :low .\n";
}

const std::string kWords = "Grave-shift shuf-fle toe now / Sparks fly off the an-vil";

struct Rig
{
    Ontology ontology;
    ElementRegistry registry = makeDefaultRegistry();
    juce::File directory = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("valis-songvoice-test");

    Rig()
    {
        std::vector<std::string> errors;
        ontology.loadUnits(VALIS_VOCABS_DIR "/lv2/units.ttl", errors);
        const bool loaded = ontology.loadFile(VALIS_VOCABS_DIR "/valis.ttl", errors);
        assert(loaded);
        directory.deleteRecursively();
        directory.createDirectory();
        write("bass.ttl", juce::File(VALIS_CIRCUITS_DIR "/dub-bass.ttl").loadFileAsString().toStdString());
        // An effect that halves what it is given.
        write("half.ttl", "@prefix val: <http://purl.org/stuff/valis/> .\n@prefix : <urn:half#> .\n"
                          ":half a val:Circuit ; val:element :in , :g , :out ; val:arc [ val:from [ val:node :in ; val:port \"out\" ] ; val:to [ val:node :g ; val:port \"in\" ] ] , "
                          "[ val:from [ val:node :g ; val:port \"out\" ] ; val:to [ val:node :out ; val:port \"in\" ] ] .\n"
                          ":in a val:Input . :g a val:Gain ; val:gain -6.0206 . :out a val:Output .\n");
    }
    ~Rig() { directory.deleteRecursively(); }

    void write(const std::string& name, const std::string& text) const { std::ofstream(path(name)) << text; }
    std::string path(const std::string& name) const { return directory.getChildFile(juce::String(name)).getFullPathName().toStdString(); }
    OpDispatcher ops()
    {
        OpContext context;
        context.ontology = &ontology;
        context.registry = &registry;
        return OpDispatcher(context);
    }
    OpResult score(const std::string& words, const std::string& extra = {}, const std::string& voice = "val:singer \"gecko\"", int key = 52)
    {
        write("song.ttl", songText(voice));
        write("score.ttl", scoreText(words, extra, key));
        return ops().scoreSong(path("song.ttl"), {});
    }
    Song song() const
    {
        rdf::TurtleStore store;
        std::vector<rdf::ParseError> errors;
        Song out;
        std::vector<Diagnostic> diagnostics;
        const bool parsed = store.parse(directory.getChildFile("song.ttl").loadFileAsString().toStdString(), "urn:valis:song", errors);
        assert(parsed);
        const bool read = Song::read(store, out, diagnostics);
        assert(read);
        return out;
    }
};

std::string messages(const OpResult& result)
{
    std::string out;
    for (const auto& d : result.diagnostics)
        out += d.message + "\n";
    return out;
}

void refused(const OpResult& result, const std::string& reason)
{
    if (result.ok || messages(result).find(reason) == std::string::npos)
        std::printf("  wanted '%s', got: %s\n", reason.c_str(), result.ok ? "ok" : messages(result).c_str());
    assert(! result.ok && messages(result).find(reason) != std::string::npos);
}

double rms(const StereoAudio& a, double from, double to)
{
    double sum = 0.0;
    const auto first = static_cast<std::size_t>(from * a.sampleRate), last = static_cast<std::size_t>(to * a.sampleRate);
    for (std::size_t i = first; i < last; ++i)
        sum += static_cast<double>(a.left[i]) * a.left[i];
    return std::sqrt(sum / static_cast<double>(last - first));
}

std::string textOf(const std::vector<VoiceWord>& words)
{
    std::string out;
    for (const auto& w : words)
        out += (out.empty() ? "" : " ") + w.text + ":" + std::to_string(w.syllables.size());
    return out;
}

// -- the words reach the MIDI file and are read back on their notes
void testWordsGoOnTheNotes(Rig& rig)
{
    const auto scored = rig.score(kWords);
    if (! scored.ok) std::printf("  %s\n", messages(scored).c_str());
    assert(scored.ok);

    std::vector<VoiceWord> words;
    std::string error;
    const bool read = readVoiceWords(rig.path("midi/voice.mid"), 120.0, words, error);
    assert(read);
    assert(textOf(words) == "Grave-shift:2 shuf-fle:2 toe:1 now,:1 Sparks:1 fly:1 off:1 the:1 an-vil,:2");
    const auto& shift = words[0].syllables[1].front();
    assert(shift.key == 54 && std::fabs(shift.start - 0.5) < 1e-6);
    const auto& sparks = words[4].syllables[0].front();
    assert(sparks.key == 52 && std::fabs(sparks.start - 4.0) < 1e-6);
    assert(std::fabs(words[8].syllables[1].front().start - 7.0) < 1e-6);

    // A held syllable takes two notes, and a note left out is not in the file.
    assert(rig.score("Grave-shift shuf-fle loom _ / . fly off the an-vil").ok);
    const bool again = readVoiceWords(rig.path("midi/voice.mid"), 120.0, words, error);
    assert(again);
    assert(textOf(words) == "Grave-shift:2 shuf-fle:2 loom,:1 fly:1 off:1 the:1 an-vil,:2");
    assert(words[2].syllables[0].size() == 2 && words[2].syllables[0][1].key == 54);
    assert(std::fabs(words[3].syllables[0][0].start - 4.5) < 1e-6);
}

// -- what is refused, with the line that is wrong
void testWrongWordsAreRefused(Rig& rig)
{
    refused(rig.score("Grave-shift shuf-fle toe now / Sparks fly off the anvil"), "line 2, have 5 syllables for the 6 notes of the pattern tune: \"Sparks fly off the anvil,\"");
    refused(rig.score("Grave-shift shuf-fle toe now"), "have 1 line, and the pattern tune is played 2 times there");
    refused(rig.score("_ shift shuf-fle toe now / Sparks fly off the an-vil"), "no syllable before it");
    refused(rig.score("", ""), "has no val:words for the singer");
    refused(rig.score(kWords, {}, "val:circuit \"bass.ttl\""), "which has no val:singer");
    refused(rig.score(kWords, {}, "val:singer \"caruso\""), "the one voice there is");
    refused(rig.score(kWords, {}, "val:singer \"gecko\" ; val:recorded true"), "also recorded");

    rig.write("song.ttl", songText("val:singer \"gecko\""));
    auto chord = scoreText(kWords);
    const auto at = chord.find("....|x...|....|x...|....|....|x...|....");
    chord.replace(at, 4, "x...");
    rig.write("score.ttl", chord);
    refused(rig.ops().scoreSong(rig.path("song.ttl"), {}), "two notes at once");

    std::vector<VoiceWord> words;
    std::string error;
    assert(rig.score(kWords).ok);
    assert(! readVoiceWords(rig.path("midi/bass.mid"), 120.0, words, error) && error.find("no word") != std::string::npos);
    assert(! readVoiceWords(rig.path("midi/none.mid"), 120.0, words, error) && error.find("cannot read") != std::string::npos);
}

void testTheVoiceChecksWords(Rig& rig)
{
    refused(rig.score("Grave-shift shuf-fle toe now / Sparks fly off the lo-om"), "'lo-om' is given 2 syllables and is said with 1");

    const auto guessed = rig.score("Zor-blat shuf-fle toe now / Sparks fly off the an-vil");
    assert(guessed.ok && guessed.value.find("not in the voice's dictionary") != std::string::npos && guessed.value.find("Zor-blat (") != std::string::npos);
    assert(guessed.value.find("anvil") == std::string::npos);

    assert(rig.score(kWords).value.find("warnings") == std::string::npos);
    const auto high = rig.score(kWords, {}, "val:singer \"gecko\"", 76);
    assert(high.ok && high.value.find("outside its instrument's range, E2 to D4") != std::string::npos);
}

// -- the stem: sung where the notes are and silent after them, through the part's circuit, and redone when a word changes
void testTheStemIsSung(Rig& rig)
{
    assert(rig.score(kWords).ok);
    const auto wavs = rig.path("wavs"), file = rig.path("song.ttl");
    const auto rendered = rig.ops().renderSong(file, {}, 2, wavs);
    if (! rendered.ok) std::printf("  %s\n", messages(rendered).c_str());
    assert(rendered.ok);

    StereoAudio dry;
    std::string error;
    const bool found = readAudioFile(wavs + "/voice.wav", dry, error);
    assert(found);
    assert(std::fabs(static_cast<double>(dry.frames()) / dry.sampleRate - 9.0) < 0.01);
    for (const double note : {0.0, 0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 4.5, 5.0, 5.5, 6.0, 7.0})
        assert(rms(dry, note + 0.05, note + 0.2) > 0.01);
    assert(rms(dry, 8.2, 8.9) < 1.0e-3);

    const auto song = rig.song();
    const auto folder = rig.directory.getFullPathName().toStdString();
    const bool noted = recordStems(song, folder, wavs, {"voice", "bass"});
    assert(noted && staleParts(song, folder, wavs).empty());
    assert(rig.score("Grave-shift shuf-fle toe now / Threads run through the loom now").ok);
    assert(staleParts(song, folder, wavs) == std::vector<std::string>{"voice"});

    assert(rig.score(kWords, {}, "val:singer \"gecko\" ; val:circuit \"half.ttl\"").ok);
    const auto through = rig.ops().renderSong(file, {"voice"}, 1, wavs);
    if (! through.ok) std::printf("  %s\n", messages(through).c_str());
    assert(through.ok);
    StereoAudio half;
    const bool foundHalf = readAudioFile(wavs + "/voice.wav", half, error);
    assert(foundHalf && half.frames() == dry.frames());
    const double ratio = rms(half, 0.0, 8.0) / rms(dry, 0.0, 8.0);
    assert(ratio > 0.49 && ratio < 0.51);
    assert(! juce::File(juce::String(wavs)).getChildFile(".voice-dry.wav").existsAsFile());

    // In a project with instruments the voice is its stem, since no plugin there sings it.
    const auto project = rig.path("t.rpp");
    const auto reaper = writeReaperProject(rig.song(), wavs, project, true, true, folder);
    assert(reaper.ok && reaper.tracks.size() == 2);
    const auto text = juce::File(juce::String(project)).loadFileAsString();
    assert(text.contains("wavs/voice.wav") && text.contains("midi/bass.mid") && ! text.contains("midi/voice.mid"));
    juce::File(juce::String(wavs + "/voice.wav")).deleteFile();
    const auto without = writeReaperProject(rig.song(), wavs, project, true, true, folder);
    assert(without.ok && without.tracks.size() == 1 && without.missing == std::vector<std::string>{"voice"});
}

} // namespace

int main()
{
    Rig rig;
    testWordsGoOnTheNotes(rig);
    testWrongWordsAreRefused(rig);
    if (canSing())
    {
        testTheVoiceChecksWords(rig);
        testTheStemIsSung(rig);
    }
    else
    {
        assert(rig.score(kWords).ok);
        refused(rig.ops().renderSong(rig.path("song.ttl"), {"voice"}, 1, rig.path("wavs")), "built without the singing voice");
        std::puts("  this build cannot sing: the sound was not tested");
    }
    std::puts("SongVoiceTest passed");
    return 0;
}
