// src/dsp/elements/TapeEcho.cpp

#include "Common.h"

#include <array>
#include <numbers>
#include <vector>

namespace valis::elements {

class TapeEcho final : public MonoElement
{
    static constexpr double turn = 2 * std::numbers::pi;
    static constexpr std::array<double, 7> divisions{0.25, 1.0 / 3, 0.5, 0.75, 1, 1.5, 2};

    int syncIndex = -1, divisionIndex = -1, timeIndex = -1, feedbackIndex = -1;
    int driveIndex = -1, wowIndex = -1, flutterIndex = -1, lowIndex = -1, highIndex = -1;
    std::vector<float> tape;
    std::vector<double> beats;
    int write = 0, filled = 0, lag = 1;
    double beat = 0, offset = 0, phase = 0, bass = 0, treble = 0;
    bool rolling = false;
    Smoothed milliseconds, wow, flutter, sync;
    float glide = 0;
    double interval = 0, previous = 0, fade = 1;

    void cacheIndices(const ElementType& type) override
    {
        syncIndex = controlIndex(type, "sync");
        divisionIndex = controlIndex(type, "division");
        timeIndex = controlIndex(type, "time");
        feedbackIndex = controlIndex(type, "feedback");
        driveIndex = controlIndex(type, "drive");
        wowIndex = controlIndex(type, "wow");
        flutterIndex = controlIndex(type, "flutter");
        lowIndex = controlIndex(type, "lowCut");
        highIndex = controlIndex(type, "hf");
        tape.resize(static_cast<std::size_t>(8 * sampleRate) + 2);
        beats.resize(tape.size());
        glide = timeToCoeff(25, sampleRate);
    }

    void reset() override
    {
        write = filled = 0;
        lag = 1;
        rolling = false;
        beat = offset = phase = bass = treble = interval = previous = 0;
        fade = 1;
        milliseconds.reset();
        wow.reset();
        flutter.reset();
        sync.reset();
    }

    std::size_t index(int age) const noexcept
    {
        const int pos = write - age;
        return static_cast<std::size_t>(pos < 0 ? pos + static_cast<int>(tape.size()) : pos);
    }

    float read(double delay) const noexcept
    {
        delay = std::clamp(delay, 1.0, 8 * sampleRate);
        const int age = static_cast<int>(delay);
        if (age > filled)
            return 0;
        const float older = age < filled ? tape[index(age + 1)] : 0;
        return std::lerp(tape[index(age)], older, static_cast<float>(delay - age));
    }

    // Find the sample recorded one musical interval ago, even if the tempo
    // changed between recording and playback. At steady speed the lag holds.
    double delayAt(double target, double step) noexcept
    {
        if (filled == 0 || target < beats[index(filled)])
            return filled == 0 ? 8 * sampleRate
                               : filled + (beats[index(filled)] - target) / step;

        if (lag == 0 || lag >= filled || beats[index(lag)] < target || beats[index(lag + 1)] > target)
        {
            int lo = 0, hi = filled;
            while (hi - lo > 1)
            {
                const int mid = (lo + hi) / 2;
                if (beats[index(mid)] > target)
                    lo = mid;
                else
                    hi = mid;
            }
            lag = lo;
        }
        const double newer = lag == 0 ? beat : beats[index(lag)];
        return lag + (newer - target) / (newer - beats[index(lag + 1)]);
    }

    void processMono(const float* in, float* out, int n, const ProcessArgs& args) noexcept override
    {
        const auto& host = args.transport;
        const double bpm = host.tempoBpm > 0 && std::isfinite(host.tempoBpm) ? host.tempoBpm : 120;
        const double step = std::clamp(bpm, 1.0, 999.0) / (60 * sampleRate);
        // Keep timestamps monotone through loops, seeks and stopped playback.
        // Follow the host's position when it advances continuously.
        const bool running = host.playing && std::isfinite(host.ppqPosition);
        if (running)
        {
            if (! rolling || std::abs(host.ppqPosition + offset - beat) > 0.5 * step)
                offset = beat - host.ppqPosition;
            beat = host.ppqPosition + offset;
        }
        rolling = running;

        const auto choice = static_cast<std::size_t>(std::round(std::clamp(controlAt(args, divisionIndex, 3), 0.0f, 7.0f)));
        const double bar = 4.0 * std::max(1, host.timeSigNumerator) / std::max(1, host.timeSigDenominator);
        const double length = choice == divisions.size() ? bar : divisions[choice];
        if (std::abs(length - interval) > 1.0e-9)
        {
            previous = interval;
            interval = length;
            fade = previous > 0 ? 0 : 1;
        }

        const float locked = controlAt(args, syncIndex, 1) >= 0.5f ? 1.0f : 0.0f;
        const float ms = std::clamp(controlAt(args, timeIndex, 320), 40.0f, 2000.0f);
        const float feedback = std::clamp(controlAt(args, feedbackIndex, 0.52f), 0.0f, 1.08f);
        const float gain = 0.3f * dbToGain(std::clamp(controlAt(args, driveIndex, 9), 0.0f, 30.0f));
        const float slow = std::clamp(controlAt(args, wowIndex, 0.32f), 0.0f, 1.0f);
        const float fast = std::clamp(controlAt(args, flutterIndex, 0.18f), 0.0f, 1.0f);
        const double low = std::clamp(controlAt(args, lowIndex, 95), 20.0f, 600.0f);
        const double high = std::clamp(controlAt(args, highIndex, 5200), 1000.0f, 16000.0f);
        const double hp = 1 - std::exp(-turn * low / sampleRate);
        const double lp = 1 - std::exp(-turn * high / sampleRate);

        for (int i = 0; i < n; ++i)
        {
            const double wobble = sampleRate * (wow.step(slow, glide) * 0.001 * std::sin(turn * 0.8 * phase)
                + flutter.step(fast, glide) * 0.000053 * std::sin(turn * 9 * phase));
            phase += 1 / sampleRate;
            if (phase >= 5)
                phase -= 5;

            const double manual = milliseconds.step(ms, glide) * 0.001 * sampleRate;
            const float blend = sync.step(locked, glide);
            float wet = read(manual + wobble);
            if (blend > 0)
            {
                float timed = read(delayAt(beat - interval, step) + wobble);
                if (fade < 1)
                    timed = std::lerp(read(delayAt(beat - previous, step) + wobble), timed, static_cast<float>(fade));
                wet = std::lerp(wet, timed, blend);
            }
            fade = std::min(1.0, fade + 1 / (0.015 * sampleRate));

            const float record = std::tanh(gain * (in[i] + feedback * wet)) / gain;
            bass += hp * (record - bass);
            treble += lp * (record - bass - treble);
            tape[index(0)] = static_cast<float>(treble);
            beats[index(0)] = beat;
            beat += step;
            filled = std::min(filled + 1, static_cast<int>(tape.size()) - 1);
            if (++write == static_cast<int>(tape.size()))
                write = 0;
            out[i] = wet;
        }
    }
};

}  // namespace valis::elements

namespace valis {

void registerTapeEcho(ElementRegistry& registry)
{
    registry.add("TapeEcho", []() -> std::unique_ptr<DspElement> { return std::make_unique<elements::TapeEcho>(); });
}

}  // namespace valis
