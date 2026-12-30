// src/ops/Tune.cpp
#include "valis/Tune.h"

#include "valis/Search.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace valis {

namespace {

constexpr double kGuardWeight = 2.0;
constexpr double kPreferred = 0.15;     // the bands an aim does not name should stay where they are, if that costs nothing
constexpr double kStayPut = 0.3;        // of two settings that do as well, the one nearer the start

std::string written(const juce::var& json)
{
    return juce::JSON::toString(json, juce::JSON::FormatOptions{}.withSpacing(juce::JSON::Spacing::none).withMaxDecimalPlaces(3)).toStdString();
}

juce::var rounded(double v)
{
    const double places = std::abs(v) >= 100.0 ? 10.0 : 1000.0;
    return std::round(v * places) / places;
}

/// How close is close enough to a figure somebody asked for by value.
double toleranceFor(const std::string& figure, double value)
{
    const auto ends = [&](const char* with) { return juce::String(figure).endsWith(with); };
    if (ends("orrelation")) return 0.03;
    if (ends("Db") || ends("Dbtp") || ends("Lufs") || ends("Lu")) return 0.5;
    if (figure == "echoes") return 0.5;
    if (ends("Cents") || ends("Percent")) return std::max(0.3, 0.1 * std::abs(value));
    return std::max(1.0e-3, 0.05 * std::abs(value));        // times and frequencies
}

bool hit(const TuneTerm& t, const Figures& f)
{
    const auto at = f.find(t.figure);
    return at != f.end() && std::abs(t.miss(at->second)) <= 1.0 + 1.0e-9;
}

/// Broken only if it is off by anything at all: a guard's value has its margin in it already.
bool holds(const TuneTerm& t, const Figures& f)
{
    const auto at = f.find(t.figure);
    return at == f.end() || std::abs(t.miss(at->second)) < 1.0e-6;
}

bool isWish(const TuneTerm& t) { return ! t.guard && t.weight >= 1.0; }

} // namespace

double TuneKnob::toUnit(double value) const
{
    value = std::clamp(value, lowest, highest);
    return logarithmic ? std::log(value / lowest) / std::log(highest / lowest) : (value - lowest) / (highest - lowest);
}

double TuneKnob::toValue(double unit) const
{
    double v = logarithmic ? lowest * std::pow(highest / lowest, unit) : lowest + (highest - lowest) * unit;
    if (resolution > 0.0)
        v = std::round(v / resolution) * resolution;
    return std::clamp(v, lowest, highest);
}

double TuneTerm::miss(double measured) const
{
    double off = octaves ? std::log2(std::max(measured, 1.0e-6) / std::max(value, 1.0e-6)) : measured - value;
    if (kind == Kind::atLeast) off = std::min(0.0, off);
    if (kind == Kind::atMost)  off = std::max(0.0, off);
    return off / tolerance;
}

const std::vector<TuneAim>& tuneAims()
{
    static const std::vector<TuneAim> aims{
        { "less-mud",    "the share from 120 to 400 Hz down 2 dB", "lowMidDb", -2.0, false, {} },
        { "less-harsh",  "the share from 2 to 5 kHz down 2 dB",    "presenceDb", -2.0, false, {} },
        { "brighter",    "the centre of the spectrum up a quarter of an octave", "centroidHz", 0.25, true, {} },
        { "darker",      "the centre of the spectrum down a quarter of an octave", "centroidHz", -0.25, true, {} },
        { "more-bass",   "the share under 120 Hz up 2 dB",   "subDb", 2.0, false, {} },
        { "less-bass",   "the share under 120 Hz down 2 dB", "subDb", -2.0, false, {} },
        { "more-punch",  "peaks 1.5 dB further above the loudness", "plrDb", 1.5, false, {} },
        { "wider",       "the sides up 2 dB against the middle",   "widthDb", 2.0, false, {} },
        { "narrower",    "the sides down 2 dB against the middle", "widthDb", -2.0, false, {} },
        { "firmer-bass", "left and right alike under 120 Hz, a correlation of 0.9 or more", "lowCorrelation", 0.0, false, 0.9 } };
    return aims;
}

std::string tuneAimList()
{
    std::string out;
    for (const auto& a : tuneAims())
        out += (out.empty() ? "" : ", ") + a.name + " (" + a.meaning + ")";
    return out;
}

