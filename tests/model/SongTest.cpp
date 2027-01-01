// tests/model/SongTest.cpp
//
// A song file is read into sections, parts and returns, and a file that is not a usable song fails with the
// reason, not with a half-built song.

#include "valis/Song.h"
#include "valis/TurtleStore.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

using namespace valis;

namespace {

const char* kPrefixes = R"(
@prefix val: <http://purl.org/stuff/valis/> .
@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .
@prefix : <urn:test:song#> .
)";

const char* kGood = R"(
:s a val:Song ; val:title "Test" ; val:tempo 120 ; val:loudness -14 ;
    val:hasSection :intro , :verse , :outro ;
    val:hasPart :bass , :kit ; val:hasReturn :kit-echo .
:outro a val:Section ; val:index 3 ; val:bars 4 ; val:level -3 .
:intro a val:Section ; val:index 1 ; val:bars 8 ; rdfs:label "Intro" ; val:level -4.5 .
:verse a val:Section ; val:index 2 ; val:bars 16 .
:kit  a val:Part ; val:index 2 ; val:circuit "circuits/kit.ttl" ; val:level -26 ; val:pan -0.25 ; val:highpass 40 .
:bass a val:Part ; val:index 1 ; val:circuit "circuits/bass.ttl" ; val:midi "midi/low.mid" ; val:level -20 .
:kit-echo a val:Return ; val:source :kit ; val:circuit "circuits/echo.ttl" ; val:level -30 ; val:pan 0.4 .
)";

bool read(const std::string& body, Song& song, std::vector<Diagnostic>& diagnostics)
{
    rdf::TurtleStore store;
    std::vector<rdf::ParseError> errors;
    const bool parsed = store.parse(std::string(kPrefixes) + body, "urn:test:song", errors);
    assert(parsed);
    return Song::read(store, song, diagnostics);
}

/// The good song with one line of it replaced, so each failure changes one thing.
std::string without(const std::string& what, const std::string& with)
{
    std::string text = kGood;
    const auto at = text.find(what);
    assert(at != std::string::npos);
    return text.replace(at, what.size(), with);
}

bool fails(const std::string& body, const std::string& reason)
{
    Song song;
    std::vector<Diagnostic> diagnostics;
    if (read(body, song, diagnostics))
        return false;
    for (const auto& d : diagnostics)
        if (d.message.find(reason) != std::string::npos)
            return true;
    std::printf("wanted '%s' in:\n", reason.c_str());
    for (const auto& d : diagnostics) std::printf("  %s\n", d.message.c_str());
    return false;
}

} // namespace

