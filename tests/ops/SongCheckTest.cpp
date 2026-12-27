// tests/ops/SongCheckTest.cpp
//
// Checking rendered stems against the score: a bar that has notes and no sound is found by its number, a stem that
// plays where the score says is clean, and a missing wav or an empty MIDI file is named.

#include "valis/AudioFile.h"
#include "valis/Song.h"
#include "valis/SongCheck.h"
#include "valis/TurtleStore.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

using namespace valis;

namespace {

constexpr double kRate = 48000.0;

void writeMidi(const juce::File& file, const std::vector<int>& bars)
{
    constexpr int ppq = 480;
    juce::MidiMessageSequence sequence;
    for (const int bar : bars)                      // 4/4: a bar is four beats
    {
        sequence.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), bar * 4.0 * ppq);
        sequence.addEvent(juce::MidiMessage::noteOff(1, 60), (bar * 4.0 + 1.0) * ppq);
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

StereoAudio tone(double seconds, double soundUntil)
{
    StereoAudio audio;
    audio.sampleRate = kRate;
    const auto n = static_cast<std::size_t>(seconds * kRate);
    audio.left.assign(n, 0.0f);
    for (std::size_t i = 0; i < n && static_cast<double>(i) / kRate < soundUntil; ++i)
        audio.left[i] = 0.3f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 440.0 * static_cast<double>(i) / kRate));
    audio.right = audio.left;
    return audio;
}

StereoAudio sine(double seconds, double hz, double from, double until)
{
    StereoAudio audio;
    audio.sampleRate = kRate;
    const auto n = static_cast<std::size_t>(seconds * kRate);
    audio.left.assign(n, 0.0f);
    for (std::size_t i = 0; i < n; ++i)
    {
        const double t = static_cast<double>(i) / kRate;
        if (t >= from && t < until)
            audio.left[i] = 0.3f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * hz * t));
    }
    audio.right = audio.left;
    return audio;
}

const StemReport* find(const SongCheckResult& r, const std::string& name)
{
    for (const auto& s : r.stems)
        if (s.name == name) return &s;
    return nullptr;
}

bool mentions(const StemReport& s, const std::string& text)
{
    for (const auto& p : s.problems)
        if (p.find(text) != std::string::npos) return true;
    return false;
}

} // namespace

