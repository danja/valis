// src/dsp/elements/Sources.cpp

#include "Common.h"
#include "Waveguide.h"

#include "dsp/Random.h"
#include "dsp/Tuning.h"

#include <cstdint>
#include <string>
#include <vector>

namespace valis::elements {

/// Band-limited oscillator.
///
/// A naive saw or square steps discontinuously, and a step contains energy at
/// every frequency, so it aliases audibly. PolyBLEP subtracts a polynomial
/// approximation of the band-limited step around each discontinuity, which
/// removes most of that at a cost of a few operations per sample.
///
/// The triangle is the integral of the corrected square, so it inherits the
/// correction rather than needing its own.
class Oscillator final : public DspElement
{
public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate = rate;
        freqIndex  = controlIndex(type, "frequency");
        shapeIndex = controlIndex(type, "shape");
        reset();
    }

    void reset() override
    {
        phase = 0.0;
        triangleState = 0.0f;
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;

        const float frequency = std::clamp(controlAt(args, freqIndex, 440.0f),
                                           0.01f, static_cast<float>(sampleRate * 0.45));
        const int shape = static_cast<int>(controlAt(args, shapeIndex, 0.0f) + 0.5f);
        const double increment = frequency / sampleRate;
        const auto dt = static_cast<float>(increment);

        float* out = args.audioOut[0];
        for (int i = 0; i < args.numSamples; ++i)
        {
            const auto p = static_cast<float>(phase);

            switch (shape)
            {
                case 1:   // saw: one falling step per cycle
                    out[i] = 2.0f * p - 1.0f - polyBlep(p, dt);
                    break;

                case 2:   // square: a rising step at 0 and a falling one at 0.5
                    out[i] = square(p, dt);
                    break;

                case 3:   // triangle: the integral of the corrected square
                {
                    const float s = square(p, dt);
                    triangleState += 4.0f * dt * (s - triangleState * 0.002f);
                    out[i] = std::clamp(triangleState, -1.0f, 1.0f);
                    break;
                }

                default:  // sine: no discontinuity, nothing to correct
                    out[i] = std::sin(6.283185307179586f * p);
                    break;
            }

            phase += increment;
            if (phase >= 1.0)
                phase -= 1.0;
        }
    }

private:
    /// The correction to subtract around a discontinuity at t = 0 (and, by
    /// wrapping, at t = 1). Zero away from the step, so the cost is only paid
    /// on the one or two samples that straddle it.
    static float polyBlep(float t, float dt) noexcept
    {
        if (dt <= 0.0f)
            return 0.0f;

        if (t < dt)                      // just after the step
        {
            t /= dt;
            return t + t - t * t - 1.0f;
        }

        if (t > 1.0f - dt)               // just before the next one
        {
            t = (t - 1.0f) / dt;
            return t * t + t + t + 1.0f;
        }

        return 0.0f;
    }

    static float square(float p, float dt) noexcept
    {
        float value = p < 0.5f ? 1.0f : -1.0f;
        value += polyBlep(p, dt);

        // The falling step half a cycle later.
        float half = p + 0.5f;
        if (half >= 1.0f)
            half -= 1.0f;
        value -= polyBlep(half, dt);

        return value;
    }

    double sampleRate = 44100.0, phase = 0.0;
    float triangleState = 0.0f;
    int freqIndex = -1, shapeIndex = -1;
};

/// White or pink noise. The pink filter is Paul Kellet's economy version.
class Noise final : public DspElement
{
public:
    void prepare(const ElementType& type, double, int) override
    {
        colourIndex = controlIndex(type, "colour");
        reset();
    }

    void reset() override
    {
        for (auto& s : pink) s = 0.0f;
        random = dsp::Random{};   // the sequence starts again, as a render after a relocate expects
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;

        const float colour = std::clamp(controlAt(args, colourIndex, 0.0f), 0.0f, 1.0f);
        float* out = args.audioOut[0];

        for (int i = 0; i < args.numSamples; ++i)
        {
            const float white = random.bipolar();

            pink[0] = 0.99886f * pink[0] + white * 0.0555179f;
            pink[1] = 0.99332f * pink[1] + white * 0.0750759f;
            pink[2] = 0.96900f * pink[2] + white * 0.1538520f;
            const float pinkOut = (pink[0] + pink[1] + pink[2] + white * 0.3104856f) * 0.4f;

            out[i] = white + colour * (pinkOut - white);
        }
    }

private:
    dsp::Random random;
    float pink[3] = {};
    int colourIndex = -1;
};

/// Triggered damped sine resonator for bridged-T drum voices.
class TwinTBridge final : public DspElement
{
public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate     = rate;
        frequencyIndex = controlIndex(type, "frequency");
        decayIndex     = controlIndex(type, "decay");
        triggerIndex   = controlIndex(type, "trigger");
        velocityIndex  = controlIndex(type, "velocity");
        reset();
    }

    void reset() override
    {
        phase = 0.0;
        amplitude = 0.0f;
        previousTrigger = 0.0f;
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;

        const float frequency = std::clamp(controlAt(args, frequencyIndex, 55.0f),
                                           10.0f, static_cast<float>(sampleRate * 0.45));
        const float decayMs = std::clamp(controlAt(args, decayIndex, 500.0f), 1.0f, 5000.0f);
        const float trigger = controlAt(args, triggerIndex, -1.0f);
        const bool gate = trigger >= 0.0f ? trigger > 0.5f : args.gate;

        if (gate && previousTrigger <= 0.5f)
        {
            // Use the velocity arc if connected; fall back to the host MIDI velocity.
            const float vel = controlAt(args, velocityIndex, -1.0f);
            amplitude = vel >= 0.0f ? vel : (args.velocity > 0.0f ? args.velocity : 1.0f);
            phase = 0.0;
        }
        previousTrigger = gate ? 1.0f : 0.0f;

        const double increment = frequency / sampleRate;
        const float coeff = timeToCoeff(decayMs, sampleRate);
        float* out = args.audioOut[0];

        for (int i = 0; i < args.numSamples; ++i)
        {
            out[i] = amplitude * std::sin(6.283185307179586 * phase);
            amplitude *= coeff;
            phase += increment;
            if (phase >= 1.0)
                phase -= 1.0;
        }
    }

private:
    double sampleRate = 44100.0, phase = 0.0;
    float amplitude = 0.0f, previousTrigger = 0.0f;
    int frequencyIndex = -1, decayIndex = -1, triggerIndex = -1, velocityIndex = -1;
};

/// Control-rate oscillator. One value per block, which is what a modulation arc
/// carries - audio-rate modulation would need an audio arc instead.
///
/// A rise through 0.5 on retrigger restarts the cycle, which is how a note starts
/// the same sweep every time. A sync above zero is the length of a cycle in beats
/// and locks the phase to the host's musical position while the transport plays;
/// it takes precedence over rate and retrigger there. The Curve shape plays the
/// points of val:curve, evenly spaced over one cycle and joined by straight lines,
/// the last back round to the first.
class LFO final : public DspElement
{
    static constexpr std::size_t kMaxCurvePoints = 256;

public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate     = rate;
        rateIndex      = controlIndex(type, "rate");
        shapeIndex     = controlIndex(type, "shape");
        retriggerIndex = controlIndex(type, "retrigger");
        syncIndex      = controlIndex(type, "sync");
        reset();
    }

    bool setOption(std::string_view key, std::string_view value, std::string& error) override
    {
        if (key != "curve")
            return true;

        std::vector<float> points;
        const std::string text(value);
        const char* cursor = text.c_str();
        while (*cursor != '\0')
        {
            if (*cursor == ',' || *cursor == ' ' || *cursor == '\t' || *cursor == '\n')
            {
                ++cursor;
                continue;
            }

            char* stop = nullptr;
            const float number = std::strtof(cursor, &stop);
            if (stop == cursor)
            {
                error = "expected a list of numbers from -1 to 1, found '" + std::string(cursor) + "'";
                return false;
            }
            if (points.size() >= kMaxCurvePoints)
            {
                error = "a curve has at most " + std::to_string(kMaxCurvePoints) + " points";
                return false;
            }

            points.push_back(std::clamp(number, -1.0f, 1.0f));
            cursor = stop;
        }

        if (points.empty())
        {
            error = "a curve needs at least one point";
            return false;
        }

        curve = std::move(points);
        return true;
    }

    void reset() override { phase = 0.0; held = 0.0f; wasHigh = false; lastPhase = 0.0f; }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numControlOut < 1)
            return;

        const float frequency = std::max(controlAt(args, rateIndex, 2.0f), 0.001f);
        const int shape = static_cast<int>(controlAt(args, shapeIndex, 0.0f) + 0.5f);
        const double beats = std::max(static_cast<double>(controlAt(args, syncIndex, 0.0f)), 0.0);

        const bool synced = beats > 0.0 && args.transport.playing;
        if (synced)
        {
            phase = args.transport.ppqPosition / beats;
            phase -= std::floor(phase);
        }
        else
        {
            const bool high = controlAt(args, retriggerIndex, 0.0f) > 0.5f;
            if (high && ! wasHigh)
                phase = 0.0;
            wasHigh = high;
        }

        const auto p = static_cast<float>(phase);
        float value;
        switch (shape)
        {
            case 1:  value = 4.0f * std::abs(p - 0.5f) - 1.0f;   break;  // triangle
            case 2:  value = 2.0f * p - 1.0f;                    break;  // saw
            case 3:  value = p < 0.5f ? 1.0f : -1.0f;            break;  // square
            case 4:                                                      // sample and hold
                if (p < lastPhase)
                {
                    seed = seed * 1664525u + 1013904223u;
                    held = static_cast<float>(seed >> 8) * (2.0f / 16777216.0f) - 1.0f;
                }
                value = held;
                break;
            case 5:                                                      // drawn curve
            {
                if (curve.empty())
                {
                    value = 0.0f;
                    break;
                }
                const auto n = static_cast<float>(curve.size());
                const float at = p * n;
                const auto  i = std::min(static_cast<std::size_t>(at), curve.size() - 1);
                const float a = curve[i];
                const float b = curve[(i + 1) % curve.size()];
                value = a + (b - a) * (at - static_cast<float>(i));
                break;
            }
            default: value = std::sin(6.283185307179586f * p);   break;
        }

        lastPhase = p;
        args.controlOut[0] = value;

        if (! synced)
        {
            phase += static_cast<double>(frequency) * args.numSamples / sampleRate;
            while (phase >= 1.0)
                phase -= 1.0;
        }
    }

