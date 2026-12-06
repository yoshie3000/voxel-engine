#include "world/Lighting.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <thread>

using namespace glm;

glm::vec4 LightVolume::sample(glm::vec3 p) const {
    if (rgba.empty()) return vec4(0, 0, 0, 1);
    ivec3 c = clamp(ivec3(floor(p * VOXELS_PER_METER / (float)LIGHT_CELL)), ivec3(0), dim - 1);
    const uint8_t* t = &rgba[4 * ((size_t)c.x + (size_t)dim.x * ((size_t)c.y + (size_t)dim.y * c.z))];
    vec4 v(t[0], t[1], t[2], t[3]);
    v /= 255.f; v *= v;
    return vec4(vec3(v) * 4.f, v.a);
}

void computeLightVolume(const VoxelWorld& w, const std::vector<LightSource>& lights, LightVolume& out, int threads) {
    if (threads <= 0) threads = std::max(1u, std::thread::hardware_concurrency());
    ivec3 d = w.dim / LIGHT_CELL;
    out.dim = d;
    size_t n = (size_t)d.x * d.y * d.z;
    auto idx = [&](int x, int y, int z) { return (size_t)x + (size_t)d.x * ((size_t)y + (size_t)d.y * z); };

    // Transmittance per cell from solid fraction.
    std::vector<float> T(n);
    std::atomic<int> zi{0};
    auto work = [&]() {
        for (int z; (z = zi++) < d.z;)
            for (int y = 0; y < d.y; ++y) for (int x = 0; x < d.x; ++x) {
                int cnt = 0;
                for (int k = 0; k < 8; ++k) cnt += w.brickSolidCount(x * 2 + (k & 1), y * 2 + ((k >> 1) & 1), z * 2 + (k >> 2));
                float frac = cnt / 4096.f;
                T[idx(x, y, z)] = clamp(1.f - frac * 1.6f, 0.f, 1.f);
            }
    };
    {
        std::vector<std::thread> th;
        for (int i = 0; i < threads; ++i) th.emplace_back(work);
        for (auto& t : th) t.join();
    }

    static const ivec3 nb[6] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };

    // ---- sky light ----
    std::vector<float> sky(n, 0.f);
    std::deque<uint32_t> q;
    for (int z = 0; z < d.z; ++z) for (int x = 0; x < d.x; ++x) {
        float s = 1.f;
        for (int y = d.y - 1; y >= 0 && s > 0.02f; --y) {
            size_t i = idx(x, y, z);
            s *= std::pow(T[i], 0.7f);
            sky[i] = s;
            if (s > 0.02f) q.push_back((uint32_t)i);
        }
    }
    auto relax = [&](std::vector<float>& f, float decay) {
        while (!q.empty()) {
            uint32_t i = q.front(); q.pop_front();
            int x = i % d.x, y = (i / d.x) % d.y, z = i / (d.x * d.y);
            float v = f[i] * decay;
            if (v < 0.01f) continue;
            for (auto& o : nb) {
                int X = x + o.x, Y = y + o.y, Z = z + o.z;
                if (X < 0 || Y < 0 || Z < 0 || X >= d.x || Y >= d.y || Z >= d.z) continue;
                size_t j = idx(X, Y, Z);
                float c = v * T[j];
                if (c > f[j] + 0.01f) { f[j] = c; q.push_back((uint32_t)j); }
            }
        }
    };
    relax(sky, 0.80f);

    // ---- block light, one channel at a time ----
    std::vector<float> blk[3];
    for (int ch = 0; ch < 3; ++ch) {
        blk[ch].assign(n, 0.f);
        for (const auto& L : lights) {
            ivec3 c = ivec3(floor(L.pos * VOXELS_PER_METER / (float)LIGHT_CELL));
            if (c.x < 0 || c.y < 0 || c.z < 0 || c.x >= d.x || c.y >= d.y || c.z >= d.z) continue;
            // seed the best open cell near the light
            size_t best = idx(c.x, c.y, c.z);
            for (auto& o : nb) {
                ivec3 e = clamp(c + o, ivec3(0), d - 1);
                if (T[idx(e.x, e.y, e.z)] > T[best]) best = idx(e.x, e.y, e.z);
            }
            if (L.color[ch] > blk[ch][best]) { blk[ch][best] = L.color[ch]; q.push_back((uint32_t)best); }
        }
        relax(blk[ch], 0.86f);
    }

    // ---- dilate into solid cells so trilinear filtering does not darken surfaces ----
    out.rgba.assign(n * 4, 0);
    for (int z = 0; z < d.z; ++z) for (int y = 0; y < d.y; ++y) for (int x = 0; x < d.x; ++x) {
        size_t i = idx(x, y, z);
        float v[4] = { blk[0][i], blk[1][i], blk[2][i], sky[i] };
        if (T[i] < 0.5f) {
            float acc[4] = { 0, 0, 0, 0 }, wsum = 0;
            for (auto& o : nb) {
                int X = x + o.x, Y = y + o.y, Z = z + o.z;
                if (X < 0 || Y < 0 || Z < 0 || X >= d.x || Y >= d.y || Z >= d.z) continue;
                size_t j = idx(X, Y, Z);
                if (T[j] < 0.5f) continue;
                acc[0] += blk[0][j]; acc[1] += blk[1][j]; acc[2] += blk[2][j]; acc[3] += sky[j]; wsum += 1;
            }
            if (wsum > 0) for (int k = 0; k < 4; ++k) v[k] = std::max(v[k], acc[k] / wsum);
        }
        for (int k = 0; k < 3; ++k) out.rgba[i * 4 + k] = (uint8_t)(255.f * std::sqrt(clamp(v[k] / 4.f, 0.f, 1.f)) + 0.5f);
        out.rgba[i * 4 + 3] = (uint8_t)(255.f * std::sqrt(clamp(v[3], 0.f, 1.f)) + 0.5f);
    }
}
