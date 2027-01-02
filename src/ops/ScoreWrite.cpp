// src/ops/ScoreWrite.cpp
#include "valis/ScoreWrite.h"

#include "valis/ScoreFill.h"
#include "valis/ScoreRandom.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include <sstream>

namespace valis {

namespace {

std::vector<std::string> words(const std::string& text)
{
    std::istringstream in(text);
    std::vector<std::string> out;
    for (std::string w; in >> w;) out.push_back(w);
    return out;
}

int clampKey(int k) { return std::clamp(k, 0, 127); }

/// A note of a singer: which time through the pattern it is in, where the pattern puts it, and its place in the list of notes.
struct Sung
{
    int line = 0;
    double beat = 0.0;
    std::size_t note = 0;
};

/// The syllables of each line of `words`: "Grave-shift shuf-fle" is "Grave-", "shift", "shuf-", "fle". The last of a line closes its phrase.
std::vector<std::vector<std::string>> syllables(const std::string& text)
{
    std::vector<std::vector<std::string>> lines(1);
    std::string spaced;
    for (const char c : text)
        spaced += c == '/' ? std::string(" / ") : std::string(1, c);
    for (const auto& word : words(spaced))
    {
        if (word == "/")
        {
            lines.emplace_back();
            continue;
        }
        for (std::size_t at = 0; at < word.size();)
        {
            const auto dash = word.find('-', at);
            const auto end = dash == std::string::npos ? word.size() : dash + 1;
            if (end - at > 1 || dash == std::string::npos)
                lines.back().push_back(word.substr(at, end - at));
            at = end;
        }
    }
    for (auto& line : lines)
        for (auto last = line.rbegin(); last != line.rend(); ++last)
            if (*last != "_" && *last != ".")
            {
                if (last->back() == '-')
                    last->pop_back();
                if (std::string(",.;:?!").find(last->back()) == std::string::npos)
                    *last += ',';
                break;
            }
    return lines;
}

/// Puts the words of a play on its notes. "_" holds the syllable before over one more note, and "." leaves a note out, whose place goes into `silent`.
bool putWords(const ScorePlay& play, std::vector<Sung> sung, std::vector<ScoreNote>& notes, std::set<std::size_t>& silent, std::string& error)
{
    std::stable_sort(sung.begin(), sung.end(), [](const Sung& a, const Sung& b) { return a.beat < b.beat; });
    std::vector<std::vector<Sung>> passes;
    for (const auto& s : sung)
    {
        if (passes.empty() || passes.back().front().line != s.line)
            passes.emplace_back();
        else if (! (s.beat > passes.back().back().beat))
        {
            error = play.part + " sings in " + play.section + ", and the pattern " + play.pattern + " has two notes at once; a voice has one";
            return false;
        }
        passes.back().push_back(s);
    }
    const std::string where = "the words of " + play.part + " in " + play.section;
    const auto lines = syllables(play.words);
    if (lines.size() != passes.size())
    {
        error = where + " have " + std::to_string(lines.size()) + (lines.size() == 1 ? " line" : " lines") + ", and the pattern " + play.pattern + " is played "
              + std::to_string(passes.size()) + (passes.size() == 1 ? " time" : " times") + " there. Write one line for each, with / between lines";
        return false;
    }
    for (std::size_t k = 0; k < lines.size(); ++k)
    {
        const auto& line = lines[k];
        if (line.size() != passes[k].size())
        {
            std::string text;
            for (const auto& s : line)
                text += s + (s.back() == '-' ? "" : " ");
            error = where + ", line " + std::to_string(k + 1) + ", have " + std::to_string(line.size()) + " syllables for the " + std::to_string(passes[k].size())
                  + " notes of the pattern " + play.pattern + ": \"" + text.substr(0, text.empty() ? 0 : text.size() - 1)
                  + "\". Put a hyphen between the syllables of a word, _ to hold a syllable over one more note, or . to leave a note out";
            return false;
        }
        bool begun = false;
        for (std::size_t i = 0; i < line.size(); ++i)
        {
            if (line[i] == ".")
            {
                silent.insert(passes[k][i].note);
                begun = false;
            }
            else if (line[i] != "_")
            {
                notes[passes[k][i].note].lyric = line[i];
                begun = true;
            }
            else if (! begun)
            {
                error = where + ", line " + std::to_string(k + 1) + ", have a _ with no syllable before it to hold";
                return false;
            }
        }
    }
    return true;
}

} // namespace

bool expandScorePart(const Song& song, const Score& score, const std::string& part, std::vector<ScoreNote>& notes,
                     std::string& error)
{
    notes.clear();
    bool played = false;
    Random random(static_cast<std::uint64_t>(score.seed) * 0x9e3779b97f4a7c15ULL ^ hashName(part));
    const auto* feel = score.feelOf(part);
    const double beatMs = 60000.0 / song.tempo;
    std::vector<PlannedHit> planned;
    std::set<std::size_t> silent;       // notes a singer leaves out

    for (const auto& play : score.plays)
    {
        if (play.part != part) continue;
        played = true;

        const SongSection* section = nullptr;
        for (const auto& s : song.sections)
            if (s.name == play.section) section = &s;
        const auto& pattern = score.patterns.at(play.pattern);
        const int last = play.toBar == 0 ? section->bars : play.toBar;
        const int every = play.every > 0 ? play.every : pattern.bars;
        const auto chordNames = play.progression.empty() ? score.progression : words(play.progression);
        const int stepsPerBar = song.beatsPerBar * pattern.stepsPerBeat;
        std::vector<Sung> sung;

        for (int bar = play.fromBar; bar <= last; ++bar)
        {
            const int into = (bar - play.fromBar) % every;     // bars since the pattern last restarted
            if (into >= pattern.bars) continue;

            const int barInSection = bar - 1;
            const double barBeat = static_cast<double>(section->firstBar + barInSection) * song.beatsPerBar;
            const ScoreChord* chord = nullptr;
            if (! chordNames.empty())
            {
                const auto index = static_cast<std::size_t>(barInSection / score.barsPerChord) % chordNames.size();
                chord = &score.chords.at(chordNames[index]);
            }

            for (const auto& lane : pattern.lanes)
            {
                for (int s = 0; s < stepsPerBar; ++s)
                {
                    const char c = lane.steps[static_cast<std::size_t>(into * stepsPerBar + s)];
                    if (c != 'x' && c != 'X') continue;

                    // where the step falls: straight, or the second of each pair pushed late by the swing
                    const double stepBeats = 1.0 / pattern.stepsPerBeat;
                    double start = barBeat + s * stepBeats;
                    if (feel != nullptr && feel->swing > 0.5 && (s % 2) == 1)
                        start = barBeat + (s - 1) * stepBeats + feel->swing * 2.0 * stepBeats;

                    std::vector<int> keys;
                    if (lane.key >= 0)
                        keys.push_back(lane.key + lane.transpose);
                    else if (chord != nullptr)
                    {
                        if (lane.voice == "chord")
                            for (const int t : chord->tones) keys.push_back(t + 12 * lane.octave + lane.transpose);
                        else if (lane.voice == "pickup")
                            keys.push_back(chord->pickup + 12 * lane.octave + lane.transpose);
                        else if (lane.voice == "root")
                            keys.push_back(chord->root + 12 * lane.octave + lane.transpose);
                        else if (lane.voice == "top")
                            keys.push_back(chord->tones.back() + 12 * lane.octave + lane.transpose);
                        else
                            keys.push_back(chord->tones.front() + 12 * lane.octave + lane.transpose);
                    }

                    for (const int key : keys)
                    {
                        ScoreNote n;
                        n.key = clampKey(key);
                        planned.push_back({section->firstBar + barInSection, s * stepBeats, n.key,
                                           lane.velocity + (c == 'X' ? lane.accent : 0), pattern.stepsPerBeat});
                        n.beats = lane.length * stepBeats * lane.gate;
                        double velocity = lane.velocity + (c == 'X' ? lane.accent : 0);
                        n.beat = start;
                        if (feel != nullptr)
                        {
                            n.beat = std::max(0.0, start + random.gaussian() * feel->timingMs / beatMs);
                            velocity += random.gaussian() * feel->velocity;
                        }
                        n.velocity = std::clamp(static_cast<int>(std::lround(velocity)), 1, 127);
                        if (! play.words.empty())
                            sung.push_back({(bar - play.fromBar) / every, barBeat + s * stepBeats, notes.size()});
                        notes.push_back(n);
                    }
                }
            }
        }
        if (! play.words.empty() && ! putWords(play, std::move(sung), notes, silent, error))
            return false;
    }
    for (auto at = silent.rbegin(); at != silent.rend(); ++at)
        notes.erase(notes.begin() + static_cast<std::ptrdiff_t>(*at));

    // Fills are played with the part's feel, and after every other note has drawn its looseness, so that adding one moves none of them.
    std::vector<PlannedHit> added;
    if (! planFills(song, score, part, planned, added, error))
        return false;
    for (const auto& hit : added)
    {
        const double stepBeats = 1.0 / hit.stepsPerBeat;
        const auto step = std::lround(hit.beat * hit.stepsPerBeat);
        ScoreNote n;
        n.key = hit.key;
        n.beats = 0.8 * stepBeats;
        n.beat = static_cast<double>(hit.bar) * song.beatsPerBar + hit.beat;
        double velocity = hit.velocity;
        if (feel != nullptr)
        {
            if (feel->swing > 0.5 && step % 2 == 1)
                n.beat += (feel->swing * 2.0 - 1.0) * stepBeats;
            n.beat = std::max(0.0, n.beat + random.gaussian() * feel->timingMs / beatMs);
            velocity += random.gaussian() * feel->velocity;
        }
        n.velocity = std::clamp(static_cast<int>(std::lround(velocity)), 1, 127);
        notes.push_back(n);
    }

    // Cues: one note at every section of the cue's kind, before it (ending where it starts) or on its first beat.
    for (const auto& cue : score.cues)
    {
        if (cue.part != part) continue;
        played = true;
        for (const auto& section : song.sections)
        {
            if (sectionKind(section.name) != cue.kind) continue;
            const double sectionBeat = static_cast<double>(section.firstBar) * song.beatsPerBar;
            ScoreNote n;
            n.key = cue.key;
            n.velocity = cue.velocity;
            n.beat = cue.before ? std::max(0.0, sectionBeat - cue.beats) : sectionBeat;
            n.beats = cue.before ? sectionBeat - n.beat : cue.beats;
            if (n.beats > 0.0)                   // a cue before the first section has no room
                notes.push_back(n);
        }
    }

    if (! played)
    {
        error = "the score does not play the part '" + part + "'";
        return false;
    }
    std::stable_sort(notes.begin(), notes.end(), [](const ScoreNote& a, const ScoreNote& b)
                     { return a.beat < b.beat || (!(b.beat < a.beat) && a.key < b.key); });
    return true;
}

ScoreWriteResult writeScoreMidi(const Song& song, const Score& score, const std::string& songDirectory,
                                const std::vector<std::string>& only)
{
    ScoreWriteResult result;
    std::set<std::string> parts;
    for (const auto& p : score.plays) parts.insert(p.part);
    for (const auto& c : score.cues) parts.insert(c.part);
    for (const auto& name : only)
        if (parts.count(name) == 0)
        {
            result.error = "the score does not play the part '" + name + "'";
            return result;
        }

    constexpr int ppq = 480;
    for (const auto& name : parts)
    {
        if (! only.empty() && std::find(only.begin(), only.end(), name) == only.end()) continue;

        const auto* stem = song.findStem(name);
        std::vector<ScoreNote> notes;
        if (! expandScorePart(song, score, name, notes, result.error))
            return result;

        juce::MidiMessageSequence sequence;
        sequence.addEvent(juce::MidiMessage::tempoMetaEvent(static_cast<int>(60000000.0 / song.tempo)), 0.0);
        for (const auto& n : notes)
        {
            const double on = std::round(n.beat * ppq), off = std::max(on + 1.0, std::round((n.beat + n.beats) * ppq));
            if (! n.lyric.empty())
                sequence.addEvent(juce::MidiMessage::textMetaEvent(5, juce::String::fromUTF8(n.lyric.c_str())), on);
            sequence.addEvent(juce::MidiMessage::noteOn(1, n.key, static_cast<juce::uint8>(n.velocity)), on);
            sequence.addEvent(juce::MidiMessage::noteOff(1, n.key), off);
        }
        sequence.sort();                       // offs sort before ons at a tick, so a repeated key restarts
        sequence.updateMatchedPairs();
        juce::MidiFile midi;
        midi.setTicksPerQuarterNote(ppq);
        midi.addTrack(sequence);

        const juce::File path = stem->midi.front() == '/' ? juce::File(juce::String(stem->midi))
                                                          : juce::File(juce::String(songDirectory)).getChildFile(juce::String(stem->midi));
        path.getParentDirectory().createDirectory();
        path.deleteFile();
        juce::FileOutputStream out(path);
        if (! out.openedOk() || ! midi.writeTo(out))
        {
            result.error = "could not write " + path.getFullPathName().toStdString();
            return result;
        }
        result.parts.push_back({name, path.getFullPathName().toStdString(), static_cast<int>(notes.size())});
    }
    result.ok = true;
    return result;
}

} // namespace valis