private:
    double sampleRate = 44100.0, phase = 0.0;
    float held = 0.0f, lastPhase = 0.0f;
    uint32_t seed = 22222u;
    bool wasHigh = false;
    std::vector<float> curve;
    int rateIndex = -1, shapeIndex = -1, retriggerIndex = -1, syncIndex = -1;
};

/// Slow, bounded, random wander: an Ornstein-Uhlenbeck process, which is noise pulled
/// back toward zero at a set rate (https://en.wikipedia.org/wiki/Ornstein%E2%80%93Uhlenbeck_process).
/// Unlike a low-frequency oscillator it never repeats, and unlike a random walk it
/// never wanders off: it spends its time within `amount` of `centre`. Patched to pitch
/// or cutoff it is the drift of an analogue circuit.
///
/// Each block is stepped by the exact solution of the process for that block's length,
/// so the statistics do not depend on how the engine slices time.
class Drift final : public DspElement
{
    static constexpr float kLimit = 3.0f;   // in units of amount

public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate  = rate;
        speedIndex  = controlIndex(type, "speed");
        amountIndex = controlIndex(type, "amount");
        seedIndex   = controlIndex(type, "seed");
        centreIndex = controlIndex(type, "centre");
        reset();
    }

    void reset() override
    {
        // reset() sees no controls, so the seed is applied on the next block.
        value    = 0.0f;
        reseeded = false;
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numControlOut < 1)
            return;

        const auto seed = static_cast<std::uint32_t>(std::max(controlAt(args, seedIndex, 1.0f), 0.0f));
        if (! reseeded || seed != lastSeed)
        {
            // Never zero, which would stick xorshift; the multiply spreads small seeds.
            state    = seed * 2654435761u + 0x9E3779B9u;
            lastSeed = seed;
            reseeded = true;
            value    = 0.0f;
        }

        const float speed  = std::clamp(controlAt(args, speedIndex, 1.5f), 0.01f, 100.0f);
        const float amount = std::max(controlAt(args, amountIndex, 1.0f), 0.0f);

        // x' = x e^(-speed dt) + amount sqrt(1 - e^(-2 speed dt)) N(0, 1), exactly.
        const float dt    = static_cast<float>(args.numSamples / sampleRate);
        const float decay = std::exp(-speed * dt);
        const float kick  = amount * std::sqrt(std::max(1.0f - decay * decay, 0.0f));

        value = value * decay + kick * gaussian();
        value = std::clamp(value, -kLimit * amount, kLimit * amount);
        args.controlOut[0] = controlAt(args, centreIndex, 0.0f) + value;
    }

private:
    float uniform() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (static_cast<float>(state >> 8) + 0.5f) * (1.0f / 16777216.0f);
    }

    /// Box-Muller. Once per block, so the log and cosine cost nothing that matters.
    float gaussian() noexcept
    {
        const float u1 = uniform();
        const float u2 = uniform();
        return std::sqrt(-2.0f * std::log(u1)) * std::cos(6.283185307179586f * u2);
    }

    double sampleRate = 44100.0;
    float value = 0.0f;
    std::uint32_t state = 0u, lastSeed = 0u;
    bool reseeded = false;
    int speedIndex = -1, amountIndex = -1, seedIndex = -1, centreIndex = -1;
};

/// Outputs the frequency (Hz) of the most recent MIDI note as a control signal.
/// Holds the last value, so arcs driven by this read a stable pitch between
/// notes. Default is A4 (440 Hz) until the first note arrives. With a val:tuning
/// the scale is counted up from the root key instead of twelve to the octave.
class MidiPitch final : public DspElement
{
public:
    void prepare(const ElementType& type, double, int) override
    {
        referenceIndex = controlIndex(type, "reference");
        rootIndex      = controlIndex(type, "root");
    }

    bool setOption(std::string_view key, std::string_view value, std::string& error) override
    {
        if (key != "tuning")
            return true;

        dsp::Tuning loaded;
        if (! loaded.load(value, error))
            return false;

        tuning = std::move(loaded);
        return true;
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numControlOut < 1)
            return;

        const double reference = std::clamp(static_cast<double>(controlAt(args, referenceIndex, 440.0f)),
                                            400.0, 480.0);
        const int    root      = std::clamp(static_cast<int>(controlAt(args, rootIndex, 69.0f) + 0.5f), 0, 127);

        args.controlOut[0] = static_cast<float>(tuning.frequency(args.noteNumber, root, reference));
    }

private:
    dsp::Tuning tuning;
    int referenceIndex = -1, rootIndex = -1;
};

/// Outputs the last value of one MIDI controller, 0 to 1, or `initial` until the host has sent it.
class MidiCC final : public DspElement
{
public:
    void prepare(const ElementType& type, double, int) override
    {
        controllerIndex = controlIndex(type, "controller");
        initialIndex    = controlIndex(type, "initial");
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numControlOut < 1)
            return;

        const float initial = std::clamp(controlAt(args, initialIndex, 0.0f), 0.0f, 1.0f);
        const int   number  = std::clamp(static_cast<int>(controlAt(args, controllerIndex, 1.0f) + 0.5f), 0, 127);
        const float value   = args.controllers != nullptr ? args.controllers[number] : -1.0f;
        args.controlOut[0]  = value >= 0.0f ? value : initial;
    }

private:
    int controllerIndex = -1, initialIndex = -1;
};

/// Outputs the velocity of the most recent MIDI note-on as a control signal
/// (0–1 normalised). Holds the last value between notes.
class MidiVelocity final : public DspElement
{
public:
    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numControlOut < 1)
            return;
        args.controlOut[0] = args.velocity;
    }
};

/// Jet-drive waveguide flute.
///
/// A flute is a tube open at both ends, blown by a ribbon of air that the
/// player aims at a sharp edge across the mouth hole. The jet takes time to
/// cross that gap, so the model is two delay lines: the air column, and a
/// shorter jet delay. What the column pushes back deflects the jet, and where
/// the jet lands decides how much air goes into the tube rather than past it.
/// That is the whole instrument.
///
/// The flow into the tube is Uj * tanh((eta - y0) / b), after Verge and Fabre:
/// Uj is the jet's speed, eta how far the acoustic field has deflected it, y0
/// how far it already sits off the edge and b its width. Two things follow from
/// that expression, and both are audible:
///
///   Uj goes with the square root of blowing pressure, which is Bernoulli's,
///   so the instrument gets louder and brighter as it is blown harder rather
///   than saturating at one volume.
///
///   y0 breaks the symmetry. A jet centred on the edge is deflected equally
///   either way and puts out only odd harmonics, which is a hollow, stopped
///   sound. Moving it off centre is what puts the even harmonics in, and it is
///   what a player is doing when they roll the instrument towards or away from
///   themselves. It is the val:offset port.
///
/// See Verge, "Aeroacoustics of confined jets", and Fabre and Hirschberg,
/// <https://ccrma.stanford.edu/~jos/pasp/Flutes_Recorders_Flue_Organ.html>.
class Flute final : public DspElement
{
public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate  = rate;
        freqIdx     = controlIndex(type, "frequency");
        pressureIdx = controlIndex(type, "pressure");
        breathIdx   = controlIndex(type, "breath");
        jetIdx      = controlIndex(type, "jet");
        offsetIdx   = controlIndex(type, "offset");
        dampingIdx  = controlIndex(type, "damping");

