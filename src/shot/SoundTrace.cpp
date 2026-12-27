// src/shot/SoundTrace.cpp

#include "valis/SoundTrace.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
#include <numeric>
#include <sstream>

namespace valis {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kHop = 0.004;              ///< seconds between frames
constexpr int    kFade = 3;                 ///< hops a partial takes to come in and to go out
constexpr int    kMostAtOnce = 40;          ///< peaks followed in one frame
constexpr double kFloorPercentile = 0.2;    ///< the background is what a bin holds in its quietest fifth

struct Peak { double hertz, level, phase; };

struct Frames
{
    int window = 0, size = 0, bins = 0;
    double binHz = 0.0, hopSamples = 0.0, powerScale = 0.0;     ///< |X|^2 times this is a bin's share of the mean square
    double amplitudeScale = 0.0;                                ///< |X| at a peak times this is the sine's level
    std::vector<std::vector<std::complex<float>>> spectra;      ///< one per frame, from the bin at 0 Hz
    std::vector<float> floorPower;                              ///< per bin, mean of |X|^2 in the background
};

Frames analyse(const std::vector<float>& x, double rate, int window)
{
    Frames f;
    f.window = window;
    f.size = window * 4;
    f.bins = f.size / 2;
    f.binHz = rate / f.size;
    f.hopSamples = kHop * rate;

    std::vector<float> hann(static_cast<std::size_t>(window));
    double sum = 0.0, squares = 0.0;
    for (int n = 0; n < window; ++n)
    {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (n + 0.5) / window);
        hann[static_cast<std::size_t>(n)] = static_cast<float>(w);
        sum += w;
        squares += w * w;
    }
    f.amplitudeScale = 2.0 / sum;
    f.powerScale = 2.0 / (f.size * squares);

    juce::dsp::FFT fft(static_cast<int>(std::lround(std::log2(f.size))));
    std::vector<float> data(static_cast<std::size_t>(f.size) * 2);
    const auto count = static_cast<std::size_t>(static_cast<double>(x.size()) / f.hopSamples) + 1;
    f.spectra.resize(count);
    for (std::size_t k = 0; k < count; ++k)
    {
        std::fill(data.begin(), data.end(), 0.0f);
        const auto from = static_cast<std::ptrdiff_t>(std::lround(static_cast<double>(k) * f.hopSamples)) - window / 2;
        for (int n = 0; n < window; ++n)
            if (const auto at = from + n; at >= 0 && at < static_cast<std::ptrdiff_t>(x.size()))
                data[static_cast<std::size_t>(n)] = x[static_cast<std::size_t>(at)] * hann[static_cast<std::size_t>(n)];
        fft.performRealOnlyForwardTransform(data.data(), true);
        f.spectra[k].resize(static_cast<std::size_t>(f.bins));
        for (int b = 0; b < f.bins; ++b)
            f.spectra[k][static_cast<std::size_t>(b)] = { data[static_cast<std::size_t>(2 * b)], data[static_cast<std::size_t>(2 * b + 1)] };
    }

    // The background of each bin, from a low percentile. The power of a noise has an exponential distribution, whose percentile p is
    // -ln(1 - p) of its mean.
    f.floorPower.resize(static_cast<std::size_t>(f.bins));
    const std::size_t step = std::max<std::size_t>(count / 2000, 1);
    std::vector<float> column;
    for (int b = 0; b < f.bins; ++b)
    {
        column.clear();
        for (std::size_t k = 0; k < count; k += step)
            column.push_back(std::norm(f.spectra[k][static_cast<std::size_t>(b)]));
        const auto at = column.begin() + static_cast<std::ptrdiff_t>(static_cast<double>(column.size() - 1) * kFloorPercentile);
        std::nth_element(column.begin(), at, column.end());
        f.floorPower[static_cast<std::size_t>(b)] = static_cast<float>(*at / -std::log(1.0 - kFloorPercentile));
    }
    // One bin's estimate is itself noisy, so it is the mean over a window's width.
    std::vector<float> smooth(f.floorPower.size());
    for (int b = 0; b < f.bins; ++b)
    {
        double total = 0.0;
        int n = 0;
        for (int q = std::max(b - 8, 0); q <= std::min(b + 8, f.bins - 1); ++q, ++n)
            total += f.floorPower[static_cast<std::size_t>(q)];
        smooth[static_cast<std::size_t>(b)] = static_cast<float>(total / n);
    }
    f.floorPower = std::move(smooth);
    return f;
}

