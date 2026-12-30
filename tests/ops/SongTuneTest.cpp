// tests/ops/SongTuneTest.cpp
//
// tune_mix on stems made here. What it reports must be what mix_song then gives: the tuner adds up the stems by another route.

#include "valis/Song.h"
#include "valis/SongTune.h"
#include "valis/TurtleStore.h"

#include <juce_core/juce_core.h>

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace valis;

namespace {

constexpr double kRate = 48000.0;

std::vector<float> tone(double hz, double amplitude, double beat)
{
    std::vector<float> x(static_cast<std::size_t>(5.0 * kRate));
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const double t = static_cast<double>(i) / kRate;
        x[i] = static_cast<float>(amplitude * std::sin(2.0 * 3.14159265358979 * hz * t) * std::exp(-3.0 * std::fmod(t, beat)));
    }
    return x;
}

Song makeSong(const std::string& padLevel = "-20")
{
    const std::string text = R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:test:tune#> .
:s a val:Song ; val:title "Tune Test" ; val:tempo 120 ; val:tailSeconds 1 ; val:roomAmount 0.1 ; val:drive 1.3 ; val:loudness -16 ;
    val:hasSection :a , :b ; val:hasPart :bass , :pad , :shade , :lead , :ghost ; val:hasReturn :pad-echo .
:a a val:Section ; val:index 1 ; val:bars 1 ; val:level 0 .
:b a val:Section ; val:index 2 ; val:bars 1 ; val:level -3 .
:bass a val:Part ; val:circuit "x.ttl" ; val:level -20 .
:pad a val:Part ; val:circuit "x.ttl" ; val:level )" + padLevel + R"( ; val:pan 0.2 ; val:highpass 60 .
:shade a val:Part ; val:circuit "x.ttl" ; val:follows :pad ; val:level -6 .
:lead a val:Part ; val:circuit "x.ttl" ; val:level -24 ; val:pan -0.3 .
:ghost a val:Part ; val:circuit "x.ttl" ; val:silent true .
:pad-echo a val:Return ; val:circuit "x.ttl" ; val:source :pad ; val:level -30 .
)";
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> errors;
    const bool parsed = store.parse(text, "urn:test:tune", errors);
    for (const auto& e : errors) std::printf("  %s\n", e.toString().c_str());
    assert(parsed);
    Song song;
    std::vector<Diagnostic> diagnostics;
    const bool read = Song::read(store, song, diagnostics);
    for (const auto& d : diagnostics) std::printf("  %s\n", d.message.c_str());
    assert(read);
    return song;
}

struct Folder
{
    juce::File at = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("valis-song-tune-test-" + juce::Uuid().toString());
    Folder()
    {
        const auto write = [&](const char* name, const std::vector<float>& l, const std::vector<float>& r)
        {
            std::string error;
            const bool ok = writeWavFile(at.getChildFile(name).getFullPathName().toStdString() + ".wav", { l, r, kRate }, error);
            assert(ok);
        };
        write("bass", tone(70.0, 0.4, 0.5), tone(70.0, 0.4, 0.5));
        write("pad", tone(250.0, 0.3, 2.0), tone(260.0, 0.3, 2.0));
        write("shade", tone(330.0, 0.2, 1.0), tone(330.0, 0.2, 1.0));
        write("lead", tone(2600.0, 0.3, 0.25), tone(2600.0, 0.3, 0.25));
        write("pad-echo", tone(300.0, 0.2, 1.0), tone(300.0, 0.2, 1.0));
    }
    ~Folder() { at.deleteRecursively(); }
    std::string path() const { return at.getFullPathName().toStdString(); }
};

Figures mixed(const Song& song, const std::string& wavs, const MixOptions& options)
{
    std::vector<std::string> missing;
    auto stems = readMixStems(song, wavs, missing);
    MixReport report;
    std::string error;
    const bool ok = mixStems(song, stems, options, report, error);
    assert(ok);
    return measureBalance(report.mix.left, report.mix.right, kRate).figures();
}

void agree(const Figures& a, const Figures& b)
{
    assert(a.size() == b.size());
    for (const auto& [name, v] : a)
    {
        const double apart = std::abs(v - b.at(name));
        if (apart > (name == "centroidHz" ? 0.5 : 0.01))
            std::printf("  %s: %g and %g\n", name.c_str(), v, b.at(name));
        assert(apart <= (name == "centroidHz" ? 0.5 : 0.01));
    }
}

