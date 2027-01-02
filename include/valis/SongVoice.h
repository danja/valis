// include/valis/SongVoice.h
//
// The sung parts of a song (val:singer). The words are the lyric events of the part's MIDI file, one for each syllable, which
// `valis-song score` writes from val:words. The voice is Gecko, a model of a vocal tract that reads English: Geckospeach
// by Dan Brickley (https://danbri.org), ported in Downspout's plugins/sam. Built with VALIS_WITH_GECKO; without it nothing
// can be sung, and the functions here say so. Reads files only, and may run on any thread.
#pragma once

#include "valis/AudioFile.h"
#include "valis/ScoreCheck.h"

#include <optional>
#include <string>
#include <vector>

namespace valis {

/// A word and its notes. A syllable with more than one note is held and moves from one to the next.
struct VoiceNote { double start = 0.0, length = 0.0; int key = 60; };      ///< in seconds
struct VoiceWord
{
    std::string text;                                   ///< "Grave-shift", with any mark after it
    std::vector<std::vector<VoiceNote>> syllables;
};

/// The words of a MIDI file on their notes. A lyric that ends in a hyphen is joined to the next one, and a note with no lyric holds
/// the syllable before it. False, with the reason, if the file cannot be read, has no notes, two notes at once, or a first note with no word.
bool readVoiceWords(const std::string& midiPath, double tempo, std::vector<VoiceWord>& words, std::string& error);

/// Whether this build can sing.
bool canSing();

/// The keys the voice stays clear on; none if this build cannot sing.
std::optional<KeyRange> voiceRange();

struct VoiceCheck
{
    std::vector<std::string> problems;  ///< words that cannot be sung on the syllables they are given
    std::vector<std::string> guessed;   ///< words not in the voice's dictionary, as "WORD (SOUNDS)": it guesses from the letters
};
VoiceCheck checkVoiceWords(const std::vector<VoiceWord>& words);

/// Sings the file, `seconds` long. False, with the reason, if it cannot.
bool renderVoice(const std::string& midiPath, double tempo, double seconds, double sampleRate, StereoAudio& audio, std::string& error);

} // namespace valis
