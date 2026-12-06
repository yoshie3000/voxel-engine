#pragma once
// Deterministic hashing and gradient noise used by world generation.
#include <cstdint>
#include <cmath>

namespace noise {

inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
inline uint32_t hash3i(int x, int y, int z, uint32_t seed = 0) {
    return hash32((uint32_t)x * 0x8da6b343U ^ hash32((uint32_t)y * 0xd8163841U ^ hash32((uint32_t)z * 0xcb1ab31fU ^ seed)));
}
inline uint32_t hash2i(int x, int z, uint32_t seed = 0) { return hash3i(x, 0x5bd1e995, z, seed); }
inline float hashToFloat(uint32_t h) { return (float)(h & 0xFFFFFFu) / 16777216.0f; }
inline float hash3f(int x, int y, int z, uint32_t seed = 0) { return hashToFloat(hash3i(x, y, z, seed)); }
inline float hash2f(int x, int z, uint32_t seed = 0) { return hashToFloat(hash2i(x, z, seed)); }

void init(uint32_t seed);
float perlin2(float x, float y);            // ~[-1,1]
float perlin3(float x, float y, float z);   // ~[-1,1]
float fbm2(float x, float y, int octaves, float lacunarity = 2.0f, float gain = 0.5f);
float fbm3(float x, float y, float z, int octaves, float lacunarity = 2.0f, float gain = 0.5f);
float ridged2(float x, float y, int octaves);

// Small deterministic RNG for placement.
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 1u) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float f() { return hashToFloat(next()); }
    float range(float a, float b) { return a + (b - a) * f(); }
    int irange(int a, int b) { return a + (int)(next() % (uint32_t)(b - a + 1)); }
};

} // namespace noise
