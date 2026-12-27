// src/ops/ScoreFill.cpp
#include "valis/ScoreFill.h"

#include "valis/ScoreRandom.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace valis {

namespace {

// General MIDI keys: closed, pedal and open hat, the rides, tambourine, cabasa, maracas and shaker; then snares and the side stick.
constexpr std::array kTimekeepers{42, 44, 46, 51, 53, 59, 54, 69, 70, 82};
constexpr std::array kSnares{38, 40, 37};
constexpr double kQuiet = 0.6;      // of the usual velocity
constexpr double kClose = 1.0e-9;

bool isWhole(double v) { return std::abs(v - std::round(v)) < kClose; }

int strength(double beat, int beatsPerBar)
{
    if (beat < kClose) return 4;
    if (isWhole(beat)) return beatsPerBar % 2 == 0 && std::abs(beat - beatsPerBar / 2) < kClose ? 3 : 2;
    return isWhole(2.0 * beat) ? 1 : 0;
}

/// Every even spread of `count` hits over the free places, one for each turn.
std::vector<std::vector<double>> evenSpreads(const std::vector<double>& free, int count)
{
    const auto n = static_cast<int>(free.size());
    std::vector<std::vector<double>> spreads;
    for (int turn = 0; count > 0 && count <= n && turn < n; ++turn)
    {
        std::vector<double> places;
        for (int i = 0; i < n; ++i)
            if (((i + turn) * count) % n < count)
                places.push_back(free[static_cast<std::size_t>(i)]);
        spreads.push_back(std::move(places));
    }
    return spreads;
}

/// One of the spreads of about `count` hits that is not `last`. Empty if there is no other.
std::vector<double> anotherSpread(const std::vector<double>& free, int count, const std::vector<double>& last, Random random)
{
    std::vector<std::vector<double>> choices;
    for (int hits = count - 1; hits <= count + 1; ++hits)
        for (auto& places : evenSpreads(free, hits))
            if (std::find(choices.begin(), choices.end(), places) == choices.end())
                choices.push_back(std::move(places));
    if (choices.size() < 2)
        return {};
    // The next one on if it is the last again, so that a change in one bar does not run on through those after it.
    const auto chosen = static_cast<std::size_t>(random.uniform() * static_cast<double>(choices.size()));
    return choices[chosen] != last ? choices[chosen] : choices[(chosen + 1) % choices.size()];
}

struct Use { int count = 0; double velocity = 0.0; };

/// The key most used of a kind, or -1.
template <std::size_t N>
int mostUsed(const std::map<int, Use>& uses, const std::array<int, N>& kind)
{
    int best = -1, most = 0;
    for (const int key : kind)
        if (const auto found = uses.find(key); found != uses.end() && found->second.count > most)
        {
            best = key;
            most = found->second.count;
        }
    return best;
}

int quietKey(const std::map<int, Use>& uses)
{
    const int keeper = mostUsed(uses, kTimekeepers);
    return keeper >= 0 ? keeper : mostUsed(uses, kSnares);
}

} // namespace

std::vector<double> spreadOnStrongBeats(const std::vector<double>& free, int count, int beatsPerBar)
{
    std::vector<double> best;
    int bestStrength = -1;
    for (auto& places : evenSpreads(free, std::min(count, static_cast<int>(free.size()))))
    {
        int total = 0;
        for (const double at : places)
            total += strength(at, beatsPerBar);
        if (total > bestStrength)
        {
            bestStrength = total;
            best = std::move(places);
        }
    }
    return best;
}

