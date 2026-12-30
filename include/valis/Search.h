// include/valis/Search.h
//
// Two searches over the unit cube, for operations that render, measure and try again. Neither knows what a point stands for:
// the caller turns it into knob settings and says how good the result was.
//
//   evolve        for a cost with many hollows and hundreds of cheap renders (fit_params): a seeded evolution strategy
//   leastSquares  for a few knobs, figures that move smoothly with them, and few renders (tune_mix, tune_circuit)

#pragma once

#include <functional>
#include <optional>
#include <vector>

namespace valis {

using UnitPoint = std::vector<double>;

struct EvolveResult
{
    bool ok = false;            ///< false when the cost could not be had; the caller knows why
    UnitPoint point;
    double startCost = 0.0, cost = 0.0;
    int evaluations = 0;
    int startsClimbed = 0;
};

/// The least `cost` found in at most `evaluations` calls, never more than at `start`. A negative cost means it could not be
/// had, and stops the search. The seed is fixed, so the same call gives the same answer.
EvolveResult evolve(const std::function<double(const UnitPoint&)>& cost, const UnitPoint& start, int evaluations);

struct LeastSquaresOptions
{
    double probe = 0.15;        ///< how far each knob is moved to see what it does
    double farthest = 0.4;      ///< the most a knob moves in one step
};

/// Lessens the sum of the squares of what `residuals` returns: one probe of each coordinate, then steps by damped least
/// squares, learning from each try (Broyden's update) in place of probing again. It ends when a step no longer helps or
/// `residuals` returns nothing, which is how the caller stops it, so the caller keeps the budget and the best try.
void leastSquares(const std::function<std::optional<std::vector<double>>(const UnitPoint&)>& residuals, const UnitPoint& start,
                  const LeastSquaresOptions& options = {});

} // namespace valis