struct Span { std::size_t from, to; double aboveDb, energy; };

/// Stretches of frames whose power, over the background's, stands out.
std::vector<Span> findSpans(const Frames& f, const TraceOptions& o)
{
    const int low = std::max(1, static_cast<int>(o.lowHz / f.binHz));
    const int high = std::min(f.bins - 2, static_cast<int>(o.highHz / f.binHz));
    if (high <= low)
        return {};
    // A bin at a time against its own background, so that a call in one narrow band is not hidden by a rumble in another.
    std::vector<double> above(f.spectra.size(), 0.0), power(f.spectra.size(), 0.0);
    for (std::size_t k = 0; k < f.spectra.size(); ++k)
        for (int b = low; b <= high; ++b)
        {
            const double here = std::norm(f.spectra[k][static_cast<std::size_t>(b)]);
            const double background = f.floorPower[static_cast<std::size_t>(b)] + 1.0e-14;
            above[k] = std::max(above[k], here / background);
            power[k] += here * f.powerScale;
        }

    const auto first = static_cast<std::size_t>(std::max(o.startSeconds, 0.0) / kHop);
    const auto last = o.endSeconds > 0.0 ? std::min(f.spectra.size(), static_cast<std::size_t>(o.endSeconds / kHop)) : f.spectra.size();
    // The largest of hundreds of bins of pure noise stands some 8 to 10 dB over its mean, which is added to what was asked for.
    const double open = std::pow(10.0, (o.thresholdDb + 9.0) / 10.0), close = open / 4.0;
    const auto gap = static_cast<std::size_t>(o.gapSeconds / kHop);
    const auto longest = static_cast<std::size_t>(o.maxSeconds / kHop);

    std::vector<Span> spans;
    for (std::size_t k = first; k < last;)
    {
        if (above[k] < open) { ++k; continue; }
        std::size_t from = k, to = k;
        while (from > first && above[from - 1] >= close && k - from < 25) --from;
        for (std::size_t j = k; j < last && j - to <= gap && j - from < longest; ++j)
            if (above[j] >= close) to = j;
        Span s { from, to + 1, 0.0, 0.0 };
        for (std::size_t j = s.from; j < s.to; ++j)
        {
            s.aboveDb = std::max(s.aboveDb, 10.0 * std::log10(above[j]));
            s.energy += power[j];
        }
        if (static_cast<double>(s.to - s.from) * kHop >= o.minSeconds)
            spans.push_back(s);
        k = std::max(to, k) + 1;
    }
    std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.energy > b.energy; });
    if (static_cast<int>(spans.size()) > o.maxCalls)
        spans.resize(static_cast<std::size_t>(std::max(o.maxCalls, 0)));
    std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.from < b.from; });
    return spans;
}

std::vector<Peak> peaksOf(const Frames& f, std::size_t frame, const TraceOptions& o)
{
    const auto& x = f.spectra[frame];
    const int low = std::max(2, static_cast<int>(o.lowHz / f.binHz));
    const int high = std::min(f.bins - 3, static_cast<int>(o.highHz / f.binHz));
    double loudest = 0.0;
    for (int b = low; b <= high; ++b)
        loudest = std::max<double>(loudest, std::norm(x[static_cast<std::size_t>(b)]));

    std::vector<Peak> peaks;
    for (int b = low; b <= high; ++b)
    {
        const auto at = static_cast<std::size_t>(b);
        const double m = std::norm(x[at]), l = std::norm(x[at - 1]), r = std::norm(x[at + 1]);
        if (m < l || m <= r || m < 8.0 * f.floorPower[at] || m < loudest * 1.0e-5)
            continue;
        const double a = std::log(l + 1.0e-20), c = std::log(r + 1.0e-20), p = std::log(m + 1.0e-20), d = a - 2.0 * p + c;
        const double offset = d < -1.0e-9 ? std::clamp(0.5 * (a - c) / d, -0.5, 0.5) : 0.0;
        const double hertz = (b + offset) * f.binHz;
        const double level = std::exp(0.5 * (p - 0.25 * (a - c) * offset)) * f.amplitudeScale;
        // The transform's phase is that of a cosine at the window's first sample; the frame stands for its middle.
        // The window is centred half a sample before its middle, and was laid on a whole sample.
        const double exact = static_cast<double>(frame) * f.hopSamples, off = 0.5 + exact - std::round(exact);
        const double phase = std::arg(x[at]) + kPi * (f.window - 1) * b / f.size + 2.0 * kPi * (b + offset) / f.size * off + kPi / 2.0;
        peaks.push_back({ hertz, level, phase });
    }
    std::sort(peaks.begin(), peaks.end(), [](const Peak& p, const Peak& q) { return p.level > q.level; });
    if (peaks.size() > kMostAtOnce)
        peaks.resize(kMostAtOnce);
    return peaks;
}

