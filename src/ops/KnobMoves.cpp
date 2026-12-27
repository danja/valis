// src/ops/KnobMoves.cpp
#include "valis/KnobMoves.h"

#include "valis/Ontology.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace valis {

namespace {

constexpr double kFaderLowest = -60.0, kFaderHighest = 12.0;

std::string number(double v)
{
    char text[32];
    std::snprintf(text, sizeof text, "%g", v);
    return text;
}

struct Knob
{
    double minimum = kFaderLowest, maximum = kFaderHighest;
    bool logarithmic = false;
    std::vector<std::pair<std::string, std::string>> targets;
};

bool describe(const CircuitModel& model, const ParamBinding& binding, Knob& knob)
{
    const auto* element = model.findElement(binding.targetNode);
    const auto* port = element != nullptr && element->type != nullptr ? element->type->findProperty(binding.propertySymbol) : nullptr;
    if (port == nullptr)
        return false;
    knob.minimum = binding.rangeMinimum(port->minimum);
    knob.maximum = binding.rangeMaximum(port->maximum);
    knob.logarithmic = port->logarithmic || port->unitSymbol == "Hz";
    knob.targets = {{binding.targetNode, binding.propertySymbol}};
    knob.targets.insert(knob.targets.end(), binding.alsoTargets.begin(), binding.alsoTargets.end());
    return true;
}

std::string knobsOf(const CircuitModel& model)
{
    std::string text;
    for (const auto& binding : model.params())
        if (Knob knob; describe(model, binding, knob))
            text += binding.symbol + " (" + number(knob.minimum) + " to " + number(knob.maximum) + "), ";
    return text + "fader (" + number(kFaderLowest) + " to " + number(kFaderHighest) + " dB)";
}

} // namespace

double KnobLane::valueAt(double seconds) const noexcept
{
    double value = moves.front().fromValue;
    for (const auto& move : moves)
    {
        if (seconds < move.startSeconds)
            break;
        if (seconds >= move.endSeconds)
        {
            value = move.toValue;
            continue;
        }
        const double along = (seconds - move.startSeconds) / (move.endSeconds - move.startSeconds);
        return byRatio && move.fromValue > 0.0 && move.toValue > 0.0 ? move.fromValue * std::pow(move.toValue / move.fromValue, along)
                                                                     : move.fromValue + (move.toValue - move.fromValue) * along;
    }
    return value;
}

bool readKnobLanes(const CircuitModel& model, const std::vector<KnobMove>& moves, std::vector<KnobLane>& lanes, std::string& error)
{
    lanes.clear();
    const auto fail = [&](std::string message) { error = std::move(message); return false; };
    for (const auto& move : moves)
    {
        Knob knob;
        if (move.knob != "fader")
        {
            const auto& params = model.params();
            const auto binding = std::find_if(params.begin(), params.end(), [&](const ParamBinding& p) { return p.symbol == move.knob; });
            if (binding == params.end() || ! describe(model, *binding, knob))
                return fail("has no knob '" + move.knob + "' to move; it has " + knobsOf(model));
            for (const auto& arc : model.arcs())
                if (arc.control && std::find(knob.targets.begin(), knob.targets.end(), std::pair(arc.toNode, arc.toPort)) != knob.targets.end())
                    return fail("sets the knob '" + move.knob + "' itself, from " + arc.fromNode + ", so moving it does nothing");
        }
        for (const double value : {move.fromValue, move.toValue})
            if (! (value >= knob.minimum && value <= knob.maximum))
                return fail("cannot move the knob '" + move.knob + "' to " + number(value) + "; it goes from " + number(knob.minimum) + " to "
                            + number(knob.maximum));
        if (! (move.endSeconds > move.startSeconds))
            return fail("has a move of the knob '" + move.knob + "' that ends before it starts");

        auto lane = std::find_if(lanes.begin(), lanes.end(), [&](const KnobLane& l) { return l.knob == move.knob; });
        if (lane == lanes.end())
            lane = lanes.insert(lanes.end(), KnobLane{move.knob, knob.targets, knob.logarithmic, {}});
        lane->moves.push_back(move);
    }
    for (auto& lane : lanes)
    {
        std::sort(lane.moves.begin(), lane.moves.end(), [](const KnobMove& a, const KnobMove& b) { return a.startSeconds < b.startSeconds; });
        for (std::size_t i = 1; i < lane.moves.size(); ++i)
            if (lane.moves[i].startSeconds < lane.moves[i - 1].endSeconds - 1.0e-6)
                return fail("has two moves of the knob '" + lane.knob + "' at the same time");
    }
    return true;
}

} // namespace valis
