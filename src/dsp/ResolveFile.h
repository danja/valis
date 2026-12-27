// src/dsp/ResolveFile.h
//
// Where a path named in a circuit points. Only juce_core, so the UI can ask the
// same question the elements do without linking the audio formats.

#pragma once

#include <juce_core/juce_core.h>

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace valis::dsp {

/// The folders this thread searches first, set by ScopedFileSearch.
inline std::vector<juce::File>& threadSearchFolders()
{
    thread_local std::vector<juce::File> folders;
    return folders;
}

/// While one is alive, a relative path named by a circuit on this thread is looked for in these folders before
/// anywhere else: the circuit file's own folder and, for a song, the song's folder. A circuit is loaded and played on
/// the thread that renders it, so each of a song's render workers can hold its own.
class ScopedFileSearch
{
public:
    explicit ScopedFileSearch(std::vector<juce::File> folders) : saved(std::move(threadSearchFolders()))
    {
        threadSearchFolders() = std::move(folders);
    }
    ~ScopedFileSearch() { threadSearchFolders() = std::move(saved); }
    ScopedFileSearch(const ScopedFileSearch&) = delete;
    ScopedFileSearch& operator=(const ScopedFileSearch&) = delete;

private:
    std::vector<juce::File> saved;
};

/// The folder of the file a circuit came from, for a ScopedFileSearch; none if it came from no file.
inline std::vector<juce::File> foldersBeside(const std::string& circuitFile)
{
    if (! juce::File::isAbsolutePath(juce::String(circuitFile)))
        return {};
    return {juce::File(juce::String(circuitFile)).getParentDirectory()};
}

/// The folders named by the environment variable VALIS_FILE_DIRS, separated by ':'. It does for a whole process what
/// ScopedFileSearch does for a thread: valis-song sets it for the Valis plugin it runs inside Transmission, which is
/// handed the circuit as text and so does not know where the file was.
inline std::vector<juce::File> environmentSearchFolders()
{
    std::vector<juce::File> folders;
    const auto text = juce::SystemStats::getEnvironmentVariable("VALIS_FILE_DIRS", {});
    for (const auto& folder : juce::StringArray::fromTokens(text, ":", ""))
        if (juce::File::isAbsolutePath(folder))
            folders.emplace_back(folder);
    return folders;
}

/// A relative path is looked for in the circuit's and the song's folders (when they are known), then the working
/// directory, then the shipped examples and the Valis folder. If it is in none of them, the answer is the path under
/// the working directory, which is what an error names.
inline juce::File resolveFile(std::string_view path)
{
    const juce::String text{std::string(path)};

    if (text.startsWith("~/"))
        return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                   .getChildFile(text.substring(2));

    if (juce::File::isAbsolutePath(text))
        return juce::File(text);

    for (const auto& folder : threadSearchFolders())
        if (const auto inFolder = folder.getChildFile(text); inFolder.existsAsFile())
            return inFolder;

    for (const auto& folder : environmentSearchFolders())
        if (const auto inFolder = folder.getChildFile(text); inFolder.existsAsFile())
            return inFolder;

    const auto relative = juce::File::getCurrentWorkingDirectory().getChildFile(text);
    if (relative.existsAsFile())
        return relative;

    const auto shipped = juce::File(VALIS_CIRCUITS_DIR).getChildFile(text);
    if (shipped.existsAsFile())
        return shipped;

    const auto root = juce::File(VALIS_ROOT_DIR).getChildFile(text);
    if (root.existsAsFile())
        return root;

    return relative;
}

}  // namespace valis::dsp
