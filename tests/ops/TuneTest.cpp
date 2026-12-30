// tests/ops/TuneTest.cpp
//
// The searches and the tuning loop on made-up sounds: figures that are plain functions of the knobs, so the best setting is known.

#include "valis/Search.h"
#include "valis/Tune.h"

#include <juce_core/juce_core.h>

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

using namespace valis;

namespace {

bool near(double a, double b, double within)
{
    if (std::abs(a - b) <= within) return true;
    std::printf("  %g is not within %g of %g\n", a, within, b);
    return false;
}

TuneKnob knob(const char* name, double lowest, double highest, double start, bool logarithmic = false)
{
    TuneKnob k;
    k.name = name; k.lowest = lowest; k.highest = highest; k.start = start; k.logarithmic = logarithmic;
    return k;
}

void testTheSearches()
{
    const auto bowl = [](const UnitPoint& p) { return (p[0] - 0.7) * (p[0] - 0.7) + (p[1] - 0.2) * (p[1] - 0.2); };
    const auto a = evolve(bowl, { 0.1, 0.9 }, 100), b = evolve(bowl, { 0.1, 0.9 }, 100);
    assert(a.ok && a.point == b.point && a.evaluations <= 100 && a.cost < 0.01 && a.cost < a.startCost);
    assert(! evolve([](const UnitPoint&) { return -1.0; }, { 0.5 }, 10).ok);

    // Two figures that both knobs move, one of them not in a straight line; the answer is (0.6, 0.3).
    int calls = 0;
    UnitPoint best;
    double least = 1.0e9;
    leastSquares([&](const UnitPoint& p) -> std::optional<std::vector<double>>
    {
        if (++calls > 14) return std::nullopt;
        std::vector<double> r{ 10.0 * (p[0] * p[0] + p[1] - 0.66), 8.0 * (p[0] - 2.0 * p[1]) };
        if (const double c = r[0] * r[0] + r[1] * r[1]; c < least) { least = c; best = p; }
        return r;
    }, { 0.2, 0.8 });
    assert(near(best[0], 0.6, 0.01) && near(best[1], 0.3, 0.01));

    // The best lies outside the range of the first knob, and the second makes up for it.
    least = 1.0e9;
    calls = 0;
    leastSquares([&](const UnitPoint& p) -> std::optional<std::vector<double>>
    {
        assert(p[0] >= 0.0 && p[0] <= 1.0 && p[1] >= 0.0 && p[1] <= 1.0);
        if (++calls > 20) return std::nullopt;
        std::vector<double> r{ 5.0 * (p[0] + 0.5 * p[1] - 1.4), 0.1 * p[1] };
        if (const double c = r[0] * r[0] + r[1] * r[1]; c < least) { least = c; best = p; }
        return r;
    }, { 0.5, 0.1 });
    assert(near(best[0], 1.0, 0.001) && near(best[1], 0.8, 0.02));
}

/// A mix of a kind: knob 0 is the level of a muddy part, knob 1 that of a bright one.
std::optional<Figures> mix(const std::vector<double>& v, std::string&)
{
    const double mud = std::pow(10.0, v[0] / 10.0), top = std::pow(10.0, (v.size() > 1 ? v[1] : -10.0) / 10.0), rest = 0.3;
    const double all = mud + top + rest;
    return Figures{ { "integratedLufs", 10.0 * std::log10(all) }, { "plrDb", 12.0 }, { "lowMidDb", 10.0 * std::log10(mud / all) },
                    { "airDb", 10.0 * std::log10(top / all) }, { "midDb", 10.0 * std::log10(rest / all) } };
}

void testAnAimIsMetAndNothingElseIsAskedFor()
{
    TuneWish wish;
    wish.aim = "less-mud";
    const auto r = tune({ knob("mud", -12.0, 0.0, -2.0) }, wish, mix, {});
    assert(r.outcome == TuneResult::Outcome::met && r.tries <= 6);
    assert(near(r.after.at("lowMidDb") - r.before.at("lowMidDb"), -2.0, 0.41) && r.values[0] < -2.0);
    const auto json = juce::JSON::parse(juce::String(r.toJson()));
    assert(json["result"].toString() == "met" && json["set"][0]["knob"].toString() == "mud" && static_cast<bool>(json["asked"][0]["met"]));

    wish.amount = 0.5;
    const auto half = tune({ knob("mud", -12.0, 0.0, -2.0) }, wish, mix, {});
    assert(half.outcome == TuneResult::Outcome::met && half.values[0] > r.values[0]);
}

void testALimitThatStandsInTheWay()
{
    TuneWish wish;
    wish.aim = "less-mud";
    const auto r = tune({ knob("mud", -4.0, 0.0, -2.0) }, wish, mix, {});
    assert(r.outcome == TuneResult::Outcome::closer && near(r.values[0], -4.0, 1.0e-6) && ! r.stopped.empty());
    assert(static_cast<bool>(juce::JSON::parse(juce::String(r.toJson()))["set"][0]["atItsLimit"]));

    // Held tighter still, the limit allows too little to be worth a change, and nothing is changed.
    const auto tight = tune({ knob("mud", -2.5, 0.0, -2.0) }, wish, mix, {});
    assert(tight.outcome == TuneResult::Outcome::noBetter && tight.values[0] == -2.0 && tight.after == tight.before);

    // A knob that does nothing to it leaves everything as it was.
    const auto idle = tune({ knob("idle", 0.0, 1.0, 0.5) }, wish, [](const std::vector<double>&, std::string& e) { return mix({ -2.0 }, e); }, {});
    assert(idle.outcome == TuneResult::Outcome::noBetter && idle.values[0] == 0.5 && idle.after == idle.before);
}

/// Pushing the knob meets the aim and squashes the peaks. The guard on the peaks wins.
void testAGuardIsNotBroken()
{
    const auto squash = [](const std::vector<double>& v, std::string&) -> std::optional<Figures>
    {
        return Figures{ { "integratedLufs", -14.0 }, { "plrDb", 12.0 - 10.0 * v[0] }, { "subDb", -10.0 + 4.0 * v[0] } };
    };
    TuneWish wish;
    wish.aim = "more-bass";
    const auto r = tune({ knob("drive", 0.0, 1.0, 0.0) }, wish, squash, {});
    assert(r.after.at("plrDb") >= 10.5 - 1.0e-6 && r.outcome != TuneResult::Outcome::met && r.stopped.find("plrDb") != std::string::npos);
    // Asked for by name, the peaks are no longer guarded.
    TuneWish named;
    named.targets = { { "subDb", -8.0 }, { "plrDb", 7.0 } };
    assert(tune({ knob("drive", 0.0, 1.0, 0.0) }, named, squash, {}).outcome == TuneResult::Outcome::met);
}

void testValuesForFigures()
{
    // An echo: its level goes with the mix knob, its time with the time knob, and at the end of the mix knob it is gone.
    const auto echo = [](const std::vector<double>& v, std::string&) -> std::optional<Figures>
    {
        Figures f{ { "peakDb", -3.0 }, { "noiseDb", -120.0 }, { "echoes", v[0] > 0.02 ? 3.0 : 0.0 } };
        if (v[0] > 0.02) { f["firstEchoDb"] = 20.0 * std::log10(v[0]); f["firstEchoMs"] = v[1]; }
        return f;
    };
    TuneWish wish;
    wish.targets = { { "firstEchoDb", -9.0 }, { "firstEchoMs", 380.0 } };
    TuneOptions options;
    options.tries = 20;
    const auto r = tune({ knob("mix", 0.0, 1.0, 0.8), knob("time", 10.0, 1000.0, 150.0, true) }, wish, echo, options);
    assert(r.outcome == TuneResult::Outcome::met && near(r.after.at("firstEchoDb"), -9.0, 0.5) && near(r.after.at("firstEchoMs"), 380.0, 19.0));

    // A decay of twenty times the one wanted, hundreds of tolerances away.
    TuneWish shorter;
    shorter.targets = { { "decaySeconds", 0.5 } };
    const auto decay = tune({ knob("decay", 0.1, 20.0, 10.0, true) }, shorter,
        [](const std::vector<double>& v, std::string&) { return std::optional<Figures>(Figures{ { "peakDb", -3.0 }, { "decaySeconds", 0.8 * v[0] } }); }, {});
    assert(decay.outcome == TuneResult::Outcome::met && near(decay.values[0], 0.625, 0.04));

    wish.targets = { { "wobbleCents", 4.0 } };
    const auto none = tune({ knob("mix", 0.0, 1.0, 0.8), knob("time", 10.0, 1000.0, 150.0) }, wish, echo, options);
    assert(none.outcome == TuneResult::Outcome::failed && none.error.find("firstEchoMs") != std::string::npos);
}

void testBudgetsAndRefusals()
{
    TuneWish wish;
    wish.targets = { { "lowMidDb", -30.0 } };
    TuneOptions few;
    few.tries = 5;
    int calls = 0;
    const auto counted = [&](const std::vector<double>& v, std::string& e) { ++calls; return mix(v, e); };
    const auto r = tune({ knob("mud", -40.0, 0.0, -2.0), knob("top", -20.0, 0.0, -10.0) }, wish, counted, few);
    assert(calls <= 5 && r.tries == calls);

    TuneOptions brief;
    wish.targets = { { "lowMidDb", -60.0 } };
    brief.tries = 60;
    brief.seconds = 0.2;
    const auto slow = tune({ knob("mud", -40.0, 0.0, -2.0) }, wish, [&](const std::vector<double>& v, std::string& e)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        return mix(v, e);
    }, brief);
    assert(slow.tries <= 4 && slow.stopped.find("time") != std::string::npos);