        const auto longest = static_cast<std::size_t>(rate / 20.0) + 4;
        bore.prepare(longest);
        jet.prepare(longest);
        feedbackBlock.prepare(rate);
        outputBlock.prepare(rate);
        reset();
    }

    void reset() override
    {
        bore.clear();
        jet.clear();
        loss.clear();
        jetResponse.clear();
        feedbackBlock.clear();
        outputBlock.clear();
        turbulence.seed(0x2545f491u);
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;

        const float frequency = std::clamp(controlAt(args, freqIdx, 440.0f), 20.0f,
                                           static_cast<float>(sampleRate * 0.25));
        const float pressure = std::clamp(controlAt(args, pressureIdx, 0.0f), 0.0f, 1.0f);
        const float breath   = std::clamp(controlAt(args, breathIdx, 0.05f), 0.0f, 1.0f);
        const float jetRatio = std::clamp(controlAt(args, jetIdx, 0.5f), 0.35f, 0.65f);
        const float offset   = std::clamp(controlAt(args, offsetIdx, 0.65f), 0.0f, 1.0f);
        const float damping  = std::clamp(controlAt(args, dampingIdx, 0.3f), 0.0f, 1.0f);

        // The top of this range is where the loss filter's own delay stops
        // being predictable from its pole, and the instrument would go most of
        // a semitone sharp. It is already very dark by then.
        loss.setPole(waveguide::poleAtRate(std::clamp(0.4f + 0.45f * damping, 0.05f, 0.85f), sampleRate));

        // The tuning below was measured with the blocker's corner at 38 Hz, and at middle C and above its phase is part of
        // it. Under that the corner goes down with the note, which holds the phase where it was measured.
        const float corner = std::min(1.0f, frequency / kBlockerFollowsBelow);
        feedbackBlock.setCorner(sampleRate, corner);
        outputBlock.setCorner(sampleRate, corner);

        // The jet delay is inside the feedback loop, so the loop is longer than
        // the air column and the instrument would play sharp. The correction is
        // measured rather than derived: see tests/dsp/FluteTest.cpp, which
        // fails if it drifts.
        const float period = static_cast<float>(sampleRate) / frequency;
        const float omega  = 6.283185307179586f * frequency / static_cast<float>(sampleRate);
        const float tuning = kTuningQuadratic * jetRatio * jetRatio
                           + kTuningLinear * jetRatio + kTuningConstant;

        // The jet does not answer the acoustic field instantly: the
        // perturbation has to grow as the air convects across the gap, and a
        // wide jet cannot follow a short wavelength at all. Modelling that as a
        // lowpass tracking the played pitch is what stops the jet path
        // reinforcing the third and fifth harmonics as strongly as it
        // reinforces the fundamental, which is the difference between a hollow
        // stopped tone and a flute's.
        jetResponse.setPole(std::exp(-6.283185307179586f * kJetCutoff * frequency
                                     / static_cast<float>(sampleRate)));

        // The loss filter's delay comes out of the air column, so damping does
        // not detune the instrument. The jet filter's delay is deliberately
        // left in: it lengthens the jet path relative to the column, which is
        // what stops that path reinforcing the odd harmonics as strongly, and
        // the pitch it costs is given back by the calibration below.
        // What the two fits above leave behind is an error that rises with
        // pitch, because the fixed part of the loop is a larger share of a
        // shorter period. A quadratic in kilohertz takes it out: measured, the
        // instrument holds within a few cents from a bass flute's bottom note
        // to the top of a piccolo's range, where without it the top octave is
        // half a semitone sharp.
        const float kHz = frequency * 0.001f;
        const float residual = std::exp2((kResidualQuadratic * kHz * kHz
                                          + kResidualLinear * kHz
                                          + kResidualConstant) / 1200.0f);

        // The fixed part of the loop is a length of time that the calibration above found at 48 kHz, where it is one
        // sample; at another rate it is that many samples more or fewer, or the note runs 8 cents flat at 88.2 kHz.
        const float fixedDelay = static_cast<float>(sampleRate / waveguide::kDesignRate);
        const float length = std::max(2.0f, period * tuning * residual
                                            - loss.phaseDelay(omega) - fixedDelay);
        bore.setDelay(length);
        jet.setDelay(std::max(1.0f, length * jetRatio));

        // Jet speed, and where it sits against the edge before anything
        // deflects it.
        const float velocity = kJetVelocity * std::sqrt(pressure);
        const float bias     = kOffsetRange * offset;
        const float atRest   = waveguide::fastTanh(bias);

        // Moving the jet off the edge flattens the curve it works on, so a
        // player who rolls the instrument in has to blow harder to keep the
        // note. Restoring that slope here is the same compensation, and it
        // leaves the control changing the tone rather than the threshold: it
        // is the difference between a usable knob and one with silence in the
        // middle of its range.
        const float slope = 1.0f - atRest * atRest;   // sech^2, from tanh
        const float compensation = 1.0f / std::sqrt(std::max(slope, 0.2f));

        float* out = args.audioOut[0];

        for (int i = 0; i < args.numSamples; ++i)
        {
            // Round trip: the column's loss, with its steady component removed
            // so the jet keeps swinging about the edge rather than drifting to
            // one side of it.
            const float reflected =
                kLoopGain * feedbackBlock.process(loss.process(bore.last()));

            // The jet's deflection when it reaches the edge, plus the
            // turbulence in the breath, which is what starts the note.
            // The returning wave deflects the jet away from the edge, not
            // towards it. With the sign the other way the loop favours the
            // octave instead of the fundamental.
            const float eta = jetResponse.process(jet.tick(-reflected))
                            + breath * kTurbulence * turbulence.next();

            // How much of the jet goes into the tube. Subtracting its value at
            // rest leaves the flow at zero when the player is not blowing.
            const float flow = velocity * compensation
                             * (waveguide::fastTanh(kJetSensitivity * eta - bias) + atRest);

            out[i] = kOutputLevel
                   * outputBlock.process(bore.tick(flow + kEndReflection * reflected));
        }
    }

private:
    /// Fitted to the sounding pitch measured across the jet range, and then
    /// across the playing range. Both are calibrations rather than
    /// derivations: the loop is nonlinear, and where it settles is not
    /// something the delay lengths alone predict. tests/dsp/FluteTest.cpp
    /// measures both, so they cannot drift unnoticed.
    static constexpr float kTuningQuadratic = -0.0067f;
    static constexpr float kTuningLinear = -0.4253f;
    static constexpr float kTuningConstant = 1.2006f;

    /// And then across the playing range, in kilohertz.
    static constexpr float kBlockerFollowsBelow = 261.6f;
    static constexpr float kResidualQuadratic = 21.85f;
    static constexpr float kResidualLinear    = -10.57f;
    static constexpr float kResidualConstant  = 3.80f;

    /// How hard the acoustic field deflects the jet, and how far the offset
    /// control moves it off the edge, both in jet widths.
    static constexpr float kJetSensitivity = 1.5f;
    static constexpr float kOffsetRange    = 1.2f;

    /// Jet speed at full blowing pressure, in the same units.
    static constexpr float kJetVelocity = 1.0f;

    /// Where the jet stops following the acoustic field, as a multiple of the
    /// played pitch.
    static constexpr float kJetCutoff = 1.5f;

    /// How much of the returning wave goes back down the tube rather than out
    /// of the mouth hole, and how much of the breath's turbulence reaches the
    /// jet.
    static constexpr float kEndReflection = 0.5f;
    static constexpr float kTurbulence    = 0.35f;
    static constexpr float kLoopGain      = 0.985f;
    static constexpr float kOutputLevel   = 0.15f;

    waveguide::Delay bore, jet;
    waveguide::Loss  loss, jetResponse;
    waveguide::DcBlocker feedbackBlock, outputBlock;
    waveguide::Turbulence turbulence;

    double sampleRate = 44100.0;
    int freqIdx = -1, pressureIdx = -1, breathIdx = -1;
    int jetIdx = -1, offsetIdx = -1, dampingIdx = -1;
};

class NoteGate final : public DspElement
{
public:
    void prepare(const ElementType& type, double, int) override
    {
        noteIndex = controlIndex(type, "note");
    }

