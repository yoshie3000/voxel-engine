#include "world/WorldGen.h"
#include "world/WorldPlan.h"
#include "world/SitePlan.h"
#include "world/SiteMap.h"
#include "world/MegaDungeon.h"
#include "world/WorldMap.h"
#include "world/Materials.h"
#include "core/Noise.h"
#include "world/WorldStream.h"
#include "world/Lighting.h"
#include <algorithm>
#include <filesystem>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <thread>
#include <tuple>
#include <unordered_map>

using namespace glm;
using noise::perlin2; using noise::perlin3; using noise::fbm2; using noise::fbm3;

namespace {

constexpr float VPM = VOXELS_PER_METER;
// Everything in this file works in "generator space": the land as it was first laid out, with the ground at
// about y = 12 m. The voxel grid reaches kLiftVox below generator y = 0 to make room for what lies deep under
// the land; a generator voxel (x, y, z) is world voxel (x, y + kLiftVox, z). GenView applies the shift.
using worldgen::kLiftVox;
constexpr float kLift = kLiftVox / VPM;
struct GenView {
    VoxelWorld* w = nullptr;
    // Set once the land is built and most of it is held in its distant form again: a look at a place first brings
    // the pages of that column back (20 cm blocks; rays cast here go straight up or down).
    WorldStream* pages = nullptr;
    void want(int x, int z) const { if (pages) pages->promoteAt(ivec3(x >> 6, 0, z >> 6)); }
    ivec3 lo() const { return ivec3(0, -kLiftVox, 0); }
    ivec3 hi() const { return ivec3(w->dim.x - 1, w->dim.y - 1 - kLiftVox, w->dim.z - 1); }
    uint8_t get(int x, int y, int z) const { want(x, z); return w->get(x, y + kLiftVox, z); }
    bool solid(int x, int y, int z) const { want(x, z); return w->solid(x, y + kLiftVox, z); }
    void set(int x, int y, int z, uint8_t m) const { w->set(x, y + kLiftVox, z, m); }
    RayHit raycast(vec3 o, vec3 d, float maxDist, bool collidableOnly = true) const {
        want((int)std::floor(o.x * VPM), (int)std::floor(o.z * VPM));
        RayHit h = w->raycast(o + vec3(0, kLift, 0), d, maxDist, collidableOnly);
        h.pos.y -= kLift; h.voxel.y -= kLiftVox;
        return h;
    }
};

// ---------------------------------------------------------------------------
// Layout (meters). The land is laid out from the seed by worldgen::makePlan (WorldPlan.cpp): where the
// castle with its moat, the abbey over the dungeon, the cave hill, the river, the lake, the roads and the
// smaller landmarks go. The names below are the anchors the rest of this file builds on.
// ---------------------------------------------------------------------------
worldgen::Plan gPlan = worldgen::classicPlan(0);
using worldgen::kMoatBox; using worldgen::kSeaDeep;
const float& kWorldX = gPlan.sizeX; const float& kWorldZ = gPlan.sizeZ;
const vec2& kCastle = gPlan.castle;   // centre of the castle
const float kWaterY = worldgen::kWaterLevel;   // river and moat surface
const float kSnowLine = 44.f;         // snow lies above this height (the plain is at about 12)
const float kYardY = 12.3f;           // castle ground level
const int kWaterTop = (int)std::lround(kWaterY * VPM);   // kWaterY in voxels
const vec2& kHillCenter = gPlan.hill;
const vec2& kSpawn = gPlan.spawn;
vec3 kEntrance(54.f, 13.2f, 43.f);    // the cave mouth (set by buildCaves)
const vec2& kLake = gPlan.lake;
const vec2& kAbbey = gPlan.abbey;     // the ruined abbey; the dungeon lies under it
const float kAbbeyY = 12.6f;
const vec2& kCircle = gPlan.circle;   // standing stones
// Dungeon levels: floor heights in meters.
const float kDun1 = 8.0f, kDun2 = 4.6f, kDun3 = 1.2f;

float distToPath(vec2 p) { return gPlan.pathDist(p); }

// The ground under the points of interest of the hexes (Pois.inl): a level floor (0: at a, radius r, at height h), a
// mound (1: at a, radius r, h high) or the cut of a ravine (2: from a to b, r to either side of its floor, h deep).
// They lie in a coarse grid, as do the places trees and lairs keep clear of.
struct Bump { int type; vec2 a, b; float r, h; };
struct PoiClear { vec2 c; float r; };
const float kPoiCell = 64.f;
int gPoiNx = 0, gPoiNz = 0;
std::vector<Bump> gBumps;
std::vector<std::vector<uint16_t>> gBumpCells;
std::vector<std::vector<PoiClear>> gPoiCells;
static inline float bumped(float x, float z, float h) {
    const int cx = (int)(x / kPoiCell), cz = (int)(z / kPoiCell);
    if (cx < 0 || cz < 0 || cx >= gPoiNx || cz >= gPoiNz) return h;
    for (uint16_t bi : gBumpCells[(size_t)cz * gPoiNx + cx]) {
        const Bump& b = gBumps[bi];
        const vec2 q(x, z);
        if (b.type == 0) { const float d = length(q - b.a); if (d < b.r + 5.f) h = mix(h, b.h, 1.f - smoothstep(b.r, b.r + 5.f, d)); }
        else if (b.type == 1) { const float d = length(q - b.a) / b.r; if (d < 1.f) { const float t = 1.f - d * d; h += b.h * t * t; } }
        else {
            const vec2 ab = b.b - b.a; const float L2 = dot(ab, ab), t = clamp(dot(q - b.a, ab) / L2, 0.f, 1.f);
            const float d = length(q - (b.a + ab * t)), ends = smoothstep(0.f, 0.3f, std::min(t, 1.f - t));        // it runs out to nothing at both ends, so one can walk in
            const float wall = b.r + 0.7f * perlin2(x * 0.35f, z * 0.35f);
            if (d < wall + 3.2f) h -= b.h * ends * (1.f - smoothstep(wall * 0.35f, wall + 3.2f, d));
        }
    }
    return h;
}
static inline bool poiNear(float x, float z, float m) {
    const int cx = (int)(x / kPoiCell), cz = (int)(z / kPoiCell);
    if (cx < 0 || cz < 0 || cx >= gPoiNx || cz >= gPoiNz) return false;
    for (const PoiClear& pc : gPoiCells[(size_t)cz * gPoiNx + cx]) if (length(vec2(x, z) - pc.c) < pc.r + m) return true;
    return false;
}

inline float sdBox2(vec2 q, float half) {
    vec2 d = abs(q) - vec2(half);
    return length(max(d, vec2(0.f))) + std::min(std::max(d.x, d.y), 0.f);
}
inline float castleBox(float x, float z) { return sdBox2(vec2(x, z) - kCastle, kMoatBox); }

// Distance to the centre line of the nearest water channel (river or moat) and the direction it flows.
struct Channel { float d; vec2 flow; bool moat; float depth; };
// Signed distance to the lake shore (negative inside). The shore line is ragged.
float lakeDist(float x, float z) { return gPlan.lakeDist(x, z); }
Channel channelAt(float x, float z) {
    vec2 p(x, z);
    Channel c{ 1e9f, vec2(1, 0), false, 0.8f };
    if (!gPlan.waterNear(x, z)) return c;
    int which = -1;
    float dl = gPlan.lakeDist(x, z, &which);
    if (dl < 16.f) {
        float dL = dl < 0 ? 0.f : dl + 1.5f;                       // shallow right up to the shore
        vec2 r = p - (which < 0 ? kLake : gPlan.lakes[which].c);
        c.d = dL; c.flow = normalize(vec2(-r.y, r.x) + vec2(1e-3f)); c.moat = true;
        // a marsh rim, deeper water in the middle, and a few reedy islands
        float isl = fbm2(x * 0.16f + 20.f, z * 0.16f, 3);
        c.depth = 0.18f + 0.95f * smoothstep(0.f, 7.f, -dl) - (isl > 0.24f ? 1.6f * smoothstep(0.24f, 0.4f, isl) * smoothstep(1.f, 4.f, -dl) : 0.f);
        // the large lakes of the open country are deep in the middle: too deep to wade
        if (which >= 0 && gPlan.lakes[which].scale > 1.4f) c.depth += 1.9f * smoothstep(9.f, 20.f, -dl);
    }
    vec2 dir;
    float d = gPlan.riverDist(p, &dir);
    if (d < c.d) {
        c.d = d; c.flow = dir; c.moat = false;
        // a road crosses here: the river spreads out over gravel, shallow enough to wade
        c.depth = mix(0.15f, 0.8f, smoothstep(1.6f, 4.2f, gPlan.fordDist(p)));
    }
    vec2 q = p - kCastle;
    float dB = sdBox2(q, kMoatBox);
    float dM = dB < 3.2f ? (3.2f - dB) * 0.5f : dB - 3.2f;      // stays deep right up to the castle wall
    if (dM < c.d) {
        vec2 e = abs(q) - vec2(kMoatBox), n;
        if (e.x > 0 && e.y > 0) n = normalize(e) * vec2(q.x < 0 ? -1.f : 1.f, q.y < 0 ? -1.f : 1.f);
        else if (e.x > e.y) n = vec2(q.x < 0 ? -1.f : 1.f, 0);
        else n = vec2(0, q.y < 0 ? -1.f : 1.f);
        c.d = dM; c.flow = vec2(n.y, -n.x); c.moat = true; c.depth = 1.25f;   // around the castle, from the inflow to the outflow
    }
    return c;
}

float hillAmount(float x, float z) { return gPlan.hillAmount(x, z); }

bool gTowerFlat = true;      // off while the plan measures the untouched ground at a tower site

// Terrain surface height in meters.
float terrainHeight(float x, float z, float* hillOut = nullptr) {
    // The island has a height field of its own, worn by water (Landform.cpp): plains, hills, foothills and ranges
    // are all in it, and only the fine detail is added here. The small test lands keep the old sum of noise.
    const bool land = !gPlan.landH.empty();
    float detail = 0.45f * fbm2(x * 0.12f, z * 0.12f, 3) + 0.06f * perlin2(x * 0.9f, z * 0.9f);
    float base = land ? gPlan.landAt(x, z) + detail : 12.f + gPlan.relief * fbm2(x * 0.03f, z * 0.03f, 4) + detail + gPlan.rolling(x, z);
    // A swamp lies level with the water: hummocks of peat stand a hand or two above it, pools and winding
    // creeks lie under it, nowhere too deep to wade.
    float swamp = 0;
    if (!gPlan.swamps.empty()) {
        float in = gPlan.swampIn(x, z);
        if (in > 0.f) {
            swamp = smoothstep(0.f, 14.f, in);
            float hs = kWaterY + 0.07f + 0.5f * fbm2(x * 0.07f + 3.f, z * 0.07f + 11.f, 3) + 0.11f * fbm2(x * 0.3f, z * 0.3f, 2);
            float creek = std::fabs(fbm2(x * 0.018f + 50.f, z * 0.018f, 2));
            if (creek < 0.05f) hs -= 0.5f * (1.f - creek / 0.05f);
            base = mix(base, std::max(hs, kWaterY - 1.15f), swamp);
        }
    }
    float hill = hillAmount(x, z);
    float hh = hill * (gPlan.hillHeight + 3.0f * noise::ridged2(x * 0.06f, z * 0.06f, 4) + 2.2f * fbm2(x * 0.16f, z * 0.16f, 4));
    if (hill > 0.02f) {
        // rock ledges: partially quantize the hill into terraces, then roughen
        float step = 2.1f, q = hh / step + 1.0f * perlin2(x * 0.07f, z * 0.07f) + 0.3f * perlin2(x * 0.31f, z * 0.31f);
        float fl = std::floor(q), fr = q - fl;
        float terr = (fl + smoothstep(0.72f, 0.98f, fr)) * step;
        hh = mix(hh, terr, 0.85f * smoothstep(0.05f, 0.3f, hill));
        hh += hill * (0.18f * perlin2(x * 1.9f, z * 1.9f) + 0.08f * perlin2(x * 5.3f, z * 5.3f));
    }
    float h = base + std::max(hh, 0.f);
    // the mountain over the dwarven city: a terraced peak, with a level forecourt and a cliff where the gate is cut
    float mtH = gPlan.mountainH;
    float mt = gPlan.mountainAmount(x, z, &mtH);
    if (mt > 0.f) {
        float mh = std::pow(mt, 1.2f) * (mtH + 6.f * mt * noise::ridged2(x * 0.035f, z * 0.035f, 4) + 2.5f * fbm2(x * 0.13f, z * 0.13f, 4));
        float step = 2.6f, q = mh / step + 1.0f * perlin2(x * 0.06f + 9.f, z * 0.06f) + 0.3f * perlin2(x * 0.27f, z * 0.27f);
        float fl = std::floor(q), fr = q - fl;
        mh = mix(mh, (fl + smoothstep(0.7f, 0.98f, fr)) * step, 0.8f * smoothstep(0.05f, 0.3f, mt));
        mh += mt * 0.2f * perlin2(x * 1.7f, z * 1.7f);
        if (land) {      // the range that runs on from the mountain is in the land already: the higher of the two stands
            float plain = 12.f + gPlan.relief * fbm2(x * 0.03f, z * 0.03f, 4) + detail;
            h = std::max(h, plain + std::max(hh, 0.f) + std::max(mh, 0.f));
        } else h += std::max(mh, 0.f);
        hill = std::max(hill, mt);
    }
    // the mountain ranges: long terraced ridges with peaks and saddles along the crest. Part of the way up, a wall
    // of crags runs round every range: nobody climbs it. A pass cuts the range down to a saddle and breaks the wall.
    float crest = 0, passAmt = 0;
    float ra = gPlan.rangeAmount(x, z, &crest, &passAmt);
    if (ra > 0.f && land) {
        // Below the crags the flank is open ground, grassed or wooded, as the water left it. From the crags up it is
        // bare rock in ledges, and the wall itself stands where it always did.
        float open = passAmt * std::sqrt(passAmt);
        float rough = fbm2(x * 0.05f + 7.f, z * 0.05f, 2);
        float rock = std::max(smoothstep(worldgen::kCragAt - 0.03f, worldgen::kCragAt + 0.02f, ra), smoothstep(37.f, 45.f, h + 5.f * rough)) * (1.f - 0.85f * open);
        if (rock > 0.f) {
            float step = 2.6f, q = h / step + 1.0f * perlin2(x * 0.06f + 9.f, z * 0.06f) + 0.3f * perlin2(x * 0.27f, z * 0.27f);
            float fl = std::floor(q), fr = q - fl;
            float ledge = (fl + smoothstep(0.7f, 0.98f, fr)) * step - (1.0f * perlin2(x * 0.06f + 9.f, z * 0.06f) + 0.3f * perlin2(x * 0.27f, z * 0.27f)) * step;
            h = mix(h, ledge, 0.7f * rock);
            h += rock * 0.2f * perlin2(x * 1.7f, z * 1.7f);
        }
        float wall = (5.2f + 3.2f * fbm2(x * 0.02f + 13.f, z * 0.02f, 2)) * (1.f - smoothstep(worldgen::kPassOpen - 0.2f, worldgen::kPassOpen, passAmt));
        h += wall * smoothstep(worldgen::kCragAt, worldgen::kCragAt + 0.003f, ra);
        hill = std::max(hill, rock);
    } else
    if (ra > 0.f) {
        float open = passAmt * std::sqrt(passAmt);                    // the sides of the pass fall away gently: a valley, not a cutting
        float rae = ra * mix(1.f, 0.34f, open);
        float peaks = 0.5f + 0.5f * smoothstep(-0.3f, 0.35f, fbm2(x * 0.016f + 40.f, z * 0.016f + 9.f, 2));
        float rh = std::pow(rae, 1.15f) * (crest * peaks + 6.f * rae * noise::ridged2(x * 0.03f + 5.f, z * 0.03f, 4) * (1.f - 0.7f * open) + 2.5f * fbm2(x * 0.13f, z * 0.13f, 4) * (1.f - 0.8f * open));
        float step = 2.6f, q = rh / step + 1.0f * perlin2(x * 0.06f + 9.f, z * 0.06f) + 0.3f * perlin2(x * 0.27f, z * 0.27f);
        float fl = std::floor(q), fr = q - fl;
        rh = mix(rh, (fl + smoothstep(0.7f, 0.98f, fr)) * step, 0.8f * smoothstep(0.05f, 0.3f, rae) * (1.f - open));
        rh += rae * 0.2f * perlin2(x * 1.7f, z * 1.7f);
        if (gPlan.island > 0) {
            float wall = (5.6f + 2.4f * fbm2(x * 0.02f + 13.f, z * 0.02f, 2)) * (1.f - smoothstep(worldgen::kPassOpen - 0.2f, worldgen::kPassOpen, passAmt));
            rh += wall * smoothstep(worldgen::kCragAt, worldgen::kCragAt + 0.003f, ra);
        }
        rh = std::min(std::max(rh, 0.f), 64.f);
        // where the range meets the mountain over the gate the higher of the two stands
        float mhAdded = h - (base + std::max(hh, 0.f));
        if (rh > mhAdded) h += rh - mhAdded;
        hill = std::max(hill, ra * (1.f - 0.85f * open));
    }
    for (const worldgen::CitySite& ct : gPlan.cities) {
        vec2 uv = ct.toCity(vec2(x, z));
        if (uv.x > -34.f && uv.x < 36.f && std::fabs(uv.y) < 20.f) {
            float av = std::fabs(uv.y);
            float court = (1.f - smoothstep(7.f, 13.f, av)) * (1.f - smoothstep(-0.5f, 1.0f, uv.x)) * smoothstep(-32.f, -22.f, uv.x);
            h = mix(h, worldgen::kGateY, court);
            hill *= 1.f - court;
            float cliff = (1.f - smoothstep(12.f, 18.f, av)) * smoothstep(1.0f, 3.0f, uv.x) * (1.f - smoothstep(27.f, 35.f, uv.x));
            h = std::max(h, mix(h, worldgen::kGateY + 15.5f, cliff));
        }
    }
    if (gTowerFlat) for (const worldgen::TowerSite& t : gPlan.towers) {
        float d = length(vec2(x, z) - t.c);
        if (d < 13.f) h = mix(h, t.baseY, 1.f - smoothstep(8.f, 13.f, d));
    }
    float dp = distToPath(vec2(x, z));
    h -= 0.07f * (1.f - smoothstep(0.8f, 1.6f, dp)) * (1.f - hill);
    if (swamp > 0.f && dp < 3.2f) h = std::max(h, mix(h, kWaterY + 0.3f, 1.f - smoothstep(1.5f, 3.2f, dp)));      // a road crosses a swamp on a causeway
    if (gTowerFlat && (gPlan.hasTown || !gPlan.settlements.empty())) {
        float level = 0, dT = gPlan.townBox(x, z, &level);
        if (dT < 9.f) h = mix(h, level, 1.f - smoothstep(1.f, 9.f, dT));
    }
    if (gPoiNx) h = bumped(x, z, h);
    if (hillOut) *hillOut = hill;
    vec2 p(x, z);
    // the ground over the caves that run out from under a hill is kept thick enough to roof them
    if (length(p - gPlan.hillNear(p)) < 52.f)
        for (const worldgen::CaveCover& cv : gPlan.covers) {
            float d = length(p - cv.c);
            if (d < cv.r + 3.f) h = mix(h, std::max(h, cv.minY), 1.f - smoothstep(cv.r, cv.r + 3.f, d));
        }
    // rocky tors stand over the land
    for (size_t k = 0; k < gPlan.tors.size(); ++k) {
        const worldgen::Tor& tor = gPlan.tors[k];
        float r0 = length(p - tor.c);
        if (r0 > tor.outer + 3.f) continue;
        float r = r0 + 2.6f * fbm2(x * 0.11f + 40.f * k, z * 0.11f, 3);
        float t = 1.f - smoothstep(3.5f, tor.outer, r);
        if (t > 0.f) {
            float th = t * (tor.height + 2.5f * noise::ridged2(x * 0.09f, z * 0.09f, 3));
            float q = th / 1.6f + 0.6f * perlin2(x * 0.12f, z * 0.12f), fl = std::floor(q), fr = q - fl;
            th = mix(th, (fl + smoothstep(0.7f, 0.98f, fr)) * 1.6f, 0.8f * smoothstep(0.05f, 0.3f, t));
            h += std::max(th, 0.f);
        }
    }
    // the stone circle crowns a low mound
    float dc = length(p - kCircle);
    if (dc < 10.f) h += 0.9f * (1.f - smoothstep(3.f, 10.f, dc));
    // the ground over the first dungeon level is kept high enough to cover it, and the abbey stands on a level terrace
    const vec2 abbeyHere = gPlan.abbeyNear(p);
    if (std::fabs(x - abbeyHere.x + 4.f) < 33.f && std::fabs(z - abbeyHere.y - 6.f) < 23.f) {
        float lift = 1.f - smoothstep(0.8f, 1.2f, length((p - (abbeyHere + vec2(-4.f, 6.f))) / vec2(27.f, 19.f)));
        h = mix(h, std::max(h, 12.25f), lift);
        float da = length((p - abbeyHere) / vec2(1.25f, 1.f));
        h = mix(h, kAbbeyY, 1.f - smoothstep(8.5f, 13.f, da));
    }
    if (gPlan.waterNear(x, z)) {
        float dB = castleBox(x, z);
        if (dB <= 0.15f) return kYardY;                          // the castle stands on a walled platform
        Channel c = channelAt(x, z);
        if (c.d < 13.f) {
            // banks are pulled just above the water, the channel is cut into them
            float bank = clamp(h, kWaterY + 0.35f, kWaterY + 1.3f);
            float bridgehead = 1.f - smoothstep(2.5f, 7.f, length(vec2(x, z) - vec2(kCastle.x - kMoatBox - 6.8f, kCastle.y)));
            bank = mix(bank, kYardY - 0.03f, bridgehead);
            h = mix(h, bank, 1.f - smoothstep(3.4f, 13.f, c.d));
            float bed = kWaterY - c.depth + 0.12f * perlin2(x * 0.7f, z * 0.7f);
            h = mix(bed, h, smoothstep(1.5f, 3.4f, c.d));
        }
        // The shore: the land runs down a beach into the sea, which shelves to wading depth a few strides out and
        // then drops to a level bed. A river that reaches the shore keeps its channel through the beach.
        float in = gPlan.coast(x, z);
        if (in < 44.f) {
            float prof;
            if (in >= 0) prof = kWaterY + 0.04f + in * 0.032f + 0.05f * perlin2(x * 0.5f, z * 0.5f);
            else {
                float off = -in;
                prof = kWaterY - 0.11f * off - (kSeaDeep - 1.5f) * smoothstep(11.f, 30.f, off);
                prof = std::max(prof, kWaterY - kSeaDeep);
                if (off < 30.f) prof += 0.06f * perlin2(x * 0.6f, z * 0.6f) * (1.f - smoothstep(20.f, 30.f, off));
            }
            float hs = mix(prof, h, smoothstep(10.f, 44.f, in));
            h = h < kWaterY ? std::min(h, hs) : hs;
        }
    }
    // A brook runs in a bed of its own: cut down to just under its water, with banks that hold it.
    float bd, by, bw;
    if (land && h > kWaterY - 0.1f && gPlan.brookAt(x, z, bd, by, bw)) {
        float bank = 1.f - smoothstep(bw + 1.2f, bw + 3.2f, bd);
        if (h < by + 0.08f) h = mix(h, by + 0.08f, bank);
        float bed = std::max(by - (0.2f + 0.1f * bw) + 0.04f * perlin2(x * 1.3f, z * 1.3f), kWaterY - 0.35f);
        h = mix(std::min(bed, h), h, smoothstep(bw * 0.55f, bw + 0.9f, bd));
    }
    return std::min(h, 78.f);
}

// ---------------------------------------------------------------------------
// Caves: capsules (tunnels) and ellipsoids (chambers), voxel units.
// ---------------------------------------------------------------------------
struct CaveElem {
    int type;       // 0 tunnel, 1 chamber, 2 shaft (no floor), 3 rift (a chamber without a floor)
    vec3 a, b;      // tunnel endpoints or chamber center (a) / radii (b)
    float ra, rb;
    vec3 bmin, bmax;
};
std::vector<CaveElem> gCave;

void addTunnel(vec3 a, vec3 b, float ra, float rb, int type = 0) {
    CaveElem e{ type, a * VPM, b * VPM, ra * VPM, rb * VPM };
    float r = std::max(e.ra, e.rb) + 1.0f * VPM;
    e.bmin = min(e.a, e.b) - vec3(r); e.bmax = max(e.a, e.b) + vec3(r);
    gCave.push_back(e);
}
void addChamber(vec3 c, vec3 radii) {
    CaveElem e{ 1, c * VPM, radii * VPM, 0, 0 };
    e.bmin = e.a - e.b - vec3(1.0f * VPM); e.bmax = e.a + e.b + vec3(1.0f * VPM);
    gCave.push_back(e);
}

// Cave coordinates are meters relative to the hill centre with the mouth toward -z; the plan turns,
// mirrors and bends them for each seed (Plan::caveToWorld).
int gHillCaves = 0;                   // the first gHillCaves elements are the cave hills'; the rest lie under the mountains
void buildCityCaves(int index);
bool gridOk(int kind, int index);                 // a map drawn by hand takes the place of this area (Sites.inl)
std::string gridName(int kind, int index);
void buildGridCaves();
int gGrotto = -1, gLair = -1;         // indices of the crystal grotto and the troll's lair in gCave (of the cave system in use)
vec3 caveW(float x, float y, float z) { return gPlan.caveToWorld(vec3(x, y, z)); }
vec2 caveW(float x, float z) { return gPlan.caveToWorld(vec2(x, z)); }

// The caves are a site rolled by the rules (SitePlan.h): every die is a chamber, the passages between the dice
// are tunnels, and the chambers lie on levels kCaveDrop apart. The way in from the mouth is always the same.
worldgen::SiteLayout gCaveLayout;
std::vector<int> gCaveElemRoom;    // gCave element -> the room it is the chamber of (-1 a tunnel, -2 a pit)
std::vector<int> gCaveRoomElem;    // layout room -> its chamber in gCave
struct CavePit { int room; vec3 c; float depth; bool water; };
std::vector<CavePit> gCavePits;
const float kCaveY = 8.5f;         // centre of the chambers of the first cave level
const float kCaveDrop = 8.f;
// The land holds several cave systems. gCaveLayout, gCaveRoomElem, gCavePits, gGrotto, gLair and kEntrance are those
// of the one in use (useCave); gCave and gCaveElemRoom hold the elements of them all, each system's in a row.
struct CaveSys {
    worldgen::SiteLayout layout; std::vector<int> roomElem; std::vector<CavePit> pits;
    int grotto = -1, lair = -1, first = 0, end = 0, built = -1;      // first, end: its elements in gCave; built: its BuiltSite
    vec3 entrance{0};
};
std::vector<CaveSys> gCaveSys;
int gCaveNow = 0, gCaveFirst = 0, gCaveEnd = 0;
extern int gCaveBuilt;
void useCave(int i) {
    gPlan.useCave(i);
    const CaveSys& c = gCaveSys[(size_t)i];
    gCaveNow = i; gCaveLayout = c.layout; gCaveRoomElem = c.roomElem; gCavePits = c.pits; gGrotto = c.grotto; gLair = c.lair;
    gCaveFirst = c.first; gCaveEnd = c.end; gCaveBuilt = c.built; kEntrance = c.entrance;
}
// The nearest cave mouth.
vec2 mouthNear(vec2 p) {
    vec2 best(kEntrance.x, kEntrance.z); float bd = 1e30f;
    for (const CaveSys& c : gCaveSys) { vec2 m(c.entrance.x, c.entrance.z), d = p - m; float dd = dot(d, d); if (dd < bd) { bd = dd; best = m; } }
    return best;
}
// The dice of the further cave systems, dungeons and mines are rolled under numbers of their own.
uint32_t siteId(uint32_t first, int index) { return index == 0 ? first : first * 100u + 100u + (uint32_t)index; }
worldgen::SiteLayout rollCaves(uint32_t seed, int index = 0) {
    worldgen::SiteSpec s;
    s.kind = worldgen::SK_CAVE; s.cave = true; s.type = worldgen::ST_CAVE;
    s.lo = vec2(-40, -28); s.hi = vec2(16, 14);                // cave coordinates: what the plan keeps clear around the hill
    s.entry = vec2(-12, 1); s.entryHalf = vec2(7.f, 6.f);      // the hall with the light shaft, where the way in from the mouth ends
    s.keepLine = { vec2(0, -18.6f), vec2(0, -14), vec2(-2, -9), vec2(-7, -4) };
    s.drop = kCaveDrop;
    s.nameMask = worldgen::nameMaskFor(s.kind);
    if (const char* e = getenv("VX_SITE_SIZE")) s.size = clamp(atoi(e), 0, 2);
    return worldgen::rollSite(seed, siteId(2, index), s);
}

void buildOneCave(int index) {
    gCavePits.clear();
    const size_t first = gCave.size();
    vec2 mouth = caveW(0, -20);
    float e0 = terrainHeight(mouth.x, mouth.y) + 0.62f * 2.5f - 0.25f;   // tunnel floor meets the path
    float e1 = std::min(e0 - 0.3f, 12.9f);
    vec2 en = caveW(0, -19);
    kEntrance = vec3(en.x, 13.2f, en.y);
    addTunnel(caveW(0, e0, -18.6f), caveW(0, e1, -14), 2.5f, 2.2f);
    addTunnel(caveW(0, e1, -14), caveW(-2, 11.2f, -9), 2.2f, 2.0f);
    addTunnel(caveW(-2, 11.2f, -9), caveW(-7, 8.6f, -4), 2.0f, 2.1f);
    gCaveLayout = rollCaves(gPlan.seed, index);
    if (gridOk(worldgen::MK_CAVE, index) && !gCaveLayout.rooms.empty()) {
        // a map drawn by hand takes the place of the rolled chambers: the mouth and the first hall stay, a stair in its wall leads down
        worldgen::SiteLayout& G = gCaveLayout;
        G.rooms.resize(1); G.links.clear(); G.boss = 0; G.levels = 1; G.name = gridName(worldgen::MK_CAVE, index);
        G.rooms[0].objective = false; G.rooms[0].type = worldgen::RT_EMPTY;
    }
    const worldgen::SiteLayout& L = gCaveLayout;
    gCaveRoomElem.assign(L.rooms.size(), -1);
    gGrotto = gLair = -1;
    if (L.rooms.empty()) {                                              // (never seen: the old hand-made halls)
        addChamber(caveW(-12, 8.5f, 1), {7.f, 3.9f, 6.f});
        addTunnel(caveW(-8, 8.0f, 2), caveW(1, 7.6f, 5), 2.0f, 2.1f);
        gGrotto = (int)gCave.size(); addChamber(caveW(7, 7.8f, 4), {6.5f, 4.2f, 6.5f});
        addTunnel(caveW(-17, 7.8f, -2), caveW(-23, 6.8f, -8), 2.0f, 1.9f);
        addTunnel(caveW(-23, 6.8f, -8), caveW(-27, 5.8f, -15), 1.9f, 2.1f);
        gLair = (int)gCave.size(); addChamber(caveW(-30, 5.6f, -20), {7.5f, 3.8f, 7.f});
    }
    for (size_t i = 0; i < L.rooms.size(); ++i) {
        const worldgen::SiteRoom& r = L.rooms[i];
        gCaveRoomElem[i] = (int)gCave.size();
        addChamber(caveW(r.c.x, kCaveY + r.y, r.c.y), { r.half.x, r.height, r.half.y });
        if (r.objective) gLair = (int)gCave.size() - 1;
        else if (r.type == worldgen::RT_TREASURE && gGrotto < 0) gGrotto = (int)gCave.size() - 1;
    }
    if (!L.rooms.empty()) addTunnel(caveW(-11, 10.f, 2), caveW(-9.5f, 31.f, 3.5f), 1.1f, 1.7f, 2);   // the light shaft over the first hall
    auto axisY = [](const worldgen::SiteRoom& r) { return kCaveY + r.y - 0.55f * r.height + 0.62f * 2.f; };
    for (const worldgen::SiteLink& l : L.links) {
        const worldgen::SiteRoom& a = L.rooms[(size_t)l.a]; const worldgen::SiteRoom& b = L.rooms[(size_t)l.b];
        addTunnel(caveW(a.c.x, axisY(a), a.c.y), caveW(b.c.x, axisY(b), b.c.y), 2.0f, 2.0f);
    }
    // A fall is a pit in the chamber's floor, away from the ways through it, with a burrow that climbs back out;
    // a drowning hazard is such a pit filled with water (decorateCaves pours it).
    for (size_t i = 0; i < L.rooms.size(); ++i) {
        const worldgen::SiteRoom& r = L.rooms[i];
        const int d = worldgen::detailIndex(r.type, 0, r.a);
        const bool fallShort = r.type == worldgen::RT_MINOR && d == 0, fallLong = r.type == worldgen::RT_MAJOR && d == 0, pool = r.type == worldgen::RT_MAJOR && d == 4;
        if (!fallShort && !fallLong && !pool) continue;
        std::vector<vec2> ways;
        for (const worldgen::SiteLink& l : L.links) if (l.a == (int)i || l.b == (int)i) ways.push_back(normalize(L.rooms[(size_t)(l.a == (int)i ? l.b : l.a)].c - r.c));
        if (i == 0) ways.push_back(normalize(vec2(-7, -4) - r.c));
        vec2 best(1, 0); float bestDot = 2.f;
        for (int k = 0; k < 16; ++k) {
            vec2 n(std::cos(k * 0.3927f), std::sin(k * 0.3927f)); float worst = -1.f;
            for (vec2 w : ways) worst = std::max(worst, dot(n, w));
            if (worst < bestDot) { bestDot = worst; best = n; }
        }
        if (bestDot > 0.5f) continue;                                    // ways on every side: no room for a pit
        const float R = std::min(r.half.x, r.half.y), depth = fallLong ? 3.f : (pool ? 1.3f : 1.5f);
        const float floorY = kCaveY + r.y - 0.55f * r.height;
        vec2 t(-best.y, best.x), pc = r.c + best * (R * 0.52f) - t * 1.6f;
        const float ry = (depth + 0.9f) / 1.55f, rx = pool ? 2.3f : 1.9f;
        vec3 centre = caveW(pc.x, floorY - depth + 0.55f * ry, pc.y);
        addChamber(centre, { rx, ry, rx });
        const float len = std::min(depth / 0.42f, 5.6f);
        vec2 out = pc + t * len;
        addTunnel(caveW(pc.x, floorY - depth + 0.62f * 1.25f, pc.y), caveW(out.x, floorY + 0.62f * 1.25f, out.y), 1.25f, 1.25f);
        gCavePits.push_back({ (int)i, vec3(centre.x, floorY, centre.z), depth, pool });
    }
    gCaveElemRoom.resize(gCave.size(), -1);
    for (size_t i = 0; i < L.rooms.size(); ++i) gCaveElemRoom[(size_t)gCaveRoomElem[i]] = (int)i;
    {   // the pits and their burrows are the last elements
        size_t first = gCave.size() - gCavePits.size() * 2;
        for (size_t e = first; e < gCave.size(); ++e) gCaveElemRoom[e] = -2;
    }
    // Everything past the two tunnels at the mouth needs a roof: record how high the ground must stay above it.
    for (size_t i = first + 2; i < gCave.size(); ++i) {
        const CaveElem& e = gCave[i];
        if (e.type == 2) continue;
        if (e.type == 1) gPlan.covers.push_back({ vec2(e.a.x, e.a.z) / VPM, std::max(e.b.x, e.b.z) / VPM + 1.5f, (e.a.y + e.b.y) / VPM + 1.7f });
        else for (int k = 0; k <= 4; ++k) {
            vec3 q = mix(e.a, e.b, k / 4.f);
            float r = mix(e.ra, e.rb, k / 4.f);
            gPlan.covers.push_back({ vec2(q.x, q.z) / VPM, r / VPM + 1.5f, (q.y + r / 1.15f) / VPM + 1.7f });
        }
    }
    CaveSys& c = gCaveSys[(size_t)index];
    c.layout = gCaveLayout; c.roomElem = gCaveRoomElem; c.pits = gCavePits; c.grotto = gGrotto; c.lair = gLair;
    c.first = (int)first; c.end = (int)gCave.size(); c.entrance = kEntrance;
}
void buildCaves() {
    gCave.clear(); gCaveElemRoom.clear(); gPlan.covers.clear();
    gCaveSys.assign(gPlan.caves.size(), CaveSys());
    for (size_t i = 0; i < gPlan.caves.size(); ++i) { gPlan.useCave((int)i); buildOneCave((int)i); }
    gHillCaves = (int)gCave.size();
    for (size_t i = 0; i < gPlan.cities.size(); ++i) { gPlan.useCity((int)i); buildCityCaves((int)i); }
    if (!gPlan.cities.empty()) gPlan.useCity(0);
    useCave(0);
    buildGridCaves();
}

// Each element is a rounded void (tube or ellipsoid) cut by a floor plane. The two parts are
// returned separately so walls can be rough while floors stay walkable.
inline void sdTunnel(const CaveElem& e, vec3 p, float& tube, float& floor) {
    vec3 ab = e.b - e.a;
    float t = clamp(dot(p - e.a, ab) / dot(ab, ab), 0.f, 1.f);
    vec3 q = e.a + ab * t;
    float r = mix(e.ra, e.rb, t);
    vec3 d = p - q;
    d.y *= 1.15f;
    tube = length(d) - r;
    floor = e.type == 0 ? (q.y - 0.62f * r) - p.y : -1e9f;
}
inline void sdChamber(const CaveElem& e, vec3 p, float& tube, float& floor) {
    vec3 q = (p - e.a) / e.b;
    tube = (length(q) - 1.f) * std::min(e.b.x, std::min(e.b.y, e.b.z));
    floor = e.type == 3 ? -1e9f : (e.a.y - 0.55f * e.b.y) - p.y;
}

// Cave SDF in voxels (negative = air). elems = indices into gCave.
float caveSdf(vec3 p, const std::vector<int>& elems) {
    float raw = 1e9f;
    float tubes[16], floors[16];
    int n = 0;
    for (int i : elems) {
        if (n >= 16) break;
        const CaveElem& e = gCave[i];
        if (e.type == 1 || e.type == 3) sdChamber(e, p, tubes[n], floors[n]); else sdTunnel(e, p, tubes[n], floors[n]);
        raw = std::min(raw, std::max(tubes[n], floors[n]));
        ++n;
    }
    if (raw > 2.0f * VPM) return raw;
    vec3 m = p / VPM;
    float N = 0.55f * VPM * fbm3(m.x * 0.33f, m.y * 0.45f, m.z * 0.33f, 3) + 0.16f * VPM * perlin3(m.x * 1.7f, m.y * 1.7f, m.z * 1.7f);
    float s = 1e9f;
    for (int i = 0; i < n; ++i) s = std::min(s, std::max(tubes[i] + N, floors[i] + 0.18f * N));
    return s;
}

// ---------------------------------------------------------------------------
// Primitives (trees, rocks, decorations), voxel units.
// ---------------------------------------------------------------------------
enum PrimType { P_LEAVES, P_CONE, P_TRUNK, P_ROCK, P_LOG, P_MUSHROOM, P_SPIKE, P_CRYSTAL, P_TORCH, P_GLOWSHROOM, P_BUSH, P_FERN, P_BONE, P_SKULL,
                P_VOID, P_GRAND, P_COLOSS,                       // see Grand.inl; what follows is sampled finely (genFine)
                P_WALL, P_TOWER, P_AIR, P_ROOF, P_BOXM, P_CYLM, P_BEAM, P_STAIRS, P_BRIDGE, P_GRAVE, P_FENCE, P_CAMPFIRE, P_LAMP, P_DISC, P_STALK, P_WEB, P_GABLE };
struct Prim {
    PrimType type;
    vec3 a, b;
    float ra, rb;
    uint8_t mat, mat2;
    uint32_t seed;
    vec3 bmin, bmax;
};
std::vector<Prim> gPrims;

void finishPrim(Prim& p) {
    float r = std::max(p.ra, p.rb);
    switch (p.type) {
        case P_FERN: p.bmin = p.a - vec3(p.ra + 1, 2, p.ra + 1); p.bmax = p.a + vec3(p.ra + 1, p.rb + 2, p.ra + 1); break;
        case P_SKULL: p.bmin = p.a - vec3(p.ra * 1.3f); p.bmax = p.a + vec3(p.ra * 1.3f); break;
        case P_LEAVES: case P_BUSH: p.bmin = p.a - vec3(p.ra * 1.1f); p.bmax = p.a + vec3(p.ra * 1.1f); break;
        case P_CONE: p.bmin = vec3(p.b.x - p.ra * 1.2f, p.b.y - 0.1f * p.ra, p.b.z - p.ra * 1.2f);
                     p.bmax = vec3(p.b.x + p.ra * 1.2f, p.a.y + 2, p.b.z + p.ra * 1.2f); break;
        case P_ROCK: p.bmin = p.a - p.b * 1.3f; p.bmax = p.a + p.b * 1.3f; break;
        case P_MUSHROOM: case P_GLOWSHROOM: p.bmin = p.a - vec3(p.ra + 2, 1, p.ra + 2); p.bmax = p.a + vec3(p.ra + 2, p.rb + p.ra + 2, p.ra + 2); break;
        case P_TORCH: p.bmin = p.a - vec3(5, 2, 5); p.bmax = p.a + vec3(5, 26, 5); break;
        case P_WALL: p.bmin = p.a - vec3(1); p.bmax = p.b + vec3(1, p.ra + 1, 1); break;
        case P_TOWER: p.bmin = p.a - vec3(p.ra + 5, 1, p.ra + 5); p.bmax = p.a + vec3(p.ra + 5, p.rb + p.b.x + 1, p.ra + 5); break;
        case P_COLOSS: p.bmin = p.a - vec3(p.ra * 0.32f, 1, p.ra * 0.32f); p.bmax = p.a + vec3(p.ra * 0.32f, p.ra + 1, p.ra * 0.32f); break;
        case P_VOID: case P_GRAND: case P_AIR: case P_BOXM: case P_STAIRS: p.bmin = p.a - vec3(1); p.bmax = p.b + vec3(1); break;
        case P_ROOF: case P_CYLM: p.bmin = p.a - vec3(p.ra + 3, 1, p.ra + 3); p.bmax = p.a + vec3(p.ra + 3, p.rb + 1, p.ra + 3); break;
        case P_BRIDGE: p.bmin = vec3(p.a.x - 1, p.a.y - 152, p.a.z - p.ra - 1); p.bmax = vec3(p.b.x + 1, p.a.y + 46, p.a.z + p.ra + 1); break;
        case P_GRAVE: p.bmin = p.a - vec3(p.ra + 6, 7, p.ra + 6); p.bmax = p.a + vec3(p.ra + 6, p.rb + 2, p.ra + 6); break;
        case P_FENCE: p.bmin = min(p.a, p.b) - vec3(5, 8, 5); p.bmax = max(p.a, p.b) + vec3(5, 42, 5); break;
        case P_CAMPFIRE: p.bmin = p.a - vec3(23, 4, 23); p.bmax = p.a + vec3(23, 27, 23); break;
        case P_LAMP: p.bmin = p.a - vec3(17, 5, 17); p.bmax = p.a + vec3(17, p.rb + 5, 17); break;
        case P_DISC: p.bmin = p.a - vec3(p.ra + 1); p.bmax = p.a + vec3(p.ra + 1); break;
        case P_STALK: p.bmin = p.a - vec3(4, 1, 4); p.bmax = p.a + vec3(4, p.rb + 1, 4); break;
        case P_WEB: p.bmin = p.a - vec3(p.ra + 1); p.bmax = p.a + vec3(p.ra + 1); break;
        default: p.bmin = min(p.a, p.b) - vec3(r + 3); p.bmax = max(p.a, p.b) + vec3(r + 3); break;
    }
}
void addPrim(PrimType t, vec3 a, vec3 b, float ra, float rb, uint8_t mat, uint8_t mat2, uint32_t seed) {
    Prim p{ t, a, b, ra, rb, mat, mat2, seed };
    finishPrim(p);
    gPrims.push_back(p);
}

// ---------------------------------------------------------------------------
// Built structures (castle, bridge, props): masonry, timber and cloth patterns.
// ---------------------------------------------------------------------------
const uint8_t kAir = 255;      // a primitive returns this to clear whatever was there

inline int imod(int a, int b) { int m = a % b; return m < 0 ? m + b : m; }
inline int idiv(int a, int b) { return (a - imod(a, b)) / b; }

// Coursed ashlar: 20 cm courses, staggered joints, mortar lines, weathering. `along` runs along the wall face.
uint8_t masonry(int x, int y, int z, int along) {
    int course = idiv(y, 8);
    int a = along + ((course & 1) ? 11 : 0) + (int)(noise::hash32((uint32_t)course * 2654435761u) % 5u);
    if (imod(y, 8) == 0 || imod(a, 22) == 0) return Mat::Mortar;
    uint32_t h = noise::hash3i(idiv(a, 22), course, 0, 911);
    float n = perlin3(x * 0.02f, y * 0.035f, z * 0.02f);
    if (n > 0.5f && (noise::hash3i(x, y, z, 5) % 6u) == 0) return Mat::Lichen;
    if (n < -0.52f) return Mat::CastleStoneDark;                                 // damp streaks
    if ((noise::hash3i(x >> 1, y >> 1, z >> 1, 77) % 53u) == 0) return Mat::Mortar;   // chips and pits
    return (h & 7) < 2 ? Mat::CastleStoneDark : ((h & 7) < 4 ? Mat::CastleStoneLight : Mat::CastleStone);
}
// Flagstones for wall walks, floors and the bridge deck.
uint8_t paving(int x, int z) {
    int row = idiv(z, 14);
    int a = x + ((row & 1) ? 10 : 0);
    if (imod(z, 14) == 0 || imod(a, 20) == 0) return Mat::Mortar;
    uint32_t h = noise::hash3i(idiv(a, 20), row, 3, 77);
    if ((noise::hash3i(x, 1, z, 9) % 41u) == 0) return Mat::CastleStoneDark;
    return (h & 3) == 0 ? Mat::CastleStoneDark : ((h & 3) == 1 ? Mat::CastleStoneLight : Mat::CastleStone);
}
// Rounded cobbles in staggered rows with dark, sometimes mossy joints. Returns the material and whether the stone is proud.
uint8_t cobble(int x, int z, bool* raised = nullptr) {
    int row = idiv(z, 6);
    int a = x + ((row & 1) ? 3 : 0);
    int lx = imod(a, 7), lz = imod(z, 6);
    uint32_t h = noise::hash3i(idiv(a, 7), row, 1, 313);
    bool joint = lx == 0 || lz == 0 || ((lx == 1 || lx == 6) && (lz == 1 || lz == 5));
    if (raised) *raised = !joint && (h & 3) != 0;
    if (joint) return (noise::hash3i(x, 2, z, 7) % 22u) == 0 ? Mat::Moss : Mat::CobbleDark;
    return (h & 7) < 4 ? Mat::Cobble : ((h & 7) < 6 ? Mat::CastleStoneLight : Mat::StoneDark);
}
// Dungeon walls: big dark blocks in 30 cm courses, damp and slimed near the floor, cracked with age.
uint8_t dungeonWall(int x, int y, int z, int along) {
    y += 5;                                   // keeps ceilings and ledges off the mortar lines
    int course = idiv(y, 12);
    int a = along + ((course & 1) ? 15 : 0) + (int)(noise::hash32((uint32_t)course * 40503u) % 7u);
    if (imod(y, 12) == 0 || imod(a, 30) == 0) return (noise::hash3i(x, y, z, 15) % 13u) == 0 ? Mat::Moss : Mat::DungeonMortar;
    uint32_t h = noise::hash3i(idiv(a, 30), course, 1, 733);
    float n = perlin3(x * 0.025f, y * 0.04f, z * 0.025f);
    if (n > 0.46f) return (noise::hash3i(x, y, z, 6) & 3) == 0 ? Mat::Slime : Mat::Moss;          // seeping damp
    if (std::fabs(perlin3(x * 0.05f, y * 0.11f, z * 0.05f)) < 0.014f) return Mat::DungeonMortar;  // cracks
    if ((noise::hash3i(x >> 1, y >> 1, z >> 1, 78) % 61u) == 0) return Mat::DungeonMortar;
    return (h & 7) < 3 ? Mat::DungeonStoneDark : ((h & 7) < 5 ? Mat::DungeonStoneLight : Mat::DungeonStone);
}
// Dungeon floors: square slabs, some sunken and dark, with old stains.
uint8_t dungeonFloor(int x, int z) {
    int row = idiv(z, 24);
    int a = x + ((row & 1) ? 12 : 0);
    if (imod(z, 24) == 0 || imod(a, 24) == 0) return Mat::DungeonMortar;
    uint32_t h = noise::hash3i(idiv(a, 24), row, 5, 91);
    float n = perlin2(x * 0.03f, z * 0.03f);
    if (n > 0.55f) return (noise::hash3i(x, 3, z, 4) & 3) == 0 ? Mat::DungeonFloorDark : Mat::Blood;
    if (std::fabs(perlin2(x * 0.07f + 9.f, z * 0.07f)) < 0.012f) return Mat::DungeonMortar;
    return (h & 3) == 0 ? Mat::DungeonFloorDark : ((h & 3) == 1 ? Mat::DungeonStone : Mat::DungeonFloor);
}
uint8_t planks(int across, int along, int y) {
    if (imod(across, 7) == 0) return Mat::PlankDark;
    uint32_t h = noise::hash3i(idiv(across, 7), 7, 0, 31);
    if (imod(along + (int)(h % 40u), 64) == 0) return Mat::PlankDark;            // butt joints
    if ((noise::hash3i(across, y, along, 5) % 89u) == 0) return Mat::PlankDark;  // knots and nail heads
    return (h & 3) == 0 ? Mat::WoodRing : Mat::Plank;
}

enum BoxStyle : uint8_t { BS_PLAIN, BS_PLANKS_X, BS_PLANKS_Z, BS_CRATE, BS_HAY, BS_BANNER, BS_THATCH, BS_AWNING, BS_GRID, BS_DOOR, BS_WINDOW, BS_PAVED, BS_MASON, BS_PLANKS_Y,
                          BS_DUNGEON, BS_DFLOOR, BS_COFFIN, BS_RUIN,
                          BS_DWARF, BS_DWFLOOR, BS_DWTRIM, BS_ARCH, BS_LAVA, BS_MAGE, BS_SHELF, BS_ANVIL, BS_TIMBER,
                          BS_FACHWERK, BS_LANCET, BS_CAGE, BS_SIGN };
enum CylStyle : uint8_t { CS_PLAIN, CS_BARREL, CS_WELL, CS_HAYSTACK, CS_STUMP, CS_MASON, CS_DPILLAR,
                          CS_AIR, CS_PLANKS, CS_MAGE, CS_DCOL, CS_BOWL };

// Dwarven work: large dressed blocks with fine dark joints.
uint8_t dwarfWall(int x, int y, int z, int along) {
    (void)x; (void)z;
    int course = idiv(y, 24), yy = imod(y, 24);
    int a = along + (course & 1) * 24, aa = imod(a, 48);
    if (yy == 0 || aa == 0) return Mat::DwarfJoint;
    uint32_t h = noise::hash3i(idiv(a, 48), course, 0, 31);
    if ((h & 15) == 0) return Mat::DwarfStoneDark;
    if ((h & 15) == 1) return Mat::DwarfStoneLight;
    return Mat::DwarfStone;
}
uint8_t dwarfFloor(int x, int z) {
    int tx = imod(x, 32), tz = imod(z, 32);
    if (tx == 0 || tz == 0) return Mat::DwarfJoint;
    int d = std::abs(tx - 16) + std::abs(tz - 16);
    if (d == 9 || d == 10) return Mat::DwarfStoneDark;
    return ((idiv(x, 32) + idiv(z, 32)) & 1) ? Mat::DwarfStone : Mat::DwarfStoneLight;
}
uint8_t mageWall(int y, int along) {
    int course = idiv(y, 12), yy = imod(y, 12);
    int a = along + (course & 1) * 10, aa = imod(a, 20);
    if (yy == 0 || aa == 0) return Mat::MageStoneDark;
    if (imod(course, 24) == 23) return Mat::MageStoneDark;                 // a dark band every few meters
    return (noise::hash3i(idiv(a, 20), course, 0, 37) & 7) == 0 ? Mat::MageStoneDark : Mat::MageStone;
}

// The pictures on the placards that hang before the town's inn, temple, smithy, fighting school and market:
// 16 x 16, two voxels to a point. The board's ground: red, blue, pale, black, green.
const char* const kSignArt[5][16] = {
    { "................", "....www.ww......", "...wwwwwwww.....", "..wwwwwwwwww....", "..kkkkkkkkkk....", "..kyyyyyyyykkk..", "..kyyyyyyyyk.kk.", "..kyyyyyyyyk..k.", "..kkkkkkkkkk..k.", "..kyyyyyyyyk..k.", "..kyyyyyyyyk.kk.", "..kyyyyyyyykkk..", "..kyyyyyyyyk....", "..kkkkkkkkkk....", "................", "................" },
    { "................", ".......yy.......", "..y....yy....y..", "...y...yy...y...", ".......yy.......", ".....yyyyyy.....", "....yy.yy.yy....", ".yyyyyyyyyyyyyy.", ".yyyyyyyyyyyyyy.", "....yy.yy.yy....", ".....yyyyyy.....", ".......yy.......", "...y...yy...y...", "..y....yy....y..", ".......yy.......", "................" },
    { "................", "..........dd....", ".........dddd...", "........dddddd..", ".......bb.dd....", "......bb........", ".....bb.........", "................", ".kkkkkkkkkkkk...", "..kkkkkkkkkkkkk.", "...kkkkkkkkk....", ".....kkkkkk.....", ".....kkkkkk.....", "....kkkkkkkk....", "...kkkkkkkkkk...", "................" },
    { "................", ".s............s.", ".ss..........ss.", "..ss........ss..", "...ss......ss...", "....ss....ss....", ".....ss..ss.....", "......ssss......", ".......ss.......", "......ssss......", "..y..ss..ss..y..", "...yss....ssy...", "...syy....yys...", "..bb..y..y..bb..", ".bb..........bb.", "................" },
    { "................", ".......yy.......", "..yyyyyyyyyyyy..", "..y....yy....y..", "..y....yy....y..", ".y.y...yy...y.y.", ".y.y...yy...y.y.", "y...y..yy..y...y", "yyyyy..yy..yyyyy", ".yyy...yy...yyy.", ".......yy.......", ".......yy.......", ".......yy.......", ".....yyyyyy.....", "....yyyyyyyy....", "................" }
};
uint8_t signPoint(int icon, int px, int py) {
    static const uint8_t ground[5] = { Mat::ClothRedDark, Mat::ClothBlueDark, Mat::Linen, Mat::Black, Mat::ClothGreenDark };
    icon = clamp(icon, 0, 4);
    switch (kSignArt[icon][clamp(py, 0, 15)][clamp(px, 0, 15)]) {
    case 'w': return Mat::White;
    case 'k': return icon == 0 ? Mat::LeatherDark : Mat::Black;
    case 'y': return icon == 0 ? Mat::Brass : Mat::Gold;
    case 'd': return Mat::Iron;
    case 'b': return Mat::Plank;
    case 's': return Mat::SteelLight;
    default:  return ground[icon];
    }
}

// What a plaster looks like where the damp has got into it.
inline uint8_t plasterGrime(uint8_t m) { return m == Mat::PlasterRed ? (uint8_t)Mat::RoofTileDark : (m == Mat::PlasterGrey ? (uint8_t)Mat::CastleStoneDark : (uint8_t)Mat::PlasterDark); }

inline float segT(vec3 p, vec3 a, vec3 b) { vec3 ab = b - a; return clamp(dot(p - a, ab) / std::max(dot(ab, ab), 1e-6f), 0.f, 1.f); }

// Structures. Coordinates are voxels; boxes are [a, b).
uint8_t evalStructure(const Prim& pr, vec3 p, int ix, int iy, int iz) {
    switch (pr.type) {
    case P_WALL: {
        ivec3 a(pr.a), b(pr.b);
        int ph = (int)pr.ra, pt = (int)pr.rb;
        if (ix < a.x || ix >= b.x || iz < a.z || iz >= b.z || iy < a.y || iy >= b.y + ph) return 0;
        if (iy < b.y) return iy == b.y - 1 ? paving(ix, iz) : masonry(ix, iy, iz, ix + iz);
        int n = 0, along = 0;
        if ((pr.mat2 & 1) && ix < a.x + pt) { ++n; along = iz; }
        if ((pr.mat2 & 2) && ix >= b.x - pt) { ++n; along = iz; }
        if ((pr.mat2 & 4) && iz < a.z + pt) { ++n; along = ix; }
        if ((pr.mat2 & 8) && iz >= b.z - pt) { ++n; along = ix; }
        if (!n) return 0;
        if ((pr.mat & 1) && n == 1 && imod(along, 40) >= 24 && iy >= b.y + ph * 2 / 5) return 0;    // crenels
        if (iy == b.y + ph - 1) return Mat::CastleStoneLight;                                         // coping
        return masonry(ix, iy, iz, ix + iz);
    }
    case P_TOWER: {
        float dx = p.x - pr.a.x, dz = p.z - pr.a.z, r = std::sqrt(dx * dx + dz * dz), R = pr.ra;
        int y0 = (int)pr.a.y, H = (int)pr.rb, ph = (int)pr.b.x, pt = (int)pr.b.y, top = y0 + H;
        if (iy < y0 || iy >= top + ph || r > R + 4.f) return 0;
        float ang = std::atan2(dz, dx);
        int arc = (int)std::floor((ang + 3.14159265f) * R);
        if (iy < top) {
            bool corbel = iy >= top - 12, band = imod(iy - y0, 136) >= 128 && iy - y0 > 100;
            if (r > R + (corbel ? std::min(3.f, (float)(iy - (top - 12)) * 0.5f + 1.f) : (band ? 1.2f : 0.f))) return 0;
            if (iy == top - 1) return paving(ix, iz);
            if (pr.mat2) {                                       // arrow slits in two rings
                float sector = 6.2831853f / (float)pr.mat2;
                float rel = ang - sector * std::floor(ang / sector + 0.5f);
                int hy = iy - y0;
                bool ring1 = hy >= H * 45 / 100 && hy < H * 45 / 100 + 28, ring2 = hy >= H * 72 / 100 && hy < H * 72 / 100 + 28;
                float rel2 = ang + sector * 0.5f; rel2 -= sector * std::floor(rel2 / sector + 0.5f);
                if (r > R - 7.f && ((ring1 && std::fabs(rel) * R < 1.6f) || (ring2 && std::fabs(rel2) * R < 1.6f))) return r > R - 5.f ? kAir : (uint8_t)Mat::Black;
            }
            if (r > R) return corbel && ((arc / 6) & 1) ? Mat::CastleStoneDark : Mat::CastleStoneLight;
            return masonry(ix, iy, iz, arc);
        }
        float Rp = R + 3.f;
        if (r > Rp || r < Rp - (float)pt) return 0;
        if (imod(arc, 40) >= 24 && iy >= top + ph * 2 / 5) return 0;
        if (iy == top + ph - 1) return Mat::CastleStoneLight;
        return masonry(ix, iy, iz, arc);
    }
    case P_AIR: {
        if (p.x < pr.a.x || p.x >= pr.b.x || p.y < pr.a.y || p.y >= pr.b.y || p.z < pr.a.z || p.z >= pr.b.z) return 0;
        if (pr.mat2 == 1) {          // passage along x under a round arch
            float hw = (pr.b.z - pr.a.z) * 0.5f, c = (pr.a.z + pr.b.z) * 0.5f, sy = pr.b.y - hw;
            if (p.y > sy && (p.z - c) * (p.z - c) + (p.y - sy) * (p.y - sy) > hw * hw) return 0;
        } else if (pr.mat2 == 2) {   // passage along z
            float hw = (pr.b.x - pr.a.x) * 0.5f, c = (pr.a.x + pr.b.x) * 0.5f, sy = pr.b.y - hw;
            if (p.y > sy && (p.x - c) * (p.x - c) + (p.y - sy) * (p.y - sy) > hw * hw) return 0;
        } else if (pr.mat2 == 3 || pr.mat2 == 4) {   // a pointed arch: two arcs struck from the opposite springers (3 along x, 4 along z)
            float lo = pr.mat2 == 3 ? pr.a.z : pr.a.x, hi = pr.mat2 == 3 ? pr.b.z : pr.b.x, q = pr.mat2 == 3 ? p.z : p.x;
            float w = hi - lo, sy = pr.b.y - 0.866f * w, dy = p.y - sy;
            if (dy > 0 && ((q - lo) * (q - lo) + dy * dy > w * w || (q - hi) * (q - hi) + dy * dy > w * w)) return 0;
        }
        return kAir;
    }
    case P_ROOF: {
        float t = (p.y - pr.a.y) / pr.rb;
        if (t < 0.f || t >= 1.f) return 0;
        float dx = p.x - pr.a.x, dz = p.z - pr.a.z;
        float d = (pr.mat2 & 1) ? std::max(std::fabs(dx), std::fabs(dz)) : std::sqrt(dx * dx + dz * dz);
        float R = pr.ra * (1.f - t) + 0.8f;
        if (pr.mat2 & 2) { float k = 1.f - t; R = pr.ra * (0.52f * k + 0.48f * k * k * k) + 0.8f; }      // a witch's hat: flared eaves under a steep point
        if (d > R) return 0;
        int row = iy - (int)pr.a.y;
        if (pr.mat == Mat::Slate) {
            if (t > 0.95f) return Mat::Iron;                     // an iron spike
            if (row % 4 == 0) return Mat::SlateDark;
            uint32_t h = noise::hash3i(ix >> 2, row / 4, iz >> 2, 9);
            if (perlin3(ix * 0.04f, iy * 0.04f, iz * 0.04f) > 0.48f && t < 0.5f && (noise::hash3i(ix, iy, iz, 3) & 3)) return Mat::Moss;
            return (h & 7) < 2 ? Mat::SlateDark : ((h & 7) < 4 ? Mat::SlateLight : Mat::Slate);
        }
        if (t > 0.93f) return Mat::Brass;                        // finial
        if (pr.mat == Mat::Thatch) return (noise::hash3i(ix, iy, iz, 4) & 3) == 0 ? Mat::HayDark : ((row % 7) == 0 ? Mat::HayDark : Mat::Thatch);
        if (row % 5 == 0) return Mat::RoofTileDark;              // rows of tiles
        uint32_t h = noise::hash3i(ix >> 1, row / 5, iz >> 1, 9);
        if (((ix + iz + (row / 5) * 3) % 6) == 0) return Mat::RoofTileDark;
        return (h % 61u) == 0 ? Mat::Lichen : ((h & 7) == 1 ? Mat::RoofTileDark : Mat::RoofTile);
    }
    case P_BOXM: {
        ivec3 a(pr.a), b(pr.b);
        if (ix < a.x || ix >= b.x || iy < a.y || iy >= b.y || iz < a.z || iz >= b.z) return 0;
        bool longX = (b.x - a.x) >= (b.z - a.z);
        switch (pr.mat2) {
        case BS_PLANKS_X: return planks(iz, ix, iy);
        case BS_PLANKS_Z: return planks(ix, iz, iy);
        case BS_PLANKS_Y: return planks(longX ? ix : iz, iy, longX ? iz : ix);
        case BS_PAVED: return iy == b.y - 1 ? paving(ix, iz) : masonry(ix, iy, iz, ix + iz);
        case BS_MASON: return masonry(ix, iy, iz, ix + iz);
        case BS_DUNGEON: return dungeonWall(ix, iy, iz, ix + iz);
        case BS_DFLOOR: return iy == b.y - 1 ? dungeonFloor(ix, iz) : dungeonWall(ix, iy, iz, ix + iz);
        case BS_COFFIN: {                                         // a stone sarcophagus: plinth, chest and a lid with a cross
            int hgt = b.y - a.y, v = iy - a.y;
            int ex = std::min(ix - a.x, b.x - 1 - ix), ez = std::min(iz - a.z, b.z - 1 - iz);
            if (v < 4) return Mat::DungeonStoneDark;
            if (v < hgt - 6) return (ex < 2 || ez < 2) ? 0 : (((ex == 2 || ez == 2) && (v % 7) == 3) ? Mat::DungeonStoneDark : Mat::DungeonStoneLight);
            if (v < hgt - 2) return (ex < 1 || ez < 1) && v > hgt - 4 ? 0 : Mat::DungeonStone;
            int along = longX ? ix - a.x : iz - a.z, len = longX ? b.x - a.x : b.z - a.z, across = longX ? iz - a.z : ix - a.x, wid = longX ? b.z - a.z : b.x - a.x;
            if (ex < 3 || ez < 3) return 0;
            bool cross = std::abs(across - wid / 2) < 2 || (std::abs(along - len * 2 / 3) < 2 && std::abs(across - wid / 2) < wid / 3);
            return cross ? (pr.mat ? pr.mat : (uint8_t)Mat::DungeonStoneDark) : Mat::DungeonStoneLight;
        }
        case BS_DWARF: return dwarfWall(ix, iy, iz, ix + iz);
        case BS_DWFLOOR: return iy == b.y - 1 ? dwarfFloor(ix, iz) : dwarfWall(ix, iy, iz, ix + iz);
        case BS_MAGE: return mageWall(iy, ix + iz);
        case BS_DWTRIM: {                                         // a gilded key pattern on dark stone
            int u = longX ? ix : iz, v = iy - a.y, uu = imod(u, 16);
            if (v < 2 || v >= b.y - a.y - 2) return Mat::Gold;
            bool key = uu == 0 || (uu < 8 ? imod(v, 8) < 2 : imod(v, 8) >= 6);
            return key ? (uint8_t)Mat::GoldDark : (uint8_t)Mat::DwarfStoneDark;
        }
        case BS_ARCH: {                                           // the underside of a bridge: solid above a flat arch
            int along = longX ? ix - a.x : iz - a.z, len = longX ? b.x - a.x : b.z - a.z;
            float s = ((float)along + 0.5f - len * 0.5f) / (len * 0.5f);
            float open = (float)a.y + (float)(b.y - a.y) * std::sqrt(std::max(0.f, 1.f - s * s));
            if (p.y < open) return 0;
            if (p.y < open + 6.f) return ((along / 12) & 1) ? Mat::DwarfStoneLight : Mat::DwarfStoneDark;      // the ring of the arch
            return dwarfWall(ix, iy, iz, ix + iz);
        }
        case BS_LAVA: {
            if (iy < b.y - 2) return Mat::Lava;
            float n = perlin2(ix * 0.03f, iz * 0.03f) + 0.5f * perlin2(ix * 0.11f, iz * 0.11f);
            if (n > 0.22f) return (noise::hash3i(ix, iy, iz, 41) & 7) == 0 ? Mat::Basalt : Mat::LavaCrust;
            return iy == b.y - 1 ? (uint8_t)0 : (uint8_t)Mat::Lava;                                               // the crust floats a little higher
        }
        case BS_SHELF: {
            int u = longX ? ix - a.x : iz - a.z, w = longX ? b.x - a.x : b.z - a.z, v = iy - a.y;
            if (u < 2 || u >= w - 2 || imod(v, 14) < 2 || v >= b.y - a.y - 2) return Mat::PlankDark;
            int depth = longX ? std::min(iz - a.z, b.z - 1 - iz) : std::min(ix - a.x, b.x - 1 - ix);
            uint32_t h = noise::hash3i(u / 3, v / 14, 0, pr.seed);
            if (imod(v, 14) > 3 + (int)(h % 9u)) return 0;                                                          // books of different heights
            if (depth == 0 && (h & 31) == 0) return 0;
            static const uint8_t spine[8] = { Mat::ClothRed, Mat::ClothBlue, Mat::ClothGreen, Mat::Leather, Mat::Linen, Mat::ClothPurple, Mat::LeatherDark, Mat::ClothRedDark };
            return (u % 3) == 2 && depth == 0 ? (uint8_t)Mat::LeatherDark : spine[(h >> 8) & 7];
        }
        case BS_ANVIL: {                                          // an anvil on a block of wood
            int v = iy - a.y, hgt = b.y - a.y;
            int ex = std::min(ix - a.x, b.x - 1 - ix), ez = std::min(iz - a.z, b.z - 1 - iz);
            int across = longX ? ez : ex;
            if (v < hgt / 2) return (ex < 3 || ez < 2) ? (uint8_t)0 : (uint8_t)(imod(v, 9) == 4 ? Mat::Iron : Mat::Wood);
            if (v < hgt - 8) return across < 5 || (longX ? ex : ez) < 8 ? (uint8_t)0 : (uint8_t)Mat::SteelDark;    // the waist
            return across < 2 ? (uint8_t)0 : (uint8_t)(v == hgt - 1 ? Mat::Steel : Mat::SteelDark);
        }
        case BS_RUIN: {                                           // a broken wall: masonry with a ragged, stepped top (ra = how much may be gone)
            int along = longX ? ix : iz;
            float n = 0.5f + 0.6f * perlin2(idiv(along, 22) * 0.37f + (float)(pr.seed & 63), (float)(pr.seed >> 8 & 31)) + 0.25f * perlin2(along * 0.05f, 2.f);
            int top = b.y - (int)(clamp(n, 0.f, 1.f) * pr.ra / 8.f) * 8 - (int)(noise::hash3i(idiv(along, 11), 0, 0, pr.seed) % 3u) * 4;
            if (iy >= top) return 0;
            if (iy >= top - 2 && (noise::hash3i(ix, iy, iz, 12) & 3) != 0) return Mat::Moss;
            if (perlin3(ix * 0.03f, iy * 0.03f, iz * 0.03f) > 0.3f && (noise::hash3i(ix, iy, iz, 13) & 3) == 0) return Mat::Ivy;
            return masonry(ix, iy, iz, ix + iz);
        }
        case BS_TIMBER: {                                         // wattle and daub between dark timbers, on a stone footing
            int v = iy - a.y - 36, hgt = b.y - a.y - 36;          // the footing reaches 40 cm above the street (the box starts 50 cm below it)
            if (v < 0) return masonry(ix, iy, iz, ix + iz);
            int ux = ix - a.x, uz = iz - a.z, wx = b.x - a.x, wz = b.z - a.z;
            bool faceX = ux < 3 || ux >= wx - 3, faceZ = uz < 3 || uz >= wz - 3;
            if (faceX && faceZ) return Mat::PlankDark;            // corner posts
            int u = faceX ? uz : ux;
            if (v < 4 || v >= hgt - 5 || imod(v, 48) < 4 || imod(u, 40) < 4) return (noise::hash3i(ix, iy / 7, iz, 5) & 7) == 0 ? Mat::BarkDark : Mat::PlankDark;
            int pu = imod(u, 40), pv = imod(v, 48);
            if (((idiv(u, 40) + idiv(v, 48)) & 3) == 0 && std::abs(pu - pv * 40 / 48) < 2) return Mat::PlankDark;      // a brace now and then
            return (noise::hash3i(ix, iy, iz, 7) & 15) == 0 ? Mat::LinenDark : Mat::Linen;
        }
        case BS_CRATE: {
            int ex = std::min(ix - a.x, b.x - 1 - ix), ey = std::min(iy - a.y, b.y - 1 - iy), ez = std::min(iz - a.z, b.z - 1 - iz);
            int edges = (ex < 3) + (ey < 3) + (ez < 3);
            if (edges >= 2) return Mat::PlankDark;
            if ((ex == 0 && std::abs((iy - a.y) - (iz - a.z)) < 2) || (ez == 0 && std::abs((iy - a.y) - (ix - a.x)) < 2)) return Mat::PlankDark;   // diagonal brace
            return imod(iy - a.y, 6) == 0 ? Mat::PlankDark : ((noise::hash3i(ix, iy / 6, iz, 3) & 7) == 0 ? Mat::WoodRing : Mat::Plank);
        }
        case BS_HAY: {
            int along = longX ? ix - a.x : iz - a.z, len = longX ? b.x - a.x : b.z - a.z;
            if (along == len / 3 || along == len * 2 / 3) return Mat::Rope;
            return (noise::hash3i(ix, iy, iz, 2) & 3) == 0 ? Mat::HayDark : Mat::Hay;
        }
        case BS_THATCH: return (noise::hash3i(ix, iy, iz, 4) & 3) == 0 ? Mat::HayDark : Mat::Thatch;
        case BS_BANNER: {
            int u = longX ? ix - a.x : iz - a.z, w = longX ? b.x - a.x : b.z - a.z, v = iy - a.y, hgt = b.y - a.y;
            int cu = w / 2;
            if (v < w / 2 && std::abs(u - cu) < w / 2 - v) return 0;                         // swallow tail
            if (u < 2 || u >= w - 2 || v >= hgt - 3) return Mat::Gold;
            int ev = hgt * 6 / 10;
            if (std::abs(u - cu) + std::abs(v - ev) < w / 4) return Mat::Gold;               // lozenge
            if (std::abs(u - cu) < 2 && v > ev - w / 2 && v < ev + w / 2) return Mat::GoldDark;
            return pr.mat ? pr.mat : (uint8_t)(imod(u, 6) == 3 ? Mat::ClothRedDark : Mat::ClothRed);
        }
        case BS_AWNING: {
            int u = longX ? iz : ix;
            if (iy == a.y && ((ix + iz) & 3) == 0) return 0;                                 // scalloped edge
            return (idiv(u, 10) & 1) ? Mat::LinenDark : Mat::ClothRedDark;                   // faded stripes
        }
        case BS_GRID: {
            int u = longX ? ix : iz;
            if (iy < a.y + 5) return imod(u, 10) < 2 ? Mat::Iron : 0;                        // spikes
            return imod(u, 10) < 2 || imod(iy - a.y, 12) < 2 ? ((noise::hash3i(ix, iy, iz, 6) & 7) == 0 ? Mat::Rust : Mat::Iron) : 0;
        }
        case BS_DOOR: {
            int u = longX ? ix - a.x : iz - a.z, v = iy - a.y, hgt = b.y - a.y;
            if (std::abs(v - hgt / 5) < 2 || std::abs(v - hgt * 4 / 5) < 2) return (u % 8) == 3 ? Mat::SteelLight : Mat::Iron;   // straps with studs
            if (u % 9 == 0) return Mat::PlankDark;
            return (noise::hash3i(u / 9, v / 30, 0, 12) & 3) == 0 ? Mat::WoodRing : Mat::Plank;
        }
        case BS_WINDOW: {
            int u = longX ? ix - a.x : iz - a.z, w = longX ? b.x - a.x : b.z - a.z, v = iy - a.y, hgt = b.y - a.y;
            float hw = w * 0.5f;
            if (v > hgt - hw) { float du = u + 0.5f - hw, dv = v + 0.5f - (hgt - hw); if (du * du + dv * dv > hw * hw) return 0; }   // round head
            if (u == w / 2 || imod(v, 9) == 0) return Mat::Iron;                             // leading
            return pr.mat ? Mat::GlassDark : Mat::WindowGlow;                                // mat 1: nobody home
        }
        case BS_FACHWERK: {
            // A timber-framed wall: black posts, rails and braces with plaster (mat) between them. ra: how high the stone
            // foot reaches (voxels above the box's base); rb: the depth of a jetty, the lowest courses then show the
            // ends of the joists that carry the storey out over the one below.
            int v = iy - a.y, hgt = b.y - a.y, foot = (int)pr.ra, jet = (int)pr.rb;
            if (v < foot) return masonry(ix, iy, iz, ix + iz);
            int ux = ix - a.x, uz = iz - a.z, wx = b.x - a.x, wz = b.z - a.z;
            bool faceX = ux < 4 || ux >= wx - 4, faceZ = uz < 4 || uz >= wz - 4;
            auto wood = [&]() -> uint8_t { return (noise::hash3i(ix, iy / 9, iz, 5) & 7) == 0 ? Mat::TimberLight : Mat::Timber; };
            if (faceX && faceZ) return wood();                    // corner posts
            int u = faceX ? uz : ux, len = faceX ? wz : wx;
            v -= foot; hgt -= foot;
            if (jet > 0) {
                if (v < 5) {
                    bool ring = ux < jet || ux >= wx - jet || uz < jet || uz >= wz - jet;
                    if (!ring) return Mat::PlankDark;
                    bool ringX = ux < jet || ux >= wx - jet;
                    return imod(ringX ? uz : ux, 12) < 6 ? wood() : (uint8_t)0;
                }
                v -= 5; hgt -= 5;
            }
            if (v < 4 || v >= hgt - 4) return wood();              // sill and plate
            int n = std::max(1, (len + 18) / 36);
            float pw = (float)len / (float)n;
            int k = std::min(n - 1, (int)((float)u / pw));
            float pu = (float)u - (float)k * pw;
            if (pu < 2.f || pu >= pw - 2.f) return wood();         // posts
            int mid = hgt / 2;
            if (std::abs(v - mid) < 2) return wood();              // the rail
            bool low = v < mid;
            float fu = (pu - 2.f) / (pw - 4.f), ph = low ? (float)(mid - 6) : (float)(hgt - mid - 6), fv = (low ? (float)(v - 4) : (float)(v - mid - 2)) / ph;
            float sc = std::min(pw, ph);
            uint32_t h = noise::hash3i(k, faceX ? 1 : 0, low ? 0 : 1, pr.seed ^ (uint32_t)(faceX ? (ux < 4) : 2 + (uz < 4)));
            bool d1 = std::fabs(fu + fv - 1.f) * sc < 2.0f, d2 = std::fabs(fu - fv) * sc < 2.0f;
            if (n > 1 && k == 0 && d1) return wood();              // braces lean on the corner posts
            if (n > 1 && k == n - 1 && d2) return wood();
            if (n == 1 && low && (d1 || d2)) return wood();
            if (n > 2 && k > 0 && k < n - 1 && low && (h & 3) == 0 && (d1 || d2)) return wood();    // a St Andrew's cross now and then
            float g = perlin3(ix * 0.035f, iy * 0.06f, iz * 0.035f);
            const uint8_t grime = plasterGrime(pr.mat);
            if (v < 9 + (int)(noise::hash3i(ix >> 1, 0, iz >> 1, 3) % 7u) || g > 0.36f) return grime;       // rising damp, rain streaks
            if (g < -0.5f && (noise::hash3i(ix, iy, iz, 8) & 3) == 0) return grime;
            return pr.mat;
        }
        case BS_LANCET: {                                         // a tall pointed window of stained glass in lead (mat 1: dark)
            int u = longX ? ix - a.x : iz - a.z, w = longX ? b.x - a.x : b.z - a.z, v = iy - a.y, hgt = b.y - a.y;
            float sy = (float)hgt - 0.866f * (float)w, fu = u + 0.5f, dv = v + 0.5f - sy;
            if (dv > 0 && (fu * fu + dv * dv > (float)(w * w) || (fu - w) * (fu - w) + dv * dv > (float)(w * w))) return 0;
            if (w >= 14 && (u == w / 2 || u == w / 2 - 1) && dv < 0) return Mat::CastleStoneLight;      // the mullion
            if (imod(u + v, 6) == 0 || imod(u - v, 6) == 0) return Mat::Iron;
            if (pr.mat) return Mat::GlassDark;
            uint32_t h = noise::hash3i(idiv(u + v, 6), idiv(u - v, 6), 0, pr.seed) & 7;
            return h < 4 ? Mat::GlassAmber : (h < 6 ? Mat::GlassRed : Mat::GlassBlue);
        }
        case BS_SIGN: {                                           // a painted placard (mat = which picture), the same on both faces
            int u = longX ? ix - a.x : iz - a.z, w = longX ? b.x - a.x : b.z - a.z, v = iy - a.y, hgt = b.y - a.y;
            int dp = longX ? iz - a.z : ix - a.x, th = longX ? b.z - a.z : b.x - a.x;
            if (u < 2 || u >= w - 2 || v < 2 || v >= hgt - 2) return Mat::PlankDark;                  // the frame
            if (dp > 0 && dp < th - 1) return Mat::PlankDark;
            if (dp == 0) u = w - 1 - u;                                                              // so that neither face is a mirror image
            return signPoint(pr.mat, (u - 2) * 16 / std::max(w - 4, 1), 15 - (v - 2) * 16 / std::max(hgt - 4, 1));
        }
        case BS_CAGE: {                                           // an iron gibbet cage with what is left of its tenant
            int ux = ix - a.x, uz = iz - a.z, v = iy - a.y, wx = b.x - a.x, wz = b.z - a.z, hgt = b.y - a.y;
            bool shell = ux == 0 || ux == wx - 1 || uz == 0 || uz == wz - 1 || v == 0 || v == hgt - 1;
            if (shell) return (imod(ux + uz, 5) == 0 || imod(v, 12) == 0 || v == hgt - 1) ? ((noise::hash3i(ix, iy, iz, 6) & 7) == 0 ? Mat::Rust : Mat::Iron) : (uint8_t)0;
            int cx = wx / 2, cz = wz / 2;
            if (v >= hgt - 9 && v < hgt - 3 && std::abs(ux - cx) < 3 && std::abs(uz - cz) < 3) return (v == hgt - 7 && ux != cx) ? Mat::Black : Mat::Bone;    // the skull
            if (v < hgt - 9 && v > 2 && std::abs(ux - cx) < 3 && uz == cz) return (v & 3) < 2 ? Mat::BoneDark : (std::abs(ux - cx) < 1 ? Mat::BoneDark : (uint8_t)0);     // ribs
            return 0;
        }
        default: return pr.mat;
        }
    }
    case P_CYLM: {
        float dx = p.x - pr.a.x, dz = p.z - pr.a.z, r = std::sqrt(dx * dx + dz * dz), R = pr.ra, H = pr.rb;
        float t = (p.y - pr.a.y) / H;
        if (t < 0.f || t >= 1.f || r > R + 2.f) return 0;
        int hy = iy - (int)std::floor(pr.a.y);
        float ang = std::atan2(dz, dx);
        switch (pr.mat2) {
        case CS_BARREL: {
            float Rb = R * (0.86f + 0.14f * std::sin(3.14159f * t));
            if (r > Rb) return 0;
            if (r > Rb - 1.3f && (std::fabs(t - 0.16f) < 0.035f || std::fabs(t - 0.5f) < 0.03f || std::fabs(t - 0.84f) < 0.035f)) return Mat::Iron;
            if (hy == (int)H - 1) return r > Rb - 2.f ? Mat::PlankDark : (imod(ix, 5) == 0 ? Mat::PlankDark : Mat::Plank);
            return imod((int)std::floor(ang * R * 1.2f), 5) == 0 ? Mat::PlankDark : Mat::Plank;
        }
        case CS_WELL: {
            if (r > R) return 0;
            if (r > R - 7.f) return hy == (int)H - 1 ? Mat::CastleStoneLight : masonry(ix, iy, iz, (int)std::floor(ang * R));
            return hy < (int)H - 12 ? (uint8_t)Mat::Water0 : (uint8_t)0;
        }
        case CS_HAYSTACK: {
            if (r > R * std::sqrt(std::max(0.f, 1.f - t * t)) * (0.92f + 0.08f * perlin3(p.x * 0.2f, p.y * 0.2f, p.z * 0.2f))) return 0;
            return (noise::hash3i(ix, iy, iz, 2) & 3) == 0 ? Mat::HayDark : ((noise::hash3i(ix, iy >> 2, iz, 3) & 7) == 0 ? Mat::Thatch : Mat::Hay);
        }
        case CS_STUMP: {
            float Rb = R * (1.f + 0.25f * (1.f - t) * (1.f - t)) + 1.2f * perlin3(p.x * 0.3f, p.y * 0.06f, p.z * 0.3f);
            if (r > Rb) return 0;
            if (hy >= (int)H - 1 - (int)(1.5f + 1.5f * perlin2(p.x * 0.2f, p.z * 0.2f))) return r > Rb - 1.5f ? Mat::BarkDark : (((int)(r * 0.6f) & 1) ? Mat::WoodRing : Mat::Wood);
            if (r < Rb - 2.f) return Mat::Wood;
            return perlin3(p.x * 0.15f, p.y * 0.1f, p.z * 0.15f) > 0.2f ? Mat::Moss : (((int)std::floor(ang * R * 1.3f) % 3) == 0 ? Mat::BarkDark : Mat::Bark);
        }
        case CS_MASON: return r > R ? 0 : (hy == (int)H - 1 ? paving(ix, iz) : masonry(ix, iy, iz, (int)std::floor(ang * R)));
        case CS_AIR: return r > R ? (uint8_t)0 : kAir;
        case CS_PLANKS: return r > R ? (uint8_t)0 : planks(ix, iz, iy);
        case CS_MAGE: return r > R ? (uint8_t)0 : mageWall(iy, (int)std::floor(ang * R));
        case CS_DCOL: {                                           // a dwarven column: plinth, eight-sided shaft with gilded rings, flaring capital
            int Hh = (int)H;
            float sq = std::max(std::fabs(dx), std::fabs(dz)), Rs = R * 0.62f, Rp = R * 0.70f;
            if (hy < 24) return sq > Rp ? (uint8_t)0 : (uint8_t)(hy >= 20 ? Mat::DwarfStoneLight : dwarfWall(ix, iy, iz, ix + iz));
            if (hy < 36) return sq > Rs + 3.f ? (uint8_t)0 : (uint8_t)Mat::DwarfStoneDark;
            if (hy >= Hh - 16) return sq > Rp ? (uint8_t)0 : dwarfWall(ix, iy, iz, ix + iz);
            if (hy >= Hh - 40) {
                float k = (float)(hy - (Hh - 40)) / 24.f;
                if (sq > Rs + (Rp - Rs) * k) return 0;
                return hy == Hh - 40 || hy == Hh - 17 ? Mat::Gold : Mat::DwarfStoneLight;
            }
            float oct = std::max(sq, (std::fabs(dx) + std::fabs(dz)) * 0.7071f);
            if (oct > Rs) return 0;
            int band = imod(hy, 160);
            if (band < 5) return Mat::Gold;
            if (band < 9 || band >= 156) return Mat::DwarfStoneDark;
            return dwarfWall(ix, iy, iz, (int)std::floor(ang * Rs * 2.f));
        }
        case CS_BOWL: {                                           // a fire bowl on a stem
            if (hy < 4) return r > R * 0.6f ? (uint8_t)0 : (uint8_t)Mat::Iron;
            if (t < 0.6f) return r > std::max(2.f, R * 0.22f) ? (uint8_t)0 : (uint8_t)((hy % 10) == 0 ? Mat::Brass : Mat::Iron);
            float Rb = R * (0.45f + 0.55f * (t - 0.6f) / 0.4f);
            if (r > Rb) return 0;
            if (hy >= (int)H - 3 && r < Rb - 2.f) return (noise::hash3i(ix, iy, iz, 51) & 3) == 0 ? Mat::FlameCore : ((noise::hash3i(ix, iy, iz, 52) & 1) ? Mat::Ember : Mat::Charcoal);
            return r > Rb - 1.5f && hy == (int)H - 1 ? Mat::Brass : Mat::Iron;
        }
        case CS_DPILLAR: {                                        // dungeon pillar: square base and capital, banded drum
            bool cap = hy < 10 || hy >= (int)H - 10;
            if (cap) return std::max(std::fabs(dx), std::fabs(dz)) > R + 1.5f ? (uint8_t)0 : (uint8_t)((hy == 9 || hy == (int)H - 10) ? Mat::DungeonStoneLight : Mat::DungeonStoneDark);
            if (r > R - ((hy % 24) < 2 ? 1.f : 0.f)) return 0;
            return dungeonWall(ix, iy, iz, (int)std::floor(ang * R));
        }
        default: return r > R ? 0 : pr.mat;
        }
    }
    case P_BEAM: {
        float t = segT(p, pr.a, pr.b);
        if (length(p - mix(pr.a, pr.b, t)) > pr.ra) return 0;
        if (pr.mat2 == 1) return ((int)(t * length(pr.b - pr.a) * 0.5f) & 1) ? Mat::Chain : Mat::SteelDark;
        return pr.mat;
    }
    case P_GABLE: {
        // A steep saddle roof over the box a..b (b.y is the ridge), with the gable walls under its two ends.
        // mat: the covering (Slate, RoofTile or Thatch). mat2: bit 0 the ridge runs along x; bits 1-3 the gable walls
        // (0 none, 1-4 timber frame with white, ochre, red or grey plaster, 5 masonry, 6 dark boards).
        // ra: how far the gable walls stand in from the ends (the roof's overhang); rb: how far the old ridge sags.
        // The shape is taken at the centre of the whole voxel: a slope sampled at 1.25 cm would turn every brick of
        // every roof into a fine brick, and the town has more roof than the pool of fine bricks has room for.
        p = vec3(ix + 0.5f, iy + 0.5f, iz + 0.5f);
        if (p.x < pr.a.x || p.x >= pr.b.x || p.y < pr.a.y || p.y >= pr.b.y + 3.f || p.z < pr.a.z || p.z >= pr.b.z) return 0;
        const bool ax = pr.mat2 & 1;
        float half = (ax ? pr.b.z - pr.a.z : pr.b.x - pr.a.x) * 0.5f, L = ax ? pr.b.x - pr.a.x : pr.b.z - pr.a.z;
        float c = std::fabs((ax ? p.z - pr.a.z : p.x - pr.a.x) - half), s = ax ? p.x - pr.a.x : p.z - pr.a.z;
        float H = pr.b.y - pr.a.y - pr.rb * std::sin(3.14159265f * s / L);
        float slope = H / half, v = p.y - pr.a.y, top = H - c * slope;
        const bool thatch = pr.mat == Mat::Thatch, slate = pr.mat == Mat::Slate;
        const uint8_t dark = thatch ? Mat::HayDark : (slate ? Mat::SlateDark : Mat::RoofTileDark);
        int row = (int)std::floor(v / 4.f);
        float lap = thatch || (v / 4.f - (float)row) >= 0.5f ? 0.f : 1.f;      // every course stands proud at its lower edge
        if (v > top + lap) return (c < 3.f && v <= top + 2.6f) ? dark : (uint8_t)0;       // the ridge cap
        float tv = (thatch ? 6.f : 3.5f) * std::sqrt(1.f + slope * slope);   // thickness, measured square to the slope
        if (v > top - tv) {
            if (thatch) return (noise::hash3i(ix, iy, iz, 4) & 3) == 0 ? Mat::HayDark : (imod(iy, 7) == 0 ? Mat::HayDark : Mat::Thatch);
            int along = (int)std::floor(s) + ((row & 1) ? 4 : 0);
            uint32_t h = noise::hash3i(idiv(along, 8), row, ax ? 1 : 0, pr.seed);
            if (perlin3(ix * 0.04f, iy * 0.04f, iz * 0.04f) > 0.42f && v < H * 0.6f && (noise::hash3i(ix, iy, iz, 3) & 3)) return Mat::Moss;
            if (imod(along, 8) == 0 || (h % 29u) == 0) return dark;
            if (slate) return (h & 7) < 2 ? Mat::SlateDark : ((h & 7) < 4 ? Mat::SlateLight : Mat::Slate);
            return (h & 7) < 3 ? Mat::RoofTileDark : ((h % 43u) == 1 ? Mat::Lichen : Mat::RoofTile);
        }
        int kind = (pr.mat2 >> 1) & 7;
        float e = std::min(s, L - s);
        if (!kind || e < pr.ra || e >= pr.ra + 10.f) return 0;
        if (kind == 5) return masonry(ix, iy, iz, ix + iz);
        if (kind == 6) return planks(iy, ix + iz, 0);
        auto wood = [&]() -> uint8_t { return (noise::hash3i(ix, iy / 9, iz, 5) & 7) == 0 ? Mat::TimberLight : Mat::Timber; };
        if (v > top - tv - 5.f * std::sqrt(1.f + slope * slope) * 0.6f || v < 4.f) return wood();     // rafters along the rake, the tie beam
        int vi = (int)v;
        if (imod(vi, 44) >= 40) return wood();                    // collar beams
        bool win = vi >= 52 && vi < 76 && c < 8.f && top > 96.f;  // a garret window where the gable is tall enough
        if (win) return (c < 1.f || vi == 64) ? Mat::Iron : ((pr.seed & 3) == 0 ? Mat::WindowGlow : Mat::GlassDark);
        if (win ? false : (vi >= 48 && vi < 80 && c >= 8.f && c < 11.f && top > 96.f)) return wood();
        if (c < 2.f) return wood();                               // the king post
        float cm = std::fmod(c, 36.f);
        if (c > 30.f && cm >= 32.f) return wood();                // queen posts
        if (vi < 40 && c > 4.f && std::fabs((36.f - cm) - v * 0.8f) < 1.8f && c < 34.f) return wood();     // struts
        static const uint8_t pl[5] = { 0, Mat::Plaster, Mat::PlasterOchre, Mat::PlasterRed, Mat::PlasterGrey };
        float g = perlin3(ix * 0.035f, iy * 0.06f, iz * 0.035f);
        return g > 0.36f ? plasterGrime(pl[kind]) : pl[kind];
    }
    case P_STAIRS: {
        ivec3 a(pr.a), b(pr.b);
        if (ix < a.x || ix >= b.x || iy < a.y || iy >= b.y || iz < a.z || iz >= b.z) return 0;
        int len = (pr.mat2 < 2) ? b.x - a.x : b.z - a.z;
        int along = pr.mat2 == 0 ? ix - a.x : (pr.mat2 == 1 ? b.x - 1 - ix : (pr.mat2 == 2 ? iz - a.z : b.z - 1 - iz));
        int steps = std::max(1, (b.y - a.y) / 8);
        int run = std::max(1, len / steps);
        int topY = a.y + std::min(steps, along / run + 1) * 8;
        if (iy >= topY) return 0;
        if (pr.mat == 2) return iy == topY - 1 ? ((along % run) == run - 1 ? Mat::DwarfStoneDark : Mat::DwarfStoneLight) : dwarfWall(ix, iy, iz, ix + iz);
        if (pr.mat == 3) return iy >= topY - 2 ? ((along % run) == run - 1 ? Mat::PlankDark : Mat::Plank) : (iy < topY - 10 ? (uint8_t)0 : planks(ix, iz, iy));   // open wooden steps
        if (pr.mat == 1) return iy == topY - 1 ? ((along % run) == run - 1 ? Mat::DungeonStoneDark : Mat::DungeonStoneLight) : dungeonWall(ix, iy, iz, ix + iz);
        if (iy == topY - 1) return (along % run) == run - 1 ? Mat::CastleStoneDark : Mat::CastleStoneLight;   // worn treads
        return masonry(ix, iy, iz, ix + iz);
    }
    case P_BRIDGE: {
        // Stone bridge along x from a.x to b.x, deck top at a.y, half width ra. Three arches on two piers.
        float u = p.x - pr.a.x, L = pr.b.x - pr.a.x, dz = std::fabs(p.z - pr.a.z);
        int top = (int)pr.a.y;
        if (u < 0 || u >= L || dz > pr.ra || iy >= top + 44) return 0;
        if (iy >= top) {                                         // parapets with posts
            if (dz < pr.ra - 8.f) return 0;
            bool post = imod((int)u + 10, 68) < 10;
            if (iy >= top + (post ? 44 : 34)) return 0;
            if (iy == top + (post ? 43 : 33)) return Mat::CastleStoneLight;
            if (post && iy >= top + 40 && dz < pr.ra - 6.f) return 0;
            return masonry(ix, iy, iz, ix);
        }
        if (iy >= top - 12) return iy == top - 1 ? paving(ix, iz) : masonry(ix, iy, iz, ix);
        float S = L / 3.f, s = u - S * std::floor(u / S) - S * 0.5f, R = S * 0.5f - 15.f;
        if (std::fabs(s) >= R) return iy > top - 150 ? masonry(ix, iy, iz, iz) : 0;          // piers and abutments
        float spring = (float)kWaterTop - 8.f;
        float open = spring + ((float)(top - 20) - spring) * std::sqrt(1.f - (s / R) * (s / R));
        if (p.y < open) return 0;
        if (p.y < open + 5.f) return ((int)std::floor((s + R) / 9.f) & 1) ? Mat::CastleStoneLight : Mat::CastleStone;   // voussoirs
        return masonry(ix, iy, iz, ix);
    }
    case P_GRAVE: {
        // Headstone: slab of half width ra and height rb, facing along z when (seed & 1), with a rounded top.
        vec3 d = p - pr.a;
        if (pr.seed & 1) std::swap(d.x, d.z);
        float lean = ((float)((pr.seed >> 4) & 15) - 7.5f) * 0.012f;
        d.z -= d.y * lean;
        if (std::fabs(d.z) > 2.5f || d.y < -6.f) return 0;
        float w = pr.ra, hgt = pr.rb;
        if (((pr.seed >> 8) & 3) == 0) {                         // a cross instead of a slab
            bool stem = std::fabs(d.x) < 2.5f && d.y < hgt, arm = std::fabs(d.x) < w && std::fabs(d.y - hgt * 0.68f) < 2.5f;
            if (!stem && !arm) return 0;
        } else {
            if (std::fabs(d.x) > w || d.y > hgt) return 0;
            if (d.y > hgt - w && d.x * d.x + (d.y - (hgt - w)) * (d.y - (hgt - w)) > w * w) return 0;
            if (std::fabs(d.z) > 1.5f && d.y > 4.f && d.y < hgt - 5.f && std::fabs(d.x) < w - 3.f && ((int)d.y % 5) == 0 && (noise::hash3i(ix, iy, iz, pr.seed) & 3)) return Mat::StoneDark;   // worn inscription
        }
        float n = perlin3(p.x * 0.11f, p.y * 0.11f, p.z * 0.11f + (float)(pr.seed & 63));
        if (n > 0.3f && d.y < hgt * 0.5f) return Mat::Moss;
        if (n < -0.38f) return Mat::Lichen;
        return (noise::hash3i(ix >> 1, iy >> 1, iz >> 1, pr.seed) & 3) == 0 ? Mat::StoneDark : Mat::StoneLight;
    }
    case P_FENCE: {
        // Post-and-rail fence from a to b (ground points): a post every 1.5 m, two rails.
        vec3 ab = pr.b - pr.a;
        float L = std::sqrt(ab.x * ab.x + ab.z * ab.z);
        vec2 dir(ab.x / L, ab.z / L);
        float u = (p.x - pr.a.x) * dir.x + (p.z - pr.a.z) * dir.y, v = std::fabs(-(p.x - pr.a.x) * dir.y + (p.z - pr.a.z) * dir.x);
        if (u < -3.f || u > L + 3.f || v > 3.f) return 0;
        float gy = pr.a.y + ab.y * clamp(u / L, 0.f, 1.f), hy = p.y - gy;
        if (hy < -6.f || hy > 40.f) return 0;
        float pu = u - 60.f * std::floor(u / 60.f + 0.5f);
        if (std::fabs(pu) < 2.5f && v < 2.5f) return hy > 38.f ? Mat::PlankDark : (((int)hy % 11) == 0 ? Mat::BarkDark : Mat::Bark);
        if (v < 1.3f && (std::fabs(hy - 16.f) < 1.8f || std::fabs(hy - 30.f) < 1.8f)) return (noise::hash3i(ix, iy, iz, 8) & 7) == 0 ? Mat::PlankDark : Mat::Plank;
        return 0;
    }
    case P_CAMPFIRE: {
        vec3 d = p - pr.a;
        float r = std::sqrt(d.x * d.x + d.z * d.z);
        if (r > 22.f || d.y < -3.f || d.y > 26.f) return 0;
        float ang = std::atan2(d.z, d.x);
        if (r > 13.f && r < 20.f && d.y < 6.f) {                 // ring of stones
            float k = ang / 6.2832f * 9.f, fk = k - std::floor(k);
            if (fk > 0.12f && d.y < 3.f + 3.f * noise::hashToFloat(noise::hash32((uint32_t)std::floor(k + 20.f) * 97u))) return ((int)std::floor(k + 20.f) & 1) ? Mat::Stone : Mat::StoneDark;
            return 0;
        }
        if (r < 12.f && d.y < 1.5f) return (noise::hash3i(ix, iy, iz, 3) & 3) == 0 ? Mat::Ember : Mat::Black;           // ash and embers
        for (int i = 0; i < 3; ++i) {                            // leaning logs
            float a = i * 2.094f + 0.4f;
            vec3 base(std::cos(a) * 11.f, 1.f, std::sin(a) * 11.f), tip(-std::cos(a) * 2.f, 13.f, -std::sin(a) * 2.f);
            float t = segT(d, base, tip);
            if (length(d - mix(base, tip, t)) < 2.2f) return t > 0.75f ? Mat::Ember : ((noise::hash3i(ix, iy, iz, 5) & 3) == 0 ? Mat::Black : Mat::BarkDark);
        }
        vec3 f = d - vec3(0, 14.f, 0);
        float fl = length(f * vec3(1.f, 0.45f, 1.f)) + 1.5f * perlin3(p.x * 0.4f, p.y * 0.3f, p.z * 0.4f);
        if (fl < 2.2f) return Mat::FlameCore;
        if (fl < 5.f && (noise::hash3i(ix, iy, iz, pr.seed) & 3)) return Mat::Flame;
        return 0;
    }
    case P_LAMP: {
        // Lamp post: a = foot, height rb, the arm points along (seed & 3).
        vec3 d = p - pr.a;
        float H = pr.rb;
        static const vec2 dirs[4] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };
        vec2 ad = dirs[pr.seed & 3];
        float along = d.x * ad.x + d.z * ad.y, side = std::fabs(-d.x * ad.y + d.z * ad.x);
        if (d.y < -4.f || d.y > H + 4.f || std::fabs(along) > 16.f || side > 5.f) return 0;
        if (d.x * d.x + d.z * d.z < 2.3f * 2.3f && d.y < H) return d.y < 8.f ? Mat::StoneDark : (((int)d.y % 13) == 0 ? Mat::BarkDark : Mat::Bark);
        if (side < 1.2f && along >= 0 && along < 12.f && std::fabs(d.y - (H - 3.f)) < 1.2f) return Mat::Iron;       // arm
        if (side < 1.2f && along >= 0 && along < 9.f && std::fabs((d.y - (H - 12.f)) - along) < 1.0f) return Mat::Iron;   // brace
        vec3 l = d - vec3(ad.x * 11.f, H - 12.f, ad.y * 11.f);   // lantern hangs from the arm
        if (std::fabs(l.x) < 0.8f && std::fabs(l.z) < 0.8f && l.y > 4.f && l.y < 9.f) return Mat::Chain;
        if (std::fabs(l.x) > 3.5f || std::fabs(l.z) > 3.5f || l.y < -4.f || l.y > 4.5f) return 0;
        if (l.y > 3.f || l.y < -3.f) return Mat::Iron;
        bool cx = std::fabs(l.x) > 2.5f, cz = std::fabs(l.z) > 2.5f;
        if (cx && cz) return Mat::Iron;
        return (cx || cz) ? Mat::WindowGlow : Mat::FlameCore;
    }
    case P_DISC: {
        // Wheel: centre a, radius ra, half thickness rb, axle along x (mat2 0) or z (mat2 1).
        vec3 d = p - pr.a;
        float ax = pr.mat2 == 0 ? d.x : d.z, u = pr.mat2 == 0 ? d.z : d.x;
        if (std::fabs(ax) > pr.rb) return 0;
        float r = std::sqrt(u * u + d.y * d.y);
        if (r > pr.ra) return 0;
        if (r > pr.ra - 1.5f) return Mat::Iron;                  // tyre
        if (r > pr.ra - 4.5f) return Mat::Plank;
        if (r < 3.f) return Mat::PlankDark;                      // hub
        float k = std::atan2(d.y, u) / 6.2832f * 8.f;
        return std::fabs(k - std::floor(k + 0.5f)) * 6.2832f / 8.f * r < 1.2f ? Mat::Plank : (uint8_t)0;   // spokes
    }
    case P_STALK: {
        // Tall flower spike: stem with bells (foxglove, lupin) up the top half.
        vec3 d = p - pr.a;
        float H = pr.rb;
        if (d.y < 0 || d.y > H || std::fabs(d.x) > 3.f || std::fabs(d.z) > 3.f) return 0;
        float bend = 2.f * (d.y / H) * (d.y / H) * ((pr.seed & 1) ? 1.f : -1.f);
        float dx = d.x - bend, dz = d.z;
        if (std::fabs(dx) < 0.6f && std::fabs(dz) < 0.6f) return d.y > H - 2.f ? pr.mat : (uint8_t)Mat::Grass2;
        if (d.y < H * 0.25f) return (std::fabs(dx) + std::fabs(dz) < 2.6f && ((iy + (int)(pr.seed & 3)) % 4) == 0) ? (uint8_t)Mat::Grass1 : (uint8_t)0;   // leaves
        if (d.y > H * 0.4f && std::fabs(dx) + std::fabs(dz) < 2.2f - (d.y / H - 0.4f) * 1.5f && ((iy + ix + iz) % 3) != 0) return pr.mat;
        return 0;
    }
    case P_WEB: {
        // Cobweb: radial threads and rings in the plane through a with normal b.
        vec3 d = p - pr.a, n = pr.b;
        if (std::fabs(dot(d, n)) > 0.6f) return 0;
        vec3 u = normalize(cross(n, vec3(0, 1, 0))), v = cross(n, u);
        float x = dot(d, u), y = dot(d, v), r = std::sqrt(x * x + y * y);
        if (r > pr.ra) return 0;
        if (r < 1.2f) return Mat::Cobweb;
        float k = std::atan2(y, x) / 6.2832f * 11.f;
        float arc = std::fabs(k - std::floor(k + 0.5f)) * 6.2832f / 11.f * r;
        float ring = r + 0.8f * std::sin(k * 6.2832f) - 4.f * std::floor(r / 4.f + 0.5f);
        if (arc < 0.55f || std::fabs(ring) < 0.5f) return (noise::hash3i(ix, iy, iz, pr.seed) % 6u) == 0 ? (uint8_t)0 : (uint8_t)Mat::Cobweb;
        return 0;
    }
    default: return 0;
    }
}

#include "world/Grand.inl"

uint8_t evalPrim(const Prim& pr, vec3 p, int ix, int iy, int iz) {
    if (pr.type >= P_WALL) return evalStructure(pr, p, ix, iy, iz);
    switch (pr.type) {
    case P_VOID: {
        const float e = p.y < pr.a.y || p.y >= pr.b.y ? -1e3f : voidEdgeAt(pr, ix, iy, iz);
        return e > 0.f ? kAir : e > -4.f ? cavernRock(ix, iy, iz) : (uint8_t)0;
    }
    case P_GRAND: return evalGrand(pr, p, ix, iy, iz);
    case P_COLOSS: return evalColossus(pr, p, ix, iy, iz);
    case P_LEAVES: case P_BUSH: {
        vec3 d = p - pr.a;
        if (pr.rb > 0.f) d.y *= pr.rb;                    // a flattened crown: wide for its depth
        float dist = length(d) / pr.ra;
        if (dist > 1.02f || dist < 0.176f) return 0;      // beyond the widest or inside the narrowest the edge below can be
        float sp = (float)(pr.seed & 1023);
        float edge = 0.72f + 0.30f * perlin3(p.x * 0.03f + sp, p.y * 0.03f, p.z * 0.03f);
        // The crowns of the giants of the deep forest are thin shells: the canopy they shut is seen from below
        // only, and a quarter of the foliage does it.
        const float inner = pr.mat == Mat::Ivy ? 0.76f : 0.42f;
        if (dist > edge || dist < edge * inner) return 0;
        if (pr.mat == Mat::Ivy && d.y < -0.22f * pr.ra) return 0;          // and domes, open underneath
        float thr = pr.mat == Mat::Ivy ? mix(-0.35f, 0.25f, (dist / edge - inner) / (1.f - inner)) : mix(-0.35f, 0.25f, dist / edge);
        float n = perlin3(p.x * 0.16f + sp, p.y * 0.16f, p.z * 0.16f);
        if (n + 0.52f < thr) return 0;                    // the finer noise below cannot lift it over the threshold
        if (n - 0.52f < thr && n + 0.5f * perlin3(p.x * 0.4f, p.y * 0.4f + sp, p.z * 0.4f) < thr) return 0;
        uint32_t h = noise::hash3i(ix, iy, iz, pr.seed);
        if ((h & 7) == 0) return 0;
        // darker inside, lighter on top
        float shade = (d.y / pr.ra) * 0.5f + 0.5f + 0.25f * noise::hashToFloat(h >> 8) + 0.22f * perlin3(p.x * 0.07f, p.y * 0.07f + sp, p.z * 0.07f);
        if (pr.mat2 && ((h >> 4) & 15) < 3) return pr.mat2;
        // some trees carry fruit on the underside of the canopy, some have a few yellowing sprays
        if (pr.type == P_LEAVES && (pr.seed % 3) == 0 && d.y < 0 && dist > edge * 0.8f && ((h >> 12) % 43) == 0) return Mat::Fruit;
        if (pr.type == P_LEAVES && (pr.seed % 5) == 1 && perlin3(p.x * 0.05f + sp, p.y * 0.05f, p.z * 0.05f) > 0.42f && ((h >> 9) & 3) == 0) return Mat::LeafAutumn;
        // the trees of the swamp and of the deep forest are darker than those of the open woods
        if (pr.mat == Mat::Leaf0 && pr.type == P_LEAVES) return shade < 0.5f ? Mat::Needle0 : (shade < 0.88f ? Mat::Leaf0 : Mat::Moss);
        if (pr.mat == Mat::Ivy) return shade < 0.5f ? Mat::Leaf0 : (shade < 0.86f ? Mat::Ivy : Mat::Leaf1);
        return shade < 0.45f ? Mat::Leaf0 : (shade < 0.8f ? Mat::Leaf1 : Mat::Leaf2);
    }
    case P_CONE: {
        float hgt = pr.a.y - pr.b.y;
        float t = (pr.a.y - p.y) / hgt;      // 0 at apex, 1 at base
        if (t < 0.f || t > 1.08f) return 0;
        float rr = pr.ra * std::min(t, 1.f);
        float dx = p.x - pr.b.x, dz = p.z - pr.b.z;
        float d = std::sqrt(dx * dx + dz * dz);
        if (d > rr * 1.1f) return 0;
        float sp = (float)(pr.seed & 1023);
        float wob = 0.85f + 0.25f * perlin3(p.x * 0.05f + sp, p.y * 0.05f, p.z * 0.05f);
        if (d > rr * wob) return 0;
        // hollow-ish skirt: needles concentrated near the outer surface and at layer bottom
        float shell = d / std::max(rr * wob, 1.f);
        float n = perlin3(p.x * 0.22f, p.y * 0.35f + sp, p.z * 0.22f);
        if (d < rr * wob - 10.f || n < mix(0.15f, -0.4f, shell)) return 0;
        uint32_t h = noise::hash3i(ix, iy, iz, pr.seed);
        if ((h & 7) == 0) return 0;
        if (((h >> 10) % 131) == 0 && shell > 0.75f && t > 0.5f) return Mat::BarkDark;      // pine cones
        return (h >> 5) & 1 ? Mat::Needle0 : Mat::Needle1;
    }
    case P_TRUNK: case P_LOG: {
        float t = segT(p, pr.a, pr.b);
        vec3 q = mix(pr.a, pr.b, t);
        float r = mix(pr.ra, pr.rb, t);
        float sp = (float)(pr.seed & 255);
        vec3 dir = normalize(pr.b - pr.a);
        // bark ridges run along the branch axis
        vec3 rel = p - q;
        if (length(rel) - r > std::min(3.0f, r * 0.2f) * 1.05f + (r > 5.f ? 0.95f : 0.f)) return 0;      // further out than the deepest ridge reaches
        float along = dot(p, dir);
        float ridge = perlin3(rel.x * 0.35f + sp, along * 0.05f, rel.z * 0.35f + rel.y * 0.35f);
        float fine = perlin3(rel.x * 0.9f + sp, along * 0.12f, rel.z * 0.9f + rel.y * 0.9f);    // narrow furrows inside the big ridges
        float d = length(rel) - r - ridge * std::min(3.0f, r * 0.2f) - (r > 5.f ? fine * 0.9f : 0.f);
        if (d > 0) return 0;
        if (d < -2.5f) return ((int)(length(rel) * 0.42f + 0.6f * perlin3(p.x * 0.05f, p.y * 0.02f, p.z * 0.05f)) & 1) ? Mat::WoodRing : Mat::Wood;   // annual rings
        if (pr.mat == Mat::Birch) {       // white bark with dark lenticels and scars
            if ((noise::hash3i(ix >> 2, iy, iz >> 2, 3) % 7u) == 0 && (noise::hash3i(ix >> 2, iy >> 2, iz >> 2, 4) & 1)) return Mat::BirchMark;
            return perlin3(p.x * 0.09f + sp, p.y * 0.05f, p.z * 0.09f) > 0.5f ? Mat::BirchMark : Mat::Birch;
        }
        if (pr.type == P_TRUNK && r > 5.f && (pr.seed % 5u) < 2 && d > -1.6f && perlin3(p.x * 0.06f + sp, p.y * 0.035f, p.z * 0.06f) > 0.12f && (noise::hash3i(ix, iy, iz, 43) & 3))
            return Mat::Ivy;                                                         // ivy climbing some trunks
        if (r > 5.f) {
            float knot = perlin3(p.x * 0.085f + sp, p.y * 0.085f, p.z * 0.085f);
            if (knot > 0.60f) return knot > 0.68f ? Mat::Wood : Mat::BarkDark;                  // knots and scars
            if (pr.type == P_TRUNK && knot < -0.52f && rel.x + rel.z > 0 && (noise::hash3i(ix, iy, iz, 41) & 1)) return Mat::Lichen;
        }
        if (pr.type == P_LOG && rel.y > r * 0.35f && perlin3(p.x * 0.1f, p.y * 0.1f, p.z * 0.1f + sp) > -0.1f) return Mat::Moss;
        if (pr.type == P_TRUNK && p.y < pr.a.y + 30 && rel.y >= -1 && perlin3(p.x * 0.15f + sp, p.y * 0.1f, p.z * 0.15f) > 0.25f) return Mat::Moss;
        return (ridge > 0.25f || fine > 0.45f) ? Mat::BarkDark : Mat::Bark;
    }
    case P_ROCK: {
        vec3 q = (p - pr.a) / pr.b;
        float k = length(q);
        float sp = (float)(pr.seed & 255);
        float s = (k - 1.f) * std::min(pr.b.x, std::min(pr.b.y, pr.b.z));
        float big = std::min(1.f, std::min(pr.b.x, std::min(pr.b.y, pr.b.z)) / 16.f);
        if (s > big * 5.f) return 0;
        s += big * (4.f * fbm3(p.x * 0.05f + sp, p.y * 0.05f, p.z * 0.05f, 3) + 0.8f * perlin3(p.x * 0.3f, p.y * 0.3f, p.z * 0.3f));
        if (s > 0) return 0;
        if (pr.mat == Mat::Gold) { uint32_t hg = noise::hash3i(ix, iy, iz, pr.seed); return (hg % 23u) == 0 ? Mat::Gem : ((hg & 3) == 0 ? Mat::GoldDark : Mat::Gold); }   // a heap of coins
        if (std::fabs(perlin3(p.x * 0.045f, p.y * 0.045f + sp, p.z * 0.09f)) < 0.012f && big > 0.6f) return Mat::Limestone;      // quartz vein
        if (pr.mat == Mat::Pebble) return (noise::hash3i(ix, iy, iz, pr.seed) & 3) == 0 ? Mat::StoneDark : Mat::Pebble;
        if (std::fabs(perlin3(p.x * 0.06f + sp, p.y * 0.13f, p.z * 0.06f)) < 0.02f) return Mat::StoneDark;        // cracks
        if (s > -2.5f && q.y > -0.2f && perlin3(p.x * 0.11f, p.y * 0.11f, p.z * 0.11f + sp) > 0.42f) return Mat::Lichen;
        if (q.y > 0.3f && perlin3(p.x * 0.08f, p.y * 0.08f + sp, p.z * 0.08f) > -0.15f && s > -3) return Mat::Moss;
        uint32_t h = noise::hash3i(ix >> 2, iy >> 2, iz >> 2, pr.seed);
        return (h & 3) == 0 ? Mat::StoneDark : ((h & 3) == 1 ? Mat::StoneLight : pr.mat);
    }
    case P_MUSHROOM: case P_GLOWSHROOM: {
        vec3 d = p - pr.a;
        float stemR = std::max(1.0f, pr.ra * 0.3f);
        if (d.y >= 0 && d.y < pr.rb && d.x * d.x + d.z * d.z < stemR * stemR) return pr.type == P_GLOWSHROOM ? Mat::MushStem : Mat::MushStem;
        vec3 c = d - vec3(0, pr.rb, 0);
        float cl = length(c * vec3(1, 1.4f, 1));
        if (cl < pr.ra && c.y >= -pr.ra * 0.1f) {
            if (pr.type == P_GLOWSHROOM) return Mat::GlowShroom;
            if (cl > pr.ra - 1.5f && (noise::hash3i(ix >> 1, iy >> 1, iz >> 1, pr.seed) & 7) == 0) return Mat::MushSpot;
            return Mat::MushCap;
        }
        return 0;
    }
    case P_FERN: {
        vec3 d = p - pr.a;
        float R = pr.ra, H = pr.rb;
        float r = std::sqrt(d.x * d.x + d.z * d.z);
        if (r > R || d.y < -1.f || d.y > H + 1.f) return 0;
        if (r < 1.3f && d.y >= 0 && d.y < H * 0.45f) return Mat::Fern;
        int nf = 6 + (int)(pr.seed & 3);
        float k = (std::atan2(d.z, d.x) + (float)(pr.seed & 255) * 0.02f) / 6.2832f * nf;
        float fk = k - std::floor(k + 0.5f);
        float lateral = std::fabs(fk) * 6.2832f / nf * r;       // distance from the frond's midrib
        float t = r / R;
        float y = H * (1.9f * t - 1.5f * t * t);               // fronds arch up and droop at the tip
        float width = (1.f - t) * 2.4f + 0.5f;
        if (lateral > width || std::fabs(d.y - y) > 0.8f) return 0;
        if (lateral > 0.7f && ((int)r & 1)) return 0;          // separate leaflets
        return lateral < 0.7f ? Mat::Fern : Mat::FernLight;
    }
    case P_BONE: {
        float t = segT(p, pr.a, pr.b);
        if (length(p - mix(pr.a, pr.b, t)) < pr.ra) return Mat::Bone;
        if (length(p - pr.a) < pr.ra * 1.8f || length(p - pr.b) < pr.ra * 1.8f) return Mat::BoneDark;
        return 0;
    }
    case P_SKULL: {
        vec3 d = (p - pr.a) / pr.ra;
        float a = (float)(pr.seed & 255) * 0.0246f, ca = std::cos(a), sa = std::sin(a);
        vec3 q(d.x * ca + d.z * sa, d.y, -d.x * sa + d.z * ca);
        if (length(q * vec3(1.f, 1.1f, 0.9f)) > 1.f || q.y < -0.75f) return 0;
        if (q.z > 0.45f && q.y > -0.1f && q.y < 0.4f && std::fabs(std::fabs(q.x) - 0.38f) < 0.24f) return Mat::Black;   // eye sockets
        if (q.z > 0.7f && q.y <= -0.1f && q.y > -0.45f && std::fabs(q.x) < 0.14f) return Mat::Black;                     // nose
        if (q.y < -0.45f) return ((ix + iz) & 1) ? Mat::BoneDark : Mat::Bone;                                             // teeth
        return (noise::hash3i(ix, iy, iz, pr.seed) % 11) == 0 ? Mat::BoneDark : Mat::Bone;
    }
    case P_SPIKE: {
        float t = segT(p, pr.a, pr.b);
        vec3 q = mix(pr.a, pr.b, t);
        float r = mix(pr.ra, pr.rb, t * t * 0.3f + t * 0.7f);
        float d = length(p - q) - r - 0.7f * perlin3(p.x * 0.3f, p.y * 0.3f, p.z * 0.3f);
        if (d > 0) return 0;
        return ((int)(t * 9.f + perlin3(p.x * 0.2f, p.y * 0.2f, p.z * 0.2f) * 2.f) & 1) ? Mat::Limestone : Mat::LimestoneDark;
    }
    case P_CRYSTAL: {
        vec3 ax = pr.b - pr.a;
        float L = length(ax);
        vec3 dir = ax / L;
        float t = dot(p - pr.a, dir) / L;
        if (t < -0.05f || t > 1.f) return 0;
        vec3 rel = (p - pr.a) - dir * (t * L);
        vec3 u = normalize(cross(dir, std::fabs(dir.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0)));
        vec3 v = cross(dir, u);
        float x = dot(rel, u), y = dot(rel, v);
        // hexagonal cross-section
        float hx = std::max(std::fabs(x) * 0.866f + std::fabs(y) * 0.5f, std::fabs(y));
        float r = pr.ra * (t < 0.72f ? 1.f : (1.f - t) / 0.28f);
        if (hx > r) return 0;
        return hx < r * 0.45f ? Mat::CrystalCore : pr.mat;
    }
    case P_TORCH: {
        vec3 d = p - pr.a;
        if (d.y >= 0 && d.y < 16 && d.x * d.x + d.z * d.z < 1.6f * 1.6f) return Mat::TorchWood;
        if (d.y >= 13 && d.y < 16 && d.x * d.x + d.z * d.z < 2.6f * 2.6f) return Mat::Iron;
        vec3 f = d - vec3(0, 19, 0);
        float fl = length(f * vec3(1, 0.55f, 1));
        if (fl < 1.4f) return Mat::FlameCore;
        if (fl < 2.8f && (noise::hash3i(ix, iy, iz, pr.seed) & 3)) return Mat::Flame;
        return 0;
    }
    default: break;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Column data
// ---------------------------------------------------------------------------
enum Surf : uint8_t { S_GRASS, S_PATH, S_ROCK, S_LITTER, S_MOSSROCK, S_BED, S_SHORE, S_COBBLE, S_MASON, S_LAWN, S_PEAT, S_FLAGS, S_SNOW };
struct Column {
    float h;          // voxels
    uint8_t surf;
    uint8_t blade;    // grass blade height in voxels (0 = none)
    uint8_t flower;   // flower material on blade tip (0 = none)
    uint8_t dry;
    uint8_t water;    // 0 = none, else 1 + flow direction (45 degree steps)
    uint8_t kind;     // 0 grass, 1 reeds, 2 still water that may carry lily pads, 3 heather, 4 marsh grass
    int16_t wtop;     // voxels: the level of the water of a brook here (0 = the one level of all other water)
};

// The columns of one tile of the land (a region and a margin of one brick), and the primitives of the whole land
// binned by coarse cell.
struct Gen {
    VoxelWorld* world;
    ivec3 dim;                            // the whole land, voxels
    ivec2 o{0}, n{0};                     // the tile: first voxel column and size (multiples of 8)
    std::vector<Column> cols;
    std::vector<float> bMin, bMax, bMin3; // per brick column: min surface, max top incl. blades, 3x3 min (voxels)
    std::unordered_map<int, std::vector<int>> cellPrims, cellCave;  // per coarse cell (world cell index)
    int bcx, bcz;

    const Column& col(int x, int z) const { return cols[(size_t)(z - o.y) * n.x + (x - o.x)]; }
    size_t bi(int bx, int bz) const { return (size_t)(bz - (o.y >> 3)) * bcx + (bx - (o.x >> 3)); }
    const std::vector<int>& prims(int ci) const { static const std::vector<int> none; auto it = cellPrims.find(ci); return it == cellPrims.end() ? none : it->second; }
    const std::vector<int>& caves(int ci) const { static const std::vector<int> none; auto it = cellCave.find(ci); return it == cellCave.end() ? none : it->second; }
};

uint8_t strata(int x, int y, int z) {
    float yy = y + 40.f * perlin2(x * 0.004f, z * 0.004f) + 5.f * perlin3(x * 0.03f, y * 0.03f, z * 0.03f);
    int band = (int)std::floor(yy / 23.f);
    uint32_t h = noise::hash32((uint32_t)band * 7919u);
    uint8_t mats[4] = { Mat::Stone, Mat::StoneDark, Mat::StoneLight, Mat::Stone };
    uint8_t m = mats[h & 3];
    if ((noise::hash3i(x >> 1, y >> 1, z >> 1) & 31) == 0) m = Mat::StoneDark;
    // thin cracks and lichen patches so rock faces are not flat
    float cr = perlin3(x * 0.045f, y * 0.11f, z * 0.045f);
    if (std::fabs(cr) < 0.022f) m = Mat::StoneDark;
    else if (cr > 0.5f && (noise::hash3i(x, y, z, 17) & 3) == 0) m = Mat::Moss;
    else if (cr < -0.48f && (noise::hash3i(x, y, z, 19) & 1) == 0) m = Mat::Lichen;
    return m;
}

uint8_t terrainMat(const Gen& g, int x, int y, int z, const Column& c) {
    float d = c.h - (float)y;
    if (c.surf == S_ROCK) return strata(x, y, z);
    if (c.surf == S_MASON) return masonry(x, y, z, x + z);
    if (c.surf == S_COBBLE && d < 3.f) return cobble(x, z);
    if (c.surf == S_BED && d < 4.f) {
        uint32_t hb = noise::hash3i(x, y, z, 55);
        float n = perlin2(x * 0.05f, z * 0.05f);
        if (n > 0.3f) return (hb & 3) == 0 ? Mat::Pebble : Mat::Gravel;
        if (n < -0.3f) return (hb & 7) == 0 ? Mat::DirtDark : Mat::Mud;
        return (hb & 7) == 0 ? Mat::Pebble : ((hb & 7) < 3 ? Mat::Mud : Mat::Sand);
    }
    if (c.surf == S_SHORE && d < 3.f) {
        uint32_t hb = noise::hash3i(x, y, z, 56);
        return (hb & 15) == 0 ? Mat::Pebble : ((hb & 3) == 0 ? Mat::Mud : Mat::Sand);
    }
    if (c.surf == S_PEAT && d < 5.f) {
        uint32_t hb = noise::hash3i(x, y, z, 57);
        return (hb & 7) == 0 ? Mat::Mud : ((hb & 7) == 1 ? Mat::DirtDark : Mat::Peat);
    }
    if (c.surf == S_FLAGS && d < 3.f) {                         // worn flagstones with grass in the joints
        if (imod(z, 16) == 0 || imod(x + (idiv(z, 16) & 1) * 9, 19) == 0) return (noise::hash3i(x, 0, z, 3) & 3) == 0 ? Mat::Moss : Mat::Soil;
        uint32_t hb = noise::hash3i(idiv(x + (idiv(z, 16) & 1) * 9, 19), 1, idiv(z, 16), 44);
        return (hb & 3) == 0 ? Mat::StandingStoneDark : ((hb & 3) == 1 ? Mat::CastleStone : Mat::StandingStone);
    }
    if (c.surf == S_SNOW) return d < 3.5f ? (uint8_t)Mat::Snow : strata(x, y, z);
    if (c.surf == S_MOSSROCK) return d < 2.5f ? ((noise::hash3i(x, y, z, 3) & 7) == 0 ? Mat::Soil : Mat::Moss) : strata(x, y, z);
    uint32_t h = noise::hash3i(x, y, z, 77);
    if (d < 2.f) {
        switch (c.surf) {
            case S_PATH: {
                if ((h & 7) == 0) return Mat::Gravel;
                if ((h & 63) == 1) return Mat::Pebble;
                // darker, damp earth in the wheel ruts and hollows
                float rut = perlin2(x * 0.06f, z * 0.06f);
                if (rut > 0.5f) return (h & 3) == 0 ? Mat::DirtDark : Mat::Mud;       // muddy hollows
                return rut > 0.28f ? Mat::Clay : Mat::Path;
            }
            case S_LITTER: {
                int k = h & 15;
                if (k < 4) return Mat::Soil;
                if (k < 7) return Mat::DirtDark;
                if (k < 10) return Mat::LeafLitter;
                if (k == 10) return Mat::Gravel;
                return Mat::Litter;
            }
            default: return (h & 15) == 0 ? Mat::Moss : ((h & 255) == 1 ? Mat::Pebble : ((h & 31) == 2 ? Mat::DirtDark : Mat::Soil));
        }
    }
    float dirtDepth = 22.f + 10.f * perlin2(x * 0.02f, z * 0.02f);
    if (d < dirtDepth) return (h & 3) == 0 ? Mat::DirtDark : Mat::Dirt;
    return strata(x, y, z);
}

uint8_t caveWallMat(int x, int y, int z, float sdf, float gy, vec3 pm) {
    uint32_t h = noise::hash3i(x, y, z, 99);
    float entranceDist = length(vec2(pm.x, pm.z) - mouthNear(vec2(pm.x, pm.z)));
    if (gy < -0.55f) {   // floor
        if (entranceDist < 9.f && perlin3(x * 0.03f, y * 0.03f, z * 0.03f) > -0.1f) return Mat::Moss;
        float n = perlin3(x * 0.05f, y * 0.05f, z * 0.05f);
        if (n > 0.38f) return (h & 3) == 0 ? Mat::CaveRockDark : Mat::CaveWet;
        return (h & 3) == 0 ? Mat::Gravel : Mat::CaveRock;
    }
    if (gy > 0.6f) return perlin3(x * 0.07f, y * 0.07f, z * 0.07f) > 0.42f ? Mat::LimestoneDark : Mat::CaveRockDark;
    if (entranceDist < 6.f && perlin3(x * 0.04f, y * 0.04f, z * 0.04f) > 0.15f) return Mat::Moss;
    if (std::fabs(perlin3(x * 0.031f, y * 0.031f, z * 0.031f)) < 0.018f && perlin3(x * 0.009f + 7.f, y * 0.009f, z * 0.009f) > 0.12f)
        return (h & 3) == 0 ? Mat::CaveRockDark : Mat::Ore;      // thin ore veins in some walls
    float band = y + 26.f * perlin3(x * 0.012f, y * 0.012f, z * 0.012f) + 6.f * perlin3(x * 0.06f, y * 0.06f, z * 0.06f);
    int bi = (int)std::floor(band / 13.f);
    return (noise::hash32((uint32_t)bi * 31u) % 3) == 0 ? Mat::CaveRockDark : Mat::CaveRock;
}

// Lily pads float on the still water of the moat, a few of them in flower.
uint8_t lilyAt(int x, int z) {
    if (perlin2(x * 0.012f, z * 0.012f) < 0.12f) return 0;
    int cx = idiv(x, 18), cz = idiv(z, 18);
    uint32_t h = noise::hash3i(cx, 0, cz, 515);
    if (h & 1) return 0;
    int px = cx * 18 + 5 + (int)((h >> 4) % 8u), pz = cz * 18 + 5 + (int)((h >> 8) % 8u), r = 3 + (int)((h >> 12) % 3u);
    int dx = x - px, dz = z - pz;
    if (dx * dx + dz * dz > r * r) return 0;
    if (dx > 0 && dz == 0) return 0;                             // the notch in the pad
    return ((h >> 16) % 5u) == 0 && dx * dx + dz * dz <= 1 ? Mat::LilyFlower : Mat::LilyPad;
}

// Generates one brick. Returns true if any voxel is non-air. out[512].
inline bool reaches(const Prim& p, vec3 lo, vec3 hi);
// A plain block or a plain hollow around the whole box lo..hi: nothing built before it is left there.
inline bool coversWhole(const Prim& p, vec3 lo, vec3 hi) {
    if (!(p.a.x <= lo.x && p.a.y <= lo.y && p.a.z <= lo.z && p.b.x >= hi.x && p.b.y >= hi.y && p.b.z >= hi.z)) return false;
    return (p.type == P_AIR && p.mat2 == 0) || (p.type == P_BOXM && (p.mat2 == BS_DWARF || p.mat2 == BS_DWFLOOR));
}
void genBrick(const Gen& g, ivec3 bo, const std::vector<int>& prims, const std::vector<int>& caves, uint8_t* out, uint8_t* base = nullptr) {
    memset(out, 0, 512);
    // ---- cave lattice (3x3x3 samples at 4 voxel spacing) ----
    float lat[3][3][3];
    bool hasCave = false, caveFar = true;
    if (!caves.empty()) {
        float mn = 1e9f;
        for (int k = 0; k < 3; ++k) for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) {
            lat[k][j][i] = caveSdf(vec3(bo) + vec3(i * 4, j * 4, k * 4), caves);
            mn = std::min(mn, lat[k][j][i]);
        }
        hasCave = mn < 6.f;
        caveFar = mn > 30.f;
    }
    // ---- prims overlapping this brick ----
    int local[64]; int nl = 0;
    vec3 bmin(bo), bmax = vec3(bo) + vec3(8);
    for (int pi : prims) {
        const Prim& p = gPrims[pi];
        if (p.bmax.x < bmin.x || p.bmin.x > bmax.x || p.bmax.y < bmin.y || p.bmin.y > bmax.y || p.bmax.z < bmin.z || p.bmin.z > bmax.z) continue;
        if (!reaches(p, bmin, bmax)) continue;
        if (coversWhole(p, bmin, bmax)) nl = 0;      // what was built before it no longer shows here
        if (nl < 64) local[nl++] = pi;
    }
    // Deep inside a cave: nothing but air.
    if (nl == 0 && !caves.empty()) {
        float mx = -1e9f;
        for (int k = 0; k < 27; ++k) mx = std::max(mx, (&lat[0][0][0])[k]);
        if (mx < -5.f) { if (base) memset(base, 0, 512); return; }
    }
    // Buried brick whose neighbours are all solid too: never visible, store as uniform.
    if (nl == 0 && caveFar && (float)(bo.y + 16) <= g.bMin3[g.bi(bo.x >> 3, bo.z >> 3)]) {
        memset(out, strata(bo.x, bo.y, bo.z), 512);
        if (base) memcpy(base, out, 512);
        return;
    }

    // Far under the ground the rock's layers are worked out only for the voxels that no wall, floor or hall takes.
    const uint8_t kLater = 254;
    const bool deepDown = nl && (float)(bo.y + 16) < g.bMin[g.bi(bo.x >> 3, bo.z >> 3)] - 80.f;
    for (int z = 0; z < 8; ++z) for (int x = 0; x < 8; ++x) {
        int wx = bo.x + x, wz = bo.z + z;
        const Column& c = g.col(wx, wz);
        int yTop = (int)std::ceil(c.h);
        for (int y = 0; y < 8; ++y) {
            int wy = bo.y + y;
            uint8_t m = 0;
            if (deepDown) m = kLater;
            else if ((float)wy < c.h) m = terrainMat(g, wx, wy, wz, c);
            else if (c.blade && wy >= yTop && wy < yTop + c.blade) {
                int k = wy - yTop;
                if (c.kind == 1) m = (c.flower && k >= c.blade - 5 && k < c.blade - 1) ? (uint8_t)Mat::ReedHead : (uint8_t)Mat::Reed;
                else if (c.kind == 3) m = k < 2 ? (uint8_t)Mat::Grass0 : (((wx + wz + k) & 3) == 0 ? (uint8_t)Mat::HeatherDark : (uint8_t)Mat::Heather);
                else if (c.kind == 4) m = k >= c.blade - 2 ? (uint8_t)Mat::GrassDry : (uint8_t)Mat::MarshGrass;
                else if (c.flower && k >= c.blade - 2) m = c.flower;
                else {
                    float f = (float)k / c.blade;
                    m = f < 0.25f ? Mat::Grass0 : (f < 0.5f ? Mat::Grass1 : (f < 0.8f ? Mat::Grass2 : Mat::Grass3));
                    if (c.dry && f > 0.4f) m = Mat::GrassDry;
                }
            }
            else if (c.water) {
                const int top = c.wtop ? c.wtop : kWaterTop;
                if (wy < top) m = (uint8_t)(Mat::Water0 + c.water - 1);
                else if (wy == top && c.kind == 2) m = lilyAt(wx, wz);
            }
            if (hasCave) {
                float fx = (x + 0.5f) / 4.f, fy = (y + 0.5f) / 4.f, fz = (z + 0.5f) / 4.f;
                int ix = std::min((int)fx, 1), iy = std::min((int)fy, 1), iz = std::min((int)fz, 1);
                float tx = fx - ix, ty = fy - iy, tz = fz - iz;
                auto L = [&](int a, int b, int cc) { return lat[iz + cc][iy + b][ix + a]; };
                float c00 = mix(L(0,0,0), L(1,0,0), tx), c10 = mix(L(0,1,0), L(1,1,0), tx);
                float c01 = mix(L(0,0,1), L(1,0,1), tx), c11 = mix(L(0,1,1), L(1,1,1), tx);
                float s = mix(mix(c00, c10, ty), mix(c01, c11, ty), tz);
                s += 1.4f * perlin3(wx * 0.17f, wy * 0.17f, wz * 0.17f) + 2.2f * perlin3(wx * 0.06f, wy * 0.09f, wz * 0.06f);
                if (s < 0) m = 0;
                else if (m && s < 3.f && (float)wy < c.h - 2.f) {
                    float gy = ((mix(c10, c11, tz) - mix(c00, c01, tz))) / 4.f;
                    m = caveWallMat(wx, wy, wz, s, gy, vec3(wx, wy, wz) / VPM);
                }
            }
            const uint8_t was = m;
            if (nl) {
                vec3 p(wx + 0.5f, wy + 0.5f, wz + 0.5f);
                for (int i = 0; i < nl; ++i) {
                    uint8_t pm = evalPrim(gPrims[local[i]], p, wx, wy, wz);
                    if (pm) m = pm == kAir ? (uint8_t)0 : pm;
                }
            }
            if (m == kLater) m = strata(wx, wy, wz);
            if (base) base[x + y * 8 + z * 64] = was != kLater ? was : m ? m : (uint8_t)Mat::Stone;
            out[x + y * 8 + z * 64] = m;
        }
    }
}

// ---------------------------------------------------------------------------
// Fine bricks: built structures at half the voxel size (1.25 cm).
// The brick is evaluated again at 16x16x16 points wherever its surface runs, so round towers, arches, roofs
// and beams follow their true shape; mortar joints are recessed and hard edges chamfered by one fine voxel.
// `out` (the 2.5 cm brick from genBrick) is corrected so that a voxel is set exactly when one of its parts is.
// Returns false when the brick has no detail below 2.5 cm.
// ---------------------------------------------------------------------------
bool genFine(ivec3 bo, const std::vector<int>& prims, const uint8_t* base, uint8_t* out, uint32_t* bits) {
    int local[64]; int nl = 0; bool anyStruct = false;
    vec3 bmin = vec3(bo) - vec3(1), bmax = vec3(bo) + vec3(9);
    for (int pi : prims) {
        const Prim& p = gPrims[pi];
        if (p.bmax.x < bmin.x || p.bmin.x > bmax.x || p.bmax.y < bmin.y || p.bmin.y > bmax.y || p.bmax.z < bmin.z || p.bmin.z > bmax.z) continue;
        if (!reaches(p, bmin, bmax)) continue;
        if (coversWhole(p, bmin, bmax)) { nl = 0; anyStruct = false; }
        if (nl < 64) { local[nl++] = pi; anyStruct |= p.type >= P_WALL; }
    }
    if (!anyStruct) return false;
    // 10x10x10 voxels: the brick and one voxel around it. Outside the brick the ground is taken from the nearest voxel inside.
    const int N = 10, F = 20;
    static thread_local std::vector<uint8_t> cs(N * N * N), fm(F * F * F), fs(F * F * F);
    auto ci = [](int x, int y, int z) { return (x + 1) + N * ((y + 1) + N * (z + 1)); };
    auto fi = [](int x, int y, int z) { return (x + 2) + F * ((y + 2) + F * (z + 2)); };
    auto baseAt = [&](int x, int y, int z) { return base[clamp(x, 0, 7) + clamp(y, 0, 7) * 8 + clamp(z, 0, 7) * 64]; };
    auto composite = [&](int x, int y, int z, vec3 p, bool& fromStruct) -> uint8_t {
        uint8_t m = baseAt(x, y, z);
        int wx = bo.x + x, wy = bo.y + y, wz = bo.z + z;
        vec3 pc(wx + 0.5f, wy + 0.5f, wz + 0.5f);
        fromStruct = false;
        for (int i = 0; i < nl; ++i) {
            const Prim& pr = gPrims[local[i]];
            bool st = pr.type >= P_WALL;
            uint8_t pm = evalPrim(pr, st ? p : pc, wx, wy, wz);
            if (pm) { m = pm == kAir ? (uint8_t)0 : pm; fromStruct = st && pm != kAir; }
        }
        return m;
    };
    bool mixed = false;
    for (int z = -1; z < 9; ++z) for (int y = -1; y < 9; ++y) for (int x = -1; x < 9; ++x) {
        uint8_t m;
        if ((unsigned)x < 8u && (unsigned)y < 8u && (unsigned)z < 8u) m = out[x + y * 8 + z * 64];
        else { bool st; m = composite(x, y, z, vec3(bo) + vec3(x + 0.5f, y + 0.5f, z + 0.5f), st); }
        cs[ci(x, y, z)] = m;
    }
    uint8_t first = cs[0] != 0;
    for (int i = 1; i < N * N * N && !mixed; ++i) mixed = (cs[i] != 0) != first;
    if (!mixed) return false;
    // fine samples wherever the surface is within a voxel
    for (int z = -1; z < 9; ++z) for (int y = -1; y < 9; ++y) for (int x = -1; x < 9; ++x) {
        bool s0 = cs[ci(x, y, z)] != 0, uniform = true;
        for (int dz = -1; dz <= 1 && uniform; ++dz) for (int dy = -1; dy <= 1 && uniform; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            int nx = clamp(x + dx, -1, 8), ny = clamp(y + dy, -1, 8), nz = clamp(z + dz, -1, 8);
            if ((cs[ci(nx, ny, nz)] != 0) != s0) { uniform = false; break; }
        }
        for (int k = 0; k < 8; ++k) {
            int fx = x * 2 + (k & 1), fy = y * 2 + ((k >> 1) & 1), fz = z * 2 + (k >> 2);
            uint8_t m = cs[ci(x, y, z)]; bool st = false;
            if (!uniform) m = composite(x, y, z, vec3(bo) + vec3(fx * 0.5f + 0.25f, fy * 0.5f + 0.25f, fz * 0.5f + 0.25f), st);
            fm[fi(fx, fy, fz)] = m; fs[fi(fx, fy, fz)] = st;
        }
    }
    auto solid = [&](int x, int y, int z) { return fm[fi(x, y, z)] != 0; };
    memset(bits, 0, VoxelWorld::FINE_WORDS * 4);
    bool need = false;
    for (int z = 0; z < 8; ++z) for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
        int n = 0; uint8_t mat = 0;
        for (int k = 0; k < 8; ++k) {
            int fx = x * 2 + (k & 1), fy = y * 2 + ((k >> 1) & 1), fz = z * 2 + (k >> 2);
            uint8_t m = fm[fi(fx, fy, fz)];
            if (!m) continue;
            if (fs[fi(fx, fy, fz)]) {
                bool open = !solid(fx - 1, fy, fz) || !solid(fx + 1, fy, fz) || !solid(fx, fy - 1, fz) || !solid(fx, fy + 1, fz) || !solid(fx, fy, fz - 1) || !solid(fx, fy, fz + 1);
                if (open && (m == Mat::Mortar || m == Mat::DungeonMortar)) continue;        // recessed joint
                if (open) {                                                                 // chamfer: exposed on two axes of a thick solid
                    int axes = 0;
                    static const int D[3][3] = { {1,0,0}, {0,1,0}, {0,0,1} };
                    for (int a = 0; a < 3; ++a) {
                        int dx = D[a][0], dy = D[a][1], dz = D[a][2];
                        bool neg = solid(fx - dx, fy - dy, fz - dz), pos = solid(fx + dx, fy + dy, fz + dz);
                        if (!neg && pos && solid(fx + 2 * dx, fy + 2 * dy, fz + 2 * dz)) ++axes;
                        else if (!pos && neg && solid(fx - 2 * dx, fy - 2 * dy, fz - 2 * dz)) ++axes;
                    }
                    if (axes >= 2) continue;
                }
            }
            int i = fx + fy * 16 + fz * 256;
            bits[i >> 5] |= 1u << (i & 31);
            ++n; if (!mat) mat = m;
        }
        uint8_t& o = out[x + y * 8 + z * 64];
        if (n == 0) o = 0; else if (!o) o = mat;
        if (n > 0 && n < 8) need = true;
    }
    return need;
}

const vec3 kTorchLight(3.2f, 1.5f, 0.45f), kLampLight(2.4f, 1.5f, 0.6f);

void makeTree(noise::Rng& rng, float x, float z, float h, bool pine, uint8_t blossom = 0) {
    uint32_t s = rng.next();
    vec3 base = vec3(x, h - 0.4f, z) * VPM;
    if (!pine) {
        float H = rng.range(4.5f, 6.5f) * VPM, r0 = rng.range(0.32f, 0.48f) * VPM;
        vec3 lean(rng.range(-0.4f, 0.4f) * VPM, 0, rng.range(-0.4f, 0.4f) * VPM);
        vec3 mid = base + vec3(0, H * 0.5f, 0) + lean * 0.4f;
        vec3 top = base + vec3(0, H, 0) + lean;
        addPrim(P_TRUNK, base, mid, r0, r0 * 0.78f, Mat::Bark, 0, s);
        addPrim(P_TRUNK, mid, top, r0 * 0.78f, r0 * 0.5f, Mat::Bark, 0, s + 1);
        int nr = rng.irange(4, 6);
        for (int i = 0; i < nr; ++i) {
            float a = (i + rng.f() * 0.5f) / nr * 6.2832f;
            vec3 dir(std::cos(a), -0.55f, std::sin(a));
            vec3 start = base + vec3(0, 0.45f * VPM, 0);
            addPrim(P_TRUNK, start, start + dir * rng.range(1.0f, 1.6f) * VPM, r0 * 0.45f, 0.05f * VPM, Mat::Bark, 0, s + 10 + i);
        }
        uint8_t tint = rng.f() < 0.2f ? Mat::LeafAutumn : 0;
        if (blossom) tint = blossom;
        int nb = rng.irange(3, 5);
        for (int i = 0; i < nb; ++i) {
            float a = rng.f() * 6.2832f, pitch = rng.range(0.45f, 0.95f);
            float len = rng.range(1.6f, 2.8f) * VPM;
            vec3 st = base + vec3(0, H * rng.range(0.55f, 0.9f), 0) + lean * 0.7f;
            vec3 dir = normalize(vec3(std::cos(a), pitch, std::sin(a)));
            vec3 en = st + dir * len;
            addPrim(P_TRUNK, st, en, r0 * 0.38f, 0.06f * VPM, Mat::Bark, 0, s + 20 + i);
            addPrim(P_LEAVES, en + vec3(0, 0.3f * VPM, 0), vec3(0), rng.range(1.3f, 1.9f) * VPM, 0, Mat::Leaf1, tint, s + 40 + i);
        }
        addPrim(P_LEAVES, top + vec3(0, 0.6f * VPM, 0), vec3(0), rng.range(1.9f, 2.4f) * VPM, 0, Mat::Leaf1, tint, s + 60);
        int stubs = rng.irange(1, 3);                       // broken-off branch stubs on the trunk
        for (int i = 0; i < stubs; ++i) {
            float a = rng.f() * 6.2832f;
            vec3 st = base + vec3(0, H * rng.range(0.22f, 0.5f), 0) + lean * 0.2f;
            vec3 dir = normalize(vec3(std::cos(a), 0.45f, std::sin(a)));
            addPrim(P_TRUNK, st, st + dir * (r0 + rng.range(0.12f, 0.3f) * VPM), r0 * 0.24f, r0 * 0.16f, Mat::Bark, 0, s + 80 + i);
        }
    } else {
        float H = rng.range(8.f, 11.f) * VPM, r0 = rng.range(0.28f, 0.38f) * VPM;
        vec3 top = base + vec3(0, H, 0);
        addPrim(P_TRUNK, base, top, r0, 0.06f * VPM, Mat::Bark, 0, s);
        for (int i = 0; i < 3; ++i) {
            float a = (i + rng.f() * 0.5f) / 3 * 6.2832f;
            vec3 st = base + vec3(0, 0.3f * VPM, 0);
            addPrim(P_TRUNK, st, st + vec3(std::cos(a), -0.6f, std::sin(a)) * 1.0f * VPM, r0 * 0.4f, 0.04f * VPM, Mat::Bark, 0, s + 5 + i);
        }
        int layers = rng.irange(5, 7);
        float y0 = 2.2f * VPM;
        for (int i = 0; i < layers; ++i) {
            float f = (float)i / layers;
            float yb = mix(y0, H * 0.92f, f);
            float lh = (H - y0) / layers * 1.7f;
            float rad = (std::pow(1.f - f, 0.9f) * 1.7f + 0.45f) * VPM;
            addPrim(P_CONE, base + vec3(0, yb + lh, 0), base + vec3(0, yb, 0), rad, 0, Mat::Needle0, 0, s + 30 + i);
        }
    }
}

// Areas that stay free of trees and clutter: castle and moat, water, roads, paddock, graveyard, the camp.
// pathM = margin kept along the roads (defaults to m).
bool keepClear(float x, float z, float m, float pathM = -1.f) {
    vec2 p(x, z);
    if (length((p - gPlan.abbeyNear(p)) / vec2(1.25f, 1.f)) < 9.5f + m) return true;
    if (length(p - kCircle) < 6.5f + m) return true;
    if (gPlan.waterNear(x, z)) {
        if (gPlan.coast(x, z) < 12.f + m) return true;             // the beach and the sea
        if (lakeDist(x, z) < 1.5f + m) return true;
        if (castleBox(x, z) < 8.5f + m) return true;
        if (channelAt(x, z).d < 3.8f + m) return true;
    }
    vec2 q = abs(p - gPlan.paddock);
    if (q.x < 7.f + m && q.y < 7.5f + m) return true;
    q = abs(p - gPlan.graveyard);
    if (q.x < 7.f + m && q.y < 8.f + m) return true;
    if (length(p - (kSpawn + vec2(1.9f, -1.6f))) < 3.2f + 0.5f * m) return true;
    if (gPlan.towerDist(p) < 9.5f + m) return true;
    if (gPlan.townBox(x, z) < 3.5f + m) return true;
    if (gPoiNx && poiNear(x, z, m)) return true;
    for (const worldgen::CitySite& ct : gPlan.cities) { vec2 uv = ct.toCity(p); if (uv.x > -26.f - m && uv.x < 8.f && std::fabs(uv.y) < 12.f + m) return true; }
    return distToPath(p) < 1.6f + (pathM < 0 ? m : pathM);
}

// B_DEEP: the deep forest, old trees standing close under a shut canopy. B_SWAMP: standing water, peat and reeds.
enum Biome { B_FOREST, B_MEADOW, B_MOOR, B_DEEP, B_SWAMP };
inline Biome biomeAt(float x, float z, float* forestOut = nullptr) {
    if (!gPlan.swamps.empty() && gPlan.swampIn(x, z) > 0.f) { if (forestOut) *forestOut = -1.f; return B_SWAMP; }
    float f = gPlan.forest(x, z);
    if (forestOut) *forestOut = f;
    if (f > 0 && !gPlan.deepwoods.empty() && gPlan.deepIn(x, z) > 10.f) return B_DEEP;
    if (f > 0) return B_FOREST;
    return gPlan.moor(x, z) > 0 ? B_MOOR : B_MEADOW;
}
inline float torAmount(float x, float z) { return gPlan.torAmount(x, z); }

void makeBirch(noise::Rng& rng, float x, float z, float h) {
    uint32_t s = rng.next();
    vec3 base = vec3(x, h - 0.3f, z) * VPM;
    float H = rng.range(5.5f, 8.f) * VPM, r0 = rng.range(0.16f, 0.24f) * VPM;
    vec3 lean(rng.range(-0.5f, 0.5f) * VPM, 0, rng.range(-0.5f, 0.5f) * VPM);
    vec3 mid = base + vec3(0, H * 0.55f, 0) + lean * 0.5f, top = base + vec3(0, H, 0) + lean;
    addPrim(P_TRUNK, base, mid, r0, r0 * 0.7f, Mat::Birch, 0, s);
    addPrim(P_TRUNK, mid, top, r0 * 0.7f, r0 * 0.3f, Mat::Birch, 0, s + 1);
    int nb = rng.irange(5, 8);
    for (int i = 0; i < nb; ++i) {
        float a = rng.f() * 6.2832f, f = rng.range(0.5f, 0.98f);
        vec3 st = base + vec3(0, H * f, 0) + lean * f;
        vec3 en = st + normalize(vec3(std::cos(a), rng.range(0.2f, 0.7f), std::sin(a))) * rng.range(0.8f, 1.6f) * VPM;
        addPrim(P_TRUNK, st, en, r0 * 0.3f, 0.04f * VPM, Mat::Birch, 0, s + 20 + i);
        addPrim(P_LEAVES, en - vec3(0, 0.15f * VPM, 0), vec3(0), rng.range(0.8f, 1.25f) * VPM, 0, Mat::Leaf2, (s & 3) == 0 ? Mat::LeafAutumn : 0, s + 40 + i);
    }
    addPrim(P_LEAVES, top, vec3(0), rng.range(0.9f, 1.3f) * VPM, 0, Mat::Leaf2, 0, s + 60);
}

void makeDeadTree(noise::Rng& rng, float x, float z, float h) {
    uint32_t s = rng.next();
    vec3 base = vec3(x, h - 0.3f, z) * VPM;
    float H = rng.range(3.5f, 5.f) * VPM, r0 = rng.range(0.26f, 0.36f) * VPM;
    vec3 top = base + vec3(rng.range(-0.4f, 0.4f) * VPM, H, rng.range(-0.4f, 0.4f) * VPM);
    addPrim(P_TRUNK, base, top, r0, r0 * 0.4f, Mat::BarkDark, 0, s);
    for (int i = 0; i < 6; ++i) {
        float a = rng.f() * 6.2832f, f = rng.range(0.45f, 1.f);
        vec3 st = mix(base, top, f);
        vec3 mid = st + normalize(vec3(std::cos(a), rng.range(0.3f, 0.9f), std::sin(a))) * rng.range(0.7f, 1.3f) * VPM;
        addPrim(P_TRUNK, st, mid, r0 * 0.3f, r0 * 0.16f, Mat::BarkDark, 0, s + 3 + i);
        addPrim(P_TRUNK, mid, mid + vec3(std::cos(a + 0.9f) * 0.5f, 0.55f, std::sin(a + 0.9f) * 0.5f) * VPM, r0 * 0.16f, 1.f, Mat::BarkDark, 0, s + 13 + i);
    }
}

// A tree of the deep forest: twice the height of the trees of the open woods, with a trunk a man cannot reach
// round. Its crown begins high up, so the forest floor lies open and dim between the trunks.
void makeGiant(noise::Rng& rng, float x, float z, float h, bool pine) {
    uint32_t s = rng.next();
    vec3 base = vec3(x, h - 0.5f, z) * VPM;
    if (!pine) {
        float H = rng.range(10.f, 14.f) * VPM, r0 = rng.range(0.5f, 0.8f) * VPM;
        vec3 lean(rng.range(-0.7f, 0.7f) * VPM, 0, rng.range(-0.7f, 0.7f) * VPM);
        vec3 m1 = base + vec3(0, H * 0.34f, 0) + lean * 0.25f, m2 = base + vec3(0, H * 0.68f, 0) + lean * 0.6f, top = base + vec3(0, H, 0) + lean;
        addPrim(P_TRUNK, base, m1, r0, r0 * 0.8f, Mat::Bark, 0, s);
        addPrim(P_TRUNK, m1, m2, r0 * 0.8f, r0 * 0.62f, Mat::Bark, 0, s + 1);
        addPrim(P_TRUNK, m2, top, r0 * 0.62f, r0 * 0.36f, Mat::Bark, 0, s + 2);
        int nr = rng.irange(5, 7);                           // great roots
        for (int i = 0; i < nr; ++i) {
            float a = (i + rng.f() * 0.5f) / nr * 6.2832f;
            vec3 start = base + vec3(0, rng.range(0.7f, 1.1f) * VPM, 0);
            addPrim(P_TRUNK, start, start + vec3(std::cos(a), -0.5f, std::sin(a)) * rng.range(1.7f, 2.6f) * VPM, r0 * 0.5f, 0.07f * VPM, Mat::Bark, 0, s + 10 + i);
        }
        uint8_t tint = rng.f() < 0.12f ? Mat::LeafAutumn : 0;
        // The crown is a few broad, flattened masses of leaves: they shut the canopy without filling the air with
        // foliage (every 20 cm of it is a brick to keep in memory and to trace through).
        int nb = 4;
        for (int i = 0; i < nb; ++i) {
            float a = (i + rng.f() * 0.7f) / nb * 6.2832f, pitch = rng.range(0.25f, 0.6f), f = rng.range(0.62f, 0.9f);
            float len = rng.range(3.2f, 4.8f) * VPM;
            vec3 st = base + vec3(0, H * f, 0) + lean * f;
            vec3 en = st + normalize(vec3(std::cos(a), pitch, std::sin(a))) * len;
            addPrim(P_TRUNK, st, en, r0 * 0.34f, 0.07f * VPM, Mat::Bark, 0, s + 20 + i);
            addPrim(P_LEAVES, en + vec3(0, 0.3f * VPM, 0), vec3(0), rng.range(2.7f, 3.3f) * VPM, 2.f, Mat::Ivy, tint, s + 40 + i);
        }
        addPrim(P_LEAVES, top + vec3(0, 0.4f * VPM, 0), vec3(0), rng.range(3.2f, 3.6f) * VPM, 2.f, Mat::Ivy, tint, s + 60);
        int stubs = rng.irange(1, 3);
        for (int i = 0; i < stubs; ++i) {
            float a = rng.f() * 6.2832f;
            vec3 st = base + vec3(0, H * rng.range(0.16f, 0.45f), 0) + lean * 0.15f;
            addPrim(P_TRUNK, st, st + normalize(vec3(std::cos(a), 0.45f, std::sin(a))) * (r0 + rng.range(0.2f, 0.5f) * VPM), r0 * 0.2f, r0 * 0.12f, Mat::Bark, 0, s + 80 + i);
        }
    } else {
        float H = rng.range(13.f, 17.f) * VPM, r0 = rng.range(0.4f, 0.55f) * VPM;
        vec3 top = base + vec3(0, H, 0);
        addPrim(P_TRUNK, base, top, r0, 0.07f * VPM, Mat::BarkDark, 0, s);
        for (int i = 0; i < 4; ++i) {
            float a = (i + rng.f() * 0.5f) / 4 * 6.2832f;
            vec3 st = base + vec3(0, 0.5f * VPM, 0);
            addPrim(P_TRUNK, st, st + vec3(std::cos(a), -0.6f, std::sin(a)) * 1.4f * VPM, r0 * 0.42f, 0.05f * VPM, Mat::BarkDark, 0, s + 5 + i);
        }
        int layers = rng.irange(7, 9);
        float y0 = rng.range(4.5f, 6.f) * VPM;
        for (int i = 0; i < layers; ++i) {
            float f = (float)i / layers;
            float yb = mix(y0, H * 0.93f, f);
            float lh = (H - y0) / layers * 1.7f;
            float rad = (std::pow(1.f - f, 0.9f) * 2.3f + 0.5f) * VPM;
            addPrim(P_CONE, base + vec3(0, yb + lh, 0), base + vec3(0, yb, 0), rad, 0, Mat::Needle0, 0, s + 30 + i);
        }
    }
}

// A young tree in the shade of the great ones: a pole of a trunk and a small crown.
void makePole(noise::Rng& rng, float x, float z, float h, bool bare = false) {
    uint32_t s = rng.next();
    vec3 base = vec3(x, h - 0.3f, z) * VPM;
    float H = rng.range(4.5f, 7.5f) * VPM, r0 = rng.range(0.1f, 0.17f) * VPM;
    vec3 lean(rng.range(-0.6f, 0.6f) * VPM, 0, rng.range(-0.6f, 0.6f) * VPM);
    vec3 mid = base + vec3(0, H * 0.55f, 0) + lean * 0.5f, top = base + vec3(0, H, 0) + lean;
    addPrim(P_TRUNK, base, mid, r0, r0 * 0.75f, Mat::BarkDark, 0, s);
    addPrim(P_TRUNK, mid, top, r0 * 0.75f, r0 * 0.4f, Mat::BarkDark, 0, s + 1);
    if (!bare) addPrim(P_LEAVES, top, vec3(0), rng.range(0.7f, 1.0f) * VPM, 0, Mat::Leaf0, 0, s + 60);     // bare: a dead stem, which costs no leaves
}

// A tree of the swamp: a short, thick trunk on arching roots that stand in the water, a low wide crown, and
// beards of moss hanging from its boughs.
void makeSwampTree(noise::Rng& rng, float x, float z, float h) {
    uint32_t s = rng.next();
    vec3 base = vec3(x, std::max(h, kWaterY - 0.2f) + 0.5f, z) * VPM;       // the trunk begins above the water, on its roots
    float H = rng.range(4.2f, 6.2f) * VPM, r0 = rng.range(0.36f, 0.56f) * VPM;
    vec3 lean(rng.range(-0.8f, 0.8f) * VPM, 0, rng.range(-0.8f, 0.8f) * VPM);
    vec3 mid = base + vec3(0, H * 0.5f, 0) + lean * 0.35f, top = base + vec3(0, H, 0) + lean;
    addPrim(P_TRUNK, base - vec3(0, 0.3f * VPM, 0), mid, r0 * 1.15f, r0 * 0.74f, Mat::BarkDark, 0, s);
    addPrim(P_TRUNK, mid, top, r0 * 0.74f, r0 * 0.42f, Mat::BarkDark, 0, s + 1);
    int nr = rng.irange(6, 8);
    for (int i = 0; i < nr; ++i) {
        float a = (i + rng.f() * 0.6f) / nr * 6.2832f, out = rng.range(1.2f, 2.1f) * VPM;
        vec3 knee = base + vec3(std::cos(a) * out * 0.55f, rng.range(-0.1f, 0.2f) * VPM, std::sin(a) * out * 0.55f);
        addPrim(P_TRUNK, base + vec3(0, 0.25f * VPM, 0), knee, r0 * 0.42f, r0 * 0.3f, Mat::BarkDark, 0, s + 10 + i);
        addPrim(P_TRUNK, knee, base + vec3(std::cos(a) * out, -1.5f * VPM, std::sin(a) * out), r0 * 0.3f, 0.06f * VPM, Mat::BarkDark, 0, s + 20 + i);
    }
    int nb = rng.irange(4, 6);
    for (int i = 0; i < nb; ++i) {
        float a = (i + rng.f() * 0.7f) / nb * 6.2832f, pitch = rng.range(0.1f, 0.45f), f = rng.range(0.6f, 0.95f);
        float len = rng.range(1.9f, 3.2f) * VPM, lr = rng.range(1.1f, 1.6f) * VPM;
        vec3 st = base + vec3(0, H * f, 0) + lean * f;
        vec3 en = st + normalize(vec3(std::cos(a), pitch, std::sin(a))) * len;
        addPrim(P_TRUNK, st, en, r0 * 0.3f, 0.06f * VPM, Mat::BarkDark, 0, s + 30 + i);
        addPrim(P_LEAVES, en + vec3(0, 0.2f * VPM, 0), vec3(0), lr, 0, Mat::Leaf0, 0, s + 40 + i);
        int beards = rng.irange(1, 3);
        for (int k = 0; k < beards; ++k) {
            vec3 o = mix(st, en, rng.range(0.35f, 1.f)) - vec3(0, 0.1f * VPM, 0);
            addPrim(P_TRUNK, o, o - vec3(rng.range(-3.f, 3.f), rng.range(0.9f, 2.1f) * VPM, rng.range(-3.f, 3.f)), 1.4f, 0.7f, Mat::Moss, 0, s + 50 + i * 4 + k);
        }
    }
    addPrim(P_LEAVES, top + vec3(0, 0.3f * VPM, 0), vec3(0), rng.range(1.5f, 2.f) * VPM, 0, Mat::Leaf0, 0, s + 70);
}

// Small set pieces along the roads and outside the castle.
void placeDetails(WorldInfo& info, uint32_t seed) {
    noise::Rng rng(seed ^ 0xD37A11u);
    auto gh = [](float x, float z) { return terrainHeight(x, z) * VPM; };
    auto ground = [&](float x, float z) { return vec3(x * VPM, gh(x, z), z * VPM); };
    // ---- camp at the start: fire, log seats, bedroll and pack ----
    {
        float fx = kSpawn.x + 2.8f, fz = kSpawn.y - 2.4f;
        addPrim(P_CAMPFIRE, ground(fx, fz), vec3(0), 0, 0, 0, 0, rng.next());
        info.lights.push_back({ vec3(fx, terrainHeight(fx, fz) + 0.45f, fz), vec3(3.4f, 1.5f, 0.4f) });
        addPrim(P_LOG, ground(fx - 1.0f, fz - 0.9f) + vec3(0, 6, 0), ground(fx + 0.6f, fz - 1.2f) + vec3(0, 6, 0), 7, 7, Mat::Bark, 0, rng.next());
        addPrim(P_LOG, ground(fx + 1.2f, fz + 0.1f) + vec3(0, 6, 0), ground(fx + 0.9f, fz + 1.3f) + vec3(0, 6, 0), 7, 6.5f, Mat::Bark, 0, rng.next());
        vec3 b = ground(fx - 1.3f, fz + 0.8f);
        addPrim(P_BOXM, b + vec3(-10, 0, -34), b + vec3(12, 3, 34), 0, 0, Mat::ClothBlue, BS_PLAIN, rng.next());
        addPrim(P_BOXM, b + vec3(-10, 3, 26), b + vec3(12, 7, 34), 0, 0, Mat::ClothBlueDark, BS_PLAIN, rng.next());
        addPrim(P_BOXM, b + vec3(18, 0, -30), b + vec3(34, 14, -16), 0, 0, Mat::Leather, BS_PLAIN, rng.next());
        addPrim(P_BOXM, b + vec3(18, 14, -30), b + vec3(34, 16, -16), 0, 0, Mat::LeatherDark, BS_PLAIN, rng.next());
    }
    // ---- signpost where the castle road leaves the cave path ----
    {
        vec2 fork = gPlan.roadCastle.front(), best = fork + vec2(1.6f, -2.f);
        float bestD = -1.f;
        for (int k = 0; k < 12; ++k) {                       // beside the fork, clear of both roads
            vec2 c = fork + vec2(std::cos(k * 0.5236f), std::sin(k * 0.5236f)) * 2.5f;
            float d = distToPath(c);
            if (d > bestD) { bestD = d; best = c; }
        }
        vec3 s0 = ground(best.x, best.y);
        addPrim(P_BEAM, s0 - vec3(0, 4, 0), s0 + vec3(0, 74, 0), 2.3f, 2.3f, Mat::Bark, 0, rng.next());
        addPrim(P_BOXM, s0 + vec3(3, 56, -1), s0 + vec3(44, 67, 1), 0, 0, Mat::Plank, BS_PLANKS_Y, rng.next());
        addPrim(P_BOXM, s0 + vec3(44, 59, -1), s0 + vec3(48, 64, 1), 0, 0, Mat::Plank, BS_PLAIN, rng.next());
        addPrim(P_BOXM, s0 + vec3(-1, 40, 3), s0 + vec3(1, 51, 40), 0, 0, Mat::Plank, BS_PLANKS_Y, rng.next());
        addPrim(P_BOXM, s0 + vec3(10, 60, 1), s0 + vec3(36, 63, 2), 0, 0, Mat::Black, BS_PLAIN, rng.next());
    }
    // ---- a wayside shrine across the fork from the signpost: a stone pillar with a candle in its niche ----
    {
        vec2 fork = gPlan.roadCastle.front(), best = fork + vec2(-1.6f, 2.f);
        float bestD = -1.f;
        for (int k = 0; k < 12; ++k) {
            vec2 c = fork + vec2(std::cos(k * 0.5236f + 0.26f), std::sin(k * 0.5236f + 0.26f)) * 3.4f;
            float d = distToPath(c);
            if (d > bestD) { bestD = d; best = c; }
        }
        vec3 s0 = ground(best.x, best.y);
        addPrim(P_BOXM, s0 + vec3(-9, -8, -9), s0 + vec3(9, 6, 9), 0, 0, 0, BS_MASON, rng.next());
        addPrim(P_BOXM, s0 + vec3(-6, 6, -6), s0 + vec3(6, 52, 6), 0, 0, 0, BS_MASON, rng.next());
        addPrim(P_BOXM, s0 + vec3(-8, 52, -8), s0 + vec3(8, 72, 8), 0, 0, 0, BS_MASON, rng.next());
        vec2 toRoad = normalize(fork - best);
        bool fx = std::fabs(toRoad.x) > std::fabs(toRoad.y);
        vec3 f = fx ? vec3(toRoad.x > 0 ? 1.f : -1.f, 0, 0) : vec3(0, 0, toRoad.y > 0 ? 1.f : -1.f), sd = fx ? vec3(0, 0, 1) : vec3(1, 0, 0);
        vec3 n0 = s0 + f * 5.f + vec3(0, 56, 0);
        addPrim(P_AIR, min(n0 - sd * 5.f - f * 2.f, n0 + sd * 5.f + f * 4.f), max(n0 - sd * 5.f - f * 2.f, n0 + sd * 5.f + f * 4.f) + vec3(0, 13, 0), 0, 0, 0, 0, rng.next());
        addPrim(P_BOXM, n0 - f * 1.f - vec3(1, 0, 1), n0 - f * 1.f + vec3(1, 5, 1), 0, 0, Mat::Bone, BS_PLAIN, rng.next());
        addPrim(P_BOXM, n0 - f * 1.f + vec3(-1, 5, -1), n0 - f * 1.f + vec3(1, 7, 1), 0, 0, Mat::FlameCore, BS_PLAIN, rng.next());
        addPrim(P_ROOF, s0 + vec3(0, 72, 0), vec3(0), 12, 22, Mat::Slate, 1, rng.next());
        addPrim(P_BOXM, s0 + vec3(-1, 92, -1), s0 + vec3(1, 108, 1), 0, 0, Mat::Iron, BS_PLAIN, rng.next());
        addPrim(P_BOXM, s0 + vec3(-1, 100, -1) - sd * 4.f, s0 + vec3(1, 102, 1) + sd * 4.f, 0, 0, Mat::Iron, BS_PLAIN, rng.next());
        info.lights.push_back({ (n0 + f * 4.f + vec3(0, 6, 0)) / VPM, vec3(1.3f, 0.7f, 0.25f) });
    }
    // ---- lamp posts along the castle road ----
    {
        float next = 5.f, walked = 0.f; int side = 1;
        const std::vector<vec2>& road = gPlan.roadCastle;
        for (size_t i = 0; i + 1 < road.size(); ++i) {
            vec2 a = road[i], b = road[i + 1], d = normalize(b - a), nrm(-d.y, d.x);
            float L = length(b - a);
            for (; next < walked + L; next += 9.5f) {
                vec2 p = a + d * (next - walked) + nrm * (1.9f * side);
                if (castleBox(p.x, p.y) < 10.5f || channelAt(p.x, p.y).d < 4.5f || distToPath(p) < 1.5f) continue;
                float h = terrainHeight(p.x, p.y);
                uint32_t dir = std::fabs(nrm.x) > std::fabs(nrm.y) ? (nrm.x * side > 0 ? 1u : 0u) : (nrm.y * side > 0 ? 3u : 2u);   // arm reaches over the road
                addPrim(P_LAMP, vec3(p.x, h, p.y) * VPM, vec3(0), 0, 88, 0, 0, (rng.next() & ~3u) | dir);
                static const vec2 dv[4] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };
                info.lights.push_back({ vec3(p.x + dv[dir].x * 0.28f, h + 1.9f, p.y + dv[dir].y * 0.28f), kLampLight });
                side = -side;
            }
            walked += L;
        }
    }
    // ---- paddock with hay stacks and a scarecrow ----
    {
        auto fence = [&](vec2 a, vec2 b) {
            float L = length(b - a);
            int pieces = std::max(1, (int)std::round(L / 3.f));
            for (int i = 0; i < pieces; ++i) {
                vec2 p0 = mix(a, b, (float)i / pieces), p1 = mix(a, b, (float)(i + 1) / pieces);
                addPrim(P_FENCE, ground(p0.x, p0.y), ground(p1.x, p1.y), 0, 0, 0, 0, rng.next());
            }
        };
        const vec2 pd = gPlan.paddock - vec2(90.f, 56.5f);      // the plot is authored around (90, 56.5)
        auto F = [&](float x, float z) { return vec2(x, z) + pd; };
        fence(F(83, 49), F(88.5f, 49)); fence(F(91.5f, 49), F(97, 49)); fence(F(97, 49), F(97, 64)); fence(F(97, 64), F(83, 64)); fence(F(83, 64), F(83, 49));
        for (int i = 0; i < 5; ++i) {
            float x = pd.x + rng.range(85.5f, 94.5f), z = pd.y + rng.range(52.f, 62.f);
            addPrim(P_CYLM, ground(x, z) - vec3(0, 3, 0), vec3(0), rng.range(30.f, 42.f), rng.range(42.f, 58.f), 0, CS_HAYSTACK, rng.next());
        }
        vec3 sc = ground(pd.x + 90.f, pd.y + 57.f);
        addPrim(P_BEAM, sc, sc + vec3(0, 70, 0), 2.2f, 2.2f, Mat::Plank, 0, rng.next());
        addPrim(P_BEAM, sc + vec3(-24, 52, 0), sc + vec3(24, 52, 0), 1.8f, 1.8f, Mat::Plank, 0, rng.next());
        addPrim(P_BOXM, sc + vec3(-10, 26, -4), sc + vec3(10, 56, 4), 0, 0, Mat::ClothRedDark, BS_PLAIN, rng.next());
        addPrim(P_BOXM, sc + vec3(-22, 49, -3), sc + vec3(22, 55, 3), 0, 0, Mat::ClothRedDark, BS_PLAIN, rng.next());
        addPrim(P_CYLM, sc + vec3(0, 58, 0), vec3(0), 8, 13, 0, CS_HAYSTACK, rng.next());
        addPrim(P_ROOF, sc + vec3(0, 68, 0), vec3(0), 13, 10, Mat::Thatch, 0, rng.next());
        for (int i = 0; i < 6; ++i) {       // bales waiting by the gate
            vec3 b0 = ground(pd.x + 86.f + (i % 3) * 1.1f, pd.y + 50.6f + (i / 3) * 0.7f);
            addPrim(P_BOXM, b0, b0 + vec3(38, 18, 24), 0, 0, 0, BS_HAY, rng.next());
        }
    }
    // ---- graveyard beyond the castle ----
    {
        const vec2 gy = gPlan.graveyard - vec2(143.f, 49.f);    // authored around (143, 49)
        auto F = [&](float x, float z) { return vec2(x, z) + gy; };
        for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) {
            if (i == 3 && (j == 1 || j == 2)) continue;          // the mausoleum stands here
            if (rng.f() < 0.18f) continue;
            float x = gy.x + 138.8f + i * 2.7f + rng.range(-0.3f, 0.3f), z = gy.y + 44.f + j * 3.3f + rng.range(-0.3f, 0.3f);
            addPrim(P_GRAVE, ground(x, z), vec3(0), rng.range(6.5f, 9.5f), rng.range(20.f, 32.f), 0, 0, rng.next() & ~1u);
            vec3 m0 = ground(x + 0.9f, z);
            addPrim(P_ROCK, m0 + vec3(0, -2, 0), vec3(34, 6, 16), 0, 0, Mat::Pebble, 0, rng.next());     // grave mound
            if (rng.f() < 0.25f) addPrim(P_SKULL, m0 + vec3(rng.range(-10, 10), 6, rng.range(-8, 8)), vec3(0), 4.4f, 0, Mat::Bone, 0, rng.next());
        }
        auto fence = [&](vec2 a, vec2 b) {
            int pieces = std::max(1, (int)std::round(length(b - a) / 3.f));
            for (int i = 0; i < pieces; ++i) {
                vec2 p0 = mix(a, b, (float)i / pieces), p1 = mix(a, b, (float)(i + 1) / pieces);
                addPrim(P_FENCE, ground(p0.x, p0.y), ground(p1.x, p1.y), 0, 0, 0, 0, rng.next());
            }
        };
        {   // a mausoleum among the graves: dressed stone under a steep slate roof, a pointed door toward the gate, a cold light inside
            vec2 mc = F(147.0f, 49.0f);
            float my = terrainHeight(mc.x, mc.y);
            auto M = [&](float x, float y, float z) { return round(vec3(mc.x + x, my + y, mc.y + z) * VPM); };
            addPrim(P_BOXM, M(-1.4f, -0.8f, -1.3f), M(1.4f, 2.6f, 1.3f), 0, 0, 0, BS_MASON, rng.next());
            addPrim(P_AIR, M(-1.1f, 0.05f, -1.0f), M(1.1f, 2.4f, 1.0f), 0, 0, 0, 0, rng.next());
            addPrim(P_BOXM, M(-1.1f, -0.1f, -1.0f), M(1.1f, 0.05f, 1.0f), 0, 0, 0, BS_PAVED, rng.next());
            addPrim(P_AIR, M(-1.45f, 0.05f, -0.45f), M(-1.05f, 1.1f, 0.45f), 0, 0, 0, 0, rng.next());
            addPrim(P_AIR, M(-1.45f, 1.1f, -0.45f), M(-1.05f, 1.9f, 0.45f), 0, 0, 0, 3, rng.next());
            addPrim(P_BOXM, M(-1.5f, 0.05f, 0.45f), M(-1.42f, 1.8f, 0.62f), 0, 0, Mat::Iron, BS_GRID, rng.next());      // the iron gate, ajar
            addPrim(P_GABLE, M(-1.6f, 2.6f, -1.5f), M(1.6f, 2.6f + 1.5f * 1.5f, 1.5f), 8, 2, Mat::Slate, (uint8_t)(1 | (5 << 1)), rng.next());
            addPrim(P_BOXM, M(0.1f, 0.05f, -0.4f), M(0.95f, 0.8f, 0.4f), 0, 0, 0, BS_COFFIN, rng.next());
            addPrim(P_BOXM, M(-1.52f, 4.0f, -0.03f), M(-1.46f, 5.5f, 0.03f), 0, 0, Mat::Iron, BS_PLAIN, rng.next());     // a cross on the gable
            addPrim(P_BOXM, M(-1.52f, 4.9f, -0.3f), M(-1.46f, 4.97f, 0.3f), 0, 0, Mat::Iron, BS_PLAIN, rng.next());
            info.lights.push_back({ vec3(mc.x - 0.3f, my + 1.6f, mc.y), vec3(0.5f, 0.9f, 0.8f) });
        }
        {   // the lychgate in the gap of the fence: two posts under a little slate roof
            vec2 g0 = F(137, 47), g1 = F(137, 51);
            float gy0 = std::max(terrainHeight(g0.x, g0.y), terrainHeight(g1.x, g1.y));
            for (vec2 g : { g0, g1 }) addPrim(P_BEAM, vec3(g.x, gy0 - 0.8f, g.y) * VPM, vec3(g.x, gy0 + 2.3f, g.y) * VPM, 3.4f, 3.4f, Mat::Timber, 0, rng.next());
            addPrim(P_BEAM, vec3(g0.x, gy0 + 2.25f, g0.y) * VPM, vec3(g1.x, gy0 + 2.25f, g1.y) * VPM, 3.f, 3.f, Mat::Timber, 0, rng.next());
            addPrim(P_GABLE, round(vec3(g0.x - 0.9f, gy0 + 2.3f, g0.y - 0.4f) * VPM), round(vec3(g0.x + 0.9f, gy0 + 2.3f + 1.2f, g1.y + 0.4f) * VPM), 6, 2, Mat::Slate, (uint8_t)(0 | (6 << 1)), rng.next());
        }
        fence(F(137, 42), F(149, 42)); fence(F(149, 42), F(149, 56)); fence(F(149, 56), F(137, 56)); fence(F(137, 56), F(137, 51)); fence(F(137, 47), F(137, 42));
        vec2 t1 = F(147.3f, 43.8f), t2 = F(139.f, 54.6f), lp = F(136.4f, 46.6f);
        makeDeadTree(rng, t1.x, t1.y, terrainHeight(t1.x, t1.y));
        makeDeadTree(rng, t2.x, t2.y, terrainHeight(t2.x, t2.y));
        float lh = terrainHeight(lp.x, lp.y);
        addPrim(P_LAMP, vec3(lp.x, lh, lp.y) * VPM, vec3(0), 0, 80, 0, 0, (rng.next() & ~3u) | 2u);
        info.lights.push_back({ vec3(lp.x, lh + 1.7f, lp.y + 0.3f), vec3(1.2f, 1.6f, 1.4f) });
    }
    printf("  set pieces: %zu primitives in all (paddock at %.0f, %.0f, graveyard at %.0f, %.0f)\n", gPrims.size(), gPlan.paddock.x, gPlan.paddock.y, gPlan.graveyard.x, gPlan.graveyard.y);
}

// ---------------------------------------------------------------------------
// The castle: curtain wall with corner towers, gatehouse, keep, courtyard, and the bridge over the moat.
// ---------------------------------------------------------------------------

// The castle's plan, rolled from the land's seed. The platform, the moat and the gate toward the road are the
// land's; inside them the dice decide which side the keep leans to and how high it stands, whether it has corner
// turrets, the height and the caps of the four corner towers and of the gatehouse, which wall the stair climbs,
// where the well is and which of the yard's fittings (stall, training ground, stable, cart) are there at all.
// Everything is in voxels from the castle's centre, as the builder below; mz mirrors the yard north to south.
struct CastlePlan {
    float mz = 1, keepZ = 0, keepH = 520; bool turrets = true;
    float towerTop[4], towerR[4]; bool towerRoof[4];
    float gateTop = 420; vec2 well{0};
    bool stall = true, training = true, stable = true, cart = true;
};
CastlePlan castlePlan(uint32_t seed) {
    CastlePlan c;
    noise::Rng rng(seed ^ 0x7CA571u);
    auto pick = [&](int n) { return (int)(rng.next() % (uint32_t)n); };
    c.mz = pick(2) ? 1.f : -1.f;
    c.keepZ = -80.f * pick(3);
    c.keepH = 440.f + 80.f * pick(3);
    c.turrets = pick(3) != 0;
    int roofs = 0;
    for (int i = 0; i < 4; ++i) { c.towerTop[i] = 320.f + 50.f * pick(3); c.towerR[i] = 108.f + 10.f * pick(3); c.towerRoof[i] = pick(2); roofs += c.towerRoof[i]; }
    if (roofs == 0) c.towerRoof[pick(4)] = true;
    if (roofs == 4) c.towerRoof[pick(4)] = false;
    c.gateTop = 380.f + 50.f * pick(3);
    static const vec2 wells[3] = { { 0, 0 }, { 130, -120 }, { -110, -360 } };
    c.well = wells[pick(3)];
    c.stall = pick(4) != 0; c.training = pick(4) != 0; c.stable = pick(4) != 0; c.cart = pick(3) != 0;
    if (!c.stall && !c.training) c.stall = true;
    return c;
}

// The middle of the keep's hall, and where the stair to a hand-drawn map goes down through its floor (the side away from the throne).
vec2 castleKeepMid(uint32_t seed) { const CastlePlan cp = castlePlan(seed); return vec2(kCastle.x + 230.f / VPM, kCastle.y + cp.keepZ * cp.mz / VPM); }
vec2 castleStairSpot(uint32_t seed) { const CastlePlan cp = castlePlan(seed); return castleKeepMid(seed) + vec2(0, cp.mz > 0 ? 1.2f : -3.2f); }
void buildGridCastle(WorldInfo& info, uint32_t seed);
void buildCastle(WorldInfo& info, uint32_t seed) {
    noise::Rng rng(seed ^ 0xCA571Eu);
    const CastlePlan cp = castlePlan(seed);
    float ox = 0, oz = 0;                                    // added to what is built next (the keep leans, the well moves)
    const float cx = kCastle.x * VPM, cz = kCastle.y * VPM, y0 = kYardY * VPM;
    auto P = [&](float x, float y, float z) { return vec3(cx + x + ox, y0 + y, cz + (z + oz) * cp.mz); };
    auto wall = [&](float x0, float z0, float x1, float z1, float h, int sides) { if (cp.mz < 0) sides = (sides & 3) | ((sides & 4) << 1) | ((sides & 8) >> 1); vec3 a = P(x0, -24, z0), b = P(x1, h, z1); addPrim(P_WALL, min(a, b), max(a, b), 36, 12, 1, (uint8_t)sides, rng.next()); };
    auto air = [&](float x0, float ya, float z0, float x1, float yb, float z1, int arch = 0) { vec3 a = P(x0, ya, z0), b = P(x1, yb, z1); addPrim(P_AIR, min(a, b), max(a, b), 0, 0, 0, (uint8_t)arch, rng.next()); };
    auto box = [&](int style, uint8_t mat, float x0, float ya, float z0, float x1, float yb, float z1) { vec3 a = P(x0, ya, z0), b = P(x1, yb, z1); addPrim(P_BOXM, min(a, b), max(a, b), 0, 0, mat, (uint8_t)style, rng.next()); };
    auto cyl = [&](int style, uint8_t mat, float x, float y, float z, float R, float H) { addPrim(P_CYLM, P(x, y, z), vec3(0), R, H, mat, (uint8_t)style, rng.next()); };
    auto beam = [&](uint8_t mat, vec3 a, vec3 b, float r, int style = 0) { addPrim(P_BEAM, a, b, r, r, mat, (uint8_t)style, rng.next()); };
    auto tower = [&](float x, float z, float R, float base, float top, float parapet, int slits) { addPrim(P_TOWER, P(x, base, z), vec3(parapet, 12, 0), R, top - base, 0, (uint8_t)slits, rng.next()); };
    auto roof = [&](float x, float y, float z, float R, float H, int pyramid = 0, uint8_t mat = Mat::RoofTile) { addPrim(P_ROOF, P(x, y, z), vec3(0), R, H, mat, (uint8_t)pyramid, rng.next()); };
    auto torch = [&](float x, float y, float z) {
        addPrim(P_TORCH, P(x, y, z), vec3(0), 0, 0, Mat::TorchWood, 0, rng.next());
        info.lights.push_back({ P(x, y + 19, z) / VPM, kTorchLight });
    };
    auto flag = [&](float x, float y, float z, uint8_t cloth) {
        beam(Mat::BowWood, P(x, y, z), P(x, y + 70, z), 1.3f);
        box(BS_PLAIN, cloth, x + 1, y + 44, z, x + 34, y + 68, z + 2);
        box(BS_PLAIN, Mat::Gold, x + 1, y + 54, z, x + 34, y + 58, z + 2);
        box(BS_PLAIN, Mat::Brass, x - 1, y + 70, z - 1, x + 2, y + 73, z + 2);
    };

    // ---- curtain wall, 6 m high with a crenellated wall walk ----
    wall(-480, -480, 480, -416, 240, 4);
    wall(-480, 416, 480, 480, 240, 8);
    wall(416, -480, 480, 480, 240, 2);
    wall(-480, -480, -416, 480, 240, 1);
    // ---- corner towers standing in the moat: two with battlements, two with conical roofs ----
    for (int i = 0; i < 4; ++i) {
        float tx = (i & 1) ? 470.f : -470.f, tz = (i & 2) ? 470.f : -470.f;
        const bool roofed = cp.towerRoof[i]; const float top = cp.towerTop[i], R = cp.towerR[i];
        tower(tx, tz, R, -104, top, roofed ? 0 : 36, 6);
        if (roofed) { roof(tx, top, tz, R + 22, 330, 2, Mat::Slate); flag(tx, top + 322, tz, i & 1 ? Mat::ClothRed : Mat::ClothBlue); }
    }
    // ---- gatehouse on the west side ----
    wall(-530, -150, -380, 150, 340, 15);
    for (int s = -1; s <= 1; s += 2) {
        tower(-530, s * 150.f, 66, -104, cp.gateTop, 0, 4);
        roof(-530, cp.gateTop, s * 150.f, 86, 230, 2, Mat::Slate);
        flag(-530, cp.gateTop + 222, s * 150.f, Mat::ClothRed);
    }
    air(-545, 0, -56, -370, 150, 56, 1);                                     // gate passage
    box(BS_GRID, Mat::Iron, -500, 98, -56, -496, 150, 56);                   // raised portcullis
    box(BS_DOOR, Mat::Plank, -470, 0, -56, -396, 124, -52);                  // doors folded back against the passage walls
    box(BS_DOOR, Mat::Plank, -470, 0, 52, -396, 124, 56);
    box(BS_BANNER, 0, -533, 176, -46, -530, 296, -14);
    box(BS_BANNER, 0, -533, 176, 14, -530, 296, 46);
    torch(-374, 96, -84); torch(-374, 96, 84);
    beam(Mat::Chain, P(-532, 206, -52), P(-650, 34, -60), 1.3f, 1);          // drawbridge chains
    beam(Mat::Chain, P(-532, 206, 52), P(-650, 34, 60), 1.3f, 1);
    // ---- keep: 8.5 m square, 13 m high, with a hall on the ground floor ----
    oz = cp.keepZ;
    const float KH = cp.keepH;
    wall(60, -170, 400, 170, KH, 15);
    air(100, 0, -130, 360, 150, 130);
    air(40, 0, -30, 104, 104, 30, 1);                                        // doorway
    for (int s = -1; s <= 1; s += 2) {
        air(190, 64, s > 0 ? 126.f : -176.f, 206, 120, s > 0 ? 176.f : -126.f, 2);   // hall windows
        air(270, 64, s > 0 ? 126.f : -176.f, 286, 120, s > 0 ? 176.f : -126.f, 2);
    }
    for (int row = 0; row < 2; ++row) {
        float wy = row ? KH - 130.f : 236.f;
        if (row && KH < 500.f) break;
        for (int k = -1; k <= 1; ++k) {
            box(BS_LANCET, 0, 60, wy, k * 100.f - 11, 63, wy + 56, k * 100.f + 11);
            box(BS_LANCET, 0, 397, wy, k * 100.f - 11, 400, wy + 56, k * 100.f + 11);
            box(BS_LANCET, 0, 230 + k * 100.f - 11, wy, -170, 230 + k * 100.f + 11, wy + 56, -167);
            box(BS_LANCET, 0, 230 + k * 100.f - 11, wy, 167, 230 + k * 100.f + 11, wy + 56, 170);
        }
    }
    for (int i = 0; i < 4; ++i) {                                            // corner turrets
        float tx = (i & 1) ? 400.f : 60.f, tz = (i & 2) ? 170.f : -170.f;
        if (!cp.turrets) break;
        tower(tx, tz, 46, KH - 120, KH + 90, 0, 4);
        roof(tx, KH + 90, tz, 60, 190, 2, Mat::Slate);
    }
    roof(230, KH, 0, cp.turrets ? 122 : 150, cp.turrets ? 230 : 290, 3, Mat::Slate);
    flag(230, KH + (cp.turrets ? 222 : 280), 0, Mat::ClothBlue);
    box(BS_BANNER, 0, 57, 110, -66, 60, 216, -38);
    box(BS_BANNER, Mat::ClothBlue, 57, 110, 38, 60, 216, 66);
    torch(56, 76, -50); torch(56, 76, 50);
    // hall furniture: long table and benches, hearth, throne, casks
    box(BS_PLANKS_X, Mat::Plank, 150, 28, -18, 300, 32, 18);
    for (int i = 0; i < 4; ++i) box(BS_PLAIN, Mat::PlankDark, (i & 1) ? 292.f : 154.f, 0, (i & 2) ? 10.f : -14.f, (i & 1) ? 296.f : 158.f, 28, (i & 2) ? 14.f : -10.f);
    for (int s = -1; s <= 1; s += 2) {
        box(BS_PLANKS_X, Mat::Plank, 156, 15, s * 36.f - 6, 294, 18, s * 36.f + 6);
        box(BS_PLAIN, Mat::PlankDark, 160, 0, s * 36.f - 4, 164, 15, s * 36.f + 4);
        box(BS_PLAIN, Mat::PlankDark, 286, 0, s * 36.f - 4, 290, 15, s * 36.f + 4);
    }
    box(BS_PLAIN, Mat::Gold, 176, 32, -3, 181, 40, 3); box(BS_PLAIN, Mat::Brass, 222, 32, -6, 234, 34, 6);   // goblet and platter
    box(BS_PLAIN, Mat::FlowerRed, 225, 34, -3, 231, 37, 3); box(BS_PLAIN, Mat::Steel, 262, 32, -2, 266, 39, 2);
    air(360, 0, -44, 384, 64, 44, 2);                                        // hearth in the east wall
    box(BS_PLAIN, Mat::Ember, 363, 0, -26, 380, 4, 26);
    beam(Mat::BarkDark, P(366, 6, -22), P(376, 9, 20), 3.2f); beam(Mat::Black, P(372, 7, -18), P(364, 11, 16), 2.6f);
    box(BS_PLAIN, Mat::Flame, 366, 10, -12, 376, 20, 12); box(BS_PLAIN, Mat::FlameCore, 369, 9, -6, 374, 16, 6);
    box(BS_PLAIN, Mat::CastleStoneLight, 352, 64, -52, 362, 72, 52);          // mantel
    info.lights.push_back({ P(340, 30, 0) / VPM, vec3(3.6f, 1.6f, 0.4f) });
    box(BS_PLAIN, Mat::PlankDark, 316, 0, -112, 344, 20, -86);               // throne on a dais
    box(BS_PLAIN, Mat::ClothRed, 318, 20, -110, 342, 24, -88); box(BS_PLAIN, Mat::PlankDark, 316, 0, -118, 344, 70, -112);
    box(BS_PLAIN, Mat::Gold, 316, 70, -118, 344, 74, -112); box(BS_PLAIN, Mat::Gem, 328, 60, -112, 332, 64, -111);
    box(BS_PAVED, 0, 300, 0, -130, 360, 6, -70);
    cyl(CS_BARREL, 0, 120, 0, 104, 14, 38); cyl(CS_BARREL, 0, 150, 0, 110, 14, 38); cyl(CS_BARREL, 0, 134, 38, 106, 12, 32);
    box(BS_CRATE, 0, 110, 0, -124, 140, 28, -94); box(BS_CRATE, 0, 116, 28, -120, 138, 48, -98);
    torch(110, 70, 122); torch(350, 70, 122); torch(110, 70, -124);
    box(BS_PLAIN, Mat::ClothRedDark, 150, 0, -64, 300, 1, 64);               // carpet with a gold border
    box(BS_PLAIN, Mat::Gold, 150, 0, -64, 300, 1, -61); box(BS_PLAIN, Mat::Gold, 150, 0, 61, 300, 1, 64);
    oz = 0;
    // ---- stair up to the wall walk along one wall ----
    { vec3 a = P(-330, 0, -416), c = P(30, 240, -372); addPrim(P_STAIRS, min(a, c), max(a, c), 0, 0, 0, 0, rng.next()); }
    // ---- courtyard ----
    ox = cp.well.x; oz = cp.well.y;
    cyl(CS_WELL, 0, -190, 0, 240, 34, 34);
    beam(Mat::Plank, P(-222, 0, 240), P(-222, 92, 240), 2.6f); beam(Mat::Plank, P(-158, 0, 240), P(-158, 92, 240), 2.6f);
    beam(Mat::PlankDark, P(-224, 84, 240), P(-156, 84, 240), 2.2f);
    roof(-190, 90, 240, 50, 36, 1, Mat::Thatch);
    beam(Mat::Rope, P(-190, 84, 240), P(-190, 44, 240), 0.8f); cyl(CS_BARREL, 0, -190, 34, 240, 6, 10);
    ox = oz = 0;
    if (cp.stall) {     // market stall
    for (int i = 0; i < 4; ++i) beam(Mat::Plank, P((i & 1) ? -150.f : -250.f, 0, (i & 2) ? -212.f : -290.f), P((i & 1) ? -150.f : -250.f, 84, (i & 2) ? -212.f : -290.f), 2.2f);
    box(BS_AWNING, 0, -258, 80, -298, -142, 84, -204);
    box(BS_AWNING, 0, -258, 74, -207, -142, 80, -204);
    box(BS_PLANKS_X, Mat::Plank, -246, 0, -286, -154, 34, -262);
    box(BS_PLAIN, Mat::Fruit, -240, 34, -282, -222, 38, -266); box(BS_PLAIN, Mat::FlowerYellow, -216, 34, -282, -198, 37, -266);
    box(BS_PLAIN, Mat::Leaf2, -192, 34, -282, -176, 39, -266); box(BS_PLAIN, Mat::Bone, -170, 34, -280, -158, 37, -268);
    box(BS_CRATE, 0, -140, 0, -280, -112, 26, -252); box(BS_CRATE, 0, -136, 26, -276, -116, 44, -256); box(BS_CRATE, 0, -108, 0, -272, -84, 22, -248);
    cyl(CS_BARREL, 0, -268, 0, -236, 13, 36);
    }
    ox = cp.keepZ < 0 ? -40.f : 0.f;                         // barrels and sacks by the keep
    cyl(CS_BARREL, 0, 30, 0, -230, 14, 38); cyl(CS_BARREL, 0, 2, 0, -222, 14, 38); cyl(CS_BARREL, 0, 18, 0, -256, 14, 38); cyl(CS_BARREL, 0, 16, 38, -238, 12, 34);
    box(BS_HAY, 0, 40, 0, -290, 76, 16, -266); box(BS_HAY, 0, 44, 16, -288, 72, 30, -268);
    ox = 0;
    if (cp.training) {     // training ground: straw dummies and hay bales
    for (int i = 0; i < 3; ++i) {
        float dx = -120.f + i * 70.f, dzz = 330.f + (i & 1) * 26.f;
        beam(Mat::Plank, P(dx, 0, dzz), P(dx, 60, dzz), 2.4f);
        beam(Mat::Plank, P(dx - 18, 46, dzz), P(dx + 18, 46, dzz), 2.0f);
        box(BS_HAY, 0, dx - 8, 22, dzz - 5, dx + 8, 50, dzz + 5);
        cyl(CS_HAYSTACK, 0, dx, 58, dzz, 8, 12);
        box(BS_PLAIN, Mat::ClothRedDark, dx - 8, 34, dzz + 5, dx + 8, 38, dzz + 6);
    }
    box(BS_HAY, 0, -220, 0, 350, -180, 20, 374); box(BS_HAY, 0, -216, 20, 352, -184, 38, 372); box(BS_HAY, 0, -170, 0, 356, -146, 18, 396);
    box(BS_PLANKS_X, Mat::Plank, -300, 0, 392, -240, 4, 414);                // weapon rack against the south wall
    for (int i = 0; i < 5; ++i) beam(i & 1 ? Mat::Steel : Mat::BowWood, P(-294 + i * 12.f, 4, 404), P(-294 + i * 12.f, 70, 413), 1.0f);
    beam(Mat::PlankDark, P(-300, 50, 412), P(-240, 50, 412), 1.6f);
    }
    if (cp.stable) {     // stable lean-to against the far wall
    for (int i = 0; i < 3; ++i) beam(Mat::Plank, P(150.f + i * 115.f, 0, 330), P(150.f + i * 115.f, 96, 330), 2.8f);
    box(BS_THATCH, 0, 138, 94, 318, 392, 101, 352); box(BS_THATCH, 0, 138, 101, 352, 392, 108, 386); box(BS_THATCH, 0, 138, 108, 386, 392, 115, 416);
    cyl(CS_HAYSTACK, 0, 340, 0, 384, 36, 46);
    box(BS_HAY, 0, 270, 0, 380, 300, 18, 410); box(BS_HAY, 0, 236, 0, 384, 266, 18, 412); box(BS_HAY, 0, 252, 18, 386, 284, 34, 410);
    box(BS_PLANKS_X, Mat::Plank, 160, 0, 392, 226, 14, 412); box(BS_PLAIN, Mat::Water0, 163, 5, 395, 223, 12, 409);   // water trough
    beam(Mat::PlankDark, P(150, 40, 330), P(380, 40, 330), 1.8f);            // hitching rail
    }
    if (cp.cart) {     // cart inside the gate
    box(BS_PLANKS_X, Mat::Plank, -340, 22, 150, -250, 26, 196);
    box(BS_PLANKS_Y, Mat::Plank, -340, 26, 150, -250, 42, 153); box(BS_PLANKS_Y, Mat::Plank, -340, 26, 193, -250, 42, 196);
    box(BS_PLANKS_Y, Mat::Plank, -343, 26, 150, -340, 42, 196);
    addPrim(P_DISC, P(-312, 19, 146), vec3(0), 19, 2, 0, 1, rng.next()); addPrim(P_DISC, P(-312, 19, 200), vec3(0), 19, 2, 0, 1, rng.next());
    beam(Mat::PlankDark, P(-312, 19, 146), P(-312, 19, 200), 1.8f);
    beam(Mat::Plank, P(-250, 24, 156), P(-196, 6, 156), 1.8f); beam(Mat::Plank, P(-250, 24, 190), P(-196, 6, 190), 1.8f);
    box(BS_HAY, 0, -332, 26, 156, -296, 44, 190); cyl(CS_BARREL, 0, -272, 26, 173, 12, 30);
    }
    torch(-200, 0, 60); torch(40, 0, 300);                                   // standing torches in the yard
    // ---- bridge over the moat ----
    addPrim(P_BRIDGE, P(-828, 0, 0), P(-536, 0, 0), 64, 0, 0, 0, rng.next());
    for (int s = -1; s <= 1; s += 2) {
        float lx = kCastle.x - 21.2f, lz = kCastle.y + s * 2.3f, lh = terrainHeight(lx, lz);
        addPrim(P_LAMP, vec3(lx, lh, lz) * VPM, vec3(0), 0, 88, 0, 0, (rng.next() & ~3u) | (s > 0 ? 3u : 2u));
        info.lights.push_back({ vec3(lx, lh + 2.0f, lz - s * 0.28f), kLampLight });
    }
}

// ---------------------------------------------------------------------------
// The southern lands: moor, marsh and lake, the stone circle, and the ruined abbey with the
// dungeon beneath it. Dungeon coordinates are meters relative to the abbey centre.
// ---------------------------------------------------------------------------
#include "Kit.inl"
#include "Sites.inl"

void buildSouth(WorldInfo& info, uint32_t seed) {
    noise::Rng rng(seed ^ 0x50C7Bu);
    auto gh = [](float x, float z) { return terrainHeight(x, z) * VPM; };
    auto ground = [&](float x, float z) { return vec3(x * VPM, gh(x, z), z * VPM); };

    // ---- the stone circle: eleven menhirs, two of them carrying a lintel, round a flat altar stone ----
    {
        const int N = 11;
        vec3 prev(0);
        for (int i = 0; i < N; ++i) {
            float a = i * 6.2831853f / N + 0.2f, R = 4.9f + rng.range(-0.25f, 0.25f);
            float x = kCircle.x + std::cos(a) * R, z = kCircle.y + std::sin(a) * R, h = terrainHeight(x, z);
            bool fallen = i == 4, tall = i == 0 || i == 1;
            float hh = fallen ? 0.35f : (tall ? 1.55f : rng.range(0.95f, 1.5f));
            vec3 radii = fallen ? vec3(1.3f, 0.3f, 0.45f) : vec3(rng.range(0.42f, 0.6f), hh, rng.range(0.26f, 0.36f));
            // the broad face of each stone looks at the centre
            if (std::fabs(std::cos(a)) < 0.7f && !fallen) std::swap(radii.x, radii.z);
            vec3 c = vec3(x, h + hh * 0.72f, z) * VPM;
            addPrim(P_ROCK, c, radii * VPM, 0, 0, Mat::StandingStone, 0, rng.next());
            if (i == 1) addPrim(P_ROCK, (c + prev) * 0.5f + vec3(0, 1.5f * VPM, 0), vec3(distance(vec2(c.x, c.z), vec2(prev.x, prev.z)) * 0.62f, 0.28f * VPM, 0.4f * VPM) , 0, 0, Mat::StandingStone, 0, rng.next());
            prev = c;
        }
        float ch = terrainHeight(kCircle.x, kCircle.y);
        addPrim(P_ROCK, vec3(kCircle.x, ch + 0.28f, kCircle.y) * VPM, vec3(1.1f, 0.42f, 0.7f) * VPM, 0, 0, Mat::StandingStoneDark, 0, rng.next());
        addPrim(P_BOXM, vec3(kCircle.x - 0.3f, ch + 0.58f, kCircle.y - 0.05f) * VPM, vec3(kCircle.x + 0.3f, ch + 0.72f, kCircle.y + 0.05f) * VPM, 0, 0, Mat::RuneGlow, BS_PLAIN, rng.next());
        addPrim(P_BOXM, vec3(kCircle.x - 0.05f, ch + 0.58f, kCircle.y - 0.3f) * VPM, vec3(kCircle.x + 0.05f, ch + 0.72f, kCircle.y + 0.3f) * VPM, 0, 0, Mat::RuneGlow, BS_PLAIN, rng.next());
        info.lights.push_back({ vec3(kCircle.x, ch + 1.3f, kCircle.y), vec3(0.25f, 1.5f, 0.9f) });
        addPrim(P_CAMPFIRE, ground(kCircle.x - 8.5f, kCircle.y - 3.f), vec3(0), 0, 0, 0, 0, rng.next());      // the goblins' fire outside the ring
        info.lights.push_back({ vec3(kCircle.x - 8.5f, terrainHeight(kCircle.x - 8.5f, kCircle.y - 3.f) + 0.5f, kCircle.y - 3.f), vec3(3.0f, 1.5f, 0.45f) });
    }
    // ---- a jetty and a hut on the lake shore ----
    {
        // on the west shore the jetty runs east into the water (js = 1); on the east shore everything is mirrored
        const float js = gPlan.jettySide < 0 ? 1.f : -1.f;
        float jx = kLake.x - js * (12.5f * gPlan.lakeScale + 9.f), jz = kLake.y - 2.f;
        for (int k = 0; k < 80 && lakeDist(jx, jz) > 1.0f; ++k) jx += js * 0.25f;
        float deck = kWaterY + 0.32f;
        auto bx = [&](PrimType t, vec3 lo, vec3 hi, uint8_t mat, int style) {       // a box given with x relative to an origin and mirrored by js
            addPrim(t, vec3(std::min(lo.x, hi.x), lo.y, lo.z) * VPM, vec3(std::max(lo.x, hi.x), hi.y, hi.z) * VPM, 0, 0, mat, (uint8_t)style, rng.next());
        };
        bx(P_BOXM, vec3(jx - js * 1.5f, deck - 0.08f, jz - 0.7f), vec3(jx + js * 6.2f, deck, jz + 0.7f), Mat::Plank, BS_PLANKS_Z);
        for (int i = 0; i < 4; ++i) for (int sgn = -1; sgn <= 1; sgn += 2) {
            vec3 b = vec3(jx + js * (-0.6f + i * 2.1f), kWaterY - 1.4f, jz + sgn * 0.62f) * VPM;
            addPrim(P_BEAM, b, b + vec3(0, (i == 3 ? 2.3f : 1.75f) * VPM, 0), 2.6f, 2.6f, Mat::PlankDark, 0, rng.next());
        }
        vec3 lp = vec3(jx + js * 5.7f, deck + 0.9f, jz + 0.62f);
        info.lights.push_back({ lp, kLampLight * 0.8f });
        addPrim(P_BOXM, (lp - vec3(0.08f, 0.2f, 0.08f)) * VPM, (lp + vec3(0.08f, 0.0f, 0.08f)) * VPM, 0, 0, Mat::WindowGlow, BS_PLAIN, rng.next());
        // the fisher's hut
        float hx = jx - js * 5.5f, hz = jz + 3.f, hy = terrainHeight(hx, hz);
        auto hb = [&](PrimType t, int style, uint8_t mat, float x0, float y0, float z0, float x1, float y1, float z1) {
            bx(t, vec3(hx + js * x0, hy + y0, hz + z0), vec3(hx + js * x1, hy + y1, hz + z1), mat, style);
        };
        hb(P_BOXM, BS_PLANKS_Y, Mat::Plank, -1.7f, -0.4f, -1.4f, 1.7f, 2.1f, 1.4f);
        hb(P_AIR, 0, 0, -1.55f, 0.05f, -1.25f, 1.55f, 2.1f, 1.25f);
        hb(P_AIR, 0, 0, 1.5f, 0.05f, -0.45f, 1.75f, 1.8f, 0.45f);                 // door toward the jetty
        hb(P_BOXM, BS_PLANKS_X, Mat::Plank, -1.55f, 0.0f, -1.25f, 1.55f, 0.05f, 1.25f);
        hb(P_BOXM, BS_WINDOW, 0, -0.35f, 0.9f, -1.42f, 0.35f, 1.6f, -1.36f);
        {   // a steep thatched roof, its boarded gables toward the water and the land
            vec3 ra = round(vec3(hx - 2.1f, hy + 2.1f, hz - 1.8f) * VPM), rb = round(vec3(hx + 2.1f, hy + 2.1f + 1.8f * 1.25f, hz + 1.8f) * VPM);
            addPrim(P_GABLE, ra, rb, 14, 4, Mat::Thatch, (uint8_t)(1 | (6 << 1)), rng.next());
        }
        hb(P_BOXM, BS_CRATE, 0, 1.9f, 0.0f, 1.0f, 2.5f, 0.6f, 1.6f);
        addPrim(P_CYLM, vec3(hx + js * 2.2f, hy, hz - 1.3f) * VPM, vec3(0), 11, 34, Mat::Plank, CS_BARREL, rng.next());
        info.lights.push_back({ vec3(hx, hy + 1.5f, hz), vec3(1.6f, 1.0f, 0.4f) });
    }

    // =========================== the abbey ruins, one over every dungeon ===========================
    for (size_t abbeyIndex = 0; abbeyIndex < gPlan.abbeys.size(); ++abbeyIndex) {
    gPlan.useAbbey((int)abbeyIndex);
    const float ay = kAbbeyY;
    auto V3 = [&](float x, float y, float z) { return vec3((kAbbey.x + x) * VPM, y * VPM, (kAbbey.y + z) * VPM); };
    auto box = [&](int style, uint8_t mat, float x0, float y0, float z0, float x1, float y1, float z1, float ra = 0) { addPrim(P_BOXM, V3(x0, y0, z0), V3(x1, y1, z1), ra, 0, mat, (uint8_t)style, rng.next()); };
    auto air = [&](float x0, float y0, float z0, float x1, float y1, float z1, int arch = 0) { addPrim(P_AIR, V3(x0, y0, z0), V3(x1, y1, z1), 0, 0, 0, (uint8_t)arch, rng.next()); };
    auto cyl = [&](int style, uint8_t mat, float x, float y, float z, float R, float H) { addPrim(P_CYLM, V3(x, y, z), vec3(0), R * VPM, H * VPM, mat, (uint8_t)style, rng.next()); };
    auto torch = [&](float x, float y, float z, float k = 1.f) {
        addPrim(P_TORCH, V3(x, y, z), vec3(0), 0, 0, Mat::TorchWood, 0, rng.next());
        info.lights.push_back({ vec3(kAbbey.x + x, y + 0.48f, kAbbey.y + z), kTorchLight * k });
    };
    auto sconce = [&](float x, float y, float z, float k = 1.f) {            // a torch in an iron bracket on a wall
        box(BS_PLAIN, Mat::Iron, x - 0.06f, y - 0.06f, z - 0.06f, x + 0.06f, y, z + 0.06f);
        torch(x, y, z, k);
    };
    auto rubble = [&](float x, float y, float z, float r, uint8_t mat) { addPrim(P_ROCK, V3(x, y + r * 0.35f, z), vec3(r * rng.range(0.9f, 1.4f), r * rng.range(0.5f, 0.8f), r * rng.range(0.8f, 1.3f)) * VPM, 0, 0, mat, 0, rng.next()); };
    auto skull = [&](float x, float y, float z) { addPrim(P_SKULL, V3(x, y + 0.09f, z), vec3(0), rng.range(4.0f, 5.0f), 0, Mat::Bone, 0, rng.next()); };
    auto bone = [&](float x, float y, float z) {
        float an = rng.f() * 6.28f, L = rng.range(0.25f, 0.5f);
        vec3 a = V3(x, y + 0.03f, z);
        addPrim(P_BONE, a, a + vec3(std::cos(an), 0, std::sin(an)) * (L * VPM), rng.range(0.8f, 1.3f), 0, Mat::Bone, 0, rng.next());
    };
    // nave walls, ragged with age; the west gable still stands to its full height
    box(BS_RUIN, 0, -9.6f, ay - 0.6f, -5.1f, 9.6f, ay + 5.4f, -4.5f, 150);
    box(BS_RUIN, 0, -9.6f, ay - 0.6f, 4.5f, 9.6f, ay + 5.4f, 5.1f, 170);
    box(BS_RUIN, 0, -9.6f, ay - 0.6f, -5.1f, -9.0f, ay + 7.6f, 5.1f, 60);
    box(BS_RUIN, 0, 9.0f, ay - 0.6f, -5.1f, 9.6f, ay + 4.6f, 5.1f, 130);
    air(-9.7f, ay, -0.9f, -8.9f, ay + 2.7f, 0.9f, 1);                       // west door
    air(-9.7f, ay + 3.6f, -0.7f, -8.9f, ay + 6.0f, 0.7f, 1);                // the window over it
    air(8.9f, ay + 1.2f, -0.9f, 9.7f, ay + 4.4f, 0.9f, 1);                  // east window
    for (int i = 0; i < 5; ++i) {                                           // lancet windows down both sides
        float wx = -6.8f + i * 3.4f;
        air(wx - 0.45f, ay + 1.3f, -5.2f, wx + 0.45f, ay + 4.1f, -4.4f, 2);
        air(wx - 0.45f, ay + 1.3f, 4.4f, wx + 0.45f, ay + 4.1f, 5.2f, 2);
    }
    for (int i = 0; i < 4; ++i) for (int sgn = -1; sgn <= 1; sgn += 2) {     // two rows of pillars, most of them broken
        float px = -6.6f + i * 3.6f, pz = sgn * 2.6f;
        if (px > 0.2f && px < 8.6f && std::fabs(pz) < 1.9f) continue;
        float ph = (i + (sgn > 0)) % 3 == 0 ? 4.6f : rng.range(0.7f, 3.2f);
        cyl(CS_MASON, 0, px, ay, pz, 0.33f, ph);
        box(BS_MASON, 0, px - 0.45f, ay, pz - 0.45f, px + 0.45f, ay + 0.25f, pz + 0.45f);
        if (ph < 3.f) for (int k = 0; k < 3; ++k) rubble(px + rng.range(-1.3f, 1.3f), ay, pz + rng.range(-1.0f, sgn > 0 ? 0.2f : 1.0f), rng.range(0.14f, 0.34f), Mat::CastleStone);
    }
    for (int i = 0; i < 26; ++i) {                                          // fallen stone inside and out
        float x = rng.range(-12.f, 12.f), z = rng.range(-7.5f, 7.5f);
        if (x > 0.3f && x < 8.6f && std::fabs(z) < 1.8f) continue;
        if (x < -8.f && std::fabs(z) < 1.5f) continue;
        if (z > 3.0f && z < 4.5f && std::fabs(x) < 9.f) continue;                 // keep the south aisle clear to walk
        rubble(x, terrainHeight(kAbbey.x + x, kAbbey.y + z), z, rng.range(0.1f, 0.3f), (i & 3) == 0 ? Mat::CastleStoneDark : Mat::CastleStone);
    }
    // a round bell tower at the north-west corner, open to the sky
    addPrim(P_TOWER, V3(-9.3f, ay - 0.8f, -6.9f), vec3(30, 12, 0), 2.1f * VPM, 7.6f * VPM, 0, 5, rng.next());
    addPrim(P_CYLM, V3(-9.3f, ay, -6.9f), vec3(0), 1.5f * VPM, 6.8f * VPM, 0, CS_PLAIN, rng.next());        // (placeholder replaced by air below)
    gPrims.back().type = P_AIR; gPrims.back().a = V3(-10.5f, ay, -8.1f); gPrims.back().b = V3(-8.1f, ay + 6.6f, -5.7f); gPrims.back().mat2 = 0; finishPrim(gPrims.back());
    air(-9.8f, ay, -5.8f, -8.8f, ay + 2.2f, -4.4f, 2);                      // its door into the nave
    // the altar step, and the stair down in front of it
    box(BS_PAVED, 0, 8.0f, ay, -2.6f, 9.0f, ay + 0.2f, 2.6f);
    // graves in the yard on the south side
    for (int i = 0; i < 16; ++i) {
        float x = -9.f + (i % 8) * 2.5f + rng.range(-0.4f, 0.4f), z = 7.2f + (i / 8) * 2.3f + rng.range(-0.3f, 0.3f);
        vec3 g0 = ground(kAbbey.x + x, kAbbey.y + z);
        addPrim(P_GRAVE, g0, vec3(0), rng.range(6.5f, 9.5f), rng.range(20.f, 32.f), 0, 0, rng.next() & ~1u);
        if (rng.f() < 0.3f) addPrim(P_SKULL, g0 + vec3(rng.range(-10, 10), 6, 14), vec3(0), 4.4f, 0, Mat::Bone, 0, rng.next());
    }
    torch(8.6f, ay + 0.2f, -1.9f); torch(8.6f, ay + 0.2f, 1.9f);
    torch(-10.4f, terrainHeight(kAbbey.x - 10.4f, kAbbey.y - 1.7f), -1.7f); torch(-10.4f, terrainHeight(kAbbey.x - 10.4f, kAbbey.y + 1.7f), 1.7f);

    // the dungeon under it is rolled by the rules (Sites.inl)
    buildAbbeyDungeon(info, seed, rng, (int)abbeyIndex);
    }
    gPlan.useAbbey(0);
}

// Trees and ground clutter over the whole land. What grows where follows the plan's biome fields:
// woodland (dense oak and pine), meadow (scattered trees, birches by the water, blossom) and heather moor
// (a lone birch or a dead tree here and there).
#include "Towers.inl"
#include "City.inl"
#include "TownKit.inl"
#include "Town.inl"
#include "Settle.inl"
#include "Pois.inl"

void placeTrees(Gen& g, uint32_t seed) {
    noise::Rng rng(seed ^ 0xA5A5u);
    auto gh = [](float x, float z) { return terrainHeight(x, z) * VPM; };
    auto ground = [&](float x, float z) { return vec3(x * VPM, gh(x, z), z * VPM); };
    const float X1 = kWorldX - 2.6f, Z1 = kWorldZ - 2.6f;
    const float area = kWorldX * kWorldZ / (153.6f * 153.6f);        // clutter counts below are for the 154 m land
    auto count = [&](int n) { return (int)(n * area); };
    auto mushrooms = [&](float x, float z) {
        int nm = rng.irange(2, 5);
        for (int i = 0; i < nm; ++i) {
            float a = rng.f() * 6.28f, d = rng.range(0.6f, 1.4f);
            addPrim(P_MUSHROOM, ground(x + std::cos(a) * d, z + std::sin(a) * d), vec3(0), rng.range(2.5f, 6.f), rng.range(3.f, 7.f), Mat::MushCap, 0, rng.next());
        }
    };
    int n = 0, nForest = 0, nMeadow = 0, nMoor = 0, nDeep = 0, nSwamp = 0;
    // How close the woods stand. 0: one tree to a place, as the woods once were. 1 (the usual): the open woods get a
    // second tree in most places and young poles between, the deep forests dead stems between the giants. VX_WOODS=0 (set when the world is made) brings the thinner woods back.
    const char* woodsEnv = getenv("VX_WOODS");
    const bool thick = !woodsEnv || atoi(woodsEnv) > 0;
    // a place beside (x, z) where one more tree may stand: clear of roads, water, walls and the bare hill tops
    auto beside = [&](float x, float z, float lo, float hi, vec2& q) {
        const float a = rng.f() * 6.2832f, d = rng.range(lo, hi);
        q = vec2(x + std::cos(a) * d, z + std::sin(a) * d);
        if (q.x < 2.f || q.y < 2.f || q.x > X1 || q.y > Z1 || keepClear(q.x, q.y, 1.6f, 1.2f) || castleBox(q.x, q.y) < 13.5f) return false;
        float hl, bd, by, bw;
        terrainHeight(q.x, q.y, &hl);
        if (hl > 0.15f || torAmount(q.x, q.y) > 0.05f || length(q - mouthNear(q)) < 8.f || length(q - kSpawn) < 5.f) return false;
        return !(gPlan.brookAt(q.x, q.y, bd, by, bw) && bd < bw + 1.6f);
    };
    float cell = 7.3f;
    for (float gz = 2.f; gz < Z1; gz += cell) for (float gx = 2.f; gx < X1; gx += cell) {
        float x = gx + rng.range(0.5f, cell - 0.5f), z = gz + rng.range(0.5f, cell - 0.5f);
        uint32_t pick = rng.next();
        float roll = rng.f();
        if (x > X1 || z > Z1) continue;
        vec2 p(x, z);
        float hill;
        float h = terrainHeight(x, z, &hill);
        if (length(p - kSpawn) < 5.f || length(p - mouthNear(p)) < 8.f || torAmount(x, z) > 0.05f) continue;
        if (hill > 0.15f) {                                              // a few pines on the hill top
            float ra = gPlan.rangeAmount(x, z);
            if (ra > 0.15f && !gPlan.landH.empty()) continue;            // the island's ranges: this is the bare rock from the crags up (the woods below are placed with the rest)
            if (ra > 0.15f && ra >= hill - 0.01f) {                      // a range: pines clothe its foot, up to the crags
                if (ra > worldgen::kCragAt - 0.03f || roll > 0.6f || keepClear(x, z, 2.2f)) continue;
                makeTree(rng, x, z, h, true);
                ++n; ++nForest;
                continue;
            }
            if (hill < 0.9f || roll > 0.35f || distToPath(p) < 2.8f) continue;
            makeTree(rng, x, z, h, true);
            ++n; ++nForest;
            continue;
        }
        float forest;
        Biome b = biomeAt(x, z, &forest);
        if (keepClear(x, z, 2.2f, b == B_FOREST || b == B_DEEP ? 1.2f : 2.2f) || castleBox(x, z) < 13.5f) continue;
        float bd, by, bw;
        if (gPlan.brookAt(x, z, bd, by, bw) && bd < bw + 1.6f) continue;      // no tree stands in a brook
        // Up the slopes the wood changes: broadleaves give way to pines, the pines thin out, and above the tree line
        // the ground is bare. (The plain lies at about 12 m.)
        bool upland = false;
        if (!gPlan.landH.empty() && h > 25.f) {
            float line = 40.f + 4.f * fbm2(x * 0.013f + 21.f, z * 0.013f, 2);
            if (h > line || roll < smoothstep(line - 10.f, line, h)) continue;
            upland = true;
            if (b == B_MEADOW || b == B_MOOR) { if ((pick & 7) > 1) continue; makeTree(rng, x, z, h, true); ++n; ++nMeadow; continue; }   // a lone pine on a bare slope
        }
        if (b == B_SWAMP) {                                              // the swamp: its own trees, dead ones, birches on the firmer ground
            if (gPlan.swampIn(x, z) < 5.f) continue;
            int k = (int)(pick & 7);
            if (k < 3) makeSwampTree(rng, x, z, h);
            else if (k == 3 || k == 4) makeDeadTree(rng, x, z, h);
            else if (k == 5 && h > kWaterY + 0.1f) makeBirch(rng, x, z, h);
            else continue;
            ++nSwamp;
        } else if (lakeDist(x, z) < 9.f) {                               // the marsh: dead trees and birches
            if ((pick & 3) == 0) makeDeadTree(rng, x, z, h); else if ((pick & 3) == 1) makeBirch(rng, x, z, h); else continue;
        } else if (b == B_DEEP) {                                        // the deep forest: great trees, close together
            // Giants stand in nearly half the places and a few trees of the common size among them; young poles fill
            // the gaps. (Leaves are what a forest costs to hold in memory: this one must not hold many more than the open woods.)
            int k = (int)((pick >> 20) & 15);
            if (k < 7) makeGiant(rng, x, z, h, ((pick >> 8) & 255) < 84 || upland);
            else if (k < 9) makeTree(rng, x, z, h, ((pick >> 8) & 255) < 110);
            if (((pick >> 16) & 255) < 120) mushrooms(x, z);
            // The deep forest already holds as many leaves as memory allows, so what makes it closer is bare wood: dead
            // stems standing between the giants, three more to a place.
            int poles = thick ? 5 : 2;
            for (int i = 0; i < poles; ++i) {
                float x2 = x + rng.range(1.6f, 3.4f) * (rng.next() & 1 ? 1.f : -1.f), z2 = z + rng.range(1.6f, 3.4f) * (rng.next() & 1 ? 1.f : -1.f);
                if (x2 > 2.f && z2 > 2.f && x2 < X1 && z2 < Z1 && !keepClear(x2, z2, 1.2f, 1.2f)) { makePole(rng, x2, z2, terrainHeight(x2, z2), i >= 2); ++n; ++nDeep; }
            }
            if (k >= 9) continue;
            ++nDeep;
        } else if (b == B_FOREST) {
            // Once the wood thinned toward its edge over a wide belt, and most woods were all edge. Now only its very
            // rim is thinned and a wood is a wood up to it.
            if (thick ? roll < 0.03f || (forest < 0.03f && rng.f() > 0.5f) : roll < 0.12f || (forest < 0.12f && rng.f() > 0.35f + forest * 5.f)) continue;
            const bool pine = ((pick >> 8) & 255) < 102 || hill > 0.5f || upland || (h > 19.f && (pick & 1));
            makeTree(rng, x, z, h, pine);
            if (((pick >> 16) & 255) < 90) mushrooms(x, z);
            ++nForest;
            if (thick && forest >= 0.03f) {                              // inside the wood: a second tree in most places, and young poles between
                vec2 q;
                if (((pick >> 24) & 7) < 6 && beside(x, z, 2.6f, 3.8f, q)) { makeTree(rng, q.x, q.y, terrainHeight(q.x, q.y), ((pick >> 27) & 3) ? pine : !pine); ++n; ++nForest; }
                for (int i = 0; i < 2; ++i) if (beside(x, z, 1.5f, 3.6f, q)) { makePole(rng, q.x, q.y, terrainHeight(q.x, q.y)); ++n; ++nForest; }
            }
        } else if (b == B_MEADOW) {
            if ((pick & 15) < 4) continue;
            if (channelAt(x, z).d < 11.f || ((pick >> 4) & 7) == 0) makeBirch(rng, x, z, h);
            else makeTree(rng, x, z, h, ((pick >> 8) & 7) < 3, ((pick >> 12) & 7) == 0 ? (uint8_t)Mat::Blossom : (uint8_t)0);
            if (((pick >> 16) & 3) == 0) mushrooms(x, z);
            ++nMeadow;
        } else {
            if ((pick & 7) == 0) makeBirch(rng, x, z, h);                // a lone tree on the moor
            else if ((pick & 7) == 1) makeDeadTree(rng, x, z, h);
            else continue;
            ++nMoor;
        }
        ++n;
    }
    // ---- the floor of the deep forests: ferns everywhere, fallen trunks, mossy boulders ----
    for (const worldgen::Patch& t : gPlan.deepwoods) {
        const float R = t.r * 1.9f, cellArea = 4.f * R * R;
        auto spot = [&](float& x, float& z, float m) {
            x = t.c.x + rng.range(-R, R); z = t.c.y + rng.range(-R, R);
            return x > 4.f && z > 4.f && x < X1 - 1.f && z < Z1 - 1.f && gPlan.deepIn(x, z) > 10.f && hillAmount(x, z) < 0.2f && gPlan.rangeAmount(x, z) < 0.1f && !keepClear(x, z, m);
        };
        float x, z;
        for (int i = 0; i < (int)(cellArea / 7.f); ++i) if (spot(x, z, 0.4f))
            addPrim(P_FERN, ground(x, z), vec3(0), rng.range(8.f, 17.f), rng.range(6.f, 12.f), Mat::Fern, 0, rng.next());
        for (int i = 0; i < (int)(cellArea / 420.f); ++i) if (spot(x, z, 3.f)) {
            float a = rng.f() * 3.14f, L = rng.range(3.f, 6.5f), r = rng.range(0.28f, 0.5f) * VPM;
            vec2 d(std::cos(a) * L * 0.5f, std::sin(a) * L * 0.5f);
            addPrim(P_LOG, ground(x - d.x, z - d.y) + vec3(0, r * 0.55f, 0), ground(x + d.x, z + d.y) + vec3(0, r * 0.55f, 0), r, r * 0.85f, Mat::Bark, 0, rng.next());
            mushrooms(x, z);
        }
        for (int i = 0; i < (int)(cellArea / 300.f); ++i) if (spot(x, z, 1.f)) {
            float h = terrainHeight(x, z), r = rng.range(0.5f, 1.5f);
            addPrim(P_ROCK, vec3(x, h - r * 0.25f, z) * VPM, vec3(r * rng.range(0.9f, 1.4f), r * rng.range(0.55f, 0.9f), r * rng.range(0.9f, 1.4f)) * VPM, 0, 0, Mat::Stone, 0, rng.next());
        }
    }
    // ---- the swamps: half-sunk trunks ----
    for (const worldgen::Patch& t : gPlan.swamps) {
        const float R = t.r * 1.9f;
        for (int i = 0; i < (int)(4.f * R * R / 520.f); ++i) {
            float x = t.c.x + rng.range(-R, R), z = t.c.y + rng.range(-R, R);
            if (x < 4.f || z < 4.f || x > X1 - 1.f || z > Z1 - 1.f || gPlan.swampIn(x, z) < 6.f || keepClear(x, z, 2.f)) continue;
            float a = rng.f() * 3.14f, L = rng.range(2.4f, 5.f), r = rng.range(0.2f, 0.36f) * VPM;
            vec2 d(std::cos(a) * L * 0.5f, std::sin(a) * L * 0.5f);
            auto lie = [&](float px, float pz) { return vec3(px * VPM, std::max(terrainHeight(px, pz), kWaterY - 0.12f) * VPM + r * 0.4f, pz * VPM); };
            addPrim(P_LOG, lie(x - d.x, z - d.y), lie(x + d.x, z + d.y), r, r * 0.8f, Mat::BarkDark, 0, rng.next());
        }
    }
    // ---- boulders: everywhere, and many large ones about the tors ----
    for (int i = 0; i < count(150) + 25 * (int)gPlan.tors.size(); ++i) {
        int ti = i - count(150);
        float x, z;
        if (ti >= 0) { vec2 c = gPlan.tors[ti % gPlan.tors.size()].c; x = c.x + rng.range(-15.f, 15.f); z = c.y + rng.range(-15.f, 15.f); }
        else { x = rng.range(3.f, X1); z = rng.range(3.f, Z1); }
        if (x < 3 || x > X1 || z < 3 || z > Z1 || keepClear(x, z, 1.0f) || length(vec2(x, z) - kSpawn) < 4.f) continue;
        float h = terrainHeight(x, z), r = rng.range(0.35f, ti >= 0 ? 1.7f : 1.25f);
        if (hillAmount(x, z) > 0.4f) r *= 1.4f;
        vec3 radii = vec3(r * rng.range(0.9f, 1.4f), r * rng.range(0.55f, 0.95f), r * rng.range(0.9f, 1.4f)) * VPM;
        addPrim(P_ROCK, vec3(x, h - r * 0.2f, z) * VPM, radii, 0, 0, Mat::Stone, 0, rng.next());
    }
    // ---- bushes: gorse on the moor, some in flower or with berries elsewhere ----
    for (int i = 0; i < count(210); ++i) {
        float x = rng.range(3.f, X1), z = rng.range(3.f, Z1);
        if (keepClear(x, z, 0.8f) || torAmount(x, z) > 0.2f || hillAmount(x, z) > 0.3f) continue;
        float h = terrainHeight(x, z), r = rng.range(0.45f, 0.95f);
        uint32_t k = rng.next() % 5u;
        uint8_t flower = biomeAt(x, z) == B_MOOR ? (uint8_t)Mat::FlowerYellow
                       : (k == 0 ? (uint8_t)Mat::FlowerWhite : (k == 1 ? (uint8_t)Mat::Fruit : (k == 2 ? (uint8_t)Mat::Blossom : (uint8_t)0)));
        addPrim(P_BUSH, vec3(x, h + r * 0.35f, z) * VPM, vec3(0), r * VPM, 0, Mat::Leaf0, flower, rng.next());
    }
    // ---- ferns in the shade ----
    for (int i = 0; i < count(1350); ++i) {
        float x = rng.range(3.f, X1), z = rng.range(3.f, Z1);
        if (keepClear(x, z, 0.4f) || castleBox(x, z) < 10.f || torAmount(x, z) > 0.1f || hillAmount(x, z) > 0.3f || length(vec2(x, z) - mouthNear(vec2(x, z))) < 4.f) continue;
        if (fbm2(x * 0.08f, z * 0.08f, 2) < 0.02f && rng.f() < 0.72f) continue;       // mostly on the leaf litter under trees
        addPrim(P_FERN, ground(x, z), vec3(0), rng.range(7.f, 15.f), rng.range(5.f, 11.f), Mat::Fern, 0, rng.next());
    }
    // ---- pebbles: along the roads, the river banks, the moat and the tors ----
    for (int i = 0; i < count(2500); ++i) {
        float x = rng.range(3.f, X1), z = rng.range(3.f, Z1);
        float dp = std::min(distToPath(vec2(x, z)), std::fabs(channelAt(x, z).d - 3.6f));
        if (dp > 3.2f && torAmount(x, z) < 0.02f && rng.f() < 0.75f) continue;
        if (castleBox(x, z) < 0.5f || lakeDist(x, z) < 0.5f || hillAmount(x, z) > 0.3f) continue;
        float r = rng.range(1.6f, 5.0f);
        addPrim(P_ROCK, ground(x, z) + vec3(0, r * 0.2f, 0), vec3(r, r * rng.range(0.5f, 0.8f), r * rng.range(0.7f, 1.2f)), 0, 0, Mat::Pebble, 0, rng.next());
    }
    // ---- twigs under the trees and a few fallen logs ----
    for (int i = 0; i < count(500); ++i) {
        float x = rng.range(4.f, X1 - 1.f), z = rng.range(4.f, Z1 - 1.f);
        bool big = i < count(26);
        if (keepClear(x, z, big ? 3.f : 0.6f) || hillAmount(x, z) > 0.2f || torAmount(x, z) > 0.05f) continue;
        if (!big && biomeAt(x, z) == B_MOOR) continue;
        float a = rng.f() * 3.14f, L = big ? rng.range(2.4f, 4.5f) : rng.range(0.35f, 1.0f), r = big ? rng.range(0.2f, 0.36f) * VPM : rng.range(0.9f, 1.7f);
        vec2 d(std::cos(a) * L * 0.5f, std::sin(a) * L * 0.5f);
        addPrim(P_LOG, ground(x - d.x, z - d.y) + vec3(0, r * 0.55f, 0), ground(x + d.x, z + d.y) + vec3(0, r * 0.55f, 0), r, r * (big ? 0.9f : 0.6f), Mat::Bark, 0, rng.next());
    }
    // ---- tall flower spikes in the woods and meadows ----
    static const uint8_t spikes[5] = { Mat::Blossom, Mat::FlowerBlue, Mat::FlowerWhite, Mat::FlowerYellow, Mat::FlowerRed };
    for (int i = 0; i < count(260); ++i) {
        float x = rng.range(3.f, X1), z = rng.range(3.f, Z1);
        if (keepClear(x, z, 0.3f) || hillAmount(x, z) > 0.25f || torAmount(x, z) > 0.05f || biomeAt(x, z) == B_MOOR) continue;
        uint8_t col = spikes[rng.next() % 5u];
        int cnt = rng.irange(3, 8);
        for (int k = 0; k < cnt; ++k) {
            float sx = x + rng.range(-0.5f, 0.5f), sz = z + rng.range(-0.5f, 0.5f);
            addPrim(P_STALK, ground(sx, sz), vec3(0), 0, rng.range(16.f, 34.f), col, 0, rng.next());
        }
    }
    // ---- stumps with roots and mushrooms ----
    for (int i = 0; i < count(46); ++i) {
        float x = rng.range(4.f, X1 - 1.f), z = rng.range(4.f, Z1 - 1.f);
        if (keepClear(x, z, 1.2f) || hillAmount(x, z) > 0.2f || torAmount(x, z) > 0.05f || biomeAt(x, z) == B_MOOR) continue;
        vec3 g0 = ground(x, z);
        float R = rng.range(9.f, 15.f), H = rng.range(9.f, 20.f);
        addPrim(P_CYLM, g0 - vec3(0, 6, 0), vec3(0), R, H + 6, 0, CS_STUMP, rng.next());
        for (int k = 0; k < 4; ++k) {
            float a = k * 1.571f + rng.f();
            addPrim(P_TRUNK, g0 + vec3(0, 5, 0), g0 + vec3(std::cos(a) * R * 2.1f, -5, std::sin(a) * R * 2.1f), R * 0.38f, 1.5f, Mat::Bark, 0, rng.next());
        }
        for (int k = 0; k < 3; ++k) {
            float a = rng.f() * 6.28f;
            addPrim(P_MUSHROOM, ground(x + std::cos(a) * (R + 5) / VPM, z + std::sin(a) * (R + 5) / VPM), vec3(0), rng.range(2.f, 4.f), rng.range(2.f, 5.f), Mat::MushCap, 0, rng.next());
        }
    }
    // ---- saplings in the clearings ----
    for (int i = 0; i < count(90); ++i) {
        float x = rng.range(3.f, X1), z = rng.range(3.f, Z1);
        if (keepClear(x, z, 1.5f) || hillAmount(x, z) > 0.2f || torAmount(x, z) > 0.05f || castleBox(x, z) < 12.f || biomeAt(x, z) == B_MOOR) continue;
        float h = terrainHeight(x, z);
        uint32_t s = rng.next();
        vec3 base = vec3(x, h - 0.1f, z) * VPM, top = base + vec3(rng.range(-6, 6), rng.range(0.9f, 1.7f) * VPM, rng.range(-6, 6));
        addPrim(P_TRUNK, base, top, 2.2f, 1.2f, Mat::Bark, 0, s);
        addPrim(P_LEAVES, top + vec3(0, 6, 0), vec3(0), rng.range(0.32f, 0.55f) * VPM, 0, Mat::Leaf2, 0, s + 1);
    }
    printf("  placed %d trees (%d woodland, %d deep forest, %d meadow, %d moor, %d swamp), %zu primitives\n", n, nForest, nDeep, nMeadow, nMoor, nSwamp, gPrims.size());
}

void buildColumns(Gen& g, int threads) {
    g.cols.resize((size_t)g.n.x * g.n.y);
    // The height of every column of the tile and of a rim of 25 cm around it, worked out once: the slope of the
    // ground is read off the same grid.
    const int RIM = 10, hx = g.n.x + 2 * RIM, hz = g.n.y + 2 * RIM;
    std::vector<float> H((size_t)hx * hz), HL((size_t)hx * hz);
    {
        std::atomic<int> row{0};
        auto work = [&]() {
            for (int z; (z = row++) < hz;) for (int x = 0; x < hx; ++x)
                H[(size_t)z * hx + x] = terrainHeight((g.o.x + x - RIM + 0.5f) / VPM, (g.o.y + z - RIM + 0.5f) / VPM, &HL[(size_t)z * hx + x]);
        };
        std::vector<std::thread> th;
        for (int i = 0; i < threads; ++i) th.emplace_back(work);
        for (auto& t : th) t.join();
    }
    auto Hat = [&](int x, int z) { return H[(size_t)(z - g.o.y + RIM) * hx + (x - g.o.x + RIM)]; };
    std::atomic<int> row{g.o.y};
    auto work = [&]() {
        for (int z; (z = row++) < g.o.y + g.n.y;) {
            for (int x = g.o.x; x < g.o.x + g.n.x; ++x) {
                float mx = (x + 0.5f) / VPM, mz = (z + 0.5f) / VPM;
                float hill = HL[(size_t)(z - g.o.y + RIM) * hx + (x - g.o.x + RIM)];
                float h = Hat(x, z);
                Column c{ h * VPM, S_GRASS, 0, 0, 0, 0, 0, 0 };
                bool special = false;
                if (gPlan.waterNear(mx, mz)) {
                    float dB = castleBox(mx, mz);
                    vec2 q = abs(vec2(mx, mz) - kCastle);
                    if (dB <= 0.15f) {
                        special = true;
                        float inner = std::max(q.x, q.y);
                        if (dB > -0.6f) c.surf = S_MASON;
                        else if (inner < 12.2f) {
                            bool raised;
                            cobble(x, z, &raised);
                            c.surf = S_COBBLE;
                            if (raised) c.h += 1.f;
                            if (!raised && inner < 10.3f && (noise::hash2i(x, z, 21) % 23u) == 0 && fbm2(mx * 0.4f, mz * 0.4f, 2) > 0.22f) c.blade = (uint8_t)(1 + noise::hash2i(x, z, 22) % 4u);   // weeds in the joints
                        } else {
                            c.surf = S_LAWN;
                            if (noise::hash2f(x, z, 23) < 0.6f) c.blade = (uint8_t)(1 + noise::hash2i(x, z, 24) % 3u);
                        }
                    } else if (c.h < (float)kWaterTop && gPlan.coast(mx, mz) < 2.f) {     // the sea: waves run in toward the shore
                        special = true;
                        vec2 fl = -gPlan.seaward(mx, mz);
                        c.surf = S_BED;
                        c.water = (uint8_t)(1 + ((int)std::floor(std::atan2(fl.y, fl.x) / 0.7853982f + 0.5f) & 7));
                    } else if (c.h < (float)kWaterTop) {
                        special = true;
                        Channel ch = channelAt(mx, mz);
                        c.surf = S_BED;
                        int dir = (int)std::floor(std::atan2(ch.flow.y, ch.flow.x) / 0.7853982f + 0.5f) & 7;
                        float depth = (float)kWaterTop - c.h;
                        uint32_t hh = noise::hash2i(x, z, 31);
                        float clump = fbm2(mx * 0.35f, mz * 0.35f, 2);
                        bool bog = ch.d > 12.5f && gPlan.swampIn(mx, mz) > 0.f;       // the still, dark water of a swamp
                        if (bog) { c.surf = S_PEAT; dir = (int)(4.f + 4.f * perlin2(mx * 0.02f, mz * 0.02f)) & 7; }
                        c.water = (uint8_t)(1 + dir);
                        if (bog && depth < 20.f && clump > 0.1f && (hh & 7) < 3) {             // reed beds stand in its shallows
                            c.kind = 1;
                            c.blade = (uint8_t)(depth + 12 + (hh >> 8) % 24u);
                            if (((hh >> 16) % 5u) == 0) c.flower = Mat::ReedHead;
                        } else if (bog) { if (depth > 4.f) c.kind = 2; }                           // lily pads on the open pools
                        else if (depth < 16.f && clump > 0.05f && (hh & 3) == 0) {                 // reeds and cattails in the shallows
                            c.kind = 1;
                            c.blade = (uint8_t)(depth + 14 + (hh >> 8) % 20u);
                            if (((hh >> 16) % 5u) == 0) c.flower = Mat::ReedHead;
                        } else if (ch.moat && depth > 12.f) c.kind = 2;
                    } else if (gPlan.coast(mx, mz) < 17.f + 3.f * perlin2(mx * 0.15f, mz * 0.15f) && c.h < (float)kWaterTop + 26.f) {
                        special = true;                                     // the beach
                        c.surf = S_SHORE;
                    } else {
                        Channel ch = channelAt(mx, mz);
                        if (ch.d < 4.2f && c.h < (float)kWaterTop + 9.f) {
                            special = true;
                            c.surf = S_SHORE;
                            uint32_t hh = noise::hash2i(x, z, 32);
                            if (fbm2(mx * 0.35f, mz * 0.35f, 2) > 0.0f && (hh & 7) < 3) {
                                c.kind = 1;
                                c.blade = (uint8_t)(10 + (hh >> 8) % 18u);
                                if (((hh >> 16) % 6u) == 0) c.flower = Mat::ReedHead;
                            }
                        }
                    }
                }
                {   // a brook: running water over a bed of gravel, at its own level
                    float bd, by, bw; vec2 fl;
                    if (!c.water && !gPlan.brooks.empty() && gPlan.brookAt(mx, mz, bd, by, bw, &fl) && bd < bw + 2.2f) {
                        int top = (int)std::lround(by * VPM);
                        if (c.h < (float)top && top > kWaterTop) {
                            special = true;
                            c.surf = S_BED; c.kind = 0; c.blade = 0; c.flower = 0;
                            c.water = (uint8_t)(1 + ((int)std::floor(std::atan2(fl.y, fl.x) / 0.7853982f + 0.5f) & 7));
                            c.wtop = (int16_t)top;
                        } else if (!special && bd < bw + 0.75f + 0.25f * perlin2(mx * 0.8f, mz * 0.8f) && c.h < (float)top + 6.f) { special = true; c.surf = S_BED; }      // the wet gravel of its banks
                    }
                }
                const int paving = !special && gPlan.townBox(mx, mz) < 0.5f ? pavingAt(mx, mz) : 0;
                if (paving == 2) { special = true; c.surf = S_PATH; }      // a village's streets are trodden earth
                if (paving == 1) {                                         // the streets of a town are cobbled
                    special = true;
                    bool raised;
                    cobble(x, z, &raised);
                    c.surf = S_COBBLE;
                    if (raised) c.h += 1.f;
                    if (!raised && (noise::hash2i(x, z, 21) % 41u) == 0 && fbm2(mx * 0.4f, mz * 0.4f, 2) > 0.25f) c.blade = (uint8_t)(1 + noise::hash2i(x, z, 22) % 3u);
                }
                // slope from neighbors
                float sx = Hat(x + RIM, z) - Hat(x - RIM, z);
                float sz = Hat(x, z + RIM) - Hat(x, z - RIM);
                float slope = std::sqrt(sx * sx + sz * sz) / 0.5f;
                float dp = distToPath(vec2(mx, mz));
                float entr = length(vec2(mx, mz) - mouthNear(vec2(mx, mz)));
                if (special) {}
                else if (h > kSnowLine + 2.f * perlin2(mx * 0.2f, mz * 0.2f) && slope < 1.3f) c.surf = S_SNOW;
                else if (slope > 0.9f || (hill > 0.35f && slope > 0.55f)) c.surf = S_ROCK;
                else if (hill > 0.3f) c.surf = fbm2(mx * 0.25f, mz * 0.25f, 3) > 0.05f ? S_MOSSROCK : S_ROCK;
                else if (dp < 1.1f + 0.3f * perlin2(mx * 0.5f, mz * 0.5f)) c.surf = S_PATH;
                else if (fbm2(mx * 0.08f, mz * 0.08f, 2) > 0.18f) c.surf = S_LITTER;
                bool heath = false;
                if (!special && (c.surf == S_GRASS || c.surf == S_LITTER)) {
                    float da = length((vec2(mx, mz) - gPlan.abbeyNear(vec2(mx, mz))) / vec2(1.25f, 1.f));
                    float dl = gPlan.waterNear(mx, mz) ? lakeDist(mx, mz) : 1e9f;
                    auto onMoor = [&]() { return gPlan.forest(mx, mz) <= 0 && gPlan.moor(mx, mz) + 0.07f * perlin2(mx * 0.21f, mz * 0.21f) > 0; };
                    if (da < 8.2f) {                                         // the abbey floor and yard
                        special = true; c.surf = S_FLAGS;
                        if ((noise::hash2i(x, z, 61) % 29u) == 0 && fbm2(mx * 0.5f, mz * 0.5f, 2) > 0.1f) c.blade = (uint8_t)(2 + noise::hash2i(x, z, 62) % 5u);
                    } else if (dl < 9.f + 3.f * perlin2(mx * 0.2f, mz * 0.2f) || (gPlan.waterNear(mx, mz) && gPlan.swampIn(mx, mz) > 2.5f)) {   // the marsh round the lake, the peat of the swamps
                        special = true; c.surf = S_PEAT;
                        uint32_t hh = noise::hash2i(x, z, 63);
                        float clump = fbm2(mx * 0.3f + 7.f, mz * 0.3f, 2);
                        // (thinner over the wide swamps than round a lake: tall grass on every column fills the brick pool)
                        if (clump > -0.12f && (dl < 12.f ? (hh & 3) != 0 : (hh & 7) < 3)) { c.kind = 4; c.blade = (uint8_t)(5 + (hh >> 8) % (clump > 0.15f ? 14u : 7u)); }
                        else if ((hh & 31) == 0) { c.blade = 3; c.flower = Mat::FlowerWhite; }           // bog cotton
                    } else if (fbm2(mx * 0.05f + 11.f, mz * 0.05f, 3) > -0.06f && onMoor()) heath = true;
                }
                // the floor of the deep forest: leaf mould and moss in the shade, hardly a blade of grass
                bool deepFloor = !special && !heath && (c.surf == S_GRASS || c.surf == S_LITTER) && gPlan.deepIn(mx, mz) > 10.f;
                if (deepFloor) c.surf = fbm2(mx * 0.21f + 3.f, mz * 0.21f, 2) > 0.2f ? S_MOSSROCK : S_LITTER;
                if (heath) {                                                 // heather moor: purple in bloom, with grass between
                    c.surf = fbm2(mx * 0.2f, mz * 0.2f, 2) > 0.3f ? S_LITTER : S_GRASS;
                    float patch = fbm2(mx * 0.22f + 5.f, mz * 0.22f, 3);
                    uint32_t hh = noise::hash2i(x, z, 64);
                    if (patch > 0.02f && (hh & 7) < 6 && dp > 1.3f) { c.kind = 3; c.blade = (uint8_t)(4 + (hh >> 8) % (patch > 0.2f ? 8u : 5u)); special = true; }
                }
                if (c.surf == S_GRASS || (c.surf == S_LITTER && noise::hash2f(x, z, 5) < 0.25f)) {
                    float clump = fbm2(mx * 0.18f, mz * 0.18f, 3);
                    float dens = clamp(0.30f + 0.9f * clump, 0.03f, 0.8f);
                    if (dp < 1.8f) dens *= 0.3f;
                    if (deepFloor) dens *= 0.4f;
                    if (entr < 3.0f) dens = 0;
                    uint32_t hh = noise::hash2i(x, z, 11);
                    if (noise::hashToFloat(hh) < dens && c.kind != 3) {
                        float tall = clamp(0.5f + clump * 1.5f, 0.2f, 1.f);
                        c.blade = (uint8_t)(2 + (int)(((hh >> 8) % 7) * tall) + (int)(5 * tall));
                        uint32_t fh = (hh >> 16) & 1023;
                        float fz = perlin2(mx * 0.3f + 50.f, mz * 0.3f);
                        if (deepFloor) {}                                    // no flowers in the shade
                        else if (fh < 14 && fz > 0.1f) c.flower = fz > 0.35f ? Mat::FlowerYellow : ((fh & 1) ? Mat::FlowerRed : Mat::FlowerWhite);
                        else if (fh < 22 && fz < -0.2f) c.flower = Mat::FlowerBlue;
                        if (c.flower) c.blade = (uint8_t)std::max<int>(c.blade, 9);
                        c.dry = perlin2(mx * 0.1f + 9.f, mz * 0.1f) > 0.35f;
                    }
                }
                if (!c.blade && c.surf == S_LITTER && !special) {                      // fallen leaves on the forest floor
                    uint32_t lh = noise::hash2i(x, z, 41);
                    if ((lh % 100u) < 9) { c.blade = 1; c.flower = (lh >> 8) & 3 ? Mat::LeafAutumn : Mat::Leaf0; }
                }
                g.cols[(size_t)(z - g.o.y) * g.n.x + (x - g.o.x)] = c;
            }
        }
    };
    std::vector<std::thread> th;
    for (int i = 0; i < threads; ++i) th.emplace_back(work);
    for (auto& t : th) t.join();

    g.bcx = g.n.x / 8; g.bcz = g.n.y / 8;
    g.bMin.assign((size_t)g.bcx * g.bcz, 1e9f);
    g.bMax.assign((size_t)g.bcx * g.bcz, -1e9f);
    for (int z = 0; z < g.n.y; ++z) for (int x = 0; x < g.n.x; ++x) {
        const Column& c = g.cols[(size_t)z * g.n.x + x];
        size_t bi = (size_t)(z >> 3) * g.bcx + (x >> 3);
        g.bMin[bi] = std::min(g.bMin[bi], c.h);
        g.bMax[bi] = std::max(g.bMax[bi], std::ceil(c.h) + c.blade);
        if (c.water) g.bMax[bi] = std::max(g.bMax[bi], (float)(c.wtop ? c.wtop : kWaterTop) + 2.f);
    }
    g.bMin3 = g.bMin;
    for (int z = 0; z < g.bcz; ++z) for (int x = 0; x < g.bcx; ++x) {
        float m = 1e9f;
        for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) {
            int xx = clamp(x + dx, 0, g.bcx - 1), zz = clamp(z + dz, 0, g.bcz - 1);
            m = std::min(m, g.bMin[(size_t)zz * g.bcx + xx]);
        }
        g.bMin3[(size_t)z * g.bcx + x] = m;
    }
}

void binToCells(Gen& g) {
    ivec3 cd = g.world->cdim;
    g.cellPrims.clear(); g.cellCave.clear();
    auto bin = [&](vec3 bmin, vec3 bmax, int idx, std::unordered_map<int, std::vector<int>>& dst) {
        bmin.y += (float)kLiftVox; bmax.y += (float)kLiftVox;
        ivec3 a = clamp(ivec3(floor(bmin / 64.f)), ivec3(0), cd - 1);
        ivec3 b = clamp(ivec3(floor(bmax / 64.f)), ivec3(0), cd - 1);
        for (int z = a.z; z <= b.z; ++z) for (int y = a.y; y <= b.y; ++y) for (int x = a.x; x <= b.x; ++x)
            dst[g.world->coarseIndex(x, y, z)].push_back(idx);
    };
    for (int i = 0; i < (int)gPrims.size(); ++i) bin(gPrims[i].bmin, gPrims[i].bmax, i, g.cellPrims);
    for (int i = 0; i < (int)gCave.size(); ++i) bin(gCave[i].bmin, gCave[i].bmax, i, g.cellCave);
}

bool gFineStructures = true;

// Can the primitive put anything into the box lo..hi? Its bounding box, and for round things the distance to the axis.
inline bool reaches(const Prim& p, vec3 lo, vec3 hi) {
    if (p.bmax.x < lo.x || p.bmin.x > hi.x || p.bmax.y < lo.y || p.bmin.y > hi.y || p.bmax.z < lo.z || p.bmin.z > hi.z) return false;
    if (p.type == P_CYLM || p.type == P_TOWER) {
        float dx = std::max(std::max(lo.x - p.a.x, p.a.x - hi.x), 0.f), dz = std::max(std::max(lo.z - p.a.z, p.a.z - hi.z), 0.f);
        if (p.type == P_CYLM && p.mat2 == CS_DCOL) return std::max(dx, dz) <= p.ra * 0.70f + 1.f;
        float R = p.ra + (p.type == P_TOWER ? 5.f : 2.5f);
        return dx * dx + dz * dz <= R * R;
    }
    if (p.type == P_VOID) {                                       // the raw walls of a cavern
        const float side = std::min(std::min(lo.x - p.a.x, p.b.x - hi.x), std::min(lo.z - p.a.z, p.b.z - hi.z));
        return std::min(side, (p.b.y - hi.y) * 1.6f) > p.ra + 16.f || voidEdge(p, (lo + hi) * 0.5f) > -voidSlack(length(hi - lo) * 0.5f);
    }
    if (p.type == P_COLOSS) return colossusWhole(p, lo, hi) != 3;
    if (p.type == P_GRAND && (p.mat2 == GS_SPAN || p.mat2 == GS_CRAG)) return grandWhole(p, lo, hi) != 3;
    if (p.type == P_GRAND && p.mat2 == GS_CLUSTER) {
        const float cx = (p.a.x + p.b.x) * 0.5f, cz = (p.a.z + p.b.z) * 0.5f, R = (p.b.x - p.a.x) * 0.5f;
        if (lo.y < p.a.y + R * 0.6f || hi.y > p.b.y - R * 1.4f) return true;
        const float dx = std::max(std::max(lo.x - cx, cx - hi.x), 0.f), dz = std::max(std::max(lo.z - cz, cz - hi.z), 0.f);
        return dx * dx + dz * dz <= (R * 0.76f + 6.f) * (R * 0.76f + 6.f);
    }
    if (p.type == P_LEAVES || p.type == P_BUSH) {                 // a ball of foliage, not the cube around it
        vec3 d = max(max(lo - p.a, p.a - hi), vec3(0.f));
        return dot(d, d) <= p.ra * p.ra * 1.0609f;
    }
    if (p.type == P_CONE) {                                       // a pine's skirt: widest at its foot
        float dx = std::max(std::max(lo.x - p.b.x, p.b.x - hi.x), 0.f), dz = std::max(std::max(lo.z - p.b.z, p.b.z - hi.z), 0.f);
        float t = clamp((p.a.y - lo.y) / std::max(p.a.y - p.b.y, 1.f), 0.f, 1.f);
        float r = p.ra * t * 1.1f + 1.f;
        return dx * dx + dz * dz <= r * r;
    }
    if (p.type == P_STAIRS) {                                     // the air over a flight of steps
        int len = (int)((p.mat2 < 2) ? p.b.x - p.a.x : p.b.z - p.a.z);
        float alongMax = p.mat2 == 0 ? hi.x - p.a.x : p.mat2 == 1 ? p.b.x - lo.x : p.mat2 == 2 ? hi.z - p.a.z : p.b.z - lo.z;
        int steps = std::max(1, (int)(p.b.y - p.a.y) / 8), run = std::max(1, len / steps);
        float top = p.a.y + (float)(std::min(steps, (int)std::max(alongMax, 0.f) / run + 1) * 8);
        if (lo.y >= top + 1.f) return false;
    }
    if (p.type == P_AIR && p.mat2) {                              // the stone left standing outside the round of an arch
        bool alongX = p.mat2 == 1;
        float hw = (alongX ? p.b.z - p.a.z : p.b.x - p.a.x) * 0.5f, c = (alongX ? p.a.z + p.b.z : p.a.x + p.b.x) * 0.5f, sy = p.b.y - hw;
        if (lo.y > sy) {
            float l = alongX ? lo.z : lo.x, h = alongX ? hi.z : hi.x;
            float d = std::max(std::max(l - c, c - h), 0.f), dy = lo.y - sy;
            if (d * d + dy * dy > hw * hw) return false;
        }
    }
    return true;
}
std::atomic<long> gStatBrick{0}, gStatFine{0}, gStatFineKept{0}, gStatCells{0};

// The material of a box lo..hi that lies wholly inside a plain block of stone (or lava) which nothing built later
// reaches into: such a place is uniform. Called with a margin of one brick, so its neighbours are solid too and it is never seen.
inline uint8_t insideSolid(vec3 lo, vec3 hi, const std::vector<int>& prims) {
    for (int k = (int)prims.size() - 1; k >= 0; --k) {
        const Prim& p = gPrims[prims[k]];
        if (!reaches(p, lo, hi)) continue;
        if (p.type == P_CYLM && p.mat2 == CS_DCOL) {              // the heart of a column's shaft
            float dx = std::max(std::fabs(lo.x - p.a.x), std::fabs(hi.x - p.a.x)), dz = std::max(std::fabs(lo.z - p.a.z), std::fabs(hi.z - p.a.z));
            bool in = std::sqrt(dx * dx + dz * dz) < p.ra * 0.62f - 1.f && lo.y >= p.a.y + 36.f && hi.y <= p.a.y + p.rb - 40.f;
            return in ? (uint8_t)Mat::DwarfStone : (uint8_t)0;
        }
        if (p.type == P_GRAND && p.mat2 == GS_CLUSTER) {
            const float cx = (p.a.x + p.b.x) * 0.5f, cz = (p.a.z + p.b.z) * 0.5f, R = (p.b.x - p.a.x) * 0.5f;
            const float dx = std::max(std::fabs(lo.x - cx), std::fabs(hi.x - cx)), dz = std::max(std::fabs(lo.z - cz), std::fabs(hi.z - cz));
            return std::sqrt(dx * dx + dz * dz) < R * 0.53f && lo.y >= p.a.y && hi.y <= p.b.y ? (uint8_t)Mat::DwarfStone : (uint8_t)0;
        }
        if (p.type == P_COLOSS) return colossusWhole(p, lo, hi) == 2 ? (uint8_t)Mat::StandingStone : (uint8_t)0;
        if (p.type == P_GRAND) { const int w = grandWhole(p, lo, hi); return w == 2 ? (uint8_t)Mat::DwarfStone : w == 4 ? (uint8_t)Mat::CaveRock : (uint8_t)0; }
        if (p.type == P_STAIRS && p.mat == 2) {                   // the mass under a flight of steps
            if (!(p.a.x <= lo.x && p.a.y <= lo.y && p.a.z <= lo.z && p.b.x >= hi.x && p.b.z >= hi.z)) return 0;
            int len = (int)((p.mat2 < 2) ? p.b.x - p.a.x : p.b.z - p.a.z);
            float alongMin = p.mat2 == 0 ? lo.x - p.a.x : p.mat2 == 1 ? p.b.x - hi.x : p.mat2 == 2 ? lo.z - p.a.z : p.b.z - hi.z;
            int steps = std::max(1, (int)(p.b.y - p.a.y) / 8), run = std::max(1, len / steps);
            float top = p.a.y + (float)(std::min(steps, (int)alongMin / run + 1) * 8);
            return hi.y < top - 2.f ? (uint8_t)Mat::DwarfStone : (uint8_t)0;
        }
        if (p.type != P_BOXM || !(p.a.x <= lo.x && p.a.y <= lo.y && p.a.z <= lo.z && p.b.x >= hi.x && p.b.y >= hi.y && p.b.z >= hi.z)) return 0;
        switch (p.mat2) {
            case BS_DWARF: case BS_DWFLOOR: return Mat::DwarfStone;
            case BS_LAVA: return Mat::Lava;
            case BS_PLAIN: return p.mat >= Mat::Water0 && p.mat < Mat::Water0 + 8 ? (uint8_t)0 : p.mat;
            case BS_DUNGEON: return Mat::DungeonStone;
            default: return 0;
        }
    }
    return 0;
}

// True when the box lo..hi lies wholly inside a plain carved room and nothing built later reaches into it:
// such a place is empty and need not be sampled voxel by voxel (the great halls are mostly this).
inline bool insideAir(vec3 lo, vec3 hi, const std::vector<int>& prims) {
    for (int k = (int)prims.size() - 1; k >= 0; --k) {
        const Prim& p = gPrims[prims[k]];
        if (!reaches(p, lo, hi)) continue;
        if (p.type == P_GRAND) return grandWhole(p, lo, hi) == 1;
        if (p.type == P_VOID) return lo.y >= p.a.y && hi.y < p.b.y && voidEdge(p, (lo + hi) * 0.5f) > voidSlack(length(hi - lo) * 0.5f);
        if (p.type != P_AIR || !(p.a.x <= lo.x && p.a.y <= lo.y && p.a.z <= lo.z && p.b.x >= hi.x && p.b.y >= hi.y && p.b.z >= hi.z)) return false;
        if (p.mat2 == 0) return true;
        // under an arch: the two upper edges of the box must lie inside the round
        bool alongX = p.mat2 == 1;
        float hw = (alongX ? p.b.z - p.a.z : p.b.x - p.a.x) * 0.5f, c = (alongX ? p.a.z + p.b.z : p.a.x + p.b.x) * 0.5f, sy = p.b.y - hw;
        if (hi.y <= sy) return true;
        float d0 = (alongX ? lo.z : lo.x) - c, d1 = (alongX ? hi.z : hi.x) - c, dy = hi.y - sy;
        return d0 * d0 + dy * dy < hw * hw && d1 * d1 + dy * dy < hw * hw;
    }
    return false;
}

// What one coarse cell generates before it is placed in the pools.
struct CellOut {
    uint32_t cval = 0;                    // coarse entry when the cell is uniform
    bool paged = false;
    uint32_t page[512];                   // empty, SOLID|mat, or 0x40000000 | local brick index
    std::vector<uint8_t> bricks;          // local bricks, 512 bytes each
    std::vector<uint8_t> fineFlag;        // per local brick: has a fine brick
    std::vector<uint32_t> fine;           // fine bitmaps in the order of the flagged bricks
};

// Generates the cells c0..c1 (world coarse cells, c1 exclusive) from the columns in g and places them in the
// world's pools. Bricks nobody can ever see (fully solid, with six fully solid neighbours) become uniform
// entries; bricks with a fine brick go to the fine zone of the pool.
void generateRegion(Gen& g, ivec3 c0, ivec3 c1, int threads) {
    VoxelWorld& w = *g.world;
    ivec3 rn = c1 - c0;
    int total = rn.x * rn.y * rn.z;
    std::vector<CellOut> cells((size_t)total);
    std::atomic<int> next{0};
    auto work = [&]() {
        std::vector<uint8_t> brickBuf(512), baseBuf(512);
        uint32_t fbits[VoxelWorld::FINE_WORDS];
        for (int li; (li = next++) < total;) {
            int cx = c0.x + li % rn.x, cy = c0.y + (li / rn.x) % rn.y, cz = c0.z + li / (rn.x * rn.y);
            CellOut& out = cells[li];
            ivec3 co(cx * 64, cy * 64 - kLiftVox, cz * 64);        // generator space
            const auto& prims = g.prims(w.coarseIndex(cx, cy, cz));
            static const std::vector<int> kNoCaves;
            const auto& cavesHere = g.caves(w.coarseIndex(cx, cy, cz));
            // solid rock well away from any cave needs no cave sampling
            const auto& caves = !cavesHere.empty() && caveSdf(vec3(co) + vec3(32), cavesHere) > 104.f ? kNoCaves : cavesHere;
            float cmin = 1e9f, cmax = -1e9f;
            for (int bz = 0; bz < 8; ++bz) for (int bx = 0; bx < 8; ++bx) {
                size_t bi = g.bi(cx * 8 + bx, cz * 8 + bz);
                cmin = std::min(cmin, g.bMin[bi]); cmax = std::max(cmax, g.bMax[bi]);
            }
            if (prims.empty() && caves.empty() && (float)co.y >= cmax) { out.cval = 0; continue; }
            if (!prims.empty() && insideAir(vec3(co) - vec3(1), vec3(co) + vec3(65), prims)) { out.cval = 0; continue; }
            if (!prims.empty()) { uint8_t sm = insideSolid(vec3(co) - vec3(8), vec3(co) + vec3(72), prims); if (sm) { out.cval = SOLID_BIT | sm; continue; } }
            if (prims.empty() && !caves.empty() && caveSdf(vec3(co) + vec3(32), caves) < -90.f) { out.cval = 0; continue; }   // deep inside a cavern
            if (prims.empty() && caves.empty() && (float)(co.y + 64) < cmin - 48.f) { out.cval = SOLID_BIT | Mat::Stone; continue; }
            int nBricks = 0;
            for (int bz = 0; bz < 8; ++bz) for (int by = 0; by < 8; ++by) for (int bx = 0; bx < 8; ++bx) {
                ivec3 bo = co + ivec3(bx, by, bz) * 8;
                size_t bi = g.bi(bo.x >> 3, bo.z >> 3);
                uint32_t entry;
                bool primNear = false;
                for (int pi : prims) {
                    const Prim& p = gPrims[pi];
                    if (reaches(p, vec3(bo) - vec3(1), vec3(bo) + vec3(9))) { primNear = true; break; }
                }
                bool caveNear = false;
                for (int ei : caves) {
                    const CaveElem& e = gCave[ei];
                    if (!(e.bmax.x < bo.x || e.bmin.x > bo.x + 8 || e.bmax.y < bo.y || e.bmin.y > bo.y + 8 || e.bmax.z < bo.z || e.bmin.z > bo.z + 8)) { caveNear = true; break; }
                }
                float cs = caveNear ? caveSdf(vec3(bo) + vec3(4), caves) : 0.f;
                if (cs > 48.f) caveNear = false;
                if (!primNear && cs < -48.f) entry = 0;                                       // open cavern
                else if (!primNear && !caveNear && (float)bo.y >= g.bMax[bi]) entry = 0;
                else if (primNear && insideAir(vec3(bo) - vec3(1), vec3(bo) + vec3(9), prims)) entry = 0;
                else if (uint8_t sm = primNear ? insideSolid(vec3(bo) - vec3(8), vec3(bo) + vec3(16), prims) : (uint8_t)0) entry = SOLID_BIT | sm;
                else if (!primNear && !caveNear && (float)(bo.y + 8) < g.bMin[bi] - 40.f) entry = SOLID_BIT | strata(bo.x, bo.y, bo.z);
                else {
                    static const std::vector<int> kNone;
                    genBrick(g, bo, primNear ? prims : kNone, caveNear ? caves : kNone, brickBuf.data(), baseBuf.data());
                    ++gStatBrick; if (primNear) ++gStatFine;
                    bool fine = primNear && gFineStructures && genFine(bo, prims, baseBuf.data(), brickBuf.data(), fbits);
                    if (fine) ++gStatFineKept;
                    uint8_t first = brickBuf[0];
                    bool uniform = true;
                    for (int i = 1; i < 512; ++i) if (brickBuf[i] != first) { uniform = false; break; }
                    if (uniform && !fine) entry = first ? (SOLID_BIT | first) : 0;
                    else {
                        out.fineFlag.push_back(fine ? 1 : 0);
                        if (fine) out.fine.insert(out.fine.end(), fbits, fbits + VoxelWorld::FINE_WORDS);
                        entry = 0x40000000u | (uint32_t)nBricks++;  // temp local index
                        out.bricks.insert(out.bricks.end(), brickBuf.begin(), brickBuf.end());
                    }
                }
                out.page[bx + by * 8 + bz * 64] = entry;
            }
            bool uni = true;
            for (int i = 1; i < 512; ++i) if (out.page[i] != out.page[0]) { uni = false; break; }
            if (uni && !(out.page[0] & 0x40000000u)) out.cval = out.page[0];
            else out.paged = true;
        }
    };
    {
        std::vector<std::thread> th;
        for (int i = 0; i < threads; ++i) th.emplace_back(work);
        for (auto& t : th) t.join();
    }
    // ---- hidden bricks ----
    ivec3 bn = rn * 8;
    std::vector<uint8_t> full((size_t)bn.x * bn.y * bn.z, 0);
    auto fidx = [&](int x, int y, int z) { return (size_t)x + (size_t)bn.x * ((size_t)y + (size_t)bn.y * z); };
    auto isLocal = [](uint32_t e) { return (e & 0xC0000000u) == 0x40000000u; };
    for (int li = 0; li < total; ++li) {
        const CellOut& c = cells[li];
        int lx = li % rn.x, ly = (li / rn.x) % rn.y, lz = li / (rn.x * rn.y);
        for (int i = 0; i < 512; ++i) {
            bool f = false;
            if (!c.paged) f = (c.cval & SOLID_BIT) != 0;
            else {
                uint32_t e = c.page[i];
                if (e & SOLID_BIT) f = true;
                else if (isLocal(e)) {
                    uint32_t b = e & 0x3FFFFFFFu;
                    f = !c.fineFlag[b];
                    const uint8_t* p = &c.bricks[(size_t)b * 512];
                    for (int k = 0; k < 512 && f; ++k) if (!p[k]) f = false;
                }
            }
            full[fidx(lx * 8 + (i & 7), ly * 8 + ((i >> 3) & 7), lz * 8 + (i >> 6))] = f;
        }
    }
    // outside the region the neighbour is unknown and counts as open, except beyond the edge of the land
    auto isFull = [&](int x, int y, int z) {
        if (x < 0 || y < 0 || z < 0 || x >= bn.x || y >= bn.y || z >= bn.z) {
            int wx = c0.x * 8 + x, wy = c0.y * 8 + y, wz = c0.z * 8 + z;
            return wx < 0 || wy < 0 || wz < 0 || wx >= w.cdim.x * 8 || wy >= w.cdim.y * 8 || wz >= w.cdim.z * 8;
        }
        return full[fidx(x, y, z)] != 0;
    };
    size_t collapsed = 0, nNormal = 0, nFine = 0;
    for (int li = 0; li < total; ++li) {
        CellOut& c = cells[li];
        if (!c.paged) continue;
        int lx = li % rn.x, ly = (li / rn.x) % rn.y, lz = li / (rn.x * rn.y);
        for (int i = 0; i < 512; ++i) {
            uint32_t& e = c.page[i];
            if (!isLocal(e)) continue;
            int x = lx * 8 + (i & 7), y = ly * 8 + ((i >> 3) & 7), z = lz * 8 + (i >> 6);
            if (full[fidx(x, y, z)] && isFull(x - 1, y, z) && isFull(x + 1, y, z) && isFull(x, y - 1, z) && isFull(x, y + 1, z) && isFull(x, y, z - 1) && isFull(x, y, z + 1)) {
                e = SOLID_BIT | c.bricks[(size_t)(e & 0x3FFFFFFFu) * 512];
                ++collapsed;
            } else if (c.fineFlag[e & 0x3FFFFFFFu]) ++nFine; else ++nNormal;
        }
    }
    // ---- into the pools ----
    std::vector<std::pair<uint32_t, uint32_t>> runsN, runsF;
    {
        std::lock_guard<std::mutex> lk(w.allocMutex);
        if (!w.brickFree.take((uint32_t)nNormal, runsN) || !w.fineFree.take((uint32_t)nFine, runsF)) {
            fprintf(stderr, "[worldgen] out of brick pool (%zu + %zu fine needed)\n", nNormal, nFine);
            std::exit(1);
        }
    }
    size_t rN = 0, oN = 0, rF = 0, oF = 0;
    auto nextSlot = [](std::vector<std::pair<uint32_t, uint32_t>>& runs, size_t& r, size_t& o) { uint32_t b = runs[r].first + (uint32_t)o; if (++o >= runs[r].second) { ++r; o = 0; } return b; };
    for (int li = 0; li < total; ++li) {
        CellOut& c = cells[li];
        int cx = c0.x + li % rn.x, cy = c0.y + (li / rn.x) % rn.y, cz = c0.z + li / (rn.x * rn.y);
        int ci = w.coarseIndex(cx, cy, cz);
        w.coarseLive[ci] = 1;
        if (!c.paged) { w.coarse[ci] = c.cval; continue; }
        std::vector<int> fineOrder(c.fineFlag.size(), -1);
        { int k = 0; for (size_t b = 0; b < c.fineFlag.size(); ++b) if (c.fineFlag[b]) fineOrder[b] = k++; }
        for (int i = 0; i < 512; ++i) {
            uint32_t& e = c.page[i];
            if (!isLocal(e)) continue;
            uint32_t lb = e & 0x3FFFFFFFu;
            uint32_t b;
            if (c.fineFlag[lb]) {
                b = nextSlot(runsF, rF, oF);
                memcpy(&w.fineBits[(size_t)w.fineOf(b) * VoxelWorld::FINE_WORDS], &c.fine[(size_t)fineOrder[lb] * VoxelWorld::FINE_WORDS], VoxelWorld::FINE_WORDS * 4);
            } else b = nextSlot(runsN, rN, oN);
            memcpy(&w.bricks[(size_t)b * 512], &c.bricks[(size_t)lb * 512], 512);
            e = b;
        }
        bool uni = (c.page[0] == 0 || (c.page[0] & SOLID_BIT));
        for (int i = 1; i < 512 && uni; ++i) uni = c.page[i] == c.page[0];
        if (uni) { w.coarse[ci] = c.page[0]; continue; }
        uint32_t pg = w.addPage(c.page, (uint32_t)ci);
        if (!pg) { fprintf(stderr, "[worldgen] out of pages\n"); std::exit(1); }
        w.coarse[ci] = pg;
    }
    (void)collapsed;
}

// Stamp a primitive into the world (only into air unless overwrite).
void stamp(const GenView& w, const Prim& p, bool overwrite) {
    ivec3 a = max(ivec3(floor(p.bmin)), w.lo()), b = min(ivec3(ceil(p.bmax)), w.hi());
    for (int z = a.z; z <= b.z; ++z) for (int y = a.y; y <= b.y; ++y) for (int x = a.x; x <= b.x; ++x) {
        uint8_t m = evalPrim(p, vec3(x + 0.5f, y + 0.5f, z + 0.5f), x, y, z);
        if (!m || m == kAir) continue;
        if (!overwrite && w.get(x, y, z) != 0) continue;
        w.set(x, y, z, m);
    }
}

// Decorates the cave system in use (useCave).
void decorateCaves(const GenView& w, WorldInfo& info, uint32_t seed) {
    noise::Rng rng(seed ^ 0xC0FFEEu ^ ((uint32_t)gCaveNow * 0x9E3779B9u));
    std::vector<Prim> deco;
    auto mk = [&](PrimType t, vec3 a, vec3 b, float ra, float rb, uint8_t mat) {
        Prim p{ t, a, b, ra, rb, mat, 0, rng.next() };
        finishPrim(p);
        deco.push_back(p);
    };
    auto isCaveMat = [](uint8_t m) {
        return m == Mat::CaveRock || m == Mat::CaveRockDark || m == Mat::CaveWet || m == Mat::Limestone || m == Mat::Gravel || m == Mat::Moss;
    };
    int stal = 0, cry = 0, torches = 0;
    for (int ei0 = gCaveFirst; ei0 < gCaveEnd; ++ei0) {
        const CaveElem& e = gCave[ei0];
        if (e.type == 2 || gCaveElemRoom[(size_t)ei0] == -2) continue;
        vec3 c = e.type == 1 ? e.a : (e.a + e.b) * 0.5f;
        vec3 ext = e.type == 1 ? e.b : vec3(std::max(std::fabs(e.b.x - e.a.x), 60.f), 0, std::max(std::fabs(e.b.z - e.a.z), 60.f)) * 0.5f;
        // what the chamber's die showed decides its look: crystals where there is treasure or magic, bones where something lairs
        const worldgen::SiteRoom* room = gCaveElemRoom[(size_t)ei0] >= 0 ? &gCaveLayout.rooms[(size_t)gCaveElemRoom[(size_t)ei0]] : nullptr;
        const int rd = room ? worldgen::detailIndex(room->type, 0, room->a) : 0;
        bool grotto = ei0 == gGrotto || (room && (room->type == worldgen::RT_TREASURE || (room->type == worldgen::RT_MINOR && rd == 4) || (room->type == worldgen::RT_MAJOR && rd == 3)));
        bool lair = ei0 == gLair || (room && (room->type == worldgen::RT_BOSS || room->type == worldgen::RT_SOLO));
        if (room && room->type == worldgen::RT_MAJOR && rd == 1) info.lights.push_back({ c / VPM + vec3(0, -0.6f, 0), vec3(0.5f, 1.5f, 0.25f) });      // toxic vapors
        int nSpikes = e.type == 1 ? 26 : 6;
        for (int i = 0; i < nSpikes; ++i) {
            vec3 o = c + vec3(rng.range(-0.8f, 0.8f) * ext.x, 0, rng.range(-0.8f, 0.8f) * ext.z);
            o.y = c.y;
            bool up = rng.f() < 0.6f;
            RayHit h = w.raycast(o / VPM, vec3(0, up ? 1 : -1, 0), 8.f);
            if (!h.hit || !isCaveMat(h.mat)) continue;
            vec3 hp = vec3(h.voxel) + vec3(0.5f);
            float len = (up ? rng.range(0.25f, 1.4f) : rng.range(0.2f, 0.8f)) * VPM;
            float r = rng.range(0.07f, 0.2f) * VPM * (up ? 1.f : 1.4f);
            vec3 base = hp + vec3(0, up ? 3 : -3, 0);
            mk(P_SPIKE, base, base + vec3(0, up ? -len : len, 0), r, 0.6f, Mat::Limestone);
            ++stal;
        }
        // a stand of stalagmites on the floor of the larger hollows: a spike of limestone to bump into, the model (PK_STALAG) over it
        for (int k = 0; k < (e.type == 1 ? 3 : 1); ++k) {
            vec3 o = c + vec3(rng.range(-0.75f, 0.75f) * ext.x, 0, rng.range(-0.75f, 0.75f) * ext.z);
            if (length(vec2(o.x - c.x, o.z - c.z)) < 1.6f * VPM) continue;                 // not in the middle, where the way through runs
            RayHit h = w.raycast(o / VPM, vec3(0, -1, 0), 8.f);
            if (!h.hit || h.normal.y != 1 || !isCaveMat(h.mat)) continue;
            const vec3 hp = vec3(h.voxel) + vec3(0.5f, 1.f, 0.5f);
            const float size = rng.range(1.3f, 2.3f);
            mk(P_SPIKE, hp - vec3(0, 3, 0), hp + vec3(0, size * 0.8f * VPM, 0), size * 0.2f * VPM, 0.6f, Mat::Limestone);
            info.props.push_back(hp / VPM); info.props.push_back(vec3((float)PK_STALAG, rng.range(0.f, 6.28f), size));
        }
        if (grotto || lair || e.type == 1) {
            int clusters = grotto ? 9 : (lair ? 4 : 2);
            for (int k = 0; k < clusters; ++k) {
                vec3 dir = normalize(vec3(rng.range(-1, 1), rng.range(-0.8f, 0.4f), rng.range(-1, 1)));
                RayHit h = w.raycast(c / VPM, dir, 10.f);
                if (!h.hit) continue;
                vec3 n = vec3(h.normal);
                vec3 hp = vec3(h.voxel) + vec3(0.5f);
                uint8_t cm = (grotto && rng.f() < 0.5f) || lair ? Mat::CrystalPurple : Mat::CrystalBlue;
                int nc = rng.irange(3, 7);
                for (int j = 0; j < nc; ++j) {
                    vec3 d = normalize(n + vec3(rng.range(-0.6f, 0.6f), rng.range(-0.3f, 0.6f), rng.range(-0.6f, 0.6f)));
                    vec3 base = hp + vec3(rng.range(-6, 6), rng.range(-2, 2), rng.range(-6, 6)) - n * 3.f;
                    float L = rng.range(0.3f, 1.1f) * VPM, r = rng.range(0.05f, 0.13f) * VPM;
                    mk(P_CRYSTAL, base, base + d * L, r, 0, cm);
                }
                vec3 col = cm == Mat::CrystalPurple ? vec3(1.2f, 0.4f, 2.2f) : vec3(0.3f, 0.9f, 2.4f);
                info.lights.push_back({ (hp + n * 12.f) / VPM, col });
                ++cry;
            }
            // glowing mushrooms on the floor
            for (int k = 0; k < (grotto ? 6 : 3); ++k) {
                vec3 o = c + vec3(rng.range(-0.7f, 0.7f) * ext.x, 0, rng.range(-0.7f, 0.7f) * ext.z);
                RayHit h = w.raycast(o / VPM, vec3(0, -1, 0), 8.f);
                if (!h.hit || h.normal.y != 1) continue;
                vec3 hp = vec3(h.voxel) + vec3(0.5f, 1.f, 0.5f);
                for (int j = 0; j < 5; ++j)
                    mk(P_GLOWSHROOM, hp + vec3(rng.range(-12, 12), 0, rng.range(-12, 12)), vec3(0), rng.range(2.f, 4.f), rng.range(2.f, 5.f), Mat::GlowShroom);
                info.lights.push_back({ (hp + vec3(0, 10, 0)) / VPM, vec3(0.2f, 0.9f, 0.7f) });
                // a great cluster among them, drawn as a model (PK_SHROOMS); it is soft, the hero walks through it
                if (k < (grotto ? 3 : 1)) { info.props.push_back(hp / VPM); info.props.push_back(vec3((float)PK_SHROOMS, rng.range(0.f, 6.28f), grotto ? rng.range(0.8f, 1.5f) : rng.range(0.6f, 0.95f))); }
            }
            // old bones on the floor: a heap in the troll's lair, a few elsewhere
            for (int k = 0; k < (lair ? 9 : 2); ++k) {
                vec3 o = c + vec3(rng.range(-0.6f, 0.6f) * ext.x, 0, rng.range(-0.6f, 0.6f) * ext.z);
                RayHit h = w.raycast(o / VPM, vec3(0, -1, 0), 8.f);
                if (!h.hit || h.normal.y != 1) continue;
                vec3 hp = vec3(h.voxel) + vec3(0.5f, 1.f, 0.5f);
                int nb = rng.irange(3, 7);
                for (int j = 0; j < nb; ++j) {
                    vec3 a = hp + vec3(rng.range(-14, 14), 1.2f, rng.range(-14, 14));
                    float an = rng.f() * 6.2832f, L = rng.range(6.f, 15.f);
                    mk(P_BONE, a, a + vec3(std::cos(an) * L, rng.range(0.f, 2.f), std::sin(an) * L), rng.range(0.8f, 1.3f), 0, Mat::Bone);
                }
                if (rng.f() < (lair ? 0.8f : 0.4f)) mk(P_SKULL, hp + vec3(rng.range(-8, 8), 3.4f, rng.range(-8, 8)), vec3(0), rng.range(4.0f, 5.2f), 0, Mat::Bone);
            }
        }
        // torches along tunnels
        if (e.type == 0) {
            float L = length(e.b - e.a) / VPM;
            int n = std::max(1, (int)(L / 6.5f));
            for (int i = 0; i < n; ++i) {
                float t = (i + 0.5f) / n;
                vec3 p = mix(e.a, e.b, t);
                float r = mix(e.ra, e.rb, t);
                vec3 dir = normalize(e.b - e.a);
                vec3 side = normalize(cross(dir, vec3(0, 1, 0))) * ((i & 1) ? 1.f : -1.f);
                vec3 o = p + vec3(0, -0.62f * r + 1.5f * VPM, 0);
                RayHit h = w.raycast(o / VPM, side, 5.f);
                if (!h.hit) continue;
                vec3 tp = vec3(h.voxel) + vec3(0.5f) - side * 4.f;
                tp.y -= 6;
                mk(P_TORCH, tp, vec3(0), 0, 0, Mat::TorchWood);
                info.lights.push_back({ (tp + vec3(0, 19, 0) - side * 6.f) / VPM, vec3(3.2f, 1.5f, 0.45f) });
                ++torches;
            }
        }
    }
    // A pair of torches flanking the cave mouth.
    {
        vec2 in = gPlan.caveDir(vec2(0, 1)), sd = gPlan.caveDir(vec2(1, 0));       // into the hill, and across the mouth
        for (int k = -1; k <= 1; k += 2) {
            vec3 side(sd.x * k, 0, sd.y * k);
            vec3 o = vec3(kEntrance.x + in.x * 1.5f, 12.3f, kEntrance.z + in.y * 1.5f);
            RayHit h = w.raycast(o, side, 6.f);
            if (!h.hit) continue;
            vec3 tp = vec3(h.voxel) + vec3(0.5f) - side * 4.f - vec3(0, 6, 0);
            mk(P_TORCH, tp, vec3(0), 0, 0, Mat::TorchWood);
            info.lights.push_back({ (tp + vec3(0, 19, 0) - side * 6.f) / VPM, vec3(3.2f, 1.5f, 0.45f) });
        }
    }
    // ---- second pass: mine timbers and hanging roots near the mouth, cobwebs, the troll's hoard ----
    int webs = 0, frames = 0;
    for (size_t ei = (size_t)gCaveFirst; ei < (size_t)gCaveEnd; ++ei) {
        const CaveElem& e = gCave[ei];
        if (e.type != 0 || gCaveElemRoom[ei] == -2) continue;
        vec3 dir = normalize(e.b - e.a), side = normalize(cross(dir, vec3(0, 1, 0)));
        float L = length(e.b - e.a);
        if (ei < (size_t)gCaveFirst + 2) {
            int n = std::max(2, (int)(L / (3.2f * VPM)));
            for (int i = 0; i < n; ++i) {
                float t = (i + 0.5f) / n, r = mix(e.ra, e.rb, t);
                vec3 c = mix(e.a, e.b, t);
                float fy = c.y - 0.62f * r - 6.f, ty = c.y + 0.64f * r;
                vec3 l = c + side * r * 0.9f, rr = c - side * r * 0.9f;
                mk(P_BEAM, vec3(l.x, fy, l.z), vec3(l.x, ty, l.z), 3.4f, 0, i & 1 ? Mat::Plank : Mat::PlankDark);
                mk(P_BEAM, vec3(rr.x, fy, rr.z), vec3(rr.x, ty, rr.z), 3.4f, 0, i & 1 ? Mat::PlankDark : Mat::Plank);
                mk(P_BEAM, vec3(l.x, ty, l.z) + side * 8.f, vec3(rr.x, ty, rr.z) - side * 8.f, 3.6f, 0, Mat::Plank);
                mk(P_BEAM, vec3(l.x, ty - 11.f, l.z), vec3(l.x, ty, l.z) - side * 11.f, 2.2f, 0, Mat::PlankDark);       // braces
                mk(P_BEAM, vec3(rr.x, ty - 11.f, rr.z), vec3(rr.x, ty, rr.z) + side * 11.f, 2.2f, 0, Mat::PlankDark);
                ++frames;
            }
            for (int i = 0; i < 16; ++i) {                       // roots through the roof
                vec3 o = mix(e.a, e.b, rng.f()) + side * rng.range(-0.6f, 0.6f) * e.ra;
                RayHit h = w.raycast(o / VPM, vec3(0, 1, 0), 4.f);
                if (!h.hit) continue;
                vec3 top = vec3(h.voxel) + vec3(0.5f, 2.f, 0.5f);
                vec3 mid = top + vec3(rng.range(-4, 4), -rng.range(8.f, 22.f), rng.range(-4, 4));
                mk(P_BEAM, top, mid, 1.3f, 0, Mat::ReedHead);      // soft material: roots brush past, they do not block the way
                mk(P_BEAM, mid, mid + vec3(rng.range(-5, 5), -rng.range(6.f, 18.f), rng.range(-5, 5)), 0.9f, 0, Mat::ReedHead);
            }
        }
        for (int i = 0; i < 2; ++i) {                            // cobwebs high in the corners
            float t = rng.range(0.15f, 0.85f), r = mix(e.ra, e.rb, t);
            float sgn = rng.f() < 0.5f ? -1.f : 1.f;
            vec3 c = mix(e.a, e.b, t) + side * sgn * r * 0.55f + vec3(0, r * 0.38f, 0);
            Prim p{ P_WEB, c, dir, rng.range(12.f, 22.f), 0, Mat::Cobweb, 0, rng.next() };
            finishPrim(p); deco.push_back(p); ++webs;
        }
        for (int k = 0; k < 2; ++k) {                            // more glowing fungi along the tunnels
            vec3 o = mix(e.a, e.b, rng.f()) + side * rng.range(-0.5f, 0.5f) * e.ra;
            RayHit h = w.raycast(o / VPM, vec3(0, -1, 0), 6.f);
            if (!h.hit || h.normal.y != 1) continue;
            vec3 hp = vec3(h.voxel) + vec3(0.5f, 1.f, 0.5f);
            for (int j = 0; j < 4; ++j) mk(P_GLOWSHROOM, hp + vec3(rng.range(-9, 9), 0, rng.range(-9, 9)), vec3(0), rng.range(1.6f, 3.2f), rng.range(2.f, 4.f), Mat::GlowShroom);
        }
    }
    // a hoard in the chamber the site is entered for, a chest wherever a die showed treasure
    for (size_t ri = 0; ri < gCaveLayout.rooms.size(); ++ri) {
        const worldgen::SiteRoom& room = gCaveLayout.rooms[ri];
        if (!room.objective && room.type != worldgen::RT_TREASURE) continue;
        const CaveElem& e = gCave[(size_t)gCaveRoomElem[ri]];
        vec2 off = gPlan.caveDir(vec2(0.42f, -0.42f)) * std::min(e.b.x, e.b.z) / VPM;
        for (const CavePit& p : gCavePits) if (p.room == (int)ri && length(vec2(p.c.x, p.c.z) - (vec2(e.a.x, e.a.z) / VPM + off)) < 4.5f) off = -off;
        RayHit h = w.raycast(e.a / VPM + vec3(off.x, 0, off.y), vec3(0, -1, 0), 8.f);
        if (!h.hit) continue;
        vec3 hp = vec3(h.voxel) + vec3(0.5f, 1.f, 0.5f);
        auto bx = [&](vec3 a, vec3 b, uint8_t mat, int style) { Prim p{ P_BOXM, hp + a, hp + b, 0, 0, mat, (uint8_t)style, rng.next() }; finishPrim(p); deco.push_back(p); };
        if (room.objective) {
            Prim heap{ P_ROCK, hp + vec3(0, 1, 0), vec3(30, 9, 24), 0, 0, Mat::Gold, 0, rng.next() }; finishPrim(heap); deco.push_back(heap);
            Prim heap2{ P_ROCK, hp + vec3(-26, 0, 14), vec3(14, 5, 12), 0, 0, Mat::Gold, 0, rng.next() }; finishPrim(heap2); deco.push_back(heap2);
        }
        bx(vec3(18, 4, -14), vec3(50, 24, 8), 0, BS_CRATE);                      // chest, lid thrown back
        bx(vec3(18, 24, -14), vec3(50, 27, -11), Mat::PlankDark, BS_PLAIN);
        bx(vec3(18, 24, -17), vec3(50, 44, -14), Mat::Plank, BS_PLANKS_Y);
        bx(vec3(24, 4, -17), vec3(27, 44, 9), Mat::Brass, BS_PLAIN); bx(vec3(41, 4, -17), vec3(44, 44, 9), Mat::Brass, BS_PLAIN);
        bx(vec3(20, 20, -12), vec3(48, 25, 6), Mat::Gold, BS_PLAIN);
        bx(vec3(30, 25, -6), vec3(36, 28, 0), Mat::Gem, BS_PLAIN);
        info.lights.push_back({ (hp + vec3(10, 26, 0)) / VPM, vec3(1.5f, 1.1f, 0.35f) * (room.objective ? 1.f : 0.6f) });
        if (gCaveBuilt >= 0) info.rooms[(size_t)gBuilt[(size_t)gCaveBuilt].room[ri]].chest = (hp + vec3(34, 0, 30)) / VPM;
    }
    // water in the pits that are drowning hazards
    for (const CavePit& p : gCavePits) {
        if (!p.water) continue;
        ivec3 lo = ivec3(floor((p.c - vec3(7.f, p.depth + 0.5f, 7.f)) * VPM)), hi = ivec3(floor((p.c + vec3(7.f, -0.3f, 7.f)) * VPM));
        lo = max(lo, w.lo()); hi = min(hi, w.hi());
        const vec2 pc = vec2(p.c.x, p.c.z) * VPM; const float rr = 2.7f * VPM;      // the pit itself, not the tunnels that leave the chamber
        for (int z = lo.z; z <= hi.z; ++z) for (int x = lo.x; x <= hi.x; ++x) {
            if (length(vec2((float)x, (float)z) - pc) > rr) continue;
            for (int y = lo.y; y <= hi.y; ++y) if (w.get(x, y, z) == 0) w.set(x, y, z, Mat::Water0);
        }
    }
    for (const Prim& p : deco) stamp(w, p, p.type == P_CRYSTAL || (p.type == P_BOXM && p.mat != 0));
    printf("  second pass: %d timber frames, %d cobwebs\n", frames, webs);
    printf("  cave decoration: %d stalactites/mites, %d crystal clusters, %d torches\n", stal, cry, torches);
}

float groundAt(const GenView& w, float x, float z, float fromY) {
    RayHit h = w.raycast(vec3(x, fromY, z), vec3(0, -1, 0), fromY + 1.f + kLift);
    return h.hit ? h.pos.y : fromY;
}

} // namespace

namespace worldgen {

// The grid is 130 regions square (3328 m) and 144 m tall: an island of forty times the area of the old 435 m land
// (7.58 square kilometers) with the sea around it, and 68 m of air over the plain for the mountains to rise into.
// VX_REGIONS=n builds a smaller one (17 = the old land, no sea; 92 = the island of half the area), for tests.
int landRegions() {
    static int n = 0;
    if (!n) {
        n = kFullRegions;
        if (const char* e = getenv("VX_REGIONS")) n = clamp(atoi(e), 12, kFullRegions);
        else if (int r = worldgen::userWorldRegions(kFullRegions)) n = r;       // a hand-drawn world map names its own size
    }
    return n;
}
glm::ivec3 demoWorldSize() { return ivec3(landRegions() * 1024, 5760, landRegions() * 1024); }

const Plan& plan(uint32_t seed) {
    static bool have = false;
    if (!have || gPlan.seed != seed) {
        ivec3 dim = demoWorldSize();
        gPlan = makePlan(seed, dim.x / VPM, dim.z / VPM);
        gTowerFlat = false;
        for (worldgen::TowerSite& t : gPlan.towers) {
            float top = 0;
            for (int i = 0; i < 9; ++i) top = std::max(top, terrainHeight(t.c.x + (i % 3 - 1) * 5.f, t.c.y + (i / 3 - 1) * 5.f));
            t.baseY = std::round(top * 10.f + 1.f) / 10.f;
        }
        if (gPlan.hasTown) {                                   // the town stands level, at the height of the highest ground under it
            float top = 0;
            for (int i = 0; i < 49; ++i) top = std::max(top, terrainHeight(gPlan.town.x + (i % 7 - 3) * 8.f, gPlan.town.y + (i / 7 - 3) * 8.f));
            gPlan.townY = std::round(top * 10.f + 1.f) / 10.f;
        }
        for (worldgen::Settlement& st : gPlan.settlements) {  // a settlement stands level too, a little above the middle of the ground under it
            const vec2 wh = st.worldHalf();
            float top = 0, sum = 0; int n = 0;
            for (float z = -wh.y; z <= wh.y + 0.1f; z += wh.y / 4.f) for (float x = -wh.x; x <= wh.x + 0.1f; x += wh.x / 4.f) { const float h = terrainHeight(st.c.x + x, st.c.y + z); top = std::max(top, h); sum += h; ++n; }
            st.y = std::round(mix(sum / n, top, 0.6f) * 10.f + 1.f) / 10.f;
        }
        gPoiNx = gPoiNz = 0; gBumps.clear();
        gTowerFlat = true;
        preparePois(seed);
        buildCaves();
        have = true;
        const Plan& p = gPlan;
        if (p.attempt >= 0) printf("[worldgen] seed %u: layout found on try %d\n", seed, p.attempt + 1);
        printf("[worldgen] castle (%.0f, %.0f), abbey and dungeon (%.0f, %.0f), cave hill (%.0f, %.0f) with its mouth at (%.0f, %.0f), camp (%.0f, %.0f),\n"
               "           lake (%.0f, %.0f), stone circle (%.0f, %.0f), %zu tors, %zu fords\n",
               p.castle.x, p.castle.y, p.abbey.x, p.abbey.y, p.hill.x, p.hill.y, kEntrance.x, kEntrance.z, p.spawn.x, p.spawn.y,
               p.lake.x, p.lake.y, p.circle.x, p.circle.y, p.tors.size(), p.fords.size());
        for (size_t i = 1; i < p.caves.size(); ++i) printf("           cave hill %zu (%.0f, %.0f) with its mouth at (%.0f, %.0f)\n", i + 1, p.caves[i].hill.x, p.caves[i].hill.y, gCaveSys[i].entrance.x, gCaveSys[i].entrance.z);
        for (size_t i = 1; i < p.abbeys.size(); ++i) printf("           abbey and dungeon %zu (%.0f, %.0f)\n", i + 1, p.abbeys[i].x, p.abbeys[i].y);
        for (size_t i = 1; i < p.cities.size(); ++i) printf("           mountain %zu (%.0f, %.0f) with a dwarven gate at (%.0f, %.0f)\n", i + 1, p.cities[i].mountain.x, p.cities[i].mountain.y, p.cities[i].gate.x, p.cities[i].gate.y);
        if (p.hasTown) printf("           the town the hero starts in: %s at (%.0f, %.0f)\n", p.townName.c_str(), p.town.x, p.town.y);
        for (const worldgen::Settlement& st : p.settlements) printf("           settlement at (%.0f, %.0f): %s, a %s %s of %zu districts, streets at %.1f m\n", st.c.x, st.c.y, st.plan.name.c_str(), worldgen::alignmentName(st.plan.alignment), worldgen::settleTypeName(st.plan.type), st.plan.districts.size(), st.y + kLift);
        printf("           %zu points of interest in the hexes (%d more found no ground to stand on)\n", gPois.size(), gPoiLost);
        for (const worldgen::TowerSite& t : p.towers) printf("           tower (%.0f, %.0f): %s, %d floors, ground at %.1f m\n", t.c.x, t.c.y, t.kind == 0 ? "watchtower" : t.kind == 1 ? "keep" : "spire", t.floors, t.baseY + kLift);
        if (p.city) printf("           mountain (%.0f, %.0f) with the dwarven gate at (%.0f, %.0f), %zu towers\n", p.mountain.x, p.mountain.y, p.gate.x, p.gate.y, p.towers.size());
        for (size_t i = 0; i < p.ranges.size(); ++i) { const worldgen::Range& r = p.ranges[i]; float len = 0; for (size_t k = 0; k + 1 < r.ridge.size(); ++k) len += length(r.ridge[k + 1] - r.ridge[k]);
            printf("           %s from (%.0f, %.0f) to (%.0f, %.0f): %.0f m long, %.0f m wide, crest %.0f m\n", r.spur ? "  side ridge" : (i ? "lesser range" : "great range"), r.ridge.front().x, r.ridge.front().y, r.ridge.back().x, r.ridge.back().y, len, r.width * 2, r.height); }
        for (const worldgen::Pass& ps : p.passes) printf("           pass over range %d at (%.0f, %.0f), from (%.0f, %.0f) to (%.0f, %.0f)\n", ps.range, ps.c.x, ps.c.y, ps.a.x, ps.a.y, ps.b.x, ps.b.y);
        for (const worldgen::Patch& t : p.swamps) printf("           swamp at (%.0f, %.0f), about %.0f m across\n", t.c.x, t.c.y, t.r * 2);
        for (const worldgen::Patch& t : p.deepwoods) printf("           deep forest at (%.0f, %.0f), about %.0f m across\n", t.c.x, t.c.y, t.r * 2);
        if (p.landKm2 > 0) printf("           the island measures %.3f square kilometers\n", p.landKm2);
        if (const char* e = getenv("VX_PROBE")) {          // VX_PROBE="x,z,r": the height of the ground there, and the brooks within r meters (heights as --cam wants them)
            vec3 q(0); sscanf(e, "%f,%f,%f", &q.x, &q.y, &q.z);
            printf("[probe] ground at (%.0f, %.0f): %.1f m\n", q.x, q.y, terrainHeight(q.x, q.y) + kLift);
            for (size_t i = 0; i < p.brooks.size(); i += 6) { const Plan::Brook& b = p.brooks[i]; if (length(b.a - vec2(q.x, q.y)) < q.z) printf("[probe] brook at (%.1f, %.1f): water at %.2f m, %.1f m wide\n", b.a.x, b.a.y, b.ya + kLift, 2.f * b.wa); }
        }
    }
    return gPlan;
}

std::vector<int> layerCuts() {
    ivec3 cd = demoWorldSize() / 64;
    std::vector<int> c{ 0 };
    if (kLiftVox >= 64 * 8) c.push_back(kLiftVox / 64 + 4);      // what lies under the land (below 6.4 m) is paged separately
    c.push_back(cd.y);
    return c;
}

static void fillSpawnsIn(const GenView& w, WorldInfo& info, uint32_t seed);

bool generate(const std::string& dir, WorldInfo& info, uint32_t seed, int threads) {
    auto t0 = std::chrono::steady_clock::now();
    auto since = [&]() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    if (threads <= 0) threads = std::max(1u, std::thread::hardware_concurrency());
    plan(seed);
    VoxelWorld world;
    ivec3 dim = demoWorldSize();
    // Only a few regions are in memory at any time while the land is built.
    world.init(dim, 2600000, 500000, 600000);
    std::fill(world.coarseLive.begin(), world.coarseLive.end(), (uint8_t)0);
    WorldStream st;
    if (!st.beginCreate(dir, world, layerCuts())) { fprintf(stderr, "[worldgen] cannot write to %s\n", dir.c_str()); return false; }
    gPrims.clear();
    info = WorldInfo();
    GenView view{ &world };

    Gen g;
    g.world = &world;
    g.dim = dim;
    printf("[worldgen] vegetation...\n");
    placeTrees(g, seed);
    placeDetails(info, seed);
    buildCastle(info, seed);
    buildGridCastle(info, seed);
    gBuilt.clear(); gAbbeyBuilt = gCaveBuilt = -1;
    gAbbeyBuilts.clear();
    buildSouth(info, seed);
    for (size_t i = 0; i < gCaveSys.size(); ++i) { useCave((int)i); registerCaves(info); gCaveSys[i].built = gCaveBuilt; }
    useCave(0); buildGridCaveSites(info, seed);
    useCave(0);
    buildTowers(info, seed);
    for (size_t i = 0; i < gPlan.cities.size(); ++i) { gPlan.useCity((int)i); buildCity(info, seed, (int)i); }
    if (!gPlan.cities.empty()) gPlan.useCity(0);
    buildMegaLower(info, seed);
    buildTown(info, seed);
    snprintf(info.townName, sizeof(info.townName), "%s", gPlan.townName.empty() ? "THE TOWN" : gPlan.townName.c_str());
    for (size_t i = 0; i < gPlan.settlements.size(); ++i) {
        bool ruined = false;
        for (const PoiSite& ps : gPois) if (ps.settlement == (int)i) ruined = worldgen::developmentRuined(ps.roll.development);
        buildSettlement(info, seed, gPlan.settlements[i], ruined);
    }
    buildPois(info, seed);
    binToCells(g);

    ivec3 lc = dim / LIGHT_CELL;
    TransField T;
    T.init(lc);
    LightStore ls;
    if (!ls.create(dir + "/light.bin", lc)) return false;
    const int RX = st.rdim.x, RZ = st.rdim.z;
    int done = 0, total = RX * RZ;
    const bool stats = getenv("VX_GEN_STATS") != nullptr;
    double tCols = 0, tVox = 0, tStore = 0, tDist = 0, tLight = 0;
    // VX_GEN_ONLY="x,z,r" (meters) builds only the land within r of a point and leaves the rest empty: a quick look at one place.
    // Several places may be given, with semicolons between them.
    std::vector<vec3> only;
    if (const char* e = getenv("VX_GEN_ONLY")) for (const char* q = e; q && *q; ) { vec3 o(0, 0, -1); if (sscanf(q, "%f,%f,%f", &o.x, &o.y, &o.z) == 3 && o.z > 0) only.push_back(o); q = strchr(q, ';'); if (q) ++q; }
    auto genColumn = [&](int rx, int rz) {
        const int R = REGION_CELLS * 64;
        if (!only.empty()) {
            bool wanted = false;
            for (const vec3& o : only) { vec2 lo = vec2(rx, rz) * (R / VPM), hi = lo + vec2(R / VPM), q = clamp(vec2(o.x, o.y), lo, hi); wanted = wanted || length(q - vec2(o.x, o.y)) <= o.z; }
            if (!wanted) { for (int ry = 0; ry < st.rdim.y; ++ry) st.adopt(st.regionIndex(rx, ry, rz)); ++done; return; }
        }
        ivec2 a = max(ivec2(rx * R - 8, rz * R - 8), ivec2(0)), b = min(ivec2((rx + 1) * R + 8, (rz + 1) * R + 8), ivec2(dim.x, dim.z));
        g.o = a; g.n = b - a;
        double t0 = since();
        buildColumns(g, threads);
        double t1 = since();
        for (int ry = 0; ry < st.rdim.y; ++ry) {
            int r = st.regionIndex(rx, ry, rz);
            generateRegion(g, st.regions[r].c0, st.regions[r].c1, threads);
            st.adopt(r);
        }
        tCols += t1 - t0; tVox += since() - t1;
        if (stats) printf("  column %d,%d: %ld bricks sampled, %ld near structures, %ld fine kept (%.1fs)\n", rx, rz, gStatBrick.exchange(0), gStatFine.exchange(0), gStatFineKept.exchange(0), since());
        if (!stats && (done % 8 == 0 || done + 1 == total)) { printf("  land %d/%d  (%.0fs)\r", done + 1, total, since()); fflush(stdout); }
        ++done;
    };
    // A column of regions goes through these steps, each as soon as the columns around it allow:
    //   1 built: its bricks are on disk and it is held in far form (pages only)
    //   2 its pages have their empty-space distances (which look into the neighbours' pages) and are on disk
    //   3 its pages are dropped (distant form), once no neighbour needs to look into them any more
    // and its light is baked when the columns around it are built, after which their transmittance can go.
    std::vector<uint8_t> step((size_t)total, 0), lit((size_t)total, 0);
    bool lightsFinal = false;
    auto colAt = [&](int x, int z) -> uint8_t { return x < 0 || z < 0 || x >= RX || z >= RZ ? (uint8_t)255 : step[(size_t)z * RX + x]; };
    auto around = [&](int x, int z, int least) { for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) if (colAt(x + dx, z + dz) < least) return false; return true; };
    auto litAt = [&](int x, int z) -> int { return x < 0 || z < 0 || x >= RX || z >= RZ ? 1 : lit[(size_t)z * RX + x]; };
    std::vector<ivec2> lightReady;
    auto advance = [&](int x, int z) {
        if (x < 0 || z < 0 || x >= RX || z >= RZ) return;
        uint8_t& s = step[(size_t)z * RX + x];
        if (s == 1 && around(x, z, 1)) {
            double t0 = since();
            for (int ry = 0; ry < st.rdim.y; ++ry) {
                int r = st.regionIndex(x, ry, z);
                world.computeBrickDistances(st.regions[r].c0, st.regions[r].c1, threads);
                if (!st.storeFar(r)) { fprintf(stderr, "[worldgen] write error\n"); std::exit(1); }
            }
            tDist += since() - t0;
            s = 2;
        }
        if (s == 2 && around(x, z, 2)) {
            for (int ry = 0; ry < st.rdim.y; ++ry) st.demote(st.regionIndex(x, ry, z));
            s = 3;
        }
        if (lightsFinal && s >= 1 && !lit[(size_t)z * RX + x] && around(x, z, 1)) { lit[(size_t)z * RX + x] = 2; lightReady.push_back(ivec2(x, z)); }
    };
    // Light is baked for a batch of columns at a time, so every thread has a block to work on.
    auto bakeLight = [&]() {
        if (lightReady.empty()) return;
        double t0 = since();
        // the light volume counts from the bottom of the grid, the lights still from the generator's y = 0
        std::vector<LightSource> lifted = info.lights;
        for (LightSource& l : lifted) l.pos.y += kLift;
        std::atomic<int> next{0};
        const int nb = (int)lightReady.size() * ls.bdim.y;
        auto work = [&]() {
            std::vector<uint8_t> out;
            for (int i; (i = next++) < nb;) {
                ivec3 bc(lightReady[i / ls.bdim.y].x, i % ls.bdim.y, lightReady[i / ls.bdim.y].y);
                int kind = bakeLightBlock(T, lifted, bc, out);
                ls.put(ls.index(bc), kind, out.data());
            }
        };
        std::vector<std::thread> th;
        for (int i = 0; i < std::min(threads, nb); ++i) th.emplace_back(work);
        for (auto& t : th) t.join();
        for (ivec2 c : lightReady) lit[(size_t)c.y * RX + c.x] = 1;
        for (ivec2 c : lightReady)
            for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) {       // transmittance nobody needs any more
                int nx = c.x + dx, nz = c.y + dz;
                if (nx < 0 || nz < 0 || nx >= RX || nz >= RZ) continue;
                bool all = true;
                for (int ez = -1; ez <= 1 && all; ++ez) for (int ex = -1; ex <= 1 && all; ++ex) all = litAt(nx + ex, nz + ez) == 1;
                if (all) T.drop(nx, nz);
            }
        lightReady.clear();
        tLight += since() - t0;
    };
    auto finishColumn = [&](int rx, int rz) {
        double t0 = since();
        for (int ry = 0; ry < st.rdim.y; ++ry) {
            int r = st.regionIndex(rx, ry, rz);
            fillTransmittance(world, st.regions[r].c0 * 4, st.regions[r].c1 * 4, T, threads);
            if (!st.store(r, threads)) { fprintf(stderr, "[worldgen] write error\n"); std::exit(1); }
            st.evict(r);
        }
        tStore += since() - t0;
        step[(size_t)rz * RX + rx] = 1;
        for (int pass = 0; pass < 2; ++pass)
            for (int dz = -2; dz <= 2; ++dz) for (int dx = -2; dx <= 2; ++dx) advance(rx + dx, rz + dz);
        if ((int)lightReady.size() >= std::max(2, threads)) bakeLight();
    };
    // A cave system is decorated by looking at its finished voxels, so the regions it runs through are generated
    // first and kept in memory together: one system at a time (those whose regions touch go together), so that
    // no more of the land is held at once than a single system needs.
    std::vector<int> first((size_t)total, 0);                 // 0, or 1 + the group of cave systems the column belongs to
    const int nCaves = (int)gCaveSys.size();
    std::vector<int> group((size_t)nCaves);
    for (int c = 0; c < nCaves; ++c) group[(size_t)c] = c;
    for (int c = 0; c < nCaves; ++c) {
        for (int ei = gCaveSys[(size_t)c].first; ei < gCaveSys[(size_t)c].end; ++ei) {
            const CaveElem& e = gCave[ei];
            ivec2 a = clamp(ivec2(floor((vec2(e.bmin.x, e.bmin.z) - 8.f * VPM) / (REGION_CELLS * 64.f))), ivec2(0), ivec2(RX - 1, RZ - 1));
            ivec2 b = clamp(ivec2(floor((vec2(e.bmax.x, e.bmax.z) + 8.f * VPM) / (REGION_CELLS * 64.f))), ivec2(0), ivec2(RX - 1, RZ - 1));
            for (int z = a.y; z <= b.y; ++z) for (int x = a.x; x <= b.x; ++x) {
                int& f = first[(size_t)z * RX + x];
                if (f && f - 1 != group[(size_t)c]) { const int from = group[(size_t)c], to = f - 1; for (int& g2 : group) if (g2 == from) g2 = to; for (int& f2 : first) if (f2 == from + 1) f2 = to + 1; }
                f = group[(size_t)c] + 1;
            }
        }
    }
    printf("[worldgen] voxelizing the land, %d x %d regions (%d threads)...\n", RX, RZ, threads);
    for (int gi = 0; gi < nCaves; ++gi) {
        bool any = false;
        for (int c = 0; c < nCaves; ++c) any = any || group[(size_t)c] == gi;
        if (!any) continue;
        for (int z = 0; z < RZ; ++z) for (int x = 0; x < RX; ++x) if (first[(size_t)z * RX + x] == gi + 1) genColumn(x, z);
        for (int c = 0; c < nCaves; ++c) if (group[(size_t)c] == gi) { useCave(c); decorateCaves(view, info, seed); }
        bool last = true;
        for (int c = 0; c < nCaves; ++c) last = last && group[(size_t)c] <= gi;
        if (last) lightsFinal = true;
        for (int z = 0; z < RZ; ++z) for (int x = 0; x < RX; ++x) if (first[(size_t)z * RX + x] == gi + 1) finishColumn(x, z);
    }
    useCave(0);
    lightsFinal = true;
    for (int z = 0; z < RZ; ++z) for (int x = 0; x < RX; ++x) if (!first[(size_t)z * RX + x]) { genColumn(x, z); finishColumn(x, z); }
    for (int pass = 0; pass < 3; ++pass) for (int z = 0; z < RZ; ++z) for (int x = 0; x < RX; ++x) advance(x, z);
    bakeLight();
    printf("\n[worldgen] land built in %.0fs: ground %.0fs, voxels %.0fs, packing %.0fs, distances %.0fs, light %.0fs (%zu lights)\n", since(), tCols, tVox, tStore, tDist, tLight, info.lights.size());
    world.computeCoarseDistances(threads);
    world.distancesValid = true;
    view.pages = &st;
    fillSpawnsIn(view, info, seed);
    view.pages = nullptr;
    {
        int n[5] = { 0, 0, 0, 0, 0 };
        for (const EncounterSpot& e : info.encounters) ++n[std::min<int>(e.site, 4)];
        printf("[worldgen] places to meet creatures: %d on the land, %d in the dungeon, %d in caves, %d in towers, %d in the city\n", n[0], n[1], n[2], n[3], n[4]);
    }
    if (!ls.finish()) return false;
    size_t bricks = 0, fine = 0, npages = 0; uint64_t disk = 0;
    for (auto& R : st.regions) { bricks += R.nNormal + R.nFine; fine += R.nFine; npages += R.nPages; disk += R.bytes + R.farBytes; }
    if (!st.finishCreate(serializeInfo(info))) return false;
    printf("[worldgen] done in %.1fs: %zu pages, %zu bricks (%zu of them with 1.25 cm detail), %.1f GB of voxels on disk\n",
           since(), npages, bricks, fine, disk / 1073741824.0);
    return true;
}

bool rebuildArea(const std::string& dir, uint32_t seed, float x, float z, float r) {
    const float R = REGION_CELLS * 64 / VPM;           // a region is this many meters across
    const std::string part = dir + "_part";
    std::error_code ec;
    std::filesystem::remove_all(part, ec);
    std::filesystem::create_directories(part, ec);
    // a ring of regions more than is kept: light and empty space look into the neighbours
    char only[96];
    snprintf(only, sizeof(only), "%.1f,%.1f,%.1f", x, z, r + 2.f * R);
    setenv("VX_GEN_ONLY", only, 1);
    WorldInfo built;
    auto wanted = [&](int rx, int rz) { const vec2 lo = vec2(rx, rz) * R, c(x, z); return length(clamp(c, lo, lo + R) - c) <= r; };
    auto inside = [&](const vec3& p) { return wanted((int)std::floor(p.x / R), (int)std::floor(p.z / R)); };
    auto merge = [&](const std::vector<uint8_t>& fresh, std::vector<uint8_t>& kept) {
        WorldInfo a, b;
        if (!deserializeInfo(kept, a) || !deserializeInfo(fresh, b) || a.rooms.size() != b.rooms.size()) return false;
        // lights and set pieces: those of the area from the new land, the others as they were
        std::vector<LightSource> lights;
        for (const LightSource& l : a.lights) if (!inside(l.pos)) lights.push_back(l);
        for (const LightSource& l : b.lights) if (inside(l.pos)) lights.push_back(l);
        a.lights = lights;
        std::vector<vec3> props;
        for (size_t i = 0; i + 1 < a.props.size(); i += 2) if (!inside(a.props[i])) { props.push_back(a.props[i]); props.push_back(a.props[i + 1]); }
        for (size_t i = 0; i + 1 < b.props.size(); i += 2) if (inside(b.props[i])) { props.push_back(b.props[i]); props.push_back(b.props[i + 1]); }
        a.props = props;
        for (size_t i = 0; i < a.rooms.size(); ++i) if (inside(a.rooms[i].pos)) { a.rooms[i].feature = b.rooms[i].feature; a.rooms[i].featureHalf = b.rooms[i].featureHalf; a.rooms[i].chest = b.rooms[i].chest; }
        kept = serializeInfo(a);
        return true;
    };
    const bool ok = generate(part, built, seed) && WorldStream::graft(dir, part, wanted, merge);
    std::filesystem::remove_all(part, ec);
    return ok;
}

static void liftInfo(WorldInfo& info) {
    const float L = kLift;
    auto up = [&](std::vector<vec3>& v) { for (auto& p : v) p.y += L; };
    up(info.benchDeep); up(info.benchSwamp); up(info.benchPass);
    info.spawn.y += L; info.caveEntrance.y += L; info.castle.y += L; info.abbeyDoor.y += L; info.town.y += L; info.camp.y += L;
    for (auto& l : info.lights) l.pos.y += L;
    up(info.goblinSpawns); up(info.archerSpawns); up(info.trollSpawns); up(info.batSpawns);
    up(info.botCaveRoute); up(info.botDungeonRoute); up(info.benchForest); up(info.benchCastle); up(info.benchSouth);
    up(info.botCityRoute); up(info.benchCity); up(info.botTowerRoute);
    for (auto& p : info.siteRoads) if (p.x != WorldInfo::kRoadMark) p.y += L;
    for (auto& e : info.encounters) e.pos.y += L;
    for (size_t d = 0; d + 1 < info.doors.size(); d += 2) info.doors[d].y += L;
    for (size_t d = 0; d + 1 < info.props.size(); d += 2) info.props[d].y += L;
    up(info.voids);
    for (auto& s : info.sites) s.pos.y += L;
    for (auto& a : info.areas) a.pos.y += L;
    for (auto& r : info.rooms) { r.pos.y += L; r.feature.y += L; r.chest.y += L; }
    for (auto& st : info.settlements) { st.pos.y += L; st.gate.y += L; for (auto& d : st.d) d.pos.y += L; }
    for (auto& pi : info.pois) { pi.pos.y += L; pi.cache.y += L; }
}

static void fillSpawnsCore(const GenView& w, WorldInfo& info, uint32_t seed);
static void fillSpawnsIn(const GenView& w, WorldInfo& info, uint32_t seed) {
    fillSpawnsCore(w, info, seed);
    liftInfo(info);
}

// The hexes of the open land: what kind of country each is, and how dangerous (the rules' d6: 1 safe, 2-3 unsafe,
// 4-5 risky, 6 deadly). The kind of country is read off the land itself.
static void fillHexes(WorldInfo& info, const Plan& P, uint32_t seed) {
    const float A = info.hexAcross, rowStep = A * 0.8660254f;
    info.hexCols = (int)std::ceil(P.sizeX / A) + 1; info.hexRows = (int)std::ceil(P.sizeZ / rowStep) + 1;
    info.hexes.assign((size_t)info.hexCols * info.hexRows, 0);
    for (int r = 0; r < info.hexRows; ++r) for (int c = 0; c < info.hexCols; ++c) {
        vec2 ctr = info.hexCentre(c, r);
        int n[HT_COUNT] = { 0 }, all = 0;
        for (int k = 0; k < 37; ++k) {                                   // sample the hex in three rings
            int ring = k == 0 ? 0 : (k < 7 ? 1 : (k < 19 ? 2 : 3)), first = ring == 0 ? 0 : (ring == 1 ? 1 : (ring == 2 ? 7 : 19)), cnt = ring == 0 ? 1 : ring * 6;
            float an = (k - first) * 6.2832f / cnt + ring * 0.3f, rad = ring * A * 0.15f;
            vec2 q = ctr + vec2(std::cos(an), std::sin(an)) * rad;
            if (q.x < 1 || q.y < 1 || q.x > P.sizeX - 1 || q.y > P.sizeZ - 1 || P.coast(q.x, q.y) < 0.f) continue;
            ++all;
            if (P.mountainAmount(q.x, q.y) > 0.12f || P.rangeAmount(q.x, q.y) > 0.12f || hillAmount(q.x, q.y) > 0.2f || torAmount(q.x, q.y) > 0.2f) ++n[HT_MOUNTAIN];
            else if (lakeDist(q.x, q.y) < 5.f || P.riverDist(q) < 7.f) ++n[HT_RIVER];
            else { Biome b = biomeAt(q.x, q.y); ++n[b == B_FOREST || b == B_DEEP ? HT_FOREST : (b == B_MOOR || b == B_SWAMP ? HT_SWAMP : HT_GRASSLAND)]; }
        }
        int terrain = HT_GRASSLAND;
        if (all > 0) {
            // high ground and water mark a hex even when they do not fill it
            if (n[HT_MOUNTAIN] * 10 >= all * 3) terrain = HT_MOUNTAIN;
            else if (n[HT_RIVER] * 10 >= all * 2) terrain = HT_RIVER;
            else { terrain = HT_GRASSLAND; for (int t : { (int)HT_FOREST, (int)HT_SWAMP }) if (n[t] > n[terrain]) terrain = t; }
        }
        // danger level: d6, 1 safe, 2-3 unsafe, 4-5 risky, 6 deadly
        int d6 = 1 + (int)(noise::hash3i(c, r, (int)seed, 0xD6u) % 6u);
        int danger = d6 == 1 ? HD_SAFE : (d6 <= 3 ? HD_UNSAFE : (d6 <= 5 ? HD_RISKY : HD_DEADLY));
        info.hexes[(size_t)r * info.hexCols + c] = (uint8_t)(terrain | (danger << 4));
    }
    if (P.hasTown) {                                                     // the hex the town stands in is safe
        int hx = info.hexAt(P.town.x, P.town.y);
        if (hx >= 0) info.hexes[hx] = (uint8_t)((info.hexes[hx] & 15) | (HD_SAFE << 4));
    }
    markPoiHexes(info);
}

// ---------------------------------------------------------------------------
// biomes and encounter areas
// ---------------------------------------------------------------------------
// The biome of a point, read off the land itself: mountains where a range, the mountain over the dwarven gate or
// the cave hill rises; swamp in the fens; forest under the trees; plains for everything else that is dry land
// (meadow and heath). Open water has none.
static int biomeOf(const Plan& P, float x, float z) {
    if (x < 1 || z < 1 || x > P.sizeX - 1 || z > P.sizeZ - 1 || P.coast(x, z) < 0.f) return BI_NONE;
    Biome b = biomeAt(x, z);
    if (b == B_SWAMP) return BI_SWAMP;
    if (P.mountainAmount(x, z) > 0.12f || P.rangeAmount(x, z) > 0.12f || hillAmount(x, z) > 0.2f) return BI_MOUNTAIN;
    if (lakeDist(x, z) < 0.f) return BI_NONE;
    return b == B_FOREST || b == B_DEEP ? BI_FOREST : BI_PLAINS;
}
static void fillBiomes(WorldInfo& info, const Plan& P) {
    const float S = info.biomeCell;
    const int W = info.biomeCols = (int)std::ceil(P.sizeX / S), H = info.biomeRows = (int)std::ceil(P.sizeZ / S);
    info.biomes.assign((size_t)W * H, BI_NONE);
    // how much of each cell stands under trees: woods come in copses and clearings, so whether a cell is forest
    // or plains is decided by the country around it (two cells each way), not by the cell alone
    std::vector<float> wood((size_t)W * H, 0.f);
    static const vec2 off[5] = { {0, 0}, {-0.3f, -0.3f}, {0.3f, -0.3f}, {-0.3f, 0.3f}, {0.3f, 0.3f} };
    for (int r = 0; r < H; ++r) for (int c = 0; c < W; ++c) {
        const vec2 ctr((c + 0.5f) * S, (r + 0.5f) * S);
        int n[BI_COUNT] = { 0 };
        for (vec2 o : off) ++n[biomeOf(P, ctr.x + o.x * S, ctr.y + o.y * S)];
        int best = biomeOf(P, ctr.x, ctr.y);                               // the middle of the cell decides a tie
        for (int b : { (int)BI_MOUNTAIN, (int)BI_SWAMP }) if (n[b] > n[best] || (best == BI_NONE && n[b] >= 2)) best = b;
        if (best != BI_MOUNTAIN && best != BI_SWAMP) {
            const int dry = n[BI_PLAINS] + n[BI_FOREST];
            best = dry >= 2 ? BI_PLAINS : BI_NONE;
            if (dry > 0) wood[(size_t)r * W + c] = (float)n[BI_FOREST] / dry;
        }
        info.biomes[(size_t)r * W + c] = (uint8_t)best;
    }
    for (int r = 0; r < H; ++r) for (int c = 0; c < W; ++c) {
        uint8_t& v = info.biomes[(size_t)r * W + c];
        if (v == BI_PLAINS) {
            float sum = 0, wsum = 0;
            for (int dr = -2; dr <= 2; ++dr) for (int dc = -2; dc <= 2; ++dc) {
                const int rr = r + dr, cc = c + dc;
                if (rr < 0 || cc < 0 || rr >= H || cc >= W) continue;
                const uint8_t o = info.biomes[(size_t)rr * W + cc] & 7;
                if (o != BI_PLAINS && o != BI_FOREST) continue;            // rock, fen and water have no say
                const float w = 1.f / (1.f + (float)(dr * dr + dc * dc));
                sum += wood[(size_t)rr * W + cc] * w; wsum += w;
            }
            if (wsum > 0 && sum / wsum > 0.27f) v = BI_FOREST;
        }
    }
    for (int r = 0; r < H; ++r) for (int c = 0; c < W; ++c) {
        uint8_t& v = info.biomes[(size_t)r * W + c];
        if (v == BI_NONE) continue;
        const vec2 q = clamp(vec2((c + 0.5f) * S, (r + 0.5f) * S), vec2(1.f), vec2(P.sizeX - 1.f, P.sizeZ - 1.f));
        if (lakeDist(q.x, q.y) < 9.f || P.riverDist(q) < 10.f || P.coast(q.x, q.y) < 10.f) v |= BI_WATERSIDE;
    }
}

// The names of a land's encounter areas, by the rules' name table: no two places of one land share a name.
struct AreaNames { std::string castle; std::vector<std::string> dungeons, caves, mines, towers; };
static AreaNames areaNames(uint32_t seed, const Plan& P) {
    AreaNames n;
    std::vector<std::string> used;
    auto name = [&](uint32_t id, int nameFor) {
        for (int attempt = 0;; ++attempt) {
            std::string s = worldgen::rollName(seed, id, worldgen::nameMaskOf(nameFor), attempt);
            // what a place is called after must be its own: not two places "... of the Unholy Storm"
            const size_t of = s.find(" OF ");
            const std::string tail = of == std::string::npos ? s : s.substr(of);
            if (attempt >= 60 || std::find(used.begin(), used.end(), tail) == used.end()) { used.push_back(tail); return s; }
        }
    };
    n.dungeons.push_back(name(1, worldgen::NF_DUNGEON));
    n.caves.push_back(name(2, worldgen::NF_CAVES));
    n.castle = name(3, worldgen::NF_CASTLE);
    n.mines.push_back(name(4, worldgen::NF_MINES));
    // the further ones are named after the first of every kind, so those keep the names they had
    for (size_t i = 1; i < P.abbeys.size(); ++i) n.dungeons.push_back(name(siteId(1, (int)i), worldgen::NF_DUNGEON));
    for (size_t i = 0; i < n.dungeons.size(); ++i) if (const GridSite* ms = gridSite(seed, worldgen::MK_DUNGEON, (int)i); ms->ok && ms->mega) n.dungeons[i] = ms->L.name; else if (const worldgen::UserMap* m = worldgen::userMapFor((int)i + 1)) { worldgen::SiteLayout L; std::string e; if (m->isGrid) { const GridSite* gs = gridSite(seed, worldgen::MK_DUNGEON, (int)i); if (gs->ok) n.dungeons[i] = gs->L.name; } else if (!m->name.empty() && worldgen::parseSiteMap(m->text, abbeySpec(), seed, L, e)) n.dungeons[i] = m->name; }     // a hand-drawn dungeon's own name
    for (size_t i = 1; i < P.caves.size(); ++i) n.caves.push_back(name(siteId(2, (int)i), worldgen::NF_CAVES));
    for (size_t i = 1; i < P.cities.size(); ++i) n.mines.push_back(name(siteId(4, (int)i), worldgen::NF_MINES));
    for (size_t i = 0; i < P.towers.size(); ++i)
        n.towers.push_back(name(100 + (uint32_t)i, P.towers[i].kind == 0 ? worldgen::NF_WATCHTOWER : (P.towers[i].kind == 1 ? worldgen::NF_KEEP : worldgen::NF_SPIRE)));
    for (size_t i = 0; i < n.caves.size(); ++i) { const GridSite* gs = gridSite(seed, worldgen::MK_CAVE, (int)i); if (gs->ok && !gs->L.name.empty()) n.caves[i] = gs->L.name; }
    for (size_t i = 0; i < n.mines.size(); ++i) { const GridSite* gs = gridSite(seed, worldgen::MK_MINE, (int)i); if (gs->ok && !gs->L.name.empty()) n.mines[i] = gs->L.name; }
    { const GridSite* gs = gridSite(seed, worldgen::MK_CASTLE, 0); if (gs->ok && !gs->L.name.empty()) n.castle = gs->L.name; }
    for (size_t i = 0; i < n.towers.size(); ++i) { const GridSite* gs = gridSite(seed, worldgen::MK_TOWER, (int)i); if (gs->ok && !gs->L.name.empty()) n.towers[i] = gs->L.name; }
    // a hand-drawn world map may name its places itself
    auto mine = [&](int kind, size_t i, std::string& into) {
        if (i >= P.userName[kind].size() || P.userName[kind][i].empty()) return;
        into = P.userName[kind][i];
        for (char& c : into) c = (char)std::toupper((unsigned char)c);
    };
    for (size_t i = 0; i < n.dungeons.size(); ++i) mine(worldgen::WS_DUNGEON, i, n.dungeons[i]);
    for (size_t i = 0; i < n.caves.size(); ++i) mine(worldgen::WS_CAVES, i, n.caves[i]);
    for (size_t i = 0; i < n.mines.size(); ++i) mine(worldgen::WS_MINES, i, n.mines[i]);
    for (size_t i = 0; i < n.towers.size(); ++i) mine(worldgen::WS_TOWER, i, n.towers[i]);
    mine(worldgen::WS_CASTLE, 0, n.castle);
    return n;
}
static int nearestTower(const Plan& P, vec2 q) {
    int best = -1; float bd = 1e30f;
    for (size_t i = 0; i < P.towers.size(); ++i) { float d = length(P.towers[i].c - q); if (d < bd) { bd = d; best = (int)i; } }
    return best;
}
static int dangerD6(uint32_t seed, uint32_t id) {                          // d6: 1-3 unsafe, 4-5 risky, 6 deadly
    int d6 = 1 + (int)(noise::hash3i((int)id, 77, (int)seed, 0xA4EAu) % 6u);
    return d6 <= 3 ? HD_UNSAFE : (d6 <= 5 ? HD_RISKY : HD_DEADLY);
}
// The encounter areas of the land: every rolled site (the dungeon, the caves, the towers), the castle and the
// mines under the mountain. Gives each its name; the rolled sites take theirs from here too.
static void fillAreas(WorldInfo& info, const Plan& P, uint32_t seed) {
    const AreaNames names = areaNames(seed, P);
    info.areas.clear();
    auto biomeAtPos = [&](vec2 q) { int b = info.biomeCellAt(q.x, q.y); return (uint8_t)(b < 0 ? BI_NONE : (b & 7)); };
    auto add = [&](const std::string& name, vec3 pos, float radius, int kind, int danger, int table, int site) {
        AreaInfo a{};
        snprintf(a.name, sizeof(a.name), "%s", name.c_str());
        a.pos = pos; a.radius = radius; a.kind = (uint8_t)kind; a.danger = (uint8_t)danger; a.table = (uint8_t)table;
        a.biome = biomeAtPos(vec2(pos.x, pos.z)); a.site = (int16_t)site;
        info.areas.push_back(a);
    };
    size_t nDungeon = 0, nCave = 0;                              // the sites were built in the plan's order
    for (size_t i = 0; i < info.sites.size(); ++i) {
        SiteInfo& si = info.sites[i];
        if (si.kind != ES_DUNGEON && si.kind != ES_CAVE && si.kind != ES_TOWER) continue;
        if (std::find(gMegaLower.begin(), gMegaLower.end(), (int)i) != gMegaLower.end()) continue;     // a lower level of the mega dungeon
        const std::string* nm = &names.dungeons[0]; int kind = AR_DUNGEON; float radius = 45.f;
        if (si.kind == ES_DUNGEON) nm = &names.dungeons[std::min(nDungeon++, names.dungeons.size() - 1)];
        if (si.kind == ES_CAVE) { nm = &names.caves[std::min(nCave++, names.caves.size() - 1)]; kind = AR_CAVES; radius = 60.f; }
        else if (si.kind == ES_TOWER) {
            int t = nearestTower(P, vec2(si.pos.x, si.pos.z));
            if (t >= 0) nm = &names.towers[(size_t)t];
            kind = AR_TOWER; radius = 30.f;
        }
        snprintf(si.name, sizeof(si.name), "%s", nm->c_str());
        add(*nm, si.pos, radius, kind, si.danger, si.type, (int)i);
    }
    add(names.castle, vec3(P.castle.x, kYardY, P.castle.y), worldgen::kMoatBox + 18.f, AR_CASTLE, dangerD6(seed, 3), worldgen::ST_RUINS, -1);
    for (size_t i = 0; i < P.cities.size(); ++i)
        add(names.mines[i], vec3(P.cities[i].gate.x, worldgen::kGateY, P.cities[i].gate.y), worldgen::kCityLen, AR_MINES, dangerD6(seed, siteId(4, (int)i)), worldgen::ST_TUNNELS, -1);
}

// The castle and the mines by the rules for adventuring sites as well: the size die says how many d10 are thrown,
// and each die is laid on one of the area's posts (the way in first, the highest die deepest inside). A post that
// took a die becomes a room of a site: its die decides who or what waits there. The posts left over keep their
// garrison. Nothing is built for these rooms, so a fall or dark water becomes the next thing on its table.
static void fillAreaDice(WorldInfo& info, const Plan& P, uint32_t seed) {
    if (getenv("VX_NO_AREA_DICE")) return;
    for (size_t ai = 0; ai < info.areas.size(); ++ai) {
        AreaInfo& A = info.areas[ai];
        if (A.kind != AR_CASTLE && A.kind != AR_MINES) continue;
        int mine = -1;
        if (A.kind == AR_MINES) for (size_t i = 0; i < P.cities.size(); ++i) if (length(P.cities[i].gate - vec2(A.pos.x, A.pos.z)) < 1.f) mine = (int)i;
        if (A.kind == AR_MINES && mine < 0) continue;
        if (worldgen::userMapFor(A.kind == AR_CASTLE ? worldgen::MK_CASTLE : worldgen::MK_MINE, A.kind == AR_CASTLE ? 1 : mine + 1)) continue;   // a drawn map has rooms of its own
        const uint8_t want = A.kind == AR_CASTLE ? ES_CASTLE : ES_CITY;
        std::vector<int> posts;
        for (size_t i = 0; i < info.encounters.size(); ++i) {
            const EncounterSpot& e = info.encounters[i];
            if (e.site != want || (e.flags & (ES_AIR | ES_ROOM))) continue;
            if (A.kind == AR_MINES) {                                // the mines whose gate is nearest
                int best = 0; float bd = 1e30f;
                for (size_t k = 0; k < P.cities.size(); ++k) { float d = length(P.cities[k].gate - vec2(e.pos.x, e.pos.z)); if (d < bd) { bd = d; best = (int)k; } }
                if (best != mine) continue;
            }
            posts.push_back((int)i);
        }
        worldgen::AreaDice D = worldgen::rollAreaDice(seed, A.kind == AR_CASTLE ? 3u : (uint32_t)siteId(4, mine));
        A.pad = (int16_t)(D.size + 1);
        const int N = std::min((int)D.dice.size(), (int)posts.size());
        if (N < 2) continue;
        // posts well apart: the one nearest the way in, then always the one farthest from those taken
        const vec3 in = A.kind == AR_CASTLE ? A.pos + vec3(-(worldgen::kMoatBox + 8.f), 0, 0) : A.pos;
        std::vector<int> take;
        { int b = 0; for (size_t i = 1; i < posts.size(); ++i) if (distance(info.encounters[(size_t)posts[i]].pos, in) < distance(info.encounters[(size_t)posts[(size_t)b]].pos, in)) b = (int)i; take.push_back(posts[(size_t)b]); }
        while ((int)take.size() < N) {
            int b = -1; float bd = -1;
            for (int pi : posts) {
                float d = 1e30f;
                for (int t : take) d = std::min(d, distance(info.encounters[(size_t)pi].pos, info.encounters[(size_t)t].pos));
                if (d > bd) { bd = d; b = pi; }
            }
            if (b < 0 || bd < 3.f) break;
            take.push_back(b);
        }
        const int n = (int)take.size();
        if (n < 2) continue;
        // the master's die goes to the deepest post (the keep, the lowest halls), far from the way in
        auto depth = [&](int sp) { const EncounterSpot& e = info.encounters[(size_t)sp]; return e.tier * 1000.f + distance(e.pos, in); };
        std::sort(take.begin() + 1, take.end(), [&](int a, int b) { return depth(a) < depth(b); });
        std::vector<worldgen::SiteRoom> dice(D.dice.begin(), D.dice.begin() + n);
        if (n < (int)D.dice.size()) {                                // fewer posts than dice: the highest of those kept is the master
            int best = 1;
            for (int i = 1; i < n; ++i) { dice[(size_t)i].objective = false; if (dice[(size_t)i].roll >= dice[(size_t)best].roll) best = i; }
            dice[0].objective = false; dice[(size_t)best].objective = true;
        }
        for (int i = 0; i < n; ++i) if (dice[(size_t)i].objective) std::swap(dice[(size_t)i], dice[(size_t)(n - 1)]);
        SiteInfo s{};
        snprintf(s.name, sizeof(s.name), "%s", A.name);
        s.pos = A.pos; s.kind = want; s.size = (uint8_t)D.size; s.type = A.table; s.danger = A.danger;
        s.firstRoom = (uint16_t)info.rooms.size(); s.rooms = (uint16_t)n; s.boss = (int16_t)(info.rooms.size() + (size_t)n - 1); s.levels = 1;
        const int site = (int)info.sites.size();
        info.sites.push_back(s);
        for (int i = 0; i < n; ++i) {
            const worldgen::SiteRoom& r = dice[(size_t)i];
            EncounterSpot& e = info.encounters[(size_t)take[(size_t)i]];
            RoomInfo ri{};
            ri.pos = e.pos; ri.half = vec2(3.5f); ri.height = 3.6f; ri.feature = e.pos; ri.chest = e.pos;
            ri.featureHalf = r.type == worldgen::RT_TRAP ? vec2(1.3f) : vec2(0);
            ri.tier = e.tier; ri.site = (uint8_t)site; ri.type = (uint8_t)r.type; ri.a = (uint8_t)r.a; ri.b = (uint8_t)r.b; ri.roll = (uint8_t)r.roll;
            ri.flags = (uint8_t)((r.objective ? RF_OBJECTIVE : 0) | (i == 0 ? RF_ENTRANCE : 0));
            const int da = worldgen::detailIndex(r.type, 0, r.a);
            if (r.type == worldgen::RT_MINOR && da == 0) ri.a = 4;
            if (r.type == worldgen::RT_MAJOR && (da == 0 || da == 4)) ri.a = 3;
            ri.spot = take[(size_t)i]; ri.spot2 = -1;
            e.flags |= ES_ROOM;
            info.rooms.push_back(ri);
        }
    }
}

// Lairs: creatures living in the open country, one or two to a hex outside the safe ones, by its danger (unsafe:
// one in three has a lair; risky: two in three; deadly: one, and a second half the time). The rule book knows no
// such thing, and the land is to feel empty: they are left out unless VX_LAIRS is set when the world is made.
// What is met in the open is what the travel checks and the checks on a night's rest roll (game/Wilderness.cpp,
// game/Camp.cpp), and whoever a hex's point of interest holds by its dice (Pois.inl).
static void fillLairs(WorldInfo& info, const Plan& P, uint32_t seed) {
    if (info.hexes.empty() || !getenv("VX_LAIRS")) return;
    const float A = info.hexAcross;
    for (int r = 0; r < info.hexRows; ++r) for (int c = 0; c < info.hexCols; ++c) {
        const int danger = hexDanger(info.hexes[(size_t)r * info.hexCols + c]);
        if (danger == HD_SAFE) continue;
        const uint32_t h = noise::hash3i(c, r, (int)seed, 0x1A1Bu);
        const int d6 = 1 + (int)(h % 6u);
        const int want = danger == HD_UNSAFE ? (d6 <= 2 ? 1 : 0) : (danger == HD_RISKY ? (d6 <= 4 ? 1 : 0) : 1 + (d6 <= 3 ? 1 : 0));
        noise::Rng rng(h ^ 0x51ED270Bu);
        const vec2 ctr = info.hexCentre(c, r);
        vec2 first(-1e9f);
        for (int k = 0, made = 0; k < 24 && made < want; ++k) {
            const float an = rng.range(0.f, 6.2832f), rad = rng.range(0.f, A * 0.42f);
            const vec2 q = ctr + vec2(std::cos(an), std::sin(an)) * rad;
            if (q.x < 8 || q.y < 8 || q.x > P.sizeX - 8 || q.y > P.sizeZ - 8 || P.coast(q.x, q.y) < 6.f) continue;
            if (info.hexAt(q.x, q.y) != r * info.hexCols + c) continue;
            const int b = info.biomeCellAt(q.x, q.y);
            if (b < 0 || (b & 7) == BI_NONE) continue;
            const float y = terrainHeight(q.x, q.y);
            if (y < kWaterY + 0.35f || lakeDist(q.x, q.y) < 2.5f || P.riverDist(q) < 4.f) continue;
            if (keepClear(q.x, q.y, 6.f, 4.f)) continue;                // not on a road, a shore or somebody's doorstep
            if (P.cragged(q.x, q.y)) continue;
            if (P.hasTown && P.townBox(q.x, q.y) < 45.f) continue;                 // nothing lairs under the town walls
            if (castleBox(q.x, q.y) < 30.f || length(q - P.abbeyNear(q)) < 30.f || P.towerDist(q) < 22.f || length(q - kSpawn) < 40.f) continue;
            if (std::fabs(terrainHeight(q.x + 1.5f, q.y) - terrainHeight(q.x - 1.5f, q.y)) > 1.6f || std::fabs(terrainHeight(q.x, q.y + 1.5f) - terrainHeight(q.x, q.y - 1.5f)) > 1.6f) continue;   // not on a steep flank
            if (length(q - first) < 22.f) continue;
            info.encounters.push_back({ vec3(q.x, y + 0.3f, q.y), 0, ES_LAND, (uint8_t)(ES_LAIR | ((b & BI_WATERSIDE) ? ES_WATER : 0)) });
            if (made++ == 0) first = q;
        }
    }
}

// Camera routes through the wild country, at the height of a walker's eyes, and the roads over the passes for the
// test walker. Kept apart from the older routes so those stay as they were.
static void fillWild(const GenView& w, WorldInfo& info, const Plan& P) {
    info.benchDeep.clear(); info.benchSwamp.clear(); info.benchPass.clear(); info.passRoads.clear();
    auto eye = [&](vec2 q, float up) { q = clamp(q, vec2(3.f), vec2(P.sizeX - 3.f, P.sizeZ - 3.f)); return vec3(q.x, std::max(terrainHeight(q.x, q.y), kWaterY) + up, q.y); };
    // a spot is clear when no trunk stands within a stride of it (the far form of the land shows trunks as blocks)
    auto clear = [&](vec2 q) {
        float y = terrainHeight(q.x, q.y);
        for (int k = 0; k < 9; ++k) for (float up : { 1.0f, 2.0f }) {
            vec2 o = q + vec2((k % 3 - 1) * 0.6f, (k / 3 - 1) * 0.6f);
            if (w.solid((int)(o.x * VPM), (int)((y + up) * VPM), (int)(o.y * VPM))) return false;
        }
        return true;
    };
    auto pathLen = [](const std::vector<vec2>& l) { float s = 0; for (size_t i = 0; i + 1 < l.size(); ++i) s += length(l[i + 1] - l[i]); return s; };
    auto pathAt = [](const std::vector<vec2>& l, float s) {
        for (size_t i = 0; i + 1 < l.size(); ++i) { float L = length(l[i + 1] - l[i]); if (s <= L) return mix(l[i], l[i + 1], L > 0 ? s / L : 0.f); s -= L; }
        return l.back();
    };
    auto nearest = [&](const std::vector<worldgen::Patch>& v, vec2 from) { int best = -1; for (size_t i = 0; i < v.size(); ++i) if (best < 0 || length(v[i].c - from) < length(v[best].c - from)) best = (int)i; return best; };
    int di = nearest(P.deepwoods, P.spawn);
    if (di >= 0) {                                             // a walk through the deep forest, weaving between the trunks
        const worldgen::Patch& t = P.deepwoods[di];
        vec2 dir = normalize(t.c - P.spawn + vec2(1e-3f)), side(-dir.y, dir.x);
        const float half = std::min(t.r * 0.55f, 70.f);
        for (float s = -half; s <= half; s += 9.f) {
            vec2 q = t.c + dir * s + side * (6.f * std::sin(s * 0.11f));
            if (P.deepIn(q.x, q.y) < 12.f) continue;
            for (int k = 0; k < 14 && !clear(q); ++k) q += side * ((k & 1) ? 0.7f * (k + 1) : -0.7f * (k + 1));
            info.benchDeep.push_back(eye(q, 1.8f));
        }
        if (info.benchDeep.size() < 4) info.benchDeep.clear();
    }
    int si = nearest(P.swamps, di >= 0 ? P.deepwoods[di].c : P.spawn);
    if (si >= 0) {                                             // across a swamp
        const worldgen::Patch& t = P.swamps[si];
        vec2 dir = normalize(t.c - P.spawn + vec2(1e-3f)), side(-dir.y, dir.x);
        const float half = std::min(t.r * 0.6f, 70.f);
        for (float s = -half; s <= half; s += 10.f) {
            vec2 q = t.c + dir * s + side * (5.f * std::sin(s * 0.13f));
            if (P.swampIn(q.x, q.y) < 4.f) continue;
            for (int k = 0; k < 14 && !clear(q); ++k) q += side * ((k & 1) ? 0.7f * (k + 1) : -0.7f * (k + 1));
            info.benchSwamp.push_back(eye(q, 1.8f));
        }
        if (info.benchSwamp.size() < 4) info.benchSwamp.clear();
    }
    // the roads over the passes are the last tracks the planner laid for each: found again by their crossing of the crest
    int best = -1; float bd = 1e9f;
    for (size_t pi = 0; pi < P.passes.size(); ++pi) {
        const worldgen::Pass& ps = P.passes[pi];
        const std::vector<vec2>* road = nullptr;
        for (const auto& t : P.tracks) if (t.size() >= 2 && length(t.front() - ps.a) < 6.f && length(t.back() - ps.b) < 6.f) { road = &t; break; }
        if (!road) continue;
        float L = pathLen(*road);
        for (float s = 0; s <= L; s += 5.f) { vec2 q = pathAt(*road, s); info.passRoads.push_back(vec3(q.x, (float)pi, q.y)); }
        if (length(ps.c - P.spawn) < bd) { bd = length(ps.c - P.spawn); best = (int)pi; }
    }
    if (best >= 0) {                                           // up the pass nearest the camp and down the far side
        std::vector<vec2> road;
        for (const vec3& q : info.passRoads) if ((int)q.y == best) road.push_back(vec2(q.x, q.z));
        int n = std::max(6, (int)road.size() / 3);
        for (int i = 0; i < n; ++i) info.benchPass.push_back(eye(road[(size_t)i * (road.size() - 1) / (n - 1)], 1.9f));
    }
}

static void fillSpawnsCore(const GenView& w, WorldInfo& info, uint32_t seed) {
    const Plan& P = plan(seed);
    noise::Rng rng(seed ^ 0x5BA7715u);
    auto at = [&](float x, float z, float fromY) { return vec3(x, groundAt(w, x, z, fromY) + 0.05f, z); };
    auto at2 = [&](vec2 p, float fromY) { return at(p.x, p.y, fromY); };
    // A free spot on open ground at or near p: not inside a trunk or a boulder, not in the water.
    auto land = [&](vec2 p) {
        static const vec2 offs[9] = { {0, 0}, {1.2f, 0}, {-1.2f, 0}, {0, 1.2f}, {0, -1.2f}, {2.2f, 2.2f}, {-2.2f, 2.2f}, {2.2f, -2.2f}, {-2.2f, -2.2f} };
        for (vec2 o : offs) {
            vec2 q = clamp(p + o, vec2(3.f), vec2(P.sizeX - 3.f, P.sizeZ - 3.f));
            float y = terrainHeight(q.x, q.y);
            if (y < kWaterY) continue;
            ivec3 v = ivec3(floor(vec3(q.x, y + 0.5f, q.y) * VPM)), v2 = ivec3(floor(vec3(q.x, y + 1.3f, q.y) * VPM));
            if (w.solid(v.x, v.y, v.z) || w.solid(v2.x, v2.y, v2.z)) continue;
            return at(q.x, q.y, y + 1.0f);
        }
        return at(p.x, p.y, 31.f);
    };
    auto pathLen = [](const std::vector<vec2>& l) { float s = 0; for (size_t i = 0; i + 1 < l.size(); ++i) s += length(l[i + 1] - l[i]); return s; };
    auto pathAt = [](const std::vector<vec2>& l, float s, vec2* nrm = nullptr) {
        for (size_t i = 0; i + 1 < l.size(); ++i) {
            float L = length(l[i + 1] - l[i]);
            if (s <= L || i + 2 == l.size()) { vec2 d = (l[i + 1] - l[i]) / std::max(L, 1e-4f); if (nrm) *nrm = vec2(-d.y, d.x); return l[i] + d * std::min(s, L); }
            s -= L;
        }
        return l.back();
    };
    const vec2 C = kCastle, A = kAbbey;
    info.camp = land(kSpawn);
    info.spawn = info.camp;
    info.spawnYaw = P.spawnYaw;
    if (P.hasTown) {                                           // the hero wakes in the market square, facing the gate
        vec2 U = Plan::dirVec(P.townDir), s = P.town + U * 1.0f;
        info.spawn = vec3(s.x, P.townY + 0.05f, s.y);
        info.spawnYaw = std::atan2(U.x, U.y);
        info.town = vec3(P.town.x, P.townY, P.town.y);
        info.townHalf = worldgen::kTownHalf;
        info.seaY = P.island > 0 ? kWaterY + kLiftVox / VPM : 0.f;
    }
    info.caveEntrance = at(kEntrance.x, kEntrance.z, 20.f);
    info.castle = vec3(C.x, kYardY, C.y);
    info.abbeyDoor = vec3(A.x - 10.8f, 14.f, A.y);
    info.goblinSpawns.clear(); info.archerSpawns.clear(); info.trollSpawns.clear(); info.batSpawns.clear();

    // ---- along the path through the woods, and in the caves ----
    const float L1 = pathLen(P.pathCave);
    {
        const float frac[5] = { 0.26f, 0.34f, 0.5f, 0.66f, 0.42f }, side[5] = { 4.5f, -5.f, -5.5f, 4.f, 8.f };
        for (int i = 0; i < 5; ++i) {
            vec2 n, q = pathAt(P.pathCave, L1 * frac[i], &n);
            vec2 c = q + n * side[i];
            if (hillAmount(c.x, c.y) > 0.1f || keepClear(c.x, c.y, 0.f, 0.f)) c = q + n * 2.f;
            info.goblinSpawns.push_back(land(c));
        }
    }
    info.goblinSpawns.push_back(at2(caveW(-2, -12), 12.5f));
    info.archerSpawns = { land(caveW(-6, -25)), land(caveW(5, -24)) };
    // ---- castle garrison: goblins in the yard and at the bridge, archers on the walls and among the graves ----
    for (vec3 p : { at(C.x - 7, C.y - 7, 31), at(C.x - 5, C.y + 8, 31), at(C.x - 2, C.y - 9, 31), land(C + vec2(-25, 2.5f)), land(C + vec2(-28, -2)), land(P.paddock + vec2(0, 2.5f)) }) info.goblinSpawns.push_back(p);
    for (vec3 p : { at(C.x, C.y - 11.2f, 31), at(C.x + 7, C.y + 11.2f, 31), at(C.x - 11.6f, C.y + 2, 31), land(P.graveyard), land(P.graveyard + vec2(-2.5f, -4)) }) info.archerSpawns.push_back(p);
    // bats roost under the cave roofs and around the castle towers
    auto roost = [&](float x, float y, float z) {
        RayHit h = w.raycast(vec3(x, y, z), vec3(0, 1, 0), 6.f, true);
        info.batSpawns.push_back(vec3(x, h.hit ? std::max(y, h.pos.y - 0.7f) : y + 0.5f, z));
    };
    auto croost = [&](float lx, float y, float lz) { vec2 q = caveW(lx, lz); roost(q.x, y, q.y); };
    croost(-2, 12.3f, -11);
    for (size_t i = 1; i < gCaveSys.size(); ++i) {             // the same at the mouths of the further cave systems
        useCave((int)i);
        info.goblinSpawns.push_back(at2(caveW(-2, -12), 12.5f));
        info.archerSpawns.push_back(land(caveW(-6, -25))); info.archerSpawns.push_back(land(caveW(5, -24)));
        croost(-2, 12.3f, -11);
    }
    useCave(0);
    for (int i = 0; i < 4; ++i) info.batSpawns.push_back(vec3(C.x + ((i & 1) ? 11.75f : -11.75f), ((i == 1 || i == 2) ? 28.5f : 25.f), C.y + ((i & 2) ? 11.75f : -11.75f)));
    info.batSpawns.push_back(vec3(C.x + 5.75f, 27.5f, C.y));
    info.batSpawns.push_back(vec3(C.x - 13.25f, 24.f, C.y));
    info.batSpawns.push_back(vec3(P.graveyard.x, terrainHeight(P.graveyard.x, P.graveyard.y) + 3.5f, P.graveyard.y));
    // ---- a goblin camp by the stone circle, skeletons among the abbey graves, prowlers by the lake and on the moor ----
    for (vec2 o : { vec2(-8, -4), vec2(-6.5f, -1), vec2(-9.5f, -2) }) info.goblinSpawns.push_back(land(kCircle + o));
    {
        int found = 0;
        for (int k = 0; k < 40 && found < 2; ++k) {                          // two on the lake shore, away from the river
            float a = rng.range(0.f, 6.2832f);
            vec2 q = kLake + vec2(std::cos(a), std::sin(a) * 1.15f) * (12.5f * P.lakeScale + 7.f);
            if (lakeDist(q.x, q.y) < 3.f || P.riverDist(q) < 6.f || q.x < 4 || q.y < 4 || q.x > P.sizeX - 4 || q.y > P.sizeZ - 4) continue;
            info.goblinSpawns.push_back(land(q)); ++found;
        }
        found = 0;
        for (int k = 0; k < 200 && found < 2; ++k) {                         // two roaming the open land
            vec2 q(rng.range(8.f, P.sizeX - 8.f), rng.range(8.f, P.sizeZ - 8.f));
            if (keepClear(q.x, q.y, 3.f) || hillAmount(q.x, q.y) > 0 || torAmount(q.x, q.y) > 0 || length(q - kSpawn) < 45.f || P.forest(q.x, q.y) > 0) continue;
            info.goblinSpawns.push_back(land(q)); ++found;
        }
    }
    for (vec2 ab : P.abbeys) for (vec2 o : { vec2(-4, 9), vec2(4, 8.5f), vec2(-13, -4) }) info.archerSpawns.push_back(land(ab + o));
    info.archerSpawns.push_back(land(P.tors[0].c + vec2(-6, 4)));
    for (const Tor& t : P.tors) info.batSpawns.push_back(vec3(t.c.x, terrainHeight(t.c.x, t.c.y) + 3.5f, t.c.y));
    for (vec2 ab : P.abbeys) info.batSpawns.push_back(vec3(ab.x - 9.3f, kAbbeyY + 8.5f, ab.y - 6.9f));
    // ---- where creatures are met, and how deep each place lies ----
    // Creatures live in the castle, the towers, the dungeon under the abbey, the caves and the dwarven city, and
    // those places are full of them. The open land between has no fixed inhabitants: what is met there is rolled
    // while travelling, hex by hex (see the hexes below and game/Travel.cpp). The towers, the city and the town
    // have added their places already, while they were built.
    {
        auto add = [&](vec3 p, bool air) {
            EncounterSpot e{ p, 0, ES_LAND, (uint8_t)(air ? ES_AIR | ES_HIGH : 0) };
            vec2 q(p.x, p.z);
            float gy = terrainHeight(clamp(p.x, 0.f, P.sizeX), clamp(p.z, 0.f, P.sizeZ));
            if (p.y < gy - 2.5f) {
                bool underAbbey = false;                                     // a dungeon's footprint
                for (vec2 ab : P.abbeys) { vec2 da = q - ab; underAbbey = underAbbey || (da.x > -28.f && da.x < 50.f && da.y > -18.f && da.y < 25.f); }
                if (underAbbey) return;                                      // the dungeon's rooms have places of their own
                e.site = ES_CAVE; e.tier = 1;                                // the way in from the cave mouth
            } else {
                float cb = castleBox(p.x, p.z);
                vec2 dp = abs(q - P.paddock), dg = abs(q - P.graveyard);
                if (cb < 0.f) { e.site = ES_CASTLE; e.tier = p.y > kYardY + 4.5f ? 2 : 1; }
                else if (cb < 18.f || std::max(dp.x, dp.y) < 9.f || std::max(dg.x, dg.y) < 9.f) { e.site = ES_CASTLE; e.tier = 1; }     // the bridge and the grounds
                else if (length((q - P.abbeyNear(q)) / vec2(1.25f, 1.f)) < 16.f) { e.site = ES_DUNGEON; e.tier = 1; }                            // the ruin over the dungeon
                else if (hillAmount(p.x, p.z) > 0.f || length(q - mouthNear(q)) < 9.f) { e.site = ES_CAVE; e.tier = 1; }   // the cave mouth
                else return;                                                 // open land
            }
            if (!air && (lakeDist(p.x, p.z) < 6.f || P.riverDist(q) < 5.f)) e.flags |= ES_WATER;
            info.encounters.push_back(e);
        };
        for (vec3 p : info.goblinSpawns) add(p, false);
        for (vec3 p : info.archerSpawns) add(p, false);
        for (vec3 p : info.batSpawns) add(p, true);
        // the castle: more in the yard and at the gate, a watch on every stretch of wall, and the keep's hall
        const CastlePlan cp = castlePlan(gPlan.seed);
        for (vec2 o : { vec2(-8, 2), vec2(-4, -3), vec2(0, 9.3f), vec2(-9.5f, -9), vec2(-3, 3.5f), vec2(-10.4f, 0) }) add(at(C.x + o.x, C.y + o.y * cp.mz, kYardY + 2.f), false);
        for (vec2 o : { vec2(-6, -11.2f), vec2(8, -11.2f), vec2(11.2f, -5), vec2(11.2f, 6), vec2(-11.2f, -7), vec2(-3, 11.2f) }) add(at(C.x + o.x, C.y + o.y, 31.f), false);
        for (vec2 o : { vec2(4, -1.5f), vec2(6.5f, 2), vec2(8, -2.5f), vec2(3.2f, 2.4f) })
            info.encounters.push_back({ at(C.x + o.x, C.y + (o.y + cp.keepZ / VPM) * cp.mz, kYardY + 2.f), 3, ES_CASTLE, (uint8_t)(o.x > 6 ? ES_LARGE | ES_FIRE : ES_LARGE) });
    }
    // ---- the rolled sites: roosts under the high roofs, and where the old fixed inhabitants would stand ----
    for (const BuiltSite& bs : gBuilt) {
        const SiteInfo& si = info.sites[(size_t)bs.site];
        if (si.kind == ES_TOWER) continue;
        for (size_t i = 0; i < bs.L.rooms.size(); ++i) {
            const SiteRoom& r = bs.L.rooms[i];
            const RoomInfo& ri = info.rooms[(size_t)bs.room[i]];
            const bool monsters = r.type == RT_SOLO || r.type == RT_MOB || r.type == RT_BOSS;
            if (ri.height >= 3.4f && monsters) {                 // bats under a high roof, where the die put monsters
                vec3 q(ri.pos.x + ri.half.x * 0.3f, ri.pos.y + ri.height - 0.9f, ri.pos.z - ri.half.y * 0.3f);
                info.batSpawns.push_back(q);
                info.encounters.push_back({ q, ri.tier, si.kind, (uint8_t)(ES_AIR | ES_HIGH) });
            }
            if (r.type == RT_MOB) for (vec2 o : { vec2(0, 0), vec2(1.4f, 0.8f), vec2(-1.2f, 1.1f) }) info.goblinSpawns.push_back(ri.pos + vec3(o.x, 0.3f, o.y));
            if (r.type == RT_SOLO) info.archerSpawns.push_back(ri.pos + vec3(0, 0.3f, 0));
            // a boss that is "physically strongest" in the caves or the dungeon is the troll
            if (r.type == RT_BOSS && detailOf(r, 0) == 0) info.trollSpawns.push_back(ri.pos + vec3(0, 0.3f, 0));
        }
    }
    fillHexes(info, P, seed);
    fillBiomes(info, P);
    fillAreas(info, P, seed);
    fillAreaDice(info, P, seed);
    fillLairs(info, P, seed);

    // ---- routes for the automated player ----
    info.botCaveRoute.clear();
    if (P.hasTown) {                                           // out of the square, down the gate street and through the gate
        vec2 U = Plan::dirVec(P.townDir);
        for (float u : { 8.f, 16.f, worldgen::kTownHalf - 2.f, worldgen::kTownHalf + 4.f }) { vec2 q = P.town + U * u; info.botCaveRoute.push_back(vec3(q.x, 0, q.y)); }
        info.botCaveRoute.push_back(vec3(kSpawn.x, 0, kSpawn.y));
    }
    for (float s = 6.f; s < L1 - 3.f; s += 6.f) { vec2 q = pathAt(P.pathCave, s); info.botCaveRoute.push_back(vec3(q.x, 0, q.y)); }
    for (vec2 l : { vec2(0, -14), vec2(-2, -9), vec2(-7, -4) }) { vec2 q = caveW(l.x, l.y); info.botCaveRoute.push_back(vec3(q.x, 0, q.y)); }
    if (gCaveBuilt >= 0) { const BuiltSite& bs = gBuilt[(size_t)gCaveBuilt]; vec2 q = caveW(bs.L.rooms[0].c.x, bs.L.rooms[0].c.y); info.botCaveRoute.push_back(vec3(q.x, 0, q.y)); sitePath(bs, 0, bs.L.boss, info.botCaveRoute); if (const GridSite* gs = gridSite(seed, worldgen::MK_CAVE, 0); gs->ok) info.botCaveRoute.insert(info.botCaveRoute.end(), gs->route.begin(), gs->route.end()); }
    info.botDungeonRoute.clear();
    static const vec2 dunRoute[] = { {-8.5f, 0}, {-4, 3.8f}, {6.5f, 3.8f}, {9.3f, 1.8f}, {8.6f, 0}, {1.5f, 0}, {-3.5f, 0} };     // in at the door, round the stairwell, down the stair
    for (vec2 l : dunRoute) info.botDungeonRoute.push_back(vec3(A.x + l.x, 0, A.y + l.y));
    if (gAbbeyBuilt >= 0) { const BuiltSite& bs = gBuilt[(size_t)gAbbeyBuilt]; if (bs.grid) info.botDungeonRoute.insert(info.botDungeonRoute.end(), bs.route.begin(), bs.route.end()); else sitePath(bs, 0, bs.L.boss, info.botDungeonRoute); }
    // the same walks into the further cave systems and dungeons, for VX_BOT_SITE (the mines added theirs when they were built)
    for (size_t i = 1; i < gCaveSys.size(); ++i) {
        useCave((int)i);
        info.siteRoads.push_back(vec3(WorldInfo::kRoadMark, (float)i, 0));
        const vec2 end = caveW(0, -18);
        for (const auto& t : P.tracks) if (t.size() >= 2 && length(t.back() - end) < 0.5f) {
            const float Lt = pathLen(t);
            for (float sd = std::max(0.f, Lt - 60.f); sd < Lt - 3.f; sd += 6.f) { vec2 q = pathAt(t, sd); info.siteRoads.push_back(vec3(q.x, 0, q.y)); }
            break;
        }
        for (vec2 l : { vec2(0, -14), vec2(-2, -9), vec2(-7, -4) }) { vec2 q = caveW(l.x, l.y); info.siteRoads.push_back(vec3(q.x, 0, q.y)); }
        if (gCaveBuilt >= 0) { const BuiltSite& bs = gBuilt[(size_t)gCaveBuilt]; vec2 q = caveW(bs.L.rooms[0].c.x, bs.L.rooms[0].c.y); info.siteRoads.push_back(vec3(q.x, 0, q.y)); sitePath(bs, 0, bs.L.boss, info.siteRoads); if (const GridSite* gs = gridSite(seed, worldgen::MK_CAVE, (int)i); gs->ok) info.siteRoads.insert(info.siteRoads.end(), gs->route.begin(), gs->route.end()); }
    }
    useCave(0);
    for (size_t i = 0; i < gCaveSys.size(); ++i) if (const GridSite* gs = gridSite(seed, worldgen::MK_CAVE, (int)i); gs->ok) {     // from the first hall down to a hand-drawn cave (VX_BOT_SITE=40 + i)
        info.siteRoads.push_back(vec3(WorldInfo::kRoadMark, 40.f + (float)i, 0));
        info.siteRoads.push_back(vec3(gs->origin.x, gs->hallY + gs->base, gs->origin.y));
        info.siteRoads.insert(info.siteRoads.end(), gs->route.begin(), gs->route.end());
    }
    for (size_t i = 1; i < P.abbeys.size() && i < gAbbeyBuilts.size(); ++i) {
        const vec2 ab = P.abbeys[i];
        info.siteRoads.push_back(vec3(WorldInfo::kRoadMark, 10.f + (float)i, 0));
        info.siteRoads.push_back(vec3(ab.x - 10.8f, 0, ab.y));
        for (vec2 l : dunRoute) info.siteRoads.push_back(vec3(ab.x + l.x, 0, ab.y + l.y));
        const BuiltSite& bs = gBuilt[(size_t)gAbbeyBuilts[i]]; if (bs.grid) info.siteRoads.insert(info.siteRoads.end(), bs.route.begin(), bs.route.end()); else sitePath(bs, 0, bs.L.boss, info.siteRoads);
    }

    // ---- camera routes for the benchmark ----
    auto inside = [&](vec3 p) { p.x = clamp(p.x, 2.f, P.sizeX - 2.f); p.z = clamp(p.z, 2.f, P.sizeZ - 2.f); return p; };
    auto over = [&](vec2 q, float y, float clearance) { return inside(vec3(q.x, std::max(y, terrainHeight(clamp(q.x, 0.f, P.sizeX), clamp(q.y, 0.f, P.sizeZ)) + clearance), q.y)); };
    {
        // Forest overview, along the path, into the cave mouth, down to the halls.
        std::vector<vec3>& r = info.benchForest;
        r.clear();
        vec2 d0 = normalize(pathAt(P.pathCave, 8.f) - kSpawn);
        if (P.hasTown) {                                       // over the town wall, down to the square and out through the gate
            vec2 U = Plan::dirVec(P.townDir), V(-U.y, U.x); const float TY = P.townY;
            r.push_back(vec3(P.town.x - U.x * 34.f + V.x * 8.f, TY + 17.f, P.town.y - U.y * 34.f + V.y * 8.f));
            r.push_back(vec3(P.town.x - U.x * 16.f + V.x * 5.f, TY + 10.f, P.town.y - U.y * 16.f + V.y * 5.f));
            r.push_back(vec3(P.town.x - U.x * 3.f + V.x * 1.f, TY + 3.2f, P.town.y - U.y * 3.f + V.y * 1.f));
            r.push_back(vec3(P.town.x + U.x * 9.f, TY + 2.0f, P.town.y + U.y * 9.f));
            r.push_back(vec3(P.town.x + U.x * 20.f, TY + 1.9f, P.town.y + U.y * 20.f));
            r.push_back(vec3(P.town.x + U.x * 27.f, TY + 2.0f, P.town.y + U.y * 27.f));
        } else {
            r.push_back(over(kSpawn - d0 * 12.f, 22.f, 9.f));
            r.push_back(over(kSpawn - d0 * 4.5f, 16.5f, 4.f));
        }
        r.push_back(over(kSpawn + d0 * 3.f, 0.f, 2.2f));
        int nPath = std::max(4, (int)((L1 - 12.f) / 8.5f));
        for (int i = 0; i < nPath; ++i) r.push_back(over(pathAt(P.pathCave, 10.f + (L1 - 14.f) * i / (nPath - 1)), 0.f, 1.9f));
        info.benchCaveStart = (int)r.size() - 1;
        std::vector<vec3> cavePts = { caveW(0, 12.9f, -15), caveW(-2, 11.6f, -9), caveW(-6.5f, 9.3f, -4.5f), caveW(-11, 8.6f, 0) };
        if (gCaveBuilt >= 0) {                                 // on through the chambers to the one the caves are entered for
            const BuiltSite& bs = gBuilt[(size_t)gCaveBuilt];
            std::vector<vec3> way; sitePath(bs, 0, bs.L.boss, way);
            for (vec3 q : way) cavePts.push_back(q + vec3(0, 1.f, 0));
        }
        for (vec3 q : cavePts) {
            RayHit h = w.raycast(q + vec3(0, 0.8f, 0), vec3(0, -1, 0), 30.f, true);
            if (h.hit) q.y = h.pos.y + 1.6f;
            r.push_back(q);
        }
    }
    {
        // Down the road, over the bridge, through the gate, around the yard, over the wall, along the moat,
        // out over the land beyond and back over the towers.
        static const vec3 pts[] = { {-38, 16.5f, -6}, {-28, 14.8f, -1}, {-21, 14.0f, 0}, {-14, 13.9f, 0}, {-8.5f, 13.9f, 0}, {-5, 14.0f, 0.5f}, {-2, 14.2f, 5},
                                    {-5, 15.0f, 9}, {-10, 19.5f, 10.5f}, {-18, 20, 14}, {-14, 17, 22}, {-6, 15.5f, 22.5f}, {6, 15.5f, 22}, {16, 16, 16},
                                    {21.5f, 16, 10}, {20, 17, -2}, {14, 19.5f, -16}, {2, 25, -25}, {-12, 27, -20} };
        info.benchCastle.clear();
        const float cmz = castlePlan(gPlan.seed).mz;
        for (vec3 l : pts) info.benchCastle.push_back(over(C + vec2(l.x, l.z * cmz), l.y, std::fabs(l.x) > 17.f || std::fabs(l.z) > 17.f ? 3.f : 0.f));
    }
    {
        // Along the river and over the lake, past a tor and the stone circle, in at the abbey door, down the
        // stair and through all three levels of the dungeon to the deep hall.
        std::vector<vec3>& r = info.benchSouth;
        r.clear();
        const std::vector<vec2>& mid = P.riverMid;
        float Lm = pathLen(mid);
        r.push_back(over(pathAt(mid, Lm * 0.35f), 21.f, 8.f));
        r.push_back(over(pathAt(mid, Lm * 0.75f), 17.5f, 6.f));
        r.push_back(over(kLake + normalize(mid.back() - kLake) * 8.f, 15.5f, 4.f));
        r.push_back(over(kLake - normalize(mid.back() - kLake) * 6.f, 14.6f, 3.3f));
        const Tor& tor = P.tors[0];
        vec2 toTor = normalize(tor.c - kLake), sideT(-toTor.y, toTor.x);
        r.push_back(over(mix(kLake, tor.c, 0.5f), 17.f, 6.f));
        r.push_back(over(tor.c + sideT * (tor.outer * 0.6f), 19.5f, 5.f));
        r.push_back(over(mix(tor.c, kCircle, 0.55f), 18.f, 6.f));
        r.push_back(over(kCircle + vec2(0, 7.f), 17.f, 5.5f));
        r.push_back(over(A + vec2(-17.f, -11.f), 16.f, 4.f));
        r.push_back(over(A + vec2(-16.5f, -4.f), 15.2f, 2.8f));
        r.push_back(over(A + vec2(-11.5f, 0), 14.3f, 1.7f));
        static const vec3 pts[] = { {-3, 14.2f, 2.6f}, {6, 14.2f, 2.9f}, {9.2f, 14.1f, 1},
                                    {7, 13.3f, 0}, {4, 11.4f, 0}, {1.3f, 9.7f, 0}, {-3, 9.6f, 0.3f} };
        for (vec3 l : pts) r.push_back(vec3(A.x + l.x, l.y, A.y + l.z));
        if (gAbbeyBuilt >= 0) {                                // through the passages to the room the dungeon is entered for
            const BuiltSite& bs = gBuilt[(size_t)gAbbeyBuilt];
            std::vector<vec3> way; sitePath(bs, 0, bs.L.boss, way);
            for (vec3 q : way) r.push_back(q + vec3(0, 1.6f, 0));
        }
        info.benchDungeonStart = 14;
    }
    fillWild(w, info, P);
}

// The sites a seed gives, as the dice fell.
const char* biomeName(int b) { static const char* n[BI_COUNT] = { "WATER", "PLAINS", "FOREST", "MOUNTAINS", "SWAMP" }; return n[b < 0 || b >= BI_COUNT ? 0 : b]; }
const char* areaKindName(int k) { static const char* n[AR_COUNT] = { "DUNGEON", "CASTLE", "TOWER", "CAVES", "MINES" }; return n[k < 0 || k >= AR_COUNT ? 0 : k]; }
bool megaPlace(uint32_t seed, glm::vec3& hall, glm::vec2& mid, float& radius, std::string& why) {
    plan(seed);
    const MegaSite& M = megaSite(seed);
    if (!M.ok) { why = M.why; return false; }
    vec2 lo(1e9f), hi(-1e9f);
    for (const GridSite& gs : M.lv) {
        const worldgen::GridMap& g = gs.m->grid;
        for (int y = 0; y < g.H; ++y) for (int x = 0; x < g.W; ++x) if (gs.reached(x, y)) { const vec2 w = gs.world(gs.S((float)x + 0.5f, (float)y + 0.5f)); lo = min(lo, w); hi = max(hi, w); }
    }
    const GridSite& top = M.lv[0];
    const vec2 h = top.world(top.hallC);
    lo = min(lo, h); hi = max(hi, h);
    hall = vec3(h.x, top.base + top.hallY + kLift, h.y);
    mid = (lo + hi) * 0.5f; radius = length(hi - lo) * 0.5f;
    return true;
}
bool megaAreaAt(uint32_t seed, int level, int key, glm::vec3& stand, glm::vec3& mid) {
    plan(seed);
    const MegaSite& M = megaSite(seed);
    if (!M.ok || level < 1 || level > (int)M.lv.size()) return false;
    const GridSite& gs = M.lv[(size_t)level - 1];
    for (const SiteRoom& r : gs.L.rooms) if (r.key == key) {
        const vec2 ax = r.half.x >= r.half.y ? vec2(1, 0) : vec2(0, 1);
        const vec2 c = gs.world(r.c), e = gs.world(r.c - ax * (std::max(r.half.x, r.half.y) - 1.0f));
        const float y = gs.base + gs.hallY + r.y + kLift;
        mid = vec3(c.x, y, c.y); stand = vec3(e.x, y, e.y);
        return true;
    }
    return false;
}
void printMega(uint32_t seed) {
    plan(seed);
    const std::vector<worldgen::MegaDungeon>& all = worldgen::megaDungeons();
    if (all.empty()) { printf("mega dungeons: none saved (see docs/MEGA_DUNGEONS.md)\n"); return; }
    printf("mega dungeons saved: %zu\n", all.size());
    const auto& picks = worldgen::megasFor(seed);
    for (const worldgen::MegaDungeon& m : all) printf("  %s%s%s  (%s, under a %s, %zu levels, from %s)\n", std::find(picks.begin(), picks.end(), &m) != picks.end() ? "* " : "  ", m.name.c_str(), m.fixed ? ", in every world" : "", m.theme.c_str(), worldgen::mapKindName(m.kind), m.levels.size(), m.file.c_str());
    if (picks.empty()) { printf("this world holds none of them\n"); return; }
    for (int slot = 0; slot < (int)picks.size(); ++slot) {
    const worldgen::MegaDungeon* pick = picks[(size_t)slot];
    const MegaSite& M = megaSite(seed, slot);
    if (!M.ok) { printf("%s is not built in this world: %s\n", pick->name.c_str(), M.why.c_str()); continue; }
    const GridSite& top = M.lv[0];
    const vec2 h = top.world(top.hallC);
    printf("%s lies under %s %d, first hall at (%.0f, %.1f, %.0f); %s\n", pick->name.c_str(), worldgen::mapKindName(M.kind), M.index + 1, h.x, top.base + top.hallY + kLift, h.y, worldgen::dangerName(top.L.danger));
    for (size_t l = 0; l < M.lv.size(); ++l) {
        const GridSite& gs = M.lv[l]; const worldgen::MegaLevel& ml = pick->levels[l];
        printf("  level %zu: %s, %d by %d squares (%.0f by %.0f m), %d squares of floor, %zu encounter areas and %zu rooms found, floor %.0f m below the first hall\n", l + 1, gs.L.name.c_str(), ml.grid.W, ml.grid.H,
               ml.grid.W * ml.grid.meters(), ml.grid.H * ml.grid.meters(), ml.plan.reached, ml.areas.size(), ml.plan.rooms.size() - ml.areas.size(), top.hallY - gs.y0);
        for (size_t i = 1; i < gs.L.rooms.size(); ++i) {
            const worldgen::SiteRoom& r = gs.L.rooms[i];
            if (r.key <= 0) continue;
            const worldgen::MegaArea* a = pick->area((int)l + 1, r.key);
            std::string who;
            for (const worldgen::MegaGroup& g : a->creatures) who += (who.empty() ? "" : ", ") + std::to_string(g.count) + " " + g.creature;
            const vec2 wm = gs.world(r.c);
            printf("    area %d %s: %s%s%s%s%s%s%s", r.key, a->name.c_str(), worldgen::roomTypeName(r.type), who.empty() ? "" : "; ", who.c_str(), a->gold > 0 ? ("; " + std::to_string(a->gold) + " gold").c_str() : "", r.rough ? "" : " (a clear room)",
                   r.look ? ", furnished as a " : (a->look ? ", NOT furnished as asked: it is no clear room" : ""), r.look ? worldgen::megaLookName(r.look) : "");
            if (getenv("VX_SITE_DEBUG")) printf(" at (%.1f, %.1f, %.1f), %.1f by %.1f m", wm.x, gs.base + gs.hallY + r.y + kLift, wm.y, r.half.x * 2.f, r.half.y * 2.f);
            printf("\n");
        }
    }
    }
}
void printSites(uint32_t seed) {
    const Plan& P = plan(seed);
    printMega(seed);
    const AreaNames names = areaNames(seed, P);
    {   // the biomes, as shares of the dry land, and the two areas that are not rolled room by room
        WorldInfo bi; fillHexes(bi, P, seed); fillBiomes(bi, P); fillLairs(bi, P, seed);
        int n[BI_COUNT] = { 0 }, land = 0;
        for (uint8_t b : bi.biomes) { ++n[b & 7]; if (b & 7) ++land; }
        printf("biomes (%.0f m cells):", bi.biomeCell);
        for (int b = BI_PLAINS; b < BI_COUNT; ++b) printf("  %s %d%%", worldgen::biomeName(b), land ? (n[b] * 100 + land / 2) / land : 0);
        printf("\nlairs in the open country: %zu\n", bi.encounters.size());
        auto where = [&](vec2 q) { int b = bi.biomeCellAt(q.x, q.y); return worldgen::biomeName(b < 0 ? 0 : (b & 7)); };
        auto diceOf = [&](uint32_t id) {                          // the area's dice by the rules for adventuring sites: laid on its posts when the land is built
            const worldgen::AreaDice D = worldgen::rollAreaDice(seed, id);
            printf("    %s: %zu dice:", worldgen::sizeName(D.size), D.dice.size());
            for (size_t k = 0; k < D.dice.size(); ++k) { const worldgen::SiteRoom& r = D.dice[k]; printf(" %d %s%s%s", r.roll, worldgen::roomTypeName(r.type), r.objective ? " (the master)" : "", k + 1 < D.dice.size() ? "," : "\n"); }
        };
        printf("the castle at (%.0f, %.0f): %s  (%s, encounter table: ruins; stands in the %s)\n", P.castle.x, P.castle.y, names.castle.c_str(), worldgen::dangerName(dangerD6(seed, 3)), where(P.castle));
        diceOf(3u);
        for (size_t i = 0; i < P.cities.size(); ++i) { printf("the mines, gate at (%.0f, %.0f): %s  (%s, encounter table: deep tunnels; under the %s)\n", P.cities[i].gate.x, P.cities[i].gate.y, names.mines[i].c_str(), worldgen::dangerName(dangerD6(seed, siteId(4, (int)i))), where(P.cities[i].gate)); diceOf((uint32_t)siteId(4, (int)i)); }
        gPlan = P;
        for (size_t i = 0; i < P.cities.size(); ++i) printf("  mine %zu: %s\n", i + 1, mineSummary((int)i).c_str());
    }
    {   // the hexes: danger levels and points of interest; the settlements with their districts
        WorldInfo hi; fillHexes(hi, P, seed);
        int land = 0, dn[4] = { 0 };
        for (int r = 0; r < hi.hexRows; ++r) for (int c = 0; c < hi.hexCols; ++c) { vec2 q = hi.hexCentre(c, r); if (q.x > P.sizeX || q.y > P.sizeZ || P.coast(q.x, q.y) < 0.f) continue; ++land; ++dn[hexDanger(hi.hexes[(size_t)r * hi.hexCols + c])]; }
        printf("hexes (%.0f m across): %d on land; safe %d, unsafe %d, risky %d, deadly %d; %zu points of interest, %d more found no ground to stand on\n", hi.hexAcross, land, dn[0], dn[1], dn[2], dn[3], gPois.size(), gPoiLost);
        int byLoc[worldgen::PL_COUNT] = { 0 };
        for (const PoiSite& ps : gPois) ++byLoc[ps.location];
        printf(" ");
        for (int l = 1; l < worldgen::PL_COUNT; ++l) if (byLoc[l]) printf(" %s %d,", worldgen::poiLocationName(l), byLoc[l]);
        printf("\n");
        for (const PoiSite& ps : gPois) {
            char dice[48];
            if (ps.chosen) snprintf(dice, sizeof(dice), "set on the map"); else snprintf(dice, sizeof(dice), "d6 1, d20 %d", ps.roll.locationD20);
            if (ps.settlement == -2) { printf("  hex %2d,%2d  %-16s at (%4.0f, %4.0f)  %s: %s, the town the hero starts in\n", ps.col, ps.row, worldgen::poiLocationName(ps.location), ps.c.x, ps.c.y, dice, P.townName.c_str()); continue; }
            printf("  hex %2d,%2d  %-16s at (%4.0f, %4.0f)  %s; d20 %d %s%s%s%s%s\n", ps.col, ps.row, worldgen::poiLocationName(ps.location), ps.c.x, ps.c.y, dice, ps.roll.developmentD20, worldgen::poiDevelopmentName(ps.roll.development),
                   ps.roll.cataclysm ? ": " : "", worldgen::cataclysmName(ps.roll.cataclysm), ps.settlement >= 0 ? "  <- " : "", ps.settlement >= 0 ? P.settlements[(size_t)ps.settlement].plan.name.c_str() : "");
        }
        for (const worldgen::Settlement& st : P.settlements) {
            const worldgen::SettlePlan& sp = st.plan;
            printf("settlement %s at (%.0f, %.0f): %s (d6 %d: %dd%d), %s, %s, gate toward %s\n", sp.name.c_str(), st.c.x, st.c.y, worldgen::settleTypeName(sp.type), sp.typeD6, worldgen::settleDice(sp.type), worldgen::settleSides(sp.type),
                   worldgen::alignmentName(sp.alignment), sp.walled() ? "walled" : "open", st.dir == 0 ? "+x" : st.dir == 1 ? "-x" : st.dir == 2 ? "+z" : "-z");
            for (size_t i = 0; i < sp.districts.size(); ++i) {
                const worldgen::SettleDistrict& d = sp.districts[i];
                printf("    district %zu  die %d  %-19s %d points of interest:", i + 1, d.roll, worldgen::districtName(d.roll), d.pois);
                for (int k = 0; k < d.pois; ++k) printf("%s %s (d6 %d)", k ? "," : "", worldgen::buildingName(worldgen::districtBuilding(d.roll, d.poi[k])), d.poi[k]);
                printf("%s\n", d.seat ? "   <- the seat of government" : "");
            }
        }
    }
    auto show = [](const char* what, const worldgen::SiteLayout& L, int floors, const std::string& name) {
        if (L.rooms.empty()) { printf("%s: no layout\n", what); return; }
        printf("%s: %s  (%s %s, %s, %zu rooms on %d levels)\n", what, name.c_str(), worldgen::sizeName(L.size), worldgen::typeName(L.type), worldgen::dangerName(L.danger), L.rooms.size(), L.levels + floors);
        for (size_t i = 0; i < L.rooms.size(); ++i) {
            const worldgen::SiteRoom& r = L.rooms[i];
            const char* a = worldgen::detailName(r.type, 0, r.a); const char* b = worldgen::detailName(r.type, 1, r.b);
            char where[32];
            if (r.floor) snprintf(where, sizeof(where), "floor %d", r.floor); else snprintf(where, sizeof(where), "%s %d", floors ? "under, level" : "level", r.level);
            printf("    room %2zu  %-15s d10 %2d  %-13s %s%s%s%s\n", i + 1, where, r.roll, worldgen::roomTypeName(r.type), a, *b ? ", " : "", b, r.objective ? "   <- the site's objective" : "");
        }
    };
    for (size_t i = 0; i < P.abbeys.size(); ++i) { char what[64]; snprintf(what, sizeof(what), "the dungeon under the abbey at (%.0f, %.0f)", P.abbeys[i].x, P.abbeys[i].y); show(what, rollAbbey(seed, (int)i), 0, names.dungeons[i]); }
    for (size_t i = 0; i < gCaveSys.size(); ++i) { char what[64]; snprintf(what, sizeof(what), "the caves under the hill at (%.0f, %.0f)", P.caves[i].hill.x, P.caves[i].hill.y); show(what, gCaveSys[i].layout, 0, names.caves[i]); }
    for (size_t i = 0; i < P.towers.size(); ++i) {
        const worldgen::TowerSite& t = P.towers[i];
        char what[64]; snprintf(what, sizeof(what), "%s at (%.0f, %.0f)", t.kind == 0 ? "watchtower" : t.kind == 1 ? "keep" : "spire", t.c.x, t.c.y);
        const int F = towerFloorsBuilt(t);
        for (int& w : gBlockWhy) w = 0;
        const GridSite* gs = gridSite(seed, worldgen::MK_TOWER, (int)i);
        if (gs->ok) { char w2[96]; snprintf(w2, sizeof(w2), "under the %s", what); show(w2, gs->L, 0, names.towers[i]); }
        else show(what, rollTower(seed, (int)i, t, F), F, names.towers[i]);
        if (getenv("VX_SITE_DEBUG")) printf("    blocked: coast %d water %d castle/town %d hill %d ground %d towers %d of %d; ground at entry %.1f vs base %.1f\n", gBlockWhy[0], gBlockWhy[1], gBlockWhy[2], gBlockWhy[3], gBlockWhy[4], gBlockWhy[5], gBlockWhy[7],
            terrainHeight(t.c.x - Plan::dirVec(t.dir).x * 9.5f, t.c.y - Plan::dirVec(t.dir).y * 9.5f), t.baseY);
    }
}

// A top-down picture of the land a seed gives, without generating any voxels: one pixel per 20 cm.
// 24-bit BMP, bottom-up, rows padded to 4 bytes
static bool writeBmp(const std::string& path, int W, int H, const std::vector<uint8_t>& img) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    int rowBytes = (W * 3 + 3) & ~3;
    uint32_t size = 54 + (uint32_t)rowBytes * H;
    uint8_t hdr[54] = { 'B', 'M' };
    auto le = [&](int off, uint32_t v) { hdr[off] = v & 255; hdr[off + 1] = (v >> 8) & 255; hdr[off + 2] = (v >> 16) & 255; hdr[off + 3] = v >> 24; };
    le(2, size); le(10, 54); le(14, 40); le(18, (uint32_t)W); le(22, (uint32_t)H); hdr[26] = 1; hdr[28] = 24; le(34, (uint32_t)rowBytes * H);
    fwrite(hdr, 1, 54, f);
    std::vector<uint8_t> line(rowBytes, 0);
    for (int y = H - 1; y >= 0; --y) {
        for (int x = 0; x < W; ++x) { const uint8_t* s = &img[((size_t)y * W + x) * 3]; line[x * 3] = s[2]; line[x * 3 + 1] = s[1]; line[x * 3 + 2] = s[0]; }
        fwrite(line.data(), 1, rowBytes, f);
    }
    fclose(f);
    return true;
}

// The colour of one point of the top-down map. px: meters a pixel covers; x, y: the pixel (for the hatched footprints);
// game: for the maps shown in play (MapScreen.cpp), without the footprints of what lies underground.
static vec3 mapPixel(const Plan& P, float mx, float mz, float px, int x, int y, bool relief, bool game) {
    const float mk = px / 0.2f;
    vec2 p(mx, mz);
    float hill, h = terrainHeight(mx, mz, &hill);
    const float sd = game ? std::max(0.4f, px * 0.6f) : 0.4f;       // the in-game maps are coarser: the slope is taken over a pixel's width
    float shade = 1.f + 0.55f * clamp((terrainHeight(mx - sd, mz - sd) - terrainHeight(mx + sd, mz + sd)) / (2.f * sd) * (P.rollHeight > 0 ? 2.5f : 1.f), -1.f, 1.f);
    float forest;
    Biome b = biomeAt(mx, mz, &forest);
    vec3 c = b == B_FOREST ? vec3(0.16f, 0.36f, 0.14f) : (b == B_MOOR ? vec3(0.45f, 0.34f, 0.45f) : vec3(0.42f, 0.62f, 0.26f));
    if (b == B_DEEP) c = game ? vec3(0.09f, 0.26f, 0.12f) : vec3(0.05f, 0.2f, 0.09f);
    if (b == B_SWAMP) c = vec3(0.36f, 0.4f, 0.22f);
    if (hill > 0.3f || torAmount(mx, mz) > 0.15f) c = vec3(0.52f, 0.5f, 0.47f);
    if (h > kSnowLine) c = vec3(0.92f, 0.94f, 0.97f);
    if (P.cragged(mx, mz) != P.cragged(mx + 2.f * px, mz) || P.cragged(mx, mz) != P.cragged(mx, mz + 2.f * px)) c = vec3(0.2f, 0.17f, 0.15f);    // the wall of crags
    c *= (0.8f + 0.03f * std::min(h - 12.f, 8.f) + (h > 20.f ? 0.006f * std::min(h - 20.f, 30.f) : 0.f)) * shade;
    if (h >= kWaterY && P.coast(mx, mz) < 16.f && h < kWaterY + 0.6f) c = vec3(0.86f, 0.8f, 0.6f);     // beach
    float dB = castleBox(mx, mz);
    if (dB <= 0.15f) c = dB > -1.6f ? vec3(0.35f) : vec3(0.62f, 0.58f, 0.5f);
    else if (h < kWaterY) c = mix(mix(vec3(0.3f, 0.55f, 0.8f), vec3(0.1f, 0.25f, 0.55f), clamp((kWaterY - h) / 1.2f, 0.f, 1.f)), vec3(0.05f, 0.14f, 0.38f), clamp((kWaterY - h - 1.2f) / 3.5f, 0.f, 1.f));
    else if (distToPath(p) < (game ? std::max(1.1f, px * 0.8f) : 1.1f * std::max(1.f, mk * 0.6f))) c = vec3(0.78f, 0.66f, 0.42f);
    else { float bd, by, bw; if (P.brookAt(mx, mz, bd, by, bw) && bd < std::max(bw, 0.7f * px)) c = vec3(0.25f, 0.5f, 0.85f); }
    if (length((p - P.abbeyNear(p)) / vec2(1.25f, 1.f)) < 8.2f) c = vec3(0.6f, 0.6f, 0.56f);
    float dT = P.townBox(mx, mz);
    if (dT < 0.f) c = dT > -1.6f ? vec3(0.3f) : (((int)(mx * 0.5f) + (int)(mz * 0.5f)) & 1 ? vec3(0.7f, 0.62f, 0.5f) : vec3(0.64f, 0.57f, 0.47f));
    vec2 a = p - P.abbeyNear(p);                                 // the dungeon's footprint, drawn faintly
    if (!game && a.x > -24.4f && a.x < 46.4f && a.y > -14.4f && a.y < 21.4f && ((x + y) & 3) == 0) c = mix(c, vec3(0.9f, 0.2f, 0.2f), 0.45f);
    if (!game) for (const worldgen::CitySite& ct : P.cities) {            // the halls under the mountains, drawn faintly
        vec2 uv = ct.toCity(p);
        if (uv.x > 0 && uv.x < worldgen::kCityLen && std::fabs(uv.y) < worldgen::kCityHalf && ((x + y) & 7) == 0) c = mix(c, vec3(0.2f, 0.5f, 1.f), 0.4f);
    }
    if (relief) {       // VX_MAP_RELIEF=1: the heights alone, tinted from the plain (green) over the hills (ochre, brown) to the peaks (grey, white)
        static const vec3 tint[6] = { {0.36f, 0.6f, 0.3f}, {0.6f, 0.72f, 0.38f}, {0.8f, 0.74f, 0.45f}, {0.62f, 0.47f, 0.32f}, {0.6f, 0.58f, 0.56f}, {0.97f, 0.97f, 0.99f} };
        static const float at[6] = { 11.f, 16.f, 24.f, 34.f, 46.f, 60.f };
        vec3 t = tint[0];
        for (int k = 0; k < 5; ++k) if (h > at[k]) t = mix(tint[k], tint[k + 1], clamp((h - at[k]) / (at[k + 1] - at[k]), 0.f, 1.f));
        float sh = 1.f + 0.7f * clamp((terrainHeight(mx - 1.5f, mz - 1.5f) - terrainHeight(mx + 1.5f, mz + 1.5f)) / 3.f * 1.6f, -1.f, 1.f);
        float bd, by, bw;
        bool brook = P.brookAt(mx, mz, bd, by, bw) && bd < std::max(bw, 0.8f * px);
        c = h < kWaterY || brook ? vec3(0.2f, 0.42f, 0.8f) : t * sh;
        if (!brook && h >= kWaterY && distToPath(p) < 0.8f * std::max(1.f, mk * 0.6f)) c = vec3(0.35f, 0.25f, 0.2f);
    }
    return c;
}

bool writeMap(uint32_t seed, const std::string& path) {
    const Plan& P = plan(seed);
    if (getenv("VX_MAP_GAME")) {       // VX_MAP_GAME=1: the world map as the game shows it (MapScreen.cpp), 1024 pixels across
        std::vector<uint8_t> rgba, rgb((size_t)1024 * 1024 * 3);
        drawMap(seed, vec2(0), vec2(P.sizeX, P.sizeZ), 1024, 1024, rgba, (int)std::max(1u, std::thread::hardware_concurrency()));
        for (size_t i = 0; i < (size_t)1024 * 1024; ++i) for (int k = 0; k < 3; ++k) rgb[i * 3 + k] = rgba[i * 4 + k];
        return writeBmp(path, 1024, 1024, rgb);
    }
    const float px = P.sizeX > 600.f ? 0.5f : 0.2f;       // 20 cm a pixel for the small test lands, 50 cm for the island
    const float mk = px / 0.2f;                            // markers grow with the pixel so they stay visible
    int W = (int)(P.sizeX / px), H = (int)(P.sizeZ / px);
    std::vector<uint8_t> img((size_t)W * H * 3);
    auto put = [&](int x, int y, vec3 c) {
        if (x < 0 || y < 0 || x >= W || y >= H) return;
        uint8_t* o = &img[((size_t)y * W + x) * 3];
        c = clamp(c, vec3(0.f), vec3(1.f)) * 255.f;
        o[0] = (uint8_t)c.x; o[1] = (uint8_t)c.y; o[2] = (uint8_t)c.z;
    };
    const bool relief = getenv("VX_MAP_RELIEF") != nullptr;
    std::atomic<int> row{0};
    auto work = [&]() {
        for (int y; (y = row++) < H;) for (int x = 0; x < W; ++x) {
            put(x, y, mapPixel(P, (x + 0.5f) * px, (y + 0.5f) * px, px, x, y, relief, false));
        }
    };
    {
        std::vector<std::thread> th;
        for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency()); ++i) th.emplace_back(work);
        for (auto& t : th) t.join();
    }
    auto disc = [&](vec2 c, float r, vec3 col) {
        for (int y = (int)((c.y - r) / px); y <= (int)((c.y + r) / px); ++y) for (int x = (int)((c.x - r) / px); x <= (int)((c.x + r) / px); ++x)
            if (length(vec2((x + 0.5f) * px, (y + 0.5f) * px) - c) < r) put(x, y, col);
    };
    for (const CaveElem& e : gCave) {                                    // the caves, as outlines of their tunnels and halls
        if (e.type == 2) continue;
        bool hall = e.type == 1 || e.type == 3;
        int n = hall ? 1 : 24;
        for (int k = 0; k <= n; ++k) {
            vec3 q = hall ? e.a : mix(e.a, e.b, (float)k / n);
            float r = hall ? std::max(e.b.x, e.b.z) : mix(e.ra, e.rb, (float)k / n);
            for (float an = 0; an < 6.2832f; an += 0.02f) { vec2 o = (vec2(q.x, q.z) + vec2(std::cos(an), std::sin(an)) * r) / VPM; put((int)(o.x / px), (int)(o.y / px), vec3(1.f, 0.85f, 0.2f)); }
        }
    }
    disc(kSpawn, 1.4f * mk, vec3(1.f, 1.f, 1.f)); disc(kSpawn, 0.8f * mk, vec3(0.9f, 0.1f, 0.1f));      // the camp
    const bool biomes = !relief && getenv("VX_MAP_BIOMES") != nullptr;
    if (biomes) {    // VX_MAP_BIOMES=1: the land tinted by its biome (plains yellow-green, forest dark green, mountains grey-brown, swamp violet)
        WorldInfo bi; fillBiomes(bi, P);
        static const vec3 bcol[BI_COUNT] = { {0.2f, 0.4f, 0.75f}, {0.72f, 0.8f, 0.3f}, {0.1f, 0.42f, 0.12f}, {0.6f, 0.52f, 0.46f}, {0.55f, 0.3f, 0.62f} };
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
            const float mx = (x + 0.5f) * px, mz = (y + 0.5f) * px;
            const int b = bi.biomeCellAt(mx, mz) & 7;
            if (b == BI_NONE) continue;
            uint8_t* o = &img[((size_t)y * W + x) * 3];
            const bool edge = b != (bi.biomeCellAt(mx + px, mz) & 7) || b != (bi.biomeCellAt(mx, mz + px) & 7);
            for (int k = 0; k < 3; ++k) o[k] = (uint8_t)(edge ? 20 : o[k] * 0.4f + bcol[b][k] * 255.f * 0.6f);
        }
    }
    if (!relief) {   // the travel hexes: outlines, and a dot at each centre coloured by danger (green safe, yellow unsafe, orange risky, red deadly)
        WorldInfo hi;
        fillHexes(hi, P, seed);
        static const vec3 dcol[4] = { {0.2f, 0.9f, 0.3f}, {1.f, 0.95f, 0.2f}, {1.f, 0.55f, 0.1f}, {0.95f, 0.1f, 0.1f} };
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
            float mx = (x + 0.5f) * px, mz = (y + 0.5f) * px;
            int a = hi.hexAt(mx, mz);
            if (a != hi.hexAt(mx + px, mz) || a != hi.hexAt(mx, mz + px)) { uint8_t* o = &img[((size_t)y * W + x) * 3]; o[0] = (uint8_t)(o[0] * 0.45f); o[1] = (uint8_t)(o[1] * 0.45f); o[2] = (uint8_t)(o[2] * 0.45f); }
        }
        if (biomes) {                                                    // the lairs of the open country, as dark dots with a pale ring
            fillBiomes(hi, P); fillLairs(hi, P, seed);
            for (const EncounterSpot& e : hi.encounters) { disc(vec2(e.pos.x, e.pos.z), 2.6f * mk, vec3(1.f, 0.95f, 0.85f)); disc(vec2(e.pos.x, e.pos.z), 1.7f * mk, vec3(0.45f, 0.05f, 0.05f)); }
        }
        if (!biomes) for (int r = 0; r < hi.hexRows; ++r) for (int c = 0; c < hi.hexCols; ++c) { vec2 q = hi.hexCentre(c, r); if (P.coast(q.x, q.y) < 0.f) continue; disc(q, 2.2f * mk, vec3(0.05f)); disc(q, 1.6f * mk, dcol[hexDanger(hi.hexes[(size_t)r * hi.hexCols + c])]); }
    }
    for (int i = 0; i < 11; ++i) { float an = i * 6.2832f / 11 + 0.2f; disc(kCircle + vec2(std::cos(an), std::sin(an)) * 4.9f, 0.5f, vec3(0.85f)); }
    for (vec2 q : { P.paddock, P.graveyard }) for (float t = -7.f; t <= 7.f; t += 0.1f) for (int k = 0; k < 4; ++k) {
        vec2 o = q + (k == 0 ? vec2(t, -7) : k == 1 ? vec2(t, 7) : k == 2 ? vec2(-7, t) : vec2(7, t));
        put((int)(o.x / px), (int)(o.y / px), q == P.paddock ? vec3(0.95f, 0.85f, 0.3f) : vec3(0.2f));
    }
    for (vec2 f : P.fords) disc(f, 1.0f * mk, vec3(1.f, 0.5f, 0.f));
    for (const worldgen::TowerSite& t : P.towers) { disc(t.c, 5.2f * std::max(1.f, mk * 0.6f), vec3(0.25f)); disc(t.c, 3.8f * std::max(1.f, mk * 0.6f), t.kind == 0 ? vec3(0.7f) : t.kind == 1 ? vec3(0.8f, 0.7f, 0.5f) : vec3(0.6f, 0.45f, 0.85f)); }
    for (const worldgen::CitySite& ct : P.cities) { disc(ct.gate, 2.4f * std::max(1.f, mk * 0.6f), vec3(0.1f)); disc(ct.gate, 1.5f * std::max(1.f, mk * 0.6f), vec3(1.f, 0.8f, 0.2f)); }
    for (const CaveSys& c : gCaveSys) { vec2 m(c.entrance.x, c.entrance.z); disc(m, 2.4f * std::max(1.f, mk * 0.6f), vec3(0.1f)); disc(m, 1.5f * std::max(1.f, mk * 0.6f), vec3(0.9f, 0.3f, 0.9f)); }
    for (vec2 ab : P.abbeys) { disc(ab + vec2(-13.f, 0), 2.4f * std::max(1.f, mk * 0.6f), vec3(0.1f)); disc(ab + vec2(-13.f, 0), 1.5f * std::max(1.f, mk * 0.6f), vec3(0.95f, 0.2f, 0.2f)); }
    return writeBmp(path, W, H, img);
}

// The same map for the game: the land between two corners (meters) as W x H pixels of RGBA, row 0 at the low z.
// Reads the plan only, so it may run on a thread of its own once no world is being generated.
void drawMap(uint32_t seed, vec2 lo, vec2 hi, int W, int H, std::vector<uint8_t>& rgba, int threads) {
    const Plan& P = plan(seed);
    rgba.assign((size_t)W * H * 4, 255);
    const vec2 step = (hi - lo) / vec2((float)W, (float)H);
    const float px = std::max(step.x, step.y);
    std::atomic<int> row{0};
    auto work = [&]() {
        for (int y; (y = row++) < H;) for (int x = 0; x < W; ++x) {
            const float mx = lo.x + (x + 0.5f) * step.x, mz = lo.y + (y + 0.5f) * step.y;
            vec3 c(0.05f, 0.14f, 0.38f);                                   // beyond the grid: the open sea
            if (mx >= 0 && mz >= 0 && mx < P.sizeX && mz < P.sizeZ) c = mapPixel(P, mx, mz, px, x, y, false, true);
            c = clamp(c, vec3(0.f), vec3(1.f)) * 255.f;
            uint8_t* o = &rgba[((size_t)y * W + x) * 4];
            o[0] = (uint8_t)c.x; o[1] = (uint8_t)c.y; o[2] = (uint8_t)c.z;
        }
    };
    std::vector<std::thread> th;
    for (int i = 0; i < std::max(1, threads); ++i) th.emplace_back(work);
    for (auto& t : th) t.join();
}

namespace {
struct Blob {
    std::vector<uint8_t> d; size_t at = 0; bool ok = true;
    template <class T> void put(const T& v) { const uint8_t* p = (const uint8_t*)&v; d.insert(d.end(), p, p + sizeof(T)); }
    template <class T> void putv(const std::vector<T>& v) { put<uint64_t>(v.size()); const uint8_t* p = (const uint8_t*)v.data(); d.insert(d.end(), p, p + v.size() * sizeof(T)); }
    template <class T> void get(T& v) { if (at + sizeof(T) > d.size()) { ok = false; return; } memcpy(&v, &d[at], sizeof(T)); at += sizeof(T); }
    template <class T> void getv(std::vector<T>& v) {
        uint64_t n = 0; get(n);
        if (!ok || at + n * sizeof(T) > d.size()) { ok = false; return; }
        v.resize(n); if (n) memcpy(v.data(), &d[at], n * sizeof(T)); at += n * sizeof(T);
    }
};
template <class B, class I> void infoFields(B& b, I& i, bool write) {
    auto f = [&](auto& v) { if (write) b.put(v); else b.get(const_cast<std::remove_const_t<std::remove_reference_t<decltype(v)>>&>(v)); };
    auto fv = [&](auto& v) { if (write) b.putv(v); else b.getv(const_cast<std::remove_const_t<std::remove_reference_t<decltype(v)>>&>(v)); };
    fv(i.benchDeep); fv(i.benchSwamp); fv(i.benchPass); fv(i.passRoads); fv(i.siteRoads);
    f(i.spawn); f(i.caveEntrance); fv(i.lights); fv(i.goblinSpawns); fv(i.archerSpawns); fv(i.trollSpawns); fv(i.batSpawns);
    fv(i.encounters); f(i.castle); f(i.spawnYaw); f(i.abbeyDoor); fv(i.botCaveRoute); fv(i.botDungeonRoute);
    fv(i.benchForest); fv(i.benchCastle); fv(i.benchSouth); f(i.benchCaveStart); f(i.benchDungeonStart);
    fv(i.botCityRoute); fv(i.benchCity); fv(i.botTowerRoute);
    f(i.town); f(i.townHalf); f(i.camp); f(i.hexAcross); f(i.hexCols); f(i.hexRows); fv(i.hexes); f(i.seaY);
    fv(i.sites); fv(i.rooms);
    f(i.biomeCell); f(i.biomeCols); f(i.biomeRows); fv(i.biomes); fv(i.areas);
    fv(i.doors); fv(i.props); fv(i.voids);
    f(i.townName); fv(i.settlements); fv(i.pois);
}
}

std::vector<uint8_t> serializeInfo(const WorldInfo& info) {
    Blob b;
    infoFields(b, info, true);
    return b.d;
}
bool deserializeInfo(const std::vector<uint8_t>& data, WorldInfo& info) {
    Blob b; b.d = data;
    infoFields(b, info, false);
    return b.ok;
}

} // namespace worldgen
