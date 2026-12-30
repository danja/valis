// include/valis/SongTune.h
//
// Tunes the mix of a song: the levels, pans and high-passes of its stems, and the mix's own room and drive. The stems are read
// once and the ones that do not move are added up once, so a try costs a mixdown and no circuit is rendered. Reads files and
// writes none.

#pragma once

#include "valis/SongMix.h"
#include "valis/Tune.h"

#include <string>
#include <vector>

namespace valis {

struct SongTuneRequest
{
    TuneWish wish;
    std::vector<std::string> knobs;     ///< "pad.level", "kit.highpass 30 120", "room" or "drive"
    MixOptions mix;
    TuneOptions options;
};

struct SongTuneResult
{
    TuneResult tuned;                   ///< the reason is in here if it failed
    std::vector<std::string> missing;   ///< stems whose wav was not there
    /// Where the wish is about one of the five bands: which stems hold the most of its power in the mix as it is, in percent, most
    /// first. It says which knobs could matter.
    std::string band;
    std::vector<std::pair<std::string, double>> holders;

    std::string holdersJson() const;    ///< a member of a JSON object, without the braces
    std::string toJson() const;
};

/// The knobs a request names, with their limits. False, with the reason, for one the song does not have.
bool songTuneKnobs(const Song& song, const std::vector<std::string>& texts, std::vector<TuneKnob>& knobs, std::string& error);

/// With `dryRun` the stems are read, for `holders`, and nothing is tried.
SongTuneResult tuneSong(const Song& song, const std::string& wavDirectory, const SongTuneRequest& request, bool dryRun = false);

} // namespace valis
