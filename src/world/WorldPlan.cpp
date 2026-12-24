#include "world/WorldPlan.h"
#include "world/WorldMap.h"
#include "core/Noise.h"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <queue>

using namespace glm;
using noise::perlin2; using noise::fbm2;

namespace worldgen {

// ---------------------------------------------------------------------------
// LineIndex
// ---------------------------------------------------------------------------
static float segDist(vec2 p, vec2 a, vec2 b) {
    vec2 ab = b - a;
    float t = clamp(dot(p - a, ab) / std::max(dot(ab, ab), 1e-8f), 0.f, 1.f);
    return length(p - (a + ab * t));
}

void LineIndex::build(const std::vector<const std::vector<vec2>*>& lines, float sizeX, float sizeZ, float reach_) {
    reach = reach_;
    nx = (int)std::ceil(sizeX / cell); nz = (int)std::ceil(sizeZ / cell);
    segs.clear();
    cells.assign((size_t)nx * nz, {});
    for (size_t li = 0; li < lines.size(); ++li) {
        const std::vector<vec2>& l = *lines[li];
        for (size_t i = 0; i + 1 < l.size(); ++i) segs.push_back({ l[i], l[i + 1], (int)li });
    }
    const float slack = reach + cell * 0.7072f;
    for (size_t si = 0; si < segs.size(); ++si) {
        const Seg& s = segs[si];
        vec2 lo = min(s.a, s.b) - vec2(slack), hi = max(s.a, s.b) + vec2(slack);
        int x0 = clamp((int)std::floor(lo.x / cell), 0, nx - 1), x1 = clamp((int)std::floor(hi.x / cell), 0, nx - 1);
        int z0 = clamp((int)std::floor(lo.y / cell), 0, nz - 1), z1 = clamp((int)std::floor(hi.y / cell), 0, nz - 1);
        for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x) {
            vec2 c((x + 0.5f) * cell, (z + 0.5f) * cell);
            if (segDist(c, s.a, s.b) <= slack) cells[(size_t)z * nx + x].push_back((uint32_t)si);
        }
    }
}

float LineIndex::dist(vec2 p, vec2* dir, int* line) const {
    if (cells.empty()) return reach;
    int x = clamp((int)std::floor(p.x / cell), 0, nx - 1), z = clamp((int)std::floor(p.y / cell), 0, nz - 1);
    float best = reach;
    for (uint32_t si : cells[(size_t)z * nx + x]) {
        const Seg& s = segs[si];
        float d = segDist(p, s.a, s.b);
        if (d < best) { best = d; if (dir) *dir = normalize(s.b - s.a); if (line) *line = s.line; }
    }
    return best;
}

// ---------------------------------------------------------------------------
// Plan queries
// ---------------------------------------------------------------------------
static const vec2 kMouthLocal(0.f, -19.f);     // the cave mouth in cave coordinates

vec2 CaveSite::dir(vec2 d) const {
    if (mirror) d.x = -d.x;
    float c = std::cos(yaw), s = std::sin(yaw);
    return vec2(c * d.x - s * d.y, s * d.x + c * d.y);
}
vec2 CaveSite::toWorld(vec2 l) const {
    // a slow warp bends the tunnels differently for every seed; it fades out toward the mouth so that the
    // mouth still sits where the hill expects it
    float fade = smoothstep(5.f, 16.f, length(l - kMouthLocal));
    vec2 w(perlin2(l.x * 0.05f + warp.x, l.y * 0.05f + warp.y), perlin2(l.x * 0.05f + warp.z, l.y * 0.05f + warp.w));
    return hill + dir(l + w * (warp == vec4(0) ? 0.f : 2.6f * fade));
}

float CaveSite::hillAmount(float x, float z) const {
    vec2 d = vec2(x, z) - hill;
    float r0 = length(d);
    if (r0 > 34.f) return 0.f;
    float r = r0 + 4.5f * fbm2(x * 0.06f, z * 0.06f, 3);
    float toward = clamp(dot(d, dir(vec2(0, -1))) / std::max(r, 1e-3f), 0.f, 1.f);   // steeper on the side of the mouth
    float inner = mix(10.f, 15.5f, toward);
    float outer = mix(26.f, 19.0f, toward);
    return 1.f - smoothstep(inner, outer, r);
}
float Plan::hillAmount(float x, float z) const {
    float a = 0;
    for (const CaveSite& c : caves) a = std::max(a, c.hillAmount(x, z));
    return a;
}
vec2 Plan::hillNear(vec2 q) const {
    vec2 best = hill; float bd = 1e30f;
    for (const CaveSite& c : caves) { vec2 d = q - c.hill; float dd = dot(d, d); if (dd < bd) { bd = dd; best = c.hill; } }
    return best;
}
vec2 Plan::abbeyNear(vec2 q) const {
    vec2 best = abbey; float bd = 1e30f;
    for (vec2 a : abbeys) { vec2 d = q - a; float dd = dot(d, d); if (dd < bd) { bd = dd; best = a; } }
    return best;
}
int Plan::cityAt(vec2 q, float margin) const {
    for (size_t i = 0; i < cities.size(); ++i) {
        vec2 uv = cities[i].toCity(q);
        if (uv.x > -40.f - margin && uv.x < kCityLen + margin && std::fabs(uv.y) < kCityHalf + margin) return (int)i;
    }
    return -1;
}

float CitySite::mountainAmount(float x, float z) const {
    vec2 d = vec2(x, z) - mountain;
    float r0 = length(d);
    if (r0 > mountainR + 8.f) return 0.f;
    float r = r0 + 6.f * fbm2(x * 0.045f + 17.f, z * 0.045f, 3);
    return 1.f - smoothstep(mountainR * 0.16f, mountainR, r);
}
float Plan::mountainAmount(float x, float z, float* height) const {
    float a = 0;
    for (const CitySite& c : cities) { float m = c.mountainAmount(x, z); if (m > a) { a = m; if (height) *height = c.mountainH; } }
    return a;
}
static float segDistSq(vec2 p, vec2 a, vec2 b);
static float patchIn(const std::vector<Patch>& v, float x, float z, float off);
float Plan::rangeDist(vec2 q) const {
    if (user) return -user->at(user->mount, q.x, q.y);
    float best = 1e9f;
    for (const Range& r : ranges) {
        float d2 = 1e18f;
        for (size_t i = 0; i + 1 < r.ridge.size(); ++i) d2 = std::min(d2, segDistSq(q, r.ridge[i], r.ridge[i + 1]));
        best = std::min(best, std::sqrt(d2) - r.width);
    }
    return best;
}
// The flanks are kept on a grid (the ridge lines are long, and the ground asks millions of times).
void Plan::buildRangeGrid() {
    rangeAmt.clear(); rangeHgt.clear(); rangeNear.clear(); rgx = rgz = 0;
    swampGrid.clear(); deepGrid.clear();
    pgx = (int)std::ceil(sizeX / 4.f) + 1; pgz = (int)std::ceil(sizeZ / 4.f) + 1;
    if (!swamps.empty() && !user) { std::vector<float> g((size_t)pgx * pgz); for (int z = 0; z < pgz; ++z) for (int x = 0; x < pgx; ++x) g[(size_t)z * pgx + x] = patchIn(swamps, x * 4.f, z * 4.f, 61.f); swampGrid.swap(g); }
    if (!deepwoods.empty() && !user) { std::vector<float> g((size_t)pgx * pgz); for (int z = 0; z < pgz; ++z) for (int x = 0; x < pgx; ++x) g[(size_t)z * pgx + x] = patchIn(deepwoods, x * 4.f, z * 4.f, 127.f); deepGrid.swap(g); }
    {
        std::vector<std::vector<vec2>> lines;
        for (const Pass& ps : passes) lines.push_back({ ps.a, ps.c, ps.b });
        std::vector<const std::vector<vec2>*> ptr;
        for (const auto& l : lines) ptr.push_back(&l);
        passLines = LineIndex();
        passLines.cell = 16.f;
        if (!ptr.empty()) passLines.build(ptr, sizeX, sizeZ, kPassHalf);
    }
    if (ranges.empty()) return;
    rgx = (int)std::ceil(sizeX / 4.f) + 1; rgz = (int)std::ceil(sizeZ / 4.f) + 1;
    rangeAmt.assign((size_t)rgx * rgz, 0.f); rangeHgt.assign((size_t)rgx * rgz, 0.f);
    if (user) {
        // a drawn range rises from its drawn foot to a crest as far in as the range is deep
        const UserLand& U = *user;
        for (int z = 0; z < rgz; ++z) for (int x = 0; x < rgx; ++x) {
            const float mx = x * 4.f, mz = z * 4.f, in = U.at(U.mount, mx, mz);
            if (in <= 0.f) continue;
            int ix = clamp((int)(mx / UserLand::g), 0, U.nx - 2), iz = clamp((int)(mz / UserLand::g), 0, U.nz - 2);
            float w = 0, h = 0;
            for (int k = 0; k < 4; ++k) { size_t i = (size_t)(iz + (k >> 1)) * U.nx + ix + (k & 1); w = std::max(w, U.mountW[i]); h = std::max(h, U.mountH[i]); }
            if (w <= 0.f) continue;
            float lin = clamp(in / w, 0.f, 1.f);
            size_t k = (size_t)z * rgx + x;
            rangeAmt[k] = 0.45f * lin + 0.55f * lin * lin * (3.f - 2.f * lin); rangeHgt[k] = h;
        }
    }
    for (const Range& r : ranges) {
        if (user) break;
        float total = 0;
        for (size_t i = 0; i + 1 < r.ridge.size(); ++i) total += length(r.ridge[i + 1] - r.ridge[i]);
        float run = 0;
        for (size_t i = 0; i + 1 < r.ridge.size(); ++i) {
            vec2 a = r.ridge[i], b = r.ridge[i + 1];
            float len = length(b - a);
            vec2 lo = min(a, b) - vec2(r.width + 4.f), hi = max(a, b) + vec2(r.width + 4.f);
            for (int z = std::max(0, (int)(lo.y / 4.f)); z <= std::min(rgz - 1, (int)(hi.y / 4.f) + 1); ++z)
                for (int x = std::max(0, (int)(lo.x / 4.f)); x <= std::min(rgx - 1, (int)(hi.x / 4.f) + 1); ++x) {
                    vec2 q(x * 4.f, z * 4.f), ab = b - a;
                    float t = clamp(dot(q - a, ab) / std::max(dot(ab, ab), 1e-6f), 0.f, 1.f);
                    float d = length(q - (a + ab * t));
                    // the range is lower and narrower toward its two ends
                    float s = (run + t * len) / std::max(total, 1.f);
                    float taper = 0.62f + 0.38f * smoothstep(0.f, 0.22f, std::min(s, 1.f - s));
                    float lin = 1.f - clamp(d / (r.width * taper), 0.f, 1.f);                  // a pointed crest, a soft foot
                    float amt = 0.45f * lin + 0.55f * lin * lin * (3.f - 2.f * lin);
                    size_t k = (size_t)z * rgx + x;
                    if (amt > rangeAmt[k]) { rangeAmt[k] = amt; rangeHgt[k] = r.height * taper; }
                }
            run += len;
        }
    }
    int nx = (rgx + 3) / 4, nz = (rgz + 3) / 4;
    rangeNear.assign((size_t)nx * nz, 0);
    for (int z = 0; z < rgz; ++z) for (int x = 0; x < rgx; ++x) if (rangeAmt[(size_t)z * rgx + x] > 0.f)
        for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) {       // the foot wanders by up to 9 m
            int cx = x / 4 + dx, cz = z / 4 + dz;
            if (cx >= 0 && cz >= 0 && cx < nx && cz < nz) rangeNear[(size_t)cz * nx + cx] = 1;
        }
}
float Plan::passAmount(vec2 q) const {
    if (passLines.cells.empty()) return 0.f;
    float d = passLines.dist(q);
    if (d >= kPassHalf) return 0.f;
    d += 9.f * fbm2(q.x * 0.028f + 19.f, q.y * 0.028f + 5.f, 2);                    // the valley winds a little
    return 1.f - smoothstep(6.f, kPassHalf, d);
}
bool Plan::cragged(float x, float z) const {
    float pass = 0, ra = rangeAmount(x, z, nullptr, &pass);
    return ra > kCragAt && pass < kPassOpen - 0.12f;
}
float Plan::patchDist(const std::vector<Patch>& v, vec2 q) const {
    float best = 1e9f;
    for (const Patch& t : v) best = std::min(best, length(q - t.c) - t.r);
    return best;
}
// Meters inside the nearest patch. The edge swings in and out by up to half the radius.
static float patchIn(const std::vector<Patch>& v, float x, float z, float off) {
    float best = -1e9f;
    for (const Patch& t : v) {
        float d = length(vec2(x, z) - t.c);
        if (d > t.r * 1.9f + 12.f) { best = std::max(best, t.r - d); continue; }
        float w = t.r * clamp(1.1f * fbm2(x * 0.0058f + off, z * 0.0058f + 3.f * off, 2) + 0.4f * fbm2(x * 0.019f + off, z * 0.019f, 2), -0.85f, 0.85f) + 6.f * fbm2(x * 0.06f + off, z * 0.06f, 2);
        best = std::max(best, t.r - d + w * (1.f - smoothstep(t.r * 1.3f, t.r * 1.9f + 12.f, d)));
    }
    return best;
}
static float gridAt(const std::vector<float>& g, int gx, int gz, float x, float z) {
    float fx = clamp(x / 4.f, 0.f, (float)gx - 1.001f), fz = clamp(z / 4.f, 0.f, (float)gz - 1.001f);
    int ix = (int)fx, iz = (int)fz;
    const float* a = &g[(size_t)iz * gx + ix];
    float tx = fx - ix, tz = fz - iz;
    return mix(mix(a[0], a[1], tx), mix(a[gx], a[gx + 1], tx), tz);
}
float Plan::swampIn(float x, float z) const { return swamps.empty() ? -1e9f : user ? user->at(user->swamp, x, z) : (swampGrid.empty() ? patchIn(swamps, x, z, 61.f) : gridAt(swampGrid, pgx, pgz, x, z)); }
float Plan::deepIn(float x, float z) const { return deepwoods.empty() ? -1e9f : user ? user->at(user->deep, x, z) : (deepGrid.empty() ? patchIn(deepwoods, x, z, 127.f) : gridAt(deepGrid, pgx, pgz, x, z)); }
float Plan::rangeAmount(float x, float z, float* height, float* pass) const {
    if (rangeAmt.empty()) return 0.f;
    {
        int nx = (rgx + 3) / 4, nz = (rgz + 3) / 4, cx = (int)(x * (1.f / 16.f)), cz = (int)(z * (1.f / 16.f));
        if (cx < 0 || cz < 0 || cx >= nx || cz >= nz || !rangeNear[(size_t)cz * nx + cx]) return 0.f;
    }
    // the foot of the range wanders in and out
    float wx = x + 9.f * fbm2(x * 0.02f + 71.f, z * 0.02f, 2), wz = z + 9.f * fbm2(x * 0.02f, z * 0.02f + 133.f, 2);
    float fx = clamp(wx / 4.f, 0.f, (float)rgx - 1.001f), fz = clamp(wz / 4.f, 0.f, (float)rgz - 1.001f);
    int ix = (int)fx, iz = (int)fz;
    const float* a = &rangeAmt[(size_t)iz * rgx + ix];
    if (a[0] + a[1] + a[rgx] + a[rgx + 1] <= 0.f) return 0.f;
    float tx = fx - ix, tz = fz - iz;
    if (height) { const float* h = &rangeHgt[(size_t)iz * rgx + ix]; *height = std::max(std::max(h[0], h[1]), std::max(h[rgx], h[rgx + 1])); }
    if (pass) *pass = passAmount(vec2(x, z));
    return mix(mix(a[0], a[1], tx), mix(a[rgx], a[rgx + 1], tx), tz);
}
float Plan::towerDist(vec2 p) const {
    float best = 1e9f;
    for (const TowerSite& t : towers) best = std::min(best, length(p - t.c));
    return best;
}