struct Track
{
    std::size_t firstFrame = 0, lastFrame = 0;
    double slope = 0.0, energy = 0.0;
    std::vector<TracePoint> points;
    std::vector<double> phases;             ///< as measured, one a point
};

/// Drops the points that a straight line between their neighbours already says: within 0.4% of frequency, half a decibel, and half a radian of
/// the phase measured, summed from the start. The last matters where partials beat: a trill or a growl is their phases as much as their levels.
std::vector<TracePoint> thin(const std::vector<TracePoint>& in, const std::vector<double>& phase)
{
    std::vector<TracePoint> out { in.front() };
    std::size_t from = 0;
    double error = 0.0;                                     // of the phase, at `from`, in radians
    while (from + 1 < in.size())
    {
        const auto& a = out.back();
        const auto errorAt = [&](std::size_t to)
        { return error + kPi * (a.hertz + in[to].hertz) * (in[to].seconds - a.seconds) - (phase[to] - phase[from]); };
        std::size_t to = from + 1;
        for (std::size_t trial = to + 1; trial < in.size() && trial - from <= 16; ++trial)
        {
            bool straight = std::abs(errorAt(trial)) <= 0.5;
            for (std::size_t k = from + 1; k < trial && straight; ++k)
            {
                const float w = (in[k].seconds - a.seconds) / (in[trial].seconds - a.seconds);
                const float hertz = a.hertz + w * (in[trial].hertz - a.hertz);
                const float level = a.level + w * (in[trial].level - a.level);
                straight = std::abs(hertz - in[k].hertz) <= 0.004f * in[k].hertz && std::abs(level - in[k].level) <= 0.06f * in[k].level + 1.0e-6f;
            }
            if (! straight) break;
            to = trial;
        }
        error = errorAt(to);
        auto point = in[to];
        // What is left of the error is worked off by bending the frequency, half of it a step.
        const double bend = std::clamp(-0.5 * error / (kPi * (in[to].seconds - a.seconds)), -0.01 * point.hertz, 0.01 * point.hertz);
        point.hertz += static_cast<float>(bend);
        error += kPi * bend * (in[to].seconds - a.seconds);
        out.push_back(point);
        from = to;
    }
    return out;
}

/// The phase at each point, followed from one measurement to the next, and the frequencies that it implies in place of the peaks' own.
std::vector<double> followPhase(std::vector<TracePoint>& points, const std::vector<double>& measured)
{
    std::vector<double> phase { measured.front() }, mean;
    for (std::size_t k = 1; k < points.size(); ++k)
    {
        const double seconds = points[k].seconds - points[k - 1].seconds;
        const double expected = phase.back() + kPi * (points[k].hertz + points[k - 1].hertz) * seconds;
        phase.push_back(expected + std::remainder(measured[k] - expected, 2.0 * kPi));
        mean.push_back((phase[k] - phase[k - 1]) / (2.0 * kPi * seconds));
    }
    for (std::size_t k = 0; k < points.size() && ! mean.empty(); ++k)
    {
        const double implied = k == 0 ? mean.front() : k == mean.size() ? mean.back() : 0.5 * (mean[k - 1] + mean[k]);
        if (std::abs(implied - points[k].hertz) < 60.0)         // further off, the phases are not one wave's
            points[k].hertz = static_cast<float>(implied);
    }
    return phase;
}

