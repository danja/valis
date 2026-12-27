// tests/dsp/PartialsTest.cpp
//
// val:Partials: which call a key plays, and what its controls do. The traces here are written by hand, a plain sine a call.

#include "valis/ElementTestFixture.h"

#include <juce_core/juce_core.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace valis;

namespace {

std::string writeTrace(const juce::String& text)
{
    static const juce::TemporaryFile temporary(".partials");          // gone when the test ends
    const auto& file = temporary.getFile();
    const bool written = file.replaceWithText(text);
    assert(written);
    return file.getFullPathName().toStdString();
}

/// A quarter second a call: 1000 Hz on key 60, and on key 62 1500 and 2000 Hz in turn.
const char* const kThree = "call 60 0.25 a\np 0 0.0:1000:0.5 0.25:1000:0.5\ncall 62 0.25 b\np 0 0.0:1500:0.5 0.25:1500:0.5\ncall 62 0.25 c\np 0 0.0:2000:0.5 0.25:2000:0.5\n";

struct Rig : ElementTestFixture
{
    explicit Rig(const juce::String& text = kThree) : ElementTestFixture("Partials", 48000.0)
    {
        std::string error;
        const bool ok = element->setOption("file", writeTrace(text), error);
        assert(ok);
        set("vary", 0.0f);
    }
    std::vector<float> play(double seconds)
    {
        std::vector<float> out;
        for (int n = 0; n < static_cast<int>(seconds * 48000.0); n += 32)
        {
            const auto slice = run(std::vector<float>(32, 0.0f));
            out.insert(out.end(), slice.begin(), slice.end());
        }
        return out;
    }
    std::vector<float> press(int note, double seconds, float velocity = 1.0f)
    {
        setNote(note, velocity, false);
        play(0.002);
        setNote(note, velocity, true);
        return play(seconds);
    }
};

double pitchOf(const std::vector<float>& x)      // over the first 0.2 s
{
    int up = 0;
    for (std::size_t n = 1; n < 9600; ++n) up += x[n - 1] < 0.0f && x[n] >= 0.0f;
    return up * 5.0;
}

double rms(const std::vector<float>& x, double from, double to)
{
    double sum = 0.0;
    const auto a = static_cast<std::size_t>(from * 48000.0), b = static_cast<std::size_t>(to * 48000.0);
    for (std::size_t n = a; n < b; ++n) sum += static_cast<double>(x[n]) * x[n];
    return std::sqrt(sum / static_cast<double>(b - a));
}

bool near(double a, double b, double by) { return std::abs(a - b) <= by; }

} // namespace

