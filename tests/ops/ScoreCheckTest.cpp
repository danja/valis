// tests/ops/ScoreCheckTest.cpp
//
// The slips a score can hold while it reads without a fault, and the pattern library in scripts/song/styles, which must hold none of them, must join
// the score an agent starts from, and must play only drums that its kit has.

#include "valis/ScoreCheck.h"
#include "valis/ScoreWrite.h"
#include "valis/TurtleStore.h"

#include <juce_core/juce_core.h>

#include <cassert>
#include <cstdio>
#include <regex>
#include <set>
#include <string>
#include <vector>

using namespace valis;

namespace {

const std::string kPrefix = "@prefix val: <http://purl.org/stuff/valis/> .\n@prefix : <urn:check#> .\n";

Song readSong(const std::string& text)
{
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> errors;
    std::vector<Diagnostic> diagnostics;
    Song song;
    const bool ok = store.parse(text, "urn:check", errors) && Song::read(store, song, diagnostics);
    assert(ok);
    return song;
}

Score readScore(const Song& song, const std::string& text)
{
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> errors;
    std::vector<Diagnostic> diagnostics;
    Score score;
    const bool ok = store.parse(text, "urn:check", errors) && Score::read(store, song, score, diagnostics);
    for (const auto& e : errors) std::printf("  %s\n", e.toString().c_str());
    for (const auto& d : diagnostics) std::printf("  %s\n", d.message.c_str());
    assert(ok);
    return score;
}

Song twoSections()
{
    return readSong(kPrefix + ":s a val:Song ; val:tempo 120 ; val:hasSection :intro , :verse ; val:hasPart :kit , :lead .\n"
        ":intro a val:Section ; val:index 1 ; val:bars 8 . :verse a val:Section ; val:index 2 ; val:bars 16 .\n"
        ":kit a val:Part ; val:circuit \"k.ttl\" . :lead a val:Part ; val:circuit \"l.ttl\" .\n");
}

/// The warnings of a score with one pattern, `name`, and the given plays, each the inside of a val:Play.
std::vector<std::string> warningsOf(const std::string& pattern, const std::vector<std::string>& plays, const std::string& spare = {})
{
    const auto song = twoSections();
    std::string text = kPrefix + ":score a val:Score ; val:hasPattern :one" + (spare.empty() ? "" : " , :spare") + " ";
    std::string bodies = ":one a val:Pattern ; " + pattern + " .\n" + (spare.empty() ? "" : ":spare a val:Pattern ; " + spare + " .\n");
    for (std::size_t i = 0; i < plays.size(); ++i)
    {
        text += "; val:hasPlay :p" + std::to_string(i) + " ";
        bodies += ":p" + std::to_string(i) + " a val:Play ; val:pattern :one ; " + plays[i] + " .\n";
    }
    return weakSpots(song, readScore(song, text + ".\n" + bodies));
}

const std::string kBeat = "val:hasLane [ val:key 36 ; val:steps \"x...x...x...x...\" ]";
const std::string kRest4 = "................................................";
const std::string kIntro = "val:section \"intro\" ; val:part \"kit\"";

std::string tune(const std::string& length, const std::string& more = {})
{
    const auto lane = [&](int key, const std::string& bar) { return "[ val:key " + std::to_string(key) + " ; val:length " + length + " ; val:gate 1 ; val:steps \"" + bar + kRest4 + "\" ]"; };
    return "val:bars 4 ; val:hasLane " + lane(60, "x...x...........") + " , " + lane(62, "........x.......") + " , " + lane(64, "............x...") + more;
}

void testALaneWithNoHitsIsNamed()
{
    const auto bad = warningsOf(kBeat + " , [ val:key 42 ; val:steps \"................\" ] , [ val:key 46 ; val:steps \"----------------\" ]", {kIntro});
    assert(bad.size() == 1);
    assert(bad[0].find("pattern one has a lane with no hits (key 42, key 46)") == 0);
    assert(warningsOf(kBeat, {kIntro}).empty());
    // nobody hears a pattern that is not played
    assert(warningsOf(kBeat, {kIntro}, "val:hasLane [ val:key 42 ; val:steps \"................\" ]").empty());
}

void testAPatternPlayedTwiceAtOnceIsNamed()
{
    const auto bad = warningsOf(kBeat, {kIntro, kIntro + " ; val:fromBar 5 ; val:toBar 6"});
    assert(bad.size() == 1);
    assert(bad[0].find("kit plays pattern one twice at once in intro, in 2 of its bars from bar 5") == 0);

    assert(warningsOf(kBeat, {kIntro + " ; val:toBar 4", kIntro + " ; val:fromBar 5"}).empty());
    assert(warningsOf(kBeat, {kIntro, "val:section \"verse\" ; val:part \"kit\""}).empty());
    assert(warningsOf(kBeat, {kIntro, "val:section \"intro\" ; val:part \"lead\""}).empty());
    // two plays that take turns: bars 1, 3, 5, 7 and bars 2, 4, 6, 8
    assert(warningsOf(kBeat, {kIntro + " ; val:every 2", kIntro + " ; val:every 2 ; val:fromBar 2"}).empty());
    // where both rest nothing is doubled: only bar 5 is, of the four they share
    const auto once = warningsOf(kBeat, {kIntro + " ; val:every 4", kIntro + " ; val:every 4 ; val:fromBar 5"});
    assert(once.size() == 1 && once[0].find("in 1 of its bars from bar 5") != std::string::npos);
    // a round: the same pattern of two bars, a bar apart, is never at the same place twice
    const std::string two = "val:bars 2 ; val:hasLane [ val:key 36 ; val:steps \"x...x...x...x...x.......x.......\" ]";
    assert(warningsOf(two, {kIntro, kIntro + " ; val:fromBar 2"}).empty());
}

void testATuneWithHardlyAnyNotesIsNamed()
{
    const auto bad = warningsOf(tune("4"), {kIntro});
    assert(bad.size() == 1);
    assert(bad[0].find("pattern one has 4 notes in 4 bars") == 0);
    assert(warningsOf(tune("12"), {kIntro}).empty());                       // held, as a drone is
    assert(warningsOf(tune("4", " , [ val:key 65 ; val:steps \"..x............." + kRest4 + "\" ]"), {kIntro}).empty());    // five notes
    // two lanes are a figure and not a tune
    assert(warningsOf("val:bars 4 ; val:hasLane [ val:key 60 ; val:steps \"x..............." + kRest4 + "\" ] , [ val:key 62 ; val:steps \"....x..........." + kRest4 + "\" ]", {kIntro}).empty());
}

/// The verse in D minor with a chord a bar, Dm Bb F C, on `chords`, and a lead that plays `note` for `length` steps on the ninth step of bar 2, over the Bb.
std::vector<std::string> clashOf(int note, const std::string& length = "4", const std::string& chords = "val:section \"verse\" ; val:part \"kit\"",
                                 const std::string& tonality = " ; val:tonality \"D minor\"", const std::map<std::string, std::set<int>>& sounds = {},
                                 const std::string& leadMore = "", bool fewChords = false)
{
    const std::string progression = fewChords ? "Dm Bb" : "Dm Bb F C", declared = fewChords ? ":Dm , :Bb" : ":Dm , :Bb , :F , :C";
    const auto song = readSong(kPrefix + ":s a val:Song ; val:tempo 120 ; val:hasSection :intro , :verse ; val:hasPart :kit , :lead" + tonality + " .\n"
        ":intro a val:Section ; val:index 1 ; val:bars 8 . :verse a val:Section ; val:index 2 ; val:bars 8 .\n"
        ":kit a val:Part ; val:circuit \"k.ttl\" . :lead a val:Part ; val:circuit \"l.ttl\" .\n");
    const std::string rest = "................";
    return weakSpots(song, readScore(song, kPrefix + ":score a val:Score ; val:progression \"" + progression + "\" ; val:hasChord " + declared + " ; val:hasPattern :held , :tune ; val:hasPlay :a , :b .\n"
        ":Dm a val:Chord ; val:root 38 ; val:tones \"62 65 69\" . :Bb a val:Chord ; val:root 34 ; val:tones \"58 62 65\" .\n"
        ":F a val:Chord ; val:root 29 ; val:tones \"57 60 65\" . :C a val:Chord ; val:root 36 ; val:tones \"55 60 64\" .\n"
        ":held a val:Pattern ; val:hasLane [ val:voice \"chord\" ; val:steps \"x...............\" ; val:length 16 ] .\n"
        ":tune a val:Pattern ; val:bars 4 ; val:hasLane [ val:key " + std::to_string(note) + " ; val:length " + length + " ; val:steps \"" + rest + "........x......." + rest + rest + "\" ] .\n"
        ":a a val:Play ; val:pattern :held ; " + chords + " . :b a val:Play ; val:pattern :tune ; val:section \"verse\" ; val:part \"lead\"" + leadMore + " .\n"), sounds);
}

void testAHeldNoteThatClashesWithItsChordIsNamed()
{
    const auto bad = clashOf(71);
    assert(bad.size() == 1);
    assert(bad[0].find("pattern tune holds key 71 (B) against the chord Bb (lead, first in verse bar 2)") == 0);
    assert(bad[0].find("nearest are 70 (Bb) and 74 (D)") != std::string::npos);
    assert(clashOf(66).size() == 1);                                        // F# against the F of the chord
    assert(clashOf(70).empty());                                            // a tone of the chord
    assert(clashOf(69).empty());                                            // a semitone from it, but the song's own: a leaning note
    assert(clashOf(68).empty());                                            // strange, but a whole tone from every tone
    assert(clashOf(71, "2").empty());                                       // passing: too short to be heard as wrong
    assert(clashOf(71, "4", "val:section \"intro\" ; val:part \"kit\"").empty());   // nothing plays the chord there
    // a bar later the tune's second bar falls on the F
    const auto later = clashOf(71, "4", "val:section \"verse\" ; val:part \"kit\"", " ; val:tonality \"D minor\"", {}, " ; val:fromBar 2");
    assert(later.size() == 1 && later[0].find("against the chord F (lead, first in verse bar 3)") != std::string::npos);
    // these chords fill the scale, so the key need not be named; a key of another sort lets the note in
    assert(clashOf(71, "4", "val:section \"verse\" ; val:part \"kit\"", "").size() == 1);
    assert(clashOf(71, "4", "val:section \"verse\" ; val:part \"kit\"", " ; val:tonality \"D dorian\"").empty());
    // a lane is heard where it is transposed to, and that is the key named
    assert(clashOf(70, "4 ; val:transpose 1").size() == 1 && clashOf(71, "4 ; val:transpose -1").empty());
    // two chords and no key named: nothing says what is strange
    assert(clashOf(71, "4", "val:section \"verse\" ; val:part \"kit\"", " ; val:tonality \"D triadMinor\"", {}, "", true).empty());
    // key 71 of the lead's circuit is a sound and not a B
    assert(clashOf(71, "4", "val:section \"verse\" ; val:part \"kit\"", " ; val:tonality \"D minor\"", { { "lead", { 71 } } }).empty());
    assert(clashOf(71, "4", "val:section \"verse\" ; val:part \"kit\"", " ; val:tonality \"D minor\"", { { "kit", { 71 } } }).size() == 1);
}

void testTheKeysThatACircuitGivesASoundOfTheirOwn()
{
    assert(soundKeys(":a val:note 36 .\n  file=a.ogg key=60 loopEnd=9\n# key=61 and val:note 62\n monkey=63 val:note  64 .") == (std::set<int>{ 36, 60, 64 }));
    assert(soundKeys(":harp a val:Circuit .").empty());
}

void testTheRangeThatACircuitStates()
{
    const auto both = keyRange(":g a val:Circuit ;\n  val:lowestKey 33 ; val:highestKey 60 ;\n");
    assert(both && both->lowest == 33 && both->highest == 60);
    assert(! keyRange(":g a val:Circuit ; val:lowestKey 33 ."));
    assert(! keyRange(":g val:lowestKey 60 ; val:highestKey 33 ."));
    assert(! keyRange("# val:lowestKey 33 ; val:highestKey 60"));
}

/// A bass in the verse that follows the chords F C, whose roots are `f` and `c`, and holds key `own` in the intro.
std::vector<std::string> rangeOf(int f, int c, int own, const std::map<std::string, KeyRange>& ranges, const std::string& more = "")
{
    const auto song = twoSections();
    return outOfRange(song, readScore(song, kPrefix + ":score a val:Score ; val:progression \"F C\" ; val:hasChord :F , :C ; val:hasPattern :walk , :hold ; val:hasPlay :a , :b .\n"
        ":F a val:Chord ; val:root " + std::to_string(f) + " ; val:tones \"57 60 65\" . :C a val:Chord ; val:root " + std::to_string(c) + " ; val:tones \"55 60 64\" .\n"
        ":walk a val:Pattern ; val:hasLane [ val:voice \"root\" ; val:steps \"x.......x.......\"" + more + " ] .\n"
        ":hold a val:Pattern ; val:hasLane [ val:key " + std::to_string(own) + " ; val:steps \"x...............\" ] .\n"
        ":a a val:Play ; val:pattern :walk ; val:section \"verse\" ; val:part \"lead\" ; val:toBar 4 . :b a val:Play ; val:pattern :hold ; val:section \"intro\" ; val:part \"lead\" ; val:toBar 1 .\n"), ranges);
}

void testAPartOutsideItsInstrumentsRangeIsNamed()
{
    const std::map<std::string, KeyRange> bass{ { "lead", { 33, 60 } } };
    assert(rangeOf(41, 36, 40, bass).empty());
    assert(rangeOf(33, 60, 40, bass).empty());                              // the ends are in it
    assert(rangeOf(41, 72, 40, {}).empty());                                // a circuit that states none
    assert(rangeOf(41, 72, 40, { { "kit", { 33, 60 } } }).empty());         // and a part that has no plays

    // Three octaves up on one chord, as a guitarron once was.
    const auto high = rangeOf(41, 72, 40, bass);
    assert(high.size() == 1);
    std::printf("  %s\n", high[0].c_str());
    assert(high[0] == "lead plays 4 of its 9 notes outside its instrument's range, A1 to C4 (keys 33 to 60): key 72, in verse bars 2 to 4; from pattern walk on chord C. 1 octave lower they fit");
    assert(rangeOf(41, 36, 40, bass, " ; val:octave 3").front().find("keys 72 to 77") != std::string::npos);

    const auto low = rangeOf(41, 36, 28, bass);                             // a key the pattern gives itself, so no chord is named
    assert(low.size() == 1 && low[0].find("1 of its 9 notes") != std::string::npos && low[0].find("key 28, in intro bar 1; from pattern hold. 1 octave higher") != std::string::npos);
    const auto either = rangeOf(20, 72, 40, bass);                          // both ways: no one shift mends it
    assert(either.size() == 1 && either[0].find("they fit") == std::string::npos && either[0].find("keys 20 to 72") != std::string::npos);
}

void testEveryStyleJoinsTheStarterScoreAndPlaysOnlyDrumsItsKitHas()
{
    const juce::File root(VALIS_ROOT_DIR), circuits = root.getChildFile("circuits");
    const auto starter = root.getChildFile("scripts/song/starter");
    const auto song = readSong(starter.getChildFile("song.ttl").loadFileAsString().toStdString());
    auto text = starter.getChildFile("score.ttl").loadFileAsString().toStdString();
    assert(weakSpots(song, readScore(song, text)).empty());

    const std::regex head("^# style ([a-z-]+): .*BPM.*; kit ([a-z0-9-]+); bass ([a-z0-9-]+); chords ([a-z0-9-]+); swing 0\\.[5-7][0-9]?\n");
    const auto files = root.getChildFile("scripts/song/styles").findChildFiles(juce::File::findFiles, false, "*.ttl");
    assert(files.size() >= 10);
    std::vector<std::pair<std::string, std::string>> styles;
    for (const auto& file : files)
    {
        const auto body = file.loadFileAsString().toStdString();
        std::smatch m;
        const bool headed = std::regex_search(body, m, head);
        if (! headed)
            std::printf("  %s: its first line is not in the form of the others\n", file.getFileName().toRawUTF8());
        assert(headed && m[1] == file.getFileNameWithoutExtension().toStdString());
        assert(circuits.getChildFile(juce::String(m[3].str()) + ".ttl").existsAsFile() && circuits.getChildFile(juce::String(m[4].str()) + ".ttl").existsAsFile());
        styles.emplace_back(m[1], m[2]);
        text += "\n" + body;
    }

    // All of them at once, as a song that changes style uses them, and every pattern played.
    std::string plays;
    int n = 0;
    for (const auto& style : styles)
        for (const auto* kind : { "beat", "lift", "thin", "bass", "chords" })
        {
            const auto id = ":style-play-" + std::to_string(n++);
            plays += ":score val:hasPlay " + id + " . " + id + " a val:Play ; val:section \"" + song.sections.front().name + "\" ; val:part \"kit\" ; val:pattern :" + style.first + "-" + kind + " .\n";
        }
    const auto score = readScore(song, text + "\n" + plays);
    for (const auto& weak : weakSpots(song, score))
    {
        std::printf("  %s\n", weak.c_str());
        assert(false);
    }
    bool roomForAll = true;
    for (const auto& [style, kit] : styles)
    {
        // The beat leaves room for ghost notes: a fill that adds nothing refuses the whole score.
        const auto one = twoSections();
        const auto filled = readScore(one, kPrefix
            + ":score a val:Score ; val:progression \"C\" ; val:hasChord :C ; val:hasPlay :p ; val:hasFill :f .\n:C a val:Chord ; val:root 36 ; val:tones \"60 64 67\" .\n"
            + root.getChildFile("scripts/song/styles").getChildFile(juce::String(style) + ".ttl").loadFileAsString().toStdString()
            + ":p a val:Play ; val:section \"verse\" ; val:part \"kit\" ; val:pattern :" + style + "-beat .\n"
            + ":f a val:Fill ; val:part \"kit\" ; val:every 2 ; val:amount 0.25 ; val:vary true .\n");
        std::vector<ScoreNote> notes;
        std::string error;
        if (! expandScorePart(one, filled, "kit", notes, error))
        {
            std::printf("  %s-beat has no room for ghost notes: %s\n", style.c_str(), error.c_str());
            roomForAll = false;
        }
        const auto has = soundKeys(circuits.getChildFile(juce::String(kit) + ".ttl").loadFileAsString().toStdString());
        for (const auto* kind : { "beat", "lift", "thin" })
            for (const auto& lane : score.patterns.at(style + "-" + kind).lanes)
            {
                if (has.count(lane.key) == 0)
                    std::printf("  %s-%s plays key %d, which %s does not have\n", style.c_str(), kind, lane.key, kit.c_str());
                assert(lane.voice.empty() && has.count(lane.key) == 1);
            }
        for (const auto* kind : { "bass", "chords" })
            for (const auto& lane : score.patterns.at(style + "-" + kind).lanes)
                assert(! lane.voice.empty());       // so that it follows the song's own chords
    }
    assert(roomForAll);
}

} // namespace

int main()
{
    testALaneWithNoHitsIsNamed();
    testAPatternPlayedTwiceAtOnceIsNamed();
    testATuneWithHardlyAnyNotesIsNamed();
    testAHeldNoteThatClashesWithItsChordIsNamed();
    testTheKeysThatACircuitGivesASoundOfTheirOwn();
    testTheRangeThatACircuitStates();
    testAPartOutsideItsInstrumentsRangeIsNamed();
    testEveryStyleJoinsTheStarterScoreAndPlaysOnlyDrumsItsKitHas();
    std::printf("ScoreCheckTest: all passed\n");
    return 0;
}
