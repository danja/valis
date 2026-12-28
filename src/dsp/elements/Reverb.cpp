// src/dsp/elements/Reverb.cpp
//
// A feedback delay network: eight delay lines whose outputs are mixed by an
// orthogonal matrix and fed back to their inputs (Jot and Chaigne, 1991). An
// orthogonal mix loses no energy, so the decay is set entirely by the gain on
// each line, and the network cannot grow whatever the delay lengths are.
//
// Everything is sized in prepare(); process() only reads and writes the lines.

#include "Common.h"
#include "Waveguide.h"

#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace valis::elements {

/// Eight-line feedback delay network with four allpass diffusers on the input.
///
/// Each line's gain is chosen from its own length so that every path through
/// the network falls 60 dB in `decay` seconds, whatever `size` is. Damping is a
/// one-pole lowpass in each line, which has unity gain at DC, so it shortens
/// only the high frequencies and `decay` stays the low-frequency time.
class Reverb final : public DspElement
{
    static constexpr std::size_t kLines        = 8;
    static constexpr std::size_t kDiffusers    = 4;
    static constexpr float kMaxSize      = 2.0f;
    static constexpr float kDiffuserGain = 0.6f;
    static constexpr float kMaxMovementMs = 2.0f;

    /// How fast each line wanders, in hertz. No two share a period, so the lines never move together.
    static constexpr std::array<float, kLines> kWander { 0.31f, 0.37f, 0.43f, 0.53f, 0.59f, 0.67f, 0.73f, 0.83f };

    // Mutually prime lengths at 44.1 kHz, scaled to the engine's rate.
    static constexpr std::array<int, kLines>     kLineBase     { 1087, 1283, 1487, 1721, 1987, 2281, 2593, 2909 };
    static constexpr std::array<int, kDiffusers> kDiffuserBase { 223, 347, 467, 599 };

public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate   = rate;
        sizeIndex    = controlIndex(type, "size");
        decayIndex   = controlIndex(type, "decay");
        dampingIndex = controlIndex(type, "damping");
        mixIndex     = controlIndex(type, "mix");
        movementIndex = controlIndex(type, "movement");
        rightOut     = audioOutIndex(type, "right");
        mixCoefficient = timeToCoeff(10.0f, rate);