    // A try that cannot be made is a failure with its reason, and the settings are where they began.
    int n = 0;
    const auto broken = tune({ knob("mud", -40.0, 0.0, -2.0) }, wish, [&](const std::vector<double>& v, std::string& e) -> std::optional<Figures>
    {
        if (++n == 3) { e = "the disk is full"; return std::nullopt; }
        return mix(v, e);
    }, {});
    assert(broken.outcome == TuneResult::Outcome::failed && broken.error == "the disk is full" && broken.values[0] == -2.0);

    TuneWish already;
    already.targets = { { "plrDb", 12.2 } };
    assert(tune({ knob("mud", -40.0, 0.0, -2.0) }, already, mix, {}).outcome == TuneResult::Outcome::already);

    const auto refused = [&](TuneWish w, std::vector<TuneKnob> k) { const auto t = tune(k, w, mix, {}); return t.outcome == TuneResult::Outcome::failed && ! t.error.empty(); };
    assert(refused({}, { knob("mud", -4.0, 0.0, -2.0) }));
    assert(refused({ "nicer", 1.0, {} }, { knob("mud", -4.0, 0.0, -2.0) }));
    assert(refused({ "less-mud", 9.0, {} }, { knob("mud", -4.0, 0.0, -2.0) }));
    assert(refused({ "less-mud", 1.0, { { "airDb", 1.0 } } }, { knob("mud", -4.0, 0.0, -2.0) }));
    assert(refused({ "less-mud", 1.0, {} }, {}));
    assert(! tune({ knob("mud", -4.0, 0.0, -2.0) }, { "less-mud", 1.0, {} }, [](const std::vector<double>&, std::string&) { return std::optional<Figures>(Figures{}); }, {}).error.empty());
}