TracedCall traceSpan(const Frames& f, const Span& span, const TraceOptions& o)
{
    TracedCall traced;
    auto& call = traced.call;
    const std::size_t frames = span.to - span.from;
    call.seconds = static_cast<float>(static_cast<double>(frames + 2 * kFade) * kHop);

    std::vector<Track> done, live;
    double tonePower = 0.0, noisePower = 0.0;
    double strongestLevel = 0.0;
    for (std::size_t k = 0; k < frames; ++k)
    {
        const auto peaks = peaksOf(f, span.from + k, o);
        const float now = static_cast<float>(static_cast<double>(k + kFade) * kHop);
        std::vector<char> taken(live.size(), 0);
        std::vector<Track> born;
        for (const auto& p : peaks)
        {
            std::size_t best = live.size();
            double nearest = 1.0e9;
            for (std::size_t t = 0; t < live.size(); ++t)
            {
                if (taken[t]) continue;
                const double missed = static_cast<double>(k - live[t].lastFrame);
                const double expected = live[t].points.back().hertz + live[t].slope * missed;
                const double off = std::abs(p.hertz - expected);
                if (off < std::max(70.0, 0.05 * p.hertz) && off < nearest) { nearest = off; best = t; }
            }
            const TracePoint point { now, static_cast<float>(p.hertz), static_cast<float>(p.level) };
            if (best < live.size())
            {
                auto& t = live[best];
                taken[best] = 1;
                const double missed = static_cast<double>(k - t.lastFrame);
                t.slope = 0.5 * t.slope + 0.5 * (p.hertz - t.points.back().hertz) / missed;
                t.points.push_back(point);
                t.phases.push_back(p.phase);
                t.lastFrame = k;
                t.energy += p.level * p.level;
            }
            else
            {
                Track t;
                t.firstFrame = t.lastFrame = k;
                t.phases.push_back(p.phase);
                t.energy = p.level * p.level;
                t.points.push_back(point);
                born.push_back(std::move(t));
            }
        }
        std::vector<Track> still;
        for (auto& t : live)
            (k - t.lastFrame > 2 ? done : still).push_back(std::move(t));
        live = std::move(still);
        for (auto& t : born) live.push_back(std::move(t));

        // The noise is the power that no peak covers, less the background's.
        TraceNoise noise;
        noise.seconds = now;
        const double reach = 3.5 * f.size / f.window;      // a peak's main lobe is two bins of the window each side, and a moving one's wider
        std::vector<char> covered(static_cast<std::size_t>(f.bins), 0);
        for (const auto& p : peaks)
        {
            const double centre = p.hertz / f.binHz;
            for (int b = std::max(0, static_cast<int>(centre - reach)); b <= std::min(f.bins - 1, static_cast<int>(centre + reach)); ++b)
                covered[static_cast<std::size_t>(b)] = 1;
            tonePower += p.level * p.level * 0.5;
        }
        for (int band = 0; band < kTraceBands; ++band)
        {
            const int from = std::max(static_cast<int>(std::max(traceBandEdge(band), o.lowHz) / f.binHz), 1);
            const int to = std::min(static_cast<int>(std::min(traceBandEdge(band + 1), o.highHz) / f.binHz), f.bins);
            double sum = 0.0;
            int open = 0;
            for (int b = from; b < to; ++b)
                if (! covered[static_cast<std::size_t>(b)])
                {
                    sum += std::norm(f.spectra[span.from + k][static_cast<std::size_t>(b)]) - 1.5 * f.floorPower[static_cast<std::size_t>(b)];
                    ++open;
                }
            if (open > 0 && sum > 0.0)
            {
                const double power = sum * f.powerScale * (to - from) / open;
                noise.level[static_cast<std::size_t>(band)] = static_cast<float>(std::sqrt(power));
                noisePower += power;
            }
        }
        if (k % 2 == 0)
            call.noise.push_back(noise);
    }
    for (auto& t : live) done.push_back(std::move(t));

    for (const auto& t : done)
        for (const auto& p : t.points)
            strongestLevel = std::max<double>(strongestLevel, p.level);
    std::sort(done.begin(), done.end(), [](const Track& a, const Track& b) { return a.energy > b.energy; });
    for (const auto& t : done)
    {
        // Under four frames a track is a flicker of the noise, unless it is one of the loudest things there.
        const auto loudest = std::max_element(t.points.begin(), t.points.end(), [](auto& a, auto& b) { return a.level < b.level; })->level;
        if ((t.points.size() < 4 && loudest < 0.3 * strongestLevel) || loudest < 0.003 * strongestLevel)
            continue;
        if (static_cast<int>(call.partials.size()) >= kTracePartialsPerCall)
            break;
        TracePartial partial;
        auto points = t.points;
        auto phases = followPhase(points, t.phases);
        const auto hop = static_cast<float>(kHop);
        // It comes in and goes out along a curve of kFade hops, since a level that turns a corner clicks.
        const auto head = points.front(), tail = points.back();
        std::vector<TracePoint> whole;
        int before = 0;
        for (int step = kFade; step >= 1; --step)
            if (const float at = head.seconds - static_cast<float>(step) * hop; at >= 0.0f)
            {
                whole.push_back({ at, head.hertz, before == 0 ? 0.0f : head.level * static_cast<float>(0.5 + 0.5 * std::cos(kPi * step / kFade)) });
                ++before;
            }
        std::vector<double> turned;
        for (const auto& p : whole)
            turned.push_back(phases.front() - 2.0 * kPi * head.hertz * (head.seconds - p.seconds));
        whole.insert(whole.end(), points.begin(), points.end());
        turned.insert(turned.end(), phases.begin(), phases.end());
        for (int step = 1; step <= kFade; ++step)
            whole.push_back({ tail.seconds + static_cast<float>(step) * hop, tail.hertz, step == kFade ? 0.0f : tail.level * static_cast<float>(0.5 + 0.5 * std::cos(kPi * step / kFade)) });
        while (turned.size() < whole.size())
            turned.push_back(phases.back() + 2.0 * kPi * tail.hertz * (whole[turned.size()].seconds - tail.seconds));
        partial.phase = static_cast<float>(std::remainder(turned.front(), 2.0 * kPi));
        partial.points = thin(whole, turned);
        call.partials.push_back(std::move(partial));
    }

    if (! done.empty())
    {
        std::vector<std::pair<float, double>> tone;             // a frequency and its power
        double total = 0.0;
        for (const auto& t : done)
            for (const auto& p : t.points)
            {
                tone.emplace_back(p.hertz, static_cast<double>(p.level) * p.level);
                total += tone.back().second;
            }
        std::sort(tone.begin(), tone.end());
        double below = 0.0;
        for (const auto& [hertz, power] : tone)
        {
            if (below <= 0.05 * total) traced.lowestHz = hertz;
            if (below <= 0.95 * total) traced.highestHz = hertz;
            below += power;
        }
    }
    traced.startSeconds = std::max(static_cast<double>(span.from) - kFade, 0.0) * kHop;
    traced.aboveBackgroundDb = span.aboveDb;
    traced.noiseShare = tonePower + noisePower > 0.0 ? noisePower / (tonePower + noisePower) : 0.0;
    traced.windowMs = 0.0;
    return traced;
}

