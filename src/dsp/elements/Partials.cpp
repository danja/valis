// src/dsp/elements/Partials.cpp
//
// val:Partials plays traced sounds from notes: each key a call made of sines that move and of shaped noise (include/valis/SoundTrace.h).
// Nothing is a recording, so a call can be faster without being higher, higher without being faster, and never twice the same.
//
// The trace is read on the message thread, in setOption(). process() allocates nothing: a fixed pool of voices each holds a player.

#include "Common.h"

#include "dsp/ResolveFile.h"
#include "valis/SoundTrace.h"

#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace valis::elements {

class Partials final : public DspElement
{
    static constexpr int kVoices = 8;
    static constexpr int kSlice = 32;

    struct Voice
    {
        PartialPlayer player;
        int   note = -1;                    ///< -1 when idle
        int   call = 0;
        float velocity = 1.0f, level = 1.0f, ratio = 1.0f, speed = 1.0f, dull = 0.0f;
        float fade = 1.0f, fadeStep = 0.0f; ///< a fadeStep above 0 is a voice on its way out
        float drift = 0.0f, driftTo = 0.0f, driftStep = 0.0f;
        int   driftLeft = 0;
        int   wait = -1;                    ///< samples until it repeats, when it does
        std::uint64_t age = 0;
    };

public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate = rate;
        const char* const names[] = { "tune", "speed", "brightness", "noise", "vary", "velocity", "keytrack", "mono", "oneshot", "release", "repeat", "gap", "seed" };
        for (std::size_t k = 0; k < index.size(); ++k)
            index[k] = controlIndex(type, names[k]);
        reset();
    }

    bool setOption(std::string_view key, std::string_view value, std::string& error) override
    {
        if (key != "file")
            return true;
        const auto file = dsp::resolveFile(value);
        if (! file.existsAsFile())
        {
            error = "no such trace: " + file.getFullPathName().toStdString() + " (trace_sound makes one from a recording)";
            return false;
        }
        std::vector<TraceCall> read;
        std::string why;
        if (! parseTraces(file.loadFileAsString().toStdString(), read, why))
        {
            error = file.getFullPathName().toStdString() + ", " + why;
            return false;
        }
        // The audio thread is not running this element while the engine loads it, so the swap is safe.
        calls = std::move(read);
        reset();
        return true;
    }

    void reset() override
    {
        for (auto& v : voices) v = Voice{};
        previous.fill(0.0f);
        turns.fill(0);
        clock = 0;
        random = 0;
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;
        float* out = args.audioOut[0];
        std::fill(out, out + args.numSamples, 0.0f);
        if (calls.empty())
            return;

        const auto control = [&](Port p, float fallback) { return controlAt(args, index[static_cast<std::size_t>(p)], fallback); };
        const Knobs knobs { std::pow(2.0f, control(tune, 0.0f) / 12.0f), std::clamp(control(speed, 1.0f), 0.1f, 8.0f), control(brightness, 0.0f),
                            std::max(control(noise, 1.0f), 0.0f), std::clamp(control(vary, 0.3f), 0.0f, 1.0f), std::clamp(control(velocity, 1.0f), 0.0f, 1.0f),
                            control(keytrack, 1.0f) > 0.5f };
        if (random == 0)
            random = (static_cast<std::uint32_t>(std::max(control(seed, 1.0f), 0.0f)) + 1u) * 2654435761u | 1u;
        const bool alone = control(mono, 0.0f) > 0.5f, whole = control(oneshot, 1.0f) > 0.5f, again = control(repeat, 0.0f) > 0.5f;
        const float releaseMs = std::max(control(release, 60.0f), 1.0f);
        const int gapSamples = static_cast<int>(std::max(control(gap, 300.0f), 0.0f) * sampleRate * 0.001);

        std::array<float, 128> now {};
        if (args.noteVelocities != nullptr)
            std::copy(args.noteVelocities, args.noteVelocities + 128, now.begin());
        else if (args.gate && args.noteNumber >= 0 && args.noteNumber < 128)
            now[static_cast<std::size_t>(args.noteNumber)] = std::max(args.velocity, 0.01f);

        for (int note = 0; note < 128; ++note)
            if (const auto i = static_cast<std::size_t>(note); now[i] > 0.0f && previous[i] <= 0.0f && has(note, knobs.keytrack))
            {
                if (alone)
                    for (auto& v : voices) letGo(v, 8.0f);
                auto& v = freeVoice();
                v = Voice{};
                v.note = note;
                v.velocity = now[i];
                v.age = ++clock;
                begin(v, knobs);
            }
        for (auto& v : voices)
            if (v.note >= 0 && now[static_cast<std::size_t>(v.note)] <= 0.0f)
            {
                if (! whole) letGo(v, releaseMs);
                else if (! v.player.active()) v.note = -1;      // it was waiting to repeat
            }
        previous = now;

        for (auto& v : voices)
            if (v.note >= 0)
                render(v, out, args.numSamples, knobs, again, gapSamples);
    }