static inline float oneLake(vec2 c, float scale, float x, float z, float seedOff) {
    vec2 q = (vec2(x, z) - c) / vec2(1.f, 1.15f);
    float l = length(q);
    if (l > 12.5f * scale + 40.f) return l - 12.5f * scale - 4.f;
    return l - 12.5f * scale - std::min(3.2f * scale, 7.f) * fbm2(x * 0.09f + 3.f + seedOff, z * 0.09f, 3) - (scale > 1.5f ? 0.28f * 12.5f * scale * fbm2(x * 0.022f + seedOff, z * 0.022f + 5.f, 2) : 0.f);
}
float Plan::lakeDist(float x, float z, int* which) const {
    float best = oneLake(lake, lakeScale, x, z, 0.f);
    if (which) *which = -1;
    if (user && userLakes > 0) {                               // the lakes of a hand-drawn world keep their drawn shores
        float d = -user->at(user->lake, x, z);
        if (d < best) { best = d; if (which) *which = std::min(user->lakeAt(x, z), userLakes - 1); }
    }
    for (size_t i = (size_t)userLakes; i < lakes.size(); ++i) {
        float d0 = length(vec2(x, z) - lakes[i].c) - 12.5f * lakes[i].scale * 1.6f - 8.f;      // cannot be nearer than this
        if (d0 > best) continue;
        float d = oneLake(lakes[i].c, lakes[i].scale, x, z, 13.f * (float)(i + 1));
        if (d < best) { best = d; if (which) *which = (int)i; }
    }
    return best;
}

// The shoreline: the edge of the grid drawn inward by `island` meters, with rounded corners, pushed in and out
// by two octaves of slow noise (bays and headlands) and one of fast (coves).
float Plan::coast(float x, float z) const {
    if (island <= 0) return 1e9f;
    if (user) return std::min(user->at(user->coast, x, z), std::min(std::min(x, z), std::min(sizeX - x, sizeZ - z)) - 40.f);
    vec2 half(sizeX * 0.5f, sizeZ * 0.5f), q = abs(vec2(x, z) - half);
    float edge = std::min(half.x - q.x, half.y - q.y);                 // meters to the edge of the grid
    float rc = std::min(half.x, half.y) * 0.62f;                       // corner radius
    vec2 d = q - (half - vec2(rc));
    float box = rc - length(max(d, vec2(0.f))) - std::min(std::max(d.x, d.y), 0.f);     // meters inside the rounded square
    float n = coastWobble * (0.62f * fbm2(x * 0.0021f + 31.f, z * 0.0021f + 7.f, 2) + 0.3f * fbm2(x * 0.0056f + 3.f, z * 0.0056f + 91.f, 2) + 0.08f * fbm2(x * 0.021f, z * 0.021f + 53.f, 2));
    return std::min(box - island - n, edge - 40.f);
}
vec2 Plan::seaward(float x, float z) const {
    float e = 3.f;
    vec2 g(coast(x + e, z) - coast(x - e, z), coast(x, z + e) - coast(x, z - e));
    float l = length(g);
    return l > 1e-4f ? -g / l : vec2(1, 0);
}

float Plan::rolling(float x, float z) const {
    if (rollHeight <= 0 || hillMask.empty()) return 0.f;
    float fx = clamp(x / 8.f - 0.5f, 0.f, (float)hmx - 1.001f), fz = clamp(z / 8.f - 0.5f, 0.f, (float)hmz - 1.001f);
    int ix = (int)fx, iz = (int)fz;
    float tx = fx - ix, tz = fz - iz;
    const float* m = &hillMask[(size_t)iz * hmx + ix];
    float mask = mix(mix(m[0], m[1], tx), mix(m[hmx], m[hmx + 1], tx), tz);
    if (mask <= 0.f) return 0.f;
    mask = mask * mask * (3.f - 2.f * mask);
    // broad swells a couple of hundred meters across, with smaller rises riding on them; the hollows between stay level
    float n1 = fbm2(x * 0.0046f + 5.f, z * 0.0046f + 77.f, 3), n2 = fbm2(x * 0.0125f + 91.f, z * 0.0125f, 3);
    float hgt = smoothstep(-0.32f, 0.5f, n1);
    hgt = hgt * (0.78f + 0.5f * n2) + 0.16f * smoothstep(-0.1f, 0.6f, n2);
    return rollHeight * mask * std::max(hgt, 0.f);
}

float Plan::torAmount(float x, float z) const {
    float a = 0;
    for (const Tor& t : tors) a = std::max(a, 1.f - smoothstep(3.5f, t.outer, length(vec2(x, z) - t.c)));
    return a;
}

float Plan::castleBox(float x, float z) const {
    vec2 d = abs(vec2(x, z) - castle) - vec2(kMoatBox);
    return length(max(d, vec2(0.f))) + std::min(std::max(d.x, d.y), 0.f);
}

float Settlement::box(float x, float z) const {
    vec2 d = abs(vec2(x, z) - c) - worldHalf();
    return length(max(d, vec2(0.f))) + std::min(std::max(d.x, d.y), 0.f);
}
float Plan::townBox(float x, float z, float* level) const {
    float best = 1e9f;
    if (hasTown) {
        vec2 d = abs(vec2(x, z) - town) - vec2(kTownHalf);
        best = length(max(d, vec2(0.f))) + std::min(std::max(d.x, d.y), 0.f);
        if (level) *level = townY;
    }
    for (const Settlement& s : settlements) {
        float d = s.box(x, z);
        if (d < best) { best = d; if (level) *level = s.y; }
    }
    return best;
}

float Plan::fordDist(vec2 p) const {
    float best = 1e9f;
    for (vec2 f : fords) best = std::min(best, length(p - f));
    return best;
}

bool Plan::waterNear(float x, float z) const {
    if (waterMask.empty()) return true;
    int cx = clamp((int)std::floor(x / 3.2f), 0, wmx - 1), cz = clamp((int)std::floor(z / 3.2f), 0, wmz - 1);
    return waterMask[(size_t)cz * wmx + cx] != 0;
}

static inline float bump(float t) { return 1.f - smoothstep(0.4f, 1.f, t); }

float Plan::forest(float x, float z) const {
    vec2 p(x, z);
    float f = 1.5f * fbm2(x * 0.018f + 71.f, z * 0.018f + 13.f, 3) + forestBias;
    // on a hand-drawn world the map says where the woods stand; the noise only frays their edge
    if (user) f = clamp(user->at(user->forest, x, z) / 12.f, -1.7f, 1.7f) + 0.3f * fbm2(x * 0.05f + 71.f, z * 0.05f + 13.f, 2);
    f += 0.55f * bump(length(p - hillNear(p)) / 60.f) + 0.3f * bump(length(p - spawn) / 34.f);
    f -= 0.8f * bump(castleBox(x, z) / 30.f) + 0.5f * bump(length(p - abbeyNear(p)) / 30.f) + 0.45f * bump(length(p - lake) / (12.5f * lakeScale + 20.f))
       + 0.4f * bump(length(p - circle) / 20.f);
    for (const CitySite& c : cities) f -= 0.9f * bump(length(p - (c.gate - c.U() * 10.f)) / 26.f);
    if (hasTown || !settlements.empty()) f -= 1.2f * bump(townBox(x, z) / 16.f);          // fields, not woods, under the town walls
    if (!deepwoods.empty()) f += 2.5f * smoothstep(-6.f, 30.f, deepIn(x, z));       // the deep forests are woodland through and through
    if (!landH.empty() && !rangeAmt.empty()) f += 0.45f * smoothstep(0.04f, 0.25f, rangeAmount(x, z));      // woods like to climb the feet of the ranges
    if (!swamps.empty()) f -= 4.f * smoothstep(-14.f, 6.f, swampIn(x, z));          // and no wood stands in a swamp
    return f;
}
float Plan::moor(float x, float z) const {
    vec2 p(x, z);
    float m = 1.5f * fbm2(x * 0.016f + 7.f, z * 0.016f + 91.f, 3) + moorBias;
    if (user) m = clamp(user->at(user->moor, x, z) / 12.f, -1.7f, 1.7f) + 0.3f * fbm2(x * 0.05f + 7.f, z * 0.05f + 91.f, 2);
    m += 0.5f * bump(length(p - abbeyNear(p)) / 42.f) + 0.5f * bump(length(p - circle) / 30.f);
    for (const Tor& t : tors) m += 0.4f * bump(length(p - t.c) / (t.outer + 16.f));
    m -= 0.7f * bump(castleBox(x, z) / 26.f) + 0.5f * bump(length(p - spawn) / 30.f);
    if (hasTown || !settlements.empty()) m -= 0.8f * bump(townBox(x, z) / 24.f);
    if (!swamps.empty()) m -= 4.f * smoothstep(-14.f, 6.f, swampIn(x, z));
    return m;
}

void Plan::finish() {
    if (caves.empty()) caves.push_back(caveNow());
    if (abbeys.empty()) abbeys.push_back(abbey);
    if (city && cities.empty()) { CitySite c; c.gate = gate; c.mountain = mountain; c.gateDir = gateDir; c.mountainR = mountainR; c.mountainH = mountainH; cities.push_back(c); }
    useCave(0); useAbbey(0); if (!cities.empty()) useCity(0);
    std::vector<const std::vector<vec2>*> lines = { &pathCave, &roadCastle, &trackAbbey, &trackCircle };
    for (const auto& t : tracks) lines.push_back(&t);
    paths.build(lines, sizeX, sizeZ, 8.f);
    std::vector<const std::vector<vec2>*> water = { &riverIn, &riverMid, &riverOut };
    for (const auto& t : streams) water.push_back(&t);
    rivers.build(water, sizeX, sizeZ, 14.f);
    wmx = (int)std::ceil(sizeX / 3.2f); wmz = (int)std::ceil(sizeZ / 3.2f);
    std::vector<uint8_t> mask((size_t)wmx * wmz, 0);
    for (int z = 0; z < wmz; ++z) for (int x = 0; x < wmx; ++x) {
        float mx = (x + 0.5f) * 3.2f, mz = (z + 0.5f) * 3.2f;
        const float slack = 2.3f;            // half the diagonal of a cell
        bool near = castleBox(mx, mz) < 17.f + slack || rivers.dist(vec2(mx, mz)) < 13.5f + slack || lakeDist(mx, mz) < 16.f + slack + 2.f * lakeScale
                 || coast(mx, mz) < 45.f + slack || swampIn(mx, mz) > -4.f - slack;
        mask[(size_t)z * wmx + x] = near;
    }
    waterMask.swap(mask);
    if (hillMask.empty()) buildHillMask();
}

static float segDistSq(vec2 p, vec2 a, vec2 b) {
    vec2 ab = b - a, ap = p - a;
    float t = clamp(dot(ap, ab) / std::max(dot(ab, ab), 1e-8f), 0.f, 1.f);
    vec2 d = ap - ab * t;
    return dot(d, d);
}

// Where the hills may rise. Every site keeps the level ground it was designed for, water lies in broad level
// valleys and the shore is low, so the hills fade out toward all of them.
void Plan::buildHillMask() {
    hmx = (int)std::ceil(sizeX / 8.f) + 1; hmz = (int)std::ceil(sizeZ / 8.f) + 1;
    hillMask.assign((size_t)hmx * hmz, rollHeight > 0 ? 1.f : 0.f);
    if (rollHeight <= 0) return;
    // distance to the nearest river, by brute force over a coarse binning of the segments
    std::vector<std::pair<vec2, vec2>> segs;
    for (const std::vector<vec2>* l : { &riverIn, &riverMid, &riverOut }) for (size_t i = 0; i + 1 < l->size(); ++i) segs.push_back({ (*l)[i], (*l)[i + 1] });
    for (const auto& l : streams) for (size_t i = 0; i + 1 < l.size(); ++i) segs.push_back({ l[i], l[i + 1] });
    const float RR = 84.f, bin = 96.f;
    int bx = (int)std::ceil(sizeX / bin), bz = (int)std::ceil(sizeZ / bin);
    std::vector<std::vector<int>> bins((size_t)bx * bz);
    for (int i = 0; i < (int)segs.size(); ++i) {
        vec2 lo = min(segs[i].first, segs[i].second) - vec2(RR), hi = max(segs[i].first, segs[i].second) + vec2(RR);
        for (int z = std::max(0, (int)(lo.y / bin)); z <= std::min(bz - 1, (int)(hi.y / bin)); ++z)
            for (int x = std::max(0, (int)(lo.x / bin)); x <= std::min(bx - 1, (int)(hi.x / bin)); ++x) bins[(size_t)z * bx + x].push_back(i);
    }
    auto rect = [](vec2 q, vec2 lo, vec2 hi) { vec2 d = max(max(lo - q, q - hi), vec2(0.f)); return length(d); };
    for (int z = 0; z < hmz; ++z) for (int x = 0; x < hmx; ++x) {
        float mx = (x + 0.5f) * 8.f, mz = (z + 0.5f) * 8.f;
        vec2 q(mx, mz);
        float m = smoothstep(26.f, island > 0 ? 170.f : 110.f, coast(mx, mz));
        if (m > 0) {
            float r2 = RR * RR;
            int cx = clamp((int)(mx / bin), 0, bx - 1), cz = clamp((int)(mz / bin), 0, bz - 1);
            for (int i : bins[(size_t)cz * bx + cx]) r2 = std::min(r2, segDistSq(q, segs[i].first, segs[i].second));
            m *= smoothstep(15.f, 80.f, std::sqrt(r2));
        }
        if (m > 0) m *= smoothstep(8.f, 64.f, lakeDist(mx, mz));
        if (m > 0) m *= smoothstep(44.f, 110.f, castleBox(mx, mz));
        for (vec2 ab : abbeys) if (m > 0) m *= smoothstep(12.f, 64.f, rect(q, ab + vec2(-26, -16), ab + vec2(48, 23)));
        for (const CaveSite& c : caves) if (m > 0) m *= smoothstep(58.f, 120.f, length(q - c.hill));
        if (m > 0 && (hasTown || !settlements.empty())) m *= smoothstep(16.f, 76.f, townBox(mx, mz)) * (hasTown ? smoothstep(12.f, 60.f, length(q - spawn)) : 1.f);
        if (m > 0) m *= smoothstep(13.f, 50.f, length(q - circle));
        for (const CitySite& c : cities) if (m > 0) {
            m *= smoothstep(c.mountainR + 6.f, c.mountainR + 70.f, length(q - c.mountain));
            m *= smoothstep(8.f, 60.f, rect(c.toCity(q), vec2(-40.f, -46.f), vec2(124.f, 46.f)));
        }
        if (m > 0 && !swamps.empty()) m *= smoothstep(6.f, 70.f, -swampIn(mx, mz));      // a swamp lies in a broad hollow
        hillMask[(size_t)z * hmx + x] = m;
    }
    // the cave system reaches out from under its hill; the mask must be level over all of it (58 m covers the lot)
}

// ---------------------------------------------------------------------------
// The original hand-made layout. Also the fallback when no seeded layout can be found.
// ---------------------------------------------------------------------------
Plan classicPlan(uint32_t seed) {
    Plan p;
    p.seed = seed; p.attempt = -1;
    p.tors = { { vec2(132, 108), 12.f, 6.5f }, { vec2(64, 141), 9.5f, 4.5f } };
    p.pathCave = { {16, 12}, {22, 18}, {30, 22}, {38, 27}, {46, 31}, {52, 35}, {54, 39}, {54, 44} };
    p.roadCastle = { {46, 31}, {58, 29.5f}, {70, 31}, {82, 35}, {92, 38}, {98.4f, 38} };
    p.trackAbbey = { {22, 18}, {17, 30}, {14, 44}, {15, 58}, {18, 72}, {23, 84}, {28, 94}, {28, 104}, {28.5f, 114} };
    p.riverIn = { {141, -3}, {138, 7}, {133.5f, 15}, {130, 21.5f} };
    p.riverMid = { {111, 54.5f}, {107.5f, 62}, {101, 69.5f}, {96.5f, 80}, {99, 91}, {104, 101}, {107, 110} };
    p.riverOut = { {103, 134}, {97, 142}, {93, 150}, {91, 160} };
    p.finish();
    return p;
}

