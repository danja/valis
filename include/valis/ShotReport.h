// include/valis/ShotReport.h
//
// The three valis-shot measurements as functions that return JSON, so the command line tool, the operation surface
// and the MCP server share one implementation. Ideas from earshot (https://github.com/Leonxlnx/earshot); see docs/shot.md.
//
// A path is read relative to the working directory unless absolute. Only the first ten minutes of a file are read, to
// bound the memory. Message thread only: listen runs neural models for hundreds of milliseconds.

#pragma once

#include <string>
#include <vector>

namespace valis {

struct ShotResult
{
    bool ok = false;
    std::string json;    ///< one JSON object when ok
    std::string error;   ///< why not, when not ok
};

/// Signal analysis (as analyseSignal), BS.1770 loudness and attack and decay times, for one file.
/// `brief` gives the thirteen figures of Balance.h and the notes, about a tenth of the length for a long file.
ShotResult shotMeasure(const std::string& path, bool brief = false);

/// How far apart two renders are: multi-resolution spectral distance in dB and the loudness and length differences.
/// Also the distance with `b` brought to the loudness of `a`, which is what is left of the difference when louder is not counted,
/// and what each figure of Balance.h changed by. The sample rates must match.
ShotResult shotCompare(const std::string& pathA, const std::string& pathB);

/// What the sound is (AudioSet labels from the loudest ten seconds) and, for each sentence, how well it fits (CLAP
/// cosine and a share among the sentences). Needs -DVALIS_WITH_ONNX=ON and scripts/shot/fetch-models.sh; otherwise
/// not ok, with that reason. The models load on first use and stay in memory (about 1.1 GB on disk).
ShotResult shotListen(const std::string& path, const std::vector<std::string>& queries);

/// The one-question form of listen: is this sound "a trumpet"? The sentence is scored against twenty common rivals
/// (other instruments, a synthesizer preset, noise, a sine), and the answer is a verdict (yes at a share of 0.5 or
/// more, maybe from 0.2, else no), the share, the sentence's rank among all of them and the three closest sentences.
/// Needs the same models as listen. The answer is for the whole file, rests included; `loudestOnly` hears only its loudest ten
/// seconds, which is the fairer question for a stem that rests for much of a song.
ShotResult shotIs(const std::string& path, const std::string& sentence, bool loudestOnly = false);

/// The sound files below the folders that are nearest a sentence ("a metallic groan, slow") or another file; give one of the two. Hears the first
/// minute of each file once and keeps what it heard in soundCacheDirectory() (see SoundIndex.h). `budgetSeconds` as there. Needs CLAP, as shotIs does.
ShotResult shotFind(const std::vector<std::string>& folders, const std::string& sentence, const std::string& likeFile, int limit = 10,
                    double maxSeconds = 0.0, double budgetSeconds = 0.0);

/// Whether this build can listen, and if not why.
bool shotCanListen(std::string& reason);

}  // namespace valis
