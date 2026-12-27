// tests/shot/SoundIndexTest.cpp
//
// Searching folders by sound, with a stand-in for the model: a file's first character says which way its embedding points. What the real model hears is
// for NeuralEarsTest. This is about which files are found, in what order, and that none is heard twice.

#include "valis/ShotReport.h"
#include "valis/SoundIndex.h"

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace valis;
namespace fs = std::filesystem;

namespace {

void write(const fs::path& path, const std::string& text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string name(const FoundSound& s) { return fs::path(s.file).filename().string(); }

}  // namespace

int main()
{
    const auto root = fs::temp_directory_path() / "valis-sound-index-test";
    fs::remove_all(root);
    const auto sounds = root / "sounds", more = root / "more";
    write(sounds / "groan.wav", "a one");
    write(sounds / "deep" / "bell.OGG", "b two");
    write(sounds / "deep" / "between.flac", "c three");
    write(sounds / "long.wav", "a long");
    write(sounds / "broken.wav", "x");
    write(sounds / "groan.txt", "a not a sound");
    write(sounds / ".hidden" / "secret.wav", "a hidden");
    write(more / "copy-of-groan.wav", "a one");
    write(more / "copy-of-groan.json", R"({"license":"CC0","author":"someone"})");

    std::vector<std::string> heard;
    const auto hear = [&](const std::string& path)
    {
        heard.push_back(path);
        std::string text;
        std::getline(std::ifstream(path), text);
        HeardSound s;
        s.seconds = text == "a long" ? 90.0 : 2.0;
        if (text[0] == 'a') s.embedding = {1.0f, 0.0f};
        else if (text[0] == 'b') s.embedding = {0.0f, 1.0f};
        else if (text[0] == 'c') s.embedding = {0.6f, 0.8f};
        else s.error = "not a sound";
        return s;
    };

    SoundSearch search;
    search.folders = {sounds.string(), more.string(), sounds.string()};    // the same folder twice finds each file once
    search.target = {1.0f, 0.0f};
    search.maxSeconds = 30.0;
    search.cacheDirectory = (root / "cache").string();

    // Best first; the copy is one sound with the credit found beside it; the text, the hidden, the long and the broken file are left out.
    auto r = findSounds(search, hear);
    assert(r.error.empty());
    assert(r.sounds.size() == 3 && r.searched == 3 && r.newlyHeard == 4 && r.left == 0);
    assert(r.sounds[0].copies.size() == 1 && r.sounds[0].license == "CC0" && r.sounds[0].author == "someone");
    assert(name(r.sounds[1]) == "between.flac" && r.sounds[1].match > 0.59f && r.sounds[1].match < 0.61f && r.sounds[1].license.empty());
    assert(name(r.sounds[2]) == "bell.OGG" && r.sounds[2].seconds > 1.9);
    assert(r.unreadable.size() == 1 && r.unreadable[0].find("broken.wav: not a sound") != std::string::npos);
    assert(heard.size() == 5);

    // Nothing is heard again, even after a rename; only the file that could not be read is tried once more.
    heard.clear();
    fs::rename(sounds / "deep" / "bell.OGG", sounds / "renamed.ogg");
    search.target = {0.0f, 1.0f};
    r = findSounds(search, hear);
    assert(r.newlyHeard == 0 && heard.size() == 1 && name(r.sounds[0]) == "renamed.ogg");

    // A file searched from is not its own answer, and nor is a copy of it.
    search.target = {1.0f, 0.0f};
    search.leaveOut = (sounds / "groan.wav").string();
    r = findSounds(search, hear);
    assert(name(r.sounds[0]) == "between.flac" && r.searched == 2);
    search.leaveOut.clear();

    search.limit = 1;
    assert(findSounds(search, hear).sounds.size() == 1);
    search.limit = 10;

    // A changed file is a new sound, and a damaged cache file is made again.
    heard.clear();
    write(sounds / "deep" / "between.flac", "b changed");
    for (const auto& f : fs::directory_iterator(root / "cache"))
        write(f.path(), "short");
    r = findSounds(search, hear);
    assert(r.newlyHeard == 4 && r.sounds.back().match < 0.01f);

    // Out of time: what is known is searched and the rest is counted, not lost.
    write(more / "new-1.wav", "a new 1");
    write(more / "new-2.wav", "a new 2");
    search.budgetSeconds = 1.0e-9;
    r = findSounds(search, hear);
    assert(r.left >= 2 && r.newlyHeard == 0 && r.searched == 3);
    search.budgetSeconds = 0.0;

    // Refusals say why.
    search.folders = {(root / "nowhere").string()};
    assert(findSounds(search, hear).error.find("no folder at") != std::string::npos);
    search.folders.clear();
    assert(findSounds(search, hear).error.find("a folder to search") != std::string::npos);
    assert(shotFind({sounds.string()}, "", "").error.find("either a sentence") != std::string::npos);
    assert(shotFind({sounds.string()}, "a bell", "x.wav").error.find("either a sentence") != std::string::npos);
#ifndef VALIS_WITH_ONNX
    assert(shotFind({sounds.string()}, "a bell", "").error.find("VALIS_WITH_ONNX") != std::string::npos);
#endif

    fs::remove_all(root);
    std::puts("SoundIndexTest PASSED");
    return 0;
}
