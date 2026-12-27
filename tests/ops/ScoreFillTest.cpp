// tests/ops/ScoreFillTest.cpp
//
// Fills: quiet hits between the ones a drum pattern plays. How many, where, on which drum and how hard, and that a fill moves no note that was there.

#include "valis/ScoreFill.h"
#include "valis/ScoreWrite.h"
#include "valis/TurtleStore.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <tuple>
#include <vector>

using namespace valis;

namespace {

using Places = std::vector<double>;

Song makeSong(const std::string& beatsPerBar = "4")
{
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> errors;
    std::vector<Diagnostic> diagnostics;
    const bool parsed = store.parse("@prefix val: <http://purl.org/stuff/valis/> .\n@prefix : <urn:fill:song#> .\n"
        ":s a val:Song ; val:tempo 120 ; val:beatsPerBar " + beatsPerBar + " ; val:hasSection :intro , :verse ; val:hasPart :kit , :other .\n"
        ":intro a val:Section ; val:index 1 ; val:bars 4 . :verse a val:Section ; val:index 2 ; val:bars 8 .\n"
        ":kit a val:Part ; val:circuit \"k.ttl\" . :other a val:Part ; val:circuit \"o.ttl\" .\n", "urn:fill:song", errors);
    assert(parsed);
    Song song;
    const bool read = Song::read(store, song, diagnostics);
    assert(read);
    return song;
}

/// Eighth-note hats, a kick and a snare: the free sixteenths of a bar are the eight between the hats.
const std::string kBeat = R"([ val:key 36 ; val:steps "X.......x.x....." ; val:velocity 100 ] ,
    [ val:key 38 ; val:steps "....x.......x..." ; val:velocity 90 ] , [ val:key 42 ; val:steps "x.x.x.x.x.x.x.x." ; val:velocity 60 ])";

/// The kit plays `lanes` in bars 1 to 4 of the intro and `from` to 8 of the verse; `more` adds fills, a feel or both.
bool play(const Song& song, const std::string& lanes, const std::string& list, const std::string& more, std::vector<ScoreNote>& notes, std::string& error,
          const std::string& pattern = "", const std::string& versePlay = "")
{
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> errors;
    std::vector<Diagnostic> diagnostics;
    const bool parsed = store.parse("@prefix val: <http://purl.org/stuff/valis/> .\n@prefix : <urn:fill:score#> .\n"
        ":score a val:Score ; val:hasPattern :b ; val:hasPlay :p1 , :p2 " + list + " .\n"
        ":b a val:Pattern ; " + pattern + " val:hasLane " + lanes + " .\n"
        ":p1 a val:Play ; val:section \"intro\" ; val:part \"kit\" ; val:pattern :b .\n"
        ":p2 a val:Play ; val:section \"verse\" ; val:part \"kit\" ; val:pattern :b " + versePlay + " .\n" + more, "urn:fill:score", errors);
    for (const auto& e : errors) std::printf("  %s\n", e.toString().c_str());
    assert(parsed);
    Score score;
    if (! Score::read(store, song, score, diagnostics))
    {
        std::printf("  %s\n", diagnostics.front().message.c_str());
        return false;
    }
    return expandScorePart(song, score, "kit", notes, error);
}

/// The notes in `with` that are not in `without`, which must all still be there, unmoved.
std::vector<ScoreNote> added(const std::vector<ScoreNote>& without, const std::vector<ScoreNote>& with)
{
    const auto same = [](const ScoreNote& a, const ScoreNote& b)
    { return std::tie(a.beat, a.beats, a.key, a.velocity) == std::tie(b.beat, b.beats, b.key, b.velocity); };
    auto left = with;
    for (const auto& note : without)
    {
        const auto found = std::find_if(left.begin(), left.end(), [&](const ScoreNote& n) { return same(n, note); });
        assert(found != left.end());
        left.erase(found);
    }
    return left;
}