// ---------------------------------------------------------------------------
// Seeded layout
// ---------------------------------------------------------------------------
namespace {

struct Disc { vec2 c; float r; };

// The footprint of the cave system in cave coordinates (see buildCaves in WorldGen.cpp).
const Disc kCaveLocal[] = {
    { { 0, -18.6f }, 2.5f }, { { 0, -14 }, 2.2f }, { { -2, -9 }, 2.0f }, { { -7, -4 }, 2.1f }, { { -12, 1 }, 7.0f },
    { { -9.5f, 3.5f }, 1.7f }, { { -8, 2 }, 2.0f }, { { 1, 5 }, 2.1f }, { { 7, 4 }, 6.5f }, { { 10, 8 }, 1.7f }, { { 13, 11 }, 1.2f },
    { { -17, -2 }, 2.0f }, { { -23, -8 }, 2.0f }, { { -27, -15 }, 2.1f }, { { -30, -20 }, 7.5f },
};

float polyDist(const std::vector<vec2>& l, vec2 p) {
    float best = 1e9f;
    for (size_t i = 0; i + 1 < l.size(); ++i) best = std::min(best, segDist(p, l[i], l[i + 1]));
    return best;
}
float polyLength(const std::vector<vec2>& l) {
    float s = 0;
    for (size_t i = 0; i + 1 < l.size(); ++i) s += length(l[i + 1] - l[i]);
    return s;
}
vec2 polyAt(const std::vector<vec2>& l, float s) {
    for (size_t i = 0; i + 1 < l.size(); ++i) {
        float L = length(l[i + 1] - l[i]);
        if (s <= L) return mix(l[i], l[i + 1], L > 0 ? s / L : 0.f);
        s -= L;
    }
    return l.back();
}
vec2 polyClosest(const std::vector<vec2>& l, vec2 p) {
    float best = 1e9f; vec2 q = l.front();
    for (size_t i = 0; i + 1 < l.size(); ++i) {
        vec2 ab = l[i + 1] - l[i];
        float t = clamp(dot(p - l[i], ab) / std::max(dot(ab, ab), 1e-8f), 0.f, 1.f);
        vec2 c = l[i] + ab * t;
        if (length(p - c) < best) { best = length(p - c); q = c; }
    }
    return q;
}

// A wandering line from a to b: midpoint displacement, then one round of corner cutting.
std::vector<vec2> meander(noise::Rng& rng, vec2 a, vec2 b, float wander) {
    std::vector<vec2> l = { a, b };
    for (int pass = 0; pass < 5; ++pass) {
        std::vector<vec2> o;
        bool any = false;
        for (size_t i = 0; i + 1 < l.size(); ++i) {
            o.push_back(l[i]);
            vec2 d = l[i + 1] - l[i];
            float L = length(d);
            if (L > 9.f) { o.push_back((l[i] + l[i + 1]) * 0.5f + vec2(-d.y, d.x) * (rng.range(-1.f, 1.f) * wander)); any = true; }
        }
        o.push_back(l.back());
        l.swap(o);
        if (!any) break;
    }
    return l;
}
std::vector<vec2> chaikin(const std::vector<vec2>& l) {
    if (l.size() < 3) return l;
    std::vector<vec2> o = { l.front() };
    for (size_t i = 0; i + 1 < l.size(); ++i) {
        if (i > 0) o.push_back(mix(l[i], l[i + 1], 0.25f));
        if (i + 2 < l.size()) o.push_back(mix(l[i], l[i + 1], 0.75f));
    }
    o.push_back(l.back());
    return o;
}
void simplify(const std::vector<vec2>& l, size_t a, size_t b, float eps, std::vector<char>& keep) {
    if (b <= a + 1) return;
    float worst = 0; size_t wi = a;
    for (size_t i = a + 1; i < b; ++i) { float d = segDist(l[i], l[a], l[b]); if (d > worst) { worst = d; wi = i; } }
    if (worst > eps) { keep[wi] = 1; simplify(l, a, wi, eps, keep); simplify(l, wi, b, eps, keep); }
}
std::vector<vec2> simplified(const std::vector<vec2>& l, float eps) {
    if (l.size() < 3) return l;
    std::vector<char> keep(l.size(), 0);
    keep.front() = keep.back() = 1;
    simplify(l, 0, l.size() - 1, eps, keep);
    std::vector<vec2> o;
    for (size_t i = 0; i < l.size(); ++i) if (keep[i]) o.push_back(l[i]);
    return o;
}

struct Planner {
    Plan p;
    noise::Rng rng;
    // Draws x before z. Writing vec2(rng.range(..), rng.range(..)) would leave the order to the compiler,
    // and the same seed would then give different lands on different machines.
    vec2 rnd2(float x0, float x1, float z0, float z1) { float x = rng.range(x0, x1); float z = rng.range(z0, z1); return vec2(x, z); }
    std::vector<Disc> cave;            // cave footprint in the world
    explicit Planner(uint32_t s) : rng(s) {}

    // ---- a hand-drawn world map: the sites stand at their marks ----
    std::shared_ptr<const UserLand> U;
    bool relax = false;                // the site being placed is marked on the map: the map decides how near it is to others
    std::vector<std::string> notes;    // what could not be done as drawn
    std::vector<const UserLand::Mark*> marks(int kind) const { std::vector<const UserLand::Mark*> v; if (U) for (const UserLand::Mark& m : U->sites) if (m.kind == kind) v.push_back(&m); return v; }
    // A spot for a marked site: on the mark, then ever further round it until the ground there will carry it.
    vec2 cand(vec2 mark, int k) {
        const float a = rng.range(0.f, 6.2832f), t = std::sqrt(rng.f());
        if (k == 0 && p.attempt == 0) return mark;
        const float R = std::min(5.f + 0.6f * k, std::max(1.3f * U->cell, 50.f)) * (1.f + 0.03f * p.attempt);
        return mark + vec2(std::cos(a), std::sin(a)) * (R * t);
    }
    bool userWaterClear(vec2 q, float m) const {
        if (!U) return true;
        if (-U->at(U->lake, q.x, q.y) < m) return false;
        for (const auto& l : U->rivers) if (polyDist(l, q) < m) return false;
        return true;
    }
    void nameSite(int kind, const UserLand::Mark* m) { p.userName[kind].push_back(m ? m->name : std::string()); p.userArea[kind].push_back(m ? m->map : std::string()); }

    // Distance to the nearest river, capped at 48 m: once the water is laid out the segments are indexed, because
    // the land is large and everything placed later asks this thousands of times.
    LineIndex wide; bool haveWide = false;
    float riverDist(vec2 q) const {
        if (haveWide) return wide.dist(q);
        float d = std::min(std::min(polyDist(p.riverIn, q), polyDist(p.riverMid, q)), polyDist(p.riverOut, q));
        for (const auto& l : p.streams) d = std::min(d, polyDist(l, q));
        return d;
    }
    void indexWater() {
        std::vector<const std::vector<vec2>*> water = { &p.riverIn, &p.riverMid, &p.riverOut };
        for (const auto& t : p.streams) water.push_back(&t);
        wide.cell = 8.f;
        wide.build(water, p.sizeX, p.sizeZ, 48.f);
        haveWide = true;
    }
    float waterDist(vec2 q) const { return std::min(riverDist(q), std::max(p.lakeDist(q.x, q.y), 0.f)); }
    // On dry land, at least `margin` from the edge of the grid and, on the island, a beach's width more from the shore.
    bool inside(vec2 q, float margin) const {
        if (!(q.x > margin && q.y > margin && q.x < p.sizeX - margin && q.y < p.sizeZ - margin)) return false;
        return p.island <= 0 || p.coast(q.x, q.y) > margin + 34.f;
    }
    float sp(float a, float b) const { return relax ? a : mix(a, b, p.spread); }          // a distance on the 435 m land, and on the big one
    // meters from q along dir to the sea (or to the edge of the grid)
    float toSea(vec2 q, vec2 dir) const {
        for (float t = 0; t < 3000.f; t += 6.f) {
            vec2 r = q + dir * t;
            if (r.x < 4 || r.y < 4 || r.x > p.sizeX - 4 || r.y > p.sizeZ - 4 || p.coast(r.x, r.y) < -6.f) return t;
        }
        return 3000.f;
    }
    // the dungeon's footprint relative to the abbey centre
    static float rectDist(vec2 q, vec2 lo, vec2 hi) { vec2 d = max(max(lo - q, q - hi), vec2(0.f)); return length(d); }
    float dungeonDist(vec2 q) const { float d = 1e9f; for (vec2 a : p.abbeys) d = std::min(d, rectDist(q, a + vec2(-26, -16), a + vec2(48, 23))); return d; }
    float level1Dist(vec2 q) const { float d = 1e9f; for (vec2 a : p.abbeys) d = std::min(d, rectDist(q, a + vec2(-26, -7), a + vec2(17, 20))); return d; }
    // to the middle of the nearest cave hill and of the nearest abbey that are placed so far
    float hillDist(vec2 q) const { float d = 1e9f; for (const CaveSite& c : p.caves) d = std::min(d, length(q - c.hill)); return d; }
    float abbeyDist(vec2 q) const { float d = 1e9f; for (vec2 a : p.abbeys) d = std::min(d, length(q - a)); return d; }
    float abbeyOval(vec2 q) const { float d = 1e9f; for (vec2 a : p.abbeys) d = std::min(d, length((q - a) / vec2(1.25f, 1.f))); return d; }
    float mouthDist(vec2 q, vec2 local) const { float d = 1e9f; for (const CaveSite& c : p.caves) d = std::min(d, length(q - c.toWorld(local))); return d; }
    // How many of each kind the land is to hold. The full island needs them all; a smaller test land takes what fits.
    static constexpr int kCaves = 4, kAbbeys = 3, kCities = 2;
    bool fullLand() const { return p.landKm2 > 6.f; }

