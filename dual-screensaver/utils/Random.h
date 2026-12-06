#pragma once
#include <cstdint>

// Replacement for rand()/srand(): the same generator as the MSVC runtime (one state per
// thread, values 0..DS_RAND_MAX), but identical on every OS, so a fixed seed renders the
// same frames everywhere.
constexpr int DS_RAND_MAX = 0x7FFF;

namespace ds_random_detail {
inline thread_local uint32_t state = 1;
}

inline void SeedRand(uint32_t seed) { ds_random_detail::state = seed; }

inline int Rand() {
    uint32_t& s = ds_random_detail::state;
    s = s * 214013u + 2531011u;
    return static_cast<int>((s >> 16) & DS_RAND_MAX);
}

// 32 random bits for seeding a std:: engine from the same stream.
inline uint32_t RandSeed() {
    const uint32_t a = static_cast<uint32_t>(Rand());
    const uint32_t b = static_cast<uint32_t>(Rand());
    const uint32_t c = static_cast<uint32_t>(Rand());
    return (a << 17) ^ (b << 2) ^ c;
}
