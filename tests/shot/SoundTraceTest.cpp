// tests/shot/SoundTraceTest.cpp
//
// A trace of a sound whose movements are known, its text form, and what the player does with it.

#include "valis/AudioFile.h"
#include "valis/Ops.h"
#include "valis/SoundTrace.h"

#include <juce_core/juce_core.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace valis;

namespace {

constexpr double kRate = 48000.0, kPi = 3.14159265358979323846;

/// Two chirps over a hiss: 0.5 to 0.9 s from 1200 up to 2000 Hz with a second voice at 3100 Hz, and 1.5 to 1.7 s falling from 1800 to 1500 Hz.
std::vector<float> scene(double hiss)
{
    std::vector<float> x(static_cast<std::size_t>(1.85 * kRate));
    std::uint32_t r = 7;
    double a = 0.0, b = 0.0, c = 0.0;
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        const double t = static_cast<double>(n) / kRate;
        double y = hiss * (static_cast<double>(r) / 2147483648.0 - 1.0);
        if (t >= 0.5 && t < 0.9)
        {
            const double w = (t - 0.5) / 0.4, e = std::sin(kPi * w);
            a += 2.0 * kPi * (1200.0 + 800.0 * w) / kRate;
            b += 2.0 * kPi * 3100.0 / kRate;
            y += e * (0.3 * std::sin(a) + 0.1 * std::sin(b));
        }
        if (t >= 1.5 && t < 1.7)
        {
            const double w = (t - 1.5) / 0.2;
            c += 2.0 * kPi * (1800.0 - 300.0 * w) / kRate;
            y += 0.1 * std::sin(kPi * w) * std::sin(c);
        }
        x[n] = static_cast<float>(y);
    }
    return x;
}

double levelAt(const TracePartial& p, double t, double& hertz)
{
    for (std::size_t k = 0; k + 1 < p.points.size(); ++k)
        if (t >= p.points[k].seconds && t <= p.points[k + 1].seconds)
        {
            const double w = (t - p.points[k].seconds) / (p.points[k + 1].seconds - p.points[k].seconds);
            hertz = p.points[k].hertz + w * (p.points[k + 1].hertz - p.points[k].hertz);
            return p.points[k].level + w * (p.points[k + 1].level - p.points[k].level);
        }
    return 0.0;
}

void testTheCallsAreFoundAndFollowed()
{
    const auto found = traceSound(scene(0.002), kRate, {});
    assert(found.size() == 2);
    assert(std::abs(found[0].startSeconds - 0.5) < 0.03 && std::abs(found[0].call.seconds - 0.4) < 0.06);
    assert(std::abs(found[1].startSeconds - 1.5) < 0.03 && std::abs(found[1].call.seconds - 0.2) < 0.06);
    assert(found[0].call.key == 60 && found[1].call.key == 61);

    // The rise is one partial that moves, and the second voice another, at a third of its level.
    const auto& first = found[0];
    for (const double t : { 0.1, 0.2, 0.3 })
    {
        const double inCall = t + 0.5 - first.startSeconds;
        double hertz = 0.0, second = 0.0;
        const double rise = levelAt(first.call.partials[0], inCall, hertz), other = levelAt(first.call.partials[1], inCall, second);
        assert(std::abs(hertz - (1200.0 + 2000.0 * t)) < 15.0);
        assert(std::abs(second - 3100.0) < 6.0);
        assert(rise / other > 2.5 && rise / other < 3.3);            // the slide is spread over some bins, which costs it a tenth
    }
    assert(first.noiseShare < 0.02);
    assert(first.aboveBackgroundDb > 40.0);
    std::printf("  agreement %.3f and %.3f\n", first.agreement, found[1].agreement);
    assert(first.agreement > 0.95 && found[1].agreement > 0.95);

    // Both calls are brought to one level, though the second was sung at a third of the first.
    for (const auto& t : found)
    {
        float peak = 0.0f;
        for (const float x : renderCall(t.call, kRate, static_cast<std::size_t>(t.call.seconds * kRate))) peak = std::max(peak, std::abs(x));
        assert(peak > 0.45f && peak < 0.55f);
    }
}

