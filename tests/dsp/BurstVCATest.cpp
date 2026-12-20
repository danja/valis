// tests/dsp/BurstVCATest.cpp
//
// val:BurstVCA. The input is a constant 1, so the output is the envelope itself. The fixture runs one
// control slice per call, so the test feeds 32 samples at a time and joins them.

#include "valis/DspElement.h"
#include "valis/ElementTestFixture.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace valis;

namespace {

std::vector<float> render(ElementTestFixture& rig, int slices)
{
    std::vector<float> all;
    for (int s = 0; s < slices; ++s)
    {
        const auto out = rig.run(std::vector<float>(32, 1.0f));
        all.insert(all.end(), out.begin(), out.end());
    }
    return all;
}

// Count the strikes as upward jumps larger than half a strike.
int strikes(const std::vector<float>& x)
{
    int n = 0;
    for (std::size_t i = 1; i < x.size(); ++i)
        if (x[i] - x[i - 1] > 0.5f)
            ++n;
    return n;
}

} // namespace

int main()
{
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        ElementTestFixture rig("BurstVCA", rate);
        rig.set("count", 3.0f);
        rig.set("spacing", 10.0f);
        rig.set("tail", 0.45f);
        rig.set("decay", 43.0f);

        // No trigger: silent.
        for (float v : render(rig, 20))
            assert(v == 0.0f);

        // A rise starts the train: the first sample is the top of a strike plus the tail.
        rig.set("trigger", 1.0f);
        const int slices = static_cast<int>(rate * 0.6 / 32.0);
        const auto x = render(rig, slices);
        assert(std::abs(x[0] - 1.45f) < 1.0e-4f);

        // Three strikes (the first starts at sample 0, then two jumps), each 10 ms apart.
        assert(strikes(x) == 2);
        const auto period = static_cast<std::size_t>(std::lround(0.010 * rate));
        assert(x[period] - x[period - 1] > 0.5f);
        assert(x[2 * period] - x[2 * period - 1] > 0.5f);
        assert(x[3 * period] - x[3 * period - 1] < 0.0f);   // no fourth strike

        // After the strikes, only the tail: one time constant later it has fallen by 1/e.
        const auto t1 = 3 * period + static_cast<std::size_t>(0.043 * rate);
        const float expected = 0.45f * std::exp(-static_cast<float>(t1) / static_cast<float>(0.043 * rate));
        assert(std::abs(x[t1] - expected) < 0.01f);

        // Holding the trigger high does not start another train; the end is silent.
        assert(x.back() < 1.0e-5f);
        for (float v : x)
            assert(std::isfinite(v) && v >= 0.0f && v <= 1.46f);

        // A second rise restarts it.
        rig.set("trigger", 0.0f);
        render(rig, 1);
        rig.set("trigger", 1.0f);
        const auto y = render(rig, 4);
        assert(std::abs(y[0] - 1.45f) < 1.0e-4f);

        // A straight ramp (curve 0) is halfway down at the middle of a strike.
        rig.reset();
        rig.set("curve", 0.0f);
        rig.set("tail", 0.0f);
        rig.set("trigger", 0.0f);
        render(rig, 1);
        rig.set("trigger", 1.0f);
        const auto z = render(rig, static_cast<int>(rate * 0.05 / 32.0));
        assert(std::abs(z[period / 2] - 0.5f) < 0.01f);
        assert(strikes(z) == 2);

        // One strike only.
        rig.reset();
        rig.set("count", 1.0f);
        rig.set("trigger", 0.0f);
        render(rig, 1);
        rig.set("trigger", 1.0f);
        assert(strikes(render(rig, static_cast<int>(rate * 0.05 / 32.0))) == 0);
    }

    std::puts("BurstVCATest: ok");
    return 0;
}