    // ---- the mountain: placed first, everything else keeps clear of it and of the halls beneath it ----
    bool placeMountain() {
        for (int k = 0; k < 50; ++k) {
            int d = (int)(rng.next() & 3u);
            vec2 out = Plan::dirVec(d);
            float sizeA = out.x != 0 ? p.sizeX : p.sizeZ, sizeL = out.x != 0 ? p.sizeZ : p.sizeX;
            float aMax = sizeA - kCityLen - 8.f, lMin = kCityHalf + 8.f, lMax = sizeL - kCityHalf - 8.f;
            if (aMax < 62.f || lMax < lMin) return false;                 // the land is too small for the city
            float a = rng.range(62.f, aMax); float l = rng.range(lMin, lMax);
            // a = distance of the gate from the edge it looks at
            vec2 g = out.x > 0 ? vec2(sizeA - a, l) : out.x < 0 ? vec2(a, l) : out.y > 0 ? vec2(l, sizeA - a) : vec2(l, a);
            p.gate = round(g); p.gateDir = d; p.city = true;
            p.mountainR = rng.range(42.f, 47.f); p.mountainH = rng.range(24.f, 28.f);
            p.mountain = p.gate + p.cityU() * 36.f;
            { CitySite c; c.gate = p.gate; c.mountain = p.mountain; c.gateDir = p.gateDir; c.mountainR = p.mountainR; c.mountainH = p.mountainH; p.cities.assign(1, c); }
            if (p.island > 0) {                                           // the mountain, its forecourt and the city under them lie on dry land
                bool dry = inside(p.gate - p.cityU() * 30.f, 30.f) && inside(p.mountain, p.mountainR + 20.f);
                for (float u : { 0.f, 95.f, kCityLen }) for (float v : { -kCityHalf, 0.f, kCityHalf }) { vec2 q = p.cityToWorld(vec2(u, v)); dry = dry && p.coast(q.x, q.y) > 12.f; }
                if (!dry) { p.city = false; p.cities.clear(); continue; }
            }
            if (p.island > 0 && !placeRanges()) { p.city = false; p.cities.clear(); p.ranges.clear(); continue; }
            return true;
        }
        p.cities.clear();
        return false;
    }
    // The second mine. Its gate is cut into the flank of a range like the first one's, some way along a crest that
    // runs square to the way the gate looks; where no range offers such a place it gets a mountain of its own.
    bool placeSecondCity() {
        if (!p.city) return true;
        const CitySite first = p.cities[0];
        auto fits = [&](const CitySite& c, bool inRange) {
            const vec2 u = c.U(), out = -u;
            if (length(c.gate - first.gate) < std::max(420.f, sp(420.f, 700.f))) return false;
            if (!inside(c.gate + out * 30.f, 30.f) || !inside(c.mountain, c.mountainR + 20.f)) return false;
            for (float uu : { 0.f, 95.f, kCityLen }) for (float v : { -kCityHalf, 0.f, kCityHalf }) {
                vec2 q = c.toWorld(vec2(uu, v));
                if (q.x < 8.f || q.y < 8.f || q.x > p.sizeX - 8.f || q.y > p.sizeZ - 8.f) return false;
                if (p.island > 0 && p.coast(q.x, q.y) < 12.f) return false;
            }
            // the two cities keep well apart, under the ground too
            for (float uu = -40.f; uu <= kCityLen + 0.1f; uu += 23.f) for (float v = -kCityHalf; v <= kCityHalf + 0.1f; v += 20.5f)
                if (rectDist(first.toCity(c.toWorld(vec2(uu, v))), vec2(-60.f, -kCityHalf), vec2(kCityLen, kCityHalf)) < 90.f) return false;
            // open ground before the gate
            for (float t : { 20.f, 35.f, 55.f }) { vec2 q = c.gate + out * t; if (p.rangeDist(q) < (inRange ? 0.f : 30.f) || length(q - first.mountain) < first.mountainR + 30.f) return false; }
            for (const Range& r : p.ranges) for (vec2 q : r.ridge) {
                vec2 uv = c.toCity(q);
                if (uv.x < 12.f && uv.x > -200.f && std::fabs(uv.y) < r.width + 40.f) return false;        // no ridge swings round the front of the gate
            }
            if (!inRange) for (float uu = 0; uu <= 80.f; uu += 20.f) if (p.rangeDist(c.toWorld(vec2(uu, 0))) < 50.f) return false;
            // the passes stay clear of the gate and of the halls near the surface
            for (const Pass& ps : p.passes) for (vec2 q : { ps.a, ps.c, ps.b }) {
                if (length(q - c.gate) < (q == ps.c ? 190.f : 90.f) || length(q - (c.gate + out * 10.f)) < 60.f) return false;
                if (rectDist(c.toCity(q), vec2(-14.f, -46.f), vec2(124.f, 46.f)) < kPassHalf + 30.f) return false;
            }
            return true;
        };
        for (int k = 0; k < 2400; ++k) {
            CitySite c;
            c.mountainR = rng.range(42.f, 47.f); c.mountainH = rng.range(24.f, 28.f);
            uint32_t pick = rng.next(); float along = rng.range(0.22f, 0.78f); bool flip = rng.next() & 1u;
            int d = (int)(rng.next() & 3u);
            vec2 any = rnd2(70.f, p.sizeX - 70.f, 70.f, p.sizeZ - 70.f);
            const bool inRange = k < 2000 && !p.ranges.empty();
            if (inRange) {
                const Range& R = p.ranges[pick % p.ranges.size()];
                if (R.spur) continue;
                float L = polyLength(R.ridge), s0 = along * L;
                vec2 at = polyAt(R.ridge, s0), dir = normalize(polyAt(R.ridge, s0 + 8.f) - polyAt(R.ridge, s0 - 8.f) + vec2(1e-4f));
                vec2 n = vec2(-dir.y, dir.x) * (flip ? -1.f : 1.f);
                d = std::fabs(n.x) > std::fabs(n.y) ? (n.x > 0 ? 0 : 1) : (n.y > 0 ? 2 : 3);
                vec2 out = Plan::dirVec(d);
                if (dot(out, n) < 0.9f) continue;                              // the crest must run square to the gate
                c.gateDir = d;
                c.gate = round(at + out * (39.f + std::max(0.f, R.width - c.mountainR)));
            } else {
                c.gateDir = d; c.gate = round(any);
            }
            c.mountain = c.gate + c.U() * 36.f;
            if (!fits(c, inRange)) continue;
            p.cities.push_back(c);
            return true;
        }
        return false;
    }
    // A ridge line that wanders on from `from`, as long as it stays on the land.
    bool ridge(Range& r, vec2 from, float heading, int steps, int least) {
        r.ridge = { from };
        vec2 q = from;
        for (int i = 0; i < steps; ++i) {
            heading += rng.range(-0.42f, 0.42f);
            vec2 n = q + vec2(std::cos(heading), std::sin(heading)) * 56.f;
            if (!inside(n, r.width + 26.f)) break;
            r.ridge.push_back(n); q = n;
        }
        if ((int)r.ridge.size() <= least) return false;
        r.ridge = chaikin(r.ridge);
        return true;
    }
    // The mountain ranges of the island. The great range begins at the mountain over the dwarven gate and runs
    // inland over the city, so the gate is the mouth of the range; lesser ranges rise elsewhere, close enough to
    // one another that valleys run between them, and side ridges branch off them all.
    bool placeRanges() {
        p.ranges.clear(); p.passes.clear();
        const float big = clamp(p.more() - 1.f, 0.f, 1.f);                 // 0 on the island of ten times, 1 on the one of twenty
        Range main; main.width = rng.range(sp(46.f, 62.f) + 22.f * big, sp(52.f, 78.f) + 26.f * big); main.height = rng.range(26.f, 29.f) + rng.range(18.f, 25.f) * big;
        vec2 u = p.cityU();
        // The crest runs across behind the gate, to both sides, so the gate is cut into the flank of the range.
        // It lies far enough in that its foot ends where the mountain's own does: the forecourt stays open.
        vec2 mid = p.mountain + u * (std::max(0.f, main.width - p.mountainR) + 3.f), v(-u.y, u.x);
        Range left = main, right = main;
        float lean = rng.range(-0.25f, 0.25f);
        int arm = (int)sp(2.f, 6.f) + (int)(3.f * big) + (int)(3.f * clamp(p.more() * 0.5f - 1.f, 0.f, 1.f));
        if (!ridge(left, mid, std::atan2(v.y, v.x) + lean, arm, (int)sp(1.f, 3.f))) return false;
        if (!ridge(right, mid, std::atan2(-v.y, -v.x) + lean, arm, (int)sp(1.f, 3.f))) return false;
        main.ridge.assign(left.ridge.rbegin(), left.ridge.rend());
        main.ridge.insert(main.ridge.end(), right.ridge.begin() + 1, right.ridge.end());
        // either arm may swing back around the front of the gate: the way to the forecourt must stay open
        for (vec2 q : main.ridge) { vec2 c = p.worldToCity(q); if (c.x < 20.f && std::fabs(c.y) < main.width + 40.f && length(q - mid) > 30.f) return false; }
        p.ranges.push_back(main);
        const float huge = clamp(p.more() * 0.5f - 1.f, 0.f, 1.f);         // 0 on the island of twenty times, 1 on the one of forty
        int more = p.spread > 0.5f ? (int)std::lround(rng.irange(1, 2) * (1.f + 2.2f * big) * (1.f + huge)) : (p.island > 0 ? 1 : 0);
        // On the larger land the lesser ranges stand closer together: a valley's width apart, not a day's walk.
        const float apart = mix(170.f, 64.f, big), fromGreat = mix(260.f, 150.f, big);
        for (int k = 0; k < 400 && more > 0; ++k) {
            Range r; r.width = rng.range(44.f, 64.f) + rng.range(8.f, 22.f) * big; r.height = rng.range(20.f, 27.f) + rng.range(8.f, 15.f) * big;
            vec2 from = rnd2(80.f, p.sizeX - 80.f, 80.f, p.sizeZ - 80.f);
            float heading = rng.range(0.f, 6.2832f);
            int steps = rng.irange(5, 9) + (int)(2.f * big);
            if (p.spread <= 0.5f) { r.width *= 0.8f; steps = rng.irange(3, 4); }
            if (!inside(from, r.width + 26.f) || p.rangeDist(from) < std::min(fromGreat, 60.f + 200.f * p.spread) || length(from - p.gate) < std::min(330.f, 120.f + 210.f * p.spread)) continue;
            if (!ridge(r, from, heading, steps, p.spread > 0.5f ? 4 : 2)) continue;
            bool ok = true;
            for (vec2 q : r.ridge) if (p.rangeDist(q) < r.width + std::min(apart, 40.f + 130.f * p.spread) || length(q - (p.gate - p.cityU() * 30.f)) < r.width + std::min(200.f, 60.f + 140.f * p.spread)) ok = false;
            if (!ok) continue;
            p.ranges.push_back(r);
            --more;
        }
        // side ridges: each branches off a range part of the way along it and runs out at a wide angle
        size_t trunks = p.ranges.size();
        for (size_t ri = 0; ri < trunks && p.spread > 0.5f; ++ri) {
            int want = ri == 0 ? rng.irange(2, 3) + (int)(2.f * big) : rng.irange(0, 2) + (int)big;
            for (int k = 0; k < 40 && want > 0; ++k) {
                const Range R = p.ranges[ri];
                float L = polyLength(R.ridge), s0 = rng.range(0.2f, 0.8f) * L;
                vec2 at = polyAt(R.ridge, s0), dir = normalize(polyAt(R.ridge, s0 + 6.f) - polyAt(R.ridge, s0 - 6.f));
                float turn = rng.range(0.9f, 1.55f) * (rng.next() & 1 ? 1.f : -1.f);
                Range sp2; sp2.spur = true; sp2.width = R.width * rng.range(0.62f, 0.8f); sp2.height = R.height * rng.range(0.66f, 0.84f);
                float heading = std::atan2(dir.y, dir.x) + turn;
                if (ri == 0 && length(at - mid) < R.width + 90.f) continue;                    // not over the gate and its forecourt
                if (!ridge(sp2, at, heading, rng.irange(2, 4), 2)) continue;
                bool ok = true;
                for (size_t i = 2; i < sp2.ridge.size() && ok; ++i) {
                    vec2 q = sp2.ridge[i];
                    if (length(q - (p.gate - p.cityU() * 30.f)) < sp2.width + 150.f) ok = false;
                    vec2 c = p.worldToCity(q); if (c.x < 30.f && c.x > -200.f && std::fabs(c.y) < sp2.width + 60.f) ok = false;
                    for (size_t rj = 0; rj < p.ranges.size() && ok; ++rj) {                        // clear of every other ridge, and of its own trunk further along
                        if (rj == ri) { if (i >= 4 && polyDist(p.ranges[rj].ridge, q) < R.width * 0.9f) ok = false; continue; }
                        if (polyDist(p.ranges[rj].ridge, q) - p.ranges[rj].width < sp2.width + 50.f) ok = false;
                    }
                }
                if (!ok) continue;
                p.ranges.push_back(sp2);
                --want;
            }
        }
        return placePasses(trunks);
    }
    // The passes: one over every range, more over the long ones. A pass crosses the crest square on and comes down
    // to open ground on both sides.
    bool placePasses(size_t trunks) {
        for (size_t ri = 0; ri < trunks; ++ri) {
            const Range& R = p.ranges[ri];
            float L = polyLength(R.ridge);
            int want = L < 300.f ? 1 : (L < 620.f ? rng.irange(1, 2) : (L < 1000.f ? rng.irange(2, 3) : 3)), got = 0;
            std::vector<float> used;
            for (int k = 0; k < 80 && got < want; ++k) {
                float s0 = rng.range(0.16f, 0.84f) * L;
                bool near = false;
                for (float u0 : used) if (std::fabs(u0 - s0) < std::max(140.f, L * 0.22f)) near = true;
                if (near) continue;
                Pass ps; ps.range = (int)ri;
                ps.c = polyAt(R.ridge, s0);
                vec2 dir = normalize(polyAt(R.ridge, s0 + 8.f) - polyAt(R.ridge, s0 - 8.f) + vec2(1e-4f)), n(-dir.y, dir.x);
                if (length(ps.c - p.gate) < R.width + 150.f || upperCityDist(ps.c) < kPassHalf + 30.f) continue;
                // out from the crest on both sides until open ground is reached
                bool ok = true;
                for (int side = 0; side < 2 && ok; ++side) {
                    vec2 d = side ? n : -n, q = ps.c; float t = 0;
                    for (; t < R.width * 2.4f; t += 6.f) { q = ps.c + d * t; if (p.rangeDist(q) > 14.f) break; }
                    if (t >= R.width * 2.4f || !inside(q, 12.f) || upperCityDist(q) < kPassHalf + 30.f || courtDist(q) < 60.f) ok = false;
                    (side ? ps.b : ps.a) = q;
                }
                if (!ok) continue;
                p.passes.push_back(ps);
                used.push_back(s0);
                ++got;
            }
            if (got == 0 && p.spread > 0.5f) return false;
        }
        return true;
    }
    float mountainDist(vec2 q) const { float d = p.city || U ? p.rangeDist(q) : 1e9f; for (const CitySite& c : p.cities) d = std::min(d, length(q - c.mountain) - c.mountainR); return d; }
    float courtDist(vec2 q) const { float d = 1e9f; for (const CitySite& c : p.cities) d = std::min(d, length(q - (c.gate - c.U() * 10.f))); return d; }   // the forecourts of the gates
    // the halls that reach up toward the surface (gate hall, great stair, the Hall of Kings)
    float upperCityDist(vec2 q) const {
        float d = 1e9f;
        for (const CitySite& c : p.cities) d = std::min(d, rectDist(c.toCity(q), vec2(-14.f, -46.f), vec2(124.f, 46.f)));
        return d;
    }

    // ---- water: a river from a lake in the hills into the moat, on to a lake below the castle and out to the sea;
    // then more lakes in the open country, each with a river of its own to the sea ----
    bool placeCastleAndWater() {
        // structures stand on whole meters, so their masonry, doors and stairs fall on the same voxels in every land
        p.castle = round(rnd2(46.f, p.sizeX - 36.f, 36.f, p.sizeZ - 36.f));
        const std::vector<const UserLand::Mark*> mk = marks(WS_CASTLE);
        relax = !mk.empty();
        struct Off { bool& r; ~Off() { r = false; } } off{ relax };
        if (relax) { p.castle = round(cand(mk[0]->p, p.attempt)); if (!userWaterClear(p.castle, 46.f)) return false; }
        if (U) { p.userName[WS_CASTLE].clear(); p.userArea[WS_CASTLE].clear(); nameSite(WS_CASTLE, relax ? mk[0] : nullptr); }
        const vec2 C = p.castle;
        if (p.island > 0 && !inside(C, 60.f)) return false;
        if (mountainDist(C) < sp(44.f, 190.f) || courtDist(C) < sp(46.f, 190.f)) return false;
        const vec2 nrm[3] = { {0, -1}, {1, 0}, {0, 1} };                     // north, east, south (the gate faces west)
        float edge[3];
        for (int i = 0; i < 3; ++i) edge[i] = p.island > 0 ? toSea(C, nrm[i]) : (i == 0 ? C.y : i == 1 ? p.sizeX - C.x : p.sizeZ - C.y);
        float w[3]; float sum = 0;
        // on the old land the river came in over the nearest edge; on the island it rises inland, on the side with the most land
        for (int i = 0; i < 3; ++i) { w[i] = p.island > 0 ? edge[i] * edge[i] : std::exp(-edge[i] / 35.f); sum += w[i]; }
        float r = rng.f() * sum; int sIn = 0;
        while (sIn < 2 && r > w[sIn]) r -= w[sIn++];
        sum = 0;
        for (int i = 0; i < 3; ++i) { w[i] = i == sIn ? 0.f : (p.island > 0 ? 1.f / (60.f + edge[i]) : edge[i] * edge[i]); sum += w[i]; }
        r = rng.f() * sum; int sOut = 0;
        while (sOut < 2 && (sOut == sIn || r > w[sOut])) { r -= w[sOut]; ++sOut; }
        if (sOut == sIn) return false;
        auto attach = [&](int s) { vec2 n = nrm[s], t(-n.y, n.x); return C + n * 16.5f + t * rng.range(-8.f, 8.f); };
        vec2 aIn = attach(sIn);
        vec2 aOut = attach(sOut);
        vec2 nI = nrm[sIn], tI(-nI.y, nI.x);
        vec2 src;
        if (p.island > 0) {
            // the head of the river: a lake some way inland
            if (edge[sIn] < 170.f) return false;
            float len = rng.range(150.f, std::min(380.f, edge[sIn] - 90.f)); float side = rng.range(-0.4f, 0.4f);
            Lake head; head.scale = rng.range(1.1f, 1.9f);
            head.c = aIn + nI * len + tI * (side * len);
            if (!inside(head.c, 12.5f * head.scale + 40.f) || mountainDist(head.c) < 80.f || courtDist(head.c) < 90.f || upperCityDist(head.c) < 40.f) return false;
            if (!userWaterClear(head.c, 12.5f * head.scale + 30.f)) return false;
            p.lakes.push_back(head);
            src = head.c + normalize(aIn - head.c) * (12.5f * head.scale * 0.8f);
        } else {
            // the source lies on the edge of the land that the inflow side faces
            src = aIn + nI * (edge[sIn] - 16.5f + 4.f) + tI * rng.range(-28.f, 28.f);
            if (nI.x == 0) src.x = clamp(src.x, 8.f, p.sizeX - 8.f); else src.y = clamp(src.y, 8.f, p.sizeZ - 8.f);
        }
        p.riverIn = meander(rng, src, aIn + nI * 7.f, 0.28f);
        p.riverIn.push_back(aIn);
        p.riverIn = chaikin(p.riverIn);
        // the lake
        vec2 nO = nrm[sOut], tO(-nO.y, nO.x);
        p.lakeScale = rng.range(0.75f, 1.15f);
        float R = 12.5f * p.lakeScale;
        { float along = rng.range(34.f, 64.f); float across = rng.range(-32.f, 32.f); p.lake = aOut + nO * along + tO * across; }
        if (!inside(p.lake, R * 1.2f + 12.f) || p.castleBox(p.lake.x, p.lake.y) < R * 1.3f + 20.f) return false;
        std::vector<vec2> mid = { aOut };
        vec2 shoreIn = p.lake + normalize(aOut + nO * 7.f - p.lake) * (R * 0.85f);
        std::vector<vec2> m2 = meander(rng, aOut + nO * 7.f, shoreIn, 0.28f);
        mid.insert(mid.end(), m2.begin(), m2.end());
        p.riverMid = chaikin(mid);
        // out of the lake to the nearest shore (or edge) that does not lead back past the castle
        const vec2 ed[4] = { {0, -1}, {1, 0}, {0, 1}, {-1, 0} };
        float ee[4] = { p.lake.y, p.sizeX - p.lake.x, p.sizeZ - p.lake.y, p.lake.x };
        if (p.island > 0) for (int i = 0; i < 4; ++i) ee[i] = toSea(p.lake, ed[i]);
        int best = -1;
        for (int i = 0; i < 4; ++i) {
            if (dot(ed[i], normalize(C - p.lake)) > 0.35f || dot(ed[i], normalize(shoreIn - p.lake)) > 0.6f) continue;
            if (best < 0 || ee[i] + rng.range(0.f, 12.f) < ee[best]) best = i;
        }
        if (best < 0) return false;
        vec2 nE = ed[best], tE(-nE.y, nE.x);
        vec2 exitP = p.lake + nE * (ee[best] + (p.island > 0 ? 26.f : 6.f)) + tE * rng.range(-20.f, 20.f);
        if (nE.x == 0) exitP.x = clamp(exitP.x, 8.f, p.sizeX - 8.f); else exitP.y = clamp(exitP.y, 8.f, p.sizeZ - 8.f);
        vec2 shoreOut = p.lake + normalize(exitP - p.lake) * (R * 0.85f);
        p.riverOut = chaikin(meander(rng, shoreOut, exitP, 0.28f));
        // the three reaches must keep clear of the castle and of each other
        for (size_t i = 0; i + 2 < p.riverIn.size(); ++i) if (p.castleBox(p.riverIn[i].x, p.riverIn[i].y) < 8.f) return false;
        for (size_t i = 3; i < p.riverMid.size(); ++i) if (p.castleBox(p.riverMid[i].x, p.riverMid[i].y) < 8.f) return false;
        for (vec2 q : p.riverOut) if (p.castleBox(q.x, q.y) < 24.f) return false;
        for (vec2 q : p.riverIn) if (polyDist(p.riverMid, q) < 20.f || polyDist(p.riverOut, q) < 20.f || oneLakeDist(q) < 14.f) return false;
        for (size_t i = 3; i < p.riverOut.size(); ++i) if (polyDist(p.riverMid, p.riverOut[i]) < 16.f) return false;
        for (const std::vector<vec2>* l : { &p.riverIn, &p.riverMid, &p.riverOut })
            for (float s = 0, L = polyLength(*l); s <= L; s += 3.f) { vec2 q = polyAt(*l, s); if (mountainDist(q) < 12.f || courtDist(q) < 22.f || upperCityDist(q) < 10.f) return false; }
        if (mountainDist(p.lake) < R + 16.f || courtDist(p.lake) < R + 24.f) return false;
        if (U) {                                                 // the castle's own water keeps clear of the water the map draws
            if (!userWaterClear(p.lake, R + 30.f)) return false;
            for (const std::vector<vec2>* l : { &p.riverIn, &p.riverMid, &p.riverOut })
                for (float s = 0, L = polyLength(*l); s <= L; s += 6.f) { vec2 q = polyAt(*l, s); if (p.coast(q.x, q.y) > 20.f && !userWaterClear(q, 22.f)) return false; }
        }
        // the west side stays dry for the bridge and the road
        vec2 gate = C + vec2(-27.f, 0);
        if (riverDist(gate) < 12.f || riverDist(C + vec2(-20.f, 0)) < 9.f) return false;
        if (p.island > 0) {
            // on the island the river into the moat must stay on land all the way
            for (float s = 0, L = polyLength(p.riverIn); s <= L; s += 6.f) { vec2 q = polyAt(p.riverIn, s); if (p.coast(q.x, q.y) < 40.f) return false; }
            if (!U) placeOpenWater();
        }
        indexWater();
        return true;
    }
    float oneLakeDist(vec2 q) const {                      // the castle's lake alone
        vec2 d = (q - p.lake) / vec2(1.f, 1.15f);
        return length(d) - 12.5f * p.lakeScale;
    }
    // Lakes out in the country, large and small, and a river from each down to the sea.
    void placeOpenWater() {
        int want = (int)std::lround(rng.irange(3, 5) * p.more());
        for (int k = 0; k < 400 * (int)std::ceil(p.more()) && want > 0; ++k) {
            Lake L;
            L.c = rnd2(60.f, p.sizeX - 60.f, 60.f, p.sizeZ - 60.f);
            L.scale = rng.range(1.5f, 3.9f);
            float a0 = rng.range(0.f, 6.2832f); float sideways = rng.range(-0.3f, 0.3f);
            float R = 12.5f * L.scale;
            if (!inside(L.c, R * 1.5f + 50.f)) continue;
            if (p.castleBox(L.c.x, L.c.y) < R + 110.f || mountainDist(L.c) < R + 70.f || courtDist(L.c) < R + 90.f || upperCityDist(L.c) < R + 40.f) continue;
            if (std::max(p.lakeDist(L.c.x, L.c.y), 0.f) < R + 120.f) continue;
            if (riverDist(L.c) < R + 70.f) continue;
            // its river runs to the nearest shore in one of eight directions, a little to one side
            float bestD = 1e9f; vec2 dir(1, 0);
            for (int i = 0; i < 8; ++i) {
                float a = a0 + i * 0.7854f;
                vec2 d(std::cos(a), std::sin(a));
                float t = toSea(L.c, d);
                if (t < bestD) { bestD = t; dir = d; }
            }
            vec2 side(-dir.y, dir.x);
            vec2 from = L.c + dir * (R * 0.8f), to = L.c + dir * (bestD + 26.f) + side * (sideways * bestD);
            to = clamp(to, vec2(8.f), vec2(p.sizeX - 8.f, p.sizeZ - 8.f));
            std::vector<vec2> s = chaikin(meander(rng, from, to, 0.24f));
            bool ok = true;
            for (float t = 0, len = polyLength(s); t <= len && ok; t += 5.f) {
                vec2 q = polyAt(s, t);
                if (p.castleBox(q.x, q.y) < 70.f || mountainDist(q) < 30.f || courtDist(q) < 50.f || upperCityDist(q) < 16.f) ok = false;
                else if (riverDist(q) < 46.f) ok = false;
                else if (t > R * 0.6f && std::max(p.lakeDist(q.x, q.y), 0.f) < 30.f) ok = false;
            }
            if (!ok) continue;
            p.lakes.push_back(L);
            p.streams.push_back(s);
            --want;
        }
    }

