// src/ops/EffectTest.cpp

#include "valis/EffectTest.h"

#include "dsp/Random.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace valis {

namespace {

constexpr double kRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr double kTone = 997.0;
constexpr std::size_t kClick = 240;                 // 5 ms
constexpr std::size_t kLead = 9600;                 // 200 ms for the effect to settle before the click
constexpr double kQuiet = 1.0e-12;

using Signal = std::vector<float>;

double decibels(double power) { return 10.0 * std::log10(std::max(power, kQuiet)); }
std::size_t samples(double seconds) { return static_cast<std::size_t>(seconds * kRate); }

std::string number(double v, int places = 1)
{
    const double scale = std::pow(10.0, places);
    char text[40];
    std::snprintf(text, sizeof text, "%.10g", std::round(v * scale) / scale + 0.0);
    return text;
}

Signal noise(std::size_t length, float level, std::uint32_t seed)
{
    dsp::Random random(seed);
    Signal x(length);
    for (auto& v : x) v = level * random.bipolar();
    return x;
}

Signal tone(std::size_t length, double db)
{
    const double a = std::pow(10.0, db / 20.0);
    Signal x(length);
    for (std::size_t n = 0; n < length; ++n)
        x[n] = static_cast<float>(a * std::sin(2.0 * kPi * kTone * static_cast<double>(n) / kRate));
    return x;
}

Signal mid(const StereoAudio& a)
{
    Signal m(a.left.size());
    for (std::size_t n = 0; n < m.size(); ++n) m[n] = 0.5f * (a.left[n] + a.right[n]);
    return m;
}

double power(const Signal& x, std::size_t from, std::size_t to)
{
    double sum = 0.0;
    for (std::size_t n = from; n < to; ++n) sum += static_cast<double>(x[n]) * x[n];
    return to > from ? sum / static_cast<double>(to - from) : 0.0;
}

/// The sum of the last eight samples: what lies above about 3 kHz counts for little.
Signal soften(const Signal& x)
{
    Signal y(x.size(), 0.0f);
    double sum = 0.0;
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        sum += x[n];
        if (n >= 8) sum -= x[n - 8];
        y[n] = static_cast<float>(sum);
    }
    return y;
}

/// The mean power spectrum of 2^order Hann frames, half overlapped.
std::vector<double> spectrum(const Signal& x, std::size_t from, std::size_t to, int order)
{
    juce::dsp::FFT fft(order);
    const std::size_t size = std::size_t{1} << order;
    std::vector<double> sum(size / 2 + 1, 0.0);
    std::vector<float> frame(2 * size);
    int frames = 0;
    for (std::size_t at = from; at + size <= to; at += size / 2, ++frames)
    {
        std::fill(frame.begin(), frame.end(), 0.0f);
        for (std::size_t n = 0; n < size; ++n)
            frame[n] = x[at + n] * static_cast<float>(0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(n) / static_cast<double>(size)));
        fft.performFrequencyOnlyForwardTransform(frame.data(), true);
        for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += static_cast<double>(frame[k]) * frame[k];
    }
    for (auto& v : sum) v /= std::max(1, frames);
    return sum;
}

double percentile(std::vector<double> x, double p)
{
    std::sort(x.begin(), x.end());
    return x[static_cast<std::size_t>(p * static_cast<double>(x.size() - 1))];
}

/// The rate of the sinusoid that explains most of `x`, or 0 when none explains 40% of it.
double rateOf(std::vector<double> x, double perSecond)
{
    double mean = 0.0, total = 0.0;
    for (const double v : x) mean += v;
    mean /= static_cast<double>(x.size());
    for (auto& v : x) { v -= mean; total += v * v; }
    const double length = static_cast<double>(x.size()) / perSecond;
    double best = 0.0, share = 0.0;
    for (double hz = 1.0 / length; hz <= 0.4 * perSecond && hz <= 20.0; hz += 0.05 / length * 4.0)
    {
        double re = 0.0, im = 0.0;
        for (std::size_t n = 0; n < x.size(); ++n)
        {
            const double w = 2.0 * kPi * hz * static_cast<double>(n) / perSecond;
            re += x[n] * std::cos(w);
            im += x[n] * std::sin(w);
        }
        const double s = 2.0 * (re * re + im * im) / static_cast<double>(x.size()) / std::max(total, kQuiet);
        if (s > share) { share = s; best = hz; }
    }
    return share >= 0.4 ? best : 0.0;
}

