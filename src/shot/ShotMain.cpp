// src/shot/ShotMain.cpp
//
// valis-shot - listening for a caller that cannot hear. Ideas ported from earshot
// (https://github.com/Leonxlnx/earshot), which gives coding agents measurements of a sound in place of ears.
// The work is in valis/ShotReport.h, shared with the operation surface and so with MCP.
//
//   valis-shot measure file.wav [--brief]  one JSON object: signal, loudness, balance and envelope; or balance and notes alone
//   valis-shot compare a.wav b.wav     how far apart two renders are, in dB, and how their loudness differs
//   valis-shot is file.wav "a trumpet"  yes, maybe or no, and what it sounds closest to (CLAP against common rivals)
//   valis-shot listen file.wav [QUERY...]  what the sound is (AudioSet labels) and how well each sentence fits it;
//   valis-shot find "a slow groan" FOLDER...   the sound files nearest a sentence; --like FILE in its place for those nearest a file
//   valis-shot trace file.wav calls.partials   the recording as moving partials and noise, for a val:Partials element
//                                      is, find and listen need -DVALIS_WITH_ONNX=ON and scripts/shot/fetch-models.sh

#include "valis/Ops.h"
#include "valis/ShotReport.h"

#include <juce_core/juce_core.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

int print(const valis::ShotResult& r)
{
    if (! r.ok)
    {
        std::fprintf(stderr, "valis-shot: %s\n", r.error.c_str());
        return 1;
    }
    std::printf("%s\n", r.json.c_str());
    return 0;
}

/// The one command here that makes something: a trace for val:Partials, by the same operation as the trace_sound tool.
int trace(const std::vector<std::string>& args)
{
    valis::TraceOptions options;
    bool append = false;
    for (std::size_t i = 2; i < args.size(); ++i)
    {
        if (args[i] == "--append") { append = true; continue; }
        const bool known = args[i] == "--start" || args[i] == "--end" || args[i] == "--calls" || args[i] == "--key" || args[i] == "--low" || args[i] == "--high"
                        || args[i] == "--gap" || args[i] == "--longest" || args[i] == "--threshold";
        if (! known || i + 1 >= args.size())
        {
            std::fprintf(stderr, "valis-shot: trace does not know %s, or it lacks a value\n", args[i].c_str());
            return 2;
        }
        const auto& key = args[i];
        const double value = juce::String(args[++i]).getDoubleValue();
        if (key == "--start") options.startSeconds = value;
        else if (key == "--end") options.endSeconds = value;
        else if (key == "--calls") options.maxCalls = static_cast<int>(value);
        else if (key == "--key") options.firstKey = static_cast<int>(value);
        else if (key == "--low") options.lowHz = value;
        else if (key == "--high") options.highHz = value;
        else if (key == "--gap") options.gapSeconds = value;
        else if (key == "--longest") options.maxSeconds = value;
        else options.thresholdDb = value;
    }
    valis::OpContext context;
    const auto result = valis::OpDispatcher(context).traceRecording(args[0], args[1], options, append);
    return print({ result.ok, result.value, result.diagnostics.empty() ? std::string() : result.diagnostics.front().message });
}

}  // namespace

int main(int argc, char** argv)
{
    const std::string cmd = argc > 1 ? argv[1] : "";
    if (cmd == "measure" && argc == 3)
        return print(valis::shotMeasure(argv[2]));
    if (cmd == "measure" && argc == 4 && std::string(argv[3]) == "--brief")
        return print(valis::shotMeasure(argv[2], true));
    if (cmd == "compare" && argc == 4)
        return print(valis::shotCompare(argv[2], argv[3]));
    if (cmd == "is" && argc == 4)
        return print(valis::shotIs(argv[2], argv[3]));
    if (cmd == "listen" && argc >= 3)
        return print(valis::shotListen(argv[2], std::vector<std::string>(argv + 3, argv + argc)));
    if (cmd == "find" && argc >= 4)
    {
        const bool like = std::string(argv[2]) == "--like";
        const std::string wanted = argv[like ? 3 : 2];
        return print(valis::shotFind(std::vector<std::string>(argv + (like ? 4 : 3), argv + argc), like ? "" : wanted, like ? wanted : ""));
    }
    if (cmd == "trace" && argc >= 4)
        return trace(std::vector<std::string>(argv + 2, argv + argc));
    std::fprintf(stderr, "usage: valis-shot measure FILE [--brief] | compare A B | is FILE SENTENCE | listen FILE [QUERY...] | find SENTENCE FOLDER... | find --like FILE FOLDER...\n"
                         "       | trace RECORDING OUTPUT.partials [--append] [--start S] [--end S] [--calls N] [--key N] [--low HZ] [--high HZ] [--gap S] [--longest S] [--threshold DB]\n");
    return 2;
}
