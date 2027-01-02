// src/ops/SongBuild.cpp
#include "valis/SongBuild.h"

#include "valis/MidiScore.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>

namespace valis {

namespace {

/// FNV-1a. It tells one version of a file from the next and is no defence against anybody.
struct Hash
{
    std::uint64_t value = 14695981039346656037ull;

    void add(const void* data, std::size_t size)
    {
        for (std::size_t i = 0; i < size; ++i)
            value = (value ^ static_cast<const unsigned char*>(data)[i]) * 1099511628211ull;
    }
    void add(const juce::String& text) { add(text.toRawUTF8(), text.getNumBytesAsUTF8() + 1); }
    juce::String text() const { return juce::String::toHexString(static_cast<juce::int64>(value)); }
};

juce::File under(const juce::File& directory, const std::string& path)
{
    return juce::File::isAbsolutePath(juce::String(path)) ? juce::File(juce::String(path)) : directory.getChildFile(juce::String(path));
}

juce::File wavOf(const std::string& wavDirectory, const SongStem& stem)
{
    return juce::File(juce::String(wavDirectory)).getChildFile(juce::String(stem.name) + ".wav");
}

juce::File recordIn(const std::string& wavDirectory) { return juce::File(juce::String(wavDirectory)).getChildFile(".rendered.json"); }

/// Size and time of writing. Not juce::File's time, which is in whole seconds: two stems of one song are the same size and can be written in the same second.
juce::String stamp(const juce::File& file)
{
    std::error_code none;
    const auto written = std::filesystem::last_write_time(file.getFullPathName().toStdString(), none);
    return juce::String(file.getSize()) + " " + juce::String(static_cast<juce::int64>(written.time_since_epoch().count()));
}

/// What a stem is made from.
juce::String inputsOf(const Song& song, const SongStem& stem, const juce::File& directory, const std::string& wavDirectory)
{
    Hash hash;
    const auto add = [&](const juce::File& file)
    {
        juce::MemoryBlock bytes;
        file.loadFileAsData(bytes);
        hash.add(file.getFullPathName());
        hash.add(bytes.getData(), bytes.getSize());
        return bytes;
    };
    hash.add(juce::String(song.tempo) + " " + juce::String(song.renderSeconds()));
    if (! stem.singer.empty())              // a part without one keeps the hash it had, and its stem
        hash.add(juce::String(stem.singer));
    const auto circuit = stem.circuit.empty() ? juce::String() : add(under(directory, stem.circuit)).toString();
    if (! stem.midi.empty())
        add(under(directory, stem.midi));
    if (const auto* source = stem.isReturn ? song.findStem(stem.source) : nullptr)
        hash.add(stamp(wavOf(wavDirectory, *source)));
    for (const auto& move : song.movesOf(stem.name))
    {
        hash.add(juce::String(move.knob));
        for (const double value : {move.startSeconds, move.endSeconds, move.fromValue, move.toValue})
            hash.add(&value, sizeof value);
    }
    if (circuit.contains("samples/"))
    {
        auto files = directory.getChildFile("samples").findChildFiles(juce::File::findFiles, true);
        files.sort();
        for (const auto& file : files)
            hash.add(file.getFileName() + " " + stamp(file));
    }
    return hash.text();
}

} // namespace

std::vector<std::string> staleParts(const Song& song, const std::string& songDirectory, const std::string& wavDirectory)
{
    const juce::File directory{ juce::String(songDirectory) };
    const auto record = juce::JSON::parse(recordIn(wavDirectory));
    const auto changed = [&](const SongStem& stem)
    {
        const auto was = record[juce::Identifier(stem.name)];
        const auto wav = wavOf(wavDirectory, stem);
        return ! wav.existsAsFile() || was["wav"].toString() != stamp(wav) || was["inputs"].toString() != inputsOf(song, stem, directory, wavDirectory);
    };
    std::vector<std::string> parts;
    for (const auto& part : song.stems)
        if (! part.isReturn
            && std::any_of(song.stems.begin(), song.stems.end(),
                           [&](const SongStem& s) { return ((&s == &part && ! part.recorded) || (s.isReturn && s.source == part.name)) && changed(s); }))
            parts.push_back(part.name);
    return parts;
}

std::vector<std::string> unheardMoves(const Song& song, const std::string& songDirectory)
{
    constexpr double kRate = 1000.0;    // positions in milliseconds are close enough here
    std::vector<std::string> found;
    for (const auto& move : song.moves)
    {
        const auto* stem = song.findStem(move.stem);
        const auto* player = stem->isReturn ? song.findStem(stem->source) : stem;
        std::vector<TimedNote> events;
        std::string error;
        if (player->recorded || ! readMidiScore(under(juce::File(juce::String(songDirectory)), player->midi).getFullPathName().toStdString(), song.tempo, kRate, events, error))
            continue;
        Song one = song;
        one.moves = {move};
        const auto span = one.movesOf(move.stem).front();
        int held = 0;
        bool heard = false;
        for (const auto& event : events)
        {
            const double at = static_cast<double>(event.sample) / kRate;
            if (at >= span.endSeconds - 0.01)
                break;
            held = std::max(0, held + (event.on ? 1 : -1));
            heard = heard || (event.on ? at >= span.startSeconds - 0.01 : at > span.startSeconds + 0.01);
        }
        if (! heard && held == 0)
            found.push_back("the move of " + move.stem + "'s " + move.knob + " from " + move.section + " to " + move.toSection + " is not heard: "
                            + player->name + " plays no note there");
    }
    return found;
}

bool recordStems(const Song& song, const std::string& songDirectory, const std::string& wavDirectory, const std::vector<std::string>& parts)
{
    const juce::File directory{ juce::String(songDirectory) };
    auto record = juce::JSON::parse(recordIn(wavDirectory));
    if (record.getDynamicObject() == nullptr)
        record = juce::var(new juce::DynamicObject());
    for (const auto& stem : song.stems)
        if (std::find(parts.begin(), parts.end(), stem.isReturn ? stem.source : stem.name) != parts.end())
        {
            auto* entry = new juce::DynamicObject();
            entry->setProperty("inputs", inputsOf(song, stem, directory, wavDirectory));
            entry->setProperty("wav", stamp(wavOf(wavDirectory, stem)));
            record.getDynamicObject()->setProperty(juce::Identifier(stem.name), juce::var(entry));
        }
    return recordIn(wavDirectory).replaceWithText(juce::JSON::toString(record));
}

} // namespace valis
