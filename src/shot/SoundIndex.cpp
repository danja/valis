// src/shot/SoundIndex.cpp

#include "valis/SoundIndex.h"

#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <numeric>

namespace valis {
namespace {

namespace fs = std::filesystem;

/// Past this a folder is probably not one of samples, and hashing it would outlast a caller's patience.
constexpr std::size_t kMostFiles = 2000;

std::string hashOf(const juce::File& file)
{
    juce::FileInputStream stream(file);
    return stream.openedOk() ? juce::SHA256(stream).toHexString().toStdString() : std::string();
}

/// The cache file: the length in seconds, then the embedding, as 32-bit floats.
bool readCached(const juce::File& file, std::size_t dimensions, HeardSound& sound)
{
    juce::MemoryBlock block;
    if (! file.existsAsFile() || ! file.loadFileAsData(block) || block.getSize() != (dimensions + 1) * sizeof(float))
        return false;
    std::vector<float> values(dimensions + 1);
    std::memcpy(values.data(), block.getData(), block.getSize());
    sound.seconds = values.front();
    sound.embedding.assign(values.begin() + 1, values.end());
    return true;
}

bool writeCached(const juce::File& file, const HeardSound& sound)
{
    std::vector<float> values{static_cast<float>(sound.seconds)};
    values.insert(values.end(), sound.embedding.begin(), sound.embedding.end());
    // Through a temporary file, so another search never reads half of one.
    return file.replaceWithData(values.data(), values.size() * sizeof(float));
}

bool isSound(const fs::path& path)
{
    const auto extension = juce::String(path.extension().string()).toLowerCase();
    return juce::StringArray{".wav", ".flac", ".ogg", ".aif", ".aiff", ".mp3"}.contains(extension);
}

/// Every sound file below the folder, in order of path. Links to folders are not followed.
std::string collect(const std::string& folder, std::vector<std::string>& files)
{
    const auto root = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(folder));
    if (! root.isDirectory())
        return "no folder at " + root.getFullPathName().toStdString();
    std::error_code error;
    fs::recursive_directory_iterator at(root.getFullPathName().toStdString(), fs::directory_options::skip_permission_denied, error), end;
    for (; ! error && at != end; at.increment(error))
    {
        std::error_code ignored;
        if (at->path().filename().string().front() == '.')
        {
            if (at->is_directory(ignored))
                at.disable_recursion_pending();
        }
        else if (at->is_regular_file(ignored) && isSound(at->path()))
            files.push_back(at->path().string());
        if (files.size() > kMostFiles)
            return "more than " + std::to_string(kMostFiles) + " sound files: name smaller folders";
    }
    return error ? "could not read " + folder + ": " + error.message() : std::string();
}

}  // namespace

std::string soundCacheDirectory()
{
    const char* cache = std::getenv("XDG_CACHE_HOME");
    const auto base = cache != nullptr && *cache != 0 ? juce::File(juce::String(cache))
                                                      : juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".cache");
    return base.getChildFile("valis/sounds").getFullPathName().toStdString();
}

SoundSearchResult findSounds(const SoundSearch& search, const std::function<HeardSound(const std::string&)>& hear)
{
    SoundSearchResult result;
    const auto fail = [&](std::string why) { result.error = std::move(why); return result; };
    if (search.folders.empty())
        return fail("a folder to search is needed");
    if (search.target.empty())
        return fail("nothing to search for");

    std::vector<std::string> files;
    for (const auto& folder : search.folders)
        if (auto error = collect(folder, files); ! error.empty())
            return fail(error);
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());

    const juce::File cache{juce::String(search.cacheDirectory)};
    if (! cache.createDirectory())
        return fail("could not make the folder " + search.cacheDirectory);

    // One entry for each different content, holding every file that has it.
    std::vector<std::pair<std::string, std::vector<std::string>>> contents;
    std::map<std::string, std::size_t> known;
    const auto leftOut = search.leaveOut.empty() ? std::string()
                                                 : hashOf(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(search.leaveOut)));
    for (const auto& file : files)
    {
        const auto hash = hashOf(juce::File(juce::String(file)));
        if (hash.empty())
            result.unreadable.push_back(file + ": it cannot be opened");
        else if (hash != leftOut)
        {
            const auto [at, isNew] = known.try_emplace(hash, contents.size());
            if (isNew)
                contents.push_back({hash, {}});
            contents[at->second].second.push_back(file);
        }
    }

    const auto started = std::chrono::steady_clock::now();
    for (const auto& [hash, paths] : contents)
    {
        HeardSound sound;
        const auto cached = cache.getChildFile(juce::String(hash) + ".f32");
        if (! readCached(cached, search.target.size(), sound))
        {
            const std::chrono::duration<double> spent = std::chrono::steady_clock::now() - started;
            if (search.budgetSeconds > 0.0 && spent.count() >= search.budgetSeconds)
            {
                ++result.left;
                continue;
            }
            sound = hear(paths.front());
            if (sound.embedding.empty())
            {
                result.unreadable.push_back(paths.front() + ": " + sound.error);
                continue;
            }
            if (sound.embedding.size() != search.target.size())
                return fail("the model gave embeddings of two sizes");
            if (! writeCached(cached, sound))
                return fail("could not write " + cached.getFullPathName().toStdString());
            ++result.newlyHeard;
        }
        if (search.maxSeconds > 0.0 && sound.seconds > search.maxSeconds)
            continue;
        ++result.searched;

        FoundSound found;
        found.file = paths.front();
        found.copies.assign(paths.begin() + 1, paths.end());
        found.seconds = sound.seconds;
        found.match = std::inner_product(sound.embedding.begin(), sound.embedding.end(), search.target.begin(), 0.0f);
        result.sounds.push_back(std::move(found));
    }

    std::stable_sort(result.sounds.begin(), result.sounds.end(), [](const auto& a, const auto& b) { return a.match > b.match; });
    if (result.sounds.size() > static_cast<std::size_t>(std::max(search.limit, 1)))
        result.sounds.resize(static_cast<std::size_t>(std::max(search.limit, 1)));

    // The credit may lie beside a copy and not beside the first file.
    for (auto& found : result.sounds)
    {
        auto paths = found.copies;
        paths.insert(paths.begin(), found.file);
        for (const auto& path : paths)
        {
            const auto record = juce::File(juce::String(path)).withFileExtension("json");
            const auto json = record.existsAsFile() ? juce::JSON::parse(record.loadFileAsString()) : juce::var();
            found.license = json.getProperty("license", {}).toString().toStdString();
            found.author = json.getProperty("author", {}).toString().toStdString();
            if (! found.license.empty())
                break;
        }
    }
    return result;
}

}  // namespace valis
