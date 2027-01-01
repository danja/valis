// src/ops/SongHearing.cpp
#include "valis/SongHearing.h"

#include "valis/ShotReport.h"

#include <juce_core/juce_core.h>

namespace valis {

SongHearing hearStems(const Song& song, const std::string& wavDirectory, double seconds)
{
    SongHearing result;
    const auto leave = [&](const std::string& name, const std::string& why)
    {
        result.notHeard.push_back(name);
        if (result.why.empty())
            result.why = why;
    };

    std::string reason;
    const bool can = shotCanListen(reason);
    const auto began = juce::Time::getMillisecondCounterHiRes();
    for (const auto& stem : song.stems)
    {
        if (stem.soundsLike.empty())
            continue;
        if (! can)
        {
            leave(stem.name, reason);
            continue;
        }
        if ((juce::Time::getMillisecondCounterHiRes() - began) / 1000.0 >= seconds)
        {
            leave(stem.name, "there was no time left in this call; build again to hear the rest, or ask sounds_like about one stem");
            continue;
        }
        const auto answer = shotIs(wavDirectory + "/" + stem.name + ".wav", stem.soundsLike, true);
        if (! answer.ok)
        {
            leave(stem.name, answer.error);
            continue;
        }
        const auto json = juce::JSON::parse(juce::String::fromUTF8(answer.json.c_str()));
        result.heard.push_back({ stem.name, stem.soundsLike, json["verdict"].toString().toStdString(), static_cast<double>(json["share"]),
                                 json["closest"][0]["sentence"].toString().toStdString() });
    }
    return result;
}

} // namespace valis
