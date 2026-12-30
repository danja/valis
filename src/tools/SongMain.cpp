// src/tools/SongMain.cpp
//
// valis-song - renders and mixes a song file. The same operations as the MCP tools read_song, render_song and mix_song,
// for a script that has no server to call: no GUI, no host, no audio device. The reply is the operation's JSON.

#include "valis/DspElement.h"
#include "valis/Ontology.h"
#include "valis/Ops.h"

#include <juce_core/juce_core.h>

#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace {

void usage()
{
    std::puts(
        "valis-song - render and mix a song file (a Turtle file with one val:Song; see docs/songs.md)\n"
        "\n"
        "  valis-song check  <song.ttl>\n"
        "  valis-song score  <song.ttl> [--only a,b]\n"
        "  valis-song render <song.ttl> [--only a,b] [--workers N]\n"
        "  valis-song build  <song.ttl> [--all] [--save NAME] [--compare NAME]\n"
        "  valis-song stems  <song.ttl>\n"
        "  valis-song quality <song.ttl> [--mix file.wav | --arc] [--save NAME] [--compare NAME] [--brief]\n"
        "  valis-song reaper <song.ttl> [--midi] [--output file.rpp] [--overwrite]\n"
        "  valis-song transmission <song.ttl> [--only a,b] [--projects-only] [--takes N]\n"
        "  valis-song mix    <song.ttl> [--version vN] [--arc] [--lufs N] [--overwrite]\n"
        "  valis-song tune   <song.ttl> --aim NAME [--amount N] | --target FIGURE=VALUE  --knob \"STEM.level [LOW HIGH]\" [--knob ...] [--arc] [--tries N] [--dry-run]\n"
        "\n"
        "check prints the layout and any file the song names that is missing, and lists the sounds in the song's samples/\n"
        "folder with their credits, warning about any with no credit record or a licence a release cannot use. build scores the song,\n"
        "renders the parts that changed since the last build (--all: every one) and gives the stem and quality checks, in brief. stems compares each rendered wav with its\n"
        "MIDI file, bar by bar, and reports silence where there are notes, clipping and non-finite samples. quality checks the song as music from its stems: how much the\n"
        "sections differ, attacks per beat, which parts cover which, what repeats, and loudness, with hints where a limit is passed. It adds the stems up as mix\n"
        "does, or measures a finished --mix. It tests the song's promises (val:Promise). --save keeps the report as checks/NAME.json beside the\n"
        "song and --compare NAME adds what changed since that one. It finds Jiggy, whose check it runs, at $JIGGY_DIR (else ~/github/jiggy). render writes one wav per stem to wavs/\n"
        "beside the song file. mix writes mixes/<title>-<version>.wav and will not replace an existing one unless\n"
        "--overwrite. tune turns up to three knobs of the mix (STEM.level, STEM.pan, STEM.highpass, room, drive) toward an aim such as\n"
        "less-mud and reports the values; it writes nothing. Both take --wavs <dir>; mix takes --output <file>. Relative paths are read against the working\n"
        "directory. transmission renders the parts a Downspout plugin plays (val:plugin) with Transmission, to wavs/ like\n"
        "render, keeping each part's Transmission project in transmission/ beside the song; --takes N renders N versions of each\n"
        "part instead, each with another seed, to takes/, and measures their notes. It finds Transmission at\n"
        "$TRANSMISSION_DIR (else ~/github/transmission) and its addon at $TRANSMISSION_NATIVE_ADDON. The reply is JSON on standard output; a failure is a message on standard error and exit status 1.");
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.size() < 2 || args[0] == "-h" || args[0] == "--help")
    {
        usage();
        return args.empty() ? 1 : 0;
    }

    const std::string command = args[0], song = args[1];
    std::vector<std::string> only;
    std::string version, wavs, output, finished, save, compare;
    std::optional<double> lufs;
    valis::SongTuneRequest tuning;
    bool dryRun = false;
    int workers = 3;
    int takes = 1;
    bool arc = false, overwrite = false, midi = false, projectsOnly = false, brief = false, all = false;
    for (std::size_t i = 2; i < args.size(); ++i)
    {
        const auto& a = args[i];
        const auto next = [&]() -> std::string { return i + 1 < args.size() ? args[++i] : std::string(); };
        if (a == "--only")
        {
            for (const auto& name : juce::StringArray::fromTokens(juce::String(next()), ",", ""))
                only.push_back(name.toStdString());
        }
        else if (a == "--workers")   workers = std::stoi(next());
        else if (a == "--version")   version = next();
        else if (a == "--lufs")      lufs = std::stod(next());
        else if (a == "--wavs")      wavs = next();
        else if (a == "--mix")       finished = next();
        else if (a == "--save")      save = next();
        else if (a == "--compare")   compare = next();
        else if (a == "--brief")     brief = true;
        else if (a == "--aim")       tuning.wish.aim = next();
        else if (a == "--amount")    tuning.wish.amount = std::stod(next());
        else if (a == "--knob")      tuning.knobs.push_back(next());
        else if (a == "--tries")     tuning.options.tries = std::stoi(next());
        else if (a == "--dry-run")   dryRun = true;
        else if (a == "--target")
        {
            const juce::String pair(next());
            tuning.wish.targets[pair.upToFirstOccurrenceOf("=", false, false).toStdString()] = pair.fromFirstOccurrenceOf("=", false, false).getDoubleValue();
        }
        else if (a == "--all")       all = true;
        else if (a == "--output")    output = next();
        else if (a == "--arc")       arc = true;
        else if (a == "--overwrite") overwrite = true;
        else if (a == "--midi")      midi = true;
        else if (a == "--projects-only") projectsOnly = true;
        else if (a == "--takes")     takes = std::stoi(next());
        else
        {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
            return 1;
        }
    }

    valis::Ontology ontology;
    std::vector<std::string> ontologyErrors;
    ontology.loadUnits(VALIS_VOCABS_DIR "/lv2/units.ttl", ontologyErrors);
    if (! ontology.loadFile(VALIS_VOCABS_DIR "/valis.ttl", ontologyErrors))
    {
        for (const auto& e : ontologyErrors)
            std::fprintf(stderr, "ontology: %s\n", e.c_str());
        return 1;
    }
    const auto registry = valis::makeDefaultRegistry();

    valis::OpContext context;
    context.ontology = &ontology;
    context.registry = &registry;
    const valis::OpDispatcher ops(context);

    valis::OpResult result;
    if (command == "check")        result = ops.readSong(song);
    else if (command == "render")  result = ops.renderSong(song, only, workers, wavs);
    else if (command == "build")   result = ops.buildSong(song, save, compare, all, workers);
    else if (command == "score")   result = ops.scoreSong(song, only);
    else if (command == "reaper")  result = ops.reaperProject(song, wavs, output, overwrite, midi);
    else if (command == "transmission") result = ops.transmissionParts(song, only, wavs, ! projectsOnly, takes);
    else if (command == "stems")   result = ops.checkSongStems(song, wavs);
    else if (command == "quality") result = ops.songQuality(song, wavs, finished, arc, save, compare, brief);
    else if (command == "tune")
    {
        tuning.mix.arc = arc;
        tuning.mix.loudness = lufs;
        result = ops.tuneMix(song, tuning, dryRun, wavs);
    }
    else if (command == "mix")     result = ops.mixSong(song, version, arc, lufs, overwrite, wavs, output);
    else
    {
        usage();
        return 1;
    }

    if (! result.ok)
    {
        for (const auto& d : result.diagnostics)
            std::fprintf(stderr, "%s\n", d.message.c_str());
        return 1;
    }
    std::puts(result.value.c_str());
    return 0;
}
