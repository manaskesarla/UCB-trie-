// rng.hpp - xorshift32 random numbers (same sequence as the C and Python versions).
#pragma once
#include <cstdint>

namespace ucb {

class Rng {
public:
    explicit Rng(uint32_t seed = 42) { reseed(seed); }
    void reseed(uint32_t seed) { state_ = seed ? seed : 0x2545F491u; }
    uint32_t next() {
        uint32_t x = state_;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state_ = x;
        return x;
    }
    double uniform() { return static_cast<double>(next()) / 4294967296.0; }  // [0, 1)

private:
    uint32_t state_;
};

}  // namespace ucb