void testWhatIsAskedForIsTraced()
{
    const auto x = scene(0.002);
    TraceOptions o;
    o.maxCalls = 1;
    const auto louder = traceSound(x, kRate, o);
    assert(louder.size() == 1 && std::abs(louder[0].startSeconds - 0.5) < 0.03);
    o = {}; o.startSeconds = 1.2; o.firstKey = 72;
    const auto late = traceSound(x, kRate, o);
    assert(late.size() == 1 && late[0].call.key == 72);
    o = {}; o.gapSeconds = 1.0;
    assert(traceSound(x, kRate, o).size() == 1);                       // the rest between them is part of one phrase
    o = {}; o.highHz = 2500.0;
    const auto below = traceSound(x, kRate, o);
    for (const auto& p : below[0].call.partials)
        for (const auto& point : p.points) assert(point.hertz < 2600.0f);
    o = {}; o.maxSeconds = 0.2;
    assert(traceSound(x, kRate, o)[0].call.seconds < 0.23f);

    assert(traceSound(std::vector<float>(48000, 0.0f), kRate, {}).empty());
    assert(traceSound(std::vector<float>(1000, 0.1f), kRate, {}).empty());
    std::vector<float> hiss(36000);
    std::uint32_t r = 3;
    for (auto& s : hiss) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; s = 0.1f * (static_cast<float>(r) / 2147483648.0f - 1.0f); }
    assert(traceSound(hiss, kRate, {}).empty());                       // steady noise is background
}

void testNoiseIsTracedAsNoise()
{
    std::vector<float> x(48000, 0.0f);
    std::uint32_t r = 3;
    double heard = 0.0;
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        const float white = static_cast<float>(r) / 2147483648.0f - 1.0f;
        x[n] = white * (n > 20000 && n < 32000 ? 0.2f : 0.0005f);
    }
    const auto found = traceSound(x, kRate, {});
    assert(found.size() == 1);
    assert(found[0].noiseShare > 0.25);
    // Played back it is a noise too: flat across the bands that were traced, not a few whistles. No octave is 6 dB from the next.
    TraceCall only = found[0].call;
    only.partials.clear();
    for (const float s : renderCall(only, kRate, 9600)) heard += static_cast<double>(s) * s;
    assert(heard > 0.0);
    std::array<double, kTraceBands> power {};
    for (const auto& frame : only.noise)
        for (std::size_t b = 0; b < power.size(); ++b) power[b] += static_cast<double>(frame.level[b]) * frame.level[b];
    for (std::size_t b = 6; b + 1 < 14; ++b)                              // a band is 1.4 times as wide as the one below, and holds as much more
        assert(power[b + 1] > 0.7 * power[b] && power[b + 1] < 2.8 * power[b]);
}

void testNoiseIsAsLoudAsItSays()
{
    TraceCall call;
    call.seconds = 1.0f;
    for (const float t : { 0.0f, 0.99f })
    {
        TraceNoise n;
        n.seconds = t;
        n.level[8] = 0.1f;                                               // 1130 to 1580 Hz
        call.noise.push_back(n);
    }
    double power = 0.0;
    const auto x = renderCall(call, kRate, 48000);
    for (std::size_t n = 4800; n < 43200; ++n) power += static_cast<double>(x[n]) * x[n] / 38400.0;
    assert(std::abs(std::sqrt(power) - 0.1) < 0.015);
}

void testTheBackgroundIsTakenOut()
{
    // The hiss under the call is a fourteenth of its power, and it is there before and after.
    TraceOptions one;
    one.maxCalls = 1;
    const auto found = traceSound(scene(0.1), kRate, one);
    assert(found.size() == 1 && found[0].noiseShare < 0.03);
}