Places inBar(const std::vector<ScoreNote>& notes, int bar)
{
    Places places;
    for (const auto& n : notes)
        if (n.beat >= bar * 4.0 && n.beat < (bar + 1) * 4.0)
            places.push_back(n.beat - bar * 4.0);
    return places;
}

void testSpreading()
{
    Places bar;
    for (int s = 0; s < 16; ++s) bar.push_back(s / 4.0);
    assert(spreadOnStrongBeats(bar, 4, 4) == Places({0.0, 1.0, 2.0, 3.0}));
    assert(spreadOnStrongBeats(bar, 1, 4) == Places({0.0}));
    assert(spreadOnStrongBeats({0.25, 0.5, 0.75, 1.0, 1.25}, 1, 4) == Places({1.0}));       // the beat before the eighth
    assert(spreadOnStrongBeats({1.0, 2.0, 3.0}, 1, 4) == Places({2.0}));                    // the half bar before the other beats
    assert(spreadOnStrongBeats({0.25, 0.75}, 5, 4) == Places({0.25, 0.75}));
    assert(spreadOnStrongBeats(bar, 0, 4).empty() && spreadOnStrongBeats({}, 3, 4).empty());
}

void testWhereAndWhatIsAdded()
{
    const auto song = makeSong();
    std::string error;
    std::vector<ScoreNote> plain, filled;
    assert(play(song, kBeat, "", "", plain, error));

    // A quarter of eight free places in every fourth bar: bar 4 of the intro, and bars 4 and 8 of the verse (4, 8 and 12 of the song).
    assert(play(song, kBeat, "; val:hasFill :f", ":f a val:Fill ; val:part \"kit\" ; val:every 4 ; val:amount 0.25 .", filled, error));
    auto more = added(plain, filled);
    assert(more.size() == 6);
    for (const int b : {3, 7, 11})
        assert(inBar(more, b) == Places({0.25, 2.25}));
    for (const auto& n : more)
        assert(n.key == 42 && n.velocity == 36 && std::abs(n.beats - 0.2) < 1e-12);         // the hat, at 0.6 of its 60

    // One section, a drum and a velocity of its own.
    assert(play(song, kBeat, "; val:hasFill :f", ":f a val:Fill ; val:part \"kit\" ; val:section \"verse\" ; val:every 8 ; val:amount 1 ; val:key 45 ; val:velocity 99 .", filled, error));
    more = added(plain, filled);
    assert(more.size() == 8 && inBar(more, 11).size() == 8 && more.front().key == 45 && more.front().velocity == 99);

    // Where two meet, the one for the section wins, then the one that comes round least often. Never both.
    assert(play(song, kBeat, "; val:hasFill :a , :b4 , :v", ":a a val:Fill ; val:part \"kit\" ; val:amount 0.125 . :b4 a val:Fill ; val:part \"kit\" ; val:every 4 ; val:amount 0.5 .\n"
        ":v a val:Fill ; val:part \"kit\" ; val:section \"verse\" ; val:every 8 ; val:amount 1 .", filled, error));
    more = added(plain, filled);
    assert(inBar(more, 0).size() == 1 && inBar(more, 3).size() == 4 && inBar(more, 7).size() == 4 && inBar(more, 11).size() == 8);

    // Bars 1 to 4 of the verse are a rest, and stay one.
    assert(play(song, kBeat, "", "", plain, error, "", "; val:fromBar 5"));
    assert(play(song, kBeat, "; val:hasFill :f", ":f a val:Fill ; val:part \"kit\" ; val:amount 0.25 .", filled, error, "", "; val:fromBar 5"));
    more = added(plain, filled);
    assert(more.size() == 16 && inBar(more, 4).empty() && inBar(more, 7).empty() && inBar(more, 8).size() == 2);
}