    void process(const ProcessArgs& args) noexcept override
    {
        const int target = static_cast<int>(controlAt(args, noteIndex, 60.0f));
        float vel = 0.0f;
        if (args.noteVelocities && target >= 0 && target < 128)
        {
            vel = args.noteVelocities[static_cast<std::size_t>(target)];
        }
        else
        {
            vel = (args.gate && args.noteNumber == target) ? args.velocity : 0.0f;
        }

        const bool hit = vel > 0.0f;
        if (args.numControlOut > 0) args.controlOut[0] = hit ? 1.0f : 0.0f;
        if (args.numControlOut > 1) args.controlOut[1] = hit ? vel : 0.0f;
    }

private:
    int noteIndex = -1;
};

/// Bowed string: a cello, a viol, anything played with rosined hair.
///
/// Two travelling waves on a string, with the bow between them. What makes it a
/// bowed string rather than a plucked one is the friction at the bow: the hair
/// grips the string and drags it, the string breaks free and snaps back, and
/// the hair grips it again. That stick and slip cycle is what sustains the note,
/// and it is the whole of the nonlinearity here.
///
/// See Smith, "Physical Audio Signal Processing"
/// (https://ccrma.stanford.edu/~jos/pasp/Bowed_Strings.html) for the waveguide
/// arrangement, and Friedlander and McIntyre for the friction curve the bow
/// table approximates.
///
/// The body is not modelled here. A string on its own is very quiet and very
/// thin, which is what a bridge and a body are for: feed this into a
/// val:ModalBank to get an instrument. circuits/cello.ttl does that.
class Bow final : public DspElement
{
public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate  = rate;
        driveIn     = audioInIndex(type, "drive");
        freqIdx     = controlIndex(type, "frequency");
        pressureIdx = controlIndex(type, "pressure");
        velocityIdx = controlIndex(type, "velocity");
        positionIdx = controlIndex(type, "position");
        dampingIdx  = controlIndex(type, "damping");

        // Long enough for the lowest note either segment can be asked for.
        const auto capacity = static_cast<std::size_t>(rate / 20.0) + 4;
        toBridge.prepare(capacity);
        toNut.prepare(capacity);
        blocker.prepare(rate);
        reset();
    }

    void reset() override
    {
        toBridge.clear();
        toNut.clear();
        loss.clear();
        finger.clear();
        width.clear();
        blocker.clear();
        rosin.seed(0x3c6ef372u);
        bowing = 0.0f;
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;

        const float frequency = std::clamp(controlAt(args, freqIdx, 220.0f), 20.0f,
                                           static_cast<float>(sampleRate * 0.25));
        const float pressure = std::clamp(controlAt(args, pressureIdx, 0.5f), 0.0f, 1.0f);
        const float speed    = std::clamp(controlAt(args, velocityIdx, 0.4f), 0.0f, 1.0f);
        // A second string, or anything else, shaking the bow arm. Audio rate
        // rather than control rate, because what is interesting about coupling
        // two of these together happens inside a period, not across a block.
        const float* drive = driveIn >= 0 && driveIn < args.numAudioIn
                           ? args.audioIn[driveIn] : nullptr;

        // Holding the fundamental is for an ordinary bowed note. A string whose bow is shaken is there to be pulled into
        // and out of lock, so its bow does exactly what it is told.
        const bool ordinary = drive == nullptr || drive == args.silence;
        const float placed   = std::clamp(controlAt(args, positionIdx, 0.12f), 0.02f, 0.5f);
        const float position = ordinary ? besideTheFifth(placed) : placed;
        const float damping  = std::clamp(controlAt(args, dampingIdx, 0.3f), 0.0f, 1.0f);

        // The loop filters are fixed in time, not in proportion to the period, so on a short
        // loop (a high note) they swallow a larger share of every cycle: the friction is
        // smoothed over, and the force needed to hold the fundamental climbs with pitch until
        // the string settles an octave up. Above the range they were calibrated over their
        // corners move up with the note, keeping each the same fraction of the period.
        const auto scaled = [frequency](float pole)
        {
            return 1.0f - (1.0f - pole) * std::max(1.0f, frequency / kScaleAbove);
        };
        // The poles are design values for 48 kHz; at another rate the same pole would be a different filter.
        loss.setPole(waveguide::poleAtRate(std::clamp(scaled(std::clamp(kPoleBase + kPoleRange * damping, 0.05f, 0.9f)), 0.0f, 0.9f), sampleRate));
        finger.setPole(waveguide::poleAtRate(std::clamp(scaled(kFingerSoftness), 0.0f, 0.9f), sampleRate));
        width.setPole(waveguide::poleAtRate(std::clamp(scaled(kBowWidth), 0.0f, 0.9f), sampleRate));

        // The wave passes each segment once per period, so the two of them come
        // to one period between them. The loss filter's own delay is known in
        // closed form and comes out exactly, which is what keeps the instrument
        // in tune as it is damped; what is left over is calibrated against
        // measurement, as the flute and the clarinet are.
        // See tests/dsp/CelloTest.cpp.
        const float omega    = 6.283185307179586f * frequency / static_cast<float>(sampleRate);
        // Above kScaleAbove the filters move with the note, and what is left over
        // after their delays come out is a further small curve in the same measurement.
        const float above    = std::max(0.0f, (frequency - kScaleAbove) * (1.0f / 400.0f));
        const float residual = std::exp2((kResidualSlope * frequency + kResidualOffset
                                          + kHighLinear * above + kHighQuadratic * above * above) / 1200.0f);
        // Every filter in the loop lengthens it, and each of their delays is
        // known in closed form, so all of them come out rather than being
        // absorbed into the calibration.
        const float total    = static_cast<float>(sampleRate) / frequency * residual
                             - loss.phaseDelay(omega)
                             - finger.phaseDelay(omega)
                             - width.phaseDelay(omega)
                             - kLoopLatency;

        const float bridgeLength = std::max(1.0f, total * position);
        const float nutLength    = std::max(1.0f, total - bridgeLength);
        toBridge.setDelay(bridgeLength);
        toNut.setDelay(nutLength);

        // The gate is the player's arm. Bowing is eased in rather than switched
        // on, because an instantaneous bow is a click and not an attack.
        const float target = args.gate ? speed * kBowSpeed : 0.0f;

        // More force widens the band of relative velocity over which the hair
        // holds the string, so a hard bow sticks longer and sounds broader; a
        // light one slips early and sounds thin and glassy.
        //
        // A fast bow has to press harder to keep hold of the string, and the more so the nearer it
        // is to the bridge: Schelleng's least bow force. Below it the string slips twice in a period and
        // sounds an octave up. The model has no scale of its own, so only slope times speed counts, and the
        // most of it that holds the note is a straight line in position. A player adds the force without
        // being told to, and so does this: up to half way to the line pressure and speed act in full, and from
        // there they approach it and never cross.
        const float asIs  = kSlopeLight - kSlopeRange * pressure;
        const float line  = kHoldPerPosition * (position - kHoldFrom);
        const float hold  = std::clamp(line, kLeastHold, position < kFifthAbove ? kMostHoldNear : kMostHoldFar);
        const float drawn = std::max({ target, bowing, 1.0e-6f });
        const float asked = asIs * drawn / hold;
        const float past  = 2.0f * asked - 1.0f;
        const float slope = ! ordinary || past <= 0.0f ? asIs : (0.5f + 0.5f * past / (1.0f + past)) * hold / drawn;

        const float ease   = static_cast<float>(1.0 - std::exp(-1.0 / (kBowEaseMs * 0.001 * sampleRate)));

        float* out = args.audioOut[0];

        for (int i = 0; i < args.numSamples; ++i)
        {
            bowing += ease * (target - bowing);

            // Rosin does not grip evenly, and a real bow is never drawn at a
            // perfectly constant speed. Besides being audible in the tone, the
            // irregularity is what keeps the string out of the neighbouring
            // modes it would otherwise lock into at particular combinations of
            // pitch and bow position.
            const float shake = drive != nullptr ? drive[i] : 0.0f;
            const float hair = bowing * (1.0f + kRosin * rosin.bipolar()) + shake * kDrive;

            const float atBridge = toBridge.last();
            const float atNut    = toNut.last();

            // Both ends invert. The bridge is where the string gives its energy
            // to the body, so that is the lossy end; the nut is nearly rigid.
            const float fromBridge = -kBridgeGain * loss.process(atBridge);
            const float fromNut    = -kNutGain * finger.process(atNut);

            // The bow sees how fast the string is moving under it.
            const float relative = hair - (fromBridge + fromNut);

            // Real bow hair covers a width of the string rather than touching
            // it at a point, and a contact of finite width cannot excite a
            // wavelength shorter than itself. Without that the string locks to
            // a mode a fifth away at the pitches where the bow point happens to
            // fall near a node: see the position sweep in tests/dsp/CelloTest.cpp.
            const float force = width.process(relative * bowTable(relative, slope));

            toBridge.tick(fromNut + force);
            toNut.tick(fromBridge + force);

            // What the bridge passes on. The DC blocker keeps the friction from
            // walking the string off to one side.
            out[i] = blocker.process(atBridge);
        }
    }

