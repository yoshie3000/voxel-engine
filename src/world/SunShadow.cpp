#include "world/SunShadow.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

using glm::vec3; using glm::dvec3;

namespace {
// Distance along the ray to the far side of an axis-aligned box.
inline double boxExit(const dvec3& o, const dvec3& inv, const dvec3& d, double mnx, double mny, double mnz, double size) {
    double tx = ((d.x > 0 ? mnx + size : mnx) - o.x) * inv.x;
    double ty = ((d.y > 0 ? mny + size : mny) - o.y) * inv.y;
    double tz = ((d.z > 0 ? mnz + size : mnz) - o.z) * inv.z;
    return std::min(tx, std::min(ty, tz));
}
}

float SunShadowMap::cast(const VoxelWorld& world, int x, int y) const {
    dvec3 o = dvec3(u) * (double)(org.x + (x + 0.5f) * texel) + dvec3(v) * (double)(org.y + (y + 0.5f) * texel) + dvec3(s) * (double)top;
    dvec3 d = -dvec3(s);
    for (int a = 0; a < 3; ++a) if (std::fabs(d[a]) < 1e-9) d[a] = d[a] < 0 ? -1e-9 : 1e-9;
    dvec3 inv = 1.0 / d;
    dvec3 dim = dvec3(world.dim);
    double t0 = 0, t1 = 1e18;
    for (int a = 0; a < 3; ++a) {
        double ta = (0.0 - o[a]) * inv[a], tb = (dim[a] - o[a]) * inv[a];
        t0 = std::max(t0, std::min(ta, tb)); t1 = std::min(t1, std::max(ta, tb));
    }
    const double eps = 1e-4;
    double t = t0 + eps;
    for (int it = 0; it < 8192 && t < t1; ++it) {
        dvec3 p = o + d * t;
        int px = (int)std::floor(p.x), py = (int)std::floor(p.y), pz = (int)std::floor(p.z);
        if (!world.inBounds(px, py, pz)) break;
        int cx = px >> 6, cy = py >> 6, cz = pz >> 6;
        uint32_t c = world.coarse[world.coarseIndex(cx, cy, cz)];
        if (entryEmpty(c)) {
            int k = std::max(1, (int)(c & 0xFFu)) - 1;   // cells within k of this one are empty too
            t = std::max(t, boxExit(o, inv, d, (cx - k) * 64.0, (cy - k) * 64.0, (cz - k) * 64.0, (2 * k + 1) * 64.0)) + eps;
            continue;
        }
        if (c & SOLID_BIT) return (float)t;
        int bx = px >> 3, by = py >> 3, bz = pz >> 3;
        uint32_t b = world.pages[(size_t)c * 512 + VoxelWorld::localIndex(bx & 7, by & 7, bz & 7)];
        if (entryEmpty(b)) {
            int k = std::max(1, (int)(b & 0xFFu)) - 1;
            t = std::max(t, boxExit(o, inv, d, (bx - k) * 8.0, (by - k) * 8.0, (bz - k) * 8.0, (2 * k + 1) * 8.0)) + eps;
            continue;
        }
        if (b & SOLID_BIT) return (float)t;
        if (world.bricks[(size_t)b * 512 + VoxelWorld::localIndex(px & 7, py & 7, pz & 7)]) return (float)t;
        t = std::max(t, boxExit(o, inv, d, px, py, pz, 1.0)) + eps;
    }
    return 1e9f;
}

void SunShadowMap::bake(const VoxelWorld& world, vec3 sunDir, int threads) {
    s = glm::normalize(sunDir);
    vec3 ref = std::fabs(s.y) < 0.99f ? vec3(0, 1, 0) : vec3(1, 0, 0);
    u = glm::normalize(glm::cross(ref, s));
    v = glm::cross(s, u);
    vec3 dim = vec3(world.dim);
    glm::vec2 mn(1e9f), mx(-1e9f);
    top = -1e9f;
    for (int i = 0; i < 8; ++i) {
        vec3 c((i & 1) ? dim.x : 0.f, (i & 2) ? dim.y : 0.f, (i & 4) ? dim.z : 0.f);
        glm::vec2 q(glm::dot(c, u), glm::dot(c, v));
        mn = glm::min(mn, q); mx = glm::max(mx, q);
        top = std::max(top, glm::dot(c, s));
    }
    top += 4.f;
    org = mn - glm::vec2(2.f * texel);
    w = (int)std::ceil((mx.x - org.x) / texel) + 2;
    h = (int)std::ceil((mx.y - org.y) / texel) + 2;
    depth.assign((size_t)w * h, 1e9f);
    if (threads <= 0) threads = std::max(1u, std::thread::hardware_concurrency());
    std::atomic<int> row{0};
    auto work = [&]() {
        for (int y; (y = row.fetch_add(1)) < h;)
            for (int x = 0; x < w; ++x) depth[(size_t)y * w + x] = cast(world, x, y);
    };
    std::vector<std::thread> th;
    for (int i = 0; i < threads; ++i) th.emplace_back(work);
    for (auto& t : th) t.join();
}

glm::ivec4 SunShadowMap::rectFor(vec3 c, float radius) const {
    glm::vec2 q(glm::dot(c, u), glm::dot(c, v));
    float r = radius + 2.f * texel;
    int x0 = std::max(0, (int)std::floor((q.x - r - org.x) / texel)), x1 = std::min(w, (int)std::ceil((q.x + r - org.x) / texel) + 1);
    int y0 = std::max(0, (int)std::floor((q.y - r - org.y) / texel)), y1 = std::min(h, (int)std::ceil((q.y + r - org.y) / texel) + 1);
    return glm::ivec4(x0, y0, std::max(x0, x1), std::max(y0, y1));
}

void SunShadowMap::rebakeRows(const VoxelWorld& world, glm::ivec4 r, int row0, int row1) {
    for (int y = std::max(row0, r.y); y < std::min(row1, r.w); ++y)
        for (int x = r.x; x < r.z; ++x) depth[(size_t)y * w + x] = cast(world, x, y);
}

glm::ivec4 SunShadowMap::rebake(const VoxelWorld& world, vec3 c, float radius) {
    glm::vec2 q(glm::dot(c, u), glm::dot(c, v));
    float r = radius + 2.f * texel;
    int x0 = std::max(0, (int)std::floor((q.x - r - org.x) / texel)), x1 = std::min(w, (int)std::ceil((q.x + r - org.x) / texel) + 1);
    int y0 = std::max(0, (int)std::floor((q.y - r - org.y) / texel)), y1 = std::min(h, (int)std::ceil((q.y + r - org.y) / texel) + 1);
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) depth[(size_t)y * w + x] = cast(world, x, y);
    return glm::ivec4(x0, y0, std::max(x0, x1), std::max(y0, y1));
}