void testWhatItReportsIsWhatTheMixGives()
{
    const Folder folder;
    const int filesBefore = folder.at.getNumberOfChildFiles(juce::File::findFiles);
    SongTuneRequest request;
    request.wish.aim = "less-mud";
    request.mix.arc = true;
    request.knobs = { "pad.level", "pad.highpass 0 200" };
    const auto r = tuneSong(makeSong(), folder.path(), request).tuned;
    if (! r.error.empty()) std::printf("  %s\n", r.error.c_str());
    assert(r.outcome == TuneResult::Outcome::met);
    std::printf("  less mud: pad %.1f dB, high-pass %.0f Hz, share %.2f to %.2f, %d tries\n", r.values[0], r.values[1], r.before.at("lowMidDb"), r.after.at("lowMidDb"), r.tries);
    agree(r.before, mixed(makeSong(), folder.path(), request.mix));

    // The pad and what follows it hold nearly all of the band, and a dry run says so without a try.
    const auto plan = tuneSong(makeSong(), folder.path(), request, true);
    assert(plan.tuned.error.empty() && plan.tuned.tries == 0 && plan.band == "lowMidDb" && plan.holders.size() == 5);
    assert(plan.holders[0].first == "pad" && plan.holders[1].first == "shade" && plan.holders[0].second > 50.0);

    // The values, written in the song. The shade follows the pad, so it has moved too.
    auto song = makeSong();
    for (auto& s : song.stems)
        if (s.name == "pad") { s.level = r.values[0]; s.highpass = r.values[1]; }
    agree(r.after, mixed(song, folder.path(), request.mix));
    assert(folder.at.getNumberOfChildFiles(juce::File::findFiles) == filesBefore);
}

void testKnobsOfTheWholeMixAndOfAReturn()
{
    const Folder folder;
    SongTuneRequest request;
    request.wish.aim = "more-punch";
    request.knobs = { "drive 0.2 3", "pad-echo.level" };
    const auto r = tuneSong(makeSong(), folder.path(), request).tuned;
    assert(r.error.empty() && r.outcome != TuneResult::Outcome::failed);
    agree(r.before, mixed(makeSong(), folder.path(), request.mix));
    auto song = makeSong();
    song.drive = r.values[0];
    for (auto& s : song.stems)
        if (s.name == "pad-echo") s.level = r.values[1];
    agree(r.after, mixed(song, folder.path(), request.mix));
}

void testRefusals()
{
    const Folder folder;
    const auto why = [&](std::vector<std::string> knobs, const char* aim = "less-mud")
    {
        SongTuneRequest request;
        request.wish.aim = aim;
        request.knobs = std::move(knobs);
        return tuneSong(makeSong(), folder.path(), request).tuned.error;
    };
    assert(why({ "organ.level" }).find("shade") != std::string::npos);
    assert(! why({ "ghost.level" }).empty() && ! why({ "pad.volume" }).empty() && ! why({ "pad" }).empty());
    assert(! why({ "pad.level", "pad.level" }).empty() && ! why({}).empty());
    assert(! why({ "pad.level", "bass.level", "lead.level", "room" }).empty());
    assert(why({ "pad.level" }, "nicer").find("less-mud") != std::string::npos);

    folder.at.getChildFile("lead.wav").deleteFile();
    SongTuneRequest request;
    request.wish.aim = "less-mud";
    request.knobs = { "pad.level" };
    const auto without = tuneSong(makeSong(), folder.path(), request);
    assert(without.missing == std::vector<std::string>{ "lead" } && without.tuned.error.empty());
    assert(why({ "lead.level" }).find("render") != std::string::npos);
    folder.at.getChildFile("pad.wav").deleteFile();
    assert(! tuneSong(makeSong(), folder.path() + "/none", request).tuned.error.empty());
}

} // namespace

int main()
{
    testWhatItReportsIsWhatTheMixGives();
    testKnobsOfTheWholeMixAndOfAReturn();
    testRefusals();
    std::printf("SongTuneTest passed\n");
    return 0;
}