    // The cave systems, each under a hill of its own. The first is the one the hero's road leads to; the others lie
    // far from it and from each other.
    bool placeHill() {
        cave.clear(); p.caves.clear();
        const std::vector<const UserLand::Mark*> mk = marks(WS_CAVES);
        struct Off { bool& r; ~Off() { r = false; } } off{ relax };
        if (U) { p.userName[WS_CAVES].clear(); p.userArea[WS_CAVES].clear(); }
        for (int n = 0; n < (U ? std::max(1, (int)mk.size()) : kCaves); ++n) {
            bool placed = false;
            relax = n < (int)mk.size();
            for (int k = 0; k < (n == 0 ? 500 : 900) && !placed; ++k) {
                CaveSite cs;
                cs.hill = rnd2(24.f, p.sizeX - 24.f, 24.f, p.sizeZ - 24.f);
                if (relax) cs.hill = cand(mk[(size_t)n]->p, k);
                cs.yaw = rng.range(0.f, 6.2832f);
                cs.mirror = rng.next() & 1;
                { vec2 w0 = rnd2(0.f, 200.f, 0.f, 200.f), w1 = rnd2(0.f, 200.f, 0.f, 200.f); cs.warp = vec4(w0, w1); }
                if (p.castleBox(cs.hill.x, cs.hill.y) < sp(46.f, 210.f) || waterDist(cs.hill) < 36.f) continue;
                if (!inside(cs.hill, 60.f)) continue;
                if (mountainDist(cs.hill) < sp(40.f, 170.f) || courtDist(cs.hill) < sp(50.f, 190.f) || upperCityDist(cs.hill) < 40.f) continue;
                if (hillDist(cs.hill) < sp(130.f, 420.f)) continue;
                bool ok = true;
                std::vector<Disc> mine;
                for (const Disc& d : kCaveLocal) {
                    Disc w{ cs.toWorld(d.c), d.r };
                    mine.push_back(w);
                    if (!inside(w.c, w.r + 6.f) || waterDist(w.c) < w.r + 8.f || p.castleBox(w.c.x, w.c.y) < w.r + 19.f) { ok = false; break; }
                }
                // room in front of the mouth for the path to arrive
                vec2 front = cs.toWorld(vec2(0, -30));
                if (ok && (!inside(front, 8.f) || waterDist(front) < 10.f || p.castleBox(front.x, front.y) < 22.f)) ok = false;
                if (!ok) continue;
                cave.insert(cave.end(), mine.begin(), mine.end());
                p.caves.push_back(cs);
                if (U) nameSite(WS_CAVES, relax ? mk[(size_t)n] : nullptr);
                placed = true;
            }
            if (!placed && (n == 0 || fullLand() || U)) return false;
            if (!placed) break;
        }
        p.useCave(0);
        return true;
    }
    float caveDist(vec2 q) const {
        float best = 1e9f;
        for (const Disc& d : cave) best = std::min(best, length(q - d.c) - d.r);
        return best;
    }

    // The abbey ruins, each with a dungeon under it.
    bool placeAbbey() {
        p.abbeys.clear();
        const std::vector<const UserLand::Mark*> mk = marks(WS_DUNGEON);
        struct Off { bool& r; ~Off() { r = false; } } off{ relax };
        if (U) { p.userName[WS_DUNGEON].clear(); p.userArea[WS_DUNGEON].clear(); }
        for (int n = 0; n < (U ? std::max(1, (int)mk.size()) : kAbbeys); ++n) {
            bool placed = false;
            relax = n < (int)mk.size();
            for (int k = 0; k < (n == 0 ? 600 : 1200) && !placed; ++k) {
                vec2 A = round(rnd2(29.f, p.sizeX - 51.f, 19.f, p.sizeZ - 26.f));
                if (relax) A = round(cand(mk[(size_t)n]->p, k));
                if (hillDist(A) < sp(42.f, 210.f)) continue;
                if (abbeyDist(A) < sp(150.f, 420.f)) continue;
                if (p.island > 0 && (!inside(A + vec2(-30, 0), 20.f) || !inside(A + vec2(50, 0), 20.f) || !inside(A, 50.f))) continue;
                if (p.spread > 0 && !relax && (p.castleBox(A.x, A.y) < 200.f * p.spread || courtDist(A) < 190.f * p.spread)) continue;
                if (relax && (p.castleBox(A.x, A.y) < 60.f || courtDist(A) < 70.f)) continue;
                bool ok = true;
                // the yard and the first level need dry ground above them; the deeper levels may run under anything but the caves
                for (float z = -16.f; z <= 23.f && ok; z += 3.f) for (float x = -26.f; x <= 48.f && ok; x += 3.f) {
                    vec2 q = A + vec2(x, z);
                    bool lvl1 = x <= 17.f && z >= -7.f && z <= 20.f;
                    if (caveDist(q) < 5.f || mountainDist(q) < 6.f || upperCityDist(q) < 8.f || courtDist(q) < 22.f) ok = false;
                    else if (p.cityAt(q, 6.f) >= 0) ok = false;                      // nor through the halls of a mine
                    else if (p.castleBox(q.x, q.y) < (lvl1 ? 19.f : 7.f)) ok = false;
                    else if (lvl1 && waterDist(q) < 11.f) ok = false;
                    else if (lvl1 && p.hillAmount(q.x, q.y) > 0.f) ok = false;
                }
                for (float a = 0; a < 6.28f && ok; a += 0.4f) {                   // the terrace
                    vec2 q = A + vec2(std::cos(a) * 17.f, std::sin(a) * 14.f);
                    if (waterDist(q) < 9.f || p.hillAmount(q.x, q.y) > 0.f || p.castleBox(q.x, q.y) < 19.f || mountainDist(q) < 6.f) ok = false;
                }
                vec2 door = A + vec2(-17.f, 0);
                if (ok && (!inside(door, 6.f) || waterDist(door) < 8.f)) ok = false;
                if (!ok) continue;
                p.abbeys.push_back(A);
                if (U) nameSite(WS_DUNGEON, relax ? mk[(size_t)n] : nullptr);
                placed = true;
            }
            if (!placed && (n == 0 || fullLand() || U)) return false;
            if (!placed) break;
        }
        p.useAbbey(0);
        return true;
    }

    // ---- the walled town where the hero starts, and the camp outside its gate where the road to the caves begins ----
    float townDist(vec2 q) const { return p.townBox(q.x, q.y); }
    bool placeTown() {
        vec2 mouth = p.caveToWorld(vec2(0, -28));
        const float H = kTownHalf;
        const std::vector<const UserLand::Mark*> mk = marks(WS_TOWN);
        relax = !mk.empty();
        struct Off { bool& r; ~Off() { r = false; } } off{ relax };
        if (U) { p.userName[WS_TOWN].clear(); p.userArea[WS_TOWN].clear(); nameSite(WS_TOWN, relax ? mk[0] : nullptr); }
        for (int k = 0; k < 3000; ++k) {
            vec2 T = round(rnd2(H + 18.f, p.sizeX - H - 18.f, H + 18.f, p.sizeZ - H - 18.f));
            if (relax) T = round(cand(mk[0]->p, k));
            vec2 dm0 = mouth - T;
            int dir = std::fabs(dm0.x) > std::fabs(dm0.y) ? (dm0.x > 0 ? 0 : 1) : (dm0.y > 0 ? 2 : 3);     // the gate looks toward the caves
            vec2 S = T + Plan::dirVec(dir) * (H + 10.f);
            float dm = length(S - mouth);
            if (dm < sp(34.f, 150.f) || (dm > sp(92.f, 300.f) && !relax)) continue;
            if (!inside(T, H + 30.f)) continue;
            if (hillDist(S) < 34.f || length(S - p.castle) < sp(58.f, 320.f) || abbeyDist(S) < sp(34.f, 270.f) || level1Dist(S) < 10.f) continue;
            if (waterDist(S) < 14.f || waterDist(S + vec2(2.8f, -2.4f)) < 10.f) continue;
            if (mountainDist(S) < sp(16.f, 260.f) || courtDist(S) < sp(30.f, 300.f)) continue;
            bool ok = true;
            for (float z = -H - 8.f; z <= H + 8.f && ok; z += 4.f) for (float x = -H - 8.f; x <= H + 8.f && ok; x += 4.f) {
                vec2 q = T + vec2(x, z);
                if (waterDist(q) < 9.f || p.castleBox(q.x, q.y) < 30.f || p.hillAmount(q.x, q.y) > 0.f || caveDist(q) < 8.f) ok = false;
                else if (level1Dist(q) < 12.f || abbeyDist(q) < 22.f || mountainDist(q) < 10.f || courtDist(q) < 26.f || upperCityDist(q) < 6.f) ok = false;
            }
            if (!ok) continue;
            // no river between the camp and the cave: the first walk should not start with a ford
            bool cross = false;
            for (int i = 1; i < 24 && !cross; ++i) if (waterDist(mix(S, mouth, i / 24.f)) < 4.f) cross = true;
            if (cross && !relax) continue;
            p.town = T; p.townDir = dir; p.hasTown = true;
            p.spawn = S;
            return true;
        }
        return false;
    }

    // ---- the settlements: so many to a map (three, or VX_SETTLEMENTS), each rolled by the rules (Overland.h) ----
    // A hand-drawn world map may mark where they stand, name them and say what kind each is; what it leaves open
    // the dice decide. A settlement needs dry, open ground the size of its street grid, away from the other sites.
    bool placeSettlements() {
        int want = 3;
        if (const char* e = getenv("VX_SETTLEMENTS")) want = clamp(atoi(e), 0, 6);
        const std::vector<const UserLand::Mark*> mk = marks(WS_SETTLEMENT);
        want = std::max(want, (int)mk.size());
        p.settlements.clear();
        // the town the hero starts in takes its name from the same table
        std::vector<std::string> used;
        {
            SettlePlan t = rollSettlement(p.seed, 699u, SE_TOWN);
            p.townName = t.name;
            if (!p.userName[WS_TOWN].empty() && !p.userName[WS_TOWN][0].empty()) { p.townName = p.userName[WS_TOWN][0]; for (char& ch : p.townName) ch = (char)std::toupper((unsigned char)ch); }
            used.push_back(p.townName);
        }
        struct Off { bool& r; ~Off() { r = false; } } off{ relax };
        for (int i = 0; i < want; ++i) {
            const UserLand::Mark* m = i < (int)mk.size() ? mk[(size_t)i] : nullptr;
            relax = m != nullptr;
            Settlement st;
            st.id = 700u + (uint32_t)i;
            const int kind = m ? m->towerKind : -1;
            st.plan = rollSettlement(p.seed, st.id, kind);
            for (int a = 1; a < 40 && std::find(used.begin(), used.end(), st.plan.name) != used.end(); ++a) st.plan.name = rollSettlement(p.seed, st.id, kind, a).name;
            if (m && !m->name.empty()) { st.plan.name = m->name; for (char& ch : st.plan.name) ch = (char)std::toupper((unsigned char)ch); }
            const vec2 h = st.plan.half();
            const float R = std::max(h.x, h.y);
            bool placed = false;
            for (int k = 0; k < 5000 && !placed; ++k) {
                vec2 T = round(rnd2(R + 20.f, p.sizeX - R - 20.f, R + 20.f, p.sizeZ - R - 20.f));
                if (relax) T = round(cand(m->p, k));
                // the gate looks toward the town the hero starts in: the roads come from there
                const vec2 d = (p.hasTown ? p.town : vec2(p.sizeX, p.sizeZ) * 0.5f) - T;
                st.dir = std::fabs(d.x) > std::fabs(d.y) ? (d.x > 0 ? 0 : 1) : (d.y > 0 ? 2 : 3);
                st.c = T;
                const vec2 wh = st.worldHalf();
                if (!inside(T, R + 26.f)) continue;
                if (townDist(T) < (relax ? R + 30.f : sp(R + 40.f, R + 260.f))) continue;           // apart from the town and from each other
                if (length(T - p.castle) < sp(R + 50.f, R + 160.f) || hillDist(T) < R + 40.f || abbeyDist(T) < sp(R + 30.f, R + 90.f)) continue;
                bool ok = true;
                for (float z = -wh.y - 8.f; z <= wh.y + 8.f && ok; z += 4.f) for (float x = -wh.x - 8.f; x <= wh.x + 8.f && ok; x += 4.f) {
                    vec2 q = T + vec2(x, z);
                    if (waterDist(q) < 9.f || p.castleBox(q.x, q.y) < 30.f || p.hillAmount(q.x, q.y) > 0.f || caveDist(q) < 8.f) ok = false;
                    else if (level1Dist(q) < 12.f || abbeyDist(q) < 22.f || mountainDist(q) < 12.f || courtDist(q) < 26.f || upperCityDist(q) < 6.f) ok = false;
                    else if (length(q - p.spawn) < 14.f) ok = false;
                }
                if (!ok) continue;
                const vec2 g = st.gate() + st.U() * 7.f;                                              // open ground before the gate
                if (waterDist(g) < 8.f || mountainDist(g) < 8.f || !inside(g, 12.f)) continue;
                placed = true;
            }
            if (!placed) {
                char b[160]; snprintf(b, sizeof(b), "no room for settlement %d (%s, a %s of %d by %d blocks)", i + 1, st.plan.name.c_str(), settleTypeName(st.plan.type), st.plan.cols, st.plan.rows);
                notes.push_back(b);
                if (getenv("VX_PLAN_DEBUG")) printf("[plan] try %d: %s\n", p.attempt, b);
                continue;
            }
            used.push_back(st.plan.name);
            p.settlements.push_back(st);
            if (m && length(st.c - m->p) > std::max(1.5f * U->cell, 45.f)) { char b[200]; snprintf(b, sizeof(b), "settlement %d stands %.0f m from its mark: the ground at the mark could not carry it", m->number, length(st.c - m->p)); notes.push_back(b); }
        }
        return true;
    }

