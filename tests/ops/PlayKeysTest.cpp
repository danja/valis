// tests/ops/PlayKeysTest.cpp
//
// play_keys: a row for each key and velocity that agrees with what was played, and remarks about keys that are alike,
// silent or uneven.

#include "valis/DspElement.h"
#include "valis/Ontology.h"
#include "valis/Ops.h"

#include <juce_core/juce_core.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <tuple>

using namespace valis;

namespace {

/// A sine on the note, its level from the velocity, through `extra` in the oscillator's pitch arc when given.
std::string tone(const std::string& pitchFrom, const std::string& more = {})
{
    return R"(@prefix val: <http://purl.org/stuff/valis/> .
@prefix : <urn:valis:keys#> .
:c a val:Circuit ; val:element :pitch , :vel , :osc , :amp , :out ; val:arc :a1 , :a2 , :a3 , :a4 .
:pitch a val:MidiPitch .
:vel a val:MidiVelocity .
:osc a val:Oscillator ; val:shape 0.0 .
:amp a val:VCA .
:out a val:Output .
:a1 a val:Arc ; val:from [ val:node )" + pitchFrom + R"( ; val:port "out" ] ; val:to [ val:node :osc ; val:port "frequency" ] .
:a2 a val:Arc ; val:from [ val:node :osc ; val:port "out" ] ; val:to [ val:node :amp ; val:port "in" ] .
:a3 a val:Arc ; val:from [ val:node :vel ; val:port "out" ] ; val:to [ val:node :amp ; val:port "cv" ] .
:a4 a val:Arc ; val:from [ val:node :amp ; val:port "out" ] ; val:to [ val:node :out ; val:port "in" ] .
)" + more;
}

struct Bench
{
    Ontology ontology;
    ElementRegistry registry = makeDefaultRegistry();
    OpContext context;

    Bench()
    {
        std::vector<std::string> errors;
        ontology.loadUnits(VALIS_VOCABS_DIR "/lv2/units.ttl", errors);
        const bool ok = ontology.loadFile(VALIS_VOCABS_DIR "/valis.ttl", errors);
        assert(ok);
        context.ontology = &ontology;
        context.registry = &registry;
    }

    OpResult play(const std::string& turtle, const std::vector<int>& keys, const std::vector<double>& velocities, double seconds = 1.0, const std::string& folder = {})
    {
        CircuitSnapshot snapshot;
        snapshot.loaded = true;
        snapshot.turtle = turtle;
        return OpDispatcher(context).playKeys(snapshot, keys, velocities, seconds, "", folder);
    }
};

juce::var parsed(const OpResult& result)
{
    if (! result.ok) std::printf("  %s\n", result.diagnostics.front().message.c_str());
    assert(result.ok);
    return juce::JSON::parse(juce::String(result.value));
}

double real(const juce::var& v) { return static_cast<double>(v); }

void testTheTable(Bench& bench)
{
    const auto json = parsed(bench.play(tone(":pitch"), {57, 69, 81}, {1.0, 0.25}));
    const auto& rows = json["rows"];
    assert(rows.size() == 6);
    const double hz[] = {220.0, 440.0, 880.0};
    for (int i = 0; i < 6; ++i)
    {
        assert(static_cast<int>(rows[i]["key"]) == 57 + 12 * (i % 3));
        assert(std::abs(real(rows[i]["pitchHz"]) / hz[i % 3] - 1.0) < 0.01);
        assert(std::abs(real(rows[i]["velocity"]) - (i < 3 ? 1.0 : 0.25)) < 1.0e-6);
    }
    assert(rows[1]["name"].toString() == "A4" && rows[1]["pitch"].toString() == "A4");
    assert(real(rows[2]["centroidHz"]) > 1.7 * real(rows[1]["centroidHz"]));
    assert(std::abs(real(rows[1]["peakDb"]) - real(rows[4]["peakDb"]) - 12.0) < 0.5);        // a quarter of the velocity
    assert(real(json["loudness"]["spreadLu"]) < 2.0 && std::abs(real(json["loudness"]["velocity"]) - 1.0) < 1.0e-6);
    assert(json["remarks"].size() == 0);
}

void testKeysThatAreAlike(Bench& bench)
{
    // The oscillator is tuned from the velocity's output times nothing: every key is one pitch.
    auto stuck = tone(":pitch");
    const std::string arc = ":a1 , ";
    stuck.replace(stuck.find(arc), arc.size(), "");
    const auto json = parsed(bench.play(stuck, {48, 60}, {1.0}));
    assert(json["remarks"].size() == 1);
    assert(json["remarks"][0].toString().startsWith("keys 48 and 60 sound exactly the same"));

    // And with no velocity, the same key at two velocities is one sound.
    auto flat = tone(":pitch");
    const std::string level = ":a3 , ";
    flat.replace(flat.find(level), level.size(), "");
    const auto even = parsed(bench.play(flat, {60}, {0.5, 1.0}));
    std::printf("  %s\n", juce::JSON::toString(even["remarks"], true).toRawUTF8());
    assert(even["remarks"].size() == 1);
}

