// src/ops/SongVoice.cpp
#include "valis/SongVoice.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <map>
#include <set>

#if VALIS_WITH_GECKO
 #include "gecko_sing.hpp"
#endif

namespace valis {

bool readVoiceWords(const std::string& midiPath, double tempo, std::vector<VoiceWord>& words, std::string& error)
{
    words.clear();
    juce::FileInputStream in{juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(midiPath))};
    juce::MidiFile file;
    if (! in.openedOk() || ! file.readFrom(in) || file.getTimeFormat() <= 0 || ! (tempo > 0.0))
    {
        error = "cannot read MIDI file " + midiPath;
        return false;
    }
    const double tickSeconds = 60.0 / tempo / file.getTimeFormat();

    std::vector<std::pair<double, VoiceNote>> notes;        // by tick
    std::map<double, std::string> lyrics;
    for (int t = 0; t < file.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence track(*file.getTrack(t));
        track.updateMatchedPairs();
        for (int e = 0; e < track.getNumEvents(); ++e)
        {
            const auto* event = track.getEventPointer(e);
            const auto& message = event->message;
            const double at = message.getTimeStamp();
            if (message.isTextMetaEvent() && message.getMetaEventType() == 5)
                lyrics[at] = message.getTextFromTextMetaEvent().trim().toStdString();
            else if (message.isNoteOn())
            {
                const double off = event->noteOffObject != nullptr ? event->noteOffObject->message.getTimeStamp() : at + file.getTimeFormat() / 4.0;
                notes.push_back({at, {at * tickSeconds, std::max(1.0, off - at) * tickSeconds, message.getNoteNumber()}});
            }
        }
    }
    std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (notes.empty())
    {
        error = midiPath + " has no notes to sing";
        return false;
    }

    bool open = false;                                      // the word so far ended in a hyphen
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        const auto& [tick, note] = notes[i];
        if (i > 0 && ! (tick > notes[i - 1].first))
        {
            error = midiPath + " has two notes at once, at " + juce::String(note.start, 2).toStdString() + " s; a voice has one";
            return false;
        }
        const auto lyric = lyrics.find(tick);
        if (lyric == lyrics.end() || lyric->second.empty())
        {
            if (words.empty())
            {
                error = midiPath + " has no word (a lyric event) on its first note";
                return false;
            }
            words.back().syllables.back().push_back(note);
            continue;
        }
        if (open)
            words.back().text += lyric->second;
        else
            words.push_back({lyric->second, {}});
        words.back().syllables.push_back({note});
        open = lyric->second.back() == '-';
    }
    return true;
}

#if VALIS_WITH_GECKO

namespace gecko = downspout::sam::gecko;

bool canSing() { return true; }

std::optional<KeyRange> voiceRange() { return KeyRange{gecko::kLowestSungKey, gecko::kHighestSungKey}; }

VoiceCheck checkVoiceWords(const std::vector<VoiceWord>& words)
{
    VoiceCheck check;
    std::set<std::string> seen;
    for (const auto& word : words)
    {
        auto text = word.text;
        while (! text.empty() && std::string(",.;:?!-").find(text.back()) != std::string::npos)
            text.pop_back();
        if (! seen.insert(text + " " + std::to_string(word.syllables.size())).second)
            continue;
        if (const auto why = gecko::cannotSing(text, word.syllables.size()); ! why.empty())
            check.problems.push_back(why);
        else if (const auto said = gecko::pronounce(text); ! said.known)
        {
            std::string sounds;
            for (const auto& s : said.sounds)
                sounds += (sounds.empty() ? "" : " | ") + s;
            check.guessed.push_back(text + " (" + sounds + ")");
        }
    }
    return check;
}

bool renderVoice(const std::string& midiPath, double tempo, double seconds, double sampleRate, StereoAudio& audio, std::string& error)
{
    std::vector<VoiceWord> words;
    if (! readVoiceWords(midiPath, tempo, words, error))
        return false;
    std::vector<gecko::SungWord> sung;
    for (const auto& word : words)
    {
        gecko::SungWord w{word.text, {}};
        for (const auto& syllable : word.syllables)
        {
            gecko::SungSyllable s;
            for (const auto& note : syllable)
                s.notes.push_back({note.start, note.length, static_cast<double>(note.key)});
            w.syllables.push_back(std::move(s));
        }
        sung.push_back(std::move(w));
    }
    if (! gecko::sing(sung, {}, sampleRate, seconds, audio.left, error))
    {
        error = midiPath + ": " + error;
        return false;
    }
    audio.right = audio.left;
    audio.sampleRate = sampleRate;
    return true;
}

#else

bool canSing() { return false; }

std::optional<KeyRange> voiceRange() { return std::nullopt; }

VoiceCheck checkVoiceWords(const std::vector<VoiceWord>&) { return {}; }

bool renderVoice(const std::string&, double, double, double, StereoAudio&, std::string& error)
{
    error = "this Valis was built without the singing voice; configure it with -DVALIS_WITH_GECKO=ON and a Downspout checkout (docs/songs.md)";
    return false;
}

#endif

} // namespace valis
