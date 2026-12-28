// tests/ops/KeyPitchTest.cpp
//
// findWrongNotes: a key in its second mode is found, and nothing is said of a transposed instrument, a bell, or an
// estimator that took a strong harmonic for the note.

#include "valis/KeyPitch.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace valis;

namespace {

constexpr double kRate = 48000.0;

double hz(double note) { return 440.0 * std::exp2((note - 69.0) / 12.0); }

/// Harmonics of `f0` at the given levels, a second long.
std::vector<float> tone(double f0, const std::vector<double>& levels)
{
    std::vector<float> out(static_cast<std::size_t>(kRate));
    for (std::size_t i = 0; i < out.size(); ++i)
        for (std::size_t h = 0; h < levels.size(); ++h)
            out[i] += static_cast<float>(0.2 * levels[h] * std::sin(2.0 * 3.14159265358979 * f0 * static_cast<double>(h + 1) * static_cast<double>(i) / kRate));
    return out;
}

struct Set
{
    std::vector<std::vector<float>> sounds;
    std::vector<KeyHeard> keys;

    /// `offset` in semitones from key to pitch, ten keys from C4.
    explicit Set(double offset = 0.0)
    {
        sounds.reserve(10);
        for (int k = 60; k < 70; ++k)
        {
            sounds.push_back(tone(hz(k + offset), {1.0, 0.5, 0.3, 0.2, 0.1, 0.1}));
            keys.push_back({k, hz(k + offset), &sounds.back()});
        }
    }
    void change(std::size_t i, double heardHz, std::vector<float> sound)
    {
        sounds[i] = std::move(sound);
        keys[i].hz = heardHz;
    }
    std::vector<WrongNote> wrong() const { return findWrongNotes(keys, kRate); }
};

void testAKeyInAnotherMode()
{
    Set octave;
    octave.change(3, hz(75), tone(hz(75), {1.0, 0.5, 0.3}));
    octave.change(7, hz(67 + 19.02), tone(hz(67 + 19.02), {1.0, 0.5}));
    const auto found = octave.wrong();
    assert(found.size() == 2);
    assert(found[0].index == 3 && found[0].expected == 63);
    assert(found[1].index == 7 && found[1].expected == 67);

    Set below;
    below.change(2, hz(50), tone(hz(50), {1.0, 0.5, 0.3, 0.2}));
    assert(below.wrong().size() == 1);

    Set stuck;   // not a whole multiple
    stuck.change(9, hz(66), tone(hz(66), {1.0}));
    assert(stuck.wrong().size() == 1 && stuck.wrong()[0].expected == 69);
}

void testASlipOfTheEstimator()
{
    Set strongSecond;
    strongSecond.change(3, hz(75), tone(hz(63), {0.4, 1.0, 0.3, 0.4}));    // the fundamental is there
    strongSecond.change(5, hz(53), tone(hz(65), {1.0, 0.5, 0.3}));         // and here nothing lies below it
    assert(strongSecond.wrong().empty());
}

void testNothingToSay()
{
    assert(Set().wrong().empty());
    assert(Set(7.0).wrong().empty());      // all transposed alike
    assert(Set(-12.3).wrong().empty());

    Set transposed(7.0);
    transposed.change(4, hz(64 + 19), tone(hz(64 + 19), {1.0, 0.5}));
    assert(transposed.wrong().size() == 1 && transposed.wrong()[0].expected == 71);

    Set bell;   // each key on an interval of its own
    for (std::size_t i = 0; i < 10; ++i)
        bell.change(i, hz(55.0 + 3.7 * static_cast<double>(i % 4)), tone(hz(55.0 + 3.7 * static_cast<double>(i % 4)), {1.0}));
    assert(bell.wrong().empty());

    Set mostlyUnpitched;
    for (std::size_t i = 0; i < 4; ++i)
        mostlyUnpitched.keys[i].hz = 0.0;
    mostlyUnpitched.change(8, hz(80), tone(hz(80), {1.0}));
    assert(mostlyUnpitched.wrong().empty());

    Set few;
    few.change(1, hz(73), tone(hz(73), {1.0}));
    few.keys.resize(4);
    assert(few.wrong().empty());
    assert(findWrongNotes({}, kRate).empty());
}

} // namespace

int main()
{
    testAKeyInAnotherMode();
    testASlipOfTheEstimator();
    testNothingToSay();
    std::printf("KeyPitchTest passed\n");
    return 0;
}
