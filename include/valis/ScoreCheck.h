// include/valis/ScoreCheck.h
//
// What is probably a slip in a score that reads without a fault: a lane with no hits, a pattern played twice at once, a tune with hardly any notes,
// a tune's note that clashes with the chord under it, a part outside the range of its instrument.
// Each is a warning and never a refusal, since a score may mean it. Reads the score only.
#pragma once

#include "valis/Score.h"
#include "valis/Song.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace valis {

/// The keys to which a circuit gives a sound of their own, from its text: a drum's `val:note`, or a sample laid on one `key=`. Such a key is a choice of
/// sound and not a pitch.
std::set<int> soundKeys(const std::string& circuit);

/// The keys between which a circuit stands for the instrument it imitates, from its val:lowestKey and val:highestKey.
struct KeyRange
{
    int lowest = 0, highest = 127;
};

/// The range a circuit's text states, or nothing unless it states both ends the right way round.
std::optional<KeyRange> keyRange(const std::string& circuit);

/// The parts that play outside the range of their circuit, a sentence each, with the keys, the bars, and the patterns and chords they come from.
std::vector<std::string> outOfRange(const Song& song, const Score& score, const std::map<std::string, KeyRange>& ranges);

/// The slips, as sentences that name the pattern or the part. Patterns nobody plays are left out: a score may carry spare ones. `sounds` holds each
/// part's soundKeys, which are not taken for notes of a tune.
std::vector<std::string> weakSpots(const Song& song, const Score& score, const std::map<std::string, std::set<int>>& sounds = {});

} // namespace valis
