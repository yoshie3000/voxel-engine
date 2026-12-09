#include "world/WorldGen.h"
#include "world/Materials.h"
#include "core/Noise.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

using namespace glm;
using noise::perlin2; using noise::perlin3; using noise::fbm2; using noise::fbm3;

namespace {

constexpr float VPM = VOXELS_PER_METER;

// ---------------------------------------------------------------------------
// Layout (meters). World is 153.6 x 32 x 153.6 m. North half: the forest and the cave hill in the west,
// the castle with its moat, the river and the meadows in the east. South half: heath and moor, the
// river running on into a marshy lake, a stone circle, two tors and a ruined abbey over the dungeon.
// ---------------------------------------------------------------------------
const float kWorldX = 153.6f, kWorldZ = 153.6f, kOldZ = 76.8f;
const vec2 kCastle(118.f, 38.f);      // centre of the castle
const float kWaterY = 11.25f;         // river and moat surface
const float kYardY = 12.3f;           // castle ground level
const float kMoatBox = 13.5f;         // the castle platform is a square of this half size, the moat lies around it
const int kWaterTop = 450;            // kWaterY in voxels
const vec2 kHillCenter(54.f, 62.f);
const vec2 kSpawn(16.f, 12.f);
const vec3 kEntrance(54.f, 13.2f, 43.f);

// Path from spawn to cave mouth (xz, meters).
const vec2 kPath[] = { {16, 12}, {22, 18}, {30, 22}, {38, 27}, {46, 31}, {52, 35}, {54, 39}, {54, 44} };
// Road from the fork to the castle bridge.
const vec2 kPath2[] = { {46, 31}, {58, 29.5f}, {70, 31}, {82, 35}, {92, 38}, {98.4f, 38} };
// The river runs into the moat in the north-east and leaves it in the south-west.
const vec2 kRiverIn[] = { {141, -3}, {138, 7}, {133.5f, 15}, {130, 21.5f} };
const vec2 kRiverOut[] = { {111, 54.5f}, {107.5f, 62}, {101, 69.5f}, {96.5f, 80} };
// South of the old land the river wanders on into the lake and out of it again to the edge of the world.
const vec2 kRiverSouth[] = { {96.5f, 80}, {99, 91}, {104, 101}, {107, 110} };
const vec2 kRiverExit[] = { {103, 134}, {97, 142}, {93, 150}, {91, 160} };
const vec2 kLake(108.f, 122.f);
const vec2 kAbbey(40.f, 114.f);       // the ruined abbey; the dungeon lies under it
const float kAbbeyY = 12.6f;
const vec2 kCircle(22.f, 97.f);       // standing stones
const vec2 kTorA(132.f, 108.f), kTorB(64.f, 141.f);
// Track from the first bend of the path, round the west of the cave hill, past the stone circle to the abbey door.
const vec2 kPath3[] = { {22, 18}, {17, 30}, {14, 44}, {15, 58}, {18, 72}, {23, 84}, {28, 94}, {28, 104}, {28.5f, 114} };
// Dungeon levels: floor heights in meters.
const float kDun1 = 8.0f, kDun2 = 4.6f, kDun3 = 1.2f;

template <size_t N> float distToLine(const vec2 (&pts)[N], vec2 p, vec2* dirOut = nullptr) {
    float best = 1e9f;
    for (size_t i = 0; i + 1 < N; ++i) {
        vec2 a = pts[i], b = pts[i + 1];
        vec2 ab = b - a;
        float t = clamp(dot(p - a, ab) / dot(ab, ab), 0.f, 1.f);
        float d = length(p - (a + ab * t));
        if (d < best) { best = d; if (dirOut) *dirOut = normalize(ab); }
    }
    return best;
}
float distToPath(vec2 p) { return std::min(std::min(distToLine(kPath, p), distToLine(kPath2, p)), distToLine(kPath3, p)); }

inline float sdBox2(vec2 q, float half) {
    vec2 d = abs(q) - vec2(half);
    return length(max(d, vec2(0.f))) + std::min(std::max(d.x, d.y), 0.f);
}
inline float castleBox(float x, float z) { return sdBox2(vec2(x, z) - kCastle, kMoatBox); }

// Distance to the centre line of the nearest water channel (river or moat) and the direction it flows.
struct Channel { float d; vec2 flow; bool moat; float depth; };
// Signed distance to the lake shore (negative inside). The shore line is ragged.
float lakeDist(float x, float z) {
    vec2 q = (vec2(x, z) - kLake) / vec2(1.f, 1.15f);
    return length(q) - 12.5f - 3.2f * fbm2(x * 0.09f + 3.f, z * 0.09f, 3);
}
Channel channelAt(float x, float z) {
    vec2 p(x, z);
    Channel c{ 1e9f, vec2(1, 0), false, 0.8f };
    if (z > kOldZ - 16.f) {
        vec2 dir2;
        float d2 = distToLine(kRiverSouth, p, &dir2);
        if (d2 < c.d) { c.d = d2; c.flow = dir2; }
        d2 = distToLine(kRiverExit, p, &dir2);
        if (d2 < c.d) { c.d = d2; c.flow = dir2; }
        float dl = lakeDist(x, z);
        float dL = dl < 0 ? 0.f : dl + 1.5f;                       // shallow right up to the shore
        if (dL < c.d) {
            vec2 r = p - kLake;
            c.d = dL; c.flow = normalize(vec2(-r.y, r.x) + vec2(1e-3f)); c.moat = true;
            // a marsh rim, deeper water in the middle, and a few reedy islands
            float isl = fbm2(x * 0.16f + 20.f, z * 0.16f, 3);
            c.depth = 0.18f + 0.95f * smoothstep(0.f, 7.f, -dl) - (isl > 0.24f ? 1.6f * smoothstep(0.24f, 0.4f, isl) * smoothstep(1.f, 4.f, -dl) : 0.f);
        }
    }
    vec2 dir;
    float d = distToLine(kRiverIn, p, &dir);
    if (d < c.d) { c.d = d; c.flow = dir; }
    d = distToLine(kRiverOut, p, &dir);
    if (d < c.d) { c.d = d; c.flow = dir; }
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

float hillAmount(float x, float z) {
    float dx = x - kHillCenter.x, dz = z - kHillCenter.y;
    float r = std::sqrt(dx * dx + dz * dz) + 4.5f * fbm2(x * 0.06f, z * 0.06f, 3);
    float south = clamp(-dz / std::max(r, 1e-3f), 0.f, 1.f);
    float inner = mix(10.f, 15.5f, south);
    float outer = mix(26.f, 19.0f, south);
    return 1.f - smoothstep(inner, outer, r);
}

// Terrain surface height in meters.
float terrainHeight(float x, float z, float* hillOut = nullptr) {
    float base = 12.f + 1.5f * fbm2(x * 0.03f, z * 0.03f, 4) + 0.45f * fbm2(x * 0.12f, z * 0.12f, 3)
               + 0.06f * perlin2(x * 0.9f, z * 0.9f);
    float hill = hillAmount(x, z);
    float hh = hill * (12.0f + 3.0f * noise::ridged2(x * 0.06f, z * 0.06f, 4) + 2.2f * fbm2(x * 0.16f, z * 0.16f, 4));
    if (hill > 0.02f) {
        // rock ledges: partially quantize the hill into terraces, then roughen
        float step = 2.1f, q = hh / step + 1.0f * perlin2(x * 0.07f, z * 0.07f) + 0.3f * perlin2(x * 0.31f, z * 0.31f);
        float fl = std::floor(q), fr = q - fl;
        float terr = (fl + smoothstep(0.72f, 0.98f, fr)) * step;
        hh = mix(hh, terr, 0.85f * smoothstep(0.05f, 0.3f, hill));
        hh += hill * (0.18f * perlin2(x * 1.9f, z * 1.9f) + 0.08f * perlin2(x * 5.3f, z * 5.3f));
    }
    float h = base + std::max(hh, 0.f);
    float dp = distToPath(vec2(x, z));
    h -= 0.07f * (1.f - smoothstep(0.8f, 1.6f, dp)) * (1.f - hill);
    if (hillOut) *hillOut = hill;
    if (z > kOldZ - 6.f) {
        float south = smoothstep(kOldZ - 6.f, kOldZ + 10.f, z);
        // two rocky tors stand over the moor
        for (int k = 0; k < 2; ++k) {
            vec2 tc = k ? kTorB : kTorA;
            float r = length(vec2(x, z) - tc) + 2.6f * fbm2(x * 0.11f + 40.f * k, z * 0.11f, 3);
            float t = 1.f - smoothstep(3.5f, k ? 9.5f : 12.f, r);
            if (t > 0.f) {
                float th = t * ((k ? 4.5f : 6.5f) + 2.5f * noise::ridged2(x * 0.09f, z * 0.09f, 3));
                float q = th / 1.6f + 0.6f * perlin2(x * 0.12f, z * 0.12f), fl = std::floor(q), fr = q - fl;
                th = mix(th, (fl + smoothstep(0.7f, 0.98f, fr)) * 1.6f, 0.8f * smoothstep(0.05f, 0.3f, t));
                h += south * std::max(th, 0.f);
            }
        }
        // the stone circle crowns a low mound
        h += 0.9f * south * (1.f - smoothstep(3.f, 10.f, length(vec2(x, z) - kCircle)));
        // the ground over the first dungeon level is kept high enough to cover it, and the abbey stands on a level terrace
        float lift = 1.f - smoothstep(0.8f, 1.2f, length((vec2(x, z) - (kAbbey + vec2(-4.f, 6.f))) / vec2(27.f, 19.f)));
        h = mix(h, std::max(h, 12.25f), lift);
        float da = length((vec2(x, z) - kAbbey) / vec2(1.25f, 1.f));
        h = mix(h, kAbbeyY, 1.f - smoothstep(8.5f, 13.f, da));
    }
    if (x > 82.f || z > kOldZ - 14.f) {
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
    }
    return std::min(h, 30.5f);
}

// ---------------------------------------------------------------------------
// Caves: capsules (tunnels) and ellipsoids (chambers), voxel units.
// ---------------------------------------------------------------------------
struct CaveElem {
    int type;       // 0 tunnel, 1 chamber, 2 shaft (no floor)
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

void buildCaves() {
    gCave.clear();
    float e0 = terrainHeight(54.f, 42.f) + 0.62f * 2.5f - 0.25f;   // tunnel floor meets the path
    float e1 = std::min(e0 - 0.3f, 12.9f);
    addTunnel({54, e0, 43.4f}, {54, e1, 48}, 2.5f, 2.2f);
    addTunnel({54, e1, 48}, {52, 11.2f, 53}, 2.2f, 2.0f);
    addTunnel({52, 11.2f, 53}, {47, 8.6f, 58}, 2.0f, 2.1f);
    addChamber({42, 8.5f, 63}, {7.f, 3.9f, 6.f});                 // A: hall with light shaft
    addTunnel({43, 10.f, 64}, {44.5f, 31.f, 65.5f}, 1.1f, 1.7f, 2);  // shaft to the surface
    addTunnel({46, 8.0f, 64}, {55, 7.6f, 67}, 2.0f, 2.1f);
    addChamber({61, 7.8f, 66}, {6.5f, 4.2f, 6.5f});               // B: crystal grotto
    addTunnel({64, 7.6f, 70}, {67, 8.6f, 73}, 1.7f, 1.2f);          // dead end
    addTunnel({37, 7.8f, 60}, {31, 6.8f, 54}, 2.0f, 1.9f);
    addTunnel({31, 6.8f, 54}, {27, 5.8f, 47}, 1.9f, 2.1f);
    addChamber({24, 5.6f, 42}, {7.5f, 3.8f, 7.f});                // C: troll lair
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
    floor = (e.a.y - 0.55f * e.b.y) - p.y;
}

// Cave SDF in voxels (negative = air). elems = indices into gCave.
float caveSdf(vec3 p, const std::vector<int>& elems) {
    float raw = 1e9f;
    float tubes[16], floors[16];
    int n = 0;
    for (int i : elems) {
        if (n >= 16) break;
        const CaveElem& e = gCave[i];
        if (e.type == 1) sdChamber(e, p, tubes[n], floors[n]); else sdTunnel(e, p, tubes[n], floors[n]);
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
                P_WALL, P_TOWER, P_AIR, P_ROOF, P_BOXM, P_CYLM, P_BEAM, P_STAIRS, P_BRIDGE, P_GRAVE, P_FENCE, P_CAMPFIRE, P_LAMP, P_DISC, P_STALK, P_WEB };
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
        case P_AIR: case P_BOXM: case P_STAIRS: p.bmin = p.a - vec3(1); p.bmax = p.b + vec3(1); break;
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
                          BS_DUNGEON, BS_DFLOOR, BS_COFFIN, BS_RUIN };
enum CylStyle : uint8_t { CS_PLAIN, CS_BARREL, CS_WELL, CS_HAYSTACK, CS_STUMP, CS_MASON, CS_DPILLAR };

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
        }
        return kAir;
    }
    case P_ROOF: {
        float t = (p.y - pr.a.y) / pr.rb;
        if (t < 0.f || t >= 1.f) return 0;
        float dx = p.x - pr.a.x, dz = p.z - pr.a.z;
        float d = pr.mat2 == 1 ? std::max(std::fabs(dx), std::fabs(dz)) : std::sqrt(dx * dx + dz * dz);
        float R = pr.ra * (1.f - t) + 0.8f;
        if (d > R) return 0;
        if (t > 0.93f) return Mat::Brass;                        // finial
        int row = iy - (int)pr.a.y;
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
        case BS_RUIN: {                                           // a broken wall: masonry with a ragged, stepped top (ra = how much may be gone)
            int along = longX ? ix : iz;
            float n = 0.5f + 0.6f * perlin2(idiv(along, 22) * 0.37f + (float)(pr.seed & 63), (float)(pr.seed >> 8 & 31)) + 0.25f * perlin2(along * 0.05f, 2.f);
            int top = b.y - (int)(clamp(n, 0.f, 1.f) * pr.ra / 8.f) * 8 - (int)(noise::hash3i(idiv(along, 11), 0, 0, pr.seed) % 3u) * 4;
            if (iy >= top) return 0;
            if (iy >= top - 2 && (noise::hash3i(ix, iy, iz, 12) & 3) != 0) return Mat::Moss;
            if (perlin3(ix * 0.03f, iy * 0.03f, iz * 0.03f) > 0.3f && (noise::hash3i(ix, iy, iz, 13) & 3) == 0) return Mat::Ivy;
            return masonry(ix, iy, iz, ix + iz);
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
            return (idiv(u, 10) & 1) ? Mat::White : Mat::ClothRed;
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
            return Mat::WindowGlow;
        }
        default: return pr.mat;
        }
    }
    case P_CYLM: {
        float dx = p.x - pr.a.x, dz = p.z - pr.a.z, r = std::sqrt(dx * dx + dz * dz), R = pr.ra, H = pr.rb;
        float t = (p.y - pr.a.y) / H;
        if (t < 0.f || t >= 1.f || r > R + 2.f) return 0;
        int hy = iy - (int)pr.a.y;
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
    case P_STAIRS: {
        ivec3 a(pr.a), b(pr.b);
        if (ix < a.x || ix >= b.x || iy < a.y || iy >= b.y || iz < a.z || iz >= b.z) return 0;
        int len = (pr.mat2 < 2) ? b.x - a.x : b.z - a.z;
        int along = pr.mat2 == 0 ? ix - a.x : (pr.mat2 == 1 ? b.x - 1 - ix : (pr.mat2 == 2 ? iz - a.z : b.z - 1 - iz));
        int steps = std::max(1, (b.y - a.y) / 8);
        int run = std::max(1, len / steps);
        int topY = a.y + std::min(steps, along / run + 1) * 8;
        if (iy >= topY) return 0;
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

uint8_t evalPrim(const Prim& pr, vec3 p, int ix, int iy, int iz) {
    if (pr.type >= P_WALL) return evalStructure(pr, p, ix, iy, iz);
    switch (pr.type) {
    case P_LEAVES: case P_BUSH: {
        vec3 d = p - pr.a;
        float dist = length(d) / pr.ra;
        float sp = (float)(pr.seed & 1023);
        float edge = 0.72f + 0.30f * perlin3(p.x * 0.03f + sp, p.y * 0.03f, p.z * 0.03f);
        if (dist > edge || dist < edge * 0.42f) return 0;
        float n = perlin3(p.x * 0.16f + sp, p.y * 0.16f, p.z * 0.16f) + 0.5f * perlin3(p.x * 0.4f, p.y * 0.4f + sp, p.z * 0.4f);
        float thr = mix(-0.35f, 0.25f, dist / edge);
        if (n < thr) return 0;
        uint32_t h = noise::hash3i(ix, iy, iz, pr.seed);
        if ((h & 7) == 0) return 0;
        // darker inside, lighter on top
        float shade = (d.y / pr.ra) * 0.5f + 0.5f + 0.25f * noise::hashToFloat(h >> 8) + 0.22f * perlin3(p.x * 0.07f, p.y * 0.07f + sp, p.z * 0.07f);
        if (pr.mat2 && ((h >> 4) & 15) < 3) return pr.mat2;
        // some trees carry fruit on the underside of the canopy, some have a few yellowing sprays
        if (pr.type == P_LEAVES && (pr.seed % 3) == 0 && d.y < 0 && dist > edge * 0.8f && ((h >> 12) % 43) == 0) return Mat::Fruit;
        if (pr.type == P_LEAVES && (pr.seed % 5) == 1 && perlin3(p.x * 0.05f + sp, p.y * 0.05f, p.z * 0.05f) > 0.42f && ((h >> 9) & 3) == 0) return Mat::LeafAutumn;
        return shade < 0.45f ? Mat::Leaf0 : (shade < 0.8f ? Mat::Leaf1 : Mat::Leaf2);
    }
    case P_CONE: {
        float hgt = pr.a.y - pr.b.y;
        float t = (pr.a.y - p.y) / hgt;      // 0 at apex, 1 at base
        if (t < 0.f || t > 1.08f) return 0;
        float rr = pr.ra * std::min(t, 1.f);
        float dx = p.x - pr.b.x, dz = p.z - pr.b.z;
        float d = std::sqrt(dx * dx + dz * dz);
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
enum Surf : uint8_t { S_GRASS, S_PATH, S_ROCK, S_LITTER, S_MOSSROCK, S_BED, S_SHORE, S_COBBLE, S_MASON, S_LAWN, S_PEAT, S_FLAGS };
struct Column {
    float h;          // voxels
    uint8_t surf;
    uint8_t blade;    // grass blade height in voxels (0 = none)
    uint8_t flower;   // flower material on blade tip (0 = none)
    uint8_t dry;
    uint8_t water;    // 0 = none, else 1 + flow direction (45 degree steps)
    uint8_t kind;     // 0 grass, 1 reeds, 2 still water that may carry lily pads, 3 heather, 4 marsh grass
};

struct Gen {
    VoxelWorld* world;
    ivec3 dim;
    std::vector<Column> cols;
    std::vector<float> bMin, bMax, bMin3; // per brick column: min surface, max top incl. blades, 3x3 min (voxels)
    std::vector<std::vector<int>> cellPrims, cellCave;  // per coarse cell
    int bcx, bcz;

    const Column& col(int x, int z) const { return cols[(size_t)z * dim.x + x]; }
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
    float entranceDist = length(vec2(pm.x - kEntrance.x, pm.z - kEntrance.z));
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
        if (nl < 64) local[nl++] = pi;
    }
    // Buried brick whose neighbours are all solid too: never visible, store as uniform.
    if (nl == 0 && caveFar && (float)(bo.y + 16) <= g.bMin3[(size_t)(bo.z >> 3) * g.bcx + (bo.x >> 3)]) {
        memset(out, strata(bo.x, bo.y, bo.z), 512);
        if (base) memcpy(base, out, 512);
        return;
    }

    for (int z = 0; z < 8; ++z) for (int x = 0; x < 8; ++x) {
        int wx = bo.x + x, wz = bo.z + z;
        const Column& c = g.col(wx, wz);
        int yTop = (int)std::ceil(c.h);
        for (int y = 0; y < 8; ++y) {
            int wy = bo.y + y;
            uint8_t m = 0;
            if ((float)wy < c.h) m = terrainMat(g, wx, wy, wz, c);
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
                if (wy < kWaterTop) m = (uint8_t)(Mat::Water0 + c.water - 1);
                else if (wy == kWaterTop && c.kind == 2) m = lilyAt(wx, wz);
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
            if (base) base[x + y * 8 + z * 64] = m;
            if (nl) {
                vec3 p(wx + 0.5f, wy + 0.5f, wz + 0.5f);
                for (int i = 0; i < nl; ++i) {
                    uint8_t pm = evalPrim(gPrims[local[i]], p, wx, wy, wz);
                    if (pm) m = pm == kAir ? (uint8_t)0 : pm;
                }
            }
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

// Areas that stay free of trees and clutter: castle and moat, water, roads, paddock, graveyard.
bool keepClear(float x, float z, float m) {
    if (z > kOldZ - 4.f) {
        if (length((vec2(x, z) - kAbbey) / vec2(1.25f, 1.f)) < 9.5f + m) return true;
        if (length(vec2(x, z) - kCircle) < 6.5f + m) return true;
        if (lakeDist(x, z) < 1.5f + m) return true;
    }
    if (x > 82.f - m || z > kOldZ - 14.f) {
        if (castleBox(x, z) < 8.5f + m) return true;
        if (channelAt(x, z).d < 3.8f + m) return true;
        if (x > 83.f - m && x < 97.f + m && z > 49.f - m && z < 64.f + m) return true;
        if (x > 136.f - m && x < 150.f + m && z > 41.f - m && z < 57.f + m) return true;
    }
    return distToPath(vec2(x, z)) < 1.6f + m;
}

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

// Second pass over the old forest and first pass over the new land: more kinds of things to find.
void placeDetails(WorldInfo& info, uint32_t seed) {
    noise::Rng rng(seed ^ 0xD37A11u);
    auto gh = [](float x, float z) { return terrainHeight(x, z) * VPM; };
    auto ground = [&](float x, float z) { return vec3(x * VPM, gh(x, z), z * VPM); };
    // ---- trees of the east half: sparser, with birches by the water and a few blossom trees ----
    int n = 0;
    float cell = 7.6f;
    for (float gz = 2.f; gz < 74.f; gz += cell) for (float gx = 78.f; gx < 150.f; gx += cell) {
        float x = gx + rng.range(0.5f, cell - 0.5f), z = gz + rng.range(0.5f, cell - 0.5f);
        uint32_t pick = rng.next();
        if (x > kWorldX - 2.f || z > kWorldZ - 2.f || keepClear(x, z, 2.2f) || castleBox(x, z) < 13.5f || hillAmount(x, z) > 0.15f) continue;
        if ((pick & 15) < 4) continue;
        float h = terrainHeight(x, z);
        float wet = channelAt(x, z).d;
        if (wet < 11.f || ((pick >> 4) & 7) == 0) makeBirch(rng, x, z, h);
        else makeTree(rng, x, z, h, ((pick >> 8) & 7) < 3, ((pick >> 12) & 7) == 0 ? (uint8_t)Mat::Blossom : (uint8_t)0);
        if (((pick >> 16) & 3) == 0) {
            int nm = rng.irange(2, 5);
            for (int i = 0; i < nm; ++i) {
                float a = rng.f() * 6.28f, d = rng.range(0.6f, 1.4f);
                vec3 mp = ground(x + std::cos(a) * d, z + std::sin(a) * d);
                addPrim(P_MUSHROOM, mp, vec3(0), rng.range(2.5f, 6.f), rng.range(3.f, 7.f), Mat::MushCap, 0, rng.next());
            }
        }
        ++n;
    }
    // birch clumps and saplings in the old forest's clearings, without touching its big trees
    for (int i = 0; i < 46; ++i) {
        float x = rng.range(3, 150), z = rng.range(3, 74);
        if (keepClear(x, z, 1.5f) || hillAmount(x, z) > 0.2f || castleBox(x, z) < 12.f) continue;
        float h = terrainHeight(x, z);
        uint32_t s = rng.next();
        vec3 base = vec3(x, h - 0.1f, z) * VPM, top = base + vec3(rng.range(-6, 6), rng.range(0.9f, 1.7f) * VPM, rng.range(-6, 6));
        addPrim(P_TRUNK, base, top, 2.2f, 1.2f, Mat::Bark, 0, s);
        addPrim(P_LEAVES, top + vec3(0, 6, 0), vec3(0), rng.range(0.32f, 0.55f) * VPM, 0, Mat::Leaf2, 0, s + 1);
    }
    for (int i = 0; i < 44; ++i) {      // boulders
        float x = rng.range(78, 151), z = rng.range(3, 74);
        if (keepClear(x, z, 1.0f)) continue;
        float h = terrainHeight(x, z), r = rng.range(0.3f, 1.0f);
        addPrim(P_ROCK, vec3(x, h - r * 0.2f, z) * VPM, vec3(r * rng.range(0.9f, 1.4f), r * rng.range(0.55f, 0.9f), r * rng.range(0.9f, 1.4f)) * VPM, 0, 0, Mat::Stone, 0, rng.next());
    }
    for (int i = 0; i < 60; ++i) {      // bushes, some in flower, some with berries
        float x = rng.range(78, 151), z = rng.range(3, 74);
        if (keepClear(x, z, 0.8f)) continue;
        float h = terrainHeight(x, z), r = rng.range(0.45f, 0.9f);
        uint32_t k = rng.next() % 5u;
        addPrim(P_BUSH, vec3(x, h + r * 0.35f, z) * VPM, vec3(0), r * VPM, 0, Mat::Leaf0, k == 0 ? Mat::FlowerWhite : (k == 1 ? Mat::Fruit : (k == 2 ? Mat::Blossom : 0)), rng.next());
    }
    for (int i = 0; i < 380; ++i) {     // ferns
        float x = rng.range(78, 151), z = rng.range(3, 74);
        if (keepClear(x, z, 0.4f) || castleBox(x, z) < 10.f) continue;
        if (fbm2(x * 0.08f, z * 0.08f, 2) < 0.02f && rng.f() < 0.75f) continue;
        addPrim(P_FERN, ground(x, z), vec3(0), rng.range(7.f, 15.f), rng.range(5.f, 11.f), Mat::Fern, 0, rng.next());
    }
    for (int i = 0; i < 900; ++i) {     // pebbles: along the road, the river banks and the moat
        float x = rng.range(78, 151), z = rng.range(3, 74);
        float dp = std::min(distToPath(vec2(x, z)), std::fabs(channelAt(x, z).d - 3.6f));
        if (dp > 3.f && rng.f() < 0.8f) continue;
        if (castleBox(x, z) < 0.5f) continue;
        float r = rng.range(1.6f, 5.0f);
        addPrim(P_ROCK, ground(x, z) + vec3(0, r * 0.2f, 0), vec3(r, r * rng.range(0.5f, 0.8f), r * rng.range(0.7f, 1.2f)), 0, 0, Mat::Pebble, 0, rng.next());
    }
    for (int i = 0; i < 170; ++i) {     // twigs and a few fallen logs
        float x = rng.range(79, 150), z = rng.range(4, 73);
        if (keepClear(x, z, 0.6f)) continue;
        bool big = i < 8;
        float a = rng.f() * 3.14f, L = big ? rng.range(2.2f, 4.f) : rng.range(0.35f, 1.0f), r = big ? rng.range(0.2f, 0.32f) * VPM : rng.range(0.9f, 1.7f);
        if (big && keepClear(x, z, 3.f)) continue;
        vec2 d(std::cos(a) * L * 0.5f, std::sin(a) * L * 0.5f);
        addPrim(P_LOG, ground(x - d.x, z - d.y) + vec3(0, r * 0.55f, 0), ground(x + d.x, z + d.y) + vec3(0, r * 0.55f, 0), r, r * (big ? 0.9f : 0.6f), Mat::Bark, 0, rng.next());
    }
    // ---- everywhere: tall flower spikes, stumps ----
    static const uint8_t spikes[5] = { Mat::Blossom, Mat::FlowerBlue, Mat::FlowerWhite, Mat::FlowerYellow, Mat::FlowerRed };
    for (int i = 0; i < 150; ++i) {
        float x = rng.range(3, 151), z = rng.range(3, 74);
        if (keepClear(x, z, 0.3f) || hillAmount(x, z) > 0.25f) continue;
        uint8_t col = spikes[rng.next() % 5u];
        int cnt = rng.irange(3, 8);
        for (int k = 0; k < cnt; ++k) {
            float sx = x + rng.range(-0.5f, 0.5f), sz = z + rng.range(-0.5f, 0.5f);
            addPrim(P_STALK, ground(sx, sz), vec3(0), 0, rng.range(16.f, 34.f), col, 0, rng.next());
        }
    }
    for (int i = 0; i < 26; ++i) {
        float x = rng.range(4, 150), z = rng.range(4, 73);
        if (keepClear(x, z, 1.2f) || hillAmount(x, z) > 0.2f) continue;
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
    // ---- camp at the start: fire, log seats, bedroll and pack ----
    {
        float fx = 18.8f, fz = 9.6f;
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
        vec3 s0 = ground(47.6f, 29.0f);
        addPrim(P_BEAM, s0 - vec3(0, 4, 0), s0 + vec3(0, 74, 0), 2.3f, 2.3f, Mat::Bark, 0, rng.next());
        addPrim(P_BOXM, s0 + vec3(3, 56, -1), s0 + vec3(44, 67, 1), 0, 0, Mat::Plank, BS_PLANKS_Y, rng.next());
        addPrim(P_BOXM, s0 + vec3(44, 59, -1), s0 + vec3(48, 64, 1), 0, 0, Mat::Plank, BS_PLAIN, rng.next());
        addPrim(P_BOXM, s0 + vec3(-1, 40, 3), s0 + vec3(1, 51, 40), 0, 0, Mat::Plank, BS_PLANKS_Y, rng.next());
        addPrim(P_BOXM, s0 + vec3(10, 60, 1), s0 + vec3(36, 63, 2), 0, 0, Mat::Black, BS_PLAIN, rng.next());
    }
    // ---- lamp posts along the castle road ----
    {
        float carry = 5.f; int side = 1;
        for (size_t i = 0; i + 1 < sizeof(kPath2) / sizeof(kPath2[0]); ++i) {
            vec2 a = kPath2[i], b = kPath2[i + 1], d = normalize(b - a), nrm(-d.y, d.x);
            float L = length(b - a);
            for (float t = carry; t < L; t += 9.5f) {
                vec2 p = a + d * t + nrm * (1.9f * side);
                if (p.x > kCastle.x - 24.5f) break;
                float h = terrainHeight(p.x, p.y);
                uint32_t dir = std::fabs(nrm.x) > std::fabs(nrm.y) ? (nrm.x * side > 0 ? 1u : 0u) : (nrm.y * side > 0 ? 3u : 2u);   // arm reaches over the road
                addPrim(P_LAMP, vec3(p.x, h, p.y) * VPM, vec3(0), 0, 88, 0, 0, (rng.next() & ~3u) | dir);
                static const vec2 dv[4] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };
                info.lights.push_back({ vec3(p.x + dv[dir].x * 0.28f, h + 1.9f, p.y + dv[dir].y * 0.28f), kLampLight });
                side = -side;
                carry = t + 9.5f - L;
            }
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
        fence({83, 49}, {88.5f, 49}); fence({91.5f, 49}, {97, 49}); fence({97, 49}, {97, 64}); fence({97, 64}, {83, 64}); fence({83, 64}, {83, 49});
        for (int i = 0; i < 5; ++i) {
            float x = rng.range(85.5f, 94.5f), z = rng.range(52.f, 62.f);
            addPrim(P_CYLM, ground(x, z) - vec3(0, 3, 0), vec3(0), rng.range(30.f, 42.f), rng.range(42.f, 58.f), 0, CS_HAYSTACK, rng.next());
        }
        vec3 sc = ground(90.f, 57.f);
        addPrim(P_BEAM, sc, sc + vec3(0, 70, 0), 2.2f, 2.2f, Mat::Plank, 0, rng.next());
        addPrim(P_BEAM, sc + vec3(-24, 52, 0), sc + vec3(24, 52, 0), 1.8f, 1.8f, Mat::Plank, 0, rng.next());
        addPrim(P_BOXM, sc + vec3(-10, 26, -4), sc + vec3(10, 56, 4), 0, 0, Mat::ClothRedDark, BS_PLAIN, rng.next());
        addPrim(P_BOXM, sc + vec3(-22, 49, -3), sc + vec3(22, 55, 3), 0, 0, Mat::ClothRedDark, BS_PLAIN, rng.next());
        addPrim(P_CYLM, sc + vec3(0, 58, 0), vec3(0), 8, 13, 0, CS_HAYSTACK, rng.next());
        addPrim(P_ROOF, sc + vec3(0, 68, 0), vec3(0), 13, 10, Mat::Thatch, 0, rng.next());
        for (int i = 0; i < 6; ++i) {       // bales waiting by the gate
            vec3 b0 = ground(86.f + (i % 3) * 1.1f, 50.6f + (i / 3) * 0.7f);
            addPrim(P_BOXM, b0, b0 + vec3(38, 18, 24), 0, 0, 0, BS_HAY, rng.next());
        }
    }
    // ---- graveyard beyond the castle ----
    {
        for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) {
            if (rng.f() < 0.18f) continue;
            float x = 138.8f + i * 2.7f + rng.range(-0.3f, 0.3f), z = 44.f + j * 3.3f + rng.range(-0.3f, 0.3f);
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
        fence({137, 42}, {149, 42}); fence({149, 42}, {149, 56}); fence({149, 56}, {137, 56}); fence({137, 56}, {137, 51}); fence({137, 47}, {137, 42});
        makeDeadTree(rng, 147.3f, 43.8f, terrainHeight(147.3f, 43.8f));
        makeDeadTree(rng, 139.f, 54.6f, terrainHeight(139.f, 54.6f));
        float lh = terrainHeight(136.4f, 46.6f);
        addPrim(P_LAMP, vec3(136.4f, lh, 46.6f) * VPM, vec3(0), 0, 80, 0, 0, (rng.next() & ~3u) | 2u);
        info.lights.push_back({ vec3(136.4f, lh + 1.7f, 46.9f), vec3(1.2f, 1.6f, 1.4f) });
    }
    printf("  second pass: %d more trees, %zu primitives in all\n", n, gPrims.size());
}

// ---------------------------------------------------------------------------
// The castle: curtain wall with corner towers, gatehouse, keep, courtyard, and the bridge over the moat.
// ---------------------------------------------------------------------------

void buildCastle(WorldInfo& info, uint32_t seed) {
    noise::Rng rng(seed ^ 0xCA571Eu);
    const float cx = kCastle.x * VPM, cz = kCastle.y * VPM, y0 = kYardY * VPM;
    auto P = [&](float x, float y, float z) { return vec3(cx + x, y0 + y, cz + z); };
    auto wall = [&](float x0, float z0, float x1, float z1, float h, int sides) { addPrim(P_WALL, P(x0, -24, z0), P(x1, h, z1), 36, 12, 1, (uint8_t)sides, rng.next()); };
    auto air = [&](float x0, float ya, float z0, float x1, float yb, float z1, int arch = 0) { addPrim(P_AIR, P(x0, ya, z0), P(x1, yb, z1), 0, 0, 0, (uint8_t)arch, rng.next()); };
    auto box = [&](int style, uint8_t mat, float x0, float ya, float z0, float x1, float yb, float z1) { addPrim(P_BOXM, P(x0, ya, z0), P(x1, yb, z1), 0, 0, mat, (uint8_t)style, rng.next()); };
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
        bool roofed = i == 1 || i == 2;
        tower(tx, tz, 120, -104, 360, roofed ? 0 : 36, 6);
        if (roofed) { roof(tx, 360, tz, 134, 210); flag(tx, 562, tz, i == 1 ? Mat::ClothRed : Mat::ClothBlue); }
    }
    // ---- gatehouse on the west side ----
    wall(-530, -150, -380, 150, 340, 15);
    for (int s = -1; s <= 1; s += 2) {
        tower(-530, s * 150.f, 66, -104, 420, 0, 4);
        roof(-530, 420, s * 150.f, 78, 140);
        flag(-530, 552, s * 150.f, Mat::ClothRed);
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
    wall(60, -170, 400, 170, 520, 15);
    air(100, 0, -130, 360, 150, 130);
    air(40, 0, -30, 104, 104, 30, 1);                                        // doorway
    for (int s = -1; s <= 1; s += 2) {
        air(190, 64, s > 0 ? 126.f : -176.f, 206, 120, s > 0 ? 176.f : -126.f, 2);   // hall windows
        air(270, 64, s > 0 ? 126.f : -176.f, 286, 120, s > 0 ? 176.f : -126.f, 2);
    }
    for (int row = 0; row < 2; ++row) {
        float wy = row ? 390.f : 236.f;
        for (int k = -1; k <= 1; ++k) {
            box(BS_WINDOW, 0, 60, wy, k * 100.f - 11, 63, wy + 56, k * 100.f + 11);
            box(BS_WINDOW, 0, 397, wy, k * 100.f - 11, 400, wy + 56, k * 100.f + 11);
            box(BS_WINDOW, 0, 230 + k * 100.f - 11, wy, -170, 230 + k * 100.f + 11, wy + 56, -167);
            box(BS_WINDOW, 0, 230 + k * 100.f - 11, wy, 167, 230 + k * 100.f + 11, wy + 56, 170);
        }
    }
    for (int i = 0; i < 4; ++i) {                                            // corner turrets
        float tx = (i & 1) ? 400.f : 60.f, tz = (i & 2) ? 170.f : -170.f;
        tower(tx, tz, 46, 400, 610, 0, 4);
        roof(tx, 610, tz, 54, 110);
    }
    roof(230, 520, 0, 122, 120, 1);
    flag(230, 632, 0, Mat::ClothBlue);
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
    // ---- stair up to the wall walk along the north wall ----
    addPrim(P_STAIRS, P(-330, 0, -416), P(30, 240, -372), 0, 0, 0, 0, rng.next());
    // ---- courtyard ----
    cyl(CS_WELL, 0, -190, 0, 240, 34, 34);
    beam(Mat::Plank, P(-222, 0, 240), P(-222, 92, 240), 2.6f); beam(Mat::Plank, P(-158, 0, 240), P(-158, 92, 240), 2.6f);
    beam(Mat::PlankDark, P(-224, 84, 240), P(-156, 84, 240), 2.2f);
    roof(-190, 90, 240, 50, 36, 1, Mat::Thatch);
    beam(Mat::Rope, P(-190, 84, 240), P(-190, 44, 240), 0.8f); cyl(CS_BARREL, 0, -190, 34, 240, 6, 10);
    // market stall
    for (int i = 0; i < 4; ++i) beam(Mat::Plank, P((i & 1) ? -150.f : -250.f, 0, (i & 2) ? -212.f : -290.f), P((i & 1) ? -150.f : -250.f, 84, (i & 2) ? -212.f : -290.f), 2.2f);
    box(BS_AWNING, 0, -258, 80, -298, -142, 84, -204);
    box(BS_AWNING, 0, -258, 74, -207, -142, 80, -204);
    box(BS_PLANKS_X, Mat::Plank, -246, 0, -286, -154, 34, -262);
    box(BS_PLAIN, Mat::Fruit, -240, 34, -282, -222, 38, -266); box(BS_PLAIN, Mat::FlowerYellow, -216, 34, -282, -198, 37, -266);
    box(BS_PLAIN, Mat::Leaf2, -192, 34, -282, -176, 39, -266); box(BS_PLAIN, Mat::Bone, -170, 34, -280, -158, 37, -268);
    box(BS_CRATE, 0, -140, 0, -280, -112, 26, -252); box(BS_CRATE, 0, -136, 26, -276, -116, 44, -256); box(BS_CRATE, 0, -108, 0, -272, -84, 22, -248);
    cyl(CS_BARREL, 0, -268, 0, -236, 13, 36);
    // barrels and sacks by the keep
    cyl(CS_BARREL, 0, 30, 0, -230, 14, 38); cyl(CS_BARREL, 0, 2, 0, -222, 14, 38); cyl(CS_BARREL, 0, 18, 0, -256, 14, 38); cyl(CS_BARREL, 0, 16, 38, -238, 12, 34);
    box(BS_HAY, 0, 40, 0, -290, 76, 16, -266); box(BS_HAY, 0, 44, 16, -288, 72, 30, -268);
    // training ground: straw dummies and hay bales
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
    // stable lean-to against the south wall
    for (int i = 0; i < 3; ++i) beam(Mat::Plank, P(150.f + i * 115.f, 0, 330), P(150.f + i * 115.f, 96, 330), 2.8f);
    box(BS_THATCH, 0, 138, 94, 318, 392, 101, 352); box(BS_THATCH, 0, 138, 101, 352, 392, 108, 386); box(BS_THATCH, 0, 138, 108, 386, 392, 115, 416);
    cyl(CS_HAYSTACK, 0, 340, 0, 384, 36, 46);
    box(BS_HAY, 0, 270, 0, 380, 300, 18, 410); box(BS_HAY, 0, 236, 0, 384, 266, 18, 412); box(BS_HAY, 0, 252, 18, 386, 284, 34, 410);
    box(BS_PLANKS_X, Mat::Plank, 160, 0, 392, 226, 14, 412); box(BS_PLAIN, Mat::Water0, 163, 5, 395, 223, 12, 409);   // water trough
    beam(Mat::PlankDark, P(150, 40, 330), P(380, 40, 330), 1.8f);            // hitching rail
    // cart inside the gate
    box(BS_PLANKS_X, Mat::Plank, -340, 22, 150, -250, 26, 196);
    box(BS_PLANKS_Y, Mat::Plank, -340, 26, 150, -250, 42, 153); box(BS_PLANKS_Y, Mat::Plank, -340, 26, 193, -250, 42, 196);
    box(BS_PLANKS_Y, Mat::Plank, -343, 26, 150, -340, 42, 196);
    addPrim(P_DISC, P(-312, 19, 146), vec3(0), 19, 2, 0, 1, rng.next()); addPrim(P_DISC, P(-312, 19, 200), vec3(0), 19, 2, 0, 1, rng.next());
    beam(Mat::PlankDark, P(-312, 19, 146), P(-312, 19, 200), 1.8f);
    beam(Mat::Plank, P(-250, 24, 156), P(-196, 6, 156), 1.8f); beam(Mat::Plank, P(-250, 24, 190), P(-196, 6, 190), 1.8f);
    box(BS_HAY, 0, -332, 26, 156, -296, 44, 190); cyl(CS_BARREL, 0, -272, 26, 173, 12, 30);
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
float torAmount(float x, float z) {
    float a = 1.f - smoothstep(3.5f, 12.f, length(vec2(x, z) - kTorA)), b = 1.f - smoothstep(3.5f, 9.5f, length(vec2(x, z) - kTorB));
    return std::max(a, b);
}

void buildSouth(WorldInfo& info, uint32_t seed) {
    noise::Rng rng(seed ^ 0x50C7Bu);
    auto gh = [](float x, float z) { return terrainHeight(x, z) * VPM; };
    auto ground = [&](float x, float z) { return vec3(x * VPM, gh(x, z), z * VPM); };

    // ---- trees: the forest runs on in the west and thins into moor; birches and dead trees by the water ----
    int trees = 0;
    float cell = 7.4f;
    for (float gz = kOldZ + 1.f; gz < kWorldZ - 3.f; gz += cell) for (float gx = 2.f; gx < kWorldX - 3.f; gx += cell) {
        float x = gx + rng.range(0.5f, cell - 0.5f), z = gz + rng.range(0.5f, cell - 0.5f);
        uint32_t pick = rng.next();
        if (x > kWorldX - 2.5f || z > kWorldZ - 2.5f || keepClear(x, z, 2.2f) || hillAmount(x, z) > 0.15f || torAmount(x, z) > 0.05f) continue;
        float h = terrainHeight(x, z), dl = lakeDist(x, z);
        float wood = fbm2(x * 0.035f + 31.f, z * 0.035f, 3) + (x < 70.f ? 0.22f : -0.12f) - 0.25f * smoothstep(110.f, 150.f, z);
        if (dl < 9.f) {
            if ((pick & 3) == 0) makeDeadTree(rng, x, z, h); else if ((pick & 3) == 1) makeBirch(rng, x, z, h); else continue;
        } else if (wood > 0.02f) {
            if ((pick & 15) < 2) continue;
            if (((pick >> 4) & 7) == 0) makeBirch(rng, x, z, h);
            else makeTree(rng, x, z, h, ((pick >> 8) & 7) < 4, ((pick >> 12) & 15) == 0 ? (uint8_t)Mat::Blossom : (uint8_t)0);
            if (((pick >> 16) & 3) == 0) {
                int nm = rng.irange(2, 5);
                for (int i = 0; i < nm; ++i) {
                    float a = rng.f() * 6.28f, d = rng.range(0.6f, 1.4f);
                    addPrim(P_MUSHROOM, ground(x + std::cos(a) * d, z + std::sin(a) * d), vec3(0), rng.range(2.5f, 6.f), rng.range(3.f, 7.f), Mat::MushCap, 0, rng.next());
                }
            }
        } else {
            if ((pick & 7) == 0) makeBirch(rng, x, z, h);                    // a lone tree on the moor
            else if ((pick & 7) == 1) makeDeadTree(rng, x, z, h);
            else continue;
        }
        ++trees;
    }
    // ---- boulders (many and large about the tors), gorse, ferns, pebbles, twigs ----
    for (int i = 0; i < 120; ++i) {
        bool nearTor = i < 50;
        vec2 c = (i & 1) ? kTorB : kTorA;
        float x = nearTor ? c.x + rng.range(-15.f, 15.f) : rng.range(3, 150), z = nearTor ? c.y + rng.range(-15.f, 15.f) : rng.range(kOldZ + 2.f, kWorldZ - 3.f);
        if (x < 3 || x > 150 || z < kOldZ || z > kWorldZ - 3.f || keepClear(x, z, 1.2f)) continue;
        float h = terrainHeight(x, z), r = rng.range(0.35f, nearTor ? 1.7f : 1.2f);
        vec3 radii = vec3(r * rng.range(0.9f, 1.4f), r * rng.range(0.55f, 0.95f), r * rng.range(0.9f, 1.4f)) * VPM;
        addPrim(P_ROCK, vec3(x, h - r * 0.2f, z) * VPM, radii, 0, 0, Mat::Stone, 0, rng.next());
    }
    for (int i = 0; i < 110; ++i) {
        float x = rng.range(3, 150), z = rng.range(kOldZ + 1.f, kWorldZ - 3.f);
        if (keepClear(x, z, 1.0f) || torAmount(x, z) > 0.2f || hillAmount(x, z) > 0.3f) continue;
        float h = terrainHeight(x, z), r = rng.range(0.45f, 0.9f);
        bool gorse = fbm2(x * 0.035f + 31.f, z * 0.035f, 3) + (x < 70.f ? 0.22f : -0.12f) < 0.02f;
        addPrim(P_BUSH, vec3(x, h + r * 0.35f, z) * VPM, vec3(0), r * VPM, 0, Mat::Leaf0, gorse ? Mat::FlowerYellow : (rng.f() < 0.3f ? Mat::FlowerWhite : 0), rng.next());
    }
    for (int i = 0; i < 520; ++i) {
        float x = rng.range(3, 150), z = rng.range(kOldZ, kWorldZ - 3.f);
        if (keepClear(x, z, 0.8f) || torAmount(x, z) > 0.1f || hillAmount(x, z) > 0.3f) continue;
        if (fbm2(x * 0.08f, z * 0.08f, 2) < 0.02f && rng.f() < 0.7f) continue;
        addPrim(P_FERN, ground(x, z), vec3(0), rng.range(7.f, 15.f), rng.range(5.f, 11.f), Mat::Fern, 0, rng.next());
    }
    for (int i = 0; i < 900; ++i) {
        float x = rng.range(3, 150), z = rng.range(kOldZ, kWorldZ - 3.f);
        float dp = distToPath(vec2(x, z));
        if (dp > 3.5f && torAmount(x, z) < 0.02f && rng.f() < 0.75f) continue;
        if (lakeDist(x, z) < 0.5f) continue;
        float h = terrainHeight(x, z), r = rng.range(1.6f, 5.0f);
        addPrim(P_ROCK, vec3(x * VPM, h * VPM + r * 0.2f, z * VPM), vec3(r, r * rng.range(0.5f, 0.8f), r * rng.range(0.7f, 1.2f)), 0, 0, Mat::Pebble, 0, rng.next());
    }
    for (int i = 0; i < 12; ++i) {                                         // fallen logs
        float x = rng.range(5, 148), z = rng.range(kOldZ + 3.f, kWorldZ - 6.f);
        if (keepClear(x, z, 3.f) || torAmount(x, z) > 0.05f || hillAmount(x, z) > 0.2f) continue;
        float a = rng.f() * 3.14f, L = rng.range(2.5f, 4.5f), r = rng.range(0.22f, 0.36f);
        vec2 d(std::cos(a) * L * 0.5f, std::sin(a) * L * 0.5f);
        float h1 = terrainHeight(x - d.x, z - d.y), h2 = terrainHeight(x + d.x, z + d.y);
        addPrim(P_LOG, vec3(x - d.x, h1 + r * 0.6f, z - d.y) * VPM, vec3(x + d.x, h2 + r * 0.6f, z + d.y) * VPM, r * VPM, r * 0.9f * VPM, Mat::Bark, 0, rng.next());
    }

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
        float jx = kLake.x - 17.5f, jz = kLake.y - 2.f;
        for (int k = 0; k < 40 && lakeDist(jx, jz) > 1.0f; ++k) jx += 0.25f;
        float deck = kWaterY + 0.32f;
        addPrim(P_BOXM, vec3(jx - 1.5f, deck - 0.08f, jz - 0.7f) * VPM, vec3(jx + 6.2f, deck, jz + 0.7f) * VPM, 0, 0, Mat::Plank, BS_PLANKS_Z, rng.next());
        for (int i = 0; i < 4; ++i) for (int sgn = -1; sgn <= 1; sgn += 2) {
            vec3 b = vec3(jx - 0.6f + i * 2.1f, kWaterY - 1.4f, jz + sgn * 0.62f) * VPM;
            addPrim(P_BEAM, b, b + vec3(0, (i == 3 ? 2.3f : 1.75f) * VPM, 0), 2.6f, 2.6f, Mat::PlankDark, 0, rng.next());
        }
        vec3 lp = vec3(jx + 5.7f, deck + 0.9f, jz + 0.62f);
        info.lights.push_back({ lp, kLampLight * 0.8f });
        addPrim(P_BOXM, (lp - vec3(0.08f, 0.2f, 0.08f)) * VPM, (lp + vec3(0.08f, 0.0f, 0.08f)) * VPM, 0, 0, Mat::WindowGlow, BS_PLAIN, rng.next());
        // the fisher's hut
        float hx = jx - 5.5f, hz = jz + 3.f, hy = terrainHeight(hx, hz);
        auto hb = [&](int style, uint8_t mat, float x0, float y0, float z0, float x1, float y1, float z1) { addPrim(P_BOXM, vec3(hx + x0, hy + y0, hz + z0) * VPM, vec3(hx + x1, hy + y1, hz + z1) * VPM, 0, 0, mat, (uint8_t)style, rng.next()); };
        hb(BS_PLANKS_Y, Mat::Plank, -1.7f, -0.4f, -1.4f, 1.7f, 2.1f, 1.4f);
        addPrim(P_AIR, vec3(hx - 1.55f, hy + 0.05f, hz - 1.25f) * VPM, vec3(hx + 1.55f, hy + 2.1f, hz + 1.25f) * VPM, 0, 0, 0, 0, rng.next());
        addPrim(P_AIR, vec3(hx + 1.5f, hy + 0.05f, hz - 0.45f) * VPM, vec3(hx + 1.75f, hy + 1.8f, hz + 0.45f) * VPM, 0, 0, 0, 0, rng.next());   // door toward the jetty
        hb(BS_PLANKS_X, Mat::Plank, -1.55f, 0.0f, -1.25f, 1.55f, 0.05f, 1.25f);
        hb(BS_WINDOW, 0, -0.35f, 0.9f, -1.42f, 0.35f, 1.6f, -1.36f);
        addPrim(P_ROOF, vec3(hx, hy + 2.1f, hz) * VPM, vec3(0), 2.5f * VPM, 1.5f * VPM, Mat::Thatch, 1, rng.next());
        hb(BS_CRATE, 0, 1.9f, 0.0f, 1.0f, 2.5f, 0.6f, 1.6f);
        addPrim(P_CYLM, vec3(hx + 2.2f, hy, hz - 1.3f) * VPM, vec3(0), 11, 34, Mat::Plank, CS_BARREL, rng.next());
        info.lights.push_back({ vec3(hx, hy + 1.5f, hz), vec3(1.6f, 1.0f, 0.4f) });
    }

    // =========================== the abbey ruin ===========================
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

    // =========================== the dungeon ===========================
    struct Room { float x0, z0, x1, z1, y, h; int arch; };
    const float d1 = kDun1, d2 = kDun2, d3 = kDun3;
    std::vector<Room> rooms = {
        { -8, -4, 1, 4, d1, 2.8f, 0 },          // 0 entry hall
        { -24, -5, -14, 5, d1, 3.0f, 0 },       // 1 crypt
        { -9, 10, 1, 18, d1, 2.8f, 0 },         // 2 guard room
        { 7, 10, 15, 18, d1, 2.8f, 0 },         // 3 stair chamber
        { 20.1f, 10, 26, 18, d2, 2.8f, 0 },     // 4 lower landing
        { 14, -12, 30, 2, d2, 4.2f, 0 },        // 5 chapel of bones
        { -2, -14, 8, -6, d2, 2.8f, 0 },        // 6 prison
        { 35.1f, -9, 40, -1, d3, 3.0f, 0 },     // 7 vestibule
        { 28, 5, 46, 21, d3, 4.6f, 0 },         // 8 the deep hall
        // corridors (arched)
        { -14.45f, -1, -7.55f, 1, d1, 2.6f, 1 },
        { -5, 3.55f, -3, 10.45f, d1, 2.6f, 2 },
        { 0.55f, 13, 7.45f, 15, d1, 2.6f, 1 },
        { 22, 1.55f, 24, 10.45f, d2, 2.6f, 2 },
        { 7.55f, -11, 14.45f, -9, d2, 2.6f, 1 },
        { 36.5f, -1.45f, 38.5f, 5.45f, d3, 2.6f, 2 },
    };
    struct Stair { float x0, z0, x1, z1, ylo, yhi; int dir; };
    std::vector<Stair> stairs = {
        { 1.0f, -1, 7.9f, 1, d1, ay, 0 },            // from the abbey floor down to the entry hall
        { 15.0f, 13, 20.1f, 15, d2, d1, 1 },         // first to second level
        { 30.0f, -6, 35.1f, -4, d3, d2, 1 },         // second to third level
    };
    const float T = 0.4f;
    for (auto& r : rooms) box(BS_DUNGEON, 0, r.x0 - T, r.y - T, r.z0 - T, r.x1 + T, r.y + r.h + T, r.z1 + T);
    for (size_t i = 0; i < stairs.size(); ++i) { auto& st = stairs[i]; box(BS_DUNGEON, 0, st.x0 - T, st.ylo - T, st.z0 - T, st.x1 + T, i == 0 ? st.yhi : st.yhi + 2.6f + T, st.z1 + T); }
    for (auto& r : rooms) box(BS_DFLOOR, 0, r.x0, r.y - 0.2f, r.z0, r.x1, r.y, r.z1);
    for (auto& r : rooms) air(r.x0, r.y, r.z0, r.x1, r.y + r.h, r.z1, r.arch);
    for (size_t i = 0; i < stairs.size(); ++i) {
        auto& st = stairs[i];
        air(st.x0, st.ylo, st.z0, st.x1, st.yhi + (i == 0 ? 3.2f : 2.6f), st.z1);
        addPrim(P_STAIRS, V3(st.x0, st.ylo, st.z0), V3(st.x1, st.yhi, st.z1), 0, 0, 1, (uint8_t)st.dir, rng.next());
    }
    // a low wall round the stairwell in the abbey floor (open at the top of the steps)
    box(BS_MASON, 0, 0.6f, ay, -1.4f, 7.2f, ay + 0.55f, -1.0f); box(BS_MASON, 0, 0.6f, ay, 1.0f, 7.2f, ay + 0.55f, 1.4f); box(BS_MASON, 0, 0.6f, ay, -1.4f, 1.0f, ay + 0.55f, 1.4f);

    auto pillar = [&](float x, float y, float z, float h, float R = 0.34f) { cyl(CS_DPILLAR, 0, x, y, z, R, h); };
    auto coffin = [&](float x, float y, float z, bool alongX, uint8_t crossMat = 0) {
        float lx = alongX ? 1.1f : 0.45f, lz = alongX ? 0.45f : 1.1f;
        box(BS_COFFIN, crossMat, x - lx, y, z - lz, x + lx, y + 0.8f, z + lz);
    };
    auto barrel = [&](float x, float y, float z) { addPrim(P_CYLM, V3(x, y, z), vec3(0), 11, 34, Mat::Plank, CS_BARREL, rng.next()); };
    auto crate = [&](float x, float y, float z, float sz) { box(BS_CRATE, 0, x - sz, y, z - sz, x + sz, y + sz * 2, z + sz); };
    auto web = [&](float x, float y, float z, vec3 n) { Prim p{ P_WEB, V3(x, y, z), normalize(n), rng.range(14.f, 24.f), 0, Mat::Cobweb, 0, rng.next() }; finishPrim(p); gPrims.push_back(p); };
    auto runeLine = [&](float x0, float z0, float x1, float z1, float y) { box(BS_PLAIN, Mat::RuneGlow, x0, y - 0.05f, z0, x1, y, z1); };
    auto brazier = [&](float x, float y, float z) {
        addPrim(P_CAMPFIRE, V3(x, y, z), vec3(0), 0, 0, 0, 0, rng.next());
        info.lights.push_back({ vec3(kAbbey.x + x, y + 0.5f, kAbbey.y + z), vec3(3.0f, 1.5f, 0.45f) });
    };

    // -- level 1: entry hall
    for (int i = 0; i < 4; ++i) pillar((i & 1) ? -1.6f : -6.2f, d1, (i & 2) ? 2.4f : -2.4f, 2.8f);
    sconce(-7.75f, d1 + 1.3f, -2.0f); sconce(-7.75f, d1 + 1.3f, 2.0f); sconce(-3.5f, d1 + 1.3f, -3.75f, 0.8f);
    box(BS_BANNER, Mat::ClothPurpleDark, -7.4f, d1 + 0.9f, 3.9f, -6.6f, d1 + 2.5f, 3.95f); box(BS_BANNER, Mat::ClothPurpleDark, -1.4f, d1 + 0.9f, 3.9f, -0.6f, d1 + 2.5f, 3.95f);
    web(-7.6f, d1 + 2.4f, -3.6f, vec3(1, 0.4f, 1)); web(0.6f, d1 + 2.4f, 3.6f, vec3(-1, 0.4f, -1));
    for (int i = 0; i < 6; ++i) rubble(rng.range(-7.5f, 0.5f), d1, rng.range(-3.6f, 3.6f), rng.range(0.07f, 0.18f), Mat::DungeonStone);
    skull(-6.9f, d1, 3.2f); bone(-6.5f, d1, 2.9f); bone(-0.4f, d1, -3.1f);
    // -- crypt: sarcophagi in two rows, a rune cross between them
    for (int i = 0; i < 3; ++i) { coffin(-21.5f + i * 2.6f, d1, -3.2f, false, i == 1 ? (uint8_t)Mat::Gold : (uint8_t)0); coffin(-21.5f + i * 2.6f, d1, 3.2f, false); }
    box(BS_DFLOOR, 0, -23.2f, d1, -1.6f, -21.4f, d1 + 0.25f, 1.6f); coffin(-22.3f, d1 + 0.25f, 0, false, Mat::RuneGlow);
    runeLine(-20.5f, -0.06f, -15.f, 0.06f, d1); runeLine(-18.06f, -2.2f, -17.94f, 2.2f, d1);
    info.lights.push_back({ vec3(kAbbey.x - 18.f, d1 + 0.6f, kAbbey.y), vec3(0.2f, 1.2f, 0.75f) });
    info.lights.push_back({ vec3(kAbbey.x - 22.3f, d1 + 1.5f, kAbbey.y), vec3(0.15f, 0.9f, 0.55f) });
    sconce(-14.25f, d1 + 1.3f, -3.4f, 0.7f); sconce(-14.25f, d1 + 1.3f, 3.4f, 0.7f);
    for (int i = 0; i < 4; ++i) pillar((i & 1) ? -15.2f : -23.f, d1, (i & 2) ? 4.3f : -4.3f, 3.0f, 0.28f);
    for (int i = 0; i < 9; ++i) { float x = rng.range(-23.5f, -14.5f), z = rng.range(-1.2f, 1.2f); if (i % 3 == 0) skull(x, d1, z); else bone(x, d1, z); }
    web(-23.6f, d1 + 2.6f, 4.6f, vec3(1, 0.4f, -1)); web(-14.4f, d1 + 2.6f, -4.6f, vec3(-1, 0.4f, 1)); web(-23.6f, d1 + 2.6f, -4.6f, vec3(1, 0.4f, 1));
    // -- guard room: a table, benches, stores and a fire
    box(BS_PLANKS_X, Mat::Plank, -6.2f, d1 + 0.72f, 12.9f, -3.2f, d1 + 0.8f, 14.1f);
    for (int i = 0; i < 4; ++i) box(BS_PLAIN, Mat::PlankDark, (i & 1) ? -3.4f : -6.1f, d1, (i & 2) ? 13.9f : 13.0f, (i & 1) ? -3.3f : -6.0f, d1 + 0.72f, (i & 2) ? 14.0f : 13.1f);
    box(BS_PLANKS_X, Mat::Plank, -6.0f, d1 + 0.4f, 12.2f, -3.4f, d1 + 0.46f, 12.5f); box(BS_PLANKS_X, Mat::Plank, -6.0f, d1 + 0.4f, 14.5f, -3.4f, d1 + 0.46f, 14.8f);
    for (int i = 0; i < 4; ++i) { float bx = (i & 1) ? -3.6f : -5.9f, bz = (i & 2) ? 14.6f : 12.3f; box(BS_PLAIN, Mat::PlankDark, bx, d1, bz, bx + 0.1f, d1 + 0.4f, bz + 0.1f); }
    box(BS_PLAIN, Mat::Brass, -4.9f, d1 + 0.8f, 13.4f, -4.7f, d1 + 0.98f, 13.6f); box(BS_PLAIN, Mat::Bone, -5.6f, d1 + 0.8f, 13.2f, -5.3f, d1 + 0.84f, 13.5f);
    barrel(-8.4f, d1, 17.4f); barrel(-7.6f, d1, 17.5f); barrel(-8.5f, d1, 16.6f); crate(0.3f, d1, 17.3f, 0.35f); crate(0.35f, d1, 16.5f, 0.3f); crate(-0.4f, d1, 17.4f, 0.28f);
    brazier(-1.2f, d1, 11.4f);
    sconce(-8.75f, d1 + 1.3f, 12.f); sconce(0.75f, d1 + 1.3f, 11.f, 0.8f);
    for (int i = 0; i < 5; ++i) box(BS_PLAIN, i & 1 ? Mat::Steel : Mat::SteelDark, -8.9f, d1 + 0.5f, 13.3f + i * 0.22f, -8.84f, d1 + 2.0f, 13.36f + i * 0.22f);   // spears in a rack
    box(BS_PLANKS_Z, Mat::Plank, -8.98f, d1 + 0.9f, 13.2f, -8.8f, d1 + 1.0f, 14.4f);
    // -- stair chamber
    crate(8.f, d1, 17.2f, 0.4f); crate(8.9f, d1, 17.3f, 0.3f); barrel(14.3f, d1, 10.7f); barrel(13.5f, d1, 10.6f);
    sconce(11.f, d1 + 1.3f, 10.25f); sconce(11.f, d1 + 1.3f, 17.75f, 0.8f);
    web(7.4f, d1 + 2.4f, 10.4f, vec3(1, 0.4f, 1));
    sconce(17.5f, d2 + 2.6f, 13.2f, 0.6f);
    // -- level 2: landing
    sconce(25.75f, d2 + 1.3f, 14.f); skull(25.2f, d2, 10.8f); bone(24.6f, d2, 11.2f); bone(21.f, d2, 17.2f); crate(21.f, d2, 10.8f, 0.35f);
    // -- chapel of bones: pillars, pews, an altar under a rune sign, braziers
    for (int i = 0; i < 4; ++i) { pillar(17.5f, d2, -9.4f + i * 3.f, 4.2f, 0.42f); pillar(26.5f, d2, -9.4f + i * 3.f, 4.2f, 0.42f); }
    box(BS_DFLOOR, 0, 18.5f, d2, -11.9f, 25.5f, d2 + 0.3f, -9.6f);                                   // dais
    box(BS_DUNGEON, 0, 20.9f, d2 + 0.3f, -11.3f, 23.1f, d2 + 1.2f, -10.4f);                          // altar
    box(BS_PLAIN, Mat::DungeonStoneLight, 20.8f, d2 + 1.2f, -11.4f, 23.2f, d2 + 1.3f, -10.3f);
    box(BS_PLAIN, Mat::RuneGlow, 21.6f, d2 + 1.3f, -10.95f, 22.4f, d2 + 1.35f, -10.75f); box(BS_PLAIN, Mat::RuneGlow, 21.9f, d2 + 1.3f, -11.2f, 22.1f, d2 + 1.35f, -10.5f);
    skull(21.2f, d2 + 1.3f, -10.8f); skull(22.8f, d2 + 1.3f, -10.8f);
    for (int k = 0; k < 9; ++k) {                                                                    // a rune ring on the wall behind the altar
        float a = k * 0.698f; float rx = 22.f + std::cos(a) * 1.1f, ry = d2 + 2.9f + std::sin(a) * 1.1f;
        box(BS_PLAIN, Mat::RuneGlow, rx - 0.1f, ry - 0.1f, -12.0f, rx + 0.1f, ry + 0.1f, -11.94f);
    }
    box(BS_PLAIN, Mat::RuneGlow, 21.95f, d2 + 2.2f, -12.0f, 22.05f, d2 + 3.6f, -11.94f); box(BS_PLAIN, Mat::RuneGlow, 21.4f, d2 + 2.85f, -12.0f, 22.6f, d2 + 2.95f, -11.94f);
    info.lights.push_back({ vec3(kAbbey.x + 22.f, d2 + 2.6f, kAbbey.y - 11.f), vec3(0.2f, 1.0f, 0.6f) });
    brazier(19.3f, d2 + 0.3f, -10.6f); brazier(24.7f, d2 + 0.3f, -10.6f);
    for (int i = 0; i < 4; ++i) for (int sgn = -1; sgn <= 1; sgn += 2) {                              // pews, some smashed
        if ((i * 2 + sgn) % 5 == 1) { rubble(22.f + sgn * 2.2f, d2, -6.5f + i * 1.9f, 0.2f, Mat::PlankDark); continue; }
        float px = 22.f + sgn * 2.2f, pz = -6.5f + i * 1.9f;
        box(BS_PLANKS_X, Mat::Plank, px - 1.3f, d2 + 0.4f, pz - 0.2f, px + 1.3f, d2 + 0.47f, pz + 0.2f);
        box(BS_PLANKS_X, Mat::PlankDark, px - 1.3f, d2 + 0.47f, pz + 0.14f, px + 1.3f, d2 + 0.95f, pz + 0.2f);
        box(BS_PLAIN, Mat::PlankDark, px - 1.3f, d2, pz - 0.2f, px - 1.2f, d2 + 0.4f, pz + 0.2f); box(BS_PLAIN, Mat::PlankDark, px + 1.2f, d2, pz - 0.2f, px + 1.3f, d2 + 0.4f, pz + 0.2f);
    }
    for (int i = 0; i < 2; ++i) for (int k = 0; k < 14; ++k) {                                        // ossuary shelves along the side walls
        float sx = i ? 29.75f : 14.25f, sz = -10.5f + k * 0.85f, sy = d2 + 0.9f + (k % 3) * 0.75f;
        if (i && sz > -6.6f && sz < -3.4f) continue;                                                 // the stair down opens here
        box(BS_PLAIN, Mat::DungeonStoneDark, sx - 0.25f, sy - 0.06f, sz - 0.3f, sx + 0.25f, sy, sz + 0.3f);
        skull(sx + (i ? -0.05f : 0.05f), sy, sz);
    }
    box(BS_BANNER, Mat::ClothPurpleDark, 15.2f, d2 + 2.0f, 1.9f, 16.2f, d2 + 3.9f, 1.95f); box(BS_BANNER, Mat::ClothPurpleDark, 27.8f, d2 + 2.0f, 1.9f, 28.8f, d2 + 3.9f, 1.95f);
    sconce(14.25f, d2 + 1.5f, -1.f); sconce(29.75f, d2 + 1.5f, -1.f); sconce(14.25f, d2 + 1.5f, -6.4f, 0.7f); sconce(29.75f, d2 + 1.5f, -8.4f, 0.7f);
    web(14.4f, d2 + 3.8f, 1.6f, vec3(1, 0.4f, -1)); web(29.6f, d2 + 3.8f, -11.6f, vec3(-1, 0.4f, 1));
    sconce(32.5f, d3 + 2.6f, -5.8f, 0.6f);
    // -- prison: three cells behind iron bars
    for (int i = 0; i < 3; ++i) {
        float cx0 = -2.f + i * 3.33f;
        if (i) box(BS_DUNGEON, 0, cx0 - 0.15f, d2, -14.f, cx0 + 0.15f, d2 + 2.8f, -10.6f);
        box(BS_GRID, Mat::Iron, cx0 + (i ? 0.15f : 0.f), d2, -10.65f, cx0 + (i == 1 ? 2.2f : 3.33f), d2 + 2.8f, -10.55f);       // the middle cell stands open
        bone(cx0 + 1.2f, d2, -12.6f); bone(cx0 + 2.1f, d2, -13.2f); if (i != 1) skull(cx0 + 1.6f, d2, -13.3f);
        box(BS_HAY, 0, cx0 + 0.4f, d2, -13.8f, cx0 + 1.9f, d2 + 0.12f, -13.1f);
        addPrim(P_BEAM, V3(cx0 + 2.6f, d2 + 1.6f, -13.95f), V3(cx0 + 2.6f, d2 + 0.6f, -13.8f), 1.3f, 1.3f, Mat::Chain, 1, rng.next());
    }
    sconce(3.f, d2 + 1.3f, -6.25f); sconce(7.75f, d2 + 1.3f, -8.f, 0.7f);
    box(BS_PLANKS_X, Mat::Plank, -1.6f, d2 + 0.7f, -7.4f, -0.2f, d2 + 0.78f, -6.5f); box(BS_PLAIN, Mat::PlankDark, -1.5f, d2, -7.3f, -0.3f, d2 + 0.7f, -6.6f);
    box(BS_PLAIN, Mat::Brass, -1.0f, d2 + 0.78f, -7.0f, -0.8f, d2 + 0.84f, -6.8f);                    // the gaoler's keys
    // -- level 3: vestibule with two stone guardians
    for (int sgn = -1; sgn <= 1; sgn += 2) {
        float gx = 37.5f + sgn * 1.9f;
        box(BS_DUNGEON, 0, gx - 0.45f, d3, -2.0f, gx + 0.45f, d3 + 0.5f, -1.1f);
        box(BS_PLAIN, Mat::DungeonStoneLight, gx - 0.3f, d3 + 0.5f, -1.85f, gx + 0.3f, d3 + 1.7f, -1.3f);
        box(BS_PLAIN, Mat::DungeonStoneLight, gx - 0.22f, d3 + 1.7f, -1.8f, gx + 0.22f, d3 + 2.15f, -1.35f);
        box(BS_PLAIN, Mat::RuneGlow, gx - 0.15f, d3 + 1.9f, -1.86f, gx - 0.05f, d3 + 1.98f, -1.8f); box(BS_PLAIN, Mat::RuneGlow, gx + 0.05f, d3 + 1.9f, -1.86f, gx + 0.15f, d3 + 1.98f, -1.8f);
        box(BS_PLAIN, Mat::DungeonStoneDark, gx - 0.42f, d3 + 0.9f, -1.75f, gx + 0.42f, d3 + 1.5f, -1.4f);
    }
    sconce(35.35f, d3 + 1.3f, -5.f); sconce(39.75f, d3 + 1.3f, -7.f, 0.7f);
    web(35.4f, d3 + 2.6f, -8.6f, vec3(1, 0.4f, 1));
    // -- the deep hall: rune channels in the floor, a hoard, a throne of stone
    for (int i = 0; i < 3; ++i) { pillar(31.f + i * 6.f, d3, 8.5f, 4.6f, 0.5f); pillar(31.f + i * 6.f, d3, 17.5f, 4.6f, 0.5f); }
    runeLine(30.f, 12.94f, 44.f, 13.06f, d3); runeLine(36.94f, 6.5f, 37.06f, 19.5f, d3);
    for (int k = 0; k < 28; ++k) { float a = k * 0.2244f; float rx = 37.f + std::cos(a) * 3.4f, rz = 13.f + std::sin(a) * 3.4f; runeLine(rx - 0.12f, rz - 0.12f, rx + 0.12f, rz + 0.12f, d3); }
    info.lights.push_back({ vec3(kAbbey.x + 37.f, d3 + 0.8f, kAbbey.y + 13.f), vec3(0.2f, 1.0f, 0.65f) });
    info.lights.push_back({ vec3(kAbbey.x + 31.f, d3 + 0.6f, kAbbey.y + 13.f), vec3(0.15f, 0.9f, 0.55f) });
    info.lights.push_back({ vec3(kAbbey.x + 43.f, d3 + 0.6f, kAbbey.y + 13.f), vec3(0.15f, 0.9f, 0.55f) });
    box(BS_DFLOOR, 0, 33.f, d3, 18.6f, 41.f, d3 + 0.35f, 21.f);                                       // dais
    box(BS_DUNGEON, 0, 36.2f, d3 + 0.35f, 19.6f, 37.8f, d3 + 0.95f, 20.7f);                           // throne seat
    box(BS_DUNGEON, 0, 36.2f, d3 + 0.95f, 20.35f, 37.8f, d3 + 3.2f, 20.7f);                           // its back
    box(BS_PLAIN, Mat::DungeonStoneDark, 36.0f, d3 + 0.35f, 19.6f, 36.25f, d3 + 1.45f, 20.7f); box(BS_PLAIN, Mat::DungeonStoneDark, 37.75f, d3 + 0.35f, 19.6f, 38.0f, d3 + 1.45f, 20.7f);
    box(BS_PLAIN, Mat::RuneGlow, 36.9f, d3 + 2.5f, 20.3f, 37.1f, d3 + 2.9f, 20.35f); box(BS_PLAIN, Mat::Gem, 36.95f, d3 + 3.2f, 20.45f, 37.05f, d3 + 3.3f, 20.55f);
    addPrim(P_ROCK, V3(42.6f, d3 + 0.2f, 19.2f), vec3(1.5f, 0.42f, 1.1f) * VPM, 0, 0, Mat::Gold, 0, rng.next());                     // the hoard
    addPrim(P_ROCK, V3(44.3f, d3 + 0.1f, 17.4f), vec3(0.7f, 0.22f, 0.6f) * VPM, 0, 0, Mat::Gold, 0, rng.next());
    addPrim(P_ROCK, V3(31.2f, d3 + 0.12f, 19.6f), vec3(0.9f, 0.3f, 0.8f) * VPM, 0, 0, Mat::Gold, 0, rng.next());
    crate(43.8f, d3 + 0.3f, 19.9f, 0.4f); box(BS_PLAIN, Mat::Gold, 43.5f, d3 + 1.05f, 19.6f, 44.1f, d3 + 1.15f, 20.2f); box(BS_PLAIN, Mat::Brass, 43.35f, d3 + 0.3f, 19.75f, 43.45f, d3 + 1.1f, 20.05f);
    crate(30.6f, d3 + 0.2f, 20.3f, 0.35f);
    info.lights.push_back({ vec3(kAbbey.x + 42.6f, d3 + 1.2f, kAbbey.y + 19.f), vec3(1.5f, 1.1f, 0.35f) });
    brazier(34.f, d3 + 0.35f, 19.6f); brazier(40.f, d3 + 0.35f, 19.6f);
    sconce(28.25f, d3 + 1.6f, 9.f); sconce(28.25f, d3 + 1.6f, 17.f); sconce(45.75f, d3 + 1.6f, 9.f); sconce(45.75f, d3 + 1.6f, 13.f, 0.8f); sconce(33.f, d3 + 1.6f, 5.25f, 0.8f); sconce(41.f, d3 + 1.6f, 5.25f, 0.8f);
    box(BS_PLAIN, Mat::Slime, 29.f, d3 - 0.04f, 6.f, 30.6f, d3, 7.4f); box(BS_PLAIN, Mat::Slime, 44.f, d3 - 0.04f, 10.6f, 45.4f, d3, 11.6f);       // puddles of slime
    for (int i = 0; i < 22; ++i) { float x = rng.range(29.f, 45.f), z = rng.range(6.f, 18.f); if (i % 4 == 0) skull(x, d3, z); else bone(x, d3, z); }
    for (int i = 0; i < 8; ++i) rubble(rng.range(29.f, 45.f), d3, rng.range(6.f, 20.f), rng.range(0.08f, 0.22f), Mat::DungeonStone);
    box(BS_BANNER, Mat::ClothPurpleDark, 34.2f, d3 + 2.2f, 20.9f, 35.4f, d3 + 4.3f, 20.95f); box(BS_BANNER, Mat::ClothPurpleDark, 38.6f, d3 + 2.2f, 20.9f, 39.8f, d3 + 4.3f, 20.95f);
    web(28.4f, d3 + 4.2f, 5.4f, vec3(1, 0.4f, 1)); web(45.6f, d3 + 4.2f, 20.6f, vec3(-1, 0.4f, -1));
    // corridor sconces
    sconce(-11.f, d1 + 1.4f, -0.94f, 0.6f); sconce(-3.06f, d1 + 1.4f, 7.f, 0.6f); sconce(4.f, d1 + 1.4f, 13.06f, 0.6f);
    sconce(22.06f, d2 + 1.4f, 6.f, 0.6f); sconce(11.f, d2 + 1.4f, -10.94f, 0.6f); sconce(36.56f, d3 + 1.4f, 2.f, 0.6f);
    printf("  south: %d trees, the stone circle, the abbey and a dungeon of %zu rooms and passages\n", trees, rooms.size());
}

void placeTrees(Gen& g, uint32_t seed) {
    noise::Rng rng(seed ^ 0xA5A5u);
    float cell = 7.2f;
    int n = 0;
    for (float gz = 2.f; gz < 76.f; gz += cell) for (float gx = 2.f; gx < 76.f; gx += cell) {
        float x = gx + rng.range(0.5f, cell - 0.5f), z = gz + rng.range(0.5f, cell - 0.5f);
        float hill;
        float h = terrainHeight(x, z, &hill);
        if (x < 2 || z < 2 || x > 74.8f || z > 74.8f) continue;
        if (hill > 0.15f) { if (hill < 0.9f || rng.f() > 0.35f) continue; }
        if (distToPath(vec2(x, z)) < 2.8f) continue;
        if (length(vec2(x, z) - kSpawn) < 5.f) continue;
        if (length(vec2(x, z) - vec2(kEntrance.x, kEntrance.z)) < 8.f) continue;
        if (rng.f() < 0.12f) continue;
        bool pine = rng.f() < 0.4f || hill > 0.5f;
        makeTree(rng, x, z, h, pine);
        // mushrooms near some trees
        if (rng.f() < 0.35f) {
            int nm = rng.irange(2, 5);
            for (int i = 0; i < nm; ++i) {
                float a = rng.f() * 6.28f, d = rng.range(0.6f, 1.4f);
                float mx = x + std::cos(a) * d, mz = z + std::sin(a) * d;
                float mh = terrainHeight(mx, mz);
                addPrim(P_MUSHROOM, vec3(mx, mh, mz) * VPM, vec3(0), rng.range(2.5f, 6.f), rng.range(3.f, 7.f), Mat::MushCap, 0, rng.next());
            }
        }
        ++n;
    }
    // boulders
    for (int i = 0; i < 34; ++i) {
        float x = rng.range(3, 74), z = rng.range(3, 74);
        if (distToPath(vec2(x, z)) < 2.0f || length(vec2(x, z) - kSpawn) < 4.f) continue;
        float h = terrainHeight(x, z);
        float r = rng.range(0.35f, 1.3f);
        if (hillAmount(x, z) > 0.4f) r *= 1.4f;
        vec3 radii = vec3(r * rng.range(0.9f, 1.4f), r * rng.range(0.55f, 0.9f), r * rng.range(0.9f, 1.4f)) * VPM;
        addPrim(P_ROCK, vec3(x, h - r * 0.2f, z) * VPM, radii, 0, 0, Mat::Stone, 0, rng.next());
    }
    // bushes
    for (int i = 0; i < 40; ++i) {
        float x = rng.range(3, 74), z = rng.range(3, 74);
        if (distToPath(vec2(x, z)) < 1.8f || hillAmount(x, z) > 0.3f) continue;
        float h = terrainHeight(x, z);
        float r = rng.range(0.5f, 0.95f);
        addPrim(P_BUSH, vec3(x, h + r * 0.35f, z) * VPM, vec3(0), r * VPM, 0, Mat::Leaf0, rng.f() < 0.3f ? Mat::FlowerWhite : 0, rng.next());
    }
    // ferns in the shade, pebbles, fallen twigs
    for (int i = 0; i < 420; ++i) {
        float x = rng.range(3, 74), z = rng.range(3, 74);
        if (distToPath(vec2(x, z)) < 1.6f || hillAmount(x, z) > 0.3f || length(vec2(x, z) - vec2(kEntrance.x, kEntrance.z)) < 4.f) continue;
        if (fbm2(x * 0.08f, z * 0.08f, 2) < 0.02f && rng.f() < 0.7f) continue;       // mostly on the leaf litter under trees
        float h = terrainHeight(x, z);
        addPrim(P_FERN, vec3(x, h, z) * VPM, vec3(0), rng.range(7.f, 15.f), rng.range(5.f, 11.f), Mat::Fern, 0, rng.next());
    }
    for (int i = 0; i < 700; ++i) {
        float x = rng.range(3, 74), z = rng.range(3, 74);
        float dp = distToPath(vec2(x, z));
        if (dp > 3.5f && rng.f() < 0.7f) continue;
        if (hillAmount(x, z) > 0.3f) continue;
        float h = terrainHeight(x, z), r = rng.range(1.6f, 5.0f);
        addPrim(P_ROCK, vec3(x * VPM, h * VPM + r * 0.2f, z * VPM), vec3(r, r * rng.range(0.5f, 0.8f), r * rng.range(0.7f, 1.2f)), 0, 0, Mat::Pebble, 0, rng.next());
    }
    for (int i = 0; i < 160; ++i) {
        float x = rng.range(4, 72), z = rng.range(4, 72);
        if (distToPath(vec2(x, z)) < 1.4f || hillAmount(x, z) > 0.25f) continue;
        float a = rng.f() * 3.14f, L = rng.range(0.35f, 1.0f), r = rng.range(0.9f, 1.7f);
        vec2 d(std::cos(a) * L * 0.5f, std::sin(a) * L * 0.5f);
        float h1 = terrainHeight(x - d.x, z - d.y), h2 = terrainHeight(x + d.x, z + d.y);
        addPrim(P_LOG, vec3((x - d.x) * VPM, h1 * VPM + r * 0.5f, (z - d.y) * VPM), vec3((x + d.x) * VPM, h2 * VPM + r * 0.5f, (z + d.y) * VPM), r, r * 0.6f, Mat::Bark, 0, rng.next());
    }
    // fallen logs
    for (int i = 0; i < 6; ++i) {
        float x = rng.range(5, 70), z = rng.range(5, 50);
        if (distToPath(vec2(x, z)) < 3.f || hillAmount(x, z) > 0.2f) continue;
        float a = rng.f() * 3.14f, L = rng.range(2.5f, 4.5f), r = rng.range(0.22f, 0.36f);
        vec2 d(std::cos(a) * L * 0.5f, std::sin(a) * L * 0.5f);
        float h1 = terrainHeight(x - d.x, z - d.y), h2 = terrainHeight(x + d.x, z + d.y);
        addPrim(P_LOG, vec3(x - d.x, h1 + r * 0.6f, z - d.y) * VPM, vec3(x + d.x, h2 + r * 0.6f, z + d.y) * VPM, r * VPM, r * 0.9f * VPM, Mat::Bark, 0, rng.next());
    }
    printf("  placed %d trees, %zu primitives\n", n, gPrims.size());
}

void buildColumns(Gen& g, int threads) {
    ivec3 d = g.dim;
    g.cols.resize((size_t)d.x * d.z);
    std::atomic<int> row{0};
    auto work = [&]() {
        for (int z; (z = row++) < d.z;) {
            for (int x = 0; x < d.x; ++x) {
                float mx = (x + 0.5f) / VPM, mz = (z + 0.5f) / VPM;
                float hill;
                float h = terrainHeight(mx, mz, &hill);
                Column c{ h * VPM, S_GRASS, 0, 0, 0, 0, 0 };
                bool special = false;
                if (mx > 82.f || mz > kOldZ - 14.f) {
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
                    } else if (c.h < (float)kWaterTop) {
                        special = true;
                        Channel ch = channelAt(mx, mz);
                        c.surf = S_BED;
                        int dir = (int)std::floor(std::atan2(ch.flow.y, ch.flow.x) / 0.7853982f + 0.5f) & 7;
                        c.water = (uint8_t)(1 + dir);
                        float depth = (float)kWaterTop - c.h;
                        uint32_t hh = noise::hash2i(x, z, 31);
                        float clump = fbm2(mx * 0.35f, mz * 0.35f, 2);
                        if (depth < 16.f && clump > 0.05f && (hh & 3) == 0) {                 // reeds and cattails in the shallows
                            c.kind = 1;
                            c.blade = (uint8_t)(depth + 14 + (hh >> 8) % 20u);
                            if (((hh >> 16) % 5u) == 0) c.flower = Mat::ReedHead;
                        } else if (ch.moat && depth > 12.f) c.kind = 2;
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
                // slope from neighbors
                float hx = terrainHeight(mx + 0.25f, mz) - terrainHeight(mx - 0.25f, mz);
                float hz = terrainHeight(mx, mz + 0.25f) - terrainHeight(mx, mz - 0.25f);
                float slope = std::sqrt(hx * hx + hz * hz) / 0.5f;
                float dp = distToPath(vec2(mx, mz));
                float entr = length(vec2(mx, mz) - vec2(kEntrance.x, kEntrance.z));
                if (special) {}
                else if (slope > 0.9f || (hill > 0.35f && slope > 0.55f)) c.surf = S_ROCK;
                else if (hill > 0.3f) c.surf = fbm2(mx * 0.25f, mz * 0.25f, 3) > 0.05f ? S_MOSSROCK : S_ROCK;
                else if (dp < 1.1f + 0.3f * perlin2(mx * 0.5f, mz * 0.5f)) c.surf = S_PATH;
                else if (fbm2(mx * 0.08f, mz * 0.08f, 2) > 0.18f) c.surf = S_LITTER;
                bool heath = false;
                if (!special && mz > kOldZ - 4.f && (c.surf == S_GRASS || c.surf == S_LITTER)) {
                    float south = smoothstep(kOldZ - 4.f, kOldZ + 8.f, mz + 5.f * perlin2(mx * 0.07f, 3.f));
                    float da = length((vec2(mx, mz) - kAbbey) / vec2(1.25f, 1.f));
                    float dl = lakeDist(mx, mz);
                    if (da < 8.2f) {                                         // the abbey floor and yard
                        special = true; c.surf = S_FLAGS;
                        if ((noise::hash2i(x, z, 61) % 29u) == 0 && fbm2(mx * 0.5f, mz * 0.5f, 2) > 0.1f) c.blade = (uint8_t)(2 + noise::hash2i(x, z, 62) % 5u);
                    } else if (dl < 9.f + 3.f * perlin2(mx * 0.2f, mz * 0.2f) && south > 0.5f) {   // the marsh round the lake
                        special = true; c.surf = S_PEAT;
                        uint32_t hh = noise::hash2i(x, z, 63);
                        float clump = fbm2(mx * 0.3f + 7.f, mz * 0.3f, 2);
                        if (clump > -0.12f && (hh & 3) != 0) { c.kind = 4; c.blade = (uint8_t)(5 + (hh >> 8) % (clump > 0.15f ? 14u : 7u)); }
                        else if ((hh & 31) == 0) { c.blade = 3; c.flower = Mat::FlowerWhite; }           // bog cotton
                    } else if (south > 0.5f && fbm2(mx * 0.05f + 11.f, mz * 0.05f, 3) > -0.06f) heath = true;
                }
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
                    if (entr < 3.0f) dens = 0;
                    uint32_t hh = noise::hash2i(x, z, 11);
                    if (noise::hashToFloat(hh) < dens && c.kind != 3) {
                        float tall = clamp(0.5f + clump * 1.5f, 0.2f, 1.f);
                        c.blade = (uint8_t)(2 + (int)(((hh >> 8) % 7) * tall) + (int)(5 * tall));
                        uint32_t fh = (hh >> 16) & 1023;
                        float fz = perlin2(mx * 0.3f + 50.f, mz * 0.3f);
                        if (fh < 14 && fz > 0.1f) c.flower = fz > 0.35f ? Mat::FlowerYellow : ((fh & 1) ? Mat::FlowerRed : Mat::FlowerWhite);
                        else if (fh < 22 && fz < -0.2f) c.flower = Mat::FlowerBlue;
                        if (c.flower) c.blade = (uint8_t)std::max<int>(c.blade, 9);
                        c.dry = perlin2(mx * 0.1f + 9.f, mz * 0.1f) > 0.35f;
                    }
                }
                if (!c.blade && c.surf == S_LITTER && !special) {                      // fallen leaves on the forest floor
                    uint32_t lh = noise::hash2i(x, z, 41);
                    if ((lh % 100u) < 9) { c.blade = 1; c.flower = (lh >> 8) & 3 ? Mat::LeafAutumn : Mat::Leaf0; }
                }
                g.cols[(size_t)z * d.x + x] = c;
            }
        }
    };
    std::vector<std::thread> th;
    for (int i = 0; i < threads; ++i) th.emplace_back(work);
    for (auto& t : th) t.join();

    g.bcx = d.x / 8; g.bcz = d.z / 8;
    g.bMin.assign((size_t)g.bcx * g.bcz, 1e9f);
    g.bMax.assign((size_t)g.bcx * g.bcz, -1e9f);
    for (int z = 0; z < d.z; ++z) for (int x = 0; x < d.x; ++x) {
        const Column& c = g.cols[(size_t)z * d.x + x];
        size_t bi = (size_t)(z >> 3) * g.bcx + (x >> 3);
        g.bMin[bi] = std::min(g.bMin[bi], c.h);
        g.bMax[bi] = std::max(g.bMax[bi], std::ceil(c.h) + c.blade);
        if (c.water) g.bMax[bi] = std::max(g.bMax[bi], (float)kWaterTop + 2.f);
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
    size_t n = (size_t)cd.x * cd.y * cd.z;
    g.cellPrims.assign(n, {});
    g.cellCave.assign(n, {});
    auto bin = [&](vec3 bmin, vec3 bmax, int idx, std::vector<std::vector<int>>& dst) {
        ivec3 a = clamp(ivec3(floor(bmin / 64.f)), ivec3(0), cd - 1);
        ivec3 b = clamp(ivec3(floor(bmax / 64.f)), ivec3(0), cd - 1);
        for (int z = a.z; z <= b.z; ++z) for (int y = a.y; y <= b.y; ++y) for (int x = a.x; x <= b.x; ++x)
            dst[g.world->coarseIndex(x, y, z)].push_back(idx);
    };
    for (int i = 0; i < (int)gPrims.size(); ++i) bin(gPrims[i].bmin, gPrims[i].bmax, i, g.cellPrims);
    for (int i = 0; i < (int)gCave.size(); ++i) bin(gCave[i].bmin, gCave[i].bmax, i, g.cellCave);
}

bool gFineStructures = true;
void generateCells(Gen& g, int threads) {
    VoxelWorld& w = *g.world;
    ivec3 cd = w.cdim;
    int total = cd.x * cd.y * cd.z;
    std::atomic<int> next{0}, done{0};
    auto work = [&]() {
        std::vector<uint8_t> brickBuf(512);
        uint32_t page[512];
        std::vector<uint8_t> local;   // bricks generated for this cell
        std::vector<uint8_t> baseBuf(512);
        std::vector<uint32_t> fineLocal, fineBrick;   // fine bitmaps of this cell and the local brick each belongs to
        uint32_t fbits[VoxelWorld::FINE_WORDS];
        for (int ci; (ci = next++) < total;) {
            int cx = ci % cd.x, cy = (ci / cd.x) % cd.y, cz = ci / (cd.x * cd.y);
            ivec3 co(cx * 64, cy * 64, cz * 64);
            const auto& prims = g.cellPrims[ci];
            const auto& caves = g.cellCave[ci];
            float cmin = 1e9f, cmax = -1e9f;
            for (int bz = 0; bz < 8; ++bz) for (int bx = 0; bx < 8; ++bx) {
                size_t bi = (size_t)(cz * 8 + bz) * g.bcx + (cx * 8 + bx);
                cmin = std::min(cmin, g.bMin[bi]); cmax = std::max(cmax, g.bMax[bi]);
            }
            uint32_t cval = 0;
            if (prims.empty() && caves.empty() && (float)co.y >= cmax) cval = 0;
            else if (prims.empty() && caves.empty() && (float)(co.y + 64) < cmin - 48.f) cval = SOLID_BIT | Mat::Stone;
            else {
                local.clear(); fineLocal.clear(); fineBrick.clear();
                int nBricks = 0;
                for (int bz = 0; bz < 8; ++bz) for (int by = 0; by < 8; ++by) for (int bx = 0; bx < 8; ++bx) {
                    ivec3 bo = co + ivec3(bx, by, bz) * 8;
                    size_t bi = (size_t)(bo.z >> 3) * g.bcx + (bo.x >> 3);
                    uint32_t entry;
                    bool primNear = false;
                    for (int pi : prims) {
                        const Prim& p = gPrims[pi];
                        if (!(p.bmax.x < bo.x || p.bmin.x > bo.x + 8 || p.bmax.y < bo.y || p.bmin.y > bo.y + 8 || p.bmax.z < bo.z || p.bmin.z > bo.z + 8)) { primNear = true; break; }
                    }
                    bool caveNear = false;
                    for (int ei : caves) {
                        const CaveElem& e = gCave[ei];
                        if (!(e.bmax.x < bo.x || e.bmin.x > bo.x + 8 || e.bmax.y < bo.y || e.bmin.y > bo.y + 8 || e.bmax.z < bo.z || e.bmin.z > bo.z + 8)) { caveNear = true; break; }
                    }
                    if (!primNear && !caveNear && (float)bo.y >= g.bMax[bi]) entry = 0;
                    else if (!primNear && !caveNear && (float)(bo.y + 8) < g.bMin[bi] - 40.f) entry = SOLID_BIT | strata(bo.x, bo.y, bo.z);
                    else {
                        static const std::vector<int> kNone;
                        genBrick(g, bo, primNear ? prims : kNone, caveNear ? caves : kNone, brickBuf.data(), baseBuf.data());
                        bool fine = primNear && gFineStructures && genFine(bo, prims, baseBuf.data(), brickBuf.data(), fbits);
                        uint8_t first = brickBuf[0];
                        bool uniform = true;
                        for (int i = 1; i < 512; ++i) if (brickBuf[i] != first) { uniform = false; break; }
                        if (uniform && !fine) entry = first ? (SOLID_BIT | first) : 0;
                        else {
                            if (fine) { fineBrick.push_back((uint32_t)nBricks); fineLocal.insert(fineLocal.end(), fbits, fbits + VoxelWorld::FINE_WORDS); }
                            entry = 0x40000000u | (uint32_t)nBricks++;  // temp local index
                            local.insert(local.end(), brickBuf.begin(), brickBuf.end());
                        }
                    }
                    page[bx + by * 8 + bz * 64] = entry;
                }
                bool uni = true;
                for (int i = 1; i < 512; ++i) if (page[i] != page[0]) { uni = false; break; }
                if (uni && !(page[0] & 0x40000000u)) cval = page[0];
                else {
                    // allocate bricks contiguously
                    uint32_t baseIdx;
                    {
                        std::lock_guard<std::mutex> lk(w.allocMutex);
                        baseIdx = (uint32_t)(w.bricks.size() / 512);
                        w.bricks.insert(w.bricks.end(), local.begin(), local.end());
                        w.fineOf.resize(w.bricks.size() / 512, 0u);
                        uint32_t fbase = (uint32_t)w.fineCount();
                        w.fineBits.insert(w.fineBits.end(), fineLocal.begin(), fineLocal.end());
                        for (size_t i = 0; i < fineBrick.size(); ++i) w.fineOf[baseIdx + fineBrick[i]] = fbase + (uint32_t)i;
                    }
                    for (int i = 0; i < 512; ++i)
                        if (page[i] & 0x40000000u && !(page[i] & SOLID_BIT)) page[i] = baseIdx + (page[i] & 0x3FFFFFFFu);
                    cval = w.addPage(page);
                }
            }
            w.coarse[ci] = cval;
            int d = ++done;
            if (d % 4096 == 0) { printf("  cells %d/%d\r", d, total); fflush(stdout); }
        }
    };
    std::vector<std::thread> th;
    for (int i = 0; i < threads; ++i) th.emplace_back(work);
    for (auto& t : th) t.join();
    printf("  cells %d/%d\n", total, total);
}

// Collapse bricks that can never be seen (fully solid with six fully solid neighbours)
// into uniform entries, then compact brick and page storage.
void collapseHidden(VoxelWorld& w) {
    ivec3 bd = w.dim / 8;
    std::vector<uint8_t> full((size_t)bd.x * bd.y * bd.z, 0);
    auto fidx = [&](int x, int y, int z) { return (size_t)x + (size_t)bd.x * ((size_t)y + (size_t)bd.y * z); };
    auto forEachBrick = [&](auto fn) {
        for (int cz = 0; cz < w.cdim.z; ++cz) for (int cy = 0; cy < w.cdim.y; ++cy) for (int cx = 0; cx < w.cdim.x; ++cx) {
            uint32_t c = w.coarse[w.coarseIndex(cx, cy, cz)];
            for (int bz = 0; bz < 8; ++bz) for (int by = 0; by < 8; ++by) for (int bx = 0; bx < 8; ++bx)
                fn(c, cx * 8 + bx, cy * 8 + by, cz * 8 + bz, bx + by * 8 + bz * 64);
        }
    };
    forEachBrick([&](uint32_t c, int x, int y, int z, int li) {
        bool f = false;
        if (c & SOLID_BIT) f = true;
        else if (c) {
            uint32_t b = w.pages[(size_t)c * 512 + li];
            if (b & SOLID_BIT) f = true;
            else if (b) { f = !w.fineOf[b]; const uint8_t* p = &w.bricks[(size_t)b * 512]; for (int i = 0; i < 512 && f; ++i) if (!p[i]) f = false; }
        }
        full[fidx(x, y, z)] = f;
    });
    auto isFull = [&](int x, int y, int z) {
        if (x < 0 || y < 0 || z < 0 || x >= bd.x || y >= bd.y || z >= bd.z) return true;
        return full[fidx(x, y, z)] != 0;
    };
    std::vector<uint8_t> nb(512, 0);
    std::vector<uint8_t> nbF;
    std::vector<uint32_t> nfb(VoxelWorld::FINE_WORDS, 0u);
    std::vector<uint32_t*> fineEntries;
    size_t collapsed = 0;
    forEachBrick([&](uint32_t c, int x, int y, int z, int li) {
        if (!c || (c & SOLID_BIT)) return;
        uint32_t& b = w.pages[(size_t)c * 512 + li];
        if (!b || (b & SOLID_BIT)) return;
        if (full[fidx(x, y, z)] && isFull(x - 1, y, z) && isFull(x + 1, y, z) && isFull(x, y - 1, z) && isFull(x, y + 1, z) && isFull(x, y, z - 1) && isFull(x, y, z + 1)) {
            b = SOLID_BIT | w.bricks[(size_t)b * 512];
            ++collapsed;
        } else {
            uint32_t ni = (uint32_t)(nb.size() / 512);
            if (w.fineOf[b]) {          // bricks with a fine brick are gathered at the end, see VoxelWorld::fineStart
                fineEntries.push_back(&b);
                nbF.insert(nbF.end(), w.bricks.begin() + (size_t)b * 512, w.bricks.begin() + (size_t)b * 512 + 512);
                const uint32_t* fb = &w.fineBits[(size_t)w.fineOf[b] * VoxelWorld::FINE_WORDS];
                nfb.insert(nfb.end(), fb, fb + VoxelWorld::FINE_WORDS);
                return;
            }
            nb.insert(nb.end(), w.bricks.begin() + (size_t)b * 512, w.bricks.begin() + (size_t)b * 512 + 512);
            b = ni;
        }
    });
    w.fineStart = (uint32_t)(nb.size() / 512);
    nb.insert(nb.end(), nbF.begin(), nbF.end());
    w.bricks.swap(nb);
    w.fineBits.swap(nfb);
    w.fineOf.assign(w.bricks.size() / 512, 0u);
    for (size_t i = 0; i < fineEntries.size(); ++i) { *fineEntries[i] = w.fineStart + (uint32_t)i; w.fineOf[w.fineStart + i] = (uint32_t)i + 1; }
    // pages that became uniform
    std::vector<uint32_t> np(512, 0);
    for (auto& c : w.coarse) {
        if (!c || (c & SOLID_BIT)) continue;
        const uint32_t* p = &w.pages[(size_t)c * 512];
        bool uni = (p[0] == 0 || (p[0] & SOLID_BIT));
        for (int i = 1; i < 512 && uni; ++i) uni = p[i] == p[0];
        if (uni) c = p[0];
        else { uint32_t ni = (uint32_t)(np.size() / 512); np.insert(np.end(), p, p + 512); c = ni; }
    }
    w.pages.swap(np);
    printf("  collapsed %zu hidden bricks\n", collapsed);
}

// Stamp a primitive into the world (only into air unless overwrite).
void stamp(VoxelWorld& w, const Prim& p, bool overwrite) {
    ivec3 a = max(ivec3(floor(p.bmin)), ivec3(0)), b = min(ivec3(ceil(p.bmax)), w.dim - 1);
    for (int z = a.z; z <= b.z; ++z) for (int y = a.y; y <= b.y; ++y) for (int x = a.x; x <= b.x; ++x) {
        uint8_t m = evalPrim(p, vec3(x + 0.5f, y + 0.5f, z + 0.5f), x, y, z);
        if (!m || m == kAir) continue;
        if (!overwrite && w.get(x, y, z) != 0) continue;
        w.set(x, y, z, m);
    }
}

void decorateCaves(VoxelWorld& w, WorldInfo& info, uint32_t seed) {
    noise::Rng rng(seed ^ 0xC0FFEEu);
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
    for (const CaveElem& e : gCave) {
        if (e.type == 2) continue;
        vec3 c = e.type == 1 ? e.a : (e.a + e.b) * 0.5f;
        vec3 ext = e.type == 1 ? e.b : vec3(std::max(std::fabs(e.b.x - e.a.x), 60.f), 0, std::max(std::fabs(e.b.z - e.a.z), 60.f)) * 0.5f;
        bool grotto = e.type == 1 && std::fabs(e.a.x / VPM - 61.f) < 1.f;
        bool lair = e.type == 1 && std::fabs(e.a.x / VPM - 24.f) < 1.f;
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
    for (int s = -1; s <= 1; s += 2) {
        vec3 o = vec3(kEntrance.x, 12.3f, kEntrance.z + 1.5f) * VPM;
        RayHit h = w.raycast(o / VPM, vec3((float)s, 0, 0), 6.f);
        if (!h.hit) continue;
        vec3 tp = vec3(h.voxel) + vec3(0.5f) - vec3(s * 4.f, 6, 0);
        mk(P_TORCH, tp, vec3(0), 0, 0, Mat::TorchWood);
        info.lights.push_back({ (tp + vec3(-s * 6.f, 19, 0)) / VPM, vec3(3.2f, 1.5f, 0.45f) });
    }
    // ---- second pass: mine timbers and hanging roots near the mouth, cobwebs, the troll's hoard ----
    int webs = 0, frames = 0;
    for (size_t ei = 0; ei < gCave.size(); ++ei) {
        const CaveElem& e = gCave[ei];
        if (e.type != 0) continue;
        vec3 dir = normalize(e.b - e.a), side = normalize(cross(dir, vec3(0, 1, 0)));
        float L = length(e.b - e.a);
        if (ei < 2) {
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
    {
        RayHit h = w.raycast(vec3(26.6f, 5.6f, 39.4f), vec3(0, -1, 0), 8.f);
        if (h.hit) {
            vec3 hp = vec3(h.voxel) + vec3(0.5f, 1.f, 0.5f);
            Prim heap{ P_ROCK, hp + vec3(0, 1, 0), vec3(30, 9, 24), 0, 0, Mat::Gold, 0, rng.next() }; finishPrim(heap); deco.push_back(heap);
            Prim heap2{ P_ROCK, hp + vec3(-26, 0, 14), vec3(14, 5, 12), 0, 0, Mat::Gold, 0, rng.next() }; finishPrim(heap2); deco.push_back(heap2);
            auto bx = [&](vec3 a, vec3 b, uint8_t mat, int style) { Prim p{ P_BOXM, hp + a, hp + b, 0, 0, mat, (uint8_t)style, rng.next() }; finishPrim(p); deco.push_back(p); };
            bx(vec3(18, 4, -14), vec3(50, 24, 8), 0, BS_CRATE);                      // chest, lid thrown back
            bx(vec3(18, 24, -14), vec3(50, 27, -11), Mat::PlankDark, BS_PLAIN);
            bx(vec3(18, 24, -17), vec3(50, 44, -14), Mat::Plank, BS_PLANKS_Y);
            bx(vec3(24, 4, -17), vec3(27, 44, 9), Mat::Brass, BS_PLAIN); bx(vec3(41, 4, -17), vec3(44, 44, 9), Mat::Brass, BS_PLAIN);
            bx(vec3(20, 20, -12), vec3(48, 25, 6), Mat::Gold, BS_PLAIN);
            bx(vec3(30, 25, -6), vec3(36, 28, 0), Mat::Gem, BS_PLAIN);
            info.lights.push_back({ (hp + vec3(10, 26, 0)) / VPM, vec3(1.5f, 1.1f, 0.35f) });
        }
    }
    for (const Prim& p : deco) stamp(w, p, p.type == P_CRYSTAL || (p.type == P_BOXM && p.mat != 0));
    printf("  second pass: %d timber frames, %d cobwebs, a hoard in the lair\n", frames, webs);
    printf("  cave decoration: %d stalactites/mites, %d crystal clusters, %d torches\n", stal, cry, torches);
}

float groundAt(const VoxelWorld& w, float x, float z, float fromY) {
    RayHit h = w.raycast(vec3(x, fromY, z), vec3(0, -1, 0), fromY + 1.f);
    return h.hit ? h.pos.y : fromY;
}

} // namespace

namespace worldgen {

glm::ivec3 demoWorldSize() { return ivec3(6144, 1280, 6144); }

void generate(VoxelWorld& world, WorldInfo& info, uint32_t seed, int threads) {
    auto t0 = std::chrono::steady_clock::now();
    if (threads <= 0) threads = std::max(1u, std::thread::hardware_concurrency());
    noise::init(seed);
    world.init(demoWorldSize());
    gPrims.clear();
    info.lights.clear();
    buildCaves();

    Gen g;
    g.world = &world;
    g.dim = world.dim;
    printf("[worldgen] terrain columns (%d threads)...\n", threads);
    buildColumns(g, threads);
    printf("[worldgen] vegetation...\n");
    placeTrees(g, seed);
    placeDetails(info, seed);
    buildCastle(info, seed);
    buildSouth(info, seed);
    binToCells(g);
    printf("[worldgen] voxelizing bricks...\n");
    generateCells(g, threads);
    collapseHidden(world);
    printf("[worldgen] cave decoration...\n");
    decorateCaves(world, info, seed);
    printf("[worldgen] empty-space distance field...\n");
    world.computeDistanceField(threads);
    world.computeMasks(threads);
    world.clearDirty();
    fillSpawns(world, info);
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("[worldgen] done in %.1fs: %zu pages, %zu bricks, %.1f MB voxel data\n",
           secs, world.pageCount(), world.brickCount(), world.memoryBytes() / 1048576.0);
    printf("[worldgen] fine bricks (1.25 cm): %zu, %.1f MB\n", world.fineCount() - 1, world.fineBits.size() * 4 / 1048576.0);
}

void fillSpawns(const VoxelWorld& w, WorldInfo& info) {
    auto at = [&](float x, float z, float fromY) { return vec3(x, groundAt(w, x, z, fromY) + 0.05f, z); };
    info.spawn = at(kSpawn.x, kSpawn.y, 31.f);
    info.caveEntrance = at(kEntrance.x, kEntrance.z, 20.f);
    info.goblinSpawns = { at(28, 26, 31), at(31, 20, 31), at(40, 22, 31), at(44, 33, 31), at(22, 32, 31),
                          at(52, 50, 12.5f), at(40, 62, 10.5f), at(28, 44, 8.f), at(21, 39, 8.f) };
    info.archerSpawns = { at(48, 38, 31), at(59, 39, 31), at(45, 59, 10.5f), at(60, 64, 10.f) };
    info.trollSpawns = { at(24, 43, 8.f) };
    // castle garrison: goblins in the yard and at the bridge, archers on the walls and among the graves
    for (vec3 p : { at(111, 31, 31), at(113, 46, 31), at(116, 29, 31), at(93, 40.5f, 31), at(90, 36, 31), at(90, 59, 31) }) info.goblinSpawns.push_back(p);
    for (vec3 p : { at(118, 26.8f, 31), at(125, 49.2f, 31), at(106.4f, 40, 31), at(143, 49, 31), at(140.5f, 45, 31) }) info.archerSpawns.push_back(p);
    info.castle = vec3(kCastle.x, kYardY, kCastle.y);
    // bats roost under the cave roofs and around the castle towers
    info.batSpawns.clear();
    auto roost = [&](float x, float y, float z) {
        RayHit h = w.raycast(vec3(x, y, z), vec3(0, 1, 0), 6.f, true);
        info.batSpawns.push_back(vec3(x, h.hit ? std::max(y, h.pos.y - 0.7f) : y + 0.5f, z));
    };
    roost(42, 9.5f, 63); roost(44.5f, 9.2f, 61); roost(39, 9.2f, 65); roost(61, 9.0f, 66); roost(59, 8.8f, 68.5f);
    roost(52, 12.3f, 51); roost(24, 6.6f, 42); roost(27, 6.4f, 44.5f);
    for (int i = 0; i < 4; ++i) info.batSpawns.push_back(vec3(kCastle.x + ((i & 1) ? 11.75f : -11.75f), ((i == 1 || i == 2) ? 28.5f : 25.f), kCastle.y + ((i & 2) ? 11.75f : -11.75f)));
    info.batSpawns.push_back(vec3(kCastle.x + 5.75f, 27.5f, kCastle.y));
    info.batSpawns.push_back(vec3(kCastle.x - 13.25f, 24.f, kCastle.y));
    info.batSpawns.push_back(vec3(143, 15.5f, 49));
    // ---- the south: a goblin camp by the stone circle, skeletons among the abbey graves, prowlers by the lake ----
    for (vec3 p : { at(14, 93, 31), at(15.5f, 96, 31), at(12.5f, 95, 31), at(96, 112, 31), at(121, 136, 31), at(70, 126, 31), at(60, 88, 31) }) info.goblinSpawns.push_back(p);
    for (vec3 p : { at(36, 123, 31), at(44, 122.5f, 31), at(27, 110, 31), at(126, 112, 31) }) info.archerSpawns.push_back(p);
    info.batSpawns.push_back(vec3(kTorA.x, 23.5f, kTorA.y)); info.batSpawns.push_back(vec3(kTorB.x, 20.5f, kTorB.y));
    info.batSpawns.push_back(vec3(kAbbey.x - 9.3f, kAbbeyY + 8.5f, kAbbey.y - 6.9f));
    // ---- the dungeon, level by level ----
    auto dun = [&](float x, float z, float floorY) { return vec3(kAbbey.x + x, groundAt(w, kAbbey.x + x, kAbbey.y + z, floorY + 1.6f) + 0.05f, kAbbey.y + z); };
    for (vec3 p : { dun(-4, 1.5f, kDun1), dun(-6, 13, kDun1), dun(-2, 16, kDun1), dun(-4, 11.5f, kDun1), dun(11, 14, kDun1),
                    dun(20, -2, kDun2), dun(24, -4, kDun2), dun(17, -5, kDun2), dun(2, -8.5f, kDun2), dun(5, -8, kDun2),
                    dun(34, 10, kDun3), dun(40, 10, kDun3) }) info.goblinSpawns.push_back(p);
    for (vec3 p : { dun(-20, -1.5f, kDun1), dun(-18, 1.5f, kDun1), dun(-22.3f, 2.4f, kDun1), dun(23, 14, kDun2),
                    dun(19.6f, -8, kDun2), dun(24.4f, -8, kDun2), dun(22, -9, kDun2), dun(37.5f, -5, kDun3),
                    dun(30.5f, 8, kDun3), dun(43.5f, 8, kDun3), dun(30.5f, 16, kDun3), dun(43.5f, 16, kDun3) }) info.archerSpawns.push_back(p);
    info.trollSpawns.push_back(dun(37, 15.5f, kDun3));
    auto droost = [&](float x, float y, float z) { roost(kAbbey.x + x, y, kAbbey.y + z); };
    droost(-19, kDun1 + 2.2f, 0); droost(22, kDun2 + 3.3f, -5); droost(18.5f, kDun2 + 3.3f, -2); droost(26, kDun2 + 3.3f, -7);
    droost(37, kDun3 + 3.6f, 13); droost(32, kDun3 + 3.6f, 16); droost(42, kDun3 + 3.6f, 10);
}

std::vector<uint8_t> serializeLights(const WorldInfo& info) {
    std::vector<uint8_t> out(info.lights.size() * sizeof(LightSource));
    if (!out.empty()) memcpy(out.data(), info.lights.data(), out.size());
    return out;
}
void deserializeLights(const std::vector<uint8_t>& data, WorldInfo& info) {
    info.lights.resize(data.size() / sizeof(LightSource));
    if (!info.lights.empty()) memcpy(info.lights.data(), data.data(), info.lights.size() * sizeof(LightSource));
}

} // namespace worldgen