    bool placeLandmarks() {
        bool ok = false;
        for (int k = 0; k < 400 && !ok; ++k) {
            vec2 c = round(rnd2(14.f, p.sizeX - 14.f, 14.f, p.sizeZ - 14.f));
            if (!inside(c, 14.f)) continue;
            if (waterDist(c) < 15.f || p.castleBox(c.x, c.y) < 24.f || hillDist(c) < 34.f || abbeyDist(c) < 26.f || length(c - p.spawn) < 28.f) continue;
            if (p.hillAmount(c.x - 8.5f, c.y - 3.f) > 0 || level1Dist(c) < 12.f) continue;
            if (mountainDist(c) < 16.f || courtDist(c) < 26.f || townDist(c) < 20.f) continue;
            p.circle = c; ok = true;
        }
        if (!ok) return false;
        int want = rng.irange(6, 11);
        if (p.spread > 0) want = (int)(want * (1.f + 2.2f * p.spread) * p.more());
        p.tors.clear();
        for (int k = 0; k < 900 + 3000 * (p.spread > 0) * (int)std::ceil(p.more()) && (int)p.tors.size() < want; ++k) {
            Tor t;
            t.c = rnd2(8.f, p.sizeX - 8.f, 8.f, p.sizeZ - 8.f); t.outer = rng.range(8.5f, 12.5f); t.height = rng.range(4.f, 7.f);
            if (!inside(t.c, t.outer + 6.f)) continue;
            if (waterDist(t.c) < t.outer + 7.f || p.castleBox(t.c.x, t.c.y) < t.outer + 18.f || hillDist(t.c) < t.outer + 30.f) continue;
            if (abbeyDist(t.c) < t.outer + 16.f || level1Dist(t.c) < t.outer + 3.f || length(t.c - p.circle) < t.outer + 10.f || length(t.c - p.spawn) < t.outer + 12.f) continue;
            if (mouthDist(t.c, vec2(0, -26)) < t.outer + 10.f) continue;
            if (mountainDist(t.c) < t.outer + 8.f || courtDist(t.c) < t.outer + 22.f || townDist(t.c) < t.outer + 14.f) continue;
            bool clash = false;
            for (const Tor& o : p.tors) if (length(o.c - t.c) < (o.outer + t.outer) * 0.9f) clash = true;
            if (!clash) p.tors.push_back(t);
        }
        if (p.tors.empty()) return false;
        // the paddock and the graveyard lie outside the castle, each a fenced plot
        vec2* plots[2] = { &p.paddock, &p.graveyard };
        for (int j = 0; j < 2; ++j) {
            ok = false;
            for (int k = 0; k < 400 && !ok; ++k) {
                float a = rng.range(0.f, 6.2832f); float d = rng.range(31.f, 40.f);
                vec2 c = round(p.castle + vec2(std::cos(a), std::sin(a)) * d);
                if (!inside(c, 11.f) || p.castleBox(c.x, c.y) < 12.5f + 9.f) continue;
                if (std::fabs(c.y - p.castle.y) < 13.f && c.x < p.castle.x) continue;      // not on the road to the gate
                bool bad = false;
                for (int i = 0; i < 9 && !bad; ++i) {
                    vec2 q = c + vec2((i % 3 - 1) * 9.f, (i / 3 - 1) * 9.f);
                    if (waterDist(q) < 5.5f || p.hillAmount(q.x, q.y) > 0 || p.torAmount(q.x, q.y) > 0 || length(q - p.circle) < 9.f || abbeyDist(q) < 20.f) bad = true;
                }
                if (j == 1 && length(c - p.paddock) < 22.f) bad = true;
                if (length(c - p.spawn) < 16.f || mountainDist(c) < 14.f || courtDist(c) < 24.f || townDist(c) < 18.f) bad = true;
                if (!bad) { *plots[j] = c; ok = true; }
            }
            if (!ok) return false;
        }
        return true;
    }

    // ---- towers: spread over the land, the first one within sight of the camp ----
    // The towers a hand-drawn world marks. One that cannot stand near its mark is left out.
    bool placeTowersUser(const std::vector<const UserLand::Mark*>& mk) {
        p.towers.clear(); p.userName[WS_TOWER].clear(); p.userArea[WS_TOWER].clear();
        for (size_t n = 0; n < mk.size(); ++n) {
            bool placed = false;
            for (int k = 0; k < 240 && !placed; ++k) {
                TowerSite t;
                t.c = round(cand(mk[n]->p, k));
                int dir = (int)(rng.next() & 3u);
                if (!inside(t.c, 16.f)) continue;
                if (waterDist(t.c) < 17.f || p.castleBox(t.c.x, t.c.y) < 32.f || hillDist(t.c) < 42.f || caveDist(t.c) < 12.f) continue;
                if (abbeyDist(t.c) < 34.f || level1Dist(t.c) < 14.f || length(t.c - p.circle) < 20.f) continue;
                if (mountainDist(t.c) < 14.f || courtDist(t.c) < 30.f || townDist(t.c) < 30.f || length(t.c - p.spawn) < 30.f) continue;
                if (rectDist(t.c, p.paddock - vec2(7, 7.5f), p.paddock + vec2(7, 7.5f)) < 12.f || rectDist(t.c, p.graveyard - vec2(6, 7), p.graveyard + vec2(6, 7)) < 12.f) continue;
                bool clash = false;
                for (const Tor& o : p.tors) if (length(o.c - t.c) < o.outer + 12.f) clash = true;
                for (const TowerSite& o : p.towers) if (length(o.c - t.c) < 34.f) clash = true;
                if (clash) continue;
                t.kind = mk[n]->towerKind >= 0 ? mk[n]->towerKind : (int)(n % 3);
                t.floors = t.kind == 0 ? 4 : t.kind == 1 ? 3 : 5;
                if (mk[n]->floors > 0) t.floors = mk[n]->floors;
                t.dir = dir;
                p.towers.push_back(t);
                nameSite(WS_TOWER, mk[n]);
                placed = true;
            }
            if (!placed) notes.push_back("tower " + std::to_string(mk[n]->number) + " cannot stand where it is marked (water, mountains or another site in the way): it is left out");
        }
        return true;
    }
    bool placeTowers() {
        if (U) { const std::vector<const UserLand::Mark*> mk = marks(WS_TOWER); if (!mk.empty()) return placeTowersUser(mk); }
        // A tower stands where a hex's dice put one: on a 1 of the hex's d6 it holds a point of interest, and a 1 or a
        // 2 on the d20 makes that a small tower or a fortified keep (Overland.h). A land too small for the dice to
        // give it six gets the rest set down anywhere, as all towers once were.
        const float nearCamp = sp(42.f, 90.f), apartFill = sp(55.f, 150.f);
        p.towers.clear();
        auto fits = [&](const TowerSite& t, float apart) {
            if (length(t.c - p.spawn) < nearCamp) return false;
            if (!inside(t.c, 16.f)) return false;
            if (waterDist(t.c) < 17.f || p.castleBox(t.c.x, t.c.y) < 32.f || hillDist(t.c) < 42.f || caveDist(t.c) < 12.f) return false;
            if (abbeyDist(t.c) < 34.f || level1Dist(t.c) < 14.f || length(t.c - p.circle) < 20.f) return false;
            if (mountainDist(t.c) < 14.f || courtDist(t.c) < 30.f || townDist(t.c) < 30.f) return false;
            if (rectDist(t.c, p.paddock - vec2(7, 7.5f), p.paddock + vec2(7, 7.5f)) < 12.f || rectDist(t.c, p.graveyard - vec2(6, 7), p.graveyard + vec2(6, 7)) < 12.f) return false;
            for (const Tor& o : p.tors) if (length(o.c - t.c) < o.outer + 12.f) return false;
            for (const TowerSite& o : p.towers) if (length(o.c - t.c) < apart) return false;
            return true;
        };
        auto finishTower = [&](TowerSite& t) {
            t.floors = t.kind == 0 ? 4 : t.kind == 1 ? 3 : 5;
            if (p.towers.size() >= 3 && t.kind != 2) t.floors += 1;
            t.dir = (int)(rng.next() & 3u);
            p.towers.push_back(t);
        };
        const float A = kHexAcross;
        const int hexCols = (int)std::ceil(p.sizeX / A) + 1, hexRows = (int)std::ceil(p.sizeZ / (A * 0.8660254f)) + 1;
        int small = 0;
        for (int r = 0; r < hexRows; ++r) for (int c = 0; c < hexCols; ++c) {
            const HexRoll h = rollHex(p.seed, c, r);
            if (!h.poi() || (h.location != PL_TOWER && h.location != PL_KEEP)) continue;
            const vec2 ctr = hexCentreOf(c, r, A);
            for (int k = 0; k < 80; ++k) {
                const float an = rng.range(0.f, 6.2832f), rad = A * 0.44f * std::sqrt(rng.f());
                TowerSite t;
                t.c = round(ctr + vec2(std::cos(an), std::sin(an)) * rad);
                int hc, hr; hexAtPoint(t.c, A, hc, hr);
                if (hc != c || hr != r || !fits(t, 46.f)) continue;
                t.kind = h.location == PL_KEEP ? 1 : ((small++ & 1) ? 2 : 0);          // small towers: a watchtower, then a wizard's spire, by turns
                finishTower(t);
                break;
            }
        }
        int kinds[3] = { 0, 1, 2 };
        for (int i = 2; i > 0; --i) std::swap(kinds[i], kinds[rng.next() % (uint32_t)(i + 1)]);
        for (int k = 0; k < 6000 + 20000 * (p.spread > 0) && (int)p.towers.size() < 6; ++k) {
            TowerSite t;
            t.c = round(rnd2(16.f, p.sizeX - 16.f, 16.f, p.sizeZ - 16.f));
            if (!fits(t, apartFill)) continue;
            t.kind = kinds[p.towers.size() % 3];
            finishTower(t);
        }
        if (p.towers.size() < 6 && !U) return false;
        // An empty country: only one in kTowerOneIn of these towers is left standing, and never fewer than
        // kLeastTowers. Which ones is told by the hex each stands in. (They are all set down first and thinned
        // afterwards, so the dice that follow fall as they always did and a seed keeps the land it had.)
        const char* oneIn = getenv("VX_TOWER_ONE_IN");                    // testing: 1 leaves every tower standing
        const int towerOneIn = oneIn ? std::max(1, atoi(oneIn)) : kTowerOneIn;
        if (towerOneIn > 1) {
            std::vector<char> keep(p.towers.size(), 0);
            int kept = 0;
            for (size_t i = 0; i < p.towers.size(); ++i) {
                int hc, hr; hexAtPoint(p.towers[i].c, A, hc, hr);
                if (noise::hash3i(hc, hr, (int)p.seed, 0x70E7u) % (uint32_t)towerOneIn == 0u) { keep[i] = 1; ++kept; }
            }
            for (size_t i = 0; i < p.towers.size() && kept < kLeastTowers; ++i) if (!keep[i]) { keep[i] = 1; ++kept; }
            std::vector<TowerSite> left;
            for (size_t i = 0; i < p.towers.size(); ++i) if (keep[i]) left.push_back(p.towers[i]);
            p.towers.swap(left);
        }
        return true;
    }