void testATransposedInstrument(Bench& bench)
{
    // The note reaches the oscillator times 1.2599, which is 4 semitones up; then an octave, which is no fault.
    const auto at = [](const std::string& factor)
    {
        auto turtle = tone(":up", ":up a val:ControlMultiply ; val:b " + factor + " .\n:a0 a val:Arc ; val:from [ val:node :pitch ; val:port \"out\" ] ; val:to [ val:node :up ; val:port \"a\" ] .\n");
        const std::string list = "val:element :pitch , ", arcs = "val:arc :a1 , ";
        turtle.replace(turtle.find(list), list.size(), list + ":up , ");
        turtle.replace(turtle.find(arcs), arcs.size(), arcs + ":a0 , ");
        return turtle;
    };
    const auto third = parsed(bench.play(at("1.2599"), {50, 60, 67, 72}, {1.0}));
    assert(third["remarks"].size() == 1);
    const auto said = third["remarks"][0].toString();
    assert(said.contains("on 4 of 4") && said.contains("4 semitones above") && said.contains("by 0.7937"));
    assert(parsed(bench.play(at("2.0"), {50, 60, 67, 72}, {1.0}))["remarks"].size() == 0);
}

void testNeighboursThatDiffer(Bench& bench)
{
    // A reverb answers each frequency differently, so a held note comes out louder or softer by where it falls.
    const auto through = [](const std::string& element)
    {
        auto turtle = tone(":pitch", ":room " + element + " .\n:a5 a val:Arc ; val:from [ val:node :room ; val:port \"out\" ] ; val:to [ val:node :out ; val:port \"in\" ] .\n");
        const std::string list = "val:element :pitch , ", arcs = "val:arc :a1 , ", old = "val:to [ val:node :out ; val:port \"in\" ] .";
        turtle.replace(turtle.find(old), old.size(), "val:to [ val:node :room ; val:port \"in\" ] .");
        turtle.replace(turtle.find(list), list.size(), list + ":room , ");
        turtle.replace(turtle.find(arcs), arcs.size(), arcs + ":a5 , ");
        return turtle;
    };
    const std::vector<int> keys{60, 61, 62, 63, 64, 65, 66, 67};
    const auto roomy = parsed(bench.play(through("a val:Reverb ; val:mix 0.5"), keys, {1.0}));
    std::printf("  %s\n", juce::JSON::toString(roomy["remarks"], true).toRawUTF8());
    assert(roomy["remarks"].size() == 1 && roomy["remarks"][0].toString().startsWith("uneven: keys "));
    assert(parsed(bench.play(through("a val:Reverb ; val:mix 0.0"), keys, {1.0}))["remarks"].size() == 0);
    assert(parsed(bench.play(through("a val:Reverb ; val:mix 0.5"), {60, 62, 64, 66}, {1.0}))["remarks"].size() == 0);   // no neighbours asked for
}

void testFilesAndRefusals(Bench& bench)
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("valis-keys", "");
    const auto json = parsed(bench.play(tone(":pitch"), {60}, {0.5}, 1.0, folder.getFullPathName().toStdString()));
    const juce::File file(json["rows"][0]["path"].toString());
    assert(file.existsAsFile() && file.getFileName() == "key60-v0.5.wav" && file.getSize() > 48000);
    assert(json["loudness"].isVoid());                                   // one key has nothing to be compared with
    file.deleteFile();
    folder.deleteFile();                                                 // empty again

    const auto refused = [&](const std::vector<int>& keys, const std::vector<double>& velocities, double seconds, const char* why)
    {
        const auto r = bench.play(tone(":pitch"), keys, velocities, seconds);
        assert(! r.ok && r.diagnostics.front().message.find(why) != std::string::npos);
    };
    refused({}, {1.0}, 1.0, "at least one key");
    refused({60}, {}, 1.0, "at least one key");
    refused({128}, {1.0}, 1.0, "128 does not");
    refused({60}, {0.0}, 1.0, "a velocity lies");
    refused({60}, {1.0}, 21.0, "seconds lies");
    refused(std::vector<int>(65, 60), {1.0}, 1.0, "64 is the most");
    assert(! OpDispatcher(bench.context).playKeys({}, {60}, {1.0}, 1.0, "", "").ok);
}

} // namespace

/// Bodies made of a few narrow resonances once put up to 13 LU between neighbouring keys of these three.
void testShippedStringsAreEven(Bench& bench)
{
    for (const auto& [name, low, high, most] : { std::tuple{ "nylon-guitar", 48, 72, 3.0 }, std::tuple{ "violins", 55, 79, 6.0 }, std::tuple{ "guitarron", 28, 52, 3.0 } })
    {
        const auto text = juce::File(VALIS_CIRCUITS_DIR).getChildFile(juce::String(name) + ".ttl").loadFileAsString().toStdString();
        std::vector<int> keys;
        for (int k = low; k <= high; ++k) keys.push_back(k);
        const auto rows = parsed(bench.play(text, keys, {0.8}))["rows"];
        assert(rows.size() == static_cast<int>(keys.size()));
        double worst = 0.0;
        for (int i = 1; i < rows.size(); ++i)
            worst = std::max(worst, std::abs(static_cast<double>(rows[i]["lufs"]) - static_cast<double>(rows[i - 1]["lufs"])));
        std::printf("  %s: neighbours at most %.1f LU apart\n", name, worst);
        assert(worst < most);
    }
}

int main()
{
    Bench bench;
    testTheTable(bench);
    testKeysThatAreAlike(bench);
    testATransposedInstrument(bench);
    testNeighboursThatDiffer(bench);
    testFilesAndRefusals(bench);
    testShippedStringsAreEven(bench);
    std::printf("PlayKeysTest passed\n");
    return 0;
}