double correlation(const std::vector<float>& a, const std::vector<float>& b)
{
    double both = 0.0, first = 0.0, second = 0.0;
    for (std::size_t n = 0; n < a.size() && n < b.size(); ++n)
    {
        both += static_cast<double>(a[n]) * b[n];
        first += static_cast<double>(a[n]) * a[n];
        second += static_cast<double>(b[n]) * b[n];
    }
    return first > 0.0 && second > 0.0 ? both / std::sqrt(first * second) : 0.0;
}

} // namespace

double traceBandEdge(int band)
{
    static const auto edges = []
    {
        std::array<double, kTraceBands + 1> e {};
        for (int b = 0; b <= kTraceBands; ++b)
            e[static_cast<std::size_t>(b)] = 80.0 * std::pow(200.0, static_cast<double>(b) / kTraceBands);  // to 16 kHz
        return e;
    }();
    return edges[static_cast<std::size_t>(std::clamp(band, 0, kTraceBands))];
}

std::vector<TracedCall> traceSound(const std::vector<float>& mono, double sampleRate, const TraceOptions& options)
{
    if (mono.size() < 4096 || sampleRate < 8000.0)
        return {};

    // The stretches come from one window, so that every window traces the same calls.
    std::vector<TracedCall> best;
    std::vector<Span> spans;
    const auto windowOf = [&](double seconds) { return 1 << static_cast<int>(std::lround(std::log2(seconds * sampleRate))); };
    for (const double seconds : { 0.021, 0.011, 0.043 })
    {
        const int window = windowOf(seconds);
        const auto frames = analyse(mono, sampleRate, window);
        if (spans.empty())
            spans = findSpans(frames, options);
        if (spans.empty())
            return {};
        for (std::size_t s = 0; s < spans.size(); ++s)
        {
            auto traced = traceSpan(frames, spans[s], options);
            traced.windowMs = 1000.0 * window / sampleRate;
            const auto from = static_cast<std::ptrdiff_t>((static_cast<double>(spans[s].from) - kFade) * kHop * sampleRate);
            const auto length = static_cast<std::size_t>(traced.call.seconds * sampleRate);
            std::vector<float> cut(length, 0.0f);
            for (std::size_t n = 0; n < length; ++n)
                if (const auto at = from + static_cast<std::ptrdiff_t>(n); at >= 0 && at < static_cast<std::ptrdiff_t>(mono.size()))
                    cut[n] = mono[static_cast<std::size_t>(at)];
            const double low = options.lowHz, high = std::min(options.highHz, 0.45 * sampleRate);
            for (const auto& coefficients : { juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, static_cast<float>(low)),
                                              juce::dsp::IIR::Coefficients<float>::makeLowPass(sampleRate, static_cast<float>(high)) })
                for (int way = 0; way < 2; ++way)               // there and back, which moves no phase
                {
                    juce::dsp::IIR::Filter<float> filter(coefficients);
                    for (auto& x : cut) x = filter.processSample(x);
                    std::reverse(cut.begin(), cut.end());
                }
            TraceCall tone = traced.call;
            tone.noise.clear();
            traced.agreement = correlation(cut, renderCall(tone, sampleRate, length));
            if (best.size() <= s)
                best.push_back(std::move(traced));
            else if (traced.agreement > best[s].agreement)
                best[s] = std::move(traced);
        }
    }

    for (std::size_t s = 0; s < best.size(); ++s)
    {
        auto& call = best[s].call;
        call.key = options.firstKey + static_cast<int>(s);
        call.name = "call-" + std::to_string(s + 1);
        // Every call peaks at a half, so that a bird further off is not a quieter key.
        float peak = 0.0f;
        for (const float x : renderCall(call, sampleRate, static_cast<std::size_t>(call.seconds * sampleRate)))
            peak = std::max(peak, std::abs(x));
        if (peak <= 0.0f)
            continue;
        const float gain = 0.5f / peak;
        for (auto& p : call.partials)
            for (auto& point : p.points)
                point.level *= gain;
        for (auto& n : call.noise)
            for (auto& level : n.level)
                level *= gain;
    }
    return best;
}