private:
    /// How much of the string the hair is holding, as a function of how fast the
    /// string is moving relative to it. One at rest, falling away steeply once
    /// the string breaks free. The exponent is what makes the break sudden,
    /// which is what makes the tone sing rather than hiss.
    static float bowTable(float relative, float slope) noexcept
    {
        const float x = std::abs(relative * slope) + 0.75f;
        const float squared = x * x;
        return std::min(1.0f / (squared * squared), 1.0f);
    }

    /// Close to a fifth of the string no bow force holds the fundamental, so the bow is put down on the nearer side of it.
    static float besideTheFifth(float position) noexcept
    {
        if (position <= kFifthBelow || position >= kFifthAbove)
            return position;
        return position < 0.5f * (kFifthBelow + kFifthAbove) ? kFifthBelow : kFifthAbove;
    }

    /// Damping moves the pole, which darkens the tone as a heavier string or a
    /// duller room would.
    static constexpr float kPoleBase  = 0.05f;
    static constexpr float kPoleRange = 0.55f;
    static constexpr float kScaleAbove = 250.0f;   ///< Hz; the loop filters keep their pole below this

    /// Bow force, mapped to the friction curve's slope. A light bow slips early.
    static constexpr float kSlopeLight = 5.0f;
    static constexpr float kSlopeRange = 4.0f;

    /// The most slope times speed that holds the fundamental, against position, and the band around a fifth of the string where
    /// none does: from a map of 15 notes, three dampings and every position (tests/dsp/CelloTest.cpp keeps a part of it).
    static constexpr float kHoldPerPosition = 4.2f;
    static constexpr float kHoldFrom        = 0.052f;
    static constexpr float kLeastHold       = 0.05f;
    static constexpr float kMostHoldNear    = 0.42f;    ///< between the bridge and the fifth
    static constexpr float kMostHoldFar     = 0.9f;
    static constexpr float kFifthBelow      = 0.165f;
    static constexpr float kFifthAbove      = 0.224f;

    /// What the two ends give back. The bridge loses to the body, the nut
    /// hardly loses at all.
    static constexpr float kBridgeGain = 0.95f;
    static constexpr float kNutGain    = 0.99f;

    /// Bow speed at the top of the control, and how quickly the arm gets there.
    static constexpr float kBowSpeed  = 0.35f;
    static constexpr float kBowEaseMs = 12.0f;

    /// How hard an external signal shakes the bow arm. The friction curve is
    /// steep, so a little goes a long way.
    static constexpr float kDrive = 0.25f;

    /// How uneven the rosin's grip is, as a fraction of bow speed.
    static constexpr float kRosin = 0.04f;

    /// How soft the stopped end is, as a pole.
    static constexpr float kFingerSoftness = 0.45f;

    /// How wide the hair is, as a pole. It smears the node structure the bow
    /// sees, which is what stops the string locking to a neighbouring mode.
    static constexpr float kBowWidth = 0.35f;

    /// One sample of the loop is the arithmetic between the two delay lines.
    static constexpr float kLoopLatency = 1.0f;

    /// What is left of the tuning after the loss filter's delay is taken out.
    /// Uncorrected the string plays sharp by an amount that measures as a
    /// straight line in frequency, from 2.5 cents at the bottom of the cello's
    /// range to 16.7 at the top, so it comes out as cents per hertz.
    /// tests/dsp/CelloTest.cpp measures it at eight pitches.
    static constexpr float kResidualSlope  = 0.0554f;
    static constexpr float kResidualOffset = -0.12f;

    /// Cents, against (frequency - kScaleAbove) / 400 Hz, fitted to the tuning table in
    /// tests/dsp/CelloTest.cpp from 293 to 659 Hz.
    static constexpr float kHighLinear    = -25.0f;
    static constexpr float kHighQuadratic = 12.7f;

    waveguide::Delay toBridge, toNut;
    waveguide::Loss loss;

    /// The bow's contact width, as a lowpass on the force it injects.
    waveguide::Loss width;

    /// The stopped end. A fingertip is soft and lossy, not a rigid termination,
    /// and it damps the high modes a rigid one would let the string sound in.
    waveguide::Loss finger;
    waveguide::DcBlocker blocker;

    /// The unevenness of the rosin, deterministic so a render is reproducible.
    waveguide::Turbulence rosin;

    double sampleRate = 48000.0;
    float  bowing     = 0.0f;
    int driveIn = -1;
    int freqIdx = -1, pressureIdx = -1, velocityIdx = -1, positionIdx = -1, dampingIdx = -1;
};

/// The plugin's audio input. The engine fills its output buffer before the
/// graph runs, so this element only has to leave it alone.
class Input final : public DspElement
{
public:
    void process(const ProcessArgs&) noexcept override {}
};

/// The plugin's audio output. Likewise a marker: the engine reads the buffer
/// feeding this node.
class Output final : public DspElement
{
public:
    void process(const ProcessArgs&) noexcept override {}
};
/// Single-reed waveguide clarinet.
///
/// A cylindrical bore, stopped by the mouthpiece at one end and open at the
/// other. A round trip reflects once with its sign inverted, so the tube holds
/// a quarter wavelength and resonates at odd multiples of it. That is why a
/// clarinet sounds an octave below a flute of the same length, why its even
/// harmonics are weak, and why it overblows to the twelfth rather than the
/// octave. val:Flute is the same machinery with the other boundary condition,
/// and both are built from src/dsp/elements/Waveguide.h.
///
/// The reed is a pressure-controlled valve. The bore's returning pressure works
/// against the player's, and the reed's opening is very nearly a straight line
/// in that difference until it slams against the lay and shuts. That clipped
/// characteristic is the whole nonlinearity, and where the cycle spends its
/// time against the limit is what decides the tone.
///
/// After McIntyre, Schumacher and Woodhouse; see Julius Smith, Physical Audio
/// Signal Processing, <https://ccrma.stanford.edu/~jos/pasp/Clarinet.html>.
class Reed final : public DspElement
{
public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate   = rate;
        freqIdx      = controlIndex(type, "frequency");
        pressureIdx  = controlIndex(type, "pressure");
        stiffnessIdx = controlIndex(type, "stiffness");
        dampingIdx   = controlIndex(type, "damping");
        breathIdx    = controlIndex(type, "breath");

        bore.prepare(static_cast<std::size_t>(rate / 20.0) + 4);
        blocker.prepare(rate);
        reset();
    }

    void reset() override
    {
        bore.clear();
        loss.clear();
        blocker.clear();
        turbulence.seed(0x1f123bb5u);
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;

        const float frequency = std::clamp(controlAt(args, freqIdx, 220.0f), 20.0f,
                                           static_cast<float>(sampleRate * 0.25));
        const float pressure  = std::clamp(controlAt(args, pressureIdx, 0.5f), 0.0f, 1.0f);
        const float stiffness = std::clamp(controlAt(args, stiffnessIdx, 0.5f), 0.0f, 1.0f);
        const float damping   = std::clamp(controlAt(args, dampingIdx, 0.2f), 0.0f, 1.0f);
        const float breath    = std::clamp(controlAt(args, breathIdx, 0.02f), 0.0f, 1.0f);

        loss.setPole(waveguide::poleAtRate(std::clamp(kPoleBase + kPoleRange * damping, 0.05f, 0.85f), sampleRate));

        // Stopped at one end and open at the other, so the delay line is half a
        // period. The loss filter's own delay comes out of it, which is what
        // keeps the instrument in tune as it is damped, and the rest is
        // calibrated: see tests/dsp/ClarinetTest.cpp.
        // What the loss filter delays is known in closed form and comes out
        // exactly, which is what keeps the instrument in tune as it is damped.
        // What is left over measures as a straight line in frequency, about
        // 0.079 cents per hertz, and is taken out by the same calibration the
        // flute uses. tests/dsp/ClarinetTest.cpp measures it at eight pitches.
        const float omega    = 6.283185307179586f * frequency / static_cast<float>(sampleRate);
        const float residual = std::exp2((kResidualSlope * frequency + kResidualOffset) / 1200.0f);
        const float length   = 0.5f * static_cast<float>(sampleRate) / frequency * residual
                             - loss.phaseDelay(omega) - kLoopLatency;
        bore.setDelay(std::max(2.0f, length));

        // A soft reed closes further for the same pressure difference, which
        // rounds the tone off; a hard one stays open and sounds brighter.
        const float slope = -(kSlopeSoft - kSlopeRange * stiffness);

        // The reed only works over a narrow band of mouth pressure: below it
        // nothing sounds, and above it the reed is pressed against the lay and
        // stays there. Those two ends are always a factor of two apart, whatever
        // the reed is like, so a control that ran from nothing to the top of the
        // band would be silent over most of its travel. This curve reaches the
        // playable band quickly and then spreads the rest of the control across
        // it, while still passing through zero so an unblown instrument is
        // silent.
        const float blowing = kPressureSpan * std::pow(pressure, kPressureCurve);

        // The turbulence follows the control rather than the mapped pressure,
        // so a player who is not blowing makes no noise either.
        const float noise = breath * pressure;

        float* out = args.audioOut[0];

        for (int i = 0; i < args.numSamples; ++i)
        {
            const float mouth = blowing * (1.0f + noise * turbulence.next());

            // What comes back from the open end: inverted, and duller than it
            // left.
            const float returning = -kLoopGain * loss.process(bore.last());

            // The reed sees the difference between the bore and the player.
            // Its opening follows that difference until it shuts against the
            // lay, and what it lets past joins the player's own pressure.
            const float across  = returning - mouth;
            const float opening = std::clamp(kReedRest + slope * across, -1.0f, 1.0f);

            out[i] = kOutputLevel * blocker.process(bore.tick(mouth + across * opening));
        }
    }