        const double scale = rate / 44100.0;
        for (std::size_t i = 0; i < kLines; ++i)
        {
            // Whole samples at size 1: linear interpolation of a fractional delay is
            // a lowpass, which would shorten the tail below the time asked for.
            baseLength[i] = std::round(static_cast<float>(kLineBase[i] * scale));
            line[i].assign(static_cast<std::size_t>(baseLength[i] * kMaxSize + 0.001f * kMaxMovementMs * static_cast<float>(rate)) + 6, 0.0f);

            const double turn = 2.0 * std::numbers::pi * kWander[i] / rate;
            turnCos[i] = std::cos(turn);
            turnSin[i] = std::sin(turn);
        }
        for (std::size_t i = 0; i < kDiffusers; ++i)
        {
            diffuserLength[i] = std::max(8, static_cast<int>(kDiffuserBase[i] * scale));
            diffuser[i].assign(static_cast<std::size_t>(diffuserLength[i]), 0.0f);
        }
        smoothedSize = -1.0f;
        reset();
    }

    void reset() override
    {
        for (auto& l : line)     std::fill(l.begin(), l.end(), 0.0f);
        for (auto& d : diffuser) std::fill(d.begin(), d.end(), 0.0f);
        writePos.fill(0);
        diffuserPos.fill(0);
        damped.fill(0.0f);
        mixGlide.reset();
        smoothedDepth = -1.0f;
        for (std::size_t i = 0; i < kLines; ++i)
        {
            const double phase = 2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(kLines);
            wanderCos[i] = std::cos(phase);
            wanderSin[i] = std::sin(phase);
        }
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioIn < 1 || args.numAudioOut < 1)
            return;

        const float sizeTarget = std::clamp(controlAt(args, sizeIndex, 1.0f), 0.1f, kMaxSize);
        const float decay      = std::clamp(controlAt(args, decayIndex, 2.0f), 0.1f, 20.0f);
        const float damping    = std::clamp(controlAt(args, dampingIndex, 0.3f), 0.0f, 1.0f);
        const float mix        = std::clamp(controlAt(args, mixIndex, 0.3f), 0.0f, 1.0f);

        // The first block starts at the asked size; later ones glide to it, so a
        // moving knob changes the read points smoothly instead of with a click.
        if (smoothedSize < 0.0f)
            smoothedSize = sizeTarget;

        // How far the lines wander, in samples. It glides over a block, as the size does.
        const float depthTarget = std::clamp(controlAt(args, movementIndex, 0.0f), 0.0f, kMaxMovementMs)
                                * 0.001f * static_cast<float>(sampleRate);
        if (smoothedDepth < 0.0f)
            smoothedDepth = depthTarget;
        const float depthStep = (depthTarget - smoothedDepth) / static_cast<float>(std::max(args.numSamples, 1));
        const bool wandering = depthTarget > 0.0f || smoothedDepth > 0.0f;

        // A line that sits still is read at a whole number of samples. A fractional read
        // interpolates, and linear interpolation is a lowpass, so the tail would fall a
        // little faster than asked at every size that is not a whole number of samples.
        // Only a line that is moving needs the fraction.
        const bool steady = std::abs(sizeTarget - smoothedSize) <= 0.0f;

        const float sizeStep = (sizeTarget - smoothedSize) / static_cast<float>(std::max(args.numSamples, 1));

        // The loop's lowpass keeps its corner in hertz: its pole is a design value for 48 kHz.
        const float lowpass = 1.0f - waveguide::poleAtRate(0.95f * damping, sampleRate);

        // -60 dB after `decay` seconds: gain = 0.001 ^ (delay / (decay * rate)).
        // Taken at the block's end size, since it moves by less than a block's worth.
        std::array<float, kLines> gain;
        const float endSize = sizeTarget;
        for (std::size_t i = 0; i < kLines; ++i)
        {
            const float lap = steady ? std::round(baseLength[i] * endSize) : baseLength[i] * endSize;
            gain[i] = std::exp(-6.907755f * lap / (decay * static_cast<float>(sampleRate)));
        }

        const float* in  = args.audioIn[0];
        float*       out = args.audioOut[0];
        float*       right = rightOut >= 0 && rightOut < args.numAudioOut ? args.audioOut[rightOut] : nullptr;

        for (int n = 0; n < args.numSamples; ++n)
        {
            smoothedSize  += sizeStep;
            smoothedDepth += depthStep;

            float x = in[n];
            for (std::size_t d = 0; d < kDiffusers; ++d)
            {
                auto& buf = diffuser[d];
                int&  pos = diffuserPos[d];
                const float delayed = buf[static_cast<std::size_t>(pos)];
                const float v = x - kDiffuserGain * delayed;
                buf[static_cast<std::size_t>(pos)] = v;
                x = delayed + kDiffuserGain * v;
                if (++pos >= diffuserLength[d])
                    pos = 0;
            }

            std::array<float, kLines> tap;
            for (std::size_t i = 0; i < kLines; ++i)
            {
                auto& buf = line[i];
                const int len = static_cast<int>(buf.size());

                const float still = baseLength[i] * smoothedSize;
                float read = 0.0f;
                if (wandering)
                    read = readWandering(i, still);
                else
                {
                    float delay = std::min(still, static_cast<float>(len - 3));
                    if (steady)
                        delay = std::round(delay);
                    const int   whole = static_cast<int>(delay);
                    const float frac  = delay - static_cast<float>(whole);

                    int r0 = writePos[i] - whole;
                    if (r0 < 0) r0 += len;
                    int r1 = r0 - 1;
                    if (r1 < 0) r1 += len;

                    read = buf[static_cast<std::size_t>(r0)] * (1.0f - frac)
                                     + buf[static_cast<std::size_t>(r1)] * frac;
                }

                damped[i] += lowpass * (read - damped[i]);
                tap[i] = damped[i];
            }

            // Orthonormal 8x8 Hadamard transform: three butterfly passes, then 1/sqrt(8).
            std::array<float, kLines> h = tap;
            for (std::size_t span = 1; span < kLines; span *= 2)
                for (std::size_t base = 0; base < kLines; base += span * 2)
                    for (std::size_t k = base; k < base + span; ++k)
                    {
                        const float a = h[k];
                        const float b = h[k + span];
                        h[k]        = a + b;
                        h[k + span] = a - b;
                    }

            constexpr float kNorm = 0.35355339f;
            for (std::size_t i = 0; i < kLines; ++i)
            {
                auto& buf = line[i];
                buf[static_cast<std::size_t>(writePos[i])] = x * kNorm + h[i] * kNorm * gain[i];
                if (++writePos[i] >= static_cast<int>(buf.size()))
                    writePos[i] = 0;
            }

            // Two rows of the Hadamard matrix, each orthogonal to the feedback sum (the
            // first row) and to each other, so the two outputs are not copies of one
            // tail: alternating signs for `out`, pairs of signs for `right`.
            float wetOut = 0.0f, wetRight = 0.0f;
            for (std::size_t i = 0; i < kLines; ++i)
            {
                wetOut   += (i & 1) ? -tap[i] : tap[i];
                wetRight += (i & 2) ? -tap[i] : tap[i];
            }

            const float mixNow = mixGlide.step(mix, mixCoefficient);
            out[n] = in[n] * (1.0f - mixNow) + wetOut * kNorm * 2.0f * mixNow;
            if (right != nullptr)
                right[n] = in[n] * (1.0f - mixNow) + wetRight * kNorm * 2.0f * mixNow;
        }

        // The glide ends here, exactly, so the next block can tell a resting size.
        smoothedSize = sizeTarget;
        smoothedDepth = depthTarget;
    }