std::string tracesToString(const std::vector<TraceCall>& calls)
{
    std::string out;
    char buffer[96];
    for (const auto& call : calls)
    {
        std::snprintf(buffer, sizeof buffer, "call %d %.3f ", call.key, static_cast<double>(call.seconds));
        out += buffer + call.name + "\n";
        for (const auto& p : call.partials)
        {
            std::snprintf(buffer, sizeof buffer, "p %.2f", static_cast<double>(p.phase));
            out += buffer;
            for (const auto& point : p.points)
            {
                std::snprintf(buffer, sizeof buffer, " %.3f:%.2f:%.3g", static_cast<double>(point.seconds), static_cast<double>(point.hertz), static_cast<double>(point.level));
                out += buffer;
            }
            out += "\n";
        }
        for (const auto& n : call.noise)
        {
            std::snprintf(buffer, sizeof buffer, "n %.3f", static_cast<double>(n.seconds));
            out += buffer;
            for (const float level : n.level)
            {
                std::snprintf(buffer, sizeof buffer, " %.2g", static_cast<double>(level));
                out += buffer;
            }
            out += "\n";
        }
    }
    return out;
}

bool parseTraces(const std::string& text, std::vector<TraceCall>& calls, std::string& error)
{
    calls.clear();
    std::istringstream lines(text);
    int number = 0;
    const auto fail = [&](const std::string& why) { error = "line " + std::to_string(number) + ": " + why; return false; };
    for (std::string line; std::getline(lines, line);)
    {
        ++number;
        std::istringstream in(line);
        in.imbue(std::locale::classic());
        std::string kind;
        if (! (in >> kind) || kind[0] == '#')
            continue;
        if (kind == "call")
        {
            TraceCall call;
            if (! (in >> call.key >> call.seconds) || call.key < 0 || call.key > 127 || ! (call.seconds > 0.0f && call.seconds <= 60.0f))
                return fail("a call is \"call KEY SECONDS NAME\", with a key from 0 to 127 and at most 60 seconds");
            std::getline(in >> std::ws, call.name);
            calls.push_back(std::move(call));
            continue;
        }
        if (calls.empty())
            return fail("\"" + kind + "\" comes before the first call");
        auto& call = calls.back();
        if (kind == "p")
        {
            TracePartial partial;
            if (! (in >> partial.phase))
                return fail("a partial starts with its phase");
            char a = 0, b = 0;
            for (TracePoint p; in >> p.seconds >> a >> p.hertz >> b >> p.level;)
            {
                if (a != ':' || b != ':' || p.seconds < 0.0f || ! (p.hertz > 0.0f && p.hertz <= 24000.0f) || ! (p.level >= 0.0f && p.level <= 10.0f)
                    || (! partial.points.empty() && p.seconds <= partial.points.back().seconds))
                    return fail("a point is seconds:hertz:level, later than the one before it");
                partial.points.push_back(p);
            }
            if (! in.eof() || partial.points.size() < 2 || partial.points.size() > 65535)
                return fail("a partial needs two points or more, each seconds:hertz:level");
            if (static_cast<int>(call.partials.size()) >= kTracePartialsPerCall)
                return fail("a call has at most " + std::to_string(kTracePartialsPerCall) + " partials");
            call.partials.push_back(std::move(partial));
        }
        else if (kind == "n")
        {
            TraceNoise noise;
            bool ok = static_cast<bool>(in >> noise.seconds) && (call.noise.empty() || noise.seconds > call.noise.back().seconds);
            for (auto& level : noise.level)
                ok = ok && in >> level && level >= 0.0f && level <= 10.0f;
            if (! ok)
                return fail("noise is a time, later than the one before it, and " + std::to_string(kTraceBands) + " levels");
            call.noise.push_back(noise);
        }
        else
            return fail("\"" + kind + "\" is not call, p or n");
    }
    number = 0;
    for (const auto& call : calls)
        if (call.partials.empty() && call.noise.empty())
        {
            error = "the call on key " + std::to_string(call.key) + " has no partials and no noise";
            return false;
        }
    if (calls.empty())
    {
        error = "there are no calls in it";
        return false;
    }
    return true;
}

