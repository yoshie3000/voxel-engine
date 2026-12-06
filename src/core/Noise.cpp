#include "core/Noise.h"
#include <algorithm>

namespace noise {

static int P[512];

void init(uint32_t seed) {
    int p[256];
    for (int i = 0; i < 256; ++i) p[i] = i;
    Rng r(seed * 2654435761u + 12345u);
    for (int i = 255; i > 0; --i) std::swap(p[i], p[r.next() % (uint32_t)(i + 1)]);
    for (int i = 0; i < 512; ++i) P[i] = p[i & 255];
}

static inline float fade(float t) { return t * t * t * (t * (t * 6.f - 15.f) + 10.f); }
static inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
static inline float grad3(int h, float x, float y, float z) {
    h &= 15;
    float u = h < 8 ? x : y;
    float v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
    return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
}
static inline float grad2(int h, float x, float y) {
    switch (h & 7) {
        case 0: return x + y; case 1: return -x + y; case 2: return x - y; case 3: return -x - y;
        case 4: return x; case 5: return -x; case 6: return y; default: return -y;
    }
}

float perlin2(float x, float y) {
    float fx = std::floor(x), fy = std::floor(y);
    int X = (int)fx & 255, Y = (int)fy & 255;
    x -= fx; y -= fy;
    float u = fade(x), v = fade(y);
    int A = P[X] + Y, B = P[X + 1] + Y;
    return lerp(lerp(grad2(P[A], x, y), grad2(P[B], x - 1, y), u),
                lerp(grad2(P[A + 1], x, y - 1), grad2(P[B + 1], x - 1, y - 1), u), v) * 0.7071f;
}

float perlin3(float x, float y, float z) {
    float fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    int X = (int)fx & 255, Y = (int)fy & 255, Z = (int)fz & 255;
    x -= fx; y -= fy; z -= fz;
    float u = fade(x), v = fade(y), w = fade(z);
    int A = P[X] + Y, AA = P[A] + Z, AB = P[A + 1] + Z;
    int B = P[X + 1] + Y, BA = P[B] + Z, BB = P[B + 1] + Z;
    return lerp(lerp(lerp(grad3(P[AA], x, y, z), grad3(P[BA], x - 1, y, z), u),
                     lerp(grad3(P[AB], x, y - 1, z), grad3(P[BB], x - 1, y - 1, z), u), v),
                lerp(lerp(grad3(P[AA + 1], x, y, z - 1), grad3(P[BA + 1], x - 1, y, z - 1), u),
                     lerp(grad3(P[AB + 1], x, y - 1, z - 1), grad3(P[BB + 1], x - 1, y - 1, z - 1), u), v), w);
}

float fbm2(float x, float y, int oct, float lac, float gain) {
    float s = 0, a = 1, n = 0;
    for (int i = 0; i < oct; ++i) { s += a * perlin2(x, y); n += a; x *= lac; y *= lac; a *= gain; x += 17.3f; }
    return s / n;
}
float fbm3(float x, float y, float z, int oct, float lac, float gain) {
    float s = 0, a = 1, n = 0;
    for (int i = 0; i < oct; ++i) { s += a * perlin3(x, y, z); n += a; x *= lac; y *= lac; z *= lac; a *= gain; x += 31.7f; }
    return s / n;
}
float ridged2(float x, float y, int oct) {
    float s = 0, a = 1, n = 0;
    for (int i = 0; i < oct; ++i) { float v = 1.f - std::fabs(perlin2(x, y)); s += a * v * v; n += a; x *= 2.f; y *= 2.f; a *= 0.5f; }
    return s / n;
}

} // namespace noise
