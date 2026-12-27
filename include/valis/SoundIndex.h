// include/valis/SoundIndex.h
//
// Finding sound files by what they sound like. Each file is turned once into an embedding (a list of numbers of length 1, near another when the
// sounds are alike), which is kept in a cache folder under the hash of the file's content, so a file that is moved, renamed or copied is not heard
// again. The model that makes the embeddings is passed in: this file reads directories, credits and the cache only. Not for the audio thread.
//
// The idea of searching a library by a sentence or by another sound is AudioMuse-AI's (https://github.com/NeptuneHub/AudioMuse-AI); no code is.

#pragma once

#include <functional>
#include <string>
#include <vector>

namespace valis {

struct HeardSound
{
    std::vector<float> embedding;   ///< of length 1; empty if the file could not be read
    double seconds = 0.0;
    std::string error;              ///< why the embedding is empty
};

struct SoundSearch
{
    std::vector<std::string> folders;     ///< searched with everything below them; hidden folders are left out
    std::vector<float> target;            ///< the embedding to be near
    std::string leaveOut;                 ///< a file that is not to be found, by its content: the one searched from
    int limit = 10;
    double maxSeconds = 0.0;              ///< leave out sounds longer than this; 0 for any length
    double budgetSeconds = 0.0;           ///< start hearing no new file after this long; 0 for no limit
    std::string cacheDirectory;           ///< one per model, since embeddings of two models cannot be compared
};

struct FoundSound
{
    std::string file;
    std::vector<std::string> copies;      ///< other files with the same content
    double seconds = 0.0;
    float match = 0.0f;                   ///< cosine with the target: compare it within one search only
    std::string license, author;          ///< from the .json beside the file, empty if it has none
};

struct SoundSearchResult
{
    std::string error;                    ///< not empty when the search could not be made
    std::vector<FoundSound> sounds;       ///< best first
    int searched = 0;                     ///< different sounds compared
    int newlyHeard = 0;
    int left = 0;                         ///< not heard yet, because the time ran out: search again to go on
    std::vector<std::string> unreadable;  ///< "file: reason"
};

SoundSearchResult findSounds(const SoundSearch& search, const std::function<HeardSound(const std::string& path)>& hear);

/// $XDG_CACHE_HOME/valis/sounds, else ~/.cache/valis/sounds.
std::string soundCacheDirectory();

}  // namespace valis
