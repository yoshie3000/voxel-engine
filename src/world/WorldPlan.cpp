#include "world/WorldPlan.h"
#include "core/Noise.h"
#include <algorithm>
#include <cmath>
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
            if (segDist(c, s.a, s.b) <= slack) cells[(size_t)z * nx + x].push_back((uint16_t)si);
        }
    }
}

float LineIndex::dist(vec2 p, vec2* dir, int* line) const {
    if (cells.empty()) return reach;
    int x = clamp((int)std::floor(p.x / cell), 0, nx - 1), z = clamp((int)std::floor(p.y / cell), 0, nz - 1);
    float best = reach;
    for (uint16_t si : cells[(size_t)z * nx + x]) {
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

vec2 Plan::caveDir(vec2 d) const {
    if (caveMirror) d.x = -d.x;
    float c = std::cos(caveYaw), s = std::sin(caveYaw);
    return vec2(c * d.x - s * d.y, s * d.x + c * d.y);
}
vec2 Plan::caveToWorld(vec2 l) const {
    // a slow warp bends the tunnels differently for every seed; it fades out toward the mouth so that the
    // mouth still sits where the hill expects it
    float fade = smoothstep(5.f, 16.f, length(l - kMouthLocal));
    vec2 w(perlin2(l.x * 0.05f + caveWarp.x, l.y * 0.05f + caveWarp.y), perlin2(l.x * 0.05f + caveWarp.z, l.y * 0.05f + caveWarp.w));
    return hill + caveDir(l + w * (caveWarp == vec4(0) ? 0.f : 2.6f * fade));
}

float Plan::hillAmount(float x, float z) const {
    vec2 d = vec2(x, z) - hill;
    float r0 = length(d);
    if (r0 > 34.f) return 0.f;
    float r = r0 + 4.5f * fbm2(x * 0.06f, z * 0.06f, 3);
    float toward = clamp(dot(d, caveDir(vec2(0, -1))) / std::max(r, 1e-3f), 0.f, 1.f);   // steeper on the side of the mouth
    float inner = mix(10.f, 15.5f, toward);
    float outer = mix(26.f, 19.0f, toward);
    return 1.f - smoothstep(inner, outer, r);
}

float Plan::mountainAmount(float x, float z) const {
    if (!city) return 0.f;
    vec2 d = vec2(x, z) - mountain;
    float r0 = length(d);
    if (r0 > mountainR + 8.f) return 0.f;
    float r = r0 + 6.f * fbm2(x * 0.045f + 17.f, z * 0.045f, 3);
    return 1.f - smoothstep(mountainR * 0.16f, mountainR, r);
}
float Plan::towerDist(vec2 p) const {
    float best = 1e9f;
    for (const TowerSite& t : towers) best = std::min(best, length(p - t.c));
    return best;
}

float Plan::lakeDist(float x, float z) const {
    vec2 q = (vec2(x, z) - lake) / vec2(1.f, 1.15f);
    float l = length(q);
    if (l > 12.5f * lakeScale + 40.f) return l - 12.5f * lakeScale - 4.f;
    return l - 12.5f * lakeScale - 3.2f * lakeScale * fbm2(x * 0.09f + 3.f, z * 0.09f, 3);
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

float Plan::townBox(float x, float z) const {
    if (!hasTown) return 1e9f;
    vec2 d = abs(vec2(x, z) - town) - vec2(kTownHalf);
    return length(max(d, vec2(0.f))) + std::min(std::max(d.x, d.y), 0.f);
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
    f += 0.55f * bump(length(p - hill) / 60.f) + 0.3f * bump(length(p - spawn) / 34.f);
    f -= 0.8f * bump(castleBox(x, z) / 30.f) + 0.5f * bump(length(p - abbey) / 30.f) + 0.45f * bump(length(p - lake) / (12.5f * lakeScale + 20.f))
       + 0.4f * bump(length(p - circle) / 20.f);
    if (city) f -= 0.9f * bump(length(p - (gate - cityU() * 10.f)) / 26.f);
    if (hasTown) f -= 1.2f * bump(townBox(x, z) / 16.f);          // fields, not woods, under the town walls
    return f;
}
float Plan::moor(float x, float z) const {
    vec2 p(x, z);
    float m = 1.5f * fbm2(x * 0.016f + 7.f, z * 0.016f + 91.f, 3) + moorBias;
    m += 0.5f * bump(length(p - abbey) / 42.f) + 0.5f * bump(length(p - circle) / 30.f);
    for (const Tor& t : tors) m += 0.4f * bump(length(p - t.c) / (t.outer + 16.f));
    m -= 0.7f * bump(castleBox(x, z) / 26.f) + 0.5f * bump(length(p - spawn) / 30.f);
    if (hasTown) m -= 0.8f * bump(townBox(x, z) / 24.f);
    return m;
}

void Plan::finish() {
    std::vector<const std::vector<vec2>*> lines = { &pathCave, &roadCastle, &trackAbbey, &trackCircle };
    for (const auto& t : tracks) lines.push_back(&t);
    paths.build(lines, sizeX, sizeZ, 8.f);
    rivers.build({ &riverIn, &riverMid, &riverOut }, sizeX, sizeZ, 14.f);
    wmx = (int)std::ceil(sizeX / 3.2f); wmz = (int)std::ceil(sizeZ / 3.2f);
    std::vector<uint8_t> mask((size_t)wmx * wmz, 0);
    for (int z = 0; z < wmz; ++z) for (int x = 0; x < wmx; ++x) {
        float mx = (x + 0.5f) * 3.2f, mz = (z + 0.5f) * 3.2f;
        const float slack = 2.3f;            // half the diagonal of a cell
        bool near = castleBox(mx, mz) < 17.f + slack || rivers.dist(vec2(mx, mz)) < 13.5f + slack || lakeDist(mx, mz) < 13.f + slack + 2.f * lakeScale;
        mask[(size_t)z * wmx + x] = near;
    }
    waterMask.swap(mask);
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

    float riverDist(vec2 q) const { return std::min(std::min(polyDist(p.riverIn, q), polyDist(p.riverMid, q)), polyDist(p.riverOut, q)); }
    float waterDist(vec2 q) const { return std::min(riverDist(q), std::max(p.lakeDist(q.x, q.y), 0.f)); }
    bool inside(vec2 q, float margin) const { return q.x > margin && q.y > margin && q.x < p.sizeX - margin && q.y < p.sizeZ - margin; }
    // the dungeon's footprint relative to the abbey centre
    static float rectDist(vec2 q, vec2 lo, vec2 hi) { vec2 d = max(max(lo - q, q - hi), vec2(0.f)); return length(d); }
    float dungeonDist(vec2 q) const { return rectDist(q, p.abbey + vec2(-26, -16), p.abbey + vec2(48, 23)); }
    float level1Dist(vec2 q) const { return rectDist(q, p.abbey + vec2(-26, -7), p.abbey + vec2(17, 20)); }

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
            return true;
        }
        return false;
    }
    float mountainDist(vec2 q) const { return p.city ? length(q - p.mountain) - p.mountainR : 1e9f; }
    float courtDist(vec2 q) const { return p.city ? length(q - (p.gate - p.cityU() * 10.f)) : 1e9f; }   // the forecourt of the gate
    // the halls that reach up toward the surface (gate hall, great stair, the Hall of Kings)
    float upperCityDist(vec2 q) const {
        if (!p.city) return 1e9f;
        vec2 uv = p.worldToCity(q);
        return rectDist(uv, vec2(-14.f, -46.f), vec2(124.f, 46.f));
    }

    // ---- water: a river from the edge of the land into the moat, on to a lake and out of the land again ----
    bool placeCastleAndWater() {
        // structures stand on whole meters, so their masonry, doors and stairs fall on the same voxels in every land
        p.castle = round(rnd2(46.f, p.sizeX - 36.f, 36.f, p.sizeZ - 36.f));
        const vec2 C = p.castle;
        if (mountainDist(C) < 44.f || courtDist(C) < 46.f) return false;
        const vec2 nrm[3] = { {0, -1}, {1, 0}, {0, 1} };                     // north, east, south (the gate faces west)
        float edge[3] = { C.y, p.sizeX - C.x, p.sizeZ - C.y };
        float w[3]; float sum = 0;
        for (int i = 0; i < 3; ++i) { w[i] = std::exp(-edge[i] / 35.f); sum += w[i]; }
        float r = rng.f() * sum; int sIn = 0;
        while (sIn < 2 && r > w[sIn]) r -= w[sIn++];
        sum = 0;
        for (int i = 0; i < 3; ++i) { w[i] = i == sIn ? 0.f : edge[i] * edge[i]; sum += w[i]; }
        r = rng.f() * sum; int sOut = 0;
        while (sOut < 2 && (sOut == sIn || r > w[sOut])) { r -= w[sOut]; ++sOut; }
        if (sOut == sIn) return false;
        auto attach = [&](int s) { vec2 n = nrm[s], t(-n.y, n.x); return C + n * 16.5f + t * rng.range(-8.f, 8.f); };
        vec2 aIn = attach(sIn);
        vec2 aOut = attach(sOut);
        // the source lies on the edge of the land that the inflow side faces
        vec2 nI = nrm[sIn], tI(-nI.y, nI.x);
        vec2 src = aIn + nI * (edge[sIn] - 16.5f + 4.f) + tI * rng.range(-28.f, 28.f);
        if (nI.x == 0) src.x = clamp(src.x, 8.f, p.sizeX - 8.f); else src.y = clamp(src.y, 8.f, p.sizeZ - 8.f);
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
        // out of the lake to the nearest edge that does not lead back past the castle
        const vec2 ed[4] = { {0, -1}, {1, 0}, {0, 1}, {-1, 0} };
        float ee[4] = { p.lake.y, p.sizeX - p.lake.x, p.sizeZ - p.lake.y, p.lake.x };
        int best = -1;
        for (int i = 0; i < 4; ++i) {
            if (dot(ed[i], normalize(C - p.lake)) > 0.35f || dot(ed[i], normalize(shoreIn - p.lake)) > 0.6f) continue;
            if (best < 0 || ee[i] + rng.range(0.f, 12.f) < ee[best]) best = i;
        }
        if (best < 0) return false;
        vec2 nE = ed[best], tE(-nE.y, nE.x);
        vec2 exitP = p.lake + nE * (ee[best] + 6.f) + tE * rng.range(-20.f, 20.f);
        if (nE.x == 0) exitP.x = clamp(exitP.x, 8.f, p.sizeX - 8.f); else exitP.y = clamp(exitP.y, 8.f, p.sizeZ - 8.f);
        vec2 shoreOut = p.lake + normalize(exitP - p.lake) * (R * 0.85f);
        p.riverOut = chaikin(meander(rng, shoreOut, exitP, 0.28f));
        // the three reaches must keep clear of the castle and of each other
        for (size_t i = 0; i + 2 < p.riverIn.size(); ++i) if (p.castleBox(p.riverIn[i].x, p.riverIn[i].y) < 8.f) return false;
        for (size_t i = 3; i < p.riverMid.size(); ++i) if (p.castleBox(p.riverMid[i].x, p.riverMid[i].y) < 8.f) return false;
        for (vec2 q : p.riverOut) if (p.castleBox(q.x, q.y) < 24.f) return false;
        for (vec2 q : p.riverIn) if (polyDist(p.riverMid, q) < 20.f || polyDist(p.riverOut, q) < 20.f || p.lakeDist(q.x, q.y) < 14.f) return false;
        for (size_t i = 3; i < p.riverOut.size(); ++i) if (polyDist(p.riverMid, p.riverOut[i]) < 16.f) return false;
        for (const std::vector<vec2>* l : { &p.riverIn, &p.riverMid, &p.riverOut })
            for (float s = 0, L = polyLength(*l); s <= L; s += 3.f) { vec2 q = polyAt(*l, s); if (mountainDist(q) < 12.f || courtDist(q) < 22.f) return false; }
        if (mountainDist(p.lake) < R + 16.f || courtDist(p.lake) < R + 24.f) return false;
        // the west side stays dry for the bridge and the road
        vec2 gate = C + vec2(-27.f, 0);
        if (riverDist(gate) < 12.f || riverDist(C + vec2(-20.f, 0)) < 9.f) return false;
        return true;
    }

    bool placeHill() {
        for (int k = 0; k < 500; ++k) {
            p.hill = rnd2(24.f, p.sizeX - 24.f, 24.f, p.sizeZ - 24.f);
            p.caveYaw = rng.range(0.f, 6.2832f);
            p.caveMirror = rng.next() & 1;
            { vec2 w0 = rnd2(0.f, 200.f, 0.f, 200.f), w1 = rnd2(0.f, 200.f, 0.f, 200.f); p.caveWarp = vec4(w0, w1); }
            if (p.castleBox(p.hill.x, p.hill.y) < 46.f || waterDist(p.hill) < 36.f) continue;
            if (mountainDist(p.hill) < 40.f || courtDist(p.hill) < 50.f || upperCityDist(p.hill) < 40.f) continue;
            bool ok = true;
            cave.clear();
            for (const Disc& d : kCaveLocal) {
                Disc w{ p.caveToWorld(d.c), d.r };
                cave.push_back(w);
                if (!inside(w.c, w.r + 6.f) || waterDist(w.c) < w.r + 8.f || p.castleBox(w.c.x, w.c.y) < w.r + 19.f) { ok = false; break; }
            }
            // room in front of the mouth for the path to arrive
            vec2 front = p.caveToWorld(vec2(0, -30));
            if (ok && (!inside(front, 8.f) || waterDist(front) < 10.f || p.castleBox(front.x, front.y) < 22.f)) ok = false;
            if (ok) return true;
        }
        return false;
    }
    float caveDist(vec2 q) const {
        float best = 1e9f;
        for (const Disc& d : cave) best = std::min(best, length(q - d.c) - d.r);
        return best;
    }

    bool placeAbbey() {
        for (int k = 0; k < 600; ++k) {
            p.abbey = round(rnd2(29.f, p.sizeX - 51.f, 19.f, p.sizeZ - 26.f));
            vec2 A = p.abbey;
            if (length(A - p.hill) < 42.f) continue;
            bool ok = true;
            // the yard and the first level need dry ground above them; the deeper levels may run under anything but the caves
            for (float z = -16.f; z <= 23.f && ok; z += 3.f) for (float x = -26.f; x <= 48.f && ok; x += 3.f) {
                vec2 q = A + vec2(x, z);
                bool lvl1 = x <= 17.f && z >= -7.f && z <= 20.f;
                if (caveDist(q) < 5.f || mountainDist(q) < 6.f || upperCityDist(q) < 8.f || courtDist(q) < 22.f) ok = false;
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
            if (ok) return true;
        }
        return false;
    }

    // ---- the walled town where the hero starts, and the camp outside its gate where the road to the caves begins ----
    float townDist(vec2 q) const { return p.townBox(q.x, q.y); }
    bool placeTown() {
        vec2 mouth = p.caveToWorld(vec2(0, -28));
        const float H = kTownHalf;
        for (int k = 0; k < 3000; ++k) {
            vec2 T = round(rnd2(H + 18.f, p.sizeX - H - 18.f, H + 18.f, p.sizeZ - H - 18.f));
            vec2 dm0 = mouth - T;
            int dir = std::fabs(dm0.x) > std::fabs(dm0.y) ? (dm0.x > 0 ? 0 : 1) : (dm0.y > 0 ? 2 : 3);     // the gate looks toward the caves
            vec2 S = T + Plan::dirVec(dir) * (H + 10.f);
            float dm = length(S - mouth);
            if (dm < 34.f || dm > 92.f) continue;
            if (length(S - p.hill) < 34.f || length(S - p.castle) < 58.f || length(S - p.abbey) < 34.f || level1Dist(S) < 10.f) continue;
            if (waterDist(S) < 14.f || waterDist(S + vec2(2.8f, -2.4f)) < 10.f) continue;
            if (mountainDist(S) < 16.f || courtDist(S) < 30.f) continue;
            bool ok = true;
            for (float z = -H - 8.f; z <= H + 8.f && ok; z += 4.f) for (float x = -H - 8.f; x <= H + 8.f && ok; x += 4.f) {
                vec2 q = T + vec2(x, z);
                if (waterDist(q) < 9.f || p.castleBox(q.x, q.y) < 30.f || p.hillAmount(q.x, q.y) > 0.f || caveDist(q) < 8.f) ok = false;
                else if (level1Dist(q) < 12.f || length(q - p.abbey) < 22.f || mountainDist(q) < 10.f || courtDist(q) < 26.f || upperCityDist(q) < 6.f) ok = false;
            }
            if (!ok) continue;
            // no river between the camp and the cave: the first walk should not start with a ford
            bool cross = false;
            for (int i = 1; i < 24 && !cross; ++i) if (waterDist(mix(S, mouth, i / 24.f)) < 4.f) cross = true;
            if (cross) continue;
            p.town = T; p.townDir = dir; p.hasTown = true;
            p.spawn = S;
            return true;
        }
        return false;
    }

    bool placeLandmarks() {
        bool ok = false;
        for (int k = 0; k < 400 && !ok; ++k) {
            vec2 c = round(rnd2(14.f, p.sizeX - 14.f, 14.f, p.sizeZ - 14.f));
            if (waterDist(c) < 15.f || p.castleBox(c.x, c.y) < 24.f || length(c - p.hill) < 34.f || length(c - p.abbey) < 26.f || length(c - p.spawn) < 28.f) continue;
            if (p.hillAmount(c.x - 8.5f, c.y - 3.f) > 0 || level1Dist(c) < 12.f) continue;
            if (mountainDist(c) < 16.f || courtDist(c) < 26.f || townDist(c) < 20.f) continue;
            p.circle = c; ok = true;
        }
        if (!ok) return false;
        int want = rng.irange(6, 11);
        p.tors.clear();
        for (int k = 0; k < 900 && (int)p.tors.size() < want; ++k) {
            Tor t;
            t.c = rnd2(8.f, p.sizeX - 8.f, 8.f, p.sizeZ - 8.f); t.outer = rng.range(8.5f, 12.5f); t.height = rng.range(4.f, 7.f);
            if (waterDist(t.c) < t.outer + 7.f || p.castleBox(t.c.x, t.c.y) < t.outer + 18.f || length(t.c - p.hill) < t.outer + 30.f) continue;
            if (length(t.c - p.abbey) < t.outer + 16.f || level1Dist(t.c) < t.outer + 3.f || length(t.c - p.circle) < t.outer + 10.f || length(t.c - p.spawn) < t.outer + 12.f) continue;
            if (length(t.c - p.caveToWorld(vec2(0, -26))) < t.outer + 10.f) continue;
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
                    if (waterDist(q) < 5.5f || p.hillAmount(q.x, q.y) > 0 || p.torAmount(q.x, q.y) > 0 || length(q - p.circle) < 9.f || length(q - p.abbey) < 20.f) bad = true;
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
    bool placeTowers() {
        int want = rng.irange(8, 11);
        int kinds[3] = { 0, 1, 2 };
        for (int i = 2; i > 0; --i) std::swap(kinds[i], kinds[rng.next() % (uint32_t)(i + 1)]);
        p.towers.clear();
        for (int k = 0; k < 6000 && (int)p.towers.size() < want; ++k) {
            TowerSite t;
            t.c = round(rnd2(16.f, p.sizeX - 16.f, 16.f, p.sizeZ - 16.f));
            float ds = length(t.c - p.spawn);
            if (p.towers.empty() ? (ds < 42.f || ds > 85.f) : ds < 42.f) continue;
            if (waterDist(t.c) < 17.f || p.castleBox(t.c.x, t.c.y) < 32.f || length(t.c - p.hill) < 42.f || caveDist(t.c) < 12.f) continue;
            if (length(t.c - p.abbey) < 34.f || level1Dist(t.c) < 14.f || length(t.c - p.circle) < 20.f) continue;
            if (mountainDist(t.c) < 14.f || courtDist(t.c) < 30.f || townDist(t.c) < 30.f) continue;
            if (rectDist(t.c, p.paddock - vec2(7, 7.5f), p.paddock + vec2(7, 7.5f)) < 12.f || rectDist(t.c, p.graveyard - vec2(6, 7), p.graveyard + vec2(6, 7)) < 12.f) continue;
            bool clash = false;
            for (const Tor& o : p.tors) if (length(o.c - t.c) < o.outer + 12.f) clash = true;
            for (const TowerSite& o : p.towers) if (length(o.c - t.c) < 55.f) clash = true;
            if (clash) continue;
            t.kind = kinds[p.towers.size() % 3];
            t.floors = t.kind == 0 ? 4 : t.kind == 1 ? 3 : 5;
            if (p.towers.size() >= 3 && t.kind != 2) t.floors += 1;
            t.dir = (int)(rng.next() & 3u);
            p.towers.push_back(t);
        }
        return p.towers.size() >= 6;
    }

    // ---- roads: cheapest routes over a coarse grid ----
    static constexpr float kCell = 1.6f;
    int gx = 0, gz = 0;
    std::vector<float> cost;
    std::vector<uint8_t> onPath;
    float baseHeight(float x, float z) const { return p.relief * fbm2(x * 0.03f, z * 0.03f, 4) + 0.45f * fbm2(x * 0.12f, z * 0.12f, 3); }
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
                        || p.torAmount(q.x, q.y) > 0.02f || length(q - p.circle) < 6.f || length((q - p.abbey) / vec2(1.25f, 1.f)) < 11.5f
                        || rectDist(q, p.paddock - vec2(7, 7.5f), p.paddock + vec2(7, 7.5f)) < 2.2f || rectDist(q, p.graveyard - vec2(6, 7), p.graveyard + vec2(6, 7)) < 2.2f
                        || length(q - (p.spawn + vec2(2.8f, -2.4f))) < 2.6f || mountainDist(q) < 1.5f || p.towerDist(q) < 9.5f || townDist(q) < 2.5f;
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
        if (L < 38.f || L > 140.f) return false;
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
            if (!spur(t.c + dv * 10.5f, t.c + dv * 6.5f)) return false;
        }
        if (p.city && !spur(p.gate - p.cityU() * 24.f, p.gate - p.cityU() * 1.f)) return false;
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
        return fordsOnMain == 0 && p.fords.size() <= 6;
    }

    // Shifts the two biome fields so that woodland and moor each cover the share of the land this seed asks for.
    void balanceBiomes() {
        float wantForest = rng.range(0.26f, 0.38f), wantMoor = rng.range(0.4f, 0.62f);     // moor: share of the land that is not woodland
        auto share = [&](bool moor) {
            int hit = 0, all = 0;
            for (float z = 2.f; z < p.sizeZ; z += 3.2f) for (float x = 2.f; x < p.sizeX; x += 3.2f) {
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
        placeMountain();
        if (!placeCastleAndWater()) return false;
        if (!placeHill()) return false;
        if (!placeAbbey()) return false;
        if (!placeTown()) return false;
        if (!placeLandmarks()) return false;
        if (!placeTowers()) return false;
        if (!placeRoads()) return false;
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
    for (int attempt = 0; attempt < 400; ++attempt) {
        Planner pl(noise::hash32(seed * 0x9E3779B9u + (uint32_t)attempt * 7919u + 17u));
        pl.p.seed = seed; pl.p.attempt = attempt;
        pl.p.sizeX = sizeX; pl.p.sizeZ = sizeZ;
        pl.p.tors.clear();
        if (!pl.run()) continue;
        pl.p.finish();
        return pl.p;
    }
    printf("[worldgen] no layout found for seed %u, using the hand-made one\n", seed);
    return classicPlan(seed);
}

} // namespace worldgen