int main()
{
    Song song;
    std::vector<Diagnostic> diagnostics;
    const bool good = read(kGood, song, diagnostics);
    assert(good && diagnostics.empty());

    // The clock: 28 bars of 4 beats at 120 bpm is 56 seconds, and the tail goes on top.
    assert(song.title == "Test" && song.tempo == 120.0 && song.beatsPerBar == 4);
    assert(song.totalBars() == 28 && std::fabs(song.barSeconds() - 2.0) < 1e-9);
    assert(std::fabs(song.seconds() - 56.0) < 1e-9 && std::fabs(song.renderSeconds() - 66.0) < 1e-9);
    assert(song.loudness && *song.loudness == -14.0);

    // Sections come out in index order whatever order the file wrote them in, with where each starts.
    assert(song.sections.size() == 3);
    assert(song.sections[0].name == "intro" && song.sections[0].label == "Intro" && song.sections[0].level == -4.5);
    assert(song.sections[1].firstBar == 8 && song.sections[1].label == "verse" && song.sections[1].level == 0.0);
    assert(song.sections[2].firstBar == 24 && song.sections[2].bars == 4);
    assert(song.locate(0)->section == 0 && song.locate(7)->barInSection == 7);
    assert(song.locate(8)->section == 1 && song.locate(8)->barInSection == 0);
    assert(song.locate(27)->section == 2 && ! song.locate(28) && ! song.locate(-1));

    // Parts in index order, then returns; defaults fill in what the file leaves out.
    assert(song.stems.size() == 3);
    assert(song.stems[0].name == "bass" && song.stems[0].midi == "midi/low.mid" && song.stems[0].pan == 0.0);
    assert(song.stems[1].name == "kit" && song.stems[1].midi == "midi/kit.mid");
    assert(song.stems[1].pan == -0.25 && song.stems[1].highpass == 40.0 && song.stems[1].level == -26.0);
    assert(song.stems[2].name == "kit-echo" && song.stems[2].isReturn && song.stems[2].source == "kit");
    assert(song.stems[2].midi.empty());
    assert(song.findStem("bass") && ! song.findStem("nothing"));

    // The mix settings default, and a title is also a file name.
    assert(song.fadeSeconds == 4.0 && song.roomAmount == 0.10 && song.drive == 1.3);
    assert(song.slug() == "test");
    Song titled;
    assert(read(without("val:title \"Test\"", "val:title \"  Interstate Rain (v2)!  \""), titled, diagnostics));
    assert(titled.slug() == "interstate-rain-v2");
    Song blank;
    assert(read(without("val:title \"Test\"", "val:title \"???\""), blank, diagnostics) && blank.slug() == "song");
    Song set;
    assert(read(without("val:tempo 120", "val:tempo 120 ; val:fadeSeconds 3 ; val:roomAmount 0.12 ; val:drive 1.5"), set, diagnostics));
    assert(set.fadeSeconds == 3.0 && set.roomAmount == 0.12 && set.drive == 1.5);
    assert(fails(without("val:tempo 120", "val:tempo 120 ; val:fadeSeconds -1"), "val:fadeSeconds"));
    assert(fails(without("val:tempo 120", "val:tempo 120 ; val:roomAmount 2"), "val:roomAmount"));
    assert(fails(without("val:tempo 120", "val:tempo 120 ; val:drive 0"), "val:drive"));

    // The room's shape, a part that follows another's gain, and a return that is played.
    assert(song.roomDecay == 0.4 && song.roomLowpass == 4500.0);
    Song roomy;
    assert(read(without("val:tempo 120", "val:tempo 120 ; val:roomDecay 0.28 ; val:roomLowpass 5500"), roomy, diagnostics));
    assert(roomy.roomDecay == 0.28 && roomy.roomLowpass == 5500.0);
    assert(fails(without("val:tempo 120", "val:tempo 120 ; val:roomDecay 0"), "val:roomDecay"));
    assert(fails(without("val:tempo 120", "val:tempo 120 ; val:roomLowpass 50"), "val:roomLowpass"));

    Song following;
    assert(read(without("val:circuit \"circuits/kit.ttl\" ;", "val:circuit \"circuits/kit.ttl\" ; val:follows :bass ;"), following, diagnostics));
    assert(following.findStem("kit")->follows == "bass" && following.findStem("bass")->follows.empty());
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:circuit \"circuits/kit.ttl\" ; val:follows :kit ;"), "follows itself"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:circuit \"circuits/kit.ttl\" ; val:follows :nothing ;"), "not a part of this song"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:circuit \"circuits/kit.ttl\" ; val:follows :kit-echo ;"), "not a part of this song"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:circuit \"circuits/kit.ttl\" ; val:follows :bass ;") + ":bass val:follows :kit .", "itself follows"));
    assert(fails(without("val:source :kit ;", "val:source :kit ; val:follows :bass ;"), "cannot follow"));

    Song quiet;
    assert(read(without("val:circuit \"circuits/kit.ttl\" ;", "val:circuit \"circuits/kit.ttl\" ; val:silent true ;"), quiet, diagnostics));
    assert(quiet.findStem("kit")->silent && ! quiet.findStem("bass")->silent);
    assert(fails(without("val:source :kit ;", "val:source :kit ; val:silent true ;"), "cannot be val:silent"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:circuit \"circuits/kit.ttl\" ; val:silent \"maybe\" ;"), "true or false"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:circuit \"circuits/kit.ttl\" ; val:follows :bass ;") + ":bass val:silent true .", "not in the mix"));

    Song recorded;
    assert(read(without("val:circuit \"circuits/kit.ttl\" ;", "val:recorded true ;"), recorded, diagnostics));
    assert(recorded.findStem("kit")->recorded && recorded.findStem("kit")->circuit.empty() && recorded.findStem("kit")->midi.empty());
    assert(! recorded.findStem("bass")->recorded && ! recorded.findStem("bass")->midi.empty());
    assert(fails(without("val:source :kit ;", "val:source :kit ; val:recorded true ;"), "cannot be val:recorded"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:recorded \"maybe\" ;"), "true or false"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:recorded false ;"), "has no val:circuit"));

    // A part a Downspout plugin plays is recorded: Valis does not render it. Its settings keep their order.
    Song byPlugin;
    assert(read(without("val:circuit \"circuits/kit.ttl\" ;",
                        "val:plugin \"sam\" ; val:pluginSetting \"text=Hello = world\" ; val:pluginSettingFile \"mode=mode.txt\" ;"),
                byPlugin, diagnostics));
    const auto* sam = byPlugin.findStem("kit");
    assert(sam->plugin == "sam" && sam->recorded && sam->circuit.empty() && sam->midi.empty());
    assert(sam->pluginSettings.size() == 2);
    assert(sam->pluginSettings[0].name == "text" && sam->pluginSettings[0].value == "Hello = world" && ! sam->pluginSettings[0].fromFile);
    assert(sam->pluginSettings[1].name == "mode" && sam->pluginSettings[1].value == "mode.txt" && sam->pluginSettings[1].fromFile);
    assert(! byPlugin.findStem("bass")->recorded && byPlugin.findStem("bass")->plugin.empty());
    assert(fails(without("val:source :kit ;", "val:source :kit ; val:plugin \"sam\" ;"), "cannot have a val:plugin"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:plugin \"sam\" ; val:pluginSetting \"text\" ;"), "must be NAME=VALUE"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:plugin \"sam\" ; val:pluginSettingFile \"=x\" ;"), "must be NAME=FILE"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", "val:circuit \"circuits/kit.ttl\" ; val:pluginSetting \"a=b\" ;"),
                 "but no val:plugin"));

    Song played;
    assert(read(without("val:source :kit ;", "val:source :kit ; val:midi \"midi/speed.mid\" ;"), played, diagnostics));
    assert(played.findStem("kit-echo")->midi == "midi/speed.mid" && song.findStem("kit-echo")->midi.empty());

    // A different meter changes the length of a bar.
    Song waltz;
    assert(read(without("val:tempo 120", "val:tempo 90 ; val:beatsPerBar 3"), waltz, diagnostics));
    assert(std::fabs(waltz.barSeconds() - 2.0) < 1e-9);

    // Each way a file can fail says why.
    assert(fails("", "no val:Song"));
    assert(fails(std::string(kGood) + ":t a val:Song .", "holds one val:Song"));
    assert(fails(without("val:tempo 120 ;", ""), "no val:tempo"));
    assert(fails(without("val:tempo 120", "val:tempo 900"), "between 20 and 400"));
    assert(fails(without("val:loudness -14", "val:loudness 3"), "LUFS"));
    assert(fails(without("val:index 2 ; val:bars 16", "val:index 4 ; val:bars 16"), "numbered 3 but should be 2"));
    assert(fails(without("val:index 2 ; val:bars 16", "val:index 1 ; val:bars 16"), "numbered 1 but should be 2"));
    assert(fails(without("val:bars 16", "val:bars 0"), "at least 1"));
    assert(fails(without("val:index 2 ; val:bars 16", "val:bars 16"), "no val:index"));
    assert(fails(without("val:index 2 ; val:bars 16", "val:index 2"), "no val:bars"));
    assert(fails(without("val:circuit \"circuits/kit.ttl\" ;", ""), "part kit has no val:circuit"));
    assert(fails(without("val:pan -0.25", "val:pan -1.5"), "pan of -1.5"));
    assert(fails(without("val:level -26", "val:level 6"), "level of 6"));
    assert(fails(without("val:highpass 40", "val:highpass -5"), "high-pass"));
    assert(fails(without("val:source :kit", "val:source :ghost"), "not a part of this song"));
    assert(fails(without("val:source :kit ;", ""), "no val:source"));
    assert(fails(without("val:source :kit", "val:source :kit-echo"), "not a part of this song"));

    // Two stems of one name, from IRIs that differ only in their namespace.
    assert(fails(std::string(kGood) + "<urn:other#bass> a val:Part ; val:circuit \"x.ttl\" .\n:s val:hasPart <urn:other#bass> .",
                 "two stems are called bass"));
    // A part and a section of one name are one subject with two levels: a rain part was mixed 31 dB too loud this way.
    assert(fails(without(":kit-echo a val:Return", ":verse a val:Part ; val:recorded true ; val:level -33 . :s val:hasPart :verse .\n:kit-echo a val:Return"),
                 "part verse has the same name as a section"));

    // A song with no parts or no sections is refused, not accepted empty.
    assert(fails(":s a val:Song ; val:tempo 100 ; val:hasSection :a .\n:a a val:Section ; val:index 1 ; val:bars 4 .",
                 "no parts"));
    assert(fails(":s a val:Song ; val:tempo 100 ; val:hasPart :p .\n:p a val:Part ; val:circuit \"c.ttl\" .",
                 "no sections"));

    // What a part should be taken for: read as given, none unless said, and refused when empty.
    {
        Song with;
        std::vector<Diagnostic> none;
        const bool ok = read(without(":bass a val:Part ;", ":bass a val:Part ; val:soundsLike \"a bass guitar\" ;"), with, none);
        assert(ok && with.findStem("bass")->soundsLike == "a bass guitar" && with.findStem("kit")->soundsLike.empty());
        assert(fails(without(":bass a val:Part ;", ":bass a val:Part ; val:soundsLike \"\" ;"), "empty val:soundsLike"));
        assert(fails(without(":bass a val:Part ;", ":bass a val:Part ; val:soundsLike \"  \" ;"), "empty val:soundsLike"));
    }

    // Promises: what the song sets out to do, read as given and refused where nothing could test them.
    {
        const auto promising = [](const std::string& promise)
        { return without("val:tempo 120 ;", "val:tempo 120 ; val:hasPromise :p ;") + ":p a val:Promise ; " + promise + " .\n"; };
        Song with;
        std::vector<Diagnostic> none;
        assert(read(promising("val:part \"kit\" ; val:section \"verse\" ; val:than \"intro\" ; val:measure \"attacksPerBeat\" ; val:atLeast 1.5"), with, none));
        assert(with.promises.size() == 1);
        const auto& p = with.promises.front();
        assert(p.part == "kit" && p.section == "verse" && p.than == "intro" && p.measure == "attacksPerBeat");
        assert(p.atLeast && std::abs(*p.atLeast - 1.5) < 1e-9 && ! p.atMost);

        assert(fails(promising("val:measure \"rangeLu\""), "neither val:atLeast nor val:atMost"));
        assert(fails(promising("val:atMost 3"), "has no val:measure"));
        assert(fails(promising("val:part \"flute\" ; val:measure \"barsPlayed\" ; val:atMost 3"), "names the part 'flute'"));
        assert(fails(promising("val:section \"drop\" ; val:measure \"attacksPerBeat\" ; val:atMost 3"), "names the section 'drop'"));
        assert(fails(promising("val:section \"verse\" ; val:than \"drop\" ; val:measure \"attacksPerBeat\" ; val:atMost 3"), "names the section 'drop'"));
        assert(fails(promising("val:measure \"rangeLu\" ; val:atMost \"loud\""), "must be a number"));
        assert(fails(std::string(kGood) + ":p a val:Promise ; val:measure \"rangeLu\" ; val:atMost 3 .\n", "is not named by the song's val:hasPromise"));
    }

    // Moves: a knob over a section, or from the start of one to the end of a later one.
    {
        const auto moving = [](const std::string& move)
        { return without("val:tempo 120 ;", "val:tempo 120 ; val:hasMove :m ;") + ":m a val:Move ; " + move + " .\n"; };
        const std::string knob = "val:knob \"cutoff\" ; val:fromValue 200 ; val:toValue 4000 ; ";
        Song with;
        std::vector<Diagnostic> none;
        assert(read(moving(knob + "val:part \"kit\" ; val:section \"verse\""), with, none));
        auto moves = with.movesOf("kit");       // the verse is bars 9 to 24, of 2 s each
        assert(moves.size() == 1 && with.movesOf("bass").empty());
        assert(moves[0].knob == "cutoff" && moves[0].fromValue == 200.0 && moves[0].toValue == 4000.0);
        assert(std::abs(moves[0].startSeconds - 16.0) < 1e-9 && std::abs(moves[0].endSeconds - 48.0) < 1e-9);
        assert(read(moving(knob + "val:part \"kit-echo\" ; val:section \"intro\" ; val:toSection \"verse\""), with, none));
        moves = with.movesOf("kit-echo");
        assert(moves.size() == 1 && moves[0].startSeconds == 0.0 && std::abs(moves[0].endSeconds - 48.0) < 1e-9);

        assert(fails(moving(knob + "val:part \"flute\" ; val:section \"verse\""), "names the part 'flute'"));
        assert(fails(moving(knob + "val:part \"kit\" ; val:section \"drop\""), "names the section 'drop'"));
        assert(fails(moving(knob + "val:part \"kit\" ; val:section \"verse\" ; val:toSection \"drop\""), "names the section 'drop'"));
        assert(fails(moving(knob + "val:part \"kit\" ; val:section \"verse\" ; val:toSection \"intro\""), "comes before verse"));
        assert(fails(moving("val:part \"kit\" ; val:section \"verse\" ; val:knob \"cutoff\" ; val:toValue 3"), "needs val:part, val:knob"));
        assert(fails(std::string(kGood) + ":m a val:Move ; val:part \"kit\" .\n", "is not named by the song's val:hasMove"));
        assert(fails(without(":kit  a val:Part ;", ":kit a val:Part ; val:recorded true ;") + ":s val:hasMove :m . :m a val:Move ; " + knob
                         + "val:part \"kit\" ; val:section \"verse\" .\n", "which Valis does not render"));
    }

    std::puts("SongTest passed");
    return 0;
}