bool tuneTerms(const TuneWish& wish, const Figures& now, std::vector<TuneTerm>& terms, std::string& error)
{
    terms.clear();
    const auto missing = [&](const std::string& figure)
    {
        std::string has;
        for (const auto& [name, v] : now)
            has += (has.empty() ? "" : ", ") + name;
        error = "this sound has no figure " + figure + "; it has " + (has.empty() ? "none" : has);
        return false;
    };
    if (wish.aim.empty() == wish.targets.empty())
    {
        error = "give either an aim or targets. The aims are " + tuneAimList();
        return false;
    }

    for (const auto& [figure, value] : wish.targets)
    {
        if (now.find(figure) == now.end())
            return missing(figure);
        if (! std::isfinite(value))
        {
            error = "the target for " + figure + " is not a number";
            return false;
        }
        terms.push_back({ figure, TuneTerm::Kind::near, value, toleranceFor(figure, value), false, false, 1.0 });
    }

    if (! wish.aim.empty())
    {
        const auto aim = std::find_if(tuneAims().begin(), tuneAims().end(), [&](const TuneAim& a) { return a.name == wish.aim; });
        if (aim == tuneAims().end())
        {
            error = "there is no aim " + wish.aim + "; the aims are " + tuneAimList();
            return false;
        }
        if (! (wish.amount >= 0.25 && wish.amount <= 3.0))
        {
            error = "amount lies in 0.25 to 3; 1 is the aim's own step";
            return false;
        }
        const auto at = now.find(aim->figure);
        if (at == now.end())
            return missing(aim->figure);
        TuneTerm wanted;
        wanted.figure = aim->figure;
        wanted.octaves = aim->octaves;
        if (aim->atLeast)
        {
            wanted.kind = TuneTerm::Kind::atLeast;
            wanted.value = *aim->atLeast;
            wanted.tolerance = 0.02;
        }
        else
        {
            const double change = aim->change * wish.amount;
            wanted.value = aim->octaves ? at->second * std::pow(2.0, change) : at->second + change;
            wanted.tolerance = 0.2 * std::abs(change);
        }
        terms.push_back(wanted);

        for (const char* zone : { "subDb", "lowMidDb", "midDb", "presenceDb", "airDb" })
            if (const auto z = now.find(zone); z != now.end() && zone != aim->figure && z->second > -40.0)
                terms.push_back({ zone, TuneTerm::Kind::near, z->second, 1.0, false, false, kPreferred });
    }

    // What no wish may cost, unless it is the wish: transients, a bass that holds in mono, and a click that clips.
    const auto guard = [&](const char* figure, TuneTerm::Kind kind, double value, double tolerance)
    {
        for (const auto& t : terms)
            if (t.figure == figure && isWish(t))
                return;
        if (now.find(figure) != now.end())
            terms.push_back({ figure, kind, value, tolerance, false, true, kGuardWeight });
    };
    const auto have = [&](const char* figure, double otherwise) { const auto at = now.find(figure); return at == now.end() ? otherwise : at->second; };
    guard("plrDb", TuneTerm::Kind::atLeast, have("plrDb", 0.0) - 1.5, 0.5);
    guard("lowCorrelation", TuneTerm::Kind::atLeast, std::min(0.5, have("lowCorrelation", 0.5) - 0.05), 0.05);
    guard("peakDb", TuneTerm::Kind::atMost, std::max(3.0, have("peakDb", 0.0)), 0.5);
    guard("noiseDb", TuneTerm::Kind::atMost, std::max(-80.0, have("noiseDb", -120.0) + 3.0), 3.0);
    return true;
}

namespace {

constexpr double kFar = 20.0;

/// A miss of many tolerances, drawn in so that it does not drown the rest, and still smaller the nearer it is: cut off flat, a
/// target a long way away would show the search no way towards it.
double drawnIn(double miss)
{
    const double size = std::abs(miss);
    return size <= kFar ? miss : std::copysign(kFar * (1.0 + std::log(size / kFar)), miss);
}

} // namespace

