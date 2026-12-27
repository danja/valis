// include/valis/SoundTrace.h
//
// A recorded sound as moving partials and noise: spectral modelling synthesis (https://en.wikipedia.org/wiki/Spectral_modeling_synthesis).
// traceSound cuts a recording into calls (a bird's phrase, a spoken word, a struck note) and follows each one's partials, which are sines whose
// frequency and level move, and the level of the noise between them. val:Partials plays the result from notes. The recording itself is not kept.
//
// The trace is a text file, so it can be read, changed and compared:
//
//   call 60 0.412 warble                    a key, its length in seconds, a name
//   p 1.57 0.004:1520:0 0.008:1534:0.21     a partial: its starting phase, then seconds:hertz:level
//   n 0.000 0 0 0.01 ...                    the noise at a time: the rms level of each of kTraceBands bands
//
// traceSound and the text functions are for the message thread. PartialPlayer is real time.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace valis {

inline constexpr int kTraceBands = 16;
inline constexpr int kTracePartialsPerCall = 1024;

/// The lower edge of a noise band, in hertz; band kTraceBands gives the top of the last one.
double traceBandEdge(int band);

struct TracePoint { float seconds = 0.0f, hertz = 0.0f, level = 0.0f; };

struct TracePartial
{
    float phase = 0.0f;                 ///< radians of a sine, at the first point
    std::vector<TracePoint> points;     ///< at least two, in time order
};

struct TraceNoise
{
    float seconds = 0.0f;
    std::array<float, kTraceBands> level {};
};

struct TraceCall
{
    int   key = 60;
    float seconds = 0.0f;
    std::string name;
    std::vector<TracePartial> partials;
    std::vector<TraceNoise> noise;
};

struct TraceOptions
{
    double lowHz = 300.0, highHz = 12000.0;     ///< what lies outside is taken for background
    double startSeconds = 0.0, endSeconds = 0.0;///< the stretch to trace; an end of 0 is the end of the file
    double gapSeconds = 0.15;                   ///< a quiet stretch this long ends a call
    double minSeconds = 0.05, maxSeconds = 6.0; ///< a shorter call is dropped, a longer one is cut
    double thresholdDb = 12.0;                  ///< how far above the background a call must stand
    int    maxCalls = 12;                       ///< the loudest are kept, in the order they come
    int    firstKey = 60;
};

struct TracedCall
{
    TraceCall call;
    double startSeconds = 0.0;      ///< where it is in the recording
    double aboveBackgroundDb = 0.0; ///< its loudest moment over the background: under about 20 the trace has gaps
    double lowestHz = 0.0, highestHz = 0.0; ///< between them lies the middle nine tenths of its tone
    double noiseShare = 0.0;        ///< share of its power that is noise, 0 to 1
    double agreement = 0.0;         ///< how far the partials' wave is the recording's own: their correlation, 1 when it is. Noise lowers it, as it has no wave to keep
    double windowMs = 0.0;          ///< the analysis window that gave the best agreement
};

std::vector<TracedCall> traceSound(const std::vector<float>& mono, double sampleRate, const TraceOptions& options);

std::string tracesToString(const std::vector<TraceCall>& calls);

/// Reads the text form. False, with a line number in `error`, for a line that cannot be played.
bool parseTraces(const std::string& text, std::vector<TraceCall>& calls, std::string& error);

struct PartialSettings
{
    float ratio = 1.0f;         ///< multiplies every frequency
    float speed = 1.0f;         ///< how fast the call goes by, with no change of pitch
    float tiltDb = 0.0f;        ///< decibels an octave above 1500 Hz, and the opposite below it
    float noise = 1.0f;         ///< multiplies the noise
};

/// Plays one call. Holds everything it needs, so starting and rendering allocate nothing.
class PartialPlayer
{
public:
    void start(const TraceCall& call, double sampleRate, std::uint32_t seed) noexcept;
    void stop() noexcept { playing = nullptr; }
    bool active() const noexcept { return playing != nullptr; }

    /// Adds `count` samples to `out`, at most 64 for a control slice's worth of accuracy. The call ends by itself.
    void render(float* out, int count, const PartialSettings& settings) noexcept;

private:
    const TraceCall* playing = nullptr;
    double rate = 48000.0, position = 0.0;
    std::array<double, kTracePartialsPerCall> phase {};
    std::array<std::uint16_t, kTracePartialsPerCall> cursor {};
    std::size_t noiseCursor = 0;
    std::uint32_t random = 1;
    struct Band { float b0 = 0, a1 = 0, a2 = 0, gain = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0, level = 0; };
    std::array<Band, kTraceBands> bands {};
};

/// The whole call as sound, for checking a trace.
std::vector<float> renderCall(const TraceCall& call, double sampleRate, std::size_t samples);

}  // namespace valis
