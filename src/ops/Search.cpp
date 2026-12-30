// src/ops/Search.cpp
#include "valis/Search.h"

#include "dsp/Random.h"

#include <algorithm>
#include <cmath>

namespace valis {

EvolveResult evolve(const std::function<double(const UnitPoint&)>& cost, const UnitPoint& start, int evaluations)
{
    EvolveResult result;
    result.startCost = cost(start);
    if (result.startCost < 0.0)
        return result;

    dsp::Random random(0x5EA2C4u);   // fixed, so the same call finds the same settings
    const auto gaussian = [&random] { return random.bipolar() + random.bipolar() + random.bipolar(); };
    const auto uniform = [&random] { return 0.5 * (static_cast<double>(random.bipolar()) + 1.0); };

    struct Candidate { UnitPoint point; double cost = 0.0; };
    int used = 1;
    bool failed = false;

    // (1 + 4) evolution strategy from one candidate: four children per generation, the step growing after a gain and
    // shrinking after none. Spends at most `budget` renders.
    constexpr int kChildren = 4;
    const auto climb = [&](Candidate from, int budget) -> Candidate
    {
        double step = 0.2;
        int spent = 0;
        while (spent < budget && ! failed)
        {
            bool improved = false;
            for (int child = 0; child < kChildren && spent < budget; ++child, ++spent, ++used)
            {
                auto trial = from.point;
                for (auto& u : trial)
                    u = std::clamp(u + step * static_cast<double>(gaussian()), 0.0, 1.0);

                const double d = cost(trial);
                if (d < 0.0)
                {
                    failed = true;
                    break;
                }
                if (d < from.cost)
                {
                    from.cost = d;
                    from.point = std::move(trial);
                    improved = true;
                }
            }
            step = improved ? std::min(0.5, step * 1.3) : std::max(0.003, step * 0.75);
        }
        return from;
    };

    // One climb from where the circuit is now cannot get out of a poor basin, so with enough renders a fifth of them
    // try a seeded spread of points over the whole range first, and the search climbs from the best of those and the
    // start. With fewer, the single climb is all there is room for.
    std::vector<Candidate> starts{{start, result.startCost}};
    if (evaluations >= 24)
    {
        const int samples = evaluations / 5;
        for (int i = 0; i < samples; ++i, ++used)
        {
            Candidate c;
            for (std::size_t k = 0; k < start.size(); ++k)
                c.point.push_back(uniform());
            c.cost = cost(c.point);
            if (c.cost < 0.0)
                return result;
            starts.push_back(std::move(c));
        }
        std::sort(starts.begin(), starts.end(), [](const Candidate& a, const Candidate& b) { return a.cost < b.cost; });
        starts.resize(std::min<std::size_t>(starts.size(), evaluations >= 100 ? 3 : 2));
    }

    Candidate best = starts.front();
    const int climbBudget = evaluations - used;
    for (std::size_t i = 0; i < starts.size() && ! failed; ++i)
    {
        const int share = climbBudget / static_cast<int>(starts.size()) + (i == 0 ? climbBudget % static_cast<int>(starts.size()) : 0);
        const auto found = climb(starts[i], share);
        if (found.cost < best.cost)
            best = found;
    }
    if (failed)
        return result;

    result.ok = true;
    result.point = std::move(best.point);
    result.cost = best.cost;
    result.evaluations = used;
    result.startsClimbed = static_cast<int>(starts.size());
    return result;
}

namespace {

double sumOfSquares(const std::vector<double>& r)
{
    double sum = 0.0;
    for (const double v : r)
        sum += v * v;
    return sum;
}

/// Solves a x = b for a small symmetric positive matrix by elimination with pivoting. False if it is singular.
bool solve(std::vector<std::vector<double>> a, std::vector<double> b, std::vector<double>& x)
{
    const std::size_t n = b.size();
    for (std::size_t c = 0; c < n; ++c)
    {
        std::size_t pivot = c;
        for (std::size_t r = c + 1; r < n; ++r)
            if (std::abs(a[r][c]) > std::abs(a[pivot][c]))
                pivot = r;
        if (std::abs(a[pivot][c]) < 1.0e-14)
            return false;
        std::swap(a[c], a[pivot]);
        std::swap(b[c], b[pivot]);
        for (std::size_t r = c + 1; r < n; ++r)
        {
            const double f = a[r][c] / a[c][c];
            for (std::size_t k = c; k < n; ++k)
                a[r][k] -= f * a[c][k];
            b[r] -= f * b[c];
        }
    }
    x.assign(n, 0.0);
    for (std::size_t c = n; c-- > 0;)
    {
        double sum = b[c];
        for (std::size_t k = c + 1; k < n; ++k)
            sum -= a[c][k] * x[k];
        x[c] = sum / a[c][c];
    }
    return true;
}

/// The damped step from `at`. A knob whose step would leave its range is put at the end of it and the others are solved again.
UnitPoint dampedStep(const std::vector<std::vector<double>>& slopes, std::vector<double> r, const UnitPoint& at, double damping, double farthest)
{
    const std::size_t n = at.size();
    UnitPoint step(n, 0.0);
    std::vector<std::size_t> open(n);
    for (std::size_t i = 0; i < n; ++i)
        open[i] = i;
    while (! open.empty())
    {
        std::vector<std::vector<double>> a(open.size(), std::vector<double>(open.size(), 0.0));
        std::vector<double> b(open.size(), 0.0), x;
        for (std::size_t p = 0; p < open.size(); ++p)
        {
            for (std::size_t row = 0; row < r.size(); ++row)
            {
                b[p] -= slopes[row][open[p]] * r[row];
                for (std::size_t q = 0; q < open.size(); ++q)
                    a[p][q] += slopes[row][open[p]] * slopes[row][open[q]];
            }
            a[p][p] += damping * a[p][p] + 1.0e-9;
        }
        if (! solve(a, b, x))
            break;
        bool closed = false;
        std::vector<std::size_t> still;
        for (std::size_t p = 0; p < open.size(); ++p)
        {
            const std::size_t i = open[p];
            const double lo = std::max(-at[i], -farthest), hi = std::min(1.0 - at[i], farthest);
            step[i] = std::clamp(x[p], lo, hi);
            if (x[p] >= lo && x[p] <= hi)
            {
                still.push_back(i);
                continue;
            }
            closed = true;
            for (std::size_t row = 0; row < r.size(); ++row)
                r[row] += slopes[row][i] * step[i];
        }
        if (! closed)
            break;
        open = std::move(still);
    }
    return step;
}

} // namespace

void leastSquares(const std::function<std::optional<std::vector<double>>(const UnitPoint&)>& residuals, const UnitPoint& start,
                  const LeastSquaresOptions& options)
{
    const std::size_t n = start.size();
    auto at = start;
    const auto first = residuals(at);
    if (! first || n == 0)
        return;
    auto here = *first;
    std::vector<std::vector<double>> slopes(here.size(), std::vector<double>(n, 0.0));

    // What each knob does. The best probe is where the steps start from, since it has been paid for.
    const auto probeAll = [&](double size) -> bool
    {
        const auto centre = at;
        const auto middle = here;
        for (std::size_t i = 0; i < n; ++i)
        {
            auto trial = centre;
            trial[i] = centre[i] + size <= 1.0 ? centre[i] + size : centre[i] - size;
            trial[i] = std::clamp(trial[i], 0.0, 1.0);
            const double moved = trial[i] - centre[i];
            if (std::abs(moved) < 1.0e-9)
                continue;
            const auto r = residuals(trial);
            if (! r)
                return false;
            for (std::size_t row = 0; row < slopes.size(); ++row)
                slopes[row][i] = ((*r)[row] - middle[row]) / moved;
            if (sumOfSquares(*r) < sumOfSquares(here))
            {
                here = *r;
                at = trial;
            }
        }
        return true;
    };
    if (! probeAll(options.probe))
        return;

    double damping = 0.01;
    int misses = 0;
    bool probedAgain = false;
    while (true)
    {
        const auto step = dampedStep(slopes, here, at, damping, options.farthest);
        double length = 0.0;
        for (const double d : step)
            length += d * d;
        const bool still = length < 1.0e-6;
        if (still || misses >= 2)
        {
            // The slopes may have been true only of where they were taken. Look once more, closer to.
            if (probedAgain || ! probeAll(options.probe * 0.4))
                return;
            probedAgain = true;
            misses = 0;
            damping = 0.01;
            continue;
        }
        auto trial = at;
        for (std::size_t i = 0; i < n; ++i)
            trial[i] = std::clamp(trial[i] + step[i], 0.0, 1.0);
        const auto r = residuals(trial);
        if (! r)
            return;
        for (std::size_t row = 0; row < slopes.size(); ++row)
        {
            double expected = here[row];
            for (std::size_t i = 0; i < n; ++i)
                expected += slopes[row][i] * step[i];
            for (std::size_t i = 0; i < n; ++i)
                slopes[row][i] += ((*r)[row] - expected) * step[i] / length;
        }
        if (sumOfSquares(*r) < sumOfSquares(here))
        {
            here = *r;
            at = trial;
            damping = std::max(1.0e-4, damping * 0.3);
            misses = 0;
        }
        else
        {
            damping = std::max(0.1, damping * 8.0);
            ++misses;
        }
    }
}

} // namespace valis
