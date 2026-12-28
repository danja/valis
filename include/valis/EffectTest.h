// include/valis/EffectTest.h
//
// What an effect does to signals made for the purpose. Music through an effect shows that something happened; a click
// shows when each echo comes and how loud and bright it is, steady noise shows the frequency response and how the delay
// moves, tones at five levels show compression and distortion, and silence shows the effect's own noise.
//
// The effect is a function from an input to its output, starting afresh at every call, so that this file knows nothing of
// circuits and can be tested with effects whose answers are known. It allocates: offline only.

#pragma once

#include "valis/AudioFile.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace valis {

using EffectRun = std::function<StereoAudio(const std::vector<float>& input)>;

/// `levelDb` is over the whole band, where a dark echo of a white click is quiet; `bodyDb` is from 200 Hz to 2 kHz, nearer
/// to what an ear makes of a voice or a guitar.
struct EffectEcho  { double ms = 0.0, levelDb = 0.0, bodyDb = 0.0, centroidHz = 0.0; };
struct EffectBand  { double hz = 0.0, db = 0.0; };
struct EffectLevel { double inDb = 0.0, gainDb = 0.0, distortionPercent = 0.0; int strongestHarmonic = 0; };

struct EffectReport
{
    bool   silent = false;              ///< nothing came out for any signal
    bool   ignoresInput = false;        ///< the output is the same whatever goes in
    long   nonFinite = 0;
    double peakDb = -120.0;             ///< the highest peak of any signal
    double noiseDb = -120.0;            ///< rms with silence going in

    bool   dry = false;                 ///< the input comes straight through
    double dryDb = 0.0;                 ///< its gain, below about 3 kHz
    double dryResidualDb = 0.0;         ///< what is left in those 5 ms after the input is taken away, against the input

    int    dryLate = 0;                 ///< how many samples late it is, up to 48

    std::vector<EffectEcho> echoes;     ///< separate repeats of the click, the dry sound not among them; level against the input
    double spacingMs = 0.0, dropDb = 0.0;   ///< of the echoes, when there are two or more: the median gap, the mean fall
    bool   tail = false;                ///< something goes on after the dry sound
    double tailDb = -120.0;             ///< its energy against the click's
    double decaySeconds = 0.0;          ///< the time it would take to fall 60 dB; 0 when it did not fall 25 dB in the time given

    std::vector<EffectBand> response;   ///< in third octaves, 40 Hz to 16 kHz
    bool   stereo = false;
    double widthDb = -120.0;            ///< the side level against the mid level

    bool   delayFound = false;          ///< a delayed copy could be followed in steady noise
    double delayMs = 0.0, wobbleCents = 0.0, wobbleMs = 0.0, wobbleHz = 0.0;   ///< pitch either way, delay either way, rate (0: no single rate)

    std::vector<EffectLevel> levels;    ///< a 997 Hz tone, quiet to loud
    double tremoloDb = 0.0, tremoloHz = 0.0;    ///< how far the level of a steady tone moves, loudest to quietest
    double attackMs = 0.0, releaseMs = 0.0;     ///< the time for 63% of the change in gain, in dB, when the level jumps 24 dB up and back; 0 where the gain does not follow it

    /// The figures by name, for setting two reports side by side. A figure that was not found is absent.
    std::map<std::string, double> figures() const;
    std::vector<std::string> remarks() const;
    std::string toJson() const;
};

/// `seconds` is how long to listen after the click, 1 to 20.
EffectReport testEffect(const EffectRun& run, double seconds = 4.0);

/// What differs enough between two reports to be a change and not a rounding: name, then the new value.
std::map<std::string, double> changedFigures(const EffectReport& from, const EffectReport& to);

} // namespace valis