void watch(EffectReport& report, const StereoAudio& out)
{
    for (const auto* side : {&out.left, &out.right})
        for (const float v : *side)
        {
            if (! std::isfinite(v)) { ++report.nonFinite; continue; }
            report.peakDb = std::max(report.peakDb, decibels(static_cast<double>(v) * v));
        }
}

/// The click: what comes straight through, the separate echoes, and the decay.
void clickTest(EffectReport& report, const EffectRun& run, double seconds, const Signal& quiet)
{
    Signal in(kLead + samples(seconds) + kClick, 0.0f);
    const Signal click = noise(kClick, 0.5f, 7);
    std::copy(click.begin(), click.end(), in.begin() + static_cast<std::ptrdiff_t>(kLead));
    const auto out = run(in);
    watch(report, out);
    if (report.nonFinite > 0) return;
    const Signal both = mid(out);

    double energy = 0.0;
    for (const float v : click) energy += static_cast<double>(v) * v;

    // What comes straight through may be late: half a sample from an anti-aliased clipper, or a limiter that looks ahead.
    // The top of the band parts company at once, so the match is made on softened copies, within a millisecond.
    const Signal before = soften(in), after = soften(both);
    double softEnergy = 0.0, across = 0.0;
    for (std::size_t n = kLead; n < kLead + kClick + 8; ++n) softEnergy += static_cast<double>(before[n]) * before[n];
    std::size_t late = 0;
    for (std::size_t lag = 0; lag <= 48; ++lag)
    {
        double sum = 0.0;
        for (std::size_t n = kLead; n < kLead + kClick + 8; ++n) sum += static_cast<double>(before[n]) * after[n + lag];
        if (std::abs(sum) > 1.0001 * std::abs(across)) { across = sum; late = lag; }
    }
    const double gain = across / softEnergy;
    double left = 0.0, softLeft = 0.0;
    for (std::size_t n = 0; n < kClick; ++n)
        left += std::pow(both[kLead + late + n] - gain * click[n], 2.0);
    for (std::size_t n = kLead; n < kLead + kClick + 8; ++n)
        softLeft += std::pow(after[n + late] - gain * before[n], 2.0);
    report.dry = std::abs(gain) > 0.003 && gain * gain * softEnergy > 0.25 * (gain * gain * softEnergy + softLeft);
    report.dryDb = decibels(gain * gain);
    report.dryResidualDb = decibels(left / energy);
    report.dryLate = report.dry ? static_cast<int>(late) : 0;

    // The energy of every 5 ms, as a share of the click's.
    std::vector<double> sums(out.left.size() + 1, 0.0);
    for (std::size_t n = 0; n < out.left.size(); ++n)
        sums[n + 1] = sums[n] + 0.5 * (static_cast<double>(out.left[n]) * out.left[n] + static_cast<double>(out.right[n]) * out.right[n]);
    const std::size_t last = out.left.size() - kClick;
    const auto at = [&](std::size_t n) { return (sums[n + kClick] - sums[n]) / energy; };

    const double hiss = power(quiet, quiet.size() / 2, quiet.size()) * static_cast<double>(kClick) / energy;
    double loudest = 0.0;
    for (std::size_t n = kLead; n <= last; ++n) loudest = std::max(loudest, at(n));
    const double floor = std::max(loudest * 1.0e-5, 1.0e-9);

    const auto clickSpectrum = spectrum(in, kLead - 256, kLead + 768, 10);
    const auto hissSpectrum = spectrum(quiet, quiet.size() / 2, quiet.size(), 10);
    constexpr std::size_t near = 360, from = 576, to = 960;      // 7.5, 12 and 20 ms
    for (std::size_t n = kLead + near; n + to <= last; ++n)
    {
        const double here = at(n);
        if (here < floor) continue;
        bool top = true;
        for (std::size_t k = 1; k <= near && top; ++k) top = here >= at(n - k) && here > at(n + k);
        if (! top) continue;
        double before = 0.0, after = 0.0;
        for (std::size_t k = from; k <= to; k += 48) { before += at(n - std::min(n, k)); after += at(n + k); }
        if (std::max(before, after) / 9.0 > here / 6.3) continue;            // 8 dB clear on both sides, or it is a wash
        if (report.echoes.size() == 16) break;
        // The spectrum of 21 ms round it, less the effect's own noise.
        const std::size_t start = n >= 256 ? n - 256 : 0;
        const auto s = spectrum(both, start, start + 1024, 10);
        double sum = 0.0, weighted = 0.0, body = 0.0, clickBody = 0.0;
        for (std::size_t k = 1; k < s.size(); ++k)
        {
            if (k >= 4 && k <= 42) { body += std::max(0.0, s[k] - hissSpectrum[k]); clickBody += clickSpectrum[k]; }
            const double p = std::max(0.0, s[k] - 2.0 * hissSpectrum[k]);
            sum += p;
            weighted += p * static_cast<double>(k) * kRate / 1024.0;
        }
        report.echoes.push_back({static_cast<double>(n - kLead) * 1000.0 / kRate, decibels(here), decibels(body / clickBody), sum > 0.0 ? weighted / sum : 0.0});
    }
    if (report.echoes.size() >= 2)
    {
        std::vector<double> gaps;
        for (std::size_t i = 1; i < report.echoes.size(); ++i) gaps.push_back(report.echoes[i].ms - report.echoes[i - 1].ms);
        report.spacingMs = percentile(gaps, 0.5);
        report.dropDb = (report.echoes.front().levelDb - report.echoes.back().levelDb) / static_cast<double>(gaps.size());
    }

    // The decay, from the energy still to come (Schroeder), with the hiss taken away.
    const std::size_t begin = kLead + 2 * kClick, end = out.left.size();
    const auto toCome = [&](std::size_t n)
    { return std::max(0.0, (sums[end] - sums[n]) / energy - hiss * static_cast<double>(end - n) / static_cast<double>(kClick)); };
    const double all = toCome(begin);
    report.tailDb = decibels(all);
    report.tail = all > std::max(1.0e-6, 2.0 * hiss);
    if (report.tail)
    {
        std::size_t five = 0, thirty = 0;
        // Past two thirds of the time what is still to come is short because the listening stops, not because the sound does.
        for (std::size_t n = begin; n < begin + 2 * (end - begin) / 3; n += 48)
        {
            const double db = decibels(toCome(n) / all);
            if (five == 0 && db <= -5.0) five = n;
            if (thirty == 0 && db <= -25.0) { thirty = n; break; }
        }
        if (thirty > five && five > 0) report.decaySeconds = 3.0 * static_cast<double>(thirty - five) / kRate;
    }
}

