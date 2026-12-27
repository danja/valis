// src/ops/ScoreCheck.cpp
#include "valis/ScoreCheck.h"

#include <algorithm>
#include <array>
#include <regex>
#include <sstream>
#include <tuple>

namespace valis {

namespace {

int hitsOf(const ScoreLane& lane)
{
    return static_cast<int>(std::count_if(lane.steps.begin(), lane.steps.end(), [](char c) { return c == 'x' || c == 'X'; }));
}

std::string nameOf(const ScoreLane& lane)
{
    return lane.key >= 0 ? "key " + std::to_string(lane.key) : lane.voice;
}

/// A tune is written as a lane for each key over several bars. One with no more than a note a bar, and those not held, is more likely a tune left
/// unfinished than a sparse one.
bool isThinTune(const ScorePattern& pattern, int& notes)
{
    notes = 0;
    double held = 0.0;
    for (const auto& lane : pattern.lanes)
    {
        if (lane.key < 0)
            return false;
        notes += hitsOf(lane);
        held += hitsOf(lane) * lane.length * lane.gate;
    }
    return pattern.bars >= 2 && pattern.lanes.size() >= 3 && notes <= pattern.bars
        && held < 0.5 * static_cast<double>(pattern.lanes.front().steps.size());
}

int pitchClass(int key) { return ((key % 12) + 12) % 12; }

std::string noteName(int key)
{
    static const std::array<const char*, 12> names{ "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return names[static_cast<std::size_t>(pitchClass(key))];
}

/// The pitch classes a note may have without being strange to the song: its scale and every tone of its chords. Empty if that cannot be told, which is so
/// for a song that names no scale known here and whose chords do not fill one.
std::set<int> homeNotes(const Song& song, const Score& score)
{
    static const std::map<std::string, std::vector<int>> scales{
        { "major", { 0, 2, 4, 5, 7, 9, 11 } }, { "minor", { 0, 2, 3, 5, 7, 8, 10 } }, { "harmonicMinor", { 0, 2, 3, 5, 7, 8, 11 } },
        { "melodicMinor", { 0, 2, 3, 5, 7, 9, 11 } }, { "dorian", { 0, 2, 3, 5, 7, 9, 10 } }, { "phrygian", { 0, 1, 3, 5, 7, 8, 10 } },
        { "lydian", { 0, 2, 4, 6, 7, 9, 11 } }, { "mixolydian", { 0, 2, 4, 5, 7, 9, 10 } } };
    std::set<int> home;
    for (const auto& [name, chord] : score.chords)
        for (const int tone : chord.tones)
            home.insert(pitchClass(tone));
    const auto scale = scales.find(song.scale);
    if (song.tonic >= 0 && scale != scales.end())
        for (const int step : scale->second)
            home.insert(pitchClass(song.tonic + step));
    return home.size() < 7 ? std::set<int>{} : home;
}

/// The chord a play has in a bar of its section, or null.
const ScoreChord* chordAt(const Score& score, const ScorePlay& play, int bar)
{
    std::vector<std::string> names = score.progression;
    if (! play.progression.empty())
    {
        std::istringstream in(play.progression);
        names.clear();
        for (std::string w; in >> w;)
            names.push_back(w);
    }
    if (names.empty())
        return nullptr;
    return &score.chords.at(names[static_cast<std::size_t>((bar - 1) / score.barsPerChord) % names.size()]);
}

/// The bar of its pattern that a play is at in a bar of its section, or -1 where it rests.
int patternBar(const ScorePattern& pattern, const ScorePlay& play, int bar, int sectionBars)
{
    if (bar < play.fromBar || bar > (play.toBar == 0 ? sectionBars : play.toBar))
        return -1;
    const int into = (bar - play.fromBar) % (play.every > 0 ? play.every : pattern.bars);
    return into < pattern.bars ? into : -1;
}

/// Notes of a tune held for half a beat or more, a semitone from a tone of a chord some part plays in that bar, and strange to the song.
void findClashes(const Song& song, const Score& score, const std::map<std::string, std::set<int>>& sounds, std::vector<std::string>& found)
{
    const auto home = homeNotes(song, score);
    if (home.empty())
        return;
    struct Clash { std::string where; std::set<std::string> parts; int below = 0, above = 0; };
    std::map<std::tuple<std::string, int, std::string>, Clash> clashes;    // by pattern, key and chord
    for (const auto& section : song.sections)
        for (int bar = 1; bar <= section.bars; ++bar)
        {
            std::map<std::string, std::set<int>> heard;                     // the chords played in this bar, by name
            for (const auto& play : score.plays)
            {
                const auto& pattern = score.patterns.at(play.pattern);
                if (play.section != section.name || patternBar(pattern, play, bar, section.bars) < 0
                    || std::none_of(pattern.lanes.begin(), pattern.lanes.end(), [](const ScoreLane& l) { return l.voice == "chord"; }))
                    continue;
                if (const auto* chord = chordAt(score, play, bar))
                    for (const int tone : chord->tones)
                        heard[chord->name].insert(pitchClass(tone));
            }
            if (heard.empty())
                continue;
            for (const auto& play : score.plays)
            {
                if (play.section != section.name)
                    continue;
                const auto& pattern = score.patterns.at(play.pattern);
                const int into = patternBar(pattern, play, bar, section.bars);
                if (into < 0)
                    continue;
                const auto own = sounds.find(play.part);
                const auto steps = static_cast<std::size_t>(song.beatsPerBar * pattern.stepsPerBeat);
                for (const auto& lane : pattern.lanes)
                {
                    const int key = lane.key + lane.transpose;
                    if (lane.key < 0 || lane.length * lane.gate / pattern.stepsPerBeat < 0.5 || home.count(pitchClass(key)) == 1
                        || (own != sounds.end() && own->second.count(key) == 1)
                        || lane.steps.substr(static_cast<std::size_t>(into) * steps, steps).find_first_of("xX") == std::string::npos)
                        continue;
                    for (const auto& [name, tones] : heard)
                    {
                        if (tones.count(pitchClass(key - 1)) == 0 && tones.count(pitchClass(key + 1)) == 0)
                            continue;
                        auto& clash = clashes[{ play.pattern, key, name }];
                        clash.parts.insert(play.part);
                        if (! clash.where.empty())
                            continue;
                        clash.where = section.name + " bar " + std::to_string(bar);
                        for (clash.below = key - 1; tones.count(pitchClass(clash.below)) == 0;)
                            --clash.below;
                        for (clash.above = key + 1; tones.count(pitchClass(clash.above)) == 0;)
                            ++clash.above;
                    }
                }
            }
        }
    for (const auto& [what, clash] : clashes)
    {
        const auto& [pattern, key, chord] = what;
        std::string parts;
        for (const auto& part : clash.parts)
            parts += (parts.empty() ? "" : ", ") + part;
        found.push_back("pattern " + pattern + " holds key " + std::to_string(key) + " (" + noteName(key) + ") against the chord " + chord + " (" + parts
                        + ", first in " + clash.where + "): it is a semitone from a tone of the chord and strange to the song. The chord's nearest are "
                        + std::to_string(clash.below) + " (" + noteName(clash.below) + ") and " + std::to_string(clash.above) + " (" + noteName(clash.above) + ")");
    }
}

} // namespace

std::set<int> soundKeys(const std::string& circuit)
{
    static const std::regex sound("(?:val:note\\s+|\\bkey=)([0-9]+)");
    std::set<int> keys;
    std::istringstream lines(circuit);
    for (std::string line; std::getline(lines, line);)
        if (line.find_first_not_of(" \t") != std::string::npos && line[line.find_first_not_of(" \t")] != '#')
            for (std::sregex_iterator it(line.begin(), line.end(), sound), end; it != end; ++it)
                keys.insert(std::stoi((*it)[1]));
    return keys;
}

std::vector<std::string> weakSpots(const Song& song, const Score& score, const std::map<std::string, std::set<int>>& sounds)
{
    std::vector<std::string> found;
    std::set<std::string> played;
    for (const auto& play : score.plays)
        played.insert(play.pattern);

    for (const auto& name : played)
    {
        const auto& pattern = score.patterns.at(name);
        std::string empty;
        for (const auto& lane : pattern.lanes)
            if (hitsOf(lane) == 0)
                empty += (empty.empty() ? "" : ", ") + nameOf(lane);
        if (! empty.empty())
            found.push_back("pattern " + name + " has a lane with no hits (" + empty + "): write its hits or take it out");
        if (int notes = 0; isThinTune(pattern, notes))
            found.push_back("pattern " + name + " has " + std::to_string(notes) + " notes in " + std::to_string(pattern.bars)
                            + " bars, which is thin if it is a tune: a tune wants two or more to a bar");
    }

    // The same bar of a pattern, twice in the same bar of the song, doubles every note of it.
    for (const auto& section : song.sections)
    {
        std::set<std::tuple<std::string, std::string, int, int>> sounding;
        std::map<std::pair<std::string, std::string>, std::set<int>> doubled;
        for (const auto& play : score.plays)
        {
            if (play.section != section.name)
                continue;
            for (int bar = 1; bar <= section.bars; ++bar)
                if (const int into = patternBar(score.patterns.at(play.pattern), play, bar, section.bars); into >= 0 && ! sounding.insert({play.part, play.pattern, bar, into}).second)
                    doubled[{play.part, play.pattern}].insert(bar);
        }
        for (const auto& [what, bars] : doubled)
            found.push_back(what.first + " plays pattern " + what.second + " twice at once in " + section.name + ", in " + std::to_string(bars.size())
                            + " of its bars from bar " + std::to_string(*bars.begin()) + ": shorten or take out one val:Play");
    }
    findClashes(song, score, sounds, found);
    return found;
}

} // namespace valis
