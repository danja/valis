// include/valis/ScoreFill.h
//
// Quiet hits added to a drum part between the ones its patterns play (val:Fill), so that a bar need not be the same as the last. The rules are those
// of sp-midi's src/infill.rs (https://github.com/danja/sp-midi): evenly spread, on the strongest beats that are free, on a hat before a snare and
// never on a kick. One differs: the amount is counted over the bar and not over each gap, because beside steady hats every gap is one step long.
#pragma once

#include "valis/Score.h"
#include "valis/Song.h"

#include <string>
#include <vector>

namespace valis {

/// A hit as the plan has it, before swing and looseness.
struct PlannedHit
{
    int    bar = 0;             ///< in the song, from 0
    double beat = 0.0;          ///< in the bar
    int    key = 0;
    int    velocity = 90;
    int    stepsPerBeat = 4;    ///< the grid of its pattern
};

/// The places, of those free, for `count` hits: as even as can be, turned so that they fall on the strongest beats. Places are in beats from the start of
/// the bar, in order.
std::vector<double> spreadOnStrongBeats(const std::vector<double>& free, int count, int beatsPerBar);

/// The hits the score's fills add to `part`, whose patterns play `planned`. The same plan always gets the same hits. False, with the reason, for a
/// fill that would add nothing, or that has no val:key where the part plays no hat, cymbal, shaker or snare.
bool planFills(const Song& song, const Score& score, const std::string& part, const std::vector<PlannedHit>& planned,
               std::vector<PlannedHit>& added, std::string& error);

} // namespace valis
