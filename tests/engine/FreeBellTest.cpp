// tests/engine/FreeBellTest.cpp
//
// circuits/free-bell.ttl, the pattern for a struck object played from a keyboard: in tune, longer ringing when lower,
// brighter when struck harder, and still ringing at its own pitch when the next bell is struck.

#include "ExampleRig.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace valis;

namespace {

constexpr double kRate = test::ExampleRig::kRate;

double strength(const std::vector<float>& x, double hz, double from, double to)
{
    double re = 0.0, im = 0.0;
    const auto a = static_cast<std::size_t>(from * kRate), b = static_cast<std::size_t>(to * kRate);
    assert(b <= x.size());
    for (std::size_t n = a; n < b; ++n)
    {
        const double phase = 6.283185307179586 * hz * static_cast<double>(n) / kRate;
        re += x[n] * std::cos(phase);
        im += x[n] * std::sin(phase);
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(b - a);
}

std::vector<float> strike(int key, float velocity = 1.0f)
{
    test::ExampleRig rig("free-bell.ttl");
    for (const float v : rig.render(0.1)) assert(std::abs(v) < 1.0e-6f);
    rig.engine.noteOn(key, velocity);
    auto x = rig.render(0.1);
    rig.engine.noteOff(key);
    const auto rest = rig.render(1.5);
    x.insert(x.end(), rest.begin(), rest.end());
    return x;
}

/// Decibels the prime loses in a second.
double lost(const std::vector<float>& x, double prime)
{
    return 20.0 * std::log10(strength(x, prime, 0.2, 0.4) / strength(x, prime, 1.2, 1.4));
}

} // namespace

int main()
{
    const double prime = 1047.0;
    const auto middle = strike(84), low = strike(72), high = strike(96);
    assert(strength(middle, prime, 0.2, 0.4) > 10.0 * strength(middle, prime * 1.06, 0.2, 0.4));
    assert(strength(low, prime / 2.0, 0.2, 0.4) > 10.0 * strength(low, prime * 0.53, 0.2, 0.4));

    // 60 dB in 2.4 s as written, and an octave changes the time by 2 to the 0.7.
    const double step = std::pow(2.0, 0.7);
    std::printf("  the prime loses %.1f, %.1f and %.1f dB a second at C5, C6 and C7\n", lost(low, prime / 2), lost(middle, prime), lost(high, prime * 2));
    assert(std::abs(lost(middle, prime) - 25.0) < 1.5);
    assert(std::abs(lost(low, prime / 2.0) - 25.0 / step) < 1.5 && std::abs(lost(high, prime * 2.0) - 25.0 * step) < 2.5);

    const auto soft = strike(84, 0.25f);
    const auto bright = [&](const std::vector<float>& x) { return strength(x, 4698.0, 0.0, 0.15) / strength(x, 523.0, 0.0, 0.15); };
    assert(bright(soft) < 0.8 * bright(middle));

    // Neighbouring keys are alike: a strike has no holes in its spectrum for a mode to fall into.
    double before = 0.0;
    for (int key = 72; key <= 80; ++key)
    {
        double square = 0.0;
        for (const float v : strike(key)) square += static_cast<double>(v) * v;
        assert(before == 0.0 || std::abs(10.0 * std::log10(square / before)) < 0.6);
        before = square;
    }

    // One bell goes on at its pitch under the next.
    test::ExampleRig rig("free-bell.ttl");
    rig.engine.noteOn(84, 1.0f);
    auto both = rig.render(0.2);
    rig.engine.noteOn(91, 1.0f);
    const auto rest = rig.render(0.6);
    both.insert(both.end(), rest.begin(), rest.end());
    assert(strength(both, prime, 0.4, 0.7) > 0.7 * strength(middle, prime, 0.4, 0.7));

    std::printf("FreeBellTest passed\n");
    return 0;
}
