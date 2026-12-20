// src/dsp/elements/BurstVCA.cpp
//
// val:BurstVCA multiplies its input by a train of short strikes followed by a decaying tail, all at
// audio rate. It is the amplifier of an analogue hand clap: the TR-808 opens one VCA with a sawtooth
// that repeats a few times inside about 30 ms (the separate hands) and a second with a longer
// exponential envelope (the room). An ordinary val:Envelope into a val:VCA cannot make the strikes,
// because a control value moves only once per 32-sample slice and a 10 ms sawtooth stepped that
// coarsely adds a buzz inside the clap's own band.
//
// The trigger is read once per control slice, so a strike train starts at the start of the slice in
// which the trigger rises, as every other drum gated by a val:NoteGate does.

#include "Common.h"

#include <cmath>

namespace valis::elements {

class BurstVCA final : public DspElement
{
public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate   = rate;
        triggerIndex = controlIndex(type, "trigger");
        countIndex   = controlIndex(type, "count");
        spacingIndex = controlIndex(type, "spacing");
        curveIndex   = controlIndex(type, "curve");
        tailIndex    = controlIndex(type, "tail");
        decayIndex   = controlIndex(type, "decay");
        reset();
    }

    void reset() override
    {
        active = false;
        wasHigh = false;
        elapsed = 0;
        tailGain = 0.0f;
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioIn < 1 || args.numAudioOut < 1)
            return;

        const int   count   = static_cast<int>(std::lround(std::clamp(controlAt(args, countIndex, 3.0f), 1.0f, 8.0f)));
        const float spacing = std::clamp(controlAt(args, spacingIndex, 10.0f), 1.0f, 50.0f);
        const float curve   = std::clamp(controlAt(args, curveIndex, 3.0f), 0.0f, 10.0f);
        const float tail    = std::clamp(controlAt(args, tailIndex, 0.45f), 0.0f, 1.0f);
        const float decayMs = std::clamp(controlAt(args, decayIndex, 43.0f), 1.0f, 5000.0f);

        const bool high = controlAt(args, triggerIndex, 0.0f) > 0.5f;
        if (high && ! wasHigh)
        {
            active = true;
            elapsed = 0;
            tailGain = tail;
        }
        wasHigh = high;

        const float* in  = args.audioIn[0];
        float*       out = args.audioOut[0];

        if (! active)
        {
            for (int i = 0; i < args.numSamples; ++i)
                out[i] = 0.0f;
            return;
        }

        const auto  period    = std::max<long>(1, std::lround(spacing * 0.001 * sampleRate));
        const long  burstEnd  = period * count;
        const float coeff     = timeToCoeff(decayMs, sampleRate);
        const float shapeNorm = curve > 1.0e-3f ? 1.0f / std::expm1(curve) : 1.0f;

        for (int i = 0; i < args.numSamples; ++i)
        {
            float gain = tailGain;
            if (elapsed < burstEnd)
            {
                const float saw = 1.0f - static_cast<float>(elapsed % period) / static_cast<float>(period);
                gain += curve > 1.0e-3f ? std::expm1(curve * saw) * shapeNorm : saw;
            }
            out[i] = in[i] * gain;
            tailGain *= coeff;
            ++elapsed;
        }

        if (elapsed >= burstEnd && tailGain < 1.0e-6f)
            active = false;
    }

private:
    double sampleRate = 44100.0;
    long   elapsed = 0;
    float  tailGain = 0.0f;
    bool   active = false, wasHigh = false;
    int    triggerIndex = -1, countIndex = -1, spacingIndex = -1, curveIndex = -1, tailIndex = -1, decayIndex = -1;
};

}  // namespace valis::elements

namespace valis {
namespace {
template <typename T> std::unique_ptr<DspElement> make() { return std::make_unique<T>(); }
}  // namespace

void registerBurstVCA(ElementRegistry& registry)
{
    registry.add("BurstVCA", &make<elements::BurstVCA>);
}

}  // namespace valis
