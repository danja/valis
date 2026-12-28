// include/valis/KeyPitch.h
//
// Which keys of an instrument sound a note that does not fit the others. A string or a pipe can settle into a second mode on
// some keys, an octave or more up, and the level and the tuning still look right.

#pragma once

#include <cstddef>
#include <vector>

namespace valis {

struct KeyHeard
{
    int note = 0;                                ///< the key played
    double hz = 0.0;                             ///< the pitch heard, 0 for none or for one too unsteady to go by
    const std::vector<float>* audio = nullptr;   ///< the key's own sound, to tell a second mode from a slip of the estimator
};

struct WrongNote
{
    std::size_t index = 0;      ///< in what was given
    int expected = 0;           ///< the note the other keys' interval gives, as MIDI
};

/// The keys that are off the interval most of the others keep between key and pitch, whatever that interval is. Empty when there is no such
/// interval, as for a bell, a drum or a sound with no plain pitch: silence here is not a statement that every key is right.
std::vector<WrongNote> findWrongNotes(const std::vector<KeyHeard>& heard, double sampleRate);

}  // namespace valis
