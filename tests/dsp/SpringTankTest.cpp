// tests/dsp/SpringTankTest.cpp

#include "valis/ElementTestFixture.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

using namespace valis;

namespace {

// Send a short, windowed tone so the arrival time of each band can be measured.
struct Response
{
    double energy = 0, centre = 0, tail = 0;
};

Response burst(int rate, double hz, float size, float feedback, float damping)
{
    ElementTestFixture rig("SpringTank", rate);
    rig.set("size", size);
    rig.set("feedback", feedback);
    rig.set("damping", damping);
    Response result;
    const int count = feedback == 0 ? rate / 6 : rate;
    for (int start = 0; start < count; start += 512)
    {
        std::vector<float> input(512);
        for (int i = 0; i < 512; ++i)
        {
            const double t = double(start + i) / rate;
            if (t < 0.01)
                input[i] = static_cast<float>(std::sin(2 * std::numbers::pi * hz * t)
                           * (1 - std::cos(200 * std::numbers::pi * t)) * 0.5);
        }
        const auto output = rig.run(input);
        for (std::size_t i = 0; i < output.size(); ++i)
        {
            const double t = (static_cast<double>(start) + static_cast<double>(i)) / rate;
            const double power = output[i] * output[i] / static_cast<double>(rate);
            assert(std::isfinite(power));
            result.energy += power;
            result.centre += power * t;
            if (t > 0.35)
                result.tail += power;
        }
    }
    assert(result.energy > 0);
    result.centre /= result.energy;
    return result;
}

void checkDispersion(int rate)
{
    const auto bass = burst(rate, 500, 1, 0, 0);
    const auto treble = burst(rate, 3300, 1, 0, 0);
    const auto small = burst(rate, 500, 0.5f, 0, 0);
    std::printf("%d Hz: bass %.3f ms, treble %.3f ms, energies %.7f %.7f\n",
                rate, 1000 * bass.centre, 1000 * treble.centre, bass.energy, treble.energy);
    assert(bass.centre > 0.040 && bass.centre < 0.042);
    assert(treble.centre > bass.centre + 0.008);
    assert(small.centre < bass.centre - 0.016);
    assert(bass.energy > 0.00055 && bass.energy < 0.00070);
    assert(treble.energy > 0.0004 && treble.energy < 0.00085);
}

}  // namespace

int main()
{
    for (int rate : {44100, 48000, 96000, 192000})
        checkDispersion(rate);

    const auto bright = burst(48000, 3000, 1, 0.94f, 0);
    const auto dark = burst(48000, 3000, 1, 0.94f, 1);
    const auto shortTail = burst(48000, 3000, 1, 0.4f, 0);
    assert(bright.tail > 50 * dark.tail);
    assert(bright.tail > 10 * shortTail.tail);
    assert(bright.energy < 0.01);
}
