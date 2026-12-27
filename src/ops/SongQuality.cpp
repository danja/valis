// src/ops/SongQuality.cpp
#include "valis/SongQuality.h"

#include "valis/SongMix.h"

#include <juce_core/juce_core.h>

#include <cstdlib>

namespace valis {

namespace {

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [key, value] : fields)
        o->setProperty(key, value);
    return juce::var(o);
}

} // namespace

bool songQualityFile(const Song& song, const std::string& songDirectory, const std::string& wavDirectory, const SongQualityOptions& options,
                     std::string& json, std::vector<std::string>& missing, std::string& error)
{
    auto stems = readMixStems(song, wavDirectory, missing);
    if (stems.empty())
    {
        error = "no stem wavs in " + wavDirectory + " (render the song first)";
        return false;
    }
    std::vector<double> gains;
    std::vector<MixStemReport> levels;
    if (! songmix::stemGains(stems, stems.front().audio.sampleRate, gains, levels, error))
        return false;

    juce::Array<juce::var> parts;
    for (std::size_t k = 0; k < stems.size(); ++k)
    {
        const auto& stem = *song.findStem(stems[k].name);
        const auto [left, right] = songmix::sideGains(gains[k], stem.pan);
        auto part = object({ { "name", juce::String(stem.name) }, { "audio", juce::String(wavDirectory + "/" + stem.name + ".wav") },
                             { "gain", juce::Array<juce::var>{ left, right } }, { "highpassHz", stem.highpass } });
        if (stem.isReturn)
            part.getDynamicObject()->setProperty("derived", true);
        else if (! stem.midi.empty())
        {
            const auto midi = juce::File(juce::String(songDirectory)).getChildFile(juce::String(stem.midi));
            // A part recorded elsewhere may name notes that were never written out. It is then judged by its sound.
            if (midi.existsAsFile())
                part.getDynamicObject()->setProperty("midi", midi.getFullPathName());
        }
        parts.add(part);
    }

    juce::Array<juce::var> bars, sections;
    for (int bar = 0; bar < song.totalBars(); ++bar)
        bars.add(object({ { "seconds", bar * song.barSeconds() }, { "beats", song.beatsPerBar } }));
    for (const auto& s : song.sections)
    {
        auto section = object({ { "name", juce::String(s.name) }, { "fromBar", s.firstBar + 1 }, { "bars", s.bars } });
        if (options.arc)
            section.getDynamicObject()->setProperty("gainDb", s.level);
        sections.add(section);
    }

    auto root = object({ { "bars", bars }, { "endSeconds", song.seconds() }, { "sections", sections }, { "parts", parts } });
    auto& fields = *root.getDynamicObject();
    if (! options.mixPath.empty())
        fields.setProperty("mix", juce::String(options.mixPath));
    if (! song.promises.empty())
    {
        juce::Array<juce::var> promises;
        for (const auto& p : song.promises)
        {
            auto promise = object({ { "measure", juce::String(p.measure) } });
            for (const auto& [key, name] : { std::pair{ "part", p.part }, { "section", p.section }, { "than", p.than } })
                if (! name.empty())
                    promise.getDynamicObject()->setProperty(key, juce::String(name));
            for (const auto& [key, limit] : { std::pair{ "atLeast", p.atLeast }, { "atMost", p.atMost } })
                if (limit)
                    promise.getDynamicObject()->setProperty(key, *limit);
            promises.add(promise);
        }
        fields.setProperty("promises", promises);
    }
    if (! options.before.empty())
        fields.setProperty("before", juce::String(options.before));
    if (! options.save.empty())
        fields.setProperty("save", juce::String(options.save));
    if (options.brief)
        fields.setProperty("brief", true);
    json = juce::JSON::toString(root).toStdString();
    return true;
}

SongQualityResult checkSongQuality(const Song& song, const std::string& songDirectory, const std::string& wavDirectory,
                                   const SongQualityOptions& options)
{
    SongQualityResult result;
    const char* named = std::getenv("JIGGY_DIR");
    const auto jiggy = ! options.jiggy.empty() ? juce::String(options.jiggy)
        : named != nullptr && *named != '\0' ? juce::String(named)
        : juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName() + "/github/jiggy";
    const auto check = jiggy + "/bin/song-check.js";
    if (! juce::File(check).existsAsFile())
    {
        result.error = "Jiggy's song check is not at " + check.toStdString() + " (set JIGGY_DIR)";
        return result;
    }

    std::string json;
    if (! songQualityFile(song, songDirectory, wavDirectory, options, json, result.missing, result.error))
        return result;
    const juce::TemporaryFile temporary(".json");
    if (! temporary.getFile().replaceWithText(juce::String::fromUTF8(json.c_str())))
    {
        result.error = "could not write " + temporary.getFile().getFullPathName().toStdString();
        return result;
    }

    juce::ChildProcess child;
    if (! child.start(juce::StringArray{ "node", check, temporary.getFile().getFullPathName() }, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
    {
        result.error = "could not run node";
        return result;
    }
    const auto output = child.readAllProcessOutput();
    child.waitForProcessToFinish(-1);
    if (child.getExitCode() != 0)
    {
        result.error = "the song check failed: " + output.trim().toStdString();
        return result;
    }
    // node may print a warning of its own before the result.
    result.json = output.fromFirstOccurrenceOf("{", true, false).toStdString();
    result.ok = true;
    return result;
}

} // namespace valis
