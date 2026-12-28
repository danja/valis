// tests/engine/OrganPipeTest.cpp
//
// circuits/wooden-flue-pipe.ttl, the pattern for a held sound that plays chords: every key speaks and is as loud as its
// neighbour, a breath of air comes before the tone, and three keys sound together.

#include "ExampleRig.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace valis;

namespace {

constexpr double kRate = test::ExampleRig::kRate;

std::vector<float> play(const std::vector<int>& keys, double seconds)
{
    test::ExampleRig rig("wooden-flue-pipe.ttl");
    for (const float v : rig.render(0.1)) assert(std::abs(v) < 1.0e-5f);
    for (const int key : keys) rig.engine.noteOn(key, 1.0f);
    return rig.render(seconds);
}

double level(const std::vector<float>& x, double from, double to)
{
    double sum = 0.0;
    const auto a = static_cast<std::size_t>(from * kRate), b = static_cast<std::size_t>(to * kRate);
    assert(b <= x.size());
    for (std::size_t n = a; n < b; ++n) sum += static_cast<double>(x[n]) * x[n];
    return 10.0 * std::log10(sum / static_cast<double>(b - a) + 1.0e-12);
}

double strength(const std::vector<float>& x, double hz)
{
    double re = 0.0, im = 0.0;
    const auto from = static_cast<std::size_t>(0.7 * kRate), to = static_cast<std::size_t>(1.2 * kRate);
    for (std::size_t n = from; n < to; ++n)
    {
        const double w = 0.5 - 0.5 * std::cos(6.283185307179586 * static_cast<double>(n - from) / static_cast<double>(to - from));
        re += w * x[n] * std::cos(6.283185307179586 * hz * static_cast<double>(n) / kRate);
        im += w * x[n] * std::sin(6.283185307179586 * hz * static_cast<double>(n) / kRate);
    }
    return 4.0 * std::sqrt(re * re + im * im) / static_cast<double>(to - from);
}

} // namespace

int main()
{
    double before = 0.0;
    for (const int key : {36, 37, 38, 59, 60, 61, 78, 79, 80})
    {
        const double held = level(play({key}, 1.3), 0.8, 1.2);
        std::printf("  key %d: %.1f dB\n", key, held);
        assert(held > -24.0);
        assert(key == 36 || key == 59 || key == 78 || std::abs(held - before) < 1.5);
        before = held;
    }

    const auto one = play({60}, 1.3);
    const double held = level(one, 0.8, 1.2), start = level(one, 0.0, 0.15);
    assert(start < held - 8.0 && start > held - 16.0);
    assert(level(one, 0.2, 0.25) > held - 2.0);

    const auto chord = play({60, 64, 67}, 1.3);
    for (const double hz : {261.6, 329.6, 392.0})
        assert(strength(chord, hz) > 10.0 * strength(chord, hz * 1.09));
    assert(std::abs(*std::max_element(chord.begin(), chord.end())) < 0.96f);

    std::printf("OrganPipeTest passed\n");
    return 0;
}