/// Steady noise: the response, the width, and a delayed copy followed through time.
void noiseTest(EffectReport& report, const EffectRun& run)
{
    // Quiet, about -39 dBFS, so that a compressor or a drive stage shows its response and not what it does to a loud sound.
    const Signal in = noise(samples(8.0), 0.02f, 11);
    const auto out = run(in);
    watch(report, out);
    if (report.nonFinite > 0) return;

    const std::size_t from = samples(2.0), end = in.size();
    const auto dry = spectrum(in, from, end, 13);
    const auto left = spectrum(out.left, from, end, 13), right = spectrum(out.right, from, end, 13);
    for (int third = -14; third <= 12; ++third)
    {
        const double hz = 1000.0 * std::pow(2.0, third / 3.0);
        const double lo = hz * std::pow(2.0, -1.0 / 6.0), hi = hz * std::pow(2.0, 1.0 / 6.0), bin = kRate / 8192.0;
        double before = 0.0, after = 0.0;
        for (std::size_t k = 1; k < dry.size(); ++k)
            if (const double f = static_cast<double>(k) * bin; f >= lo && f < hi)
                before += dry[k], after += 0.5 * (left[k] + right[k]);
        if (before > 0.0) report.response.push_back({hz, decibels(after / before)});
    }

    Signal both = mid(out), side(out.left.size());
    for (std::size_t n = 0; n < side.size(); ++n) side[n] = 0.5f * (out.left[n] - out.right[n]);
    const double middle = power(both, from, end);
    report.widthDb = decibels(power(side, from, end) / std::max(middle, kQuiet));
    report.stereo = report.widthDb > -60.0;
    if (middle < 1.0e-11) return;

    // Take the dry sound away, then soften both a little: a moving delay smears the top of the band first.
    double across = 0.0, energy = 0.0;
    for (std::size_t n = from; n < end; ++n) { across += static_cast<double>(both[n]) * in[n]; energy += static_cast<double>(in[n]) * in[n]; }
    const auto gain = static_cast<float>(across / energy);
    for (std::size_t n = 0; n < both.size(); ++n) both[n] -= gain * in[n];
    const Signal a = soften(in), b = soften(both);

    constexpr std::size_t window = 1024, hop = 480;
    const auto alike = [&](std::size_t at, std::size_t lag, std::size_t length)
    {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (std::size_t n = at; n < at + length; n += 2)      // both are soft by now, so every other sample says it all
        {
            const double p = a[n - lag], q = b[n];
            ab += p * q; aa += p * p; bb += q * q;
        }
        return std::abs(ab) / std::sqrt(std::max(aa * bb, kQuiet));
    };

    constexpr std::size_t least = 96;       // 2 ms: nearer, the ringing of a crossover or a cabinet looks like a delay
    std::vector<double> match(samples(2.0), 0.0);
    double best = 0.0;
    // Where to look: anything up to 60 ms, which the click may not part from the dry sound, and round each echo it found.
    const auto worth = [&](std::size_t l)
    {
        return l < samples(0.06) || std::any_of(report.echoes.begin(), report.echoes.end(), [&](const EffectEcho& e)
        { return std::abs(static_cast<double>(l) - e.ms * kRate / 1000.0) < 480.0; });
    };
    for (std::size_t lag = least; lag < match.size(); lag += 2)
        if (worth(lag)) best = std::max(best, match[lag] = alike(from, lag, 2400));
    std::size_t lag = 0;
    for (std::size_t n = least + 2; n + 2 < match.size() && lag == 0; n += 2)
        if (match[n] > 0.6 * best && match[n] >= match[n - 2] && match[n] >= match[n + 2]) lag = n;
    if (best < 0.2 || lag == 0) return;

    std::vector<double> track;
    double now = static_cast<double>(lag), sure = 0.0;
    for (std::size_t at = from; at + window < end; at += hop)
    {
        const auto centre = static_cast<std::size_t>(std::lround(now));
        const std::size_t lo = centre > least + 24 ? centre - 24 : least, hi = std::min(centre + 24, from - 1);
        std::vector<double> m;
        for (std::size_t l = lo; l <= hi; ++l) m.push_back(alike(at, l, window));
        const auto top = static_cast<std::size_t>(std::max_element(m.begin(), m.end()) - m.begin());
        double fine = 0.0;
        if (top > 0 && top + 1 < m.size())
            if (const double bend = m[top - 1] - 2.0 * m[top] + m[top + 1]; bend < 0.0) fine = 0.5 * (m[top - 1] - m[top + 1]) / bend;
        now = static_cast<double>(lo + top) + fine;
        sure += m[top];
        track.push_back(now);
    }
    if (sure / static_cast<double>(track.size()) < 0.2) return;
    // A delay glides, or a fast one keeps to its rate. A match that jumps about at no rate is a wash: a reverb, a bank of filters.
    std::size_t jumps = 0;
    for (std::size_t i = 2; i < track.size(); ++i)
        if (std::abs(track[i] - 2.0 * track[i - 1] + track[i - 2]) > 8.0) ++jumps;      // a deep vibrato bends by 5
    const double rate = rateOf(track, kRate / hop);
    if (10 * jumps > track.size() && rate < 1.0) return;             // a slow one has no cause to jump

    std::vector<double> cents;
    for (std::size_t i = 2; i + 2 < track.size(); ++i)
        cents.push_back(-1200.0 * std::log2(std::max(0.01, 1.0 + (track[i + 2] - track[i - 2]) / (4.0 * hop))));
    report.delayFound = true;
    report.delayMs = percentile(track, 0.5) * 1000.0 / kRate;
    report.wobbleMs = 0.5 * (percentile(track, 0.98) - percentile(track, 0.02)) * 1000.0 / kRate;
    report.wobbleCents = 0.5 * (percentile(cents, 0.98) - percentile(cents, 0.02));
    report.wobbleHz = rate;
    // The limit of the method: hiss alone moves the match by a cent or two, at no rate.
    if (report.wobbleCents < (report.wobbleHz > 0.0 ? 1.0 : 3.0)) report.wobbleCents = report.wobbleMs = report.wobbleHz = 0.0;
}

