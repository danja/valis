// include/valis/Tune.h
//
// Render, measure, keep it if it is better: the loop that turns knobs so that a language model need not. The caller names one
// to three knobs with their limits, and what it wants: an aim from a short list ("less-mud"), or figures with values. The
// loop tries settings inside a fixed budget and returns the best it measured, or the settings it began with if none was better.
//
// It knows nothing of songs or circuits. A caller supplies a function from knob values to figures, so anything that can be
// rendered and measured can be tuned; SongTune.h does it for a mix and OpDispatcher::tuneCircuit for a circuit. A new aim is
// one entry in aims(). It writes nothing: the values are for the caller to apply.

#pragma once

#include "valis/Balance.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace valis {

struct TuneKnob
{
    std::string name;
    double lowest = 0.0, highest = 1.0, start = 0.0;
    double resolution = 0.0;    ///< tried values are rounded to this; 0 for none
    bool logarithmic = false;   ///< swept evenly in the logarithm; `lowest` must then be above 0

    double toUnit(double value) const;
    double toValue(double unit) const;
};

/// One thing asked of a figure.
struct TuneTerm
{
    enum class Kind { near, atLeast, atMost };

    std::string figure;
    Kind kind = Kind::near;
    double value = 0.0;
    double tolerance = 1.0;     ///< a miss smaller than this is a hit
    bool octaves = false;       ///< the miss and the tolerance are in octaves, for a frequency
    bool guard = false;         ///< a limit that a better setting may not break, and not what was asked for
    double weight = 1.0;        ///< under 1 for something merely preferred, which is never counted as a miss

    /// How far off it is, in tolerances; signed for `near`.
    double miss(double measured) const;
};

/// What to do to a sound, in words a musician would use, as a change to one figure.
struct TuneAim
{
    std::string name, meaning, figure;
    double change = 0.0;                ///< added to what the figure is now, or in octaves
    bool octaves = false;
    std::optional<double> atLeast;      ///< in place of a change: a value to reach
};

const std::vector<TuneAim>& tuneAims();
/// "less-mud (the share from 120 to 400 Hz down 2 dB), ..." for messages.
std::string tuneAimList();

/// What is wanted: an aim by name, scaled by `amount` (1 is the aim's own step), or values for figures.
struct TuneWish
{
    std::string aim;
    double amount = 1.0;
    Figures targets;
};

/// The terms for a wish, given the figures as they are. False, with the reason, for an aim that is not in the list, a figure
/// that this sound does not have, or a wish that is empty or both.
bool tuneTerms(const TuneWish& wish, const Figures& now, std::vector<TuneTerm>& terms, std::string& error);

struct TuneOptions
{
    static constexpr std::size_t kMostKnobs = 3;
    static constexpr int kMostTries = 60;
    int tries = 16;             ///< renders at most, the first as things are among them
    double seconds = 0.0;       ///< no try is begun that would be expected to end after this; 0 for no limit
};

struct TuneResult
{
    enum class Outcome { failed, already, met, closer, noBetter };

    Outcome outcome = Outcome::failed;
    std::string error;
    std::vector<TuneKnob> knobs;
    std::vector<double> values;         ///< one for each knob: the best, or where it began
    std::vector<TuneTerm> terms;
    Figures before, after;
    int tries = 0;
    std::string stopped;                ///< why it ended, when that was not that the wish was met

    std::string toJson() const;
};

/// Figures for a setting of the knobs, or nothing with the reason.
using TuneMeasure = std::function<std::optional<Figures>(const std::vector<double>& values, std::string& error)>;

TuneResult tune(const std::vector<TuneKnob>& knobs, const TuneWish& wish, const TuneMeasure& measure, const TuneOptions& options);

/// What tune would do, without a try: the knobs with their limits.
std::string tunePlanJson(const std::vector<TuneKnob>& knobs, const TuneWish& wish, const TuneOptions& options);

/// Splits "NAME" or "NAME LOWEST HIGHEST" and puts the limits on `knob`, which holds the widest allowed ones and the start.
struct TuneKnobText { std::string name; std::optional<double> lowest, highest; };
bool readTuneKnobText(const std::string& text, TuneKnobText& knob, std::string& error);
/// Narrows `knob` to the limits of the text. False if they are the wrong way round, outside what is allowed, or leave out the start.
bool limitTuneKnob(const TuneKnobText& text, double allowedLowest, double allowedHighest, TuneKnob& knob, std::string& error);

} // namespace valis
