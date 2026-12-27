// tests/engine/MagpieTest.cpp
//
// circuits/australian-magpie.ttl, played through the engine as the plugin would: silent until played, a call on every
// key the header names, sounding where a magpie sings, ended when its call is over, and never twice quite the same.

#include "ExampleRig.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace valis;

namespace {

double power(const std::vector<float>& x, double from, double to)
{
    double sum = 0.0;
    const auto a = static_cast<std::size_t>(from * test::ExampleRig::kRate), b = std::min(x.size(), static_cast<std::size_t>(to * test::ExampleRig::kRate));
    assert(b > a);
    for (std::size_t n = a; n < b; ++n) sum += static_cast<double>(x[n]) * x[n];
    return sum / static_cast<double>(b - a);
}

/// The mean frequency, from the power of the slope: enough to tell a whistle from a rumble or a hiss.
double middleHz(const std::vector<float>& x)
{
    double level = 0.0, slope = 0.0;
    for (std::size_t n = 1; n < x.size(); ++n)
    {
        level += static_cast<double>(x[n]) * x[n];
        slope += std::pow(static_cast<double>(x[n]) - x[n - 1], 2.0);
    }
    return std::asin(std::min(1.0, std::sqrt(slope / level) / 2.0)) * test::ExampleRig::kRate / 3.14159265358979;
}

} // namespace

int main()
{
    test::ExampleRig rig("australian-magpie.ttl");
    for (const float x : rig.render(0.3)) assert(x == 0.0f);

    const auto play = [&](int key, double seconds)
    {
        rig.engine.noteOn(key, 100.0f / 127.0f);
        auto x = rig.render(0.1);
        rig.engine.noteOff(key);                                         // a call goes on to its end
        const auto rest = rig.render(seconds - 0.1);
        x.insert(x.end(), rest.begin(), rest.end());
        return x;
    };
    std::vector<float> last;
    for (int key = 60; key <= 67; ++key)
    {
        const auto x = play(key, 8.0);
        float peak = 0.0f;
        for (const float v : x) { assert(std::isfinite(v)); peak = std::max(peak, std::abs(v)); }
        const double hertz = middleHz(x);
        std::printf("  key %d: peak %.2f, about %.0f Hz\n", key, static_cast<double>(peak), hertz);
        assert(peak > 0.1f && peak < 1.0f);
        assert(hertz > 700.0 && hertz < 4500.0);
        assert(power(x, 1.0, 2.0) > 1.0e-5);                             // long after the key was let go
        assert(power(x, 7.8, 7.98) < 1.0e-6);                            // and over by now
        assert(x != last);
        last = x;
    }
    const auto again = play(67, 8.0);
    double apart = 0.0;
    for (std::size_t n = 0; n < again.size(); ++n) apart += std::pow(static_cast<double>(again[n]) - last[n], 2.0);
    assert(apart / static_cast<double>(again.size()) > 0.1 * power(last, 0.0, 7.98));

    std::printf("MagpieTest passed\n");
    return 0;
}