/// Tones: gain and harmonics at five levels, a level that moves by itself, and how fast the gain follows a jump.
void toneTest(EffectReport& report, const EffectRun& run)
{
    constexpr int kOrder = 14;
    const std::size_t size = std::size_t{1} << kOrder, from = samples(1.2);
    double lowest = 1.0e9, highest = -1.0e9;
    for (const double db : {-40.0, -30.0, -20.0, -10.0, -3.0})
    {
        const bool watched = std::abs(db + 20.0) < 1.0;     // the one that is long enough to see its level move
        const Signal in = tone(watched ? samples(4.0) : from + size + 1, db);
        const auto out = run(in);
        watch(report, out);
        if (report.nonFinite > 0) return;
        const auto l = spectrum(out.left, from, from + size, kOrder), r = spectrum(out.right, from, from + size, kOrder);
        const auto reference = spectrum(in, from, from + size, kOrder);
        const auto partial = [&](const std::vector<double>& s, int k)
        {
            const double hz = kTone * k, reach = std::max(12.0, 0.02 * hz), bin = kRate / static_cast<double>(size);
            double sum = 0.0;
            for (auto i = static_cast<std::size_t>((hz - reach) / bin); i <= static_cast<std::size_t>((hz + reach) / bin) && i < s.size(); ++i) sum += s[i];
            return sum;
        };
        const double first = partial(l, 1) + partial(r, 1);
        EffectLevel row{db, decibels(0.5 * first / partial(reference, 1)), 0.0, 0};
        double above = 0.0, most = 0.0;
        for (int k = 2; k <= 10; ++k)
        {
            const double p = partial(l, k) + partial(r, k);
            above += p;
            if (p > most) { most = p; row.strongestHarmonic = k; }
        }
        row.distortionPercent = first > kQuiet ? 100.0 * std::sqrt(above / first) : 0.0;
        if (row.distortionPercent < 0.05) row.strongestHarmonic = 0;
        report.levels.push_back(row);
        lowest = std::min(lowest, row.gainDb);
        highest = std::max(highest, row.gainDb);

        if (watched)
        {
            std::vector<double> level;
            for (std::size_t n = from; n + 480 <= in.size(); n += 480)
                level.push_back(decibels(0.5 * (power(out.left, n, n + 480) + power(out.right, n, n + 480))));
            const double range = percentile(level, 0.97) - percentile(level, 0.03);
            if (range > 0.5 && percentile(level, 0.97) > -80.0)
                report.tremoloDb = range, report.tremoloHz = rateOf(level, 100.0);
        }
    }
    if (highest - lowest < 1.0) return;

    const std::size_t up = samples(1.0), down = samples(2.0), end = samples(3.5);
    Signal in = tone(end, -6.0);
    for (std::size_t n = 0; n < end; ++n)
        if (n < up || n >= down) in[n] *= 0.0630957f;
    const auto out = run(in);
    watch(report, out);
    if (report.nonFinite > 0) return;
    // From when the change comes out: a sound a few samples late leaves the end of the old level in the first window.
    // The 8 samples more are for the ringing of a resampler's filters.
    const std::size_t late = static_cast<std::size_t>(report.dryLate) + 8;
    const auto settle = [&](std::size_t start, std::size_t stop)
    {
        constexpr std::size_t step = 48;            // 1 ms, a cycle
        const auto level = [&](std::size_t a, std::size_t b) { return decibels(0.5 * (power(out.left, a, b) + power(out.right, a, b))); };
        const double rest = level(stop - samples(0.2), stop), jump = std::abs(level(start, start + step) - rest);
        if (jump < 0.5) return 0.0;
        for (std::size_t n = start; n + step <= stop; n += step)
            if (std::abs(level(n, n + step) - rest) <= jump / 2.718281828) return (static_cast<double>(n - start) + 0.5 * step) * 1000.0 / kRate;
        return 0.0;
    };
    report.attackMs = settle(up + late, down);
    report.releaseMs = settle(down + late, end);
}