void testTheTextComesBackAsItWas()
{
    std::vector<TraceCall> calls, read;
    for (const auto& t : traceSound(scene(0.002), kRate, {})) calls.push_back(t.call);
    std::string error;
    const auto text = tracesToString(calls);
    assert(parseTraces("# a note\n\n" + text, read, error));
    assert(read.size() == 2 && read[0].name == calls[0].name && read[0].partials.size() == calls[0].partials.size() && read[1].noise.size() == calls[1].noise.size());
    assert(tracesToString(read) == text);

    const std::string head = "call 60 0.5 a\n";
    for (const auto& bad : { std::string(""), std::string("p 0 0:100:1 1:100:1\n"), std::string("call 200 0.5 a\n"), head, head + "p 0 0:100:1\n", head + "p 0 0:100:1 0:100:1\n",
                             head + "p 0 0:100:1 1:100\n", head + "p 0 0:0:1 1:100:1\n", head + "n 0 1 2\n", head + "q\n" })
    {
        error.clear();
        assert(! parseTraces(bad, read, error));
        assert(! error.empty());
    }
    assert(! parseTraces(head + "p 0 0:100:1\n", read, error) && error.find("line 2") == 0);
}

void testPitchAndSpeedAreSeparate()
{
    TraceCall call;
    call.seconds = 0.5f;
    call.partials.push_back({ 0.0f, { { 0.0f, 1000.0f, 0.5f }, { 0.5f, 1000.0f, 0.5f } } });
    const auto play = [&](PartialSettings s, int& length)
    {
        PartialPlayer p;
        p.start(call, kRate, 1);
        std::vector<float> out;
        for (; p.active(); ) { std::vector<float> slice(32, 0.0f); p.render(slice.data(), 32, s); out.insert(out.end(), slice.begin(), slice.end()); }
        length = static_cast<int>(out.size());
        int crossings = 0;
        for (int n = 1; n < 9600; ++n) crossings += out[static_cast<std::size_t>(n - 1)] < 0.0f && out[static_cast<std::size_t>(n)] >= 0.0f;
        return crossings * 5.0;                                         // a fifth of a second was counted
    };
    int plain = 0, high = 0, fast = 0;
    assert(std::abs(play({}, plain) - 1000.0) <= 5.0 && std::abs(plain - 24000) <= 32);
    assert(std::abs(play({ 1.5f, 1.0f, 0.0f, 1.0f }, high) - 1500.0) <= 5.0 && std::abs(high - 24000) <= 32);
    assert(std::abs(play({ 1.0f, 2.0f, 0.0f, 1.0f }, fast) - 1000.0) <= 5.0 && std::abs(fast - 12000) <= 32);
}

/// The operation behind trace_sound: what it writes, adds to, and leaves alone.
void testTheOperationKeepsWhatItShould()
{
    const auto folder = juce::File::createTempFile("");
    const bool made = folder.createDirectory().wasOk();
    assert(made);
    const auto path = [&](const char* name) { return folder.getChildFile(name).getFullPathName().toStdString(); };
    std::string error;
    StereoAudio audio;
    audio.left = audio.right = scene(0.002);
    audio.sampleRate = kRate;
    const bool wrote = writeWavFile(path("birds.wav"), audio, error);
    assert(wrote);

    OpContext context;
    const OpDispatcher ops(context);
    const auto keys = [&]
    {
        std::vector<TraceCall> calls;
        const bool ok = parseTraces(folder.getChildFile("birds.partials").loadFileAsString().toStdString(), calls, error);
        assert(ok);
        std::string all;
        for (const auto& c : calls) all += std::to_string(c.key) + " ";
        return all;
    };
    const auto first = ops.traceRecording(path("birds.wav"), path("birds.partials"), {}, false);
    assert(first.ok && first.value.find("\"callsInFile\":2") != std::string::npos && keys() == "60 61 ");
    TraceOptions one;
    one.maxCalls = 1;
    assert(ops.traceRecording(path("birds.wav"), path("birds.partials"), one, true).ok && keys() == "60 61 62 ");
    assert(ops.traceRecording(path("birds.wav"), path("birds.partials"), one, false).ok && keys() == "60 ");

    // Anything but a trace is left as it was, whatever is asked for.
    for (const bool append : { false, true })
    {
        const auto refused = ops.traceRecording(path("birds.wav"), path("birds.wav"), one, append);
        assert(! refused.ok && refused.diagnostics.front().message.find("not a trace") != std::string::npos);
    }
    StereoAudio still;
    const bool readable = readAudioFile(path("birds.wav"), still, error);
    assert(readable && still.frames() == audio.frames());
    one.firstKey = 128;
    assert(! ops.traceRecording(path("birds.wav"), path("x.partials"), one, false).ok);
    one = {}; one.highHz = 100.0;
    assert(! ops.traceRecording(path("birds.wav"), path("x.partials"), one, false).ok);
    assert(! ops.traceRecording(path("none.wav"), path("x.partials"), {}, false).ok && ! folder.getChildFile("x.partials").exists());
    const bool gone = folder.deleteRecursively();
    assert(gone);
}