int main()
{
    const auto directory = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("valis-song-check-test");
    directory.deleteRecursively();
    directory.createDirectory();
    const auto root = directory.getFullPathName().toStdString();

    // 120 bpm in 4/4: a bar is 2 s. Four bars.
    const char* text = R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:check#> .
:s a val:Song ; val:tempo 120 ; val:hasSection :a ; val:hasPart :good , :cut , :nowav , :empty .
:a a val:Section ; val:index 1 ; val:bars 4 .
:good  a val:Part ; val:index 1 ; val:circuit "x.ttl" .
:cut   a val:Part ; val:index 2 ; val:circuit "x.ttl" .
:nowav a val:Part ; val:index 3 ; val:circuit "x.ttl" .
:empty a val:Part ; val:index 4 ; val:circuit "x.ttl" .
)";
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> errors;
    const bool parsed = store.parse(text, "urn:test:check", errors);
    assert(parsed);
    Song song;
    std::vector<Diagnostic> diagnostics;
    const bool read = Song::read(store, song, diagnostics);
    assert(read);

    writeMidi(directory.getChildFile("midi/good.mid"), {0, 1, 2, 3});
    writeMidi(directory.getChildFile("midi/cut.mid"), {0, 1, 2, 3});
    writeMidi(directory.getChildFile("midi/nowav.mid"), {0});
    writeMidi(directory.getChildFile("midi/empty.mid"), {});

    std::string error;
    bool written = writeWavFile(root + "/wavs/good.wav", tone(8.0, 8.0), error);
    assert(written);
    written = writeWavFile(root + "/wavs/cut.wav", tone(8.0, 4.0), error);      // sounds in bars 1 and 2 only
    assert(written);
    written = writeWavFile(root + "/wavs/empty.wav", tone(8.0, 8.0), error);
    assert(written);

    const auto result = checkSongStems(song, root, root + "/wavs");
    assert(! result.ok && result.stems.size() == 4);

    const auto* good = find(result, "good");
    assert(good != nullptr && good->problems.empty() && good->notes == 4 && good->bars.size() == 4);
    assert(good->rmsDb > -20.0 && good->rmsDb < -10.0);                         // 0.3 sine: -13.4 dB
    assert(good->bars[2].notes == 1 && good->bars[2].section == "a");

    const auto* cut = find(result, "cut");
    assert(cut != nullptr && cut->silentBars == std::vector<int>({3, 4}));
    assert(mentions(*cut, "bars that have notes: 3, 4"));
    assert(cut->bars[0].rmsDb > -20.0 && cut->bars[3].rmsDb < -100.0);

    const auto* nowav = find(result, "nowav");
    assert(nowav != nullptr && ! nowav->found && mentions(*nowav, "no wav"));

    const auto* empty = find(result, "empty");
    assert(empty != nullptr && mentions(*empty, "holds no notes"));

    // Notes are placed by stream position: a note-on at the very start of the last bar belongs to that bar.
    assert(good->bars[3].notes == 1 && good->bars[0].notes == 1);

    // A bar that is not a whole number of samples: at 170 bpm it is 67764.7 samples long, so a note on the bar line
    // is placed on a sample just before or just after the exact line. It belongs to the bar that starts there, in
    // every bar and not only the ones the rounding favours.
    {
        const char* fast = R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:fast#> .
:s a val:Song ; val:tempo 170 ; val:hasSection :a ; val:hasPart :p .
:a a val:Section ; val:index 1 ; val:bars 24 .
:p a val:Part ; val:index 1 ; val:circuit "x.ttl" .
)";
        rdf::TurtleStore fastStore;
        std::vector<rdf::ParseError> fastErrors;
        const bool fastParsed = fastStore.parse(fast, "urn:test:fast", fastErrors);
        assert(fastParsed);
        Song fastSong;
        std::vector<Diagnostic> fastDiagnostics;
        const bool fastRead = Song::read(fastStore, fastSong, fastDiagnostics);
        assert(fastRead);

        std::vector<int> everyBar;
        for (int bar = 0; bar < 24; ++bar)
            everyBar.push_back(bar);
        writeMidi(directory.getChildFile("midi/p.mid"), everyBar);
        written = writeWavFile(root + "/wavs/p.wav", tone(24 * 240.0 / 170.0 + 1.0, 1000.0), error);
        assert(written);

        const auto fastResult = checkSongStems(fastSong, root, root + "/wavs");
        const auto* p = find(fastResult, "p");
        assert(p != nullptr && p->notes == 24 && p->bars.size() == 24);
        for (const auto& bar : p->bars)
            assert(bar.notes == 1);
        assert(p->problems.empty());
    }

    // A note played 15 ms ahead of bar 3 by an instrument that is slow to speak belongs to bar 3, and bar 2 is not
    // called silent. One played 100 ms ahead belongs to bar 2, which is.
    for (const double ahead : { 0.015, 0.1 })
    {
        rdf::TurtleStore store;
        std::vector<rdf::ParseError> errors;
        const char* text = R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:ahead#> .
:s a val:Song ; val:tempo 120 ; val:hasSection :a ; val:hasPart :p .
:a a val:Section ; val:index 1 ; val:bars 4 .
:p a val:Part ; val:index 1 ; val:circuit "x.ttl" .
)";
        const bool loaded = store.parse(text, "urn:test:fast", errors);
        assert(loaded);
        Song looseSong;
        std::vector<Diagnostic> looseDiagnostics;
        const bool read = Song::read(store, looseSong, looseDiagnostics);
        assert(read);

        juce::MidiMessageSequence sequence;
        const double tick = (4.0 - ahead) * 960.0;      // 480 ticks a beat, two beats a second
        sequence.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), tick);
        sequence.addEvent(juce::MidiMessage::noteOff(1, 60), tick + 960.0);
        juce::MidiFile midi;
        midi.setTicksPerQuarterNote(480);
        midi.addTrack(sequence);
        const auto file = directory.getChildFile("midi/p.mid");
        file.deleteFile();
        {
            juce::FileOutputStream out(file);
            midi.writeTo(out);
        }
        auto audio = tone(9.0, 9.0);
        const auto speaks = static_cast<std::size_t>(4.2 * kRate);
        std::fill_n(audio.left.begin(), speaks, 0.0f);
        std::fill_n(audio.right.begin(), speaks, 0.0f);
        written = writeWavFile(root + "/wavs/p.wav", audio, error);
        assert(written);

        const auto looseResult = checkSongStems(looseSong, root, root + "/wavs");
        const auto* p = find(looseResult, "p");
        assert(p != nullptr && p->notes == 1);
        const auto expected = ahead < 0.05 ? std::vector<int>{} : std::vector<int>{ 2 };
        assert(p->silentBars == expected);
    }

    // A stem over full scale is written as a 24-bit wav, which flattens it at 1.0 and never above. It is still clipped. One that only
    // touches full scale at the top of each cycle is not.
    for (const float gain : { 1.0f, 3.0f })
    {
        auto loud = tone(8.0, 8.0);
        float peak = 0.0f;
        for (const float v : loud.left)
            peak = std::max(peak, std::fabs(v));
        for (auto* side : { &loud.left, &loud.right })
            for (auto& v : *side)
                v *= gain / peak;
        written = writeWavFile(root + "/wavs/good.wav", loud, error);
        assert(written);
        const auto loudResult = checkSongStems(song, root, root + "/wavs");
        assert(find(loudResult, "good")->peak <= 1.0);
        assert(find(loudResult, "good")->clipped == (gain > 1.0f));
        assert(mentions(*find(loudResult, "good"), "clip") == (gain > 1.0f));
    }

    // Clashes: two parts with most of their energy in the same band in the same bars. A part in another band, and one
    // whose high-pass in the mix takes it out of the band, are not counted.
    {
        rdf::TurtleStore clashStore;
        std::vector<rdf::ParseError> clashErrors;
        const bool clashParsed = clashStore.parse(R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:clash#> .
:s a val:Song ; val:tempo 120 ; val:hasSection :a , :b ; val:hasPart :low , :late , :mid , :cut .
:a a val:Section ; val:index 1 ; val:bars 2 .
:b a val:Section ; val:index 2 ; val:bars 2 .
:low  a val:Part ; val:index 1 ; val:circuit "x.ttl" .
:late a val:Part ; val:index 2 ; val:circuit "x.ttl" .
:mid  a val:Part ; val:index 3 ; val:circuit "x.ttl" .
:cut  a val:Part ; val:index 4 ; val:circuit "x.ttl" ; val:highpass 1000 .
)", "urn:test:clash", clashErrors);
        assert(clashParsed);
        Song clashSong;
        const bool clashRead = Song::read(clashStore, clashSong, diagnostics);
        assert(clashRead);
        writeMidi(directory.getChildFile("midi/low.mid"), {0, 1, 2, 3});
        writeMidi(directory.getChildFile("midi/late.mid"), {2, 3});
        writeMidi(directory.getChildFile("midi/mid.mid"), {0, 1, 2, 3});
        writeMidi(directory.getChildFile("midi/cut.mid"), {0, 1, 2, 3});
        written = writeWavFile(root + "/wavs/low.wav", sine(8.0, 100.0, 0.0, 8.0), error);
        assert(written);
        written = writeWavFile(root + "/wavs/late.wav", sine(8.0, 100.0, 4.0, 8.0), error);     // bars 3 and 4
        assert(written);
        written = writeWavFile(root + "/wavs/mid.wav", sine(8.0, 1200.0, 0.0, 8.0), error);
        assert(written);
        written = writeWavFile(root + "/wavs/cut.wav", sine(8.0, 100.0, 0.0, 8.0), error);
        assert(written);
        const auto clashed = checkSongStems(clashSong, root, root + "/wavs");
        assert(clashed.clashes.size() == 1);
        const auto& c = clashed.clashes.front();
        assert(c.first == "low" && c.second == "late" && c.band == "40-160 Hz" && c.bars == 2);
        assert(c.sections == std::vector<std::string>{ "b" } && c.sharedOnsets == 1.0);
        assert(clashed.ok);     // a clash is not a problem
    }

    directory.deleteRecursively();
    std::puts("SongCheckTest passed");
    return 0;
}
