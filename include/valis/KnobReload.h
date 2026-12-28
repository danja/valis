// include/valis/KnobReload.h
//
// What a knob shows after the circuit is read again. A circuit is read again when the host changes its sample rate and at
// every edit, and what a player has dialled in should outlive that. But a value that was changed in the circuit's text was
// changed on purpose, and keeping the old one would play something other than the file says.

#pragma once

#include <string>

namespace valis {

struct KnobState
{
    std::string node, property;     ///< empty for a slot that was not bound
    double declared = 0.0;          ///< what the circuit's text gave it when it was last read
    double value = 0.0;             ///< where it stands, in the port's own unit
};

/// The value for a knob now bound to `node` and `property` with `declared` in the text. The caller clamps it to the range.
inline double knobAfterReload(const KnobState& before, const std::string& node, const std::string& property, double declared)
{
    const bool same = ! before.node.empty() && before.node == node && before.property == property;
    return same && ! (before.declared < declared) && ! (declared < before.declared) ? before.value : declared;
}

} // namespace valis
