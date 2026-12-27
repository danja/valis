// src/ops/SongCheck.cpp
#include "valis/SongCheck.h"

#include "valis/AudioFile.h"
#include "valis/MidiScore.h"
#include "valis/SongMix.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace valis {

namespace {

std::string under(const std::string& directory, const std::string& path)
{
    return (! path.empty() && path.front() == '/') ? path : directory + "/" + path;
}

double toDb(double meanSquare)
{
    return meanSquare > 1.0e-12 ? 10.0 * std::log10(meanSquare) : -120.0;
}

/// How far before a bar line a note may start and still be the first note of the bar after it, in seconds.
constexpr double kAnticipation = 0.04;

/// Time at full scale before a stem counts as clipped, in seconds over the whole stem: one hard edge is not heard.
constexpr double kClippedSeconds = 0.05;

/// How long the louder side sits at full scale, counting only runs of three samples or more.
double flatSeconds(const StereoAudio& audio)
{
    std::size_t longest = 0;
    for (const auto* side : { &audio.left, &audio.right })
    {
        std::size_t total = 0, run = 0;
        for (const float v : *side)
        {
            run = std::fabs(v) >= 0.99999f ? run + 1 : 0;
            total += run == 3 ? 3 : run > 3 ? 1 : 0;
        }
        longest = std::max(longest, total);
    }
    return static_cast<double>(longest) / audio.sampleRate;
}

std::string barList(const std::vector<int>& bars)
{
    std::string out;
    for (std::size_t i = 0; i < bars.size() && i < 12; ++i)
        out += (i ? ", " : "") + std::to_string(bars[i]);
    if (bars.size() > 12)
        out += ", ... (" + std::to_string(bars.size()) + " in all)";
    return out;
}

// The bands two parts can crowd each other in, as edges in Hz.
constexpr std::array<std::pair<double, double>, 4> kBands{ { { 40.0, 160.0 }, { 160.0, 640.0 }, { 640.0, 2500.0 }, { 2500.0, 10000.0 } } };
using BandEnergy = std::array<double, kBands.size()>;

// Energy in each band for each bar: a band-pass biquad (RBJ, 0 dB at the centre) over the mono sum.
std::vector<BandEnergy> bandEnergyByBar(const StereoAudio& audio, double barSamples, int totalBars)
{
    std::vector<BandEnergy> out(static_cast<std::size_t>(totalBars), BandEnergy{});
    const double pi = 3.14159265358979323846;
    for (std::size_t band = 0; band < kBands.size(); ++band)
    {
        const auto [low, high] = kBands[band];
        const double centre = std::sqrt(low * high);
        if (centre >= audio.sampleRate * 0.45)
            continue;
        const double w = 2.0 * pi * centre / audio.sampleRate;
        const double alpha = std::sin(w) / (2.0 * centre / (high - low));
        const double a0 = 1.0 + alpha;
        const double b0 = alpha / a0, b2 = -alpha / a0, a1 = -2.0 * std::cos(w) / a0, a2 = (1.0 - alpha) / a0;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (std::size_t i = 0; i < audio.frames(); ++i)
        {
            double x = 0.5 * (static_cast<double>(audio.left[i]) + audio.right[i]);
            if (! std::isfinite(x)) x = 0.0;
            const double y = b0 * x + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            const auto bar = static_cast<long long>(static_cast<double>(i) / barSamples);
            if (bar < totalBars)
                out[static_cast<std::size_t>(bar)][band] += y * y;
        }
    }
    for (auto& bar : out)       // as a mean square, so a level can be read from it
        for (auto& v : bar)
            v /= barSamples;
    return out;
}

std::string bandName(std::size_t band)
{
    const auto hz = [](double f) {
        if (f < 1000.0)
            return std::to_string(static_cast<int>(f));
        const auto tenths = static_cast<int>(std::lround(f / 100.0));
        return std::to_string(tenths / 10) + (tenths % 10 ? "." + std::to_string(tenths % 10) : std::string()) + "k";
    };
    return hz(kBands[band].first) + "-" + hz(kBands[band].second) + " Hz";
}

} // namespace

