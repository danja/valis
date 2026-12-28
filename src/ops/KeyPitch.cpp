// src/ops/KeyPitch.cpp

#include "valis/KeyPitch.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace valis {

namespace {

constexpr double kPi = 3.14159265358979323846;

double semitonesOff(const KeyHeard& k) { return 69.0 + 12.0 * std::log2(k.hz / 440.0) - k.note; }

/// The power at `hz`, summed over quarter seconds from the held part of the sound. Short windows, because a vibrato would
/// smear a long one.
double powerAt(const std::vector<float>& x, double hz, double sampleRate)
{
    const auto window = std::min(x.size(), static_cast<std::size_t>(sampleRate * 0.25));
    const double step = 2.0 * kPi * hz / sampleRate;
    double power = 0.0;
    for (std::size_t from = x.size() / 5; from + window <= x.size() * 4 / 5; from += window)
    {
        double re = 0.0, im = 0.0;
        for (std::size_t i = 0; i < window; ++i)
        {
            const double t = static_cast<double>(i);
            const double w = x[from + i] * (0.5 - 0.5 * std::cos(2.0 * kPi * t / static_cast<double>(window)));
            re += w * std::cos(step * t);
            im += w * std::sin(step * t);
        }
        power += re * re + im * im;
    }
    return power;
}

/// An estimator can take a strong harmonic for the note, or two periods for one. Where the pitch heard is a whole multiple of
/// the one expected, or a whole fraction, the harmonics that only the lower of the two has must be missing, or present.
bool reallyThere(const KeyHeard& k, double expectedHz, double sampleRate)
{
    constexpr double kMissing = 0.03;   // 15 dB down
    const double ratio = std::max(k.hz, expectedHz) / std::min(k.hz, expectedHz);
    const int whole = static_cast<int>(std::lround(ratio));
    if (whole < 2 || std::abs(ratio / whole - 1.0) > 0.03)
        return true;

    const bool above = k.hz > expectedHz;
    const double lower = above ? k.hz / whole : k.hz;
    double shared = 0.0, own = 0.0;
    for (int h = 1; h <= 3 * whole && lower * h < 0.45 * sampleRate; ++h)
        (h % whole == 0 ? shared : own) += powerAt(*k.audio, lower * h, sampleRate);
    return above == (own < kMissing * shared);
}

}  // namespace

std::vector<WrongNote> findWrongNotes(const std::vector<KeyHeard>& heard, double sampleRate)
{
    constexpr std::size_t kFewest = 5;          // fewer keys do not make a pattern
    constexpr double kLowest = 55.0, kHighest = 3500.0;   // what the estimator can hear, less a margin
    constexpr double kApart = 0.8;              // semitones

    std::map<int, std::vector<double>> intervals;
    std::size_t pitched = 0;
    for (const auto& k : heard)
        if (k.hz > 0.0)
        {
            ++pitched;
            const double off = semitonesOff(k);
            intervals[static_cast<int>(std::lround(off))].push_back(off);
        }
    // Three quarters both ways: most keys have a pitch, and most of those agree.
    if (pitched < kFewest || 4 * pitched < 3 * heard.size())
        return {};
    auto& common = std::max_element(intervals.begin(), intervals.end(), [](const auto& a, const auto& b) { return a.second.size() < b.second.size(); })->second;
    if (4 * common.size() < 3 * pitched)
        return {};
    std::sort(common.begin(), common.end());
    const double usual = common[common.size() / 2];

    std::vector<WrongNote> wrong;
    for (std::size_t i = 0; i < heard.size(); ++i)
    {
        const auto& k = heard[i];
        const double expectedNote = k.note + usual;
        const double expectedHz = 440.0 * std::exp2((expectedNote - 69.0) / 12.0);
        if (k.hz > 0.0 && std::abs(semitonesOff(k) - usual) > kApart && expectedHz > kLowest && expectedHz < kHighest
            && reallyThere(k, expectedHz, sampleRate))
            wrong.push_back({ i, static_cast<int>(std::lround(expectedNote)) });
    }
    return wrong;
}

}  // namespace valis