    // ---- roads: cheapest routes over a coarse grid ----
    static constexpr float kCell = 1.6f;
    int gx = 0, gz = 0;
    std::vector<float> cost;
    std::vector<uint8_t> onPath;
    float baseHeight(float x, float z) const { if (!p.landH.empty()) return p.landAt(x, z); return p.relief * fbm2(x * 0.03f, z * 0.03f, 4) + 0.45f * fbm2(x * 0.12f, z * 0.12f, 3) + p.rolling(x, z); }
    void buildCost() {
        gx = (int)std::ceil(p.sizeX / kCell); gz = (int)std::ceil(p.sizeZ / kCell);
        cost.assign((size_t)gx * gz, 1.f);
        onPath.assign((size_t)gx * gz, 0);
        for (int z = 0; z < gz; ++z) for (int x = 0; x < gx; ++x) {
            vec2 q((x + 0.5f) * kCell, (z + 0.5f) * kCell);
            float c = 1.f + 2.4f * clamp(0.5f + 0.9f * fbm2(q.x * 0.055f + 40.f, q.y * 0.055f, 2), 0.f, 1.f);   // makes the roads wander
            float slope = length(vec2(baseHeight(q.x + 0.8f, q.y) - baseHeight(q.x - 0.8f, q.y), baseHeight(q.x, q.y + 0.8f) - baseHeight(q.x, q.y - 0.8f))) / 1.6f;
            c += 5.f * slope;
            bool blocked = !inside(q, 3.5f) || p.castleBox(q.x, q.y) < 8.5f || p.lakeDist(q.x, q.y) < 3.f || p.hillAmount(q.x, q.y) > 0.04f
                        || p.torAmount(q.x, q.y) > 0.02f || length(q - p.circle) < 6.f || abbeyOval(q) < 11.5f
                        || rectDist(q, p.paddock - vec2(7, 7.5f), p.paddock + vec2(7, 7.5f)) < 2.2f || rectDist(q, p.graveyard - vec2(6, 7), p.graveyard + vec2(6, 7)) < 2.2f
                        || length(q - (p.spawn + vec2(2.8f, -2.4f))) < 2.6f || p.towerDist(q) < 9.5f || townDist(q) < 2.5f;
            // the ranges are closed to roads, but for the passes over them
            if (!blocked && mountainDist(q) < 1.5f) { bool onMount = false; for (const CitySite& ct : p.cities) if (length(q - ct.mountain) <= ct.mountainR + 2.f) onMount = true;
                if (p.passAmount(q) > kPassOpen + 0.06f && !onMount) c += 1.5f; else blocked = true; }
            if (!blocked && !p.swamps.empty() && p.swampIn(q.x, q.y) > 0.f) c += 4.f;                 // a road through a swamp needs a causeway: only where it saves a long way round
            float rd = riverDist(q);
            if (rd < 4.f) c += 30.f; else if (rd < 8.f) c += 2.5f;      // a ford is a last resort, and roads do not hug the bank
            float cb = p.castleBox(q.x, q.y);
            if (cb < 15.f) c += 3.f;
            cost[(size_t)z * gx + x] = blocked ? -1.f : c;
        }
    }
    ivec2 cellOf(vec2 q) const { return ivec2(clamp((int)(q.x / kCell), 0, gx - 1), clamp((int)(q.y / kCell), 0, gz - 1)); }
    vec2 centre(ivec2 c) const { return vec2((c.x + 0.5f) * kCell, (c.y + 0.5f) * kCell); }
    void open(vec2 q, float r) {                           // makes sure a start or goal can be reached
        for (int z = 0; z < gz; ++z) for (int x = 0; x < gx; ++x)
            if (length(centre(ivec2(x, z)) - q) < r && cost[(size_t)z * gx + x] < 0) cost[(size_t)z * gx + x] = 2.f;
    }
    // Cheapest route from `from` to `to`, or with toPath set, to the nearest cell an earlier road runs through.
    bool route(vec2 from, vec2 to, bool toPath, std::vector<vec2>& out) {
        size_t n = (size_t)gx * gz;
        std::vector<float> dist(n, 1e30f);
        std::vector<int> prev(n, -1);
        typedef std::pair<float, int> QE;
        std::priority_queue<QE, std::vector<QE>, std::greater<QE>> pq;
        ivec2 s = cellOf(from), g = cellOf(to);
        int si = s.y * gx + s.x, gi = g.y * gx + g.x, found = -1;
        dist[si] = 0; pq.push({ 0.f, si });
        while (!pq.empty()) {
            QE e = pq.top(); pq.pop();
            int i = e.second;
            if (e.first > dist[i]) continue;
            if (toPath ? onPath[i] != 0 : i == gi) { found = i; break; }
            int cx = i % gx, cz = i / gx;
            for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dz) continue;
                int x = cx + dx, z = cz + dz;
                if (x < 0 || z < 0 || x >= gx || z >= gz) continue;
                int j = z * gx + x;
                if (cost[j] < 0) continue;
                if (dx && dz && (cost[cz * gx + x] < 0 || cost[z * gx + cx] < 0)) continue;     // no cutting corners of obstacles
                float step = (dx && dz ? 1.4142f : 1.f) * 0.5f * (cost[i] + cost[j]);
                if (dist[i] + step < dist[j]) { dist[j] = dist[i] + step; prev[j] = i; pq.push({ dist[j], j }); }
            }
        }
        if (found < 0) return false;
        std::vector<vec2> cells;
        for (int i = found; i >= 0; i = prev[i]) cells.push_back(centre(ivec2(i % gx, i / gx)));
        std::reverse(cells.begin(), cells.end());
        cells.front() = from;
        if (!toPath) cells.back() = to;
        out = cells;
        return true;
    }
    void mark(const std::vector<vec2>& l, float from = 0.f, float to = 1.f) {
        float L = polyLength(l);
        for (float s = L * from; s <= L * to; s += 0.6f) { ivec2 c = cellOf(polyAt(l, s)); size_t i = (size_t)c.y * gx + c.x; onPath[i] = 1; if (cost[i] > 0) cost[i] = std::min(cost[i], 0.6f); }
    }
    std::vector<vec2> tidy(const std::vector<vec2>& l) { return chaikin(chaikin(simplified(l, 1.3f))); }
    const std::vector<vec2>* nearestPath(vec2 q) const {
        const std::vector<vec2>* best = &p.pathCave; float bd = 1e9f;
        for (const std::vector<vec2>* l : { &p.pathCave, &p.roadCastle, &p.trackAbbey }) {
            if (l->size() < 2) continue;
            float d = polyDist(*l, q);
            if (d < bd) { bd = d; best = l; }
        }
        return best;
    }

    bool placeRoads() {
        buildCost();
        // spawn -> cave mouth: the last stretch runs straight into the hill
        vec2 front = p.caveToWorld(vec2(0, -27.5f));
        open(p.spawn, 3.f); open(front, 3.5f);
        std::vector<vec2> r;
        if (!route(p.spawn, front, false, r)) return false;
        p.pathCave = tidy(r);
        p.pathCave.push_back(p.caveToWorld(vec2(0, -23)));
        p.pathCave.push_back(p.caveToWorld(vec2(0, -18)));
        float L = polyLength(p.pathCave);
        if (L < 38.f || (L > sp(140.f, 520.f) && !U)) return false;
        mark(p.pathCave, 0.18f, 0.72f);
        // castle: over the bridge from the west
        vec2 gate = p.castle + vec2(-27.f, 0);
        open(gate, 2.5f);
        if (!route(gate, gate, true, r)) return false;
        std::reverse(r.begin(), r.end());
        r.front() = polyClosest(p.pathCave, r.front());
        p.roadCastle = tidy(r);
        p.roadCastle.push_back(p.castle + vec2(-23.f, 0));
        p.roadCastle.push_back(p.castle + vec2(-19.6f, 0));
        if (polyLength(p.roadCastle) < 20.f) return false;
        mark(p.pathCave); mark(p.roadCastle, 0.f, 0.9f);
        // abbey: in at the west door
        vec2 door = p.abbey + vec2(-16.5f, 0);
        open(door, 2.5f);
        if (!route(door, door, true, r)) return false;
        std::reverse(r.begin(), r.end());
        r.front() = polyClosest(*nearestPath(r.front()), r.front());
        p.trackAbbey = tidy(r);
        p.trackAbbey.push_back(p.abbey + vec2(-11.5f, 0));
        mark(p.trackAbbey);
        // stone circle: only if no road passes it already
        vec2 nearest = polyClosest(*nearestPath(p.circle), p.circle);
        vec2 rim = p.circle + normalize(nearest - p.circle + vec2(1e-3f)) * 7.f;
        p.trackCircle.clear();
        if (length(nearest - p.circle) > 11.f) {
            open(rim, 1.8f);
            if (!route(rim, rim, true, r)) return false;
            std::reverse(r.begin(), r.end());
            r.front() = polyClosest(*nearestPath(r.front()), r.front());
            p.trackCircle = tidy(r);
        }
        // tracks to the towers and to the gate under the mountain
        p.tracks.clear();
        // The roads over the passes. Each climbs from open ground on one side over the saddle and down the other;
        // from both ends a track runs on to the nearest road on its own side of the range.
        for (const Pass& ps : p.passes) {
            open(ps.a, 3.f); open(ps.b, 3.f);
            std::vector<vec2> up, down;
            if (!route(ps.a, ps.c, false, up) || !route(ps.c, ps.b, false, down)) { if (U) continue; return false; }
            std::vector<std::pair<size_t, float>> shut;                // the saddle is closed while the ends look for their roads
            for (int z = 0; z < gz; ++z) for (int x = 0; x < gx; ++x) if (length(centre(ivec2(x, z)) - ps.c) < 22.f) { size_t i = (size_t)z * gx + x; shut.push_back({ i, cost[i] }); cost[i] = -1.f; }
            std::vector<vec2> ends[2];
            bool have[2] = { route(ps.a, ps.a, true, ends[0]), route(ps.b, ps.b, true, ends[1]) };
            for (auto& e : shut) cost[e.first] = e.second;
            up.insert(up.end(), down.begin() + 1, down.end());
            for (int e = 0; e < 2; ++e) if (have[e] && ends[e].size() > 1) {
                std::reverse(ends[e].begin(), ends[e].end());
                std::vector<vec2> t = tidy(ends[e]);
                mark(t);
                p.tracks.push_back(t);
            }
            std::vector<vec2> over = tidy(up);
            mark(over);
            p.tracks.push_back(over);
        }
        auto spur = [&](vec2 door, vec2 inner) {
            open(door, 2.6f);
            std::vector<vec2> t;
            if (!route(door, door, true, t)) return false;
            std::reverse(t.begin(), t.end());
            t = tidy(t);
            t.push_back(inner);
            mark(t);
            p.tracks.push_back(t);
            return true;
        };
        for (TowerSite& t : p.towers) {
            // the door looks toward the nearest road
            vec2 near = polyClosest(*nearestPath(t.c), t.c), d = near - t.c;
            t.dir = std::fabs(d.x) > std::fabs(d.y) ? (d.x > 0 ? 0 : 1) : (d.y > 0 ? 2 : 3);
            vec2 dv = Plan::dirVec(t.dir);
            if (!spur(t.c + dv * 10.5f, t.c + dv * 6.5f) && !U) return false;
        }
        for (const CitySite& c : p.cities) if (!spur(c.gate - c.U() * 24.f, c.gate - c.U() * 1.f) && !U) return false;
        // the further cave systems and abbeys: a track from the nearest road to each mouth and each west door
        for (size_t i = 1; i < p.caves.size(); ++i) {
            const CaveSite& c = p.caves[i];
            if (!spur(c.toWorld(vec2(0, -27.5f)), c.toWorld(vec2(0, -23)))) { if (U) continue; return false; }
            p.tracks.back().push_back(c.toWorld(vec2(0, -18)));
        }
        for (size_t i = 1; i < p.abbeys.size(); ++i) if (!spur(p.abbeys[i] + vec2(-16.5f, 0), p.abbeys[i] + vec2(-11.5f, 0)) && !U) return false;
        for (const Settlement& st : p.settlements) {           // a road to each settlement's gate, and on up its gate street
            const vec2 g = st.gate();
            if (spur(g + st.U() * 6.5f, g - st.U() * 1.5f)) p.tracks.back().push_back(st.toWorld(vec2(0.f, st.plan.gateV())));
        }
        if (p.hasTown) {                                       // out of the town gate to the camp
            vec2 dv = Plan::dirVec(p.townDir);
            p.tracks.push_back({ p.town + dv * (kTownHalf - 1.f), p.town + dv * (kTownHalf + 5.f), p.spawn });
        }
        // fords
        p.fords.clear();
        int fordsOnMain = 0;
        std::vector<const std::vector<vec2>*> all = { &p.pathCave, &p.roadCastle, &p.trackAbbey, &p.trackCircle };
        for (const auto& t : p.tracks) all.push_back(&t);
        for (const std::vector<vec2>* l : all) {
            float len = l->size() > 1 ? polyLength(*l) : 0.f;
            bool in = false;
            for (float s = 0; s < len; s += 0.5f) {
                vec2 q = polyAt(*l, s);
                bool wet = riverDist(q) < 1.2f;
                if (wet && !in) { p.fords.push_back(q); if (l == &p.pathCave) ++fordsOnMain; }
                in = wet;
            }
        }
        return U || (fordsOnMain == 0 && (int)p.fords.size() <= 6 + (int)(18 * p.spread * p.more()));
    }

    // ---- swamps and deep forests: large stretches of one kind of country, set where no site stands ----
    bool placeBiomes() {
        p.swamps.clear(); p.deepwoods.clear();
        if (p.island <= 0) return true;
        const float k = clamp(std::sqrt(p.landKm2 / 3.79f), 0.4f, 1.f);        // smaller on the small test islands
        int nS = clamp((int)std::lround(p.landKm2 * rng.range(0.85f, 1.15f)), 1, 9);
        int nD = clamp((int)std::lround(p.landKm2 * rng.range(0.8f, 1.1f)), 1, 9);
        for (int t = 0; t < 1500 && (int)p.swamps.size() < nS; ++t) {
            Patch s; s.r = rng.range(90.f, 170.f) * k;
            float a = rng.range(0.f, 6.2832f); vec2 any = rnd2(40.f, p.sizeX - 40.f, 40.f, p.sizeZ - 40.f);
            uint32_t pick = rng.next();
            // every other try starts from the shore of a lake: swamps lie where the water stands
            if ((t & 1) == 0 && !p.lakes.empty()) { const Lake& L = p.lakes[pick % p.lakes.size()]; s.c = L.c + vec2(std::cos(a), std::sin(a)) * (12.5f * L.scale + 0.55f * s.r); }
            else s.c = any;
            vec2 c = s.c; float r = s.r;
            if (!inside(c, 30.f) || mountainDist(c) < 24.f) continue;
            if (p.castleBox(c.x, c.y) < r + 70.f || hillDist(c) < r + 75.f || dungeonDist(c) < r + 40.f) continue;
            if (townDist(c) < r + 45.f || length(c - p.spawn) < r + 55.f || courtDist(c) < r + 70.f || upperCityDist(c) < r + 30.f || length(c - p.circle) < r + 25.f) continue;
            bool clash = false;
            for (const Patch& o : p.swamps) if (length(o.c - c) < o.r + r + 60.f) clash = true;
            if (!clash) p.swamps.push_back(s);
        }
        for (int t = 0; t < 1500 && (int)p.deepwoods.size() < nD; ++t) {
            Patch s; s.r = rng.range(130.f, 260.f) * k;
            s.c = rnd2(40.f, p.sizeX - 40.f, 40.f, p.sizeZ - 40.f);
            vec2 c = s.c; float r = s.r;
            if (!inside(c, 40.f) || mountainDist(c) < 10.f) continue;
            if (p.castleBox(c.x, c.y) < r + 60.f || hillDist(c) < r + 40.f || abbeyDist(c) < r + 45.f) continue;
            if (townDist(c) < r + 50.f || length(c - p.spawn) < r + 60.f || courtDist(c) < r + 60.f || length(c - p.circle) < r + 25.f) continue;
            if (p.patchDist(p.swamps, c) < r + 30.f) continue;
            bool clash = false;
            for (const Patch& o : p.deepwoods) if (length(o.c - c) < o.r + r + 40.f) clash = true;
            if (!clash) p.deepwoods.push_back(s);
        }
        return !p.swamps.empty() && !p.deepwoods.empty();
    }

    // The crags close the ranges to anyone on foot, but for the passes. Nothing of the open land may be shut in
    // behind them: from the camp every stretch of it must be within reach. (Needs the range grid.)
    bool landConnected() {
        if (p.ranges.empty()) return true;
        std::vector<uint8_t> st; int nx = 0, nz = 0;
        return reach(st, nx, nz) <= 30;                                 // a sliver between two crags is no country
    }
    // Marks every stretch of open land that can be reached from the camp on foot; returns how many cells cannot.
    int reach(std::vector<uint8_t>& st, int& nx, int& nz) {
        const float C = 8.f;
        nx = (int)(p.sizeX / C); nz = (int)(p.sizeZ / C);
        st.assign((size_t)nx * nz, 0);                                   // 0 closed, 1 open, 2 reached
        for (int z = 0; z < nz; ++z) for (int x = 0; x < nx; ++x) {
            float mx = (x + 0.5f) * C, mz = (z + 0.5f) * C;
            if (p.coast(mx, mz) < 3.f || p.cragged(mx, mz)) continue;
            int which = -1;
            if (p.lakeDist(mx, mz, &which) < -10.f && which >= 0 && p.lakes[which].scale > 1.4f) continue;     // too deep to wade
            st[(size_t)z * nx + x] = 1;
        }
        std::vector<int> stack;
        int sx = clamp((int)(p.spawn.x / C), 0, nx - 1), sz = clamp((int)(p.spawn.y / C), 0, nz - 1);
        st[(size_t)sz * nx + sx] = 2; stack.push_back(sz * nx + sx);
        while (!stack.empty()) {
            int i = stack.back(); stack.pop_back();
            int x = i % nx, z = i / nx;
            const int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
            for (int k = 0; k < 4; ++k) {
                int xx = x + dx[k], zz = z + dz[k];
                if (xx < 0 || zz < 0 || xx >= nx || zz >= nz) continue;
                uint8_t& t = st[(size_t)zz * nx + xx];
                if (t == 1) { t = 2; stack.push_back(zz * nx + xx); }
            }
        }
        int cut = 0;
        for (uint8_t t : st) cut += t == 1;
        return cut;
    }

    // ---- the hand-drawn world ----
    // What the map draws is put into the plan before anything is placed: the ranges, the swamps, the deep forests,
    // the lakes and the rivers.
    void setupUser() {
        p.user = U; p.worldName.clear();
        p.ranges.clear(); p.passes.clear(); p.swamps.clear(); p.deepwoods.clear(); p.lakes.clear(); p.streams.clear();
        for (const UserLand::Blob& b : U->mounts) { Range r; r.ridge = { b.c, b.c + vec2(1.f, 0.f) }; r.width = clamp(b.in, 30.f, 95.f); r.height = 17.f + 0.34f * r.width; p.ranges.push_back(r); }
        for (const UserLand::Blob& b : U->swamps) p.swamps.push_back({ b.c, b.r });
        for (const UserLand::Blob& b : U->deeps) p.deepwoods.push_back({ b.c, b.r });
        for (const UserLand::Blob& b : U->lakes) p.lakes.push_back({ b.c, std::max(b.r / 12.5f, 0.4f) });
        p.userLakes = (int)p.lakes.size();
        p.streams = U->rivers;
    }
    // The mines at their marks. A gate looks out of the mountains the map draws beside it; a mine marked in open
    // country gets a mountain of its own.
    bool placeCitiesUser() {
        p.cities.clear(); p.city = false;
        p.userName[WS_MINES].clear(); p.userArea[WS_MINES].clear();
        const std::vector<const UserLand::Mark*> mk = marks(WS_MINES);
        auto fits = [&](const CitySite& c) {
            const vec2 out = -c.U();
            if (!inside(c.gate + out * 30.f, 30.f) || !inside(c.mountain, c.mountainR + 20.f)) return false;
            for (float uu : { 0.f, 95.f, kCityLen }) for (float v : { -kCityHalf, 0.f, kCityHalf }) {
                vec2 q = c.toWorld(vec2(uu, v));
                if (q.x < 8.f || q.y < 8.f || q.x > p.sizeX - 8.f || q.y > p.sizeZ - 8.f || p.coast(q.x, q.y) < 12.f) return false;
            }
            for (const CitySite& o : p.cities) {
                for (float uu = -40.f; uu <= kCityLen + 0.1f; uu += 23.f) for (float v = -kCityHalf; v <= kCityHalf + 0.1f; v += 20.5f)
                    if (rectDist(o.toCity(c.toWorld(vec2(uu, v))), vec2(-60.f, -kCityHalf), vec2(kCityLen, kCityHalf)) < 90.f) return false;
                for (float t : { 20.f, 35.f, 55.f }) if (length(c.gate + out * t - o.mountain) < o.mountainR + 30.f) return false;
            }
            for (float t : { 20.f, 35.f, 55.f }) if (p.rangeDist(c.gate + out * t) < 0.f) return false;        // open ground before the gate
            for (float uu : { -30.f, 0.f, 40.f, 90.f, 124.f }) for (float v : { -46.f, 0.f, 46.f }) if (!userWaterClear(c.toWorld(vec2(uu, v)), 16.f)) return false;
            return userWaterClear(c.mountain, c.mountainR + 10.f);
        };
        for (size_t n = 0; n < mk.size(); ++n) {
            bool placed = false;
            for (int k = 0; k < 400 && !placed; ++k) {
                const vec2 g0 = round(cand(mk[n]->p, k));
                const float R = rng.range(42.f, 47.f), Hh = rng.range(24.f, 28.f);
                // the gate looks away from where the mountains lie deepest
                int order[4] = { 0, 1, 2, 3 }; float deep[4];
                for (int d = 0; d < 4; ++d) deep[d] = p.rangeDist(g0 - Plan::dirVec(d) * 70.f);
                for (int i = 0; i < 4; ++i) for (int j = i + 1; j < 4; ++j) if (deep[order[j]] < deep[order[i]]) std::swap(order[i], order[j]);
                for (int oi = 0; oi < 4 && !placed; ++oi) {
                    CitySite c; c.gateDir = order[oi]; c.mountainR = R; c.mountainH = Hh;
                    const vec2 out = Plan::dirVec(c.gateDir);
                    vec2 g = g0;
                    for (int s = 0; s < 40 && p.rangeDist(g + out * 20.f) < 0.f; ++s) g += out * 6.f;       // out of the range, until the forecourt lies open
                    c.gate = round(g); c.mountain = c.gate + c.U() * 36.f;
                    if (!fits(c)) continue;
                    p.cities.push_back(c);
                    nameSite(WS_MINES, mk[n]);
                    placed = true;
                }
            }
            if (!placed) return false;
        }
        p.city = !p.cities.empty();
        if (p.city) p.useCity(0);
        return true;
    }
    // The ways over the ranges: where the map marks a pass, and wherever else a stretch of the land would be shut
    // in behind the crags.
    bool connectUser() {
        for (vec2 c : U->passes) {
            float best = 1e9f; Pass ps; ps.c = c;
            bool same = false;                                   // a mark the ragged border broke in two is still one pass
            for (const Pass& o : p.passes) if (length(o.c - c) < 110.f) same = true;
            if (same) continue;
            for (int i = 0; i < 16; ++i) {
                const float a = i * 0.19635f;
                const vec2 d(std::cos(a), std::sin(a));
                float t[2]; bool ok = true;
                for (int side = 0; side < 2 && ok; ++side) {
                    float s = 0;
                    for (; s < 420.f; s += 6.f) if (p.rangeDist(c + d * (side ? s : -s)) > 14.f) break;
                    if (s >= 420.f || !inside(c + d * (side ? s : -s), 12.f)) ok = false;
                    t[side] = s;
                }
                if (ok && t[0] + t[1] < best) { best = t[0] + t[1]; ps.a = c - d * t[0]; ps.b = c + d * t[1]; }
            }
            if (best < 1e8f) p.passes.push_back(ps);
            else notes.push_back("the pass marked on the map has no open ground on both sides of its range: it is left out");
        }
        p.buildRangeGrid();
        for (int round = 0; round < 12; ++round) {
            std::vector<uint8_t> st; int nx = 0, nz = 0;
            if (reach(st, nx, nz) <= 30) return true;
            // only a real stretch of country is worth a pass: a hollow among the crests is left to the climbers
            {
                std::vector<int> stack, cells;
                for (int s0 = 0; s0 < nx * nz; ++s0) {
                    if (st[(size_t)s0] != 1) continue;
                    cells.clear(); stack.assign(1, s0); st[(size_t)s0] = 3;
                    while (!stack.empty()) {
                        const int i = stack.back(); stack.pop_back(); cells.push_back(i);
                        for (int d : { 1, -1, nx, -nx }) { const int j = i + d; if (j < 0 || j >= nx * nz || (d == 1 && j % nx == 0) || (d == -1 && i % nx == 0)) continue; if (st[(size_t)j] == 1) { st[(size_t)j] = 3; stack.push_back(j); } }
                    }
                    for (int i : cells) st[(size_t)i] = cells.size() >= 160 ? 4 : 0;
                }
                for (uint8_t& t : st) if (t == 4) t = 1;
            }
            // from the land within reach through the crags to the nearest stretch of open land beyond them
            const float C = 8.f;
            std::vector<int> par((size_t)nx * nz, -2), queue;
            for (int i = 0; i < nx * nz; ++i) if (st[(size_t)i] == 2) { par[(size_t)i] = -1; queue.push_back(i); }
            int goal = -1;
            for (size_t h = 0; h < queue.size() && goal < 0; ++h) {
                const int i = queue[h], x = i % nx, z = i / nx;
                const int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
                for (int k = 0; k < 4 && goal < 0; ++k) {
                    const int xx = x + dx[k], zz = z + dz[k];
                    if (xx < 1 || zz < 1 || xx >= nx - 1 || zz >= nz - 1) continue;
                    const int j = zz * nx + xx;
                    if (par[(size_t)j] != -2) continue;
                    if (st[(size_t)j] == 1) {
                        par[(size_t)j] = i;
                        if (st[(size_t)j + 1] == 1 && st[(size_t)j - 1] == 1 && st[(size_t)(j + nx)] == 1 && st[(size_t)(j - nx)] == 1) goal = j;      // country, not a sliver
                        else queue.push_back(j);
                        continue;
                    }
                    if (!p.cragged((xx + 0.5f) * C, (zz + 0.5f) * C)) continue;             // water is no way across
                    par[(size_t)j] = i; queue.push_back(j);
                }
            }
            if (goal < 0) break;                                           // what is left lies over the water
            int from = goal;
            while (par[(size_t)from] >= 0) from = par[(size_t)from];
            Pass ps;
            ps.b = vec2((goal % nx + 0.5f) * C, (goal / nx + 0.5f) * C); ps.a = vec2((from % nx + 0.5f) * C, (from / nx + 0.5f) * C);
            ps.c = (ps.a + ps.b) * 0.5f;
            bool again = false;
            for (const Pass& o : p.passes) if (length(o.c - ps.c) < 24.f) again = true;
            if (again) break;
            p.passes.push_back(ps);
            p.buildRangeGrid();
        }
        return true;
    }
    bool runUser() {
        static const bool dbg = getenv("VX_PLAN_DEBUG") != nullptr;
        auto fail = [&](const char* what) { if (dbg) printf("[plan] try %d: no %s\n", p.attempt, what); failed = what; return false; };
        setupUser();
        if (!placeCitiesUser()) return fail("room for the mines at their marks (each needs dry land 190 m into its mountain and 82 m to either side)");
        if (!placeCastleAndWater()) return fail("room for the castle, its moat, the river that feeds it and its lake");
        if (!placeHill()) return fail("room for a cave system at its mark (dry land 60 m round, away from mountains and other sites)");
        if (!placeAbbey()) return fail("room for a dungeon's abbey at its mark (dry level land 50 m round)");
        if (!placeTown()) return fail("room for the town (dry level land 35 m round, away from the other sites)");
        placeSettlements();
        if (!placeLandmarks()) return fail("room for the stone circle, the tors and the castle's paddock");
        if (!placeTowers()) return fail("towers");
        if (!connectUser()) return fail("way into every part of the land");
        p.buildHillMask();
        p.buildLand();
        if (!placeRoads()) return fail("way on foot from the town's gate to the first cave system, the castle and the first dungeon");
        float west = std::min(polyDist(p.riverMid, p.lake + vec2(-14.f * p.lakeScale, -2.f)), polyDist(p.riverOut, p.lake + vec2(-14.f * p.lakeScale, -2.f)));
        float east = std::min(polyDist(p.riverMid, p.lake + vec2(14.f * p.lakeScale, -2.f)), polyDist(p.riverOut, p.lake + vec2(14.f * p.lakeScale, -2.f)));
        p.jettySide = west >= east ? -1 : 1;
        vec2 d = polyAt(p.pathCave, 7.f) - p.spawn;
        p.spawnYaw = std::atan2(d.x, d.y);
        // say where a place could not stand at its mark
        auto moved = [&](int kind, size_t i, vec2 at) {
            const std::vector<const UserLand::Mark*> mk = marks(kind);
            if (i >= mk.size()) return;
            const float far = length(at - mk[i]->p);
            if (far < std::max(1.5f * U->cell, 45.f)) return;
            char b[200]; snprintf(b, sizeof(b), "%s %d stands %.0f m from its mark (%.1f squares): the ground at the mark could not carry it", worldSiteName(kind), mk[i]->number, far, far / U->cell);
            notes.push_back(b);
        };
        moved(WS_CASTLE, 0, p.castle); moved(WS_TOWN, 0, p.town);
        for (size_t i = 0; i < p.caves.size(); ++i) moved(WS_CAVES, i, p.caves[i].hill);
        for (size_t i = 0; i < p.abbeys.size(); ++i) moved(WS_DUNGEON, i, p.abbeys[i]);
        for (size_t i = 0; i < p.cities.size(); ++i) moved(WS_MINES, i, p.cities[i].gate);
        return true;
    }
    const char* failed = "";

    // Shifts the two biome fields so that woodland and moor each cover the share of the land this seed asks for.
    void balanceBiomes() {
        float wantForest = rng.range(0.26f, 0.38f), wantMoor = rng.range(0.4f, 0.62f);     // moor: share of the land that is not woodland
        auto share = [&](bool moor) {
            int hit = 0, all = 0;
            const float st = p.spread > 0 ? 9.6f : 3.2f;
            for (float z = 2.f; z < p.sizeZ; z += st) for (float x = 2.f; x < p.sizeX; x += st) {
                if (p.island > 0 && p.coast(x, z) < 10.f) continue;
                bool f = p.forest(x, z) > 0;
                if (moor) { if (!f) { ++all; if (p.moor(x, z) > 0) ++hit; } }
                else { ++all; if (f) ++hit; }
            }
            return all ? (float)hit / all : 0.f;
        };
        float lo = -2.f, hi = 2.f;
        for (int i = 0; i < 12; ++i) { p.forestBias = 0.5f * (lo + hi); (share(false) < wantForest ? lo : hi) = p.forestBias; }
        lo = -2.f; hi = 2.f;
        for (int i = 0; i < 12; ++i) { p.moorBias = 0.5f * (lo + hi); (share(true) < wantMoor ? lo : hi) = p.moorBias; }
    }

    bool run() {
        p.relief = rng.range(1.2f, 2.0f);
        p.hillHeight = rng.range(10.5f, 12.5f);
        if (p.island > 0) p.rollHeight = rng.range(9.f, 13.f);
        if (U) return runUser();
        static const bool dbg = getenv("VX_PLAN_DEBUG") != nullptr;
        auto fail = [&](const char* what) { if (dbg) printf("[plan] try %d: no %s\n", p.attempt, what); return false; };
        if (!placeMountain() && p.island > 0) return fail("mountain");
        if ((int)p.cities.size() < kCities && !placeSecondCity() && fullLand()) return fail("second mine");
        if (!placeCastleAndWater()) return fail("castle and water");
        if (!placeHill()) return fail("cave hills");
        if (!placeAbbey()) return fail("abbeys");
        if (!placeTown()) return fail("town");
        placeSettlements();
        if (!placeLandmarks()) return fail("landmarks");
        if (!placeTowers()) return fail("towers");
        if (!placeBiomes()) return fail("swamps and deep forests");
        p.buildRangeGrid();
        if (!landConnected()) return fail("way into every part of the land");
        p.buildHillMask();
        p.buildLand();
        if (!placeRoads()) return fail("roads");
        // the jetty goes on the shore that the river does not use
        float west = std::min(polyDist(p.riverMid, p.lake + vec2(-14.f * p.lakeScale, -2.f)), polyDist(p.riverOut, p.lake + vec2(-14.f * p.lakeScale, -2.f)));
        float east = std::min(polyDist(p.riverMid, p.lake + vec2(14.f * p.lakeScale, -2.f)), polyDist(p.riverOut, p.lake + vec2(14.f * p.lakeScale, -2.f)));
        p.jettySide = west >= east ? -1 : 1;
        vec2 d = polyAt(p.pathCave, 7.f) - p.spawn;
        p.spawnYaw = std::atan2(d.x, d.y);
        balanceBiomes();
        return true;
    }
};

} // namespace

