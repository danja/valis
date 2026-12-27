// include/valis/SongQuality.h
//
// The musical checks of a song: how much its sections differ, how busy it is, which parts cover which and what repeats, beside its loudness. The measuring is Jiggy's
// (bin/song-check.js in that repository, described in its docs/song-check.md), so that a figure means the same there, here and in Reaper. This writes the file it reads, with
// each stem at the gain, pan and high-pass the mix gives it, and runs it.

#pragma once

#include "valis/Song.h"

#include <string>
#include <vector>

namespace valis {

struct SongQualityOptions
{
    std::string mixPath;        ///< a finished mix to measure the loudness and contrast of; the stems added up if empty
    bool arc = false;           ///< with no mix: apply each section's val:level, as mixing with the same option would
    std::string before;         ///< an earlier report to compare with, as `save` wrote it; none if empty
    std::string save;           ///< where to keep the whole report; an existing file is refused
    bool brief = false;         ///< leave out what a caller that can hold little does not need
    std::string jiggy;          ///< Jiggy's folder; $JIGGY_DIR, else ~/github/jiggy, if empty
};

struct SongQualityResult
{
    bool ok = false;
    std::string error;
    std::string json;                   ///< what the check printed
    std::vector<std::string> missing;   ///< stems whose wav was not in the directory
};

/// The file for the check, as JSON. A part that is val:silent is left out, since it is not in the mix. False, with the reason, if there is nothing to check.
bool songQualityFile(const Song& song, const std::string& songDirectory, const std::string& wavDirectory, const SongQualityOptions& options,
                     std::string& json, std::vector<std::string>& missing, std::string& error);

/// Writes that file to the system's temporary folder, runs the check on it with node, and removes it.
SongQualityResult checkSongQuality(const Song& song, const std::string& songDirectory, const std::string& wavDirectory,
                                   const SongQualityOptions& options);

} // namespace valis