std::string quoted(const std::string& text) { return "\"" + text + "\""; }

} // namespace

EffectReport testEffect(const EffectRun& run, double seconds)
{
    seconds = std::clamp(seconds, 1.0, 20.0);
    EffectReport report;

    const auto rest = run(Signal(samples(2.0), 0.0f));
    watch(report, rest);
    if (report.nonFinite > 0) return report;
    const Signal quiet = mid(rest);
    report.noiseDb = decibels(0.5 * (power(rest.left, rest.left.size() / 2, rest.left.size()) + power(rest.right, rest.right.size() / 2, rest.right.size())));

    const auto something = run(noise(samples(2.0), 0.25f, 3));
    report.ignoresInput = something.left == rest.left && something.right == rest.right;
    report.silent = report.ignoresInput && report.noiseDb < -100.0;
    if (report.ignoresInput) return report;

    clickTest(report, run, seconds, quiet);
    if (report.nonFinite == 0) noiseTest(report, run);
    if (report.nonFinite == 0) toneTest(report, run);
    return report;
}

std::map<std::string, double> EffectReport::figures() const
{
    std::map<std::string, double> f;
    f["noiseDb"] = noiseDb;
    f["peakDb"] = peakDb;
    if (dry) f["dryDb"] = dryDb;
    f["echoes"] = static_cast<double>(echoes.size());
    if (! echoes.empty())
    {
        f["firstEchoMs"] = echoes.front().ms;
        f["firstEchoDb"] = echoes.front().levelDb;
        f["firstEchoBodyDb"] = echoes.front().bodyDb;
        f["firstEchoCentroidHz"] = echoes.front().centroidHz;
    }
    if (echoes.size() > 1) { f["spacingMs"] = spacingMs; f["dropDb"] = dropDb; f["lastEchoCentroidHz"] = echoes.back().centroidHz; }
    if (tail) f["tailDb"] = tailDb;
    if (decaySeconds > 0.0) f["decaySeconds"] = decaySeconds;
    const auto band = [&](double lo, double hi) { double sum = 0.0; int n = 0; for (const auto& b : response) if (b.hz >= lo && b.hz < hi) { sum += b.db; ++n; } return n > 0 ? sum / n : 0.0; };
    if (! response.empty()) { f["below200HzDb"] = band(0.0, 200.0); f["200HzTo2kHzDb"] = band(200.0, 2000.0); f["above2kHzDb"] = band(2000.0, 1.0e6); }
    f["widthDb"] = std::max(-60.0, widthDb);
    if (delayFound) { f["wobbleCents"] = wobbleCents; if (wobbleHz > 0.0) f["wobbleHz"] = wobbleHz; }
    if (levels.size() == 5)
    {
        f["quietGainDb"] = levels.front().gainDb;
        f["loudGainDb"] = levels.back().gainDb;
        f["loudDistortionPercent"] = levels.back().distortionPercent;
    }
    f["tremoloDb"] = tremoloDb;
    if (tremoloHz > 0.0) f["tremoloHz"] = tremoloHz;
    if (attackMs > 0.0) f["attackMs"] = attackMs;
    if (releaseMs > 0.0) f["releaseMs"] = releaseMs;
    return f;
}