private:
    /// Reads line `i` where its slow sine has moved it to, and moves the sine on by a sample. Four points
    /// (Catmull-Rom), because two would take the treble off a tail that goes round this read many times.
    float readWandering(std::size_t i, float still) noexcept
    {
        const auto& buf = line[i];
        const int   len = static_cast<int>(buf.size());

        const double c = wanderCos[i] * turnCos[i] - wanderSin[i] * turnSin[i];
        wanderSin[i]   = wanderSin[i] * turnCos[i] + wanderCos[i] * turnSin[i];
        wanderCos[i]   = c;

        const float delay = std::clamp(still + smoothedDepth * static_cast<float>(wanderSin[i]), 2.0f, static_cast<float>(len - 4));
        const int   whole = static_cast<int>(delay);
        const float t     = delay - static_cast<float>(whole);

        const auto at = [&](int back)
        {
            int r = writePos[i] - back;
            if (r < 0) r += len;
            return buf[static_cast<std::size_t>(r)];
        };
        const float a = at(whole - 1), b = at(whole), d = at(whole + 1), e = at(whole + 2);
        return b + 0.5f * t * (d - a + t * (2.0f * a - 5.0f * b + 4.0f * d - e + t * (3.0f * (b - d) + e - a)));
    }

    double sampleRate = 44100.0;
    float mixCoefficient = 0.0f;
    Smoothed mixGlide;
    int sizeIndex = -1, decayIndex = -1, dampingIndex = -1, mixIndex = -1, movementIndex = -1, rightOut = -1;

    std::array<std::vector<float>, kLines>     line;
    std::array<std::vector<float>, kDiffusers> diffuser;
    std::array<float, kLines> baseLength{};
    std::array<int, kDiffusers> diffuserLength{};
    std::array<int, kLines> writePos{};
    std::array<int, kDiffusers> diffuserPos{};
    std::array<float, kLines> damped{};
    float smoothedSize = -1.0f;

    /// Each line's slow sine, turned by one sample's angle at a time. In double: it runs for hours.
    std::array<double, kLines> wanderCos{}, wanderSin{}, turnCos{}, turnSin{};
    float smoothedDepth = -1.0f;
};

}  // namespace valis::elements

namespace valis {
namespace {
template <typename T> std::unique_ptr<DspElement> make() { return std::make_unique<T>(); }
}  // namespace

void registerReverb(ElementRegistry& registry)
{
    registry.add("Reverb", &make<elements::Reverb>);
}

}  // namespace valis