TuneResult tune(const std::vector<TuneKnob>& knobs, const TuneWish& wish, const TuneMeasure& measure, const TuneOptions& options)
{
    TuneResult result;
    result.knobs = knobs;
    for (const auto& k : knobs)
        result.values.push_back(k.start);
    if (knobs.empty() || knobs.size() > TuneOptions::kMostKnobs)
    {
        result.error = "name one to three knobs to turn";
        return result;
    }
    const int budget = std::clamp(options.tries, static_cast<int>(knobs.size()) + 2, TuneOptions::kMostTries);

    using Clock = std::chrono::steady_clock;
    const auto began = Clock::now();
    const auto seconds = [](Clock::time_point from) { return std::chrono::duration<double>(Clock::now() - from).count(); };
    double slowest = 0.0;
    const auto attempt = [&](const std::vector<double>& values) -> std::optional<Figures>
    {
        const auto from = Clock::now();
        ++result.tries;
        auto figures = measure(values, result.error);
        slowest = std::max(slowest, seconds(from));
        return figures;
    };

    const auto before = attempt(result.values);
    if (! before)
        return result;
    if (before->empty())
    {
        result.error = "nothing sounds, so there is nothing to tune";
        return result;
    }
    result.before = result.after = *before;
    if (! tuneTerms(wish, *before, result.terms, result.error))
        return result;

    // The best is kept here and not in the search, which minimises preferences too: a setting counts only if no guard breaks,
    // and then by how near it is to the wish.
    const auto distance = [&](const Figures& f)
    {
        double sum = 0.0;
        for (const auto& t : result.terms)
            if (isWish(t))
            {
                const auto at = f.find(t.figure);
                const double miss = at == f.end() ? 100.0 : t.miss(at->second);
                sum += miss * miss;
            }
        return sum;
    };
    const auto met = [&](const Figures& f) { return std::all_of(result.terms.begin(), result.terms.end(), [&](const TuneTerm& t) { return ! isWish(t) || hit(t, f); }); };
    const auto safe = [&](const Figures& f) { return std::all_of(result.terms.begin(), result.terms.end(), [&](const TuneTerm& t) { return ! t.guard || holds(t, f); }); };

    if (met(*before))
    {
        result.outcome = TuneResult::Outcome::already;
        return result;
    }

    const double startDistance = distance(*before);
    double best = startDistance;
    double nearestRefused = startDistance;      // a try that came nearer and broke a guard, which is worth telling
    std::string guardsBroken;
    bool done = false, failed = false;

    UnitPoint start;
    for (const auto& k : knobs)
        start.push_back(k.toUnit(k.start));

    const auto residuals = [&](const UnitPoint& unit) -> std::optional<std::vector<double>>
    {
        if (done)
            return std::nullopt;
        std::optional<Figures> figures;
        if (unit == start)
            figures = before;                       // measured already, and at the exact values, which rounding could move
        else
        {
            if (result.tries >= budget)
            {
                result.stopped = "all " + std::to_string(budget) + " tries were used";
                return std::nullopt;
            }
            if (options.seconds > 0.0 && seconds(began) + slowest > options.seconds)
            {
                result.stopped = "time ran out after " + std::to_string(result.tries) + " tries";
                return std::nullopt;
            }
            std::vector<double> values;
            for (std::size_t i = 0; i < knobs.size(); ++i)
                values.push_back(knobs[i].toValue(unit[i]));
            figures = attempt(values);
            if (! figures)
            {
                failed = true;
                return std::nullopt;
            }
            if (const double d = distance(*figures); d < best && safe(*figures))
            {
                best = d;
                result.values = values;
                result.after = *figures;
                done = met(*figures);
            }
            else if (d < nearestRefused && ! safe(*figures))
            {
                nearestRefused = d;
                guardsBroken.clear();
                for (const auto& t : result.terms)
                    if (t.guard && ! holds(t, *figures))
                        guardsBroken += (guardsBroken.empty() ? "" : " and ") + t.figure;
            }
        }
        std::vector<double> r;
        for (const auto& t : result.terms)
        {
            const auto at = figures->find(t.figure);
            // A figure that a setting has lost, such as an echo that is gone, is as far off as can be.
            r.push_back(t.weight * (at == figures->end() ? kFar : drawnIn(t.miss(at->second))));
        }
        for (std::size_t i = 0; i < unit.size(); ++i)
            r.push_back(kStayPut * (unit[i] - start[i]));
        return r;
    };
    leastSquares(residuals, start);

    if (failed)
    {
        result.values.clear();
        for (const auto& k : knobs)
            result.values.push_back(k.start);
        result.after = result.before;
        return result;
    }
    // Less than a third of the way is not worth a change of settings: it is mostly knobs run to their ends that do little.
    constexpr double kWorthwhile = (2.0 / 3.0) * (2.0 / 3.0);
    if (! done && best > kWorthwhile * startDistance)
    {
        for (std::size_t i = 0; i < knobs.size(); ++i)
            result.values[i] = knobs[i].start;
        result.after = result.before;
        result.outcome = TuneResult::Outcome::noBetter;
    }
    else
        result.outcome = done ? TuneResult::Outcome::met : TuneResult::Outcome::closer;
    if (! done && result.stopped.empty())
        result.stopped = "no setting inside these limits comes nearer";
    if (! done && nearestRefused < best)
        result.stopped += "; one that came nearer was refused for what it did to " + guardsBroken;
    return result;
}