/// Three sines 90 Hz apart beat. Their sum comes back as the same wave, not only the same spectrum, which is what keeps a growl a growl.
void testThePhasesAreKept(double rate)
{
    std::vector<float> x(static_cast<std::size_t>(0.6 * rate), 0.0f);
    std::uint32_t r = 5;
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        const double t = static_cast<double>(n) / rate, e = t > 0.15 && t < 0.45 ? std::pow(std::sin(kPi * (t - 0.15) / 0.3), 0.5) : 0.0;
        x[n] = static_cast<float>(0.0005 * (static_cast<double>(r) / 2147483648.0 - 1.0)
                                  + (t > 0.3 ? e * 0.15 * std::min((t - 0.3) / 0.01, 1.0) * std::sin(2.0 * kPi * 3700.0 * t) : 0.0)      // one that comes in late
                                  + e * 0.2 * (1.0 + 0.8 * std::cos(2.0 * kPi * 90.0 * t)) * std::sin(2.0 * kPi * (1500.0 * t + 300.0 * t * t)));
    }
    const auto found = traceSound(x, rate, {});
    assert(found.size() == 1);
    const auto back = renderCall(found[0].call, rate, static_cast<std::size_t>(found[0].call.seconds * rate));
    const auto from = static_cast<std::size_t>(std::lround(found[0].startSeconds * rate));
    double both = 0.0, a = 0.0, b = 0.0;
    for (std::size_t n = 0; n < back.size() && from + n < x.size(); ++n)
    {
        both += static_cast<double>(back[n]) * x[from + n];
        a += static_cast<double>(back[n]) * back[n];
        b += static_cast<double>(x[from + n]) * x[from + n];
    }
    std::printf("  the wave agrees to %.3f at %.0f Hz\n", both / std::sqrt(a * b), rate);
    assert(both / std::sqrt(a * b) > (rate == 48000.0 ? 0.9955 : 0.985));
}

/// A long warble, whose pitch never stops bending: an error of phase that is let go adds up over it.
void testAWarbleStaysInStep()
{
    std::vector<float> x(static_cast<std::size_t>(1.4 * kRate), 0.0f);
    std::uint32_t r = 9;
    double phase = 0.0;
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        const double t = static_cast<double>(n) / kRate, e = t > 0.15 && t < 1.25 ? std::pow(std::sin(kPi * (t - 0.15) / 1.1), 0.5) : 0.0;
        phase += 2.0 * kPi * (1800.0 + 250.0 * std::sin(2.0 * kPi * 9.0 * t) + 60.0 * std::sin(2.0 * kPi * 31.0 * t)) / kRate;
        x[n] = static_cast<float>(0.0005 * (static_cast<double>(r) / 2147483648.0 - 1.0) + e * 0.2 * std::sin(phase));
    }
    const auto found = traceSound(x, kRate, {});
    assert(found.size() == 1);
    std::printf("  a warble agrees to %.4f\n", found[0].agreement);
    std::fflush(stdout);
    assert(found[0].agreement > 0.87);
}

} // namespace

int main()
{
    testThePhasesAreKept(48000.0);
    testThePhasesAreKept(44100.0);          // where neither a frame nor a point falls on a slice of 32 samples
    testAWarbleStaysInStep();
    testTheCallsAreFoundAndFollowed();
    testWhatIsAskedForIsTraced();
    testNoiseIsTracedAsNoise();
    testNoiseIsAsLoudAsItSays();
    testTheBackgroundIsTakenOut();
    testTheTextComesBackAsItWas();
    testPitchAndSpeedAreSeparate();
    testTheOperationKeepsWhatItShould();
    std::printf("SoundTraceTest passed\n");
    return 0;
}
