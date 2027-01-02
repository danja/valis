// include/valis/SongReaper.h
//
// Writes a Reaper project (https://www.reaper.fm) from a song file: one track per rendered stem, the stem's wav placed
// at the start, the track's volume and pan set to what the song's mix gives that stem, and the project's tempo and meter
// set from the song. The project is a starting point for mixing by ear, built from the same levels the reference mix uses.
// The high-pass is not written. Reads and writes files only.

#pragma once

#include "valis/Song.h"

#include <string>
#include <vector>

namespace valis {

struct ReaperTrack
{
    std::string name;
    double volumeDb = 0.0;      ///< relative to the loudest stem, which is 0
    double pan = 0.0;
    bool   muted = false;       ///< a val:silent part, kept so the return it feeds can be rebuilt
    double seconds = 0.0;
    std::string midiPath;       ///< the MIDI file on the track, in midi mode
    std::string wavPath;        ///< the stem on the track: every track without midi mode, and a sung part's in it
    std::string circuit;        ///< the circuit that plays it, as the song names it; after a plugin, an effect on it
    std::string plugin;         ///< the Downspout plugin that plays it (catalog id), in midi mode
};

struct ReaperResult
{
    bool ok = false;
    std::string error;
    std::string outputPath;
    std::vector<ReaperTrack> tracks;
    std::vector<std::string> missing;   ///< stems with no wav; they get no track
};

/// Reads each `<wavDirectory>/<stem>.wav`, works out the mix's gain for each, and writes the project to `outputPath`.
/// Refuses to replace a file there unless `overwrite`, since the project may have been edited in Reaper.
///
/// With `midi`, each part gets a track holding its MIDI file (found against `songDirectory`) instead of its stem, so an
/// instrument can be put on the track to play it. Volumes still come from the stems when their wavs exist, and are 0 dB
/// when they do not. Returns are effects fed by a stem and get no track. A sung part (val:singer) has no plugin that plays it,
/// so its track holds its stem, and it is missing without one.
///
/// A part with a val:plugin gets a track in midi mode too, holding that Downspout plugin with its settings, read from
/// the catalog at `catalogPath` (defaultDownspoutCatalog() when empty), then the part's circuit, if it names one, as
/// an effect after it. Its MIDI file goes on the track if the part names one; with none the track has no item.
ReaperResult writeReaperProject(const Song& song, const std::string& wavDirectory, const std::string& outputPath,
                                bool overwrite, bool midi = false, const std::string& songDirectory = {},
                                const std::string& catalogPath = {});

} // namespace valis