void PartialPlayer::start(const TraceCall& call, double sampleRate, std::uint32_t seed) noexcept
{
    playing = &call;
    rate = sampleRate;
    position = 0.0;
    random = seed | 1u;
    noiseCursor = 0;
    for (std::size_t p = 0; p < call.partials.size() && p < phase.size(); ++p)
    {
        phase[p] = call.partials[p].phase;
        cursor[p] = 0;
    }
    for (int b = 0; b < kTraceBands; ++b)
    {
        // A two-pole band-pass (https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html). White noise of unit power leaves it
        // with its noise bandwidth's share, pi / 2 times the band's width, and two of them in a row with half that, which the gain makes up.
        auto& band = bands[static_cast<std::size_t>(b)];
        band = {};
        const double low = traceBandEdge(b), high = traceBandEdge(b + 1), centre = std::sqrt(low * high);
        if (centre >= 0.45 * rate)
            continue;
        const double q = centre / (high - low), w = 2.0 * kPi * centre / rate, alpha = std::sin(w) / (2.0 * q), a0 = 1.0 + alpha;
        band.b0 = static_cast<float>(alpha / a0);
        band.a1 = static_cast<float>(-2.0 * std::cos(w) / a0);
        band.a2 = static_cast<float>((1.0 - alpha) / a0);
        band.gain = static_cast<float>(1.0 / std::sqrt(kPi / 4.0 * (high - low) / (rate / 2.0)));
    }
}