void testTheDrumChosen()
{
    const auto song = makeSong();
    std::string error;
    std::vector<ScoreNote> plain, filled;
    const std::string fill = ":f a val:Fill ; val:part \"kit\" ; val:amount 0.2 .", list = "; val:hasFill :f";
    const auto keyOf = [&](const std::string& lanes)
    {
        assert(play(song, lanes, "", "", plain, error) && play(song, lanes, list, fill, filled, error));
        const auto more = added(plain, filled);
        assert(! more.empty());
        return more.front().key;
    };
    // Snare without a hat; the busier of ride and hat; never the kick, however much it plays.
    assert(keyOf(R"([ val:key 36 ; val:steps "x.x.x.x.x.x.x..." ] , [ val:key 38 ; val:steps "....x.......x..." ])") == 38);
    assert(keyOf(R"([ val:key 42 ; val:steps "x..............." ] , [ val:key 51 ; val:steps "x...x...x...x..." ])") == 51);
    assert(! play(song, R"([ val:key 36 ; val:steps "x...x...x...x..." ])", list, fill, filled, error));
    assert(error.find("give val:key") != std::string::npos);
    assert(play(song, R"([ val:key 36 ; val:steps "x...x...x...x..." ; val:velocity 100 ])", list, ":f a val:Fill ; val:part \"kit\" ; val:amount 0.2 ; val:key 70 .", filled, error));
    assert(std::any_of(filled.begin(), filled.end(), [](const ScoreNote& n) { return n.key == 70 && n.velocity == 60; }));

    // Nothing to add is a mistake in the score, not a quiet success.
    assert(! play(song, R"([ val:key 42 ; val:steps "xxxxxxxxxxxxxxxx" ])", list, fill, filled, error) && error.find("adds nothing") != std::string::npos);
    assert(! play(song, kBeat, list, ":f a val:Fill ; val:part \"kit\" ; val:amount 0.01 .", filled, error) && error.find("adds nothing") != std::string::npos);
}

void testTheFeelAndTheGrid()
{
    const auto song = makeSong();
    std::string error;
    std::vector<ScoreNote> plain, filled, again;
    const std::string feel = ":l a val:Feel ; val:part \"kit\" ; val:timing 6 ; val:velocity 8 ; val:swing 0.6 .\n", fill = ":f a val:Fill ; val:part \"kit\" ; val:amount 0.5 .";
    assert(play(song, kBeat, "; val:hasFeel :l", feel, plain, error));
    assert(play(song, kBeat, "; val:hasFeel :l ; val:hasFill :f", feel + fill, filled, error));
    assert(play(song, kBeat, "; val:hasFeel :l ; val:hasFill :f", feel + fill, again, error));
    const auto more = added(plain, filled);                 // which also says that no other note moved
    assert(more.size() == 12 * 4 && added(filled, again).empty());
    double sum = 0.0;
    for (const auto& n : more) sum += std::fmod(n.beat, 0.5);
    assert(std::abs(sum / static_cast<double>(more.size()) - 0.3) < 0.01);                  // swung to 0.6 of the pair, give or take 6 ms
    assert(std::any_of(more.begin(), more.end(), [&](const ScoreNote& n) { return n.velocity != more.front().velocity; }));

    // A shuffle in triplets is filled in triplets.
    const std::string triplets = R"([ val:key 42 ; val:steps "x.xx.xx.xx.x" ] , [ val:key 36 ; val:steps "x.....x....." ])";
    assert(play(song, triplets, "", "", plain, error, "val:stepsPerBeat 3 ;"));
    assert(play(song, triplets, "; val:hasFill :f", ":f a val:Fill ; val:part \"kit\" ; val:amount 1 .", filled, error, "val:stepsPerBeat 3 ;"));
    const auto places = inBar(added(plain, filled), 0);
    assert(places.size() == 4);
    for (std::size_t i = 0; i < 4; ++i)
        assert(std::abs(places[i] - (static_cast<double>(i) + 1.0 / 3.0)) < 1e-9);

    // Three beats to a bar: the fill stays inside it.
    const auto waltz = makeSong("3");
    assert(play(waltz, R"([ val:key 42 ; val:steps "x...x...x..." ])", "", "", plain, error));
    assert(play(waltz, R"([ val:key 42 ; val:steps "x...x...x..." ])", "; val:hasFill :f", ":f a val:Fill ; val:part \"kit\" ; val:amount 0.34 .", filled, error));
    const auto waltzed = added(plain, filled);
    assert(waltzed.size() == 12 * 3);
    for (const auto& n : waltzed)
        assert(std::abs(std::fmod(n.beat, 1.0) - 0.5) < 1e-9);                              // the eighths between the beats
}