private:
    /// The reed's reflection when nothing is pushing it, and how fast it
    /// closes. The stiffness control moves between a soft reed and a hard one.
    static constexpr float kReedRest   = 0.45f;
    static constexpr float kSlopeSoft  = 0.55f;
    static constexpr float kSlopeRange = 0.2f;

    /// The bore's loss, and the samples the loop spends outside the delay line.
    static constexpr float kPoleBase    = 0.25f;
    static constexpr float kPoleRange   = 0.6f;
    static constexpr float kLoopGain    = 0.995f;

    /// The band of mouth pressure the reed works over.
    static constexpr float kPressureSpan  = 1.20f;
    static constexpr float kPressureCurve = 0.35f;
    static constexpr float kLoopLatency = 1.0f;
    static constexpr float kResidualSlope  = 0.0791f;
    static constexpr float kResidualOffset = -2.43f;
    static constexpr float kOutputLevel = 0.35f;

    waveguide::Delay bore;
    waveguide::Loss  loss;
    waveguide::DcBlocker blocker;

    /// The unevenness of the rosin, deterministic so a render is reproducible.
    waveguide::Turbulence rosin;
    waveguide::Turbulence turbulence;

    double sampleRate = 44100.0;
    int freqIdx = -1, pressureIdx = -1, stiffnessIdx = -1, dampingIdx = -1, breathIdx = -1;
};

/// A lip-reed waveguide brass instrument: a trumpet, a trombone, a horn.
///
/// The player's lips are a resonator that the pressure difference across them
/// drives. How far they open follows the square of their displacement, which is
/// what makes the valve close twice a cycle and the loop sound at the pitch it
/// was tuned to. The bore is a delay line, and what comes back from it works
/// against the player's pressure. The lips push the air column hard enough to
/// make a real brass tone: the harmonics are many and they grow brighter as the
/// player blows harder, which no filter on a saw wave does.
///
/// A brass instrument only speaks over a band of mouth pressure, and the band
/// moves up with the note. The pressure control is mapped onto that band for the
/// note being played, so 0 is silent and 1 is as hard as that note will take.
///
/// The valve that feeds the bore eases into fully open; one that hits a stop makes the loop swell and collapse some
/// tens of times a second, a growl under the note. The stop is also what makes the tone brassy, so the bell is heard
/// through a valve that has one, outside the loop, where it cannot come back.
///
/// After Perry Cook, "SlideBrass" in the Synthesis ToolKit, with the tuning
/// measured and tabulated here; see tests/dsp/BrassTest.cpp.
class Brass final : public DspElement
{
public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate  = rate;
        freqIdx     = controlIndex(type, "frequency");
        pressureIdx = controlIndex(type, "pressure");
        lipIdx      = controlIndex(type, "lip");
        dampingIdx  = controlIndex(type, "damping");
        breathIdx   = controlIndex(type, "breath");

        bore.prepare(static_cast<std::size_t>(rate / 10.0) + 4);
        reference.setPole(atThisRate(kReferencePole));
        reset();
    }

    void reset() override
    {
        bore.clear();
        loss.clear();
        blocker.clear();
        bellBlocker.clear();
        lip1 = lip2 = 0.0f;
        turbulence.seed(0x2d7a41c9u);
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;

        const float frequency = std::clamp(controlAt(args, freqIdx, 262.0f), 40.0f,
                                           static_cast<float>(sampleRate * 0.15));
        const float pressure  = std::clamp(controlAt(args, pressureIdx, 0.5f), 0.0f, 1.0f);
        const float tension   = std::clamp(controlAt(args, lipIdx, 0.5f), 0.0f, 1.0f);
        const float damping   = std::clamp(controlAt(args, dampingIdx, 0.2f), 0.0f, 1.0f);
        const float breath    = std::clamp(controlAt(args, breathIdx, 0.02f), 0.0f, 1.0f);

        // The lips: a two-pole resonator at the note. The radius was chosen at kDesignRate, so it is carried to
        // other rates as the same bandwidth in hertz, and the gain at the note is kept at what the design gives there.
        // Below kLowNote the lips' bandwidth, the DC blocker's corner and the pressure follow the note down, so that a low
        // note is a high one played slowly: left as they were, the lips were too broad and the blowing too weak to start it.
        const float low = std::min(1.0f, frequency / kLowNote);
        blocker.setCorner(sampleRate, low);
        bellBlocker.setCorner(sampleRate, low);

        const float omega = 6.283185307179586f * frequency / static_cast<float>(sampleRate);
        const float designRadius = std::pow(kRadiusBase + kRadiusRange * tension, low);
        const float designOmega  = 6.283185307179586f * frequency / static_cast<float>(waveguide::kDesignRate);
        const float designGain   = (0.5f - 0.5f * designRadius * designRadius) / resonatorDenominator(designRadius, designOmega);
        const float radius = atThisRate(designRadius);
        const float a1 = -2.0f * radius * std::cos(omega);
        const float a2 = radius * radius;
        const float b0 = designGain * resonatorDenominator(radius, omega);

        loss.setPole(atThisRate(kPoleRange * damping));

        // The bore is two periods long: the squared valve doubles the lip
        // frequency, so the loop closes on half the delay. What the lips and the
        // loss filter add, and the amount the loop is pulled by the lips, is
        // taken out with a table measured at the tuning test.
        const float octaves = std::log2(frequency / kTableBase);
        const float cents   = tableAt(octaves);
        const float length  = 2.0f * static_cast<float>(sampleRate) / frequency * std::exp2(cents / 1200.0f)
                            + kLoopLatency - (loss.phaseDelay(omega) - reference.phaseDelay(omega));
        bore.setDelay(std::max(2.0f, length));

        // The band of mouth pressure this note will speak over. Its floor rises
        // with the note, and a low note has little room above the floor.
        const float floorPressure = kFloor * std::pow(frequency / kLowNote, frequency < kLowNote ? kLowFloorSlope : kFloorSlope);
        const float room          = std::clamp(kRoomBase + kRoomPerOctave * std::log2(frequency / kLowNote), kRoomBase, kRoomMax);
        const float blowing = pressure < kThreshold
                                  ? floorPressure * pressure / kThreshold
                                  : floorPressure * (1.0f + room * (pressure - kThreshold) / (1.0f - kThreshold));
        const float noise = breath * pressure;

        // The blowing pressure rises with the note, and so does the level it makes; this brings the notes
        // back to about the same loudness, so the pitch the caller asks for is not also a volume.
        const float level = kOutputLevel * std::pow(kTableBase / std::max(frequency, kLowNote), kLevelSlope)
                          * std::pow(low, -kLowLevelSlope);

        float* out = args.audioOut[0];

        for (int i = 0; i < args.numSamples; ++i)
        {
            const float mouth = blowing * (1.0f + noise * turbulence.next());
            const float bell  = kBoreGain * loss.process(bore.last());

            const float across = mouth - bell;
            const float swing  = b0 * across - a1 * lip1 - a2 * lip2;
            lip2 = lip1;
            lip1 = swing;

            // s^2 / (1 + s^3)^(2/3): s^2 while the lips move little, and 1 when they are far apart.
            const float square  = swing * swing;
            const float ease    = std::cbrt(1.0f + square * std::abs(swing));
            const float opening = square / (ease * ease);
            const float mixed   = opening * mouth + (1.0f - opening) * bell;

            const float settledSample = blocker.process(mixed);
            bore.tick(settledSample);

            const float stopped = std::min(1.0f, square);
            out[i] = level * bellBlocker.process(stopped * mouth + (1.0f - stopped) * bell);
        }
    }

