// src/dsp/elements/SpringTank.cpp

#include "Common.h"
#include "Waveguide.h"

#include <array>
#include <numbers>

namespace valis::elements {

class SpringTank final : public MonoElement
{
    // A conjugate pole pair concentrates group delay near the spring's upper
    // resonance. Reversing the denominator gives unity gain on every pass.
    struct Path
    {
        waveguide::Delay line;
        struct State { float z1 = 0, z2 = 0; };
        std::array<State, 18> stages{};

        float travel(float x, float length, float a1, float a2) noexcept
        {
            line.setDelay(length);
            x = line.tick(x);
            for (auto& s : stages)
            {
                const float y = a2 * x + s.z1;
                s.z1 = a1 * (x - y) + s.z2;
                s.z2 = x - a2 * y;
                x = y;
            }
            return x;
        }

        void clear()
        {
            line.clear();
            stages = {};
        }
    };

    struct Spring
    {
        Path forward, backward;
        waveguide::Loss loss;
        float length = 0, a1 = 0, a2 = 0, reflected = 0;
    };

    std::array<Spring, 3> springs;
    int sizeIndex = -1, feedbackIndex = -1, dampingIndex = -1;
    Smoothed size, feedback;
    float glide = 0;

    void cacheIndices(const ElementType& type) override
    {
        sizeIndex = controlIndex(type, "size");
        feedbackIndex = controlIndex(type, "feedback");
        dampingIndex = controlIndex(type, "damping");
        glide = timeToCoeff(60, sampleRate);

        // Near whole samples at 44.1 kHz too, to minimise interpolation loss.
        constexpr int lengths[] = {1428, 1735, 2006};
        constexpr double resonance[] = {3350, 3780, 3050};
        const double turn = 2 * std::numbers::pi / sampleRate;
        const double radius = std::exp(-turn * 340);
        for (std::size_t i = 0; i < springs.size(); ++i)
        {
            auto& s = springs[i];
            s.length = static_cast<float>(sampleRate * lengths[i] / waveguide::kDesignRate);
            const auto capacity = static_cast<std::size_t>(1.6f * s.length) + 4;
            s.forward.line.prepare(capacity);
            s.backward.line.prepare(capacity);
            s.a1 = static_cast<float>(-2 * radius * std::cos(turn * resonance[i]));
            s.a2 = static_cast<float>(radius * radius);
        }
    }

    void reset() override
    {
        size.reset();
        feedback.reset();
        for (auto& s : springs)
        {
            s.forward.clear();
            s.backward.clear();
            s.loss.clear();
            s.reflected = 0;
        }
    }

    void processMono(const float* in, float* out, int n, const ProcessArgs& args) noexcept override
    {
        const float scale = std::clamp(controlAt(args, sizeIndex, 1), 0.5f, 1.6f);
        const float gain = std::clamp(controlAt(args, feedbackIndex, 0.82f), 0.0f, 0.94f);
        const float damping = std::clamp(controlAt(args, dampingIndex, 0.4f), 0.0f, 1.0f);
        const float pole = waveguide::poleKeepingLowLoss(0.23f + 0.66f * damping, sampleRate);
        for (auto& s : springs)
            s.loss.setPole(pole);

        for (int i = 0; i < n; ++i)
        {
            const float length = size.step(scale, glide);
            const float reflection = feedback.step(gain, glide);
            // Subtract twice the mean at the common driver. This couples
            // the three returns without increasing their combined energy.
            const float common = (2.0f / 3.0f) * (springs[0].reflected + springs[1].reflected + springs[2].reflected);
            float pickup = 0;
            for (auto& s : springs)
            {
                const float drive = in[i] + reflection * (s.reflected - common);
                const float delay = length * s.length;
                const float wave = s.forward.travel(drive, delay, s.a1, s.a2);
                pickup += wave;
                // The driver reads the reflection on the following sample.
                s.reflected = s.loss.process(s.backward.travel(wave, delay - 1, s.a1, s.a2));
            }
            out[i] = pickup / 3.0f;
        }
    }
};

}  // namespace valis::elements

namespace valis {

void registerSpringTank(ElementRegistry& registry)
{
    registry.add("SpringTank", []() -> std::unique_ptr<DspElement> { return std::make_unique<elements::SpringTank>(); });
}

}  // namespace valis