void testVarying()
{
    std::string error;
    auto song = makeSong();
    const std::string list = "; val:hasFill :f", fill = ":f a val:Fill ; val:part \"kit\" ; val:amount 0.25 ; val:vary true .";
    std::vector<ScoreNote> plain, filled, again;
    assert(play(song, kBeat, "", "", plain, error) && play(song, kBeat, list, fill, filled, error) && play(song, kBeat, list, fill, again, error));
    const auto more = added(plain, filled);
    assert(added(filled, again).empty() && filled.size() == again.size());      // the same score, the same fills
    std::vector<Places> bars;
    for (int bar = 0; bar < 12; ++bar)
    {
        bars.push_back(inBar(more, bar));
        assert(bars.back().size() >= 1 && bars.back().size() <= 3);             // two of eight, or one either way
        for (const double at : bars.back())
            assert(std::abs(std::fmod(at, 0.5) - 0.25) < 1e-9);                 // on a free sixteenth
        assert(bar == 0 || bars.back() != bars[bars.size() - 2]);
    }
    for (int period = 1; period <= 6; ++period)                                 // and it does not go round
    {
        bool loops = true;
        for (std::size_t bar = static_cast<std::size_t>(period); bar < bars.size(); ++bar)
            loops = loops && bars[bar] == bars[bar - static_cast<std::size_t>(period)];
        assert(! loops);
    }

    // A longer intro moves the verse and does not change its fills, but for the first, which must differ from the bar before it.
    song.sections[0].bars = 8;
    song.sections[1].firstBar = 8;
    assert(play(song, kBeat, "", "", plain, error) && play(song, kBeat, list, fill, filled, error));
    const auto later = added(plain, filled);
    int same = 0;
    for (int bar = 1; bar < 8; ++bar)
        same += inBar(later, 8 + bar) == bars[static_cast<std::size_t>(4 + bar)] ? 1 : 0;
    assert(same >= 6);

    // Another seed, other fills.
    assert(play(song, kBeat, "; val:seed 7 " + list, fill, again, error));
    const auto others = added(plain, again);
    bool differs = false;
    for (int bar = 0; bar < 16; ++bar)
        differs = differs || inBar(others, bar) != inBar(later, bar);
    assert(differs);

    // Two free steps give three fills: one, the other, both. Even so no two in a row are the same, and all three are heard.
    song = makeSong();
    const std::string full = R"([ val:key 42 ; val:steps "xxx.xxxxxxx.xxxx" ])";
    assert(play(song, full, "", "", plain, error) && play(song, full, list, ":f a val:Fill ; val:part \"kit\" ; val:amount 0.5 ; val:vary true .", filled, error));
    const auto few = added(plain, filled);
    bool one = false, other = false, both = false;
    for (int bar = 0; bar < 12; ++bar)
    {
        const auto here = inBar(few, bar);
        assert(! here.empty() && (bar == 0 || here != inBar(few, bar - 1)));
        one = one || here == Places({0.75});
        other = other || here == Places({2.75});
        both = both || here == Places({0.75, 2.75});
    }
    assert(one && other && both);

    // One free step leaves nothing to choose between.
    assert(! play(song, R"([ val:key 42 ; val:steps "xxxxxxx.xxxxxxxx" ])", list, ":f a val:Fill ; val:part \"kit\" ; val:amount 1 ; val:vary true .", filled, error));
    assert(error.find("cannot vary") != std::string::npos);
}

} // namespace

int main()
{
    testSpreading();
    testWhereAndWhatIsAdded();
    testTheDrumChosen();
    testTheFeelAndTheGrid();
    testVarying();
    std::puts("ScoreFillTest passed");
    return 0;
}
