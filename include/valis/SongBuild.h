// include/valis/SongBuild.h
//
// Which stems of a song are out of date. A stem is made from its circuit, its notes, the moves of its knobs, the song's tempo and length, and the recordings the circuit
// plays; a return is made from its source's stem as well. What each was last made from is kept in wavs/.rendered.json, so that a revision renders the
// parts it changed and no others. Reads and writes files only.
#pragma once

#include "valis/Song.h"

#include <string>
#include <vector>

namespace valis {

/// The parts to render, in the song's order: those that have changed since `recordStems` was told of them, whose wav is missing or was written by
/// something else, or whose returns are. A recorded part is named only for a return of it: its own wav is made elsewhere.
std::vector<std::string> staleParts(const Song& song, const std::string& songDirectory, const std::string& wavDirectory);

/// The moves nobody will hear, as sentences: no note of the part sounds between the move's start and its end. For a return, the notes are its source's.
/// A part whose notes cannot be read is left out, since rendering it says so.
std::vector<std::string> unheardMoves(const Song& song, const std::string& songDirectory);

/// Notes what the wavs of `parts` and of their returns were made from. Call it after rendering them. False if it could not be written.
bool recordStems(const Song& song, const std::string& songDirectory, const std::string& wavDirectory, const std::vector<std::string>& parts);

} // namespace valis
