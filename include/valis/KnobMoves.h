// include/valis/KnobMoves.h
//
// A circuit's knobs (val:Param) moving while it is rendered offline: a filter that opens over sixteen bars. A move names the knob by its
// lv2:symbol, when it starts and ends, and the value at each end. "fader" is a knob every circuit has: its output, in dB.
#pragma once

#include "valis/CircuitModel.h"

#include <string>
#include <utility>
#include <vector>

namespace valis {

struct KnobMove
{
    std::string knob;
    double startSeconds = 0.0, endSeconds = 0.0;
    double fromValue = 0.0, toValue = 0.0;
};

/// Every move of one knob. Before its first move the knob stands where that move starts, and after a move where that move ended.
struct KnobLane
{
    std::string knob;
    std::vector<std::pair<std::string, std::string>> targets;   ///< node and port; empty for the fader
    bool byRatio = false;       ///< a knob in Hz or marked lv2:logarithmic covers equal ratios in equal times
    std::vector<KnobMove> moves;///< in order of time

    bool   isFader() const noexcept { return targets.empty(); }
    double valueAt(double seconds) const noexcept;
};

/// Finds each knob in the circuit. False, with a message that lists the knobs there are, for one it does not have, one an arc sets (so moving it does
/// nothing), a value outside its range, or two moves of one knob at the same time.
bool readKnobLanes(const CircuitModel& model, const std::vector<KnobMove>& moves, std::vector<KnobLane>& lanes, std::string& error);

} // namespace valis