std::map<std::string, double> changedFigures(const EffectReport& from, const EffectReport& to)
{
    std::map<std::string, double> changed;
    const auto a = from.figures(), b = to.figures();
    for (const auto& [name, value] : b)
    {
        const auto old = a.find(name);
        const bool db = name.size() > 2 && name.compare(name.size() - 2, 2, "Db") == 0;
        // Half a decibel, or five per cent; small figures of the other kinds need to move by something one could notice.
        const double least = db ? 0.5 : name == "echoes" ? 0.5 : std::max(0.05 * std::abs(old == a.end() ? 0.0 : old->second), name == "loudDistortionPercent" ? 0.1 : name == "wobbleCents" ? 1.0 : 0.0);
        if (old == a.end() || std::abs(value - old->second) > least) changed[name] = value;
    }
    return changed;
}

std::vector<std::string> EffectReport::remarks() const
{
    if (nonFinite > 0) return {"the output held " + std::to_string(nonFinite) + " samples that are not numbers: something becomes unstable"};
    if (silent) return {"silent: nothing came out for any signal. Is val:Input wired, and does the chain reach val:Output?"};
    if (ignoresInput) return {"the input does not reach the output: what comes out is the same with noise and with silence going in"};
    std::vector<std::string> r;
    if (! dry) r.push_back("the dry sound does not come through; right for a send, wrong for an insert");
    else if (std::abs(dryDb) <= 0.1 && dryResidualDb < -50.0) r.push_back("the dry sound passes unchanged");
    else if (dryResidualDb < -50.0) r.push_back("the dry sound passes clean, " + number(dryDb) + " dB");
    else r.push_back("the sound that comes straight through is altered: " + number(dryDb) + " dB, with " + number(dryResidualDb) + " dB that is not the input");

    if (echoes.size() > 1 && dropDb <= 0.1) r.push_back("the echoes do not get quieter: the feedback is 1 or more");
    if (echoes.size() > 1 && echoes.back().centroidHz < 0.9 * echoes.front().centroidHz) r.push_back("the echoes get darker, from " + number(echoes.front().centroidHz, 0) + " to " + number(echoes.back().centroidHz, 0) + " Hz (centroid)");
    if (echoes.size() == 16) r.push_back("only the first 16 echoes are listed");
    if (tail && decaySeconds <= 0.0) r.push_back("the tail had not fallen 25 dB in two thirds of the time: give more seconds to time its decay");
    if (delayFound && wobbleCents > 0.0)
        r.push_back("the delay of " + number(delayMs) + " ms moves, so its pitch wavers by " + number(wobbleCents) + " cents either way"
                    + (wobbleHz > 0.0 ? " at " + number(wobbleHz, 2) + " Hz" : ", at no single rate"));
    if (levels.size() == 5 && std::abs(levels.back().gainDb - levels.front().gainDb) >= 1.0)
        r.push_back("the gain follows the level: " + number(levels.front().gainDb) + " dB at " + number(levels.front().inDb, 0) + " dBFS and " + number(levels.back().gainDb) + " dB at " + number(levels.back().inDb, 0));
    if (tremoloDb > 0.0 && ! (delayFound && wobbleCents > 0.0))
        r.push_back("a steady tone moves in level by " + number(tremoloDb) + " dB" + (tremoloHz > 0.0 ? " at " + number(tremoloHz, 2) + " Hz" : ""));
    if (noiseDb > -70.0) r.push_back("it makes noise of its own: " + number(noiseDb) + " dBFS with nothing going in");
    // The loudest signal goes in at -3 dBFS, so a dry sound with an echo or a little gain reaches zero without anything wrong.
    if (peakDb > 3.0) r.push_back("it peaks at " + number(peakDb) + " dBFS for a tone that went in at -3");
    return r;
}

