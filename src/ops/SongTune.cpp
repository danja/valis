// src/ops/SongTune.cpp
#include "valis/SongTune.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace valis {

namespace {

/// "pad.level" as its two halves; a knob of the whole mix has no stem.
std::pair<std::string, std::string> halves(const std::string& name)
{
    const auto dot = name.rfind('.');
    return dot == std::string::npos ? std::pair<std::string, std::string>{ {}, name } : std::pair{ name.substr(0, dot), name.substr(dot + 1) };
}

/// Where a knob's value lives in the song. Null if the song has no such knob.
double* knobOf(Song& song, const std::string& name)
{
    const auto [stemName, knob] = halves(name);
    if (stemName.empty())
        return knob == "room" ? &song.roomAmount : knob == "drive" ? &song.drive : nullptr;
    for (auto& s : song.stems)
        if (s.name == stemName && ! s.silent)
            return knob == "level" ? &s.level : knob == "pan" ? &s.pan : knob == "highpass" ? &s.highpass : nullptr;
    return nullptr;
}

/// The band a wish is about, as a figure's name, or none.
std::string bandOf(const TuneWish& wish)
{
    const auto isBand = [](const std::string& f) { return f == "subDb" || f == "lowMidDb" || f == "midDb" || f == "presenceDb" || f == "airDb"; };
    for (const auto& a : tuneAims())
        if (a.name == wish.aim && isBand(a.figure))
            return a.figure;
    for (const auto& [figure, value] : wish.targets)
        if (isBand(figure))
            return figure;
    return {};
}

/// The power a filtered stem puts into a band of the mix at this gain, on any one scale.
double powerIn(const std::string& band, const MixStem& stem, double gainDb)
{
    const LoudnessReport unmeasured{ -20.0, 0.0, 0.0, 0.0, 0.0 };      // only the bands are wanted
    const auto figures = measureBalance(stem.audio.left, stem.audio.right, stem.audio.sampleRate, &unmeasured).figures();
    const auto share = figures.find(band);
    if (share == figures.end())
        return 0.0;
    double power = 0.0;
    for (const auto* side : { &stem.audio.left, &stem.audio.right })
        for (const float v : *side)
            power += static_cast<double>(v) * v;
    return power * std::pow(10.0, (gainDb + share->second) / 10.0);
}

} // namespace

bool songTuneKnobs(const Song& song, const std::vector<std::string>& texts, std::vector<TuneKnob>& knobs, std::string& error)
{
    knobs.clear();
    Song copy = song;
    for (const auto& text : texts)
    {
        TuneKnobText wanted;
        if (! readTuneKnobText(text, wanted, error))
            return false;
        const double* now = knobOf(copy, wanted.name);
        if (now == nullptr)
        {
            std::string names;
            for (const auto& s : song.stems)
                if (! s.silent)
                    names += (names.empty() ? "" : ", ") + s.name;
            error = "the mix has no knob " + wanted.name + ". Write STEM.level, STEM.pan or STEM.highpass, or room or drive; the stems are " + names;
            return false;
        }
        if (std::any_of(knobs.begin(), knobs.end(), [&](const TuneKnob& k) { return k.name == wanted.name; }))
        {
            error = wanted.name + " is named twice";
            return false;
        }

        // The limits when none are given are what a person would try, not all that the song file allows.
        const auto kind = halves(wanted.name).second;
        TuneKnob k;
        k.name = wanted.name;
        k.start = *now;
        double lowest = 0.0, highest = 1.0;
        if (kind == "level")
        {
            lowest = -80.0; highest = 0.0;
            k.lowest = k.start - 4.0; k.highest = k.start + 4.0; k.resolution = 0.1;
        }
        else if (kind == "pan")
        {
            lowest = -1.0;
            k.lowest = k.start - 0.5; k.highest = k.start + 0.5; k.resolution = 0.01;
        }
        else if (kind == "highpass")
        {
            highest = 2000.0;
            k.lowest = 0.0; k.highest = std::max(150.0, 2.0 * k.start); k.resolution = 1.0;
        }
        else if (kind == "room")
        {
            k.lowest = 0.0; k.highest = std::max(0.3, 2.0 * k.start); k.resolution = 0.005;
        }
        else
        {
            lowest = 0.1; highest = 10.0;
            k.lowest = 0.5 * k.start; k.highest = 2.0 * k.start; k.resolution = 0.01; k.logarithmic = true;
        }
        k.lowest = std::max(k.lowest, lowest);
        k.highest = std::min(k.highest, highest);
        if (! limitTuneKnob(wanted, lowest, highest, k, error))
            return false;
        knobs.push_back(k);
    }
    return true;
}

std::string SongTuneResult::holdersJson() const
{
    auto* shares = new juce::DynamicObject();
    const juce::var json(shares);
    for (std::size_t i = 0; i < holders.size() && i < 5; ++i)
        shares->setProperty(juce::Identifier(juce::String(holders[i].first)), static_cast<int>(std::lround(holders[i].second)));
    return "\"mostOf_" + band + "_percent\":" + juce::JSON::toString(json, true).toStdString();
}