private:
    enum Port : std::size_t { tune, speed, brightness, noise, vary, velocity, keytrack, mono, oneshot, release, repeat, gap, seed, portCount };
    struct Knobs { float ratio, speed, brightness, noise, vary, sensitivity; bool keytrack; };

    /// -1 to 1, nearer 0 more often than not.
    float roll() noexcept
    {
        const auto one = [&] { random ^= random << 13; random ^= random >> 17; random ^= random << 5; return static_cast<float>(random) / 4294967296.0f; };
        return one() + one() - 1.0f;
    }

    int nearest(int note) const noexcept
    {
        int best = calls.front().key;
        for (const auto& c : calls)
            if (std::abs(c.key - note) < std::abs(best - note)) best = c.key;
        return best;
    }

    bool has(int note, bool track) const noexcept { return track || nearest(note) == note; }

    /// Starts the note's call, or the next of them where several share a key, each time a little different.
    void begin(Voice& v, const Knobs& k) noexcept
    {
        const int key = nearest(v.note);
        int sharing = 0;
        for (const auto& c : calls) sharing += c.key == key ? 1 : 0;
        int turn = static_cast<int>(turns[static_cast<std::size_t>(key)]++ % static_cast<std::uint32_t>(sharing));
        for (std::size_t c = 0; c < calls.size(); ++c)
            if (calls[c].key == key && turn-- == 0) v.call = static_cast<int>(c);

        v.ratio = std::pow(2.0f, (static_cast<float>(v.note - key) + 0.7f * k.vary * roll()) / 12.0f);
        v.speed = std::pow(2.0f, 0.18f * k.vary * roll());
        v.level = ((1.0f - k.sensitivity) + k.sensitivity * v.velocity) * dbToGain(2.5f * k.vary * roll());
        v.dull = -4.0f * k.sensitivity * (1.0f - v.velocity);           // sung softly, a call has less of its upper partials
        v.drift = v.driftTo = 0.0f;
        v.driftLeft = 0;
        v.wait = -1;
        const auto s = random;
        roll();
        v.player.start(calls[static_cast<std::size_t>(v.call)], sampleRate, s);
    }

    void letGo(Voice& v, float milliseconds) noexcept
    {
        if (v.note < 0) return;
        if (! v.player.active()) { v.note = -1; return; }
        const float step = 1.0f / std::max(milliseconds * 0.001f * static_cast<float>(sampleRate), 1.0f);
        v.fadeStep = std::max(v.fadeStep, step);
    }

    Voice& freeVoice() noexcept
    {
        Voice* oldest = voices.data();
        for (auto& v : voices)
        {
            if (v.note < 0) return v;
            if (v.age < oldest->age) oldest = &v;
        }
        return *oldest;
    }

    void render(Voice& v, float* out, int count, const Knobs& k, bool again, int gapSamples) noexcept
    {
        std::array<float, kSlice> heard;
        for (int from = 0; from < count && v.note >= 0; from += kSlice)
        {
            const int n = std::min(kSlice, count - from);
            if (! v.player.active())
            {
                if (! again || v.fadeStep > 0.0f || v.wait < 0) { v.note = -1; return; }
                v.wait -= n;
                if (v.wait < 0) begin(v, k);
                if (! v.player.active()) continue;
            }
            // A throat does not hold a pitch exactly: up to 12 cents of slow wander.
            if (v.driftLeft <= 0)
            {
                v.driftTo = 0.12f * k.vary * roll();
                v.driftLeft = static_cast<int>(0.05 * sampleRate);
                v.driftStep = (v.driftTo - v.drift) / static_cast<float>(v.driftLeft);
            }
            v.drift += v.driftStep * static_cast<float>(n);
            v.driftLeft -= n;

            heard.fill(0.0f);
            v.player.render(heard.data(), n, { k.ratio * v.ratio * std::pow(2.0f, v.drift / 12.0f), k.speed * v.speed, k.brightness + v.dull, k.noise });
            for (int i = 0; i < n; ++i)
            {
                out[from + i] += heard[static_cast<std::size_t>(i)] * v.level * v.fade;
                v.fade = std::max(v.fade - v.fadeStep, 0.0f);
            }
            if (v.fade <= 0.0f) { v.note = -1; return; }
            if (! v.player.active())
            {
                if (! again) { v.note = -1; return; }
                v.wait = gapSamples + static_cast<int>(0.4f * k.vary * roll() * static_cast<float>(gapSamples));
                v.wait = std::max(v.wait, 1);
            }
        }
    }

    double sampleRate = 48000.0;
    std::vector<TraceCall> calls;
    std::array<Voice, kVoices> voices {};
    std::array<float, 128> previous {};
    std::array<std::uint32_t, 128> turns {};
    std::array<int, portCount> index {};
    std::uint64_t clock = 0;
    std::uint32_t random = 0;
};

}  // namespace valis::elements

namespace valis {
void registerPartials(ElementRegistry& registry)
{
    registry.add("Partials", []() -> std::unique_ptr<DspElement> { return std::make_unique<elements::Partials>(); });
}
}  // namespace valis