SongCheckResult checkSongStems(const Song& song, const std::string& songDirectory, const std::string& wavDirectory,
                               double silenceDb)
{
    SongCheckResult result;
    result.ok = true;
    const int totalBars = song.totalBars();
    // For the clashes: each part's energy by bar and band, and its onsets in 16ths.
    std::map<std::string, std::vector<BandEnergy>> bands;
    std::map<std::string, std::set<long long>> onsets;

    for (const auto& s : song.stems)
    {
        StemReport report;
        report.name = s.name;
        report.isReturn = s.isReturn;

        StereoAudio audio;
        std::string error;
        if (! readAudioFile(wavDirectory + "/" + s.name + ".wav", audio, error))
        {
            report.problems.push_back("no wav to check (" + error + ")");
            result.ok = false;
            result.stems.push_back(std::move(report));
            continue;
        }
        report.found = true;

        // Level over the whole stem, and anything that is not a sample.
        double sumSquares = 0.0;
        for (std::size_t i = 0; i < audio.frames(); ++i)
            for (const float v : {audio.left[i], audio.right[i]})
            {
                if (! std::isfinite(v))
                {
                    report.nonFinite = true;
                    continue;
                }
                report.peak = std::max(report.peak, static_cast<double>(std::fabs(v)));
                sumSquares += static_cast<double>(v) * v;
            }
        report.rmsDb = toDb(sumSquares / std::max<std::size_t>(1, audio.frames() * 2));
        // A 24-bit wav cannot hold a sample over full scale, so a stem that went over is one with flat tops: runs of samples at the
        // limit. A float wav can, and shows it as a peak over 1.
        report.clipped = report.peak > 1.0 || flatSeconds(audio) > kClippedSeconds;
        if (report.nonFinite)
            report.problems.push_back("holds samples that are not finite");
        if (report.clipped)
            report.problems.push_back("is clipped: turn it down inside its circuit, since val:level is applied after");
        if (report.rmsDb < silenceDb)
            report.problems.push_back("is silent over its whole length");

        // The notes, by bar.
        std::vector<TimedNote> notes;
        if (! s.midi.empty())
        {
            const auto midiPath = under(songDirectory, s.midi);
            if (readMidiScore(midiPath, song.tempo, audio.sampleRate, notes, error))
                report.hasMidi = true;
            else
                report.problems.push_back("MIDI not read (" + error + ")");
        }

        const double barSamples = song.barSeconds() * audio.sampleRate;
        std::vector<int> noteCount(static_cast<std::size_t>(totalBars), 0);
        // A note is heard if the stem has sound from its onset to 100 ms past the end of its bar, which allows for a
        // note late in the bar and for a slow attack. The loudest note's level in each bar is kept, so a bar is silent
        // only if every note in it made no sound.
        std::vector<double> loudestNote(static_cast<std::size_t>(totalBars), -120.0);
        const auto window = static_cast<std::size_t>(0.1 * audio.sampleRate);
        for (const auto& n : notes)
            if (n.on && n.velocity > 0.0f)
            {
                ++report.notes;
                // A note on a bar line can start a little before it: by a fraction of a sample from rounding, or by some
                // milliseconds when the part is played loosely (val:timing). It belongs to the bar after the line, and is
                // listened for there; an instrument with a slow attack has hardly begun by the line.
                const auto start = static_cast<double>(n.sample);
                auto bar = static_cast<long long>(std::floor((start + kAnticipation * audio.sampleRate) / barSamples));
                if (bar == totalBars)       // no bar after the last line
                    bar = static_cast<long long>(std::floor(start / barSamples));
                if (bar < 0 || bar >= totalBars)
                    continue;
                ++noteCount[static_cast<std::size_t>(bar)];
                const auto from = static_cast<std::size_t>(std::max<long long>(0, n.sample));
                const auto to = std::min(audio.frames(), static_cast<std::size_t>(std::llround((static_cast<double>(bar) + 1.0) * barSamples)) + window);
                double sum = 0.0;
                for (std::size_t i = from; i < to; ++i)
                    if (std::isfinite(audio.left[i]) && std::isfinite(audio.right[i]))
                        sum += static_cast<double>(audio.left[i]) * audio.left[i] + static_cast<double>(audio.right[i]) * audio.right[i];
                if (to > from)
                    loudestNote[static_cast<std::size_t>(bar)] =
                        std::max(loudestNote[static_cast<std::size_t>(bar)], toDb(sum / static_cast<double>((to - from) * 2)));
            }

        for (int bar = 0; bar < totalBars; ++bar)
        {
            const auto from = static_cast<std::size_t>(std::llround(bar * barSamples));
            const auto to = std::min(audio.frames(), static_cast<std::size_t>(std::llround((bar + 1) * barSamples)));
            double sum = 0.0;
            for (std::size_t i = from; i < to; ++i)
                if (std::isfinite(audio.left[i]) && std::isfinite(audio.right[i]))
                    sum += static_cast<double>(audio.left[i]) * audio.left[i] + static_cast<double>(audio.right[i]) * audio.right[i];

            BarCheck b;
            b.bar = bar + 1;
            if (const auto place = song.locate(bar))
                b.section = song.sections[static_cast<std::size_t>(place->section)].name;
            b.notes = noteCount[static_cast<std::size_t>(bar)];
            b.rmsDb = to > from ? toDb(sum / static_cast<double>((to - from) * 2)) : -120.0;
            if (b.notes > 0 && loudestNote[static_cast<std::size_t>(bar)] < silenceDb)
                report.silentBars.push_back(b.bar);
            report.bars.push_back(std::move(b));
        }

        if (! s.isReturn && ! s.silent)
        {
            // As the mix hears it: after the part's high-pass.
            auto filtered = audio;
            songmix::highpass(filtered.left, s.highpass, audio.sampleRate);
            songmix::highpass(filtered.right, s.highpass, audio.sampleRate);
            bands[s.name] = bandEnergyByBar(filtered, barSamples, totalBars);
            if (report.hasMidi)
            {
                auto& own = onsets[s.name];
                const double sixteenth = barSamples / (song.beatsPerBar * 4.0);
                for (const auto& n : notes)
                    if (n.on && n.velocity > 0.0f)
                        own.insert(std::llround(static_cast<double>(n.sample) / sixteenth));
            }
        }

        if (report.hasMidi && report.notes == 0)
            report.problems.push_back("its MIDI file holds no notes");
        if (! report.silentBars.empty())
            report.problems.push_back("is silent in bars that have notes: " + barList(report.silentBars));
        if (! report.problems.empty())
            result.ok = false;
        result.stems.push_back(std::move(report));
    }

    // Clashes: a band that holds half of each of two parts' energy in a bar where both are 40 dB above silence.
    const auto main = [&](const BandEnergy& e, std::size_t band) {
        double total = 0.0;
        for (const double v : e) total += v;
        return total > 0.0 && e[band] >= 0.5 * total && toDb(total) > silenceDb + 40.0;
    };
    std::vector<std::string> names;
    for (const auto& s : song.stems)
        if (bands.count(s.name)) names.push_back(s.name);
    for (std::size_t a = 0; a < names.size(); ++a)
        for (std::size_t b = a + 1; b < names.size(); ++b)
            for (std::size_t band = 0; band < kBands.size(); ++band)
            {
                Clash clash;
                clash.first = names[a];
                clash.second = names[b];
                clash.band = bandName(band);
                for (int bar = 0; bar < totalBars; ++bar)
                {
                    const auto& ea = bands[names[a]][static_cast<std::size_t>(bar)];
                    const auto& eb = bands[names[b]][static_cast<std::size_t>(bar)];
                    if (! main(ea, band) || ! main(eb, band))
                        continue;
                    ++clash.bars;
                    if (const auto place = song.locate(bar))
                    {
                        const auto& name = song.sections[static_cast<std::size_t>(place->section)].name;
                        if (clash.sections.empty() || clash.sections.back() != name)
                            clash.sections.push_back(name);
                    }
                }
                if (clash.bars < 2)
                    continue;
                if (onsets.count(names[a]) && onsets.count(names[b]))
                {
                    const auto& x = onsets[names[a]].size() <= onsets[names[b]].size() ? onsets[names[a]] : onsets[names[b]];
                    const auto& y = &x == &onsets[names[a]] ? onsets[names[b]] : onsets[names[a]];
                    int shared = 0;
                    for (const auto o : x) shared += y.count(o) ? 1 : 0;
                    clash.sharedOnsets = x.empty() ? 0.0 : static_cast<double>(shared) / static_cast<double>(x.size());
                }
                result.clashes.push_back(std::move(clash));
            }
    std::stable_sort(result.clashes.begin(), result.clashes.end(),
                     [](const Clash& l, const Clash& r) { return l.bars > r.bars; });
    return result;
}

} // namespace valis
