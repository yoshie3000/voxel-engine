#include "world/SunShadow.h"
#include "world/Sketch.h"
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
    dvec3 o = dvec3(u) * (double)((x + 0.5f) * texel) + dvec3(v) * (double)((y + 0.5f) * texel) + dvec3(s) * (double)top;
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
        if ((b & 0xC0000000u) && ((b >> sketch::SHIFT) & sketch::BRICK_BITS) && world.sk.size()) {
            // far land that names a sketch of the brick: the shadow is cast by its 5 cm cells, as the picture is drawn
            const uint32_t i = world.pageSketchBase(c) + ((b >> sketch::SHIFT) & sketch::BRICK_BITS) - 1;
            if ((size_t)(world.skTable + i) * 4 + 4 <= world.sk.size()) {
                const uint32_t* sk = world.sketchAt(i);
                const int bit = ((px & 7) >> 1) + ((py & 7) >> 1) * 4 + ((pz & 7) >> 1) * 16;
                if ((sk[bit >> 5] >> (bit & 31)) & 1u) return (float)t;
                t = std::max(t, boxExit(o, inv, d, px & ~1, py & ~1, pz & ~1, 2.0)) + eps;
                continue;
            }
        }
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

void SunShadowMap::init(const VoxelWorld& world, vec3 sunDir, int sizeTexels) {
    size = sizeTexels;
    s = glm::normalize(sunDir);
    vec3 ref = std::fabs(s.y) < 0.99f ? vec3(0, 1, 0) : vec3(1, 0, 0);
    u = glm::normalize(glm::cross(ref, s));
    v = glm::cross(s, u);
    vec3 dim = vec3(world.dim);
    top = -1e9f;
    for (int i = 0; i < 8; ++i) {
        vec3 c((i & 1) ? dim.x : 0.f, (i & 2) ? dim.y : 0.f, (i & 4) ? dim.z : 0.f);
        top = std::max(top, glm::dot(c, s));
    }
    top += 4.f;
    ++gen;
    slotTile.assign((size_t)tiles() * tiles(), glm::ivec2(0));
    slotState.assign((size_t)tiles() * tiles(), 0);
    complete = false;
}

void SunShadowMap::bakeTile(const VoxelWorld& world, glm::ivec2 t, std::vector<float>& out) const {
    out.resize((size_t)TILE * TILE);
    size_t i = 0;
    for (int y = t.y * TILE; y < (t.y + 1) * TILE; ++y)
        for (int x = t.x * TILE; x < (t.x + 1) * TILE; ++x) out[i++] = cast(world, x, y);
}

void SunShadowMap::window(glm::ivec2& t0, glm::ivec2& t1) const {
    const int half = size / 2 - TILE / 2;
    t0 = glm::ivec2((center.x - half) >> 8, (center.y - half) >> 8);
    t1 = glm::ivec2((center.x + half - 1) >> 8, (center.y + half - 1) >> 8);
}

int SunShadowMap::usable() const {
    int near = reach();
    if (complete) return near;
    glm::ivec2 t0, t1;
    window(t0, t1);
    for (int y = t0.y; y <= t1.y; ++y) for (int x = t0.x; x <= t1.x; ++x) {
        if (!missing(glm::ivec2(x, y))) continue;
        const int dx = std::max(x * TILE - center.x, center.x - (x + 1) * TILE), dy = std::max(y * TILE - center.y, center.y - (y + 1) * TILE);
        near = std::min(near, std::max(dx, dy) - 8);      // (soft edges look a few texels to the side)
    }
    return std::max(near, 0);
}

void SunShadowMap::wanted(std::vector<glm::ivec2>& out) const {
    out.clear();
    glm::ivec2 t0, t1;
    window(t0, t1);
    glm::ivec2 ct = center >> 8;
    for (int y = t0.y; y <= t1.y; ++y) for (int x = t0.x; x <= t1.x; ++x) {
        int i = slot(glm::ivec2(x, y));
        if (slotState[i] == 1 && slotTile[i] == glm::ivec2(x, y)) continue;
        out.push_back(glm::ivec2(x, y));
    }
    // missing tiles before stale ones, and the nearest of each kind last (the caller takes from the back)
    auto key = [&](glm::ivec2 t) {
        int i = slot(t);
        bool stale = slotState[i] == 2 && slotTile[i] == t;
        int d = std::max(std::abs(t.x - ct.x), std::abs(t.y - ct.y));
        return (stale ? 0 : 1000) - d;
    };
    std::sort(out.begin(), out.end(), [&](glm::ivec2 a, glm::ivec2 b) { return key(a) < key(b); });
}

void SunShadowMap::invalidateBox(vec3 mn, vec3 mx) {
    if (!size) return;
    glm::vec2 lo(1e9f), hi(-1e9f);
    for (int i = 0; i < 8; ++i) {
        vec3 c((i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z);
        glm::vec2 q(glm::dot(c, u) / texel, glm::dot(c, v) / texel);
        lo = glm::min(lo, q); hi = glm::max(hi, q);
    }
    glm::ivec2 t0 = glm::ivec2((int)std::floor(lo.x) >> 8, (int)std::floor(lo.y) >> 8), t1 = glm::ivec2((int)std::floor(hi.x) >> 8, (int)std::floor(hi.y) >> 8);
    if (t1.x - t0.x > tiles() || t1.y - t0.y > tiles()) { for (auto& st : slotState) if (st == 1) st = 2; return; }
    for (int y = t0.y; y <= t1.y; ++y) for (int x = t0.x; x <= t1.x; ++x) {
        int i = slot(glm::ivec2(x, y));
        if (slotState[i] == 1 && slotTile[i] == glm::ivec2(x, y)) slotState[i] = 2;
    }
}

glm::ivec4 SunShadowMap::rectFor(vec3 c, float radius) const {
    glm::vec2 q(glm::dot(c, u), glm::dot(c, v));
    float r = radius + 2.f * texel;
    int half = size / 2 - 1;
    int x0 = std::max(center.x - half, (int)std::floor((q.x - r) / texel)), x1 = std::min(center.x + half, (int)std::ceil((q.x + r) / texel) + 1);
    int y0 = std::max(center.y - half, (int)std::floor((q.y - r) / texel)), y1 = std::min(center.y + half, (int)std::ceil((q.y + r) / texel) + 1);
    return glm::ivec4(x0, y0, std::max(x0, x1), std::max(y0, y1));
}

void SunShadowMap::rebakeRows(const VoxelWorld& world, glm::ivec4 r, int row0, int row1, std::vector<float>& out) const {
    out.clear();
    for (int y = std::max(row0, r.y); y < std::min(row1, r.w); ++y)
        for (int x = r.x; x < r.z; ++x) out.push_back(cast(world, x, y));
}