int main()
{
    {
        Rig rig;
        assert(rms(rig.play(0.1), 0.0, 0.1) == 0.0);                     // silent until played
        const auto one = rig.press(60, 0.5);
        assert(near(pitchOf(one), 1000.0, 5.0) && near(rms(one, 0.05, 0.2), 0.3535, 0.01));
        assert(rms(one, 0.26, 0.5) == 0.0);                             // over, though the key is held
        assert(near(pitchOf(rig.press(62, 0.5)), 1500.0, 5.0));         // two calls on a key take turns
        assert(near(pitchOf(rig.press(62, 0.5)), 2000.0, 5.0));
        assert(near(pitchOf(rig.press(62, 0.5)), 1500.0, 5.0));
        assert(near(pitchOf(rig.press(48, 0.5)), 500.0, 5.0));          // the nearest call, moved to the key
        rig.set("keytrack", 0.0f);
        assert(rms(rig.press(48, 0.3), 0.0, 0.3) == 0.0);
        rig.set("tune", 12.0f);
        assert(near(pitchOf(rig.press(60, 0.5)), 2000.0, 5.0));
        rig.set("tune", 0.0f);
        rig.set("speed", 0.5f);
        const auto slow = rig.press(60, 0.8);
        assert(near(pitchOf(slow), 1000.0, 5.0) && rms(slow, 0.4, 0.49) > 0.3 && rms(slow, 0.52, 0.8) == 0.0);
    }
    {
        Rig rig;                                                        // softly: quieter, and by more than half at half velocity
        const auto loud = rig.press(60, 0.3), soft = rig.press(60, 0.3, 0.5f);
        assert(near(rms(soft, 0.05, 0.2) / rms(loud, 0.05, 0.2), 0.5, 0.12));
        rig.set("velocity", 0.0f);
        assert(near(rms(rig.press(60, 0.3, 0.2f), 0.05, 0.2), rms(loud, 0.05, 0.2), 0.001));
    }
    {
        Rig rig("call 60 0.25 a\np 0 0.0:6000:0.5 0.25:6000:0.5\n");  // and duller: an upper partial loses more than a low one
        const auto loud = rig.press(60, 0.3), soft = rig.press(60, 0.3, 0.5f);
        assert(near(rms(soft, 0.05, 0.2) / rms(loud, 0.05, 0.2), 0.5 * std::pow(10.0, -4.0 / 20.0), 0.02));
        rig.set("brightness", -6.0f);                                   // two octaves over 1500 Hz
        assert(near(rms(rig.press(60, 0.3), 0.05, 0.2) / rms(loud, 0.05, 0.2), 0.25, 0.01));
    }
    {
        Rig rig;                                                        // letting go: to the end, or a fade
        rig.press(60, 0.05);
        rig.setNote(60, 1.0f, false);
        assert(rms(rig.play(0.1), 0.05, 0.1) > 0.3);
        rig.play(0.5);
        rig.set("oneshot", 0.0f);
        rig.press(60, 0.05);
        rig.setNote(60, 1.0f, false);
        const auto tail = rig.play(0.1);
        assert(rms(tail, 0.0, 0.02) > 0.2 && rms(tail, 0.065, 0.1) == 0.0);
    }
    {
        Rig rig;                                                        // held and repeating, with a rest between
        rig.set("repeat", 1.0f);
        rig.set("gap", 100.0f);
        const auto held = rig.press(60, 1.0);
        assert(rms(held, 0.27, 0.34) == 0.0 && rms(held, 0.37, 0.55) > 0.3 && rms(held, 0.62, 0.69) == 0.0 && rms(held, 0.72, 0.9) > 0.3);
        rig.setNote(60, 1.0f, false);
        rig.play(0.3);
        assert(rms(rig.play(0.5), 0.0, 0.5) == 0.0);
    }
    {
        Rig rig;                                                        // one throat: the second note ends the first
        rig.set("keytrack", 0.0f);
        const auto together = [&](float mono)
        {
            rig.set("mono", mono);
            rig.press(60, 0.05);
            rig.setNote(62, 1.0f, true);
            const auto x = rig.play(0.15);
            rig.setNote(62, 1.0f, false);
            rig.play(0.5);
            return rms(x, 0.02, 0.15);
        };
        assert(near(together(1.0f), 0.3535, 0.01));
        assert(near(together(0.0f), 0.5, 0.02));                        // two sines of that level
    }
    {
        // Varied, no two are alike; the same seed gives the same run of them, and another seed another.
        const auto run = [](float seed)
        {
            Rig rig;
            rig.set("vary", 1.0f);
            rig.set("seed", seed);
            const auto a = rig.press(60, 0.4), b = rig.press(60, 0.4);
            assert(a != b);
            assert(near(pitchOf(a), 1000.0, 60.0) && near(pitchOf(b), 1000.0, 60.0));
            return a;
        };
        assert(run(1.0f) == run(1.0f));
        assert(run(1.0f) != run(2.0f));
    }
    {
        ElementTestFixture rig("Partials", 48000.0);
        std::string error;
        assert(! rig.element->setOption("file", "/no/such/file.partials", error) && error.find("no such trace") == 0);
        const auto bad = writeTrace("call 60 0.2 a\np 0 rubbish\n");
        const bool refused = ! rig.element->setOption("file", bad, error);
        assert(refused && error.find("line 2") != std::string::npos);
    }
    std::printf("PartialsTest passed\n");
    return 0;
}
