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
// Layout (meters). World is 76.8 x 32 x 76.8 m.
// ---------------------------------------------------------------------------
const vec2 kHillCenter(54.f, 62.f);
const vec2 kSpawn(16.f, 12.f);
const vec3 kEntrance(54.f, 13.2f, 43.f);

// Path from spawn to cave mouth (xz, meters).
const vec2 kPath[] = { {16, 12}, {22, 18}, {30, 22}, {38, 27}, {46, 31}, {52, 35}, {54, 39}, {54, 44} };

float distToPath(vec2 p) {
    float best = 1e9f;
    for (size_t i = 0; i + 1 < sizeof(kPath) / sizeof(kPath[0]); ++i) {
        vec2 a = kPath[i], b = kPath[i + 1];
        vec2 ab = b - a;
        float t = clamp(dot(p - a, ab) / dot(ab, ab), 0.f, 1.f);
        best = std::min(best, length(p - (a + ab * t)));
    }
    return best;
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
enum PrimType { P_LEAVES, P_CONE, P_TRUNK, P_ROCK, P_LOG, P_MUSHROOM, P_SPIKE, P_CRYSTAL, P_TORCH, P_GLOWSHROOM, P_BUSH, P_FERN, P_BONE, P_SKULL };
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
        default: p.bmin = min(p.a, p.b) - vec3(r + 3); p.bmax = max(p.a, p.b) + vec3(r + 3); break;
    }
}
void addPrim(PrimType t, vec3 a, vec3 b, float ra, float rb, uint8_t mat, uint8_t mat2, uint32_t seed) {
    Prim p{ t, a, b, ra, rb, mat, mat2, seed };
    finishPrim(p);
    gPrims.push_back(p);
}

inline float segT(vec3 p, vec3 a, vec3 b) { vec3 ab = b - a; return clamp(dot(p - a, ab) / std::max(dot(ab, ab), 1e-6f), 0.f, 1.f); }