std::string TuneResult::toJson() const
{
    static const char* words[] = { "failed", "already", "met", "closer", "no better" };
    auto* root = new juce::DynamicObject();
    const juce::var json(root);
    root->setProperty("result", words[static_cast<int>(outcome)]);

    juce::Array<juce::var> set, asked;
    for (std::size_t i = 0; i < knobs.size(); ++i)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("knob", juce::String(knobs[i].name));
        o->setProperty("from", rounded(knobs[i].start));
        o->setProperty("to", rounded(values[i]));
        const double unit = knobs[i].toUnit(values[i]);
        if (values[i] != knobs[i].start && (unit < 1.0e-6 || unit > 1.0 - 1.0e-6))
            o->setProperty("atItsLimit", true);
        set.add(juce::var(o));
    }
    root->setProperty("set", set);

    const auto find = [](const Figures& f, const std::string& name) { const auto at = f.find(name); return at == f.end() ? juce::var() : rounded(at->second); };
    for (const auto& t : terms)
        if (isWish(t))
        {
            auto* o = new juce::DynamicObject();
            o->setProperty("figure", juce::String(t.figure));
            o->setProperty(t.kind == TuneTerm::Kind::atLeast ? "atLeast" : "wanted", rounded(t.value));
            o->setProperty("before", find(before, t.figure));
            o->setProperty("after", find(after, t.figure));
            o->setProperty("met", hit(t, after));
            asked.add(juce::var(o));
        }
    root->setProperty("asked", asked);

    // Everything else that moved enough to notice, so that nothing is gained in silence at the cost of something else.
    auto* moved = new juce::DynamicObject();
    const juce::var others(moved);
    for (const auto& [name, v] : after)
    {
        const auto was = before.find(name);
        if (was == before.end() || std::abs(v - was->second) <= toleranceFor(name, was->second)
            || std::any_of(terms.begin(), terms.end(), [&](const TuneTerm& t) { return isWish(t) && t.figure == name; }))
            continue;
        juce::Array<juce::var> pair{ rounded(was->second), rounded(v) };
        moved->setProperty(juce::Identifier(juce::String(name)), pair);
    }
    if (moved->getProperties().size() > 0)
        root->setProperty("alsoMoved", others);

    root->setProperty("tries", tries);
    if (! stopped.empty())
        root->setProperty("stopped", juce::String(stopped));
    return written(json);
}

std::string tunePlanJson(const std::vector<TuneKnob>& knobs, const TuneWish& wish, const TuneOptions& options)
{
    auto* root = new juce::DynamicObject();
    const juce::var json(root);
    root->setProperty("result", "plan only, nothing was tried");
    juce::Array<juce::var> list;
    for (const auto& k : knobs)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("knob", juce::String(k.name));
        o->setProperty("now", rounded(k.start));
        o->setProperty("lowest", rounded(k.lowest));
        o->setProperty("highest", rounded(k.highest));
        list.add(juce::var(o));
    }
    root->setProperty("knobs", list);
    for (const auto& a : tuneAims())
        if (a.name == wish.aim)
            root->setProperty("aim", juce::String(a.meaning));
    root->setProperty("triesAtMost", options.tries);
    return written(json);
}

bool readTuneKnobText(const std::string& text, TuneKnobText& knob, std::string& error)
{
    auto words = juce::StringArray::fromTokens(juce::String(text), " ", "");
    words.removeEmptyStrings();
    const auto isNumber = [](const juce::String& s) { return s.containsAnyOf("0123456789") && s.containsOnly("0123456789+-.eE"); };
    if (words.size() == 3 && isNumber(words[1]) && isNumber(words[2]))
    {
        knob = { words[0].toStdString(), words[1].getDoubleValue(), words[2].getDoubleValue() };
        return true;
    }
    if (words.size() == 1)
    {
        knob = { words[0].toStdString(), {}, {} };
        return true;
    }
    error = "\"" + text + "\" is not a knob: write its name, or its name, its lowest and its highest value, with spaces between";
    return false;
}

bool limitTuneKnob(const TuneKnobText& text, double allowedLowest, double allowedHighest, TuneKnob& knob, std::string& error)
{
    if (text.lowest)
    {
        knob.lowest = *text.lowest;
        knob.highest = *text.highest;
    }
    const auto say = [](double v) { return juce::String(std::round(v * 1000.0) / 1000.0).toStdString(); };
    if (! (knob.lowest < knob.highest) || knob.lowest < allowedLowest || knob.highest > allowedHighest)
    {
        error = knob.name + " goes from " + say(allowedLowest) + " to " + say(allowedHighest) + ", the lower limit first";
        return false;
    }
    if (knob.start < knob.lowest || knob.start > knob.highest)
    {
        error = knob.name + " is at " + say(knob.start) + " now, which the limits " + say(knob.lowest) + " to " + say(knob.highest) + " leave out";
        return false;
    }
    if (knob.logarithmic && knob.lowest <= 0.0)
        knob.logarithmic = false;
    return true;
}

} // namespace valis