std::string EffectReport::toJson() const
{
    std::string j = "{\"peakDb\":" + number(peakDb) + ",\"noiseDb\":" + number(noiseDb);
    if (! ignoresInput && nonFinite == 0)
    {
        j += ",\"dry\":" + (dry ? "{\"gainDb\":" + number(dryDb, 2) + ",\"residualDb\":" + number(dryResidualDb) + (dryLate > 0 ? ",\"lateSamples\":" + std::to_string(dryLate) : "") + "}" : std::string("null"));
        j += ",\"echoes\":[";
        for (std::size_t i = 0; i < echoes.size(); ++i)
            j += std::string(i ? "," : "") + "{\"ms\":" + number(echoes[i].ms) + ",\"db\":" + number(echoes[i].levelDb) + ",\"bodyDb\":" + number(echoes[i].bodyDb) + ",\"centroidHz\":" + number(echoes[i].centroidHz, 0) + "}";
        j += "]";
        if (echoes.size() > 1) j += ",\"spacingMs\":" + number(spacingMs) + ",\"dropDb\":" + number(dropDb);
        if (tail) j += ",\"tail\":{\"db\":" + number(tailDb) + ",\"decaySeconds\":" + (decaySeconds > 0.0 ? number(decaySeconds, 2) : "null") + "}";
        j += ",\"response\":{";
        for (std::size_t i = 0; i < response.size(); ++i)
            j += std::string(i ? "," : "") + quoted(number(response[i].hz, 0)) + ":" + number(response[i].db);
        j += "},\"widthDb\":" + (stereo ? number(widthDb) : std::string("null"));
        if (delayFound)
            j += ",\"movingDelay\":{\"ms\":" + number(delayMs, 2) + ",\"cents\":" + number(wobbleCents) + ",\"depthMs\":" + number(wobbleMs, 3) + ",\"hz\":" + (wobbleHz > 0.0 ? number(wobbleHz, 2) : "null") + "}";
        j += ",\"levels\":[";
        for (std::size_t i = 0; i < levels.size(); ++i)
            j += std::string(i ? "," : "") + "{\"inDb\":" + number(levels[i].inDb) + ",\"gainDb\":" + number(levels[i].gainDb) + ",\"distortionPercent\":" + number(levels[i].distortionPercent, 2)
               + ",\"strongestHarmonic\":" + (levels[i].strongestHarmonic > 0 ? std::to_string(levels[i].strongestHarmonic) : "null") + "}";
        j += "]";
        if (tremoloDb > 0.0) j += ",\"levelMoves\":{\"db\":" + number(tremoloDb) + ",\"hz\":" + (tremoloHz > 0.0 ? number(tremoloHz, 2) : "null") + "}";
        if (attackMs > 0.0 || releaseMs > 0.0) j += ",\"attackMs\":" + number(attackMs, 0) + ",\"releaseMs\":" + number(releaseMs, 0);
    }
    j += ",\"remarks\":[";
    const auto said = remarks();
    for (std::size_t i = 0; i < said.size(); ++i) j += (i ? "," : "") + quoted(said[i]);
    return j + "]}";
}

} // namespace valis
