// include/valis/SongHearing.h
//
// Asks of each stem that says what it should sound like (val:soundsLike) whether it does, with the neural models behind
// shotIs (see ShotReport.h). A stem is judged by its loudest ten seconds, since a part rests for much of a song. An answer
// is a hint and never a failure. Reads files only.

#pragma once

#include "valis/Song.h"

#include <string>
#include <vector>

namespace valis {

struct StemHeard
{
    std::string name, asked;
    std::string verdict;        ///< yes, maybe or no
    double      share = 0.0;    ///< of the sentence asked, among it and the rivals of shotIs
    std::string closest;        ///< the sentence that fitted best, which is `asked` when it did
};

struct SongHearing
{
    std::vector<StemHeard> heard;           ///< in the song's order
    std::vector<std::string> notHeard;      ///< stems with a sentence that were not listened to
    std::string why;                        ///< the reason for the first of them
};

/// Begins no stem once `seconds` have passed. With no models, or a build without them, every stem is notHeard.
SongHearing hearStems(const Song& song, const std::string& wavDirectory, double seconds);

} // namespace valis