Plan makePlan(uint32_t seed, float sizeX, float sizeZ) {
    noise::init(seed);
    // The shore is set once per seed: bays and headlands from noise, then the whole line moved in or out until
    // the land has the wanted area (ten times the old 435 m land on the full grid).
    float side = std::min(sizeX, sizeZ), spread = 0, island = 0, wobble = 0, landKm2 = 0;
    if (side > 500.f) {
        spread = clamp((side - 435.2f) / (1638.4f - 435.2f), 0.f, 1.f);
        // past the 1638 m grid the land grows on: twice the area again on the full grid of 2355 m
        float grow = clamp((side - 1638.4f) / (2355.2f - 1638.4f), 0.f, 1.f);
        // and twice that again on the full grid of 3328 m (7.58 square kilometers)
        float grow2 = clamp((side - 2355.2f) / (3328.f - 2355.2f), 0.f, 1.f);
        wobble = mix(30.f, 150.f, spread) + 35.f * grow + 25.f * grow2;
        Plan t; t.sizeX = sizeX; t.sizeZ = sizeZ; t.coastWobble = wobble;
        float want = mix(mix(mix(0.84f, 0.7056f, spread), 0.68292f, grow), 0.6844f, grow2) * sizeX * sizeZ, lo = -60.f, hi = side * 0.3f;
        for (int it = 0; it < 14; ++it) {
            t.island = (lo + hi) * 0.5f;
            int n = 0, st = 12;
            for (float z = st * 0.5f; z < sizeZ; z += st) for (float x = st * 0.5f; x < sizeX; x += st) n += t.coast(x, z) > 0.f;
            (n * (float)(st * st) > want ? lo : hi) = t.island;
        }
        island = std::max((lo + hi) * 0.5f, 0.01f);
        t.island = island;
        { int n = 0; for (float z = 4.f; z < sizeZ; z += 8.f) for (float x = 4.f; x < sizeX; x += 8.f) n += t.coast(x, z) > 0.f; landKm2 = n * 64.f * 1e-6f; }
    }
    if (const WorldMap* wm = userWorld()) {
        // A hand-drawn world: the map is laid over the grid once, then the sites are set at their marks. A site that
        // the ground at its mark cannot carry is tried ever further from it.
        std::shared_ptr<const UserLand> land = buildUserLand(*wm, sizeX, sizeZ);
        std::vector<std::pair<std::string, int>> why;
        for (int attempt = 0; attempt < 240; ++attempt) {
            Planner pl(noise::hash32(seed * 0x9E3779B9u + (uint32_t)attempt * 7919u + 29u));
            pl.U = land;
            pl.p.seed = seed; pl.p.attempt = attempt;
            pl.p.sizeX = sizeX; pl.p.sizeZ = sizeZ;
            pl.p.tors.clear();
            pl.p.spread = spread; pl.p.island = 1.f; pl.p.coastWobble = 0; pl.p.landKm2 = land->landKm2;
            if (!pl.run()) {
                bool had = false;
                for (auto& w : why) if (w.first == pl.failed) { ++w.second; had = true; }
                if (!had) why.push_back({ pl.failed, 1 });
                continue;
            }
            pl.p.worldName = wm->name;
            pl.p.finish();
            static uint32_t told = 0xffffffffu;
            if (told != seed) {
                told = seed;
                printf("[world map] the land is drawn from %s (%d by %d squares of %.1f m, %.2f square kilometers of land)\n", wm->file.c_str(), wm->W, wm->H, land->cell, land->landKm2);
                for (const std::string& n : pl.notes) printf("[world map] %s\n", n.c_str());
            }
            return pl.p;
        }
        printf("[world map] %s cannot be built as it is drawn; the land is laid out by the seed instead. What stood in the way:\n", wm->file.c_str());
        std::sort(why.begin(), why.end(), [](const std::pair<std::string, int>& a, const std::pair<std::string, int>& b) { return a.second > b.second; });
        for (const auto& w : why) printf("[world map]   no %s (%d of 240 tries)\n", w.first.c_str(), w.second);
    }
    for (int attempt = 0; attempt < 400; ++attempt) {
        Planner pl(noise::hash32(seed * 0x9E3779B9u + (uint32_t)attempt * 7919u + 17u));
        pl.p.seed = seed; pl.p.attempt = attempt;
        pl.p.sizeX = sizeX; pl.p.sizeZ = sizeZ;
        pl.p.tors.clear();
        // The land is an island once the grid is large enough to give the sea room. `spread` grows from the old
        // 435 m land to the one of ten times the area (on the 1638 m grid with its sea): how far apart the sites are set.
        pl.p.spread = spread; pl.p.island = island; pl.p.coastWobble = wobble; pl.p.landKm2 = landKm2;
        if (!pl.run()) continue;
        pl.p.finish();
        return pl.p;
    }
    printf("[worldgen] no layout found for seed %u, using the hand-made one\n", seed);
    return classicPlan(seed);
}

} // namespace worldgen