void testKnobTexts()
{
    TuneKnobText t;
    std::string error;
    assert(readTuneKnobText("pad.level", t, error) && t.name == "pad.level" && ! t.lowest);
    assert(readTuneKnobText(" pad.level  -28 -20 ", t, error) && *t.lowest == -28.0 && *t.highest == -20.0);
    assert(! readTuneKnobText("pad.level -28", t, error) && ! readTuneKnobText("", t, error) && ! readTuneKnobText("pad low high", t, error));
    auto k = knob("pad.level", -30.0, -18.0, -24.0);
    assert(limitTuneKnob({ "pad.level", -28.0, -20.0 }, -80.0, 0.0, k, error) && k.lowest == -28.0 && k.highest == -20.0);
    assert(! limitTuneKnob({ "pad.level", -20.0, -28.0 }, -80.0, 0.0, k, error));
    assert(! limitTuneKnob({ "pad.level", -22.0, -20.0 }, -80.0, 0.0, k, error) && error.find("-24") != std::string::npos);
    assert(! limitTuneKnob({ "pad.level", -90.0, -20.0 }, -80.0, 0.0, k, error));
}

/// Every aim names a figure the balance has, so that none is a word that does nothing.
void testEveryAimHasItsFigure()
{
    for (const auto& a : tuneAims())
    {
        bool found = false;
        for (const auto& [name, meaning] : balanceFigureNames())
            found = found || name == a.figure;
        assert(found && ! a.meaning.empty() && (a.atLeast.has_value() || a.change != 0.0));
    }
}

} // namespace

int main()
{
    testTheSearches();
    testAnAimIsMetAndNothingElseIsAskedFor();
    testALimitThatStandsInTheWay();
    testAGuardIsNotBroken();
    testValuesForFigures();
    testBudgetsAndRefusals();
    testKnobTexts();
    testEveryAimHasItsFigure();
    std::printf("TuneTest passed\n");
    return 0;
}