bool planFills(const Song& song, const Score& score, const std::string& part, const std::vector<PlannedHit>& planned,
               std::vector<PlannedHit>& added, std::string& error)
{
    added.clear();
    std::map<int, std::vector<const PlannedHit*>> bars;
    std::map<int, Use> inPart;
    const auto count = [](std::map<int, Use>& uses, const PlannedHit& hit)
    {
        auto& use = uses[hit.key];
        ++use.count;
        use.velocity += hit.velocity;
    };
    for (const auto& hit : planned)
    {
        bars[hit.bar].push_back(&hit);
        count(inPart, hit);
    }

    std::map<const ScoreFill*, int> given;
    for (const auto& fill : score.fills)
        if (fill.part == part)
            given[&fill] = 0;
    if (given.empty())
        return true;
    std::map<const ScoreFill*, std::vector<double>> before;

    for (const auto& section : song.sections)
    {
        std::map<int, Use> inSection;
        for (int bar = section.firstBar; bar < section.firstBar + section.bars; ++bar)
            if (const auto found = bars.find(bar); found != bars.end())
                for (const auto* hit : found->second)
                    count(inSection, *hit);

        for (int bar = 1; bar <= section.bars; ++bar)
        {
            const auto found = bars.find(section.firstBar + bar - 1);
            if (found == bars.end())
                continue;           // a bar the part rests in stays a rest

            // One fill to a bar: one for this section before one for the whole song, then the one that comes round least often.
            const ScoreFill* fill = nullptr;
            for (const auto& [candidate, hits] : given)
            {
                if ((! candidate->section.empty() && candidate->section != section.name) || bar % candidate->every != 0)
                    continue;
                if (fill == nullptr || (fill->section.empty() && ! candidate->section.empty())
                    || (fill->section.empty() == candidate->section.empty() && candidate->every > fill->every))
                    fill = candidate;
            }
            if (fill == nullptr)
                continue;

            const auto& hits = found->second;
            int grid = 4;           // sixteenth notes, or triplets where the bar has them
            for (const auto* hit : hits)
                if (hit->stepsPerBeat % 3 == 0)
                    grid = std::min(hit->stepsPerBeat, 6);
            std::vector<double> free;
            for (int step = 0; step < song.beatsPerBar * grid; ++step)
            {
                const double at = static_cast<double>(step) / grid;
                if (std::none_of(hits.begin(), hits.end(), [&](const PlannedHit* hit) { return std::abs(hit->beat - at) < 0.5 / grid - kClose; }))
                    free.push_back(at);
            }

            const int key = fill->key >= 0 ? fill->key : quietKey(inSection) >= 0 ? quietKey(inSection) : quietKey(inPart);
            if (key < 0)
            {
                error = "the fill of " + part + " does not know which drum to play: the part has no hat, ride, shaker or snare on its General MIDI key, so give val:key";
                return false;
            }
            double usual = 0.0;
            if (const auto same = inPart.find(key); same != inPart.end())
                usual = same->second.velocity / same->second.count;
            else
            {
                for (const auto* hit : hits) usual += hit->velocity;
                usual /= static_cast<double>(hits.size());
            }
            const int velocity = fill->velocity > 0 ? fill->velocity : std::max(1, static_cast<int>(std::lround(kQuiet * usual)));

            const auto wanted = static_cast<int>(std::lround(fill->amount * static_cast<double>(free.size())));
            std::vector<double> places;
            if (! fill->vary)
                places = spreadOnStrongBeats(free, wanted, song.beatsPerBar);
            else if (wanted > 0)
            {
                // Chance from the bar's own place, so that a section added elsewhere changes nothing here.
                places = anotherSpread(free, wanted, before[fill], Random(static_cast<std::uint64_t>(score.seed) * 0x9e3779b97f4a7c15ULL
                                                                          ^ hashName(part + " " + section.name + " " + std::to_string(bar))));
                if (places.empty())
                {
                    error = "the fill of " + part + " in bar " + std::to_string(bar) + " of " + section.name + " cannot vary: only one step is free";
                    return false;
                }
                before[fill] = places;
            }
            for (const double at : places)
            {
                added.push_back({section.firstBar + bar - 1, at, key, velocity, grid});
                ++given[fill];
            }
        }
    }
    for (const auto& [fill, hits] : given)
        if (hits == 0)
        {
            error = "the fill of " + part + (fill->section.empty() ? std::string() : " in " + fill->section)
                    + " adds nothing: the part does not play in those bars, they have no free step, or val:amount is too small";
            return false;
        }
    return true;
}

} // namespace valis