std::string SongTuneResult::toJson() const
{
    auto json = tuned.toJson();
    json.pop_back();
    const bool useful = tuned.outcome == TuneResult::Outcome::closer || tuned.outcome == TuneResult::Outcome::noBetter;
    if (useful && ! holders.empty())
        json += "," + holdersJson();
    if (! missing.empty())
    {
        juce::Array<juce::var> names;
        for (const auto& m : missing)
            names.add(juce::String(m));
        json += ",\"missing\":" + juce::JSON::toString(juce::var(names), true).toStdString();
    }
    return json + "}";
}

SongTuneResult tuneSong(const Song& song, const std::string& wavDirectory, const SongTuneRequest& request, bool dryRun)
{
    SongTuneResult result;
    auto& error = result.tuned.error;
    std::vector<TuneKnob> knobs;
    if (! songTuneKnobs(song, request.knobs, knobs, error))
        return result;

    result.band = bandOf(request.wish);
    result.tuned.knobs = knobs;

    // The stems that move are kept as they were read; the rest are added up once. A stem that follows one that moves, moves.
    const auto moves = [&](const SongStem& s)
    {
        return std::any_of(knobs.begin(), knobs.end(), [&](const TuneKnob& k)
        {
            const auto stem = halves(k.name).first;
            return ! stem.empty() && (stem == s.name || stem == s.follows);
        });
    };
    std::vector<const SongStem*> order;
    for (const bool follower : { false, true })
        for (const auto& s : song.stems)
            if (! s.silent && s.follows.empty() != follower)
                order.push_back(&s);

    StereoAudio bed;
    std::map<std::string, double> fixedGains;
    std::vector<MixStem> moving;
    const auto note = [&](const MixStem& stem, double gain)
    {
        if (! result.band.empty())
            result.holders.emplace_back(stem.name, powerIn(result.band, stem, gain));
    };
    for (const auto* s : order)
    {
        MixStem stem;
        std::string unread;
        if (! readMixStem(*s, wavDirectory, stem, unread))
        {
            result.missing.push_back(s->name);
            continue;
        }
        if (bed.left.empty())
        {
            bed.sampleRate = stem.audio.sampleRate;
            bed.left.assign(songmix::mixFrames(song, bed.sampleRate), 0.0f);
            bed.right = bed.left;
        }
        if (std::abs(stem.audio.sampleRate - bed.sampleRate) > 0.5)
        {
            error = "stem " + s->name + " is at another sample rate than the rest";
            return result;
        }
        const bool isMoving = moves(*s);
        if (isMoving)
            moving.push_back(stem);
        const double measured = songmix::filterAndMeasure(stem);
        double gain = stem.levelDb - measured;
        if (! stem.follows.empty())
        {
            const auto leader = fixedGains.find(stem.follows);
            if (leader == fixedGains.end())
            {
                error = "stem " + stem.name + " follows " + stem.follows + ", which is not in this mix";
                return result;
            }
            gain = leader->second + stem.levelDb;
        }
        fixedGains[stem.name] = gain;
        note(stem, gain);
        if (! isMoving)
            songmix::addStem(stem, gain, bed);
    }
    for (const auto& k : knobs)
        if (const auto stem = halves(k.name).first; ! stem.empty()
            && std::none_of(moving.begin(), moving.end(), [&](const MixStem& m) { return m.name == stem; }))
        {
            error = "stem " + stem + " has no wav in " + wavDirectory + " (render the song first)";
            return result;
        }
    if (bed.left.empty())
    {
        error = "no stem wavs in " + wavDirectory + " (render the song first)";
        return result;
    }

    double all = 0.0;
    for (const auto& h : result.holders)
        all += h.second;
    for (auto& h : result.holders)
        h.second = all > 0.0 ? 100.0 * h.second / all : 0.0;
    std::sort(result.holders.begin(), result.holders.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    if (dryRun)
        return result;

    const auto measure = [&](const std::vector<double>& values, std::string& why) -> std::optional<Figures>
    {
        Song trial = song;
        for (std::size_t i = 0; i < knobs.size(); ++i)
            *knobOf(trial, knobs[i].name) = values[i];

        StereoAudio sum = bed;
        auto gains = fixedGains;
        for (const auto& raw : moving)
        {
            MixStem stem = raw;
            const auto* settings = trial.findStem(raw.name);
            stem.levelDb = settings->level;
            stem.pan = settings->pan;
            stem.highpassHz = settings->highpass;
            const double measured = songmix::filterAndMeasure(stem);
            if (! stem.follows.empty() && gains.find(stem.follows) == gains.end())
            {
                why = "stem " + stem.name + " follows " + stem.follows + ", which is not in this mix";
                return std::nullopt;
            }
            const double gain = stem.follows.empty() ? stem.levelDb - measured : gains[stem.follows] + stem.levelDb;
            gains[stem.name] = gain;
            songmix::addStem(stem, gain, sum);
        }
        MixReport report;
        songmix::finishMix(trial, std::move(sum), request.mix, report);
        return measureBalance(report.mix.left, report.mix.right, report.mix.sampleRate, &report.loudness).figures();
    };
    result.tuned = tune(knobs, request.wish, measure, request.options);
    return result;
}

} // namespace valis
