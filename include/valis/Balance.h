// include/valis/Balance.h
//
// A sound in thirteen figures: few enough for a small language model to hold, and none that rewards playing louder except
// the two that are loudness. Five bands are given as shares of the whole, so a level change moves none of them, beside
// brightness, dynamics and stereo. Two sounds, or one sound before and after a change, are set side by side by name.
//
// The choice of figures follows advice from the author of Stainless REAPER MCP (https://github.com/stan220/stainless-reaper-mcp).
// Every frame of the signal is read, between 20 Hz and 20 kHz. Pure arithmetic; it allocates.

#pragma once

#include "valis/Loudness.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace valis {

using Figures = std::map<std::string, double>;

struct Balance
{
    static constexpr std::size_t kZones = 5;

    bool silent = false;                ///< nothing to measure; the figures are then empty
    bool stereo = false;                ///< two channels were given
    LoudnessReport loudness;
    double plrDb = 0.0;                 ///< true peak less integrated loudness: how far the transients stand out
    std::array<double, kZones> zoneDb{};///< each band's power against the whole; see zoneName
    double centroidHz = 0.0;            ///< the spectrum's centre of mass
    double correlation = 1.0;           ///< of left and right
    bool   lowFound = false;            ///< there is enough below 120 Hz to say anything of it
    double lowCorrelation = 1.0;        ///< of left and right below 120 Hz: low is bass that thins in mono
    double widthDb = -60.0;             ///< side against mid, never under -60

    /// The figures by name. One that does not apply (stereo ones for one channel) is absent.
    Figures figures() const;
    /// What a reader should notice, in words; often nothing.
    std::vector<std::string> remarks() const;
    std::string toJson() const;
};

/// `right` may be empty. Give the loudness if it has been measured already.
Balance measureBalance(const std::vector<float>& left, const std::vector<float>& right, double sampleRate,
                       const LoudnessReport* loudness = nullptr);

/// The names of the figures in the order they are written, and what each is, for messages.
const std::vector<std::pair<std::string, std::string>>& balanceFigureNames();

/// Figures as a JSON object, rounded to be read, in the order of balanceFigureNames() and then by name.
std::string figuresToJson(const Figures& figures);

/// `b` less `a` for each figure both have.
Figures figureChanges(const Figures& a, const Figures& b);

} // namespace valis