private:
    float atThisRate(float designPole) const noexcept { return waveguide::poleAtRate(designPole, sampleRate); }

    /// |1 + a1 z^-1 + a2 z^-2| at the resonator's centre, for a pole pair of this radius: the gain at the note is the
    /// numerator over this.
    static float resonatorDenominator(float radius, float omega) noexcept
    {
        const float a1 = -2.0f * radius * std::cos(omega);
        const float a2 = radius * radius;
        const float re = 1.0f + a1 * std::cos(omega) + a2 * std::cos(2.0f * omega);
        const float im = -(a1 * std::sin(omega) + a2 * std::sin(2.0f * omega));
        return std::sqrt(re * re + im * im);
    }

    /// How much longer than two periods the bore must be, in cents, to sound the note, against octaves above
    /// kTableBase. Measured at mid pressure (tests/dsp/BrassTest.cpp) and linear between the points: the lips
    /// pull the pitch about 0.43 cents for each cent of delay, which is why these are larger than the error.
    static float tableAt(float octaves) noexcept
    {
        constexpr int n = 13;
        constexpr float x[n] = {-2.67f, -2.17f, -1.67f, -1.17f, -0.67f, -0.17f, 0.33f, 0.83f, 1.33f, 1.83f, 2.33f, 2.83f, 3.33f};
        constexpr float y[n] = {210.0f, 200.0f, 198.0f, 190.0f, 180.0f, 167.0f, 155.0f, 144.0f, 133.0f, 121.0f, 104.0f, 81.0f, 52.0f};
        if (octaves <= x[0]) return y[0];
        for (int k = 1; k < n; ++k)
            if (octaves <= x[k])
                return y[k - 1] + (y[k] - y[k - 1]) * (octaves - x[k - 1]) / (x[k] - x[k - 1]);
        return y[n - 1];
    }

    static constexpr float kTableBase = 262.0f;
    static constexpr float kRadiusBase = 0.994f, kRadiusRange = 0.0045f;
    static constexpr float kPoleRange = 0.5f, kReferencePole = 0.1f;
    static constexpr float kBoreGain = 0.8f;
    static constexpr float kLoopLatency = 3.0f;
    static constexpr float kFloor = 0.1f, kFloorSlope = 1.35f;
    static constexpr float kRoomBase = 0.5f, kRoomPerOctave = 0.5f, kRoomMax = 2.5f;
    static constexpr float kThreshold = 0.1f;
    static constexpr float kLowNote = 196.0f, kLowFloorSlope = 0.4f, kLowLevelSlope = 0.4f;
    static constexpr float kOutputLevel = 1.6f, kLevelSlope = 0.85f;

    waveguide::Delay bore;
    waveguide::Loss  loss, reference;
    waveguide::DcBlocker blocker, bellBlocker;
    waveguide::Turbulence turbulence;

    float lip1 = 0.0f, lip2 = 0.0f;
    double sampleRate = 44100.0;
    int freqIdx = -1, pressureIdx = -1, lipIdx = -1, dampingIdx = -1, breathIdx = -1;
};

/// The push of a hammer, a stick or a clapper: one raised cosine as long as the two touch, whose samples add up to the
/// velocity. Short against a mode's period it is an impulse, which is what val:modes gains are written for.
class Mallet final : public DspElement
{
public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate  = rate;
        triggerIdx  = controlIndex(type, "trigger");
        velocityIdx = controlIndex(type, "velocity");
        contactIdx  = controlIndex(type, "contact");
        touchIdx    = controlIndex(type, "touch");
        reset();
    }

    void reset() override
    {
        wasOn = false;
        struckNote = -1;
        length = 0.0;
        at = 0;
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;

        // The engine splits a block where a note starts, so a strike falls on the first sample of a slice. A second key
        // pressed while the first is held is a new strike.
        const float trigger = controlAt(args, triggerIdx, -1.0f);
        const bool on = trigger >= 0.0f ? trigger > 0.5f : args.gate;
        if (on && (! wasOn || (trigger < 0.0f && args.noteNumber != struckNote)))
        {
            const float given = controlAt(args, velocityIdx, -1.0f);
            const float velocity = std::clamp(given >= 0.0f ? given : args.velocity, 0.0f, 1.0f);
            const float contact = std::clamp(controlAt(args, contactIdx, 0.1f), 0.02f, 20.0f);
            const float touch = std::clamp(controlAt(args, touchIdx, 0.5f), 0.0f, 1.0f);
            const float held = std::min(20.0f, contact * std::pow(std::max(velocity, 0.01f), -touch));
            length = std::max(1.0, static_cast<double>(held) * 0.001 * sampleRate);
            // The cosine's samples add up to half its length, but only nearly so when they are few.
            double total = 0.5 * length;
            if (length < 32.0)
            {
                total = shape(0);
                for (int n = 1; pushingAt(n); ++n)
                    total += shape(n);
            }
            strength = static_cast<double>(velocity) / total;
            at = 0;
        }
        wasOn = on;
        struckNote = args.noteNumber;

        float* out = args.audioOut[0];
        for (int i = 0; i < args.numSamples; ++i)
        {
            const bool pushing = length > 0.0 && (at == 0 || pushingAt(at));
            out[i] = pushing ? static_cast<float>(strength * shape(at)) : 0.0f;
            if (pushing)
                ++at;
            else
                length = 0.0, at = 0;
        }
    }

private:
    bool pushingAt(int n) const noexcept { return length >= 2.0 && n + 0.5 < length; }
    double shape(int n) const noexcept { return 0.5 * (1.0 - std::cos(6.283185307179586 * (n + 0.5) / length)); }

    double sampleRate = 48000.0;
    int triggerIdx = -1, velocityIdx = -1, contactIdx = -1, touchIdx = -1;
    bool wasOn = false;
    int struckNote = -1;
    double length = 0.0, strength = 0.0;   ///< in samples; the peak
    int at = 0;
};

/// A shaken or scraped container of small particles: maracas, a cabasa, a guiro, a rain stick.
///
/// A shake puts energy into the system. The energy dies away, and while it lasts the particles collide at random,
/// each collision adding a small burst of sound that fades quickly. The bursts excite a pair of resonances that
/// stand for the shell. How many collisions there are in a second follows the energy and the number of particles, so
/// a hard shake is a dense roar that thins to single grains as it dies, which is what filtered noise cannot do.
/// A guiro is the same system with the collisions made regular: the teeth of the notches go past at a steady rate.
///
/// After Perry Cook's PhISEM, <https://www.cs.princeton.edu/~prc/SingingSynth.html> (the Physically Informed
/// Stochastic Event Modeling of Cook, 1997).
class Shaker final : public DspElement
{
public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate    = rate;
        triggerIdx    = controlIndex(type, "trigger");
        velocityIdx   = controlIndex(type, "velocity");
        particlesIdx  = controlIndex(type, "particles");
        shakeIdx      = controlIndex(type, "shake");
        soundIdx      = controlIndex(type, "sound");
        frequencyIdx  = controlIndex(type, "frequency");
        resonanceIdx  = controlIndex(type, "resonance");
        regularityIdx = controlIndex(type, "regularity");
        rateIdx       = controlIndex(type, "scrape");
        reset();
    }

    void reset() override
    {
        energy = level = 0.0f;
        phase = 0.0f;
        previousTrigger = 0.0f;
        a = b = {};
        random.seed(0x5eed1e57u);
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;

        const float particles  = std::clamp(controlAt(args, particlesIdx, 40.0f), 1.0f, 400.0f);
        const float shakeMs    = std::clamp(controlAt(args, shakeIdx, 120.0f), 5.0f, 4000.0f);
        const float soundMs    = std::clamp(controlAt(args, soundIdx, 4.0f), 0.2f, 200.0f);
        const float frequency  = std::clamp(controlAt(args, frequencyIdx, 3200.0f), 200.0f, static_cast<float>(sampleRate * 0.4));
        const float resonance  = std::clamp(controlAt(args, resonanceIdx, 3.0f), 0.5f, 30.0f);
        const float regularity = std::clamp(controlAt(args, regularityIdx, 0.0f), 0.0f, 1.0f);
        const float scrape     = std::clamp(controlAt(args, rateIdx, 40.0f), 1.0f, 400.0f);

        const float trigger = controlAt(args, triggerIdx, -1.0f);
        const bool gate = trigger >= 0.0f ? trigger > 0.5f : args.gate;
        if (gate && previousTrigger <= 0.5f)
        {
            const float vel = controlAt(args, velocityIdx, -1.0f);
            const float strength = vel >= 0.0f ? vel : (args.velocity > 0.0f ? args.velocity : 1.0f);
            energy = std::min(energy + strength, 1.5f);
        }
        previousTrigger = gate ? 1.0f : 0.0f;

        const float rate         = static_cast<float>(sampleRate);
        const float energyCoeff  = std::exp(-1.0f / (shakeMs * 0.001f * rate));
        const float soundCoeff   = std::exp(-1.0f / (soundMs * 0.001f * rate));
        const float step         = scrape / rate;
        const float collisions   = particles * kCollisionsPerParticle / rate;

        // The shell: two resonances, the second a little above the first and quieter.
        setResonator(a, frequency, resonance, rate);
        setResonator(b, frequency * kSecondRatio, resonance, rate);

        // Noise of a fixed level per sample into these resonators puts out power in proportion to the rate: the peak
        // gain of the section goes with the rate and the noise density against it with the inverse. 48 kHz is the design.
        const float gain = kOutputLevel * std::sqrt(static_cast<float>(waveguide::kDesignRate) / rate);

        float* out = args.audioOut[0];
        for (int i = 0; i < args.numSamples; ++i)
        {
            energy *= energyCoeff;

            bool hit = random.chance((1.0f - regularity) * std::min(0.5f, collisions * energy));
            phase += step;
            if (phase >= 1.0f)
            {
                phase -= 1.0f;
                if (regularity > 0.0f && energy > 0.002f && random.chance(regularity))
                    hit = true;
            }
            if (hit)
                level += energy * (0.35f + 0.65f * random.next());

            const float excitation = level * random.bipolar();
            level *= soundCoeff;

            out[i] = gain * (resonate(a, excitation) + kSecondLevel * resonate(b, excitation));
        }
    }

