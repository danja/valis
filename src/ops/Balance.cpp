// src/ops/Balance.cpp
#include "valis/Balance.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace valis {

namespace {

constexpr int kOrder = 13;
constexpr int kFrame = 1 << kOrder;         // 5.9 Hz a bin at 48 kHz, so the lowest zone has 17
constexpr double kLowest = 20.0, kHighest = 20000.0, kLowTop = 120.0;
constexpr double kFloorDb = -60.0;
constexpr std::array<double, Balance::kZones + 1> kEdges{ kLowest, kLowTop, 400.0, 2000.0, 5000.0, kHighest };
constexpr std::array<const char*, Balance::kZones> kZoneNames{ "subDb", "lowMidDb", "midDb", "presenceDb", "airDb" };

double ratioDb(double part, double whole)
{
    return whole > 0.0 && part > 0.0 ? std::max(kFloorDb, 10.0 * std::log10(part / whole)) : kFloorDb;
}

std::string rounded(const std::string& name, double v)
{
    const bool fine = name == "correlation" || name == "lowCorrelation";
    const bool whole = std::abs(v) >= 100.0;
    char text[64];
    std::snprintf(text, sizeof text, "%.*f", whole ? 0 : 2, v);
    std::string out = text;
    if (! fine && ! whole && out.find('.') != std::string::npos)
        while (out.back() == '0' || out.back() == '.')
        {
            const bool point = out.back() == '.';
            out.pop_back();
            if (point) break;
        }
    return out == "-0" ? "0" : out;
}

} // namespace

Balance measureBalance(const std::vector<float>& left, const std::vector<float>& right, double rate, const LoudnessReport* loudness)
{
    Balance b;
    b.stereo = ! right.empty() && right.size() == left.size();
    if (left.empty() || rate <= 0.0)
    {
        b.silent = true;
        return b;
    }
    b.loudness = loudness != nullptr ? *loudness : measureLoudness(left, right, rate);
    b.plrDb = b.loudness.truePeakDbtp - b.loudness.integratedLufs;

    juce::dsp::FFT fft(kOrder);
    std::vector<float> window(kFrame), l(2 * kFrame), r(2 * kFrame);
    for (int i = 0; i < kFrame; ++i)
        window[static_cast<std::size_t>(i)] = 0.5f - 0.5f * std::cos(6.2831853f * static_cast<float>(i) / kFrame);

    // Both channels' power, so that a sound opposite in the two sides is still counted.
    std::vector<double> power(kFrame / 2, 0.0);
    double lowLeft = 0.0, lowRight = 0.0, lowCross = 0.0;
    const auto take = [&](const std::vector<float>& from, std::size_t at, std::vector<float>& into)
    {
        std::fill(into.begin(), into.end(), 0.0f);
        for (std::size_t i = 0; i < static_cast<std::size_t>(kFrame) && at + i < from.size(); ++i)
            into[i] = std::isfinite(from[at + i]) ? from[at + i] * window[i] : 0.0f;
        fft.performRealOnlyForwardTransform(into.data(), true);
    };
    const double binHz = rate / kFrame;
    for (std::size_t at = 0; at == 0 || at + kFrame / 2 < left.size(); at += kFrame / 2)
    {
        take(left, at, l);
        if (b.stereo)
            take(right, at, r);
        for (std::size_t k = 1; k < power.size(); ++k)
        {
            const double lr = l[2 * k], li = l[2 * k + 1];
            const double leftPower = lr * lr + li * li;
            power[k] += leftPower;
            if (! b.stereo)
                continue;
            const double rr = r[2 * k], ri = r[2 * k + 1];
            const double rightPower = rr * rr + ri * ri;
            power[k] += rightPower;
            const double hz = static_cast<double>(k) * binHz;
            if (hz >= kLowest && hz < kLowTop)
            {
                lowLeft += leftPower;
                lowRight += rightPower;
                lowCross += lr * rr + li * ri;
            }
        }
    }

    double total = 0.0, weighted = 0.0;
    std::array<double, Balance::kZones> zones{};
    for (std::size_t k = 1; k < power.size(); ++k)
    {
        const double hz = static_cast<double>(k) * binHz;
        if (hz < kLowest || hz >= kHighest)
            continue;
        total += power[k];
        weighted += hz * power[k];
        zones[static_cast<std::size_t>(std::upper_bound(kEdges.begin(), kEdges.end(), hz) - kEdges.begin()) - 1] += power[k];
    }
    b.silent = total <= 0.0 || b.loudness.truePeakDbtp < -90.0;
    if (b.silent)
        return b;
    for (std::size_t z = 0; z < zones.size(); ++z)
        b.zoneDb[z] = ratioDb(zones[z], total);
    b.centroidHz = weighted / total;

    if (b.stereo)
    {
        double ll = 0.0, rr = 0.0, lr = 0.0;
        for (std::size_t i = 0; i < left.size(); ++i)
            if (std::isfinite(left[i]) && std::isfinite(right[i]))
            {
                ll += static_cast<double>(left[i]) * left[i];
                rr += static_cast<double>(right[i]) * right[i];
                lr += static_cast<double>(left[i]) * right[i];
            }
        b.correlation = ll > 0.0 && rr > 0.0 ? lr / std::sqrt(ll * rr) : 1.0;
        b.widthDb = std::clamp(10.0 * std::log10((ll + rr - 2.0 * lr + 1.0e-20) / (ll + rr + 2.0 * lr + 1.0e-20)), kFloorDb, -kFloorDb);
        b.lowFound = b.zoneDb[0] > -40.0 && lowLeft > 0.0 && lowRight > 0.0;
        if (b.lowFound)
            b.lowCorrelation = lowCross / std::sqrt(lowLeft * lowRight);
    }
    return b;
}

