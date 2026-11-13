// tests/engine/AudienceTest.cpp
//
// circuits/audience.ttl: a MIDI-pitched vocal ensemble with velocity and four controllers.

#include "ExampleRig.h"

#include "valis/ElementTestFixture.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <utility>
#include <vector>

using valis::test::ExampleRig;

namespace {

constexpr double kRate = ExampleRig::kRate;
const char* kFile = "audience.ttl";

std::vector<float> play(ExampleRig& rig, int note, float velocity, double seconds = 0.5)
{
    rig.engine.noteOn(note, velocity);
    auto out = rig.render(seconds);
    for (const float sample : out)
        assert(std::isfinite(sample));
    return out;
}

std::vector<float> tail(const std::vector<float>& samples, double seconds = 0.1)
{
    return {samples.begin() + static_cast<std::ptrdiff_t>(seconds * kRate), samples.end()};
}

double rmsDb(const std::vector<float>& samples)
{
    double sum = 0.0;
    for (const float sample : samples)
        sum += static_cast<double>(sample) * sample;
    return 10.0 * std::log10(sum / static_cast<double>(std::max<std::size_t>(1, samples.size())) + 1e-20);
}

double bandEnergy(const std::vector<float>& samples, double low, double high)
{
    const std::vector<float> window(samples.end() - 16384, samples.end());
    const auto bins = valis::ElementTestFixture::computeSpectrum(window, 14);
    double energy = 0.0;
    for (std::size_t bin = 1; bin < bins.size(); ++bin)
    {
        const double frequency = static_cast<double>(bin) * kRate / 16384.0;
        if (frequency >= low && frequency < high)
            energy += static_cast<double>(bins[bin]) * bins[bin];
    }
    return energy;
}

double peakNear(const std::vector<float>& samples, double frequency)
{
    constexpr std::size_t fftSize = 32768;
    const std::vector<float> window(samples.end() - static_cast<std::ptrdiff_t>(fftSize), samples.end());
    const auto bins = valis::ElementTestFixture::computeSpectrum(window, 15);
    const auto low = static_cast<std::size_t>(frequency * 0.97 * fftSize / kRate);
    const auto high = static_cast<std::size_t>(frequency * 1.03 * fftSize / kRate);
    const auto peak = std::max_element(bins.begin() + static_cast<std::ptrdiff_t>(low),
                                       bins.begin() + static_cast<std::ptrdiff_t>(high + 1));
    return static_cast<double>(std::distance(bins.begin(), peak)) * kRate / fftSize;
}

double differenceRatio(const std::vector<float>& a, const std::vector<float>& b)
{
    double difference = 0.0;
    double reference = 0.0;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i)
    {
        const double d = static_cast<double>(a[i]) - b[i];
        difference += d * d;
        reference += static_cast<double>(a[i]) * a[i];
    }
    return std::sqrt(difference / std::max(reference, 1e-20));
}

}  // namespace

int main()
{
    ExampleRig rig(kFile);
    for (int controller = 1; controller <= 4; ++controller)
        rig.engine.setController(controller, 0.0f);

    {
        const auto silence = rig.render(0.3);
        assert(rmsDb(silence) < -100.0);
    }

    const auto base = tail(play(rig, 60, 0.75, 0.9));
    assert(rmsDb(base) > -45.0 && rmsDb(base) < -3.0);
    const double pitch = peakNear(base, 261.63);
    std::printf("  C4 peak: %.1f Hz\n", pitch);
    assert(std::abs(pitch / 261.63 - 1.0) < 0.01);

    ExampleRig softRig(kFile);
    const auto soft = tail(play(softRig, 60, 0.15));
    ExampleRig hardRig(kFile);
    const auto hard = tail(play(hardRig, 60, 0.95));
    assert(rmsDb(hard) > rmsDb(soft) + 3.0);

    rig.engine.setController(1, 1.0f);
    const auto cc1 = tail(rig.render(0.5));
    rig.engine.setController(1, 0.0f);
    rig.engine.setController(2, 1.0f);
    const auto cc2 = tail(rig.render(0.9));
    rig.engine.setController(2, 0.0f);
    rig.engine.setController(3, 1.0f);
    const auto cc3 = tail(rig.render(0.5));
    rig.engine.setController(3, 0.0f);
    rig.engine.setController(4, 1.0f);
    const auto cc4 = tail(rig.render(0.5));
    assert(differenceRatio(base, cc1) > 0.02);
    assert(differenceRatio(base, cc2) > 0.02);
    assert(differenceRatio(base, cc3) > 0.02);
    assert(differenceRatio(base, cc4) > 0.02);
    const double shoutedPitch = peakNear(cc2, 261.63 * 1.05);
    assert(shoutedPitch > pitch * 1.03);

    const double vowelClosed = bandEnergy(base, 600.0, 1000.0) / bandEnergy(base, 200.0, 500.0);
    const double vowelOpen = bandEnergy(cc3, 600.0, 1000.0) / bandEnergy(cc3, 200.0, 500.0);
    assert(vowelOpen > vowelClosed * 1.2);

    rig.engine.noteOff(60);
    rig.render(0.7);
    rig.engine.noteOn(64, 0.8f);
    const auto second = rig.render(0.5);
    assert(rmsDb(second) > -45.0);

    std::puts("Audience ok");
    return 0;
}
