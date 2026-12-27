// include/valis/ScoreRandom.h
//
// The chance in a score: defined here and not taken from the standard library, so that a seed gives the same notes on every platform.
#pragma once

#include <cstdint>
#include <string>

namespace valis {

// splitmix64: a fixed, portable generator. A Gaussian is the sum of twelve uniforms less six.
class Random
{
public:
    explicit Random(std::uint64_t seed) : state(seed) {}

    double uniform()
    {
        state += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        z ^= z >> 31;
        return static_cast<double>(z >> 11) / 9007199254740992.0;
    }

    double gaussian()
    {
        double sum = 0.0;
        for (int i = 0; i < 12; ++i) sum += uniform();
        return sum - 6.0;
    }

private:
    std::uint64_t state;
};

inline std::uint64_t hashName(const std::string& s)
{
    std::uint64_t h = 1469598103934665603ULL;
    for (const char c : s)
    {
        h ^= static_cast<unsigned char>(c);
        h *= 1099511628211ULL;
    }
    return h;
}

} // namespace valis