void PartialPlayer::render(float* out, int count, const PartialSettings& s) noexcept
{
    if (playing == nullptr || count <= 0)
        return;
    const auto& call = *playing;
    const float begin = static_cast<float>(position);
    const float end = static_cast<float>(position + count / rate * s.speed);
    const float tilt = s.tiltDb / 6.0206f;

    // A point on a partial at a time, moving its cursor on. Outside its points it is silent.
    const auto at = [](const std::vector<TracePoint>& points, std::uint16_t& index, float t, float& hertz, float& level)
    {
        while (index + 2u < points.size() && points[index + 1u].seconds <= t) ++index;
        const auto& a = points[index];
        const auto& b = points[index + 1u];
        const float w = std::clamp((t - a.seconds) / (b.seconds - a.seconds), 0.0f, 1.0f);
        hertz = a.hertz + w * (b.hertz - a.hertz);
        level = t < points.front().seconds || t > points.back().seconds ? 0.0f : a.level + w * (b.level - a.level);
    };

    for (std::size_t p = 0; p < call.partials.size() && p < phase.size(); ++p)
    {
        const auto& points = call.partials[p].points;
        if (points.front().seconds >= end || points.back().seconds <= begin)
            continue;
        float h0, l0, h1, l1;
        at(points, cursor[p], begin, h0, l0);
        at(points, cursor[p], end, h1, l1);
        const auto shaped = [&](float hertz, float level)
        {
            const float heard = hertz * s.ratio;
            if (heard >= 0.45f * static_cast<float>(rate)) return 0.0f;
            return std::abs(tilt) < 1.0e-4f ? level : level * std::pow(heard / 1500.0f, tilt);
        };
        l0 = shaped(h0, l0);
        l1 = shaped(h1, l1);
        const double turn = 2.0 * kPi * s.ratio / rate;
        double step = h0 * turn;
        const double stepMove = (h1 - h0) * turn / count;
        float level = l0;
        const float levelMove = (l1 - l0) / static_cast<float>(count);
        double angle = phase[p];
        // A partial that comes in part of the way through has its starting phase there, not at the first sample.
        if (points.front().seconds > begin)
            angle -= 2.0 * kPi * points.front().hertz * s.ratio * (points.front().seconds - begin) / s.speed;
        for (int n = 0; n < count; ++n)
        {
            out[n] += level * static_cast<float>(std::sin(angle));
            angle += step;
            step += stepMove;
            level += levelMove;
        }
        phase[p] = std::fmod(angle, 2.0 * kPi);
    }

    if (! call.noise.empty() && s.noise > 0.0f)
    {
        while (noiseCursor + 1 < call.noise.size() && call.noise[noiseCursor + 1].seconds <= end) ++noiseCursor;
        const auto& a = call.noise[noiseCursor];
        const auto& b = call.noise[std::min(noiseCursor + 1, call.noise.size() - 1)];
        const float w = b.seconds > a.seconds ? std::clamp((end - a.seconds) / (b.seconds - a.seconds), 0.0f, 1.0f) : 0.0f;
        const bool over = end >= call.noise.back().seconds || end < call.noise.front().seconds;
        std::array<float, kTraceBands> move {};
        std::array<bool, kTraceBands> silent {};
        for (std::size_t k = 0; k < bands.size(); ++k)
        {
            const float centre = static_cast<float>(std::sqrt(traceBandEdge(static_cast<int>(k)) * traceBandEdge(static_cast<int>(k) + 1)));
            const float target = over ? 0.0f : (a.level[k] + w * (b.level[k] - a.level[k])) * bands[k].gain * s.noise
                                                   * (std::abs(tilt) < 1.0e-4f ? 1.0f : std::pow(centre / 1500.0f, tilt));
            move[k] = (target - bands[k].level) / static_cast<float>(count);
            silent[k] = target <= 0.0f && bands[k].level <= 0.0f;
        }
        for (int n = 0; n < count; ++n)
        {
            random ^= random << 13; random ^= random >> 17; random ^= random << 5;
            const float white = (static_cast<float>(random) / 2147483648.0f - 1.0f) * 1.7320508f;     // unit power
            for (std::size_t k = 0; k < bands.size(); ++k)
            {
                if (silent[k]) continue;
                auto& f = bands[k];
                f.level += move[k];
                const float in = white * f.b0, x = in + f.s1;
                f.s1 = f.s2 - f.a1 * x;
                f.s2 = -in - f.a2 * x;
                const float through = x * f.b0, y = through + f.s3;
                f.s3 = f.s4 - f.a1 * y;
                f.s4 = -through - f.a2 * y;
                out[n] += y * f.level;
            }
        }
        for (std::size_t k = 0; k < bands.size(); ++k)
            if (std::abs(bands[k].level) < 1.0e-9f) bands[k].level = 0.0f;
    }

    position += count / rate * s.speed;
    if (position >= call.seconds)
        playing = nullptr;
}

std::vector<float> renderCall(const TraceCall& call, double sampleRate, std::size_t samples)
{
    std::vector<float> out(samples, 0.0f);
    PartialPlayer player;
    player.start(call, sampleRate, 1);
    for (std::size_t n = 0; n < samples && player.active(); n += 32)
        player.render(out.data() + n, static_cast<int>(std::min<std::size_t>(32, samples - n)), {});
    return out;
}

}  // namespace valis