uint8_t evalPrim(const Prim& pr, vec3 p, int ix, int iy, int iz) {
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
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Column data
// ---------------------------------------------------------------------------
enum Surf : uint8_t { S_GRASS, S_PATH, S_ROCK, S_LITTER, S_MOSSROCK };
struct Column {
    float h;          // voxels
    uint8_t surf;
    uint8_t blade;    // grass blade height in voxels (0 = none)
    uint8_t flower;   // flower material on blade tip (0 = none)
    uint8_t dry;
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
    if (c.surf == S_MOSSROCK) return d < 2.5f ? ((noise::hash3i(x, y, z, 3) & 7) == 0 ? Mat::Soil : Mat::Moss) : strata(x, y, z);
    uint32_t h = noise::hash3i(x, y, z, 77);
    if (d < 2.f) {
        switch (c.surf) {
            case S_PATH: {
                if ((h & 7) == 0) return Mat::Gravel;
                if ((h & 63) == 1) return Mat::Pebble;
                // darker, damp earth in the wheel ruts and hollows
                return perlin2(x * 0.06f, z * 0.06f) > 0.28f ? Mat::Clay : Mat::Path;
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

// Generates one brick. Returns true if any voxel is non-air. out[512].
void genBrick(const Gen& g, ivec3 bo, const std::vector<int>& prims, const std::vector<int>& caves, uint8_t* out) {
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
                if (c.flower && k >= c.blade - 2) m = c.flower;
                else {
                    float f = (float)k / c.blade;
                    m = f < 0.25f ? Mat::Grass0 : (f < 0.5f ? Mat::Grass1 : (f < 0.8f ? Mat::Grass2 : Mat::Grass3));
                    if (c.dry && f > 0.4f) m = Mat::GrassDry;
                }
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
            if (nl) {
                vec3 p(wx + 0.5f, wy + 0.5f, wz + 0.5f);
                for (int i = 0; i < nl; ++i) {
                    uint8_t pm = evalPrim(gPrims[local[i]], p, wx, wy, wz);
                    if (pm) m = pm;
                }
            }
            out[x + y * 8 + z * 64] = m;
        }
    }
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
                Column c{ h * VPM, S_GRASS, 0, 0, 0 };
                // slope from neighbors
                float hx = terrainHeight(mx + 0.25f, mz) - terrainHeight(mx - 0.25f, mz);
                float hz = terrainHeight(mx, mz + 0.25f) - terrainHeight(mx, mz - 0.25f);
                float slope = std::sqrt(hx * hx + hz * hz) / 0.5f;
                float dp = distToPath(vec2(mx, mz));
                float entr = length(vec2(mx, mz) - vec2(kEntrance.x, kEntrance.z));
                if (slope > 0.9f || (hill > 0.35f && slope > 0.55f)) c.surf = S_ROCK;
                else if (hill > 0.3f) c.surf = fbm2(mx * 0.25f, mz * 0.25f, 3) > 0.05f ? S_MOSSROCK : S_ROCK;
                else if (dp < 1.1f + 0.3f * perlin2(mx * 0.5f, mz * 0.5f)) c.surf = S_PATH;
                else if (fbm2(mx * 0.08f, mz * 0.08f, 2) > 0.18f) c.surf = S_LITTER;
                if (c.surf == S_GRASS || (c.surf == S_LITTER && noise::hash2f(x, z, 5) < 0.25f)) {
                    float clump = fbm2(mx * 0.18f, mz * 0.18f, 3);
                    float dens = clamp(0.30f + 0.9f * clump, 0.03f, 0.8f);
                    if (dp < 1.8f) dens *= 0.3f;
                    if (entr < 3.0f) dens = 0;
                    uint32_t hh = noise::hash2i(x, z, 11);
                    if (noise::hashToFloat(hh) < dens) {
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

void generateCells(Gen& g, int threads) {
    VoxelWorld& w = *g.world;
    ivec3 cd = w.cdim;
    int total = cd.x * cd.y * cd.z;
    std::atomic<int> next{0}, done{0};
    auto work = [&]() {
        std::vector<uint8_t> brickBuf(512);
        uint32_t page[512];
        std::vector<uint8_t> local;   // bricks generated for this cell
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
                local.clear();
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
                        genBrick(g, bo, primNear ? prims : kNone, caveNear ? caves : kNone, brickBuf.data());
                        uint8_t first = brickBuf[0];
                        bool uniform = true;
                        for (int i = 1; i < 512; ++i) if (brickBuf[i] != first) { uniform = false; break; }
                        if (uniform) entry = first ? (SOLID_BIT | first) : 0;
                        else {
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
            else if (b) { f = true; const uint8_t* p = &w.bricks[(size_t)b * 512]; for (int i = 0; i < 512; ++i) if (!p[i]) { f = false; break; } }
        }
        full[fidx(x, y, z)] = f;
    });
    auto isFull = [&](int x, int y, int z) {
        if (x < 0 || y < 0 || z < 0 || x >= bd.x || y >= bd.y || z >= bd.z) return true;
        return full[fidx(x, y, z)] != 0;
    };
    std::vector<uint8_t> nb(512, 0);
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
            nb.insert(nb.end(), w.bricks.begin() + (size_t)b * 512, w.bricks.begin() + (size_t)b * 512 + 512);
            b = ni;
        }
    });
    w.bricks.swap(nb);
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
        if (!m) continue;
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
    for (const Prim& p : deco) stamp(w, p, p.type == P_CRYSTAL);
    printf("  cave decoration: %d stalactites/mites, %d crystal clusters, %d torches\n", stal, cry, torches);
}

float groundAt(const VoxelWorld& w, float x, float z, float fromY) {
    RayHit h = w.raycast(vec3(x, fromY, z), vec3(0, -1, 0), fromY + 1.f);
    return h.hit ? h.pos.y : fromY;
}

} // namespace

namespace worldgen {

glm::ivec3 demoWorldSize() { return ivec3(3072, 1280, 3072); }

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
}

void fillSpawns(const VoxelWorld& w, WorldInfo& info) {
    auto at = [&](float x, float z, float fromY) { return vec3(x, groundAt(w, x, z, fromY) + 0.05f, z); };
    info.spawn = at(kSpawn.x, kSpawn.y, 31.f);
    info.caveEntrance = at(kEntrance.x, kEntrance.z, 20.f);
    info.goblinSpawns = { at(28, 26, 31), at(31, 20, 31), at(40, 22, 31), at(44, 33, 31), at(22, 32, 31),
                          at(52, 50, 12.5f), at(40, 62, 10.5f), at(28, 44, 8.f), at(21, 39, 8.f) };
    info.archerSpawns = { at(48, 38, 31), at(59, 39, 31), at(45, 59, 10.5f), at(60, 64, 10.f) };
    info.trollSpawns = { at(24, 43, 8.f) };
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