private:
    struct Resonator { float b0 = 0.0f, a1 = 0.0f, a2 = 0.0f, y1 = 0.0f, y2 = 0.0f; };

    static void setResonator(Resonator& r, float frequency, float q, float rate) noexcept
    {
        const float radius = std::exp(-3.141592653589793f * frequency / (q * rate));
        const float omega  = 6.283185307179586f * frequency / rate;
        r.a1 = -2.0f * radius * std::cos(omega);
        r.a2 = radius * radius;
        r.b0 = 1.0f - radius;
    }

    static float resonate(Resonator& r, float x) noexcept
    {
        const float y = r.b0 * x - r.a1 * r.y1 - r.a2 * r.y2;
        r.y2 = r.y1;
        r.y1 = y;
        return y;
    }

    static constexpr float kCollisionsPerParticle = 90.0f;
    static constexpr float kSecondRatio = 1.62f, kSecondLevel = 0.55f;
    static constexpr float kOutputLevel = 0.17f;

    dsp::Random random;
    Resonator a, b;
    float energy = 0.0f, level = 0.0f, phase = 0.0f, previousTrigger = 0.0f;
    double sampleRate = 44100.0;
    int triggerIdx = -1, velocityIdx = -1, particlesIdx = -1, shakeIdx = -1, soundIdx = -1, frequencyIdx = -1,
        resonanceIdx = -1, regularityIdx = -1, rateIdx = -1;
};

/// The exciter for a plucked string: what the finger or the plectrum does in the first few milliseconds.
///
/// A pluck is a short burst whose spectrum depends on how hard the string was struck and how hard the thing that struck
/// it is, which is the control val:hardness: a soft fingertip is dull and a nail or a pick is bright, and a harder
/// pluck, as measured by velocity, is brighter too. Where along the string the pluck lands then removes the harmonics
/// that have a node there: plucked a fifth of the way along, every fifth harmonic is missing, and the further from the
/// bridge the hollower it sounds. That is a comb filter whose delay is the pluck position times the string's period.
/// Feed the output to val:StiffString.
///
/// After Julius Smith, "Digital Waveguide Modeling of Musical Instruments", pluck position and the pick as a lowpass,
/// <https://ccrma.stanford.edu/~jos/pasp/Plucked_String_Model.html>.
class Pluck final : public DspElement
{
public:
    void prepare(const ElementType& type, double rate, int) override
    {
        sampleRate   = rate;
        triggerIdx   = controlIndex(type, "trigger");
        velocityIdx  = controlIndex(type, "velocity");
        frequencyIdx = controlIndex(type, "frequency");
        positionIdx  = controlIndex(type, "position");
        hardnessIdx  = controlIndex(type, "hardness");
        comb.prepare(static_cast<std::size_t>(rate / 20.0) + 8);
        reset();
    }

    void reset() override
    {
        comb.clear();
        age = kIdle;
        tone = tone2 = 0.0f;
        previousTrigger = 0.0f;
        amplitude = 0.0f;
        random.seed(0x91c4a3d7u);
    }

    void process(const ProcessArgs& args) noexcept override
    {
        if (args.numAudioOut < 1)
            return;

        const float frequency = std::clamp(controlAt(args, frequencyIdx, 220.0f), 40.0f, static_cast<float>(sampleRate * 0.2));
        const float position  = std::clamp(controlAt(args, positionIdx, 0.2f), 0.04f, 0.5f);
        const float hardness  = std::clamp(controlAt(args, hardnessIdx, 0.5f), 0.0f, 1.0f);

        const float trigger = controlAt(args, triggerIdx, -1.0f);
        const bool gate = trigger >= 0.0f ? trigger > 0.5f : args.gate;
        if (gate && previousTrigger <= 0.5f)
        {
            const float vel = controlAt(args, velocityIdx, -1.0f);
            amplitude = vel >= 0.0f ? vel : (args.velocity > 0.0f ? args.velocity : 1.0f);
            age = 0;
        }
        previousTrigger = gate ? 1.0f : 0.0f;

        const float period = static_cast<float>(sampleRate) / frequency;
        // A hard plectrum is quick, so the burst is short; a fingertip lingers.
        const int length = std::max(8, static_cast<int>(period * (0.55f - 0.4f * hardness)));
        // Brightness follows the plectrum and how hard it was struck.
        const float cutoff = (500.0f + 9500.0f * std::pow(hardness, 1.3f)) * (0.5f + 0.7f * amplitude);
        const float pole = std::exp(-6.283185307179586f * std::min(cutoff, static_cast<float>(sampleRate * 0.45)) / static_cast<float>(sampleRate));
        comb.setDelay(std::max(1.5f, position * period));

        float* out = args.audioOut[0];
        for (int i = 0; i < args.numSamples; ++i)
        {
            float raw = 0.0f;
            if (age >= 0 && age < length)
            {
                const float t = static_cast<float>(age) / static_cast<float>(length);
                const float window = (1.0f - t) * (1.0f - t);
                raw = random.bipolar() * window;
                ++age;
            }
            else
                age = kIdle;

            tone = (1.0f - pole) * raw + pole * tone;
            tone2 = (1.0f - pole) * tone + pole * tone2;
            out[i] = kOutputLevel * amplitude * (tone2 - comb.tick(tone2));
        }
    }

private:
    static constexpr int kIdle = -1;
    static constexpr float kOutputLevel = 2.5f;

    waveguide::Delay comb;
    dsp::Random random;
    float tone = 0.0f, tone2 = 0.0f, amplitude = 0.0f, previousTrigger = 0.0f;
    int age = kIdle;
    double sampleRate = 44100.0;
    int triggerIdx = -1, velocityIdx = -1, frequencyIdx = -1, positionIdx = -1, hardnessIdx = -1;
};

}  // namespace valis::elements

namespace valis {
namespace {
template <typename T> std::unique_ptr<DspElement> make() { return std::make_unique<T>(); }
}  // namespace

void registerSources(ElementRegistry& registry)
{
    registry.add("Oscillator",   &make<elements::Oscillator>);
    registry.add("Noise",        &make<elements::Noise>);
    registry.add("TwinTBridge",   &make<elements::TwinTBridge>);
    registry.add("LFO",          &make<elements::LFO>);
    registry.add("Drift",        &make<elements::Drift>);
    registry.add("MidiPitch",    &make<elements::MidiPitch>);
    registry.add("MidiVelocity", &make<elements::MidiVelocity>);
    registry.add("MidiCC", &make<elements::MidiCC>);
    registry.add("NoteGate",     &make<elements::NoteGate>);
    registry.add("Bow",           &make<elements::Bow>);
    registry.add("Reed",         &make<elements::Reed>);
    registry.add("Brass",        &make<elements::Brass>);
    registry.add("Mallet",       &make<elements::Mallet>);
    registry.add("Shaker",       &make<elements::Shaker>);
    registry.add("Pluck",        &make<elements::Pluck>);
    registry.add("Flute",        &make<elements::Flute>);
    registry.add("Input",        &make<elements::Input>);
    registry.add("Output",       &make<elements::Output>);
}
}  // namespace valis