const std::vector<std::pair<std::string, std::string>>& balanceFigureNames()
{
    static const std::vector<std::pair<std::string, std::string>> names{
        { "integratedLufs", "loudness" },
        { "rangeLu", "loudness range" },
        { "truePeakDbtp", "true peak" },
        { "plrDb", "true peak less loudness, which falls as transients are squashed" },
        { "subDb", "share of the power from 20 to 120 Hz" },
        { "lowMidDb", "share from 120 to 400 Hz, where mud gathers" },
        { "midDb", "share from 400 Hz to 2 kHz" },
        { "presenceDb", "share from 2 to 5 kHz, where harshness lies" },
        { "airDb", "share from 5 to 20 kHz" },
        { "centroidHz", "centre of mass of the spectrum, higher is brighter" },
        { "correlation", "correlation of left and right" },
        { "lowCorrelation", "correlation of left and right below 120 Hz" },
        { "widthDb", "side level against mid level" } };
    return names;
}

Figures Balance::figures() const
{
    Figures f;
    if (silent)
        return f;
    f["truePeakDbtp"] = loudness.truePeakDbtp;
    if (loudness.integratedLufs > -100.0)       // under 0.4 s there is none
    {
        f["integratedLufs"] = loudness.integratedLufs;
        f["rangeLu"] = loudness.rangeLu;
        f["plrDb"] = plrDb;
    }
    for (std::size_t z = 0; z < kZones; ++z)
        f[kZoneNames[z]] = zoneDb[z];
    f["centroidHz"] = centroidHz;
    if (stereo)
    {
        f["correlation"] = correlation;
        f["widthDb"] = widthDb;
        if (lowFound)
            f["lowCorrelation"] = lowCorrelation;
    }
    return f;
}

std::vector<std::string> Balance::remarks() const
{
    std::vector<std::string> out;
    if (silent)
        return out;
    if (stereo && lowFound && lowCorrelation < 0.5)
        out.push_back("Below 120 Hz the two sides differ (correlation " + rounded("correlation", lowCorrelation) + "): the bass will thin on a mono system.");
    if (loudness.integratedLufs > -100.0 && plrDb < 6.0)
        out.push_back("The true peak is only " + rounded("plrDb", plrDb) + " dB above the loudness: the transients are squashed, unless the sound is a steady tone.");
    return out;
}

std::string figuresToJson(const Figures& figures)
{
    std::string json = "{";
    const auto add = [&](const std::string& name, double v)
    {
        json += (json.size() > 1 ? ",\"" : "\"") + name + "\":" + rounded(name, v);
    };
    for (const auto& [name, meaning] : balanceFigureNames())
        if (const auto at = figures.find(name); at != figures.end())
            add(name, at->second);
    for (const auto& [name, v] : figures)
        if (std::none_of(balanceFigureNames().begin(), balanceFigureNames().end(), [&](const auto& n) { return n.first == name; }))
            add(name, v);
    return json + "}";
}

std::string Balance::toJson() const { return figuresToJson(figures()); }

Figures figureChanges(const Figures& a, const Figures& b)
{
    Figures out;
    for (const auto& [name, v] : b)
        if (const auto at = a.find(name); at != a.end())
            out[name] = v - at->second;
    return out;
}

} // namespace valis
