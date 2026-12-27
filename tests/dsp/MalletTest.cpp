// tests/dsp/MalletTest.cpp
//
// val:Mallet: a strike is one smooth push whose samples add up to the velocity at any contact time and any rate, so a
// bank struck by it plays the gains it was given; and it happens once for each note, wherever the blocks fall.

#include "valis/DspElement.h"
#include "valis/ElementTestFixture.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace valis;

namespace {

std::vector<float> strike(ElementTestFixture& rig, int note, float velocity, int samples, int block = 512)
{
    std::vector<float> all;
    rig.setNote(note, velocity, true);
    while (static_cast<int>(all.size()) < samples)
    {
        const auto out = rig.run(std::vector<float>(static_cast<std::size_t>(std::min(block, samples - static_cast<int>(all.size()))), 0.0f));
        all.insert(all.end(), out.begin(), out.end());
    }
    return all;
}

double sum(const std::vector<float>& x)
{
    double s = 0.0;
    for (const float v : x) s += static_cast<double>(v);
    return s;
}

double strength(const std::vector<float>& x, double hz, double rate)
{
    double re = 0.0, im = 0.0;
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        re += x[n] * std::cos(6.283185307179586 * hz * static_cast<double>(n) / rate);
        im += x[n] * std::sin(6.283185307179586 * hz * static_cast<double>(n) / rate);
    }
    return std::sqrt(re * re + im * im);
}

void testAStrikeAddsUpToTheVelocity()
{
    for (const double rate : {44100.0, 48000.0, 96000.0, 192000.0})
        for (const float contact : {0.02f, 0.03f, 0.05f, 0.1f, 0.37f, 3.0f, 20.0f})
        {
            ElementTestFixture rig("Mallet", rate);
            rig.set("contact", contact);
            const auto x = strike(rig, 60, 0.6f, 8192);
            assert(std::abs(sum(x) - 0.6) < 0.004);
            assert(*std::min_element(x.begin(), x.end()) >= 0.0f);
        }
}

void testAShortContactIsBrightAndEven()
{
    const auto at = [](float contact, double hz)
    {
        ElementTestFixture rig("Mallet");
        rig.set("contact", contact);
        return 20.0 * std::log10(strength(strike(rig, 60, 1.0f, 4096), hz, 48000.0));
    };
    assert(std::abs(at(0.1f, 100.0)) < 0.1 && std::abs(at(0.1f, 10000.0) + 6.0) < 1.0);
    assert(std::abs(at(1.0f, 1000.0) + 6.0) < 0.3 && at(1.0f, 5000.0) < -30.0);
    for (double hz = 100.0; hz < 5000.0; hz *= 1.06)                  // no holes for a mode to fall into
        assert(at(0.1f, hz) > -2.0);
}

void testASofterStrikeIsDarker()
{
    const auto tilt = [](float velocity, float touch)
    {
        ElementTestFixture rig("Mallet");
        rig.set("contact", 0.2f);
        rig.set("touch", touch);
        const auto x = strike(rig, 60, velocity, 4096);
        return strength(x, 4000.0, 48000.0) / strength(x, 100.0, 48000.0);
    };
    assert(tilt(0.25f, 0.5f) < 0.75 * tilt(1.0f, 0.5f));
    assert(std::abs(tilt(0.25f, 0.0f) - tilt(1.0f, 0.0f)) < 0.001);
}

void testOneStrikeForEachNote()
{
    ElementTestFixture rig("Mallet");
    rig.set("contact", 5.0f);
    rig.setNote(60, 1.0f, false);
    assert(sum(rig.run(std::vector<float>(512, 0.0f))) == 0.0);
    const auto small = strike(rig, 60, 1.0f, 2000, 37);                // the push runs over many blocks
    assert(std::abs(sum(small) - 1.0) < 0.004);
    ElementTestFixture whole("Mallet");
    whole.set("contact", 5.0f);
    const auto big = strike(whole, 60, 1.0f, 2000, 2000);
    for (std::size_t i = 0; i < big.size(); ++i) assert(std::abs(small[i] - big[i]) < 1.0e-9f);

    assert(sum(strike(rig, 60, 1.0f, 2000)) == 0.0);                   // still held
    assert(std::abs(sum(strike(rig, 64, 1.0f, 2000)) - 1.0) < 0.004);  // another key while the first is held
    rig.setNote(64, 0.0f, false);
    assert(sum(rig.run(std::vector<float>(512, 0.0f))) == 0.0);        // letting go is not a strike
    assert(std::abs(sum(strike(rig, 64, 0.5f, 2000)) - 0.5) < 0.004);
}

void testTheTriggerOverridesTheNote()
{
    ElementTestFixture rig("Mallet");
    rig.set("trigger", 0.0f);
    assert(sum(strike(rig, 60, 1.0f, 1000)) == 0.0);
    rig.set("trigger", 1.0f);
    rig.set("velocity", 0.3f);
    assert(std::abs(sum(strike(rig, 60, 1.0f, 1000)) - 0.3) < 0.004);
    assert(sum(strike(rig, 72, 1.0f, 1000)) == 0.0);                   // a new key does not strike when a trigger is wired
}

} // namespace

int main()
{
    testAStrikeAddsUpToTheVelocity();
    testAShortContactIsBrightAndEven();
    testASofterStrikeIsDarker();
    testOneStrikeForEachNote();
    testTheTriggerOverridesTheNote();
    std::printf("MalletTest passed\n");
    return 0;
}
