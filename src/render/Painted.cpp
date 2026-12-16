#include "render/Painted.h"
#include "render/Renderer.h"
#include "world/Materials.h"
#include "world/VoxelWorld.h"
#include "render/VoxelModel.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <GLFW/glfw3.h>
#ifdef __APPLE__
#include <pthread.h>
#include <pthread/qos.h>
#endif
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

using namespace glm;

// ------------------------------------------------------------------------------------------------
// small helpers
// ------------------------------------------------------------------------------------------------
static inline uint32_t hashU(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
static inline uint32_t hash3(int x, int y, int z, uint32_t salt = 0) {
    return hashU((uint32_t)x * 73856093U ^ hashU((uint32_t)y * 19349663U ^ hashU((uint32_t)z * 83492791U + salt)));
}
static inline float h01(uint32_t h) { return (float)(h & 0xFFFFFF) / 16777216.f; }
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed * 2654435761U + 12345U) {}
    float f() { s = hashU(s + 0x9e3779b9U); return h01(s); }
    float range(float a, float b) { return a + (b - a) * f(); }
};
static uint8_t toSrgb8(float v) { v = clamp(v, 0.f, 1.f); v = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.f / 2.4f) - 0.055f; return (uint8_t)(v * 255.f + 0.5f); }

// ------------------------------------------------------------------------------------------------
// how each material is painted
// ------------------------------------------------------------------------------------------------
enum { K_PLAIN = 0, K_FLOOR = 1, K_BARK = 2, K_ROCK = 3, K_WATER = 4, K_PATH = 5, K_CROWN = 6, K_GRASS = 7, K_FIGURE = 8, K_METAL = 9, K_SKIN = 10, K_CLOTH = 11 };
enum { C_SOLID = 0, C_COVER = 1, C_CANOPY = 2, C_SKIP = 3 };
// spray: which leaf tile a crown of this material is painted with. plant: how a ground plant is drawn.
enum { T_LEAF_A = 0, T_LEAF_B = 1, T_TUFT = 2, T_BLOOM = 3, T_NEEDLE = 4, T_FERN = 5, T_REED = 6, T_HEATHER = 7, T_IVY = 8, T_BLOSSOM = 9, T_TUFT_B = 10 };
enum { PL_GRASS = 0, PL_FERN = 1, PL_REED = 2, PL_HEATHER = 3, PL_NONE = 4 };
struct Paint { vec3 col; uint8_t kind, cls; bool wood, flower; uint8_t spray = T_LEAF_A, plant = PL_GRASS; float glow = 0; };

static const Paint* paintTable() {
    static Paint t[256];
    static bool done = false;
    if (done) return t;
    const auto& mats = materials();
    for (int i = 0; i < 256; ++i) {
        vec3 a = mats[i].albedo + mats[i].emissive * 0.25f;       // every material keeps its own colour
        t[i] = { a, K_PLAIN, (uint8_t)((mats[i].flags & MF_FOLIAGE) ? C_SKIP : C_SOLID), false, false };
        // what gives off light (crystals, fungi, flames, lava, lit windows) is painted with its own glow, so it shows in the dark
        float e = std::max(mats[i].emissive.r, std::max(mats[i].emissive.g, mats[i].emissive.b));
        if (e > 0) t[i].glow = clamp(e / 5.f, 0.08f, 1.f);
    }
    auto set = [&](std::initializer_list<int> ids, int kind, int cls) { for (int i : ids) { t[i].kind = (uint8_t)kind; t[i].cls = (uint8_t)cls; } };
    using namespace Mat;
    set({ Dirt, DirtDark, Soil, Litter, Moss, LeafLitter, Mud, Peat }, K_FLOOR, C_SOLID);
    set({ Path, Gravel, Sand, Pebble, Clay, Cobble, CobbleDark }, K_PATH, C_SOLID);
    set({ Bark, BarkDark, Birch, BirchMark }, K_BARK, C_SOLID);
    for (int i : { Bark, BarkDark, Birch, BirchMark, Wood, WoodRing, Plank, PlankDark, TorchWood, Timber, TimberLight }) t[i].wood = true;
    set({ Stone, StoneDark, StoneLight, CaveRock, CaveRockDark, CaveWet, Limestone, LimestoneDark, StandingStone, StandingStoneDark, Basalt, BasaltDark }, K_ROCK, C_SOLID);
    for (int i = Water0; i <= Water7; ++i) { t[i].kind = K_WATER; t[i].cls = C_SOLID; }
    set({ Grass0, Grass1, Grass2, Grass3, GrassDry, FlowerRed, FlowerYellow, FlowerBlue, FlowerWhite, Fern, FernLight, Reed, ReedHead,
          LilyPad, LilyFlower, Heather, HeatherDark, MarshGrass }, K_PLAIN, C_COVER);
    for (int i : { FlowerRed, FlowerYellow, FlowerBlue, FlowerWhite, LilyFlower, Heather }) t[i].flower = true;
    set({ MushCap, MushStem, MushSpot, GlowShroom, Hay, HayDark }, K_PLAIN, C_SOLID);
    set({ Leaf0, Leaf1, Leaf2, LeafAutumn, Needle0, Needle1, Blossom, Ivy, Fruit }, K_CROWN, C_CANOPY);
    for (int i : { Needle0, Needle1 }) t[i].spray = T_NEEDLE;
    t[Ivy].spray = T_IVY; t[Blossom].spray = T_BLOSSOM;
    for (int i : { Fern, FernLight }) t[i].plant = PL_FERN;
    for (int i : { Reed, ReedHead, MarshGrass }) t[i].plant = PL_REED;
    for (int i : { Heather, HeatherDark }) t[i].plant = PL_HEATHER;
    t[LilyPad].plant = PL_NONE;
    t[Heather].flower = false;       // heather is a low bush with its bloom painted into the sprig
    done = true;
    return t;
}

// ------------------------------------------------------------------------------------------------
// meshing
// ------------------------------------------------------------------------------------------------
struct PVert { float x, y, z; int8_t nx, ny, nz, ao; uint8_t r, g, b, kind; };                 // 20 bytes
struct CVert { float x, y, z; int8_t nx, ny, nz, sway; uint8_t r, g, b, a; uint16_t u, v; };   // 24 bytes
struct MeshOut { std::vector<PVert> v; std::vector<uint32_t> idx; std::vector<CVert> cv; std::vector<uint32_t> cidx; vec3 mn{1e9f}, mx{-1e9f}; };

namespace {
constexpr int PAD = 4, NCORE = 32, G = NCORE + 2 * PAD, G1 = G + 1;
inline int ci(int x, int y, int z) { return x + G * (y + G * z); }
inline int vi(int x, int y, int z) { return x + G1 * (y + G1 * z); }

struct Scratch {
    std::vector<uint8_t> occ, fol, folMat;       // per cell: solid material (0 = open), foliage class, its material
    std::vector<float> dens, blur, tmp, can;     // solid fraction, the same blurred, scratch, canopy fraction
    std::vector<int> vid;
    std::vector<vec3> pos, acc; std::vector<float> cnt; std::vector<ivec3> corner;
    struct Quad { int v[4]; uint8_t mat; bool emit; };
    std::vector<Quad> quads;
    std::vector<int> remap;
    Scratch() : occ(G * G * G), fol(G * G * G), folMat(G * G * G), dens(G * G * G), blur(G * G * G), tmp(G * G * G), can(G * G * G), vid(G1 * G1 * G1) {}
};

// state of one brick of the world: 0 open, 1 one material, 2 voxel data
inline int brickState(const VoxelWorld& w, int bx, int by, int bz, uint8_t& mat, const uint8_t*& data) {
    if (by < 0) { mat = Mat::Stone; return 1; }      // under the world is rock, not a floor to draw
    if (bx < 0 || by < 0 || bz < 0 || bx >= w.dim.x / 8 || by >= w.dim.y / 8 || bz >= w.dim.z / 8) return 0;
    uint32_t c = w.coarse[w.coarseIndex(bx >> 3, by >> 3, bz >> 3)];
    if (entryEmpty(c)) return 0;
    if (c & SOLID_BIT) { mat = (uint8_t)(c & 0xFF); return 1; }
    uint32_t b = w.pages[(size_t)c * 512 + VoxelWorld::localIndex(bx & 7, by & 7, bz & 7)];
    if (entryEmpty(b)) return 0;
    if (b & SOLID_BIT) { mat = (uint8_t)(b & 0xFF); return 1; }
    data = &w.bricks[(size_t)b * 512];
    return 2;
}

inline void putCell(Scratch& S, int idx, const Paint* P, const int* tally, int nTally, const uint8_t* mats, int total, bool crownsSolid) {
    // tally: counts for each distinct material in mats[0..nTally)
    int solid = 0, bestSolid = 0, cover = 0, bestCover = 0, canopy = 0, bestCan = 0; uint8_t ms = 0, mc = 0, mk = 0; bool wood = false;
    for (int i = 0; i < nTally; ++i) {
        const Paint& p = P[mats[i]];
        if (p.cls == C_SOLID) { solid += tally[i]; if (tally[i] > bestSolid) { bestSolid = tally[i]; ms = mats[i]; } wood |= p.wood; }
        else if (p.cls == C_COVER) { cover += tally[i]; if (tally[i] > bestCover) { bestCover = tally[i]; mc = mats[i]; } }
        else if (p.cls == C_CANOPY) { canopy += tally[i]; if (tally[i] > bestCan) { bestCan = tally[i]; mk = mats[i]; } }
    }
    if (crownsSolid && canopy * 3 >= total && solid * 2 < total) { solid += canopy; ms = solid == canopy ? mk : ms; if (!ms) ms = mk; canopy = 0; }
    float frac = (float)solid / (float)total;
    S.dens[idx] = frac;
    // thin wood (branches, posts) survives; everything else needs half the cell
    bool on = wood ? solid * 4 >= total : solid * 2 >= total;
    S.occ[idx] = on ? ms : 0;
    if (canopy) { S.fol[idx] = C_CANOPY; S.folMat[idx] = mk; S.can[idx] = (float)canopy / (float)total; }
    else if (cover) { S.fol[idx] = C_COVER; S.folMat[idx] = mc; }
}

// Fills the scratch grids for a chunk. s = voxels per cell (2 near, 8 far); o = first core cell (in cells).
bool sampleChunk(const VoxelWorld& w, Scratch& S, int s, ivec3 o, bool crownsSolid) {
    const Paint* P = paintTable();
    std::fill(S.occ.begin(), S.occ.end(), 0); std::fill(S.fol.begin(), S.fol.end(), 0); std::fill(S.folMat.begin(), S.folMat.end(), 0);
    std::fill(S.dens.begin(), S.dens.end(), 0.f); std::fill(S.can.begin(), S.can.end(), 0.f);
    bool any = false, anyOpen = false;
    ivec3 c0 = o - ivec3(PAD);                       // first cell of the padded grid
    if (s == 8) {
        for (int z = 0; z < G; ++z) for (int y = 0; y < G; ++y) for (int x = 0; x < G; ++x) {
            uint8_t m = 0; const uint8_t* d = nullptr;
            int st = brickState(w, c0.x + x, c0.y + y, c0.z + z, m, d);
            int idx = ci(x, y, z);
            if (st == 0) { anyOpen = true; continue; }
            if (st == 1) { int one = 512; putCell(S, idx, P, &one, 1, &m, 512, crownsSolid); }
            else {
                int hist[256] = {0}; uint8_t ms[32]; int tl[32]; int n = 0;
                for (int i = 0; i < 512; ++i) hist[d[i]]++;
                for (int i = 1; i < 256 && n < 32; ++i) if (hist[i]) { ms[n] = (uint8_t)i; tl[n] = hist[i]; ++n; }
                putCell(S, idx, P, tl, n, ms, 512, crownsSolid);
            }
            if (S.occ[idx]) any = true; else anyOpen = true;
        }
    } else {
        // the padded grid starts on a brick boundary: walk bricks, four cells across each
        ivec3 b0 = c0 * 2 / 8;                       // c0 * 2 is a multiple of 8 (and may be negative only as a whole brick)
        if (c0.x < 0) b0.x = (c0.x * 2 - 7) / 8; if (c0.y < 0) b0.y = (c0.y * 2 - 7) / 8; if (c0.z < 0) b0.z = (c0.z * 2 - 7) / 8;
        const int NB = G / 4;
        for (int bz = 0; bz < NB; ++bz) for (int by = 0; by < NB; ++by) for (int bx = 0; bx < NB; ++bx) {
            uint8_t m = 0; const uint8_t* d = nullptr;
            int st = brickState(w, b0.x + bx, b0.y + by, b0.z + bz, m, d);
            if (st == 0) { anyOpen = true; continue; }
            for (int cz = 0; cz < 4; ++cz) for (int cy = 0; cy < 4; ++cy) for (int cx = 0; cx < 4; ++cx) {
                int idx = ci(bx * 4 + cx, by * 4 + cy, bz * 4 + cz);
                if (st == 1) { int eight = 8; putCell(S, idx, P, &eight, 1, &m, 8, crownsSolid); }
                else {
                    uint8_t ms[8]; int tl[8]; int n = 0;
                    for (int k = 0; k < 8; ++k) {
                        uint8_t v = d[VoxelWorld::localIndex(cx * 2 + (k & 1), cy * 2 + ((k >> 1) & 1), cz * 2 + (k >> 2))];
                        if (!v) continue;
                        int j = 0; for (; j < n; ++j) if (ms[j] == v) break;
                        if (j == n) { ms[n] = v; tl[n] = 0; ++n; }
                        tl[j]++;
                    }
                    if (n) putCell(S, idx, P, tl, n, ms, 8, crownsSolid);
                }
                if (S.occ[idx]) any = true; else anyOpen = true;
            }
        }
    }
    return any || anyOpen;
}

void boxBlur(std::vector<float>& a, std::vector<float>& t) {
    for (int pass = 0; pass < 2; ++pass) {
        for (int z = 0; z < G; ++z) for (int y = 0; y < G; ++y) for (int x = 0; x < G; ++x)
            t[ci(x, y, z)] = (a[ci(std::max(x - 1, 0), y, z)] + a[ci(x, y, z)] + a[ci(std::min(x + 1, G - 1), y, z)]) * (1.f / 3.f);
        for (int z = 0; z < G; ++z) for (int y = 0; y < G; ++y) for (int x = 0; x < G; ++x)
            a[ci(x, y, z)] = (t[ci(x, std::max(y - 1, 0), z)] + t[ci(x, y, z)] + t[ci(x, std::min(y + 1, G - 1), z)]) * (1.f / 3.f);
        for (int z = 0; z < G; ++z) for (int y = 0; y < G; ++y) for (int x = 0; x < G; ++x)
            t[ci(x, y, z)] = (a[ci(x, y, std::max(z - 1, 0))] + a[ci(x, y, z)] + a[ci(x, y, std::min(z + 1, G - 1))]) * (1.f / 3.f);
        a.swap(t);
    }
}
inline float triSample(const std::vector<float>& a, vec3 p) {     // p in cells; values sit at cell centres
    p -= 0.5f; p = clamp(p, vec3(0), vec3((float)G - 1.001f));
    ivec3 i(p); vec3 f = p - vec3(i);
    auto at = [&](int x, int y, int z) { return a[ci(i.x + x, i.y + y, i.z + z)]; };
    float x00 = mix(at(0, 0, 0), at(1, 0, 0), f.x), x10 = mix(at(0, 1, 0), at(1, 1, 0), f.x);
    float x01 = mix(at(0, 0, 1), at(1, 0, 1), f.x), x11 = mix(at(0, 1, 1), at(1, 1, 1), f.x);
    return mix(mix(x00, x10, f.y), mix(x01, x11, f.y), f.z);
}

void addCard(MeshOut& out, vec3 c, vec3 ax, vec3 ay, vec3 n, vec3 col, int tile, float swayBottom, float swayTop, float deep = 1.f) {
    uint32_t base = (uint32_t)out.cv.size();
    const float tu = (float)(tile & 3) * 0.25f, tv = (float)(tile >> 2) * 0.25f;
    for (int k = 0; k < 4; ++k) {
        float u = (k == 1 || k == 2) ? 1.f : 0.f, v = (k >= 2) ? 1.f : 0.f;
        vec3 p = c + ax * (u - 0.5f) + ay * (v - 0.5f);
        CVert cv;
        cv.x = p.x; cv.y = p.y; cv.z = p.z;
        cv.nx = (int8_t)(n.x * 127); cv.ny = (int8_t)(n.y * 127); cv.nz = (int8_t)(n.z * 127);
        cv.sway = (int8_t)(mix(swayBottom, swayTop, v) * 127);
        cv.r = toSrgb8(col.r); cv.g = toSrgb8(col.g); cv.b = toSrgb8(col.b); cv.a = (uint8_t)(clamp(deep, 0.f, 1.f) * 255.f);
        cv.u = (uint16_t)((tu + u * 0.25f) * 65535.f); cv.v = (uint16_t)((tv + (1.f - v) * 0.25f) * 65535.f);
        out.cv.push_back(cv);
        out.mn = min(out.mn, p); out.mx = max(out.mx, p);
    }
    for (uint32_t i : { 0u, 1u, 2u, 0u, 2u, 3u }) out.cidx.push_back(base + i);
}
vec3 randUnit(Rng& r) {
    float z = r.range(-1, 1), a = r.range(0, 6.2831853f), q = std::sqrt(std::max(0.f, 1 - z * z));
    return vec3(q * std::cos(a), z, q * std::sin(a));
}
vec3 leafTint(vec3 base, Rng& r) {
    // each spray a little lighter or darker than its tree's own colour, as the voxels vary
    return base * r.range(0.72f, 1.3f);
}

// Meshes what the scratch grids hold. s = voxels per cell, o = first core cell (world cells); positions come out
// in meters relative to `shift` (zero for land, the pivot for a falling body).
void meshSampled(Scratch& S, int s, ivec3 o, bool nearRing, vec3 shift, MeshOut& out) {
    const Paint* P = paintTable();
    const float cell = s * VOXEL_SIZE;
    const vec3 origin = vec3(o - ivec3(PAD)) * cell - shift;       // meters of grid corner (0,0,0)

    // ---- surface nets on the solid cells ----
    std::fill(S.vid.begin(), S.vid.end(), -1);
    S.pos.clear(); S.corner.clear(); S.quads.clear();
    auto vertexAt = [&](int x, int y, int z) {
        int& id = S.vid[vi(x, y, z)];
        if (id < 0) { id = (int)S.pos.size(); S.pos.push_back(vec3(x, y, z)); S.corner.push_back(ivec3(x, y, z)); }
        return id;
    };
    auto core = [&](int x, int y, int z) { return x >= PAD && x < PAD + NCORE && y >= PAD && y < PAD + NCORE && z >= PAD && z < PAD + NCORE; };
    bool anyEmit = false;
    for (int z = 1; z < G - 1; ++z) for (int y = 1; y < G - 1; ++y) for (int x = 0; x < G - 1; ++x) {
        // x faces between (x,y,z) and (x+1,y,z); the same loop turned serves y and z
        for (int axis = 0; axis < 3; ++axis) {
            ivec3 a = axis == 0 ? ivec3(x, y, z) : axis == 1 ? ivec3(y, x, z) : ivec3(y, z, x);
            ivec3 d = axis == 0 ? ivec3(1, 0, 0) : axis == 1 ? ivec3(0, 1, 0) : ivec3(0, 0, 1);
            ivec3 b = a + d;
            uint8_t ma = S.occ[ci(a.x, a.y, a.z)], mb = S.occ[ci(b.x, b.y, b.z)];
            if ((ma != 0) == (mb != 0)) continue;
            ivec3 u = axis == 0 ? ivec3(0, 1, 0) : axis == 1 ? ivec3(0, 0, 1) : ivec3(1, 0, 0);
            ivec3 v = axis == 0 ? ivec3(0, 0, 1) : axis == 1 ? ivec3(1, 0, 0) : ivec3(0, 1, 0);
            ivec3 c = b;      // lowest corner of the shared face
            Scratch::Quad q;
            ivec3 k0 = c, k1 = c + u, k2 = c + u + v, k3 = c + v;
            q.v[0] = vertexAt(k0.x, k0.y, k0.z); q.v[1] = vertexAt(k1.x, k1.y, k1.z); q.v[2] = vertexAt(k2.x, k2.y, k2.z); q.v[3] = vertexAt(k3.x, k3.y, k3.z);
            if (!ma) std::swap(q.v[1], q.v[3]);
            ivec3 solidCell = ma ? a : b;
            q.mat = ma ? ma : mb;
            q.emit = core(solidCell.x, solidCell.y, solidCell.z);
            anyEmit |= q.emit;
            S.quads.push_back(q);
        }
    }
    if (anyEmit) {
        // relax: every vertex moves to the mean of its neighbours but stays near its own corner
        size_t nv = S.pos.size();
        S.acc.resize(nv); S.cnt.resize(nv);
        for (int it = 0; it < 3; ++it) {
            std::fill(S.acc.begin(), S.acc.end(), vec3(0)); std::fill(S.cnt.begin(), S.cnt.end(), 0.f);
            for (const auto& q : S.quads) for (int k = 0; k < 4; ++k) {
                int a = q.v[k], b = q.v[(k + 1) & 3];
                S.acc[a] += S.pos[b]; S.cnt[a] += 1; S.acc[b] += S.pos[a]; S.cnt[b] += 1;
            }
            for (size_t i = 0; i < nv; ++i) if (S.cnt[i] > 0) {
                vec3 t = S.acc[i] / S.cnt[i], c = vec3(S.corner[i]);
                S.pos[i] = clamp(t, c - 0.6f, c + 0.6f);
            }
        }
        S.blur = S.dens;
        boxBlur(S.blur, S.tmp);
        S.remap.assign(nv, -1);
        auto emitVertex = [&](int id) {
            if (S.remap[id] >= 0) return (uint32_t)S.remap[id];
            vec3 p = S.pos[id]; ivec3 c = S.corner[id];
            // normal: away from where the blurred solid is
            const float e = 0.75f;
            vec3 g(triSample(S.blur, p + vec3(e, 0, 0)) - triSample(S.blur, p - vec3(e, 0, 0)),
                   triSample(S.blur, p + vec3(0, e, 0)) - triSample(S.blur, p - vec3(0, e, 0)),
                   triSample(S.blur, p + vec3(0, 0, e)) - triSample(S.blur, p - vec3(0, 0, e)));
            float gl = length(g);
            vec3 n = gl > 1e-4f ? -g / gl : vec3(0, 1, 0);
            float near1 = triSample(S.blur, p + n * 1.7f), near2 = triSample(S.blur, p + n * 3.2f);
            float ao = 1.f - smoothstep(0.04f, 0.5f, near1 * 0.6f + near2 * 0.6f);
            // colour: the solid cells that meet at this corner
            vec3 col(0); float wsum = 0, glow = 0; int kind = -1; static const int prio[8] = { 2, 3, 6, 5, 0, 4, 1, 0 };   // by kind: bark wins, then rock...
            for (int k = 0; k < 8; ++k) {
                uint8_t m = S.occ[ci(c.x - 1 + (k & 1), c.y - 1 + ((k >> 1) & 1), c.z - 1 + (k >> 2))];
                if (!m) continue;
                col += P[m].col; wsum += 1; glow = std::max(glow, P[m].glow);
                if (kind < 0 || prio[P[m].kind] > prio[kind]) kind = P[m].kind;
            }
            col = wsum > 0 ? col / wsum : vec3(0.5f);
            if (kind < 0) kind = 0;
            if (kind == K_FLOOR || kind == K_PLAIN || kind == K_PATH) {
                // where grass or flowers stand on it, the ground is painted in the grass's colour
                vec3 g(0); float gn = 0;
                for (int k = 0; k < 8; ++k) {
                    int idx = ci(c.x - 1 + (k & 1), c.y - 1 + ((k >> 1) & 1), c.z - 1 + (k >> 2));
                    if (S.fol[idx] == C_COVER && !P[S.folMat[idx]].flower) { g += P[S.folMat[idx]].col; gn += 1; }
                }
                if (gn > 0) { col = g / gn; kind = K_GRASS; }
            }
            vec3 wp = origin + p * cell;
            PVert pv;
            pv.x = wp.x; pv.y = wp.y; pv.z = wp.z;
            pv.nx = (int8_t)(n.x * 127); pv.ny = (int8_t)(n.y * 127); pv.nz = (int8_t)(n.z * 127); // 0..63: how open the place is; 64..127: a material that glows, and how strongly (see painted.frag)
            pv.ao = (int8_t)(glow > 0 ? 64 + (int)(glow * 63.f) : (int)(clamp(ao, 0.f, 1.f) * 63.f));
            pv.r = toSrgb8(col.r); pv.g = toSrgb8(col.g); pv.b = toSrgb8(col.b); pv.kind = (uint8_t)kind;
            out.mn = min(out.mn, wp); out.mx = max(out.mx, wp);
            S.remap[id] = (int)out.v.size();
            out.v.push_back(pv);
            return (uint32_t)S.remap[id];
        };
        for (const auto& q : S.quads) {
            if (!q.emit) continue;
            uint32_t a = emitVertex(q.v[0]), b = emitVertex(q.v[1]), c = emitVertex(q.v[2]), d = emitVertex(q.v[3]);
            vec3 pa = S.pos[q.v[0]], pb = S.pos[q.v[1]], pc = S.pos[q.v[2]], pd = S.pos[q.v[3]];
            if (dot(pa - pc, pa - pc) <= dot(pb - pd, pb - pd)) { for (uint32_t i : { a, b, c, a, c, d }) out.idx.push_back(i); }
            else { for (uint32_t i : { a, b, d, b, c, d }) out.idx.push_back(i); }
        }
    }
    if (!nearRing) return;

    // ---- crowns: leaf cards on blocks of 8 cells (40 cm) ----
    for (int bz = 0; bz < NCORE / 8; ++bz) for (int by = 0; by < NCORE / 8; ++by) for (int bx = 0; bx < NCORE / 8; ++bx) {
        int x0 = PAD + bx * 8, y0 = PAD + by * 8, z0 = PAD + bz * 8;
        float sum = 0; vec3 cen(0); int votes[4] = {0}; uint8_t vm[4] = {0};
        for (int z = 0; z < 8; ++z) for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
            int idx = ci(x0 + x, y0 + y, z0 + z);
            float c = S.can[idx];
            if (c <= 0) continue;
            sum += c; cen += vec3(x + 0.5f, y + 0.5f, z + 0.5f) * c;
            uint8_t m = S.folMat[idx];
            for (int k = 0; k < 4; ++k) { if (vm[k] == m || !vm[k]) { vm[k] = m; votes[k]++; break; } }
        }
        if (sum < 10.f) continue;
        cen /= sum;
        uint8_t mat = vm[0]; for (int k = 1; k < 4; ++k) if (votes[k] > votes[0]) { votes[0] = votes[k]; mat = vm[k]; }
        // which way is out: compare the leaves on either side over a wider box (the padding makes it 16 cells)
        vec3 g(0); float wide = 0;
        for (int z = -4; z < 12; ++z) for (int y = -4; y < 12; ++y) for (int x = -4; x < 12; ++x) {
            float c = S.can[ci(x0 + x, y0 + y, z0 + z)];
            if (c <= 0) continue;
            wide += c; g += vec3(x < 4 ? -c : c, y < 4 ? -c : c, z < 4 ? -c : c);
        }
        float fill = wide / 4096.f;
        vec3 outw = length(g) > wide * 0.08f ? -normalize(g) : vec3(0, 1, 0);
        ivec3 wc = o + ivec3(bx * 8, by * 8, bz * 8);
        Rng r(hash3(wc.x, wc.y, wc.z, 77));
        bool inner = fill > 0.62f;
        int n = inner ? (r.f() < 0.3f ? 1 : 0) : (sum > 120.f ? 3 : 2);
        vec3 base = P[mat].col;
        for (int k = 0; k < n; ++k) {
            vec3 f = normalize(outw * 0.7f + randUnit(r));
            vec3 t = normalize(cross(f, std::abs(f.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0))), b2 = cross(f, t);
            float ang = r.range(0, 6.2831853f), size = r.range(0.55f, 0.95f);
            vec3 ax = (t * std::cos(ang) + b2 * std::sin(ang)) * size, ay = (b2 * std::cos(ang) - t * std::sin(ang)) * size;
            vec3 c = origin + (vec3(x0, y0, z0) + cen) * cell + outw * 0.08f + randUnit(r) * 0.12f;
            vec3 puff = normalize(outw * 0.8f + vec3(0, 0.55f, 0) + f * 0.15f);
            int tile = P[mat].spray == T_LEAF_A ? ((int)(r.f() * 2.f) & 1) : P[mat].spray;
            // a spray buried in its crown keeps to the crown's shade; the outer ones take the light
            float deep = clamp(1.25f - fill * 1.1f, 0.35f, 1.f) * (0.85f + 0.15f * r.f());
            addCard(out, c, ax, ay, puff, leafTint(base, r), tile, 0.7f, 0.7f, deep);
        }
    }
    // ---- grass tufts and flowers where they stand on solid ground ----
    for (int z = PAD; z < PAD + NCORE; ++z) for (int y = PAD; y < PAD + NCORE; ++y) for (int x = PAD; x < PAD + NCORE; ++x) {
        int idx = ci(x, y, z);
        if (S.occ[idx] || S.fol[idx] != C_COVER) continue;
        bool isFlower = paintTable()[S.folMat[idx]].flower;
        if (isFlower ? (S.fol[ci(x, y + 1, z)] == C_COVER && paintTable()[S.folMat[ci(x, y + 1, z)]].flower) : !S.occ[ci(x, y - 1, z)]) continue;
        ivec3 wc = o + ivec3(x - PAD, y - PAD, z - PAD);
        Rng r(hash3(wc.x, wc.y, wc.z, 5));
        float k = r.f();
        vec3 foot = origin + vec3(x + r.f(), (float)y, z + r.f()) * cell;
        const Paint& pm = P[S.folMat[idx]];
        // how tall the plant stands here, in cells
        int tall = 1; while (tall < 8 && y + tall < G && S.fol[ci(x, y + tall, z)] == C_COVER) ++tall;
        if (pm.flower) {
            if (k > 0.6f) continue;
            // a bloom: a small tilted card where the flower's voxels are
            float a = r.range(0, 6.2831853f), size = r.range(0.10f, 0.16f);
            vec3 ax(std::cos(a), r.range(-0.3f, 0.3f), std::sin(a)), ay(-std::sin(a), r.range(-0.3f, 0.3f), std::cos(a));
            addCard(out, foot + vec3(0, cell * r.range(0.3f, 0.9f), 0), ax * size, ay * size, vec3(0, 1, 0), pm.col * r.range(0.9f, 1.15f), T_BLOOM, 0.6f, 0.6f);
        } else if (pm.plant == PL_FERN) {
            if (k > 0.10f) continue;
            // a fern: three fans of fronds leaning out from one foot
            float a0 = r.range(0, 6.2831853f), size = std::max(0.45f, tall * cell * 2.2f) * r.range(0.9f, 1.3f);
            vec3 col = pm.col * r.range(1.0f, 1.45f);
            for (int c = 0; c < 3; ++c) {
                float a = a0 + c * 2.0944f;
                vec3 dir(std::cos(a), 0, std::sin(a)), side(-dir.z, 0, dir.x);
                vec3 up = normalize(vec3(0, 1, 0) + dir * 0.75f);
                addCard(out, foot + up * (size * 0.36f) - vec3(0, 0.03f, 0), side * size, up * (size * 0.8f), normalize(vec3(0, 1, 0) + dir * 0.4f), col, T_FERN, 0.f, 0.8f);
            }
        } else if (pm.plant == PL_REED) {
            if (k > 0.07f) continue;
            float a = r.range(0, 3.14159f), hgt = std::max(0.5f, tall * cell * r.range(1.15f, 1.5f)), wdt = hgt * r.range(0.45f, 0.7f);
            vec3 col = pm.col * r.range(1.0f, 1.5f);
            for (int c = 0; c < 2; ++c) {
                vec3 dir(std::cos(a + c * 1.5708f), 0, std::sin(a + c * 1.5708f));
                addCard(out, foot + vec3(0, hgt * 0.5f - 0.03f, 0), dir * wdt, vec3(0, hgt, 0), vec3(0, 1, 0), col, T_REED, 0.f, 1.f);
            }
        } else if (pm.plant == PL_HEATHER) {
            if (k > 0.075f) continue;
            float a = r.range(0, 3.14159f), hgt = std::max(0.22f, tall * cell * r.range(1.2f, 1.7f)), wdt = hgt * r.range(1.3f, 1.8f);
            vec3 col = pm.col * r.range(1.0f, 1.5f);
            for (int c = 0; c < 2; ++c) {
                vec3 dir(std::cos(a + c * 1.5708f), 0, std::sin(a + c * 1.5708f));
                addCard(out, foot + vec3(0, hgt * 0.5f - 0.02f, 0), dir * wdt, vec3(0, hgt, 0), vec3(0, 1, 0), col, T_HEATHER, 0.f, 0.5f);
            }
        } else if (pm.plant == PL_GRASS && k < 0.05f) {
            // a tuft: two crossed cards, tall and thin or low and broad
            bool broad = r.f() < 0.4f;
            float a = r.range(0, 3.14159f), hgt = std::max(0.16f, tall * cell * r.range(1.1f, 1.6f)) * (broad ? 0.8f : 1.f), wdt = hgt * r.range(1.0f, 1.5f) * (broad ? 1.5f : 1.f);
            vec3 col = pm.col * r.range(1.1f, 1.7f);
            for (int c = 0; c < 2; ++c) {
                vec3 dir(std::cos(a + c * 1.5708f), 0, std::sin(a + c * 1.5708f));
                addCard(out, foot + vec3(0, hgt * 0.5f - 0.02f, 0), dir * wdt, vec3(0, hgt, 0), vec3(0, 1, 0), col, broad ? T_TUFT_B : T_TUFT, 0.f, 1.f);
            }
        }
    }
}
}  // namespace

// ------------------------------------------------------------------------------------------------
// textures made in code: brush strokes and the leaf atlas
// ------------------------------------------------------------------------------------------------
static std::vector<uint8_t> makeBrush(int S) {
    std::vector<float> ch((size_t)S * S * 4, 0.5f);
    struct Layer { int n; float l0, l1, w0, w1, spread; };
    const Layer layers[4] = { { 4200, 36, 90, 5, 11, 0.45f }, { 1300, 80, 190, 24, 52, 3.2f }, { 9000, 16, 46, 1.5f, 3.2f, 0.35f }, { 1100, 90, 220, 28, 60, 3.2f } };
    for (int c = 0; c < 4; ++c) {
        Rng r(1000 + c * 31);
        for (int i = 0; i < layers[c].n; ++i) {
            const Layer& L = layers[c];
            float cx = r.f() * S, cy = r.f() * S, ang = (r.f() - 0.5f) * 2.f * L.spread, len = r.range(L.l0, L.l1) * 0.5f, wid = r.range(L.w0, L.w1) * 0.5f, val = r.f();
            float ca = std::cos(ang), sa = std::sin(ang);
            uint32_t seed = hashU(i * 7919 + c);
            int ext = (int)(len + wid) + 2;
            for (int dy = -ext; dy <= ext; ++dy) for (int dx = -ext; dx <= ext; ++dx) {
                float u = dx * ca + dy * sa, v = -dx * sa + dy * ca;
                if (std::abs(v) > wid) continue;
                int lane = (int)std::floor(v * 1.3f);
                float laneLen = len * (0.7f + 0.3f * h01(hashU(seed + lane * 13)));
                if (std::abs(u) > laneLen) continue;
                float a = smoothstep(wid, wid * 0.75f, std::abs(v)) * smoothstep(laneLen, laneLen * 0.85f, std::abs(u));
                float bristle = 0.86f + 0.28f * h01(hashU(seed * 3 + lane * 29));
                // paint thins toward the end of the stroke
                float load = mix(1.f, 0.82f, smoothstep(-laneLen, laneLen, u));
                int px = ((int)cx + dx) & (S - 1), py = ((int)cy + dy) & (S - 1);
                float& t = ch[((size_t)py * S + px) * 4 + c];
                t = mix(t, clamp(val * bristle * load, 0.f, 1.f), a * 0.9f);
            }
        }
        double m = 0, v2 = 0;
        for (size_t i = 0; i < (size_t)S * S; ++i) m += ch[i * 4 + c];
        m /= (double)S * S;
        for (size_t i = 0; i < (size_t)S * S; ++i) { double d = ch[i * 4 + c] - m; v2 += d * d; }
        float sd = (float)std::sqrt(v2 / ((double)S * S));
        for (size_t i = 0; i < (size_t)S * S; ++i) ch[i * 4 + c] = clamp(0.5f + (ch[i * 4 + c] - (float)m) / std::max(sd, 1e-3f) * 0.2f, 0.f, 1.f);
    }
    std::vector<uint8_t> out((size_t)S * S * 4);
    for (size_t i = 0; i < out.size(); ++i) out[i] = (uint8_t)(ch[i] * 255.f + 0.5f);
    return out;
}

// 4 x 4 tiles (see the T_ names): leaf sprays, grass tufts, a bloom, needles, fern, reeds, heather, ivy,
// blossom. Colour is a grey paint value the card tints with its material's own colour.
static std::vector<uint8_t> makeAtlas(int T) {
    const int S = T * 4;
    std::vector<uint8_t> px((size_t)S * S * 4);
    for (size_t i = 0; i < (size_t)S * S; ++i) { px[i * 4] = 215; px[i * 4 + 1] = 205; px[i * 4 + 2] = 190; px[i * 4 + 3] = 0; }
    auto put = [&](int tile, float x, float y, vec3 col, float a) {      // x, y in 0..1 of the tile
        int ix = (int)(x * T), iy = (int)(y * T);
        if (ix < 2 || iy < 2 || ix >= T - 2 || iy >= T - 2) return;
        size_t i = ((size_t)(iy + (tile >> 2) * T) * S + ix + (tile & 3) * T) * 4;
        float old = px[i + 3] / 255.f, na = std::max(old, a);
        for (int k = 0; k < 3; ++k) px[i + k] = (uint8_t)(clamp(mix(px[i + k] / 255.f, col[k], a), 0.f, 1.f) * 255.f);
        px[i + 3] = (uint8_t)(na * 255.f);
    };
    auto leaf = [&](int tile, vec2 c, float a, float b, float ang, float lum, vec3 hue, uint32_t seed) {
        float ca = std::cos(ang), sa = std::sin(ang);
        int ext = (int)(a * T) + 2;
        for (int dy = -ext; dy <= ext; ++dy) for (int dx = -ext; dx <= ext; ++dx) {
            float x = (float)dx / T, y = (float)dy / T;
            float u = (x * ca + y * sa) / a, v = (-x * sa + y * ca) / b;
            if (std::abs(u) >= 1) continue;
            float half = (1.f - u * u) * (0.75f + 0.25f * u);      // a little wider toward the stem, pointed at the tip
            float d = std::abs(v) / std::max(half, 1e-3f);
            if (d >= 1) continue;
            float edge = smoothstep(1.f, 0.82f, d);
            float vein = smoothstep(0.10f, 0.0f, std::abs(v)) * 0.22f;
            float streak = 0.9f + 0.2f * h01(hashU(seed + (int)std::floor(v * 5.f + u * 2.f) * 17));
            float l = lum * streak * (0.72f + 0.28f * edge) - vein;
            put(tile, c.x + x, c.y + y, hue * l, d > 0.9f ? (1.f - d) * 10.f : 1.f);
        }
    };
    // a stroke of the brush from p0 to p1, w0 wide at the start and w1 at the end
    auto stroke = [&](int tile, vec2 p0, vec2 p1, float w0, float w1, float lum) {
        int n = (int)(length(p1 - p0) * T * 2.f) + 2;
        for (int k = 0; k <= n; ++k) {
            float t = (float)k / n, wd = mix(w0, w1, t);
            vec2 c = mix(p0, p1, t);
            int ext = (int)(wd * T) + 1;
            for (int dy = -ext; dy <= ext; ++dy) for (int dx = -ext; dx <= ext; ++dx) {
                float x = (float)dx / T, y = (float)dy / T;
                if (x * x + y * y > wd * wd) continue;
                put(tile, c.x + x, c.y + y, vec3(lum), 1.f);
            }
        }
    };
    auto dab = [&](int tile, vec2 c, float rad, float lum) {
        int ext = (int)(rad * T) + 1;
        for (int dy = -ext; dy <= ext; ++dy) for (int dx = -ext; dx <= ext; ++dx) {
            float x = (float)dx / T, y = (float)dy / T, d = std::sqrt(x * x + y * y) / rad;
            if (d >= 1) continue;
            put(tile, c.x + x, c.y + y, vec3(lum * (0.8f + 0.2f * (1.f - d))), d > 0.85f ? (1.f - d) * 6.7f : 1.f);
        }
    };
    for (int tile = 0; tile < 2; ++tile) {
        Rng r(300 + tile);
        int n = tile == 0 ? 34 : 26;
        for (int i = 0; i < n; ++i) {
            float rad = std::sqrt(r.f()) * 0.36f, th = r.range(0, 6.2831853f);
            vec2 c(0.5f + rad * std::cos(th), 0.5f + rad * std::sin(th));
            float a = r.range(0.075f, 0.12f);
            vec3 hue(1.f, r.range(0.82f, 1.f), r.range(0.7f, 1.f));
            leaf(tile, c, a, a * r.range(0.42f, 0.6f), r.range(0, 6.2831853f), r.range(0.62f, 1.f), hue, hashU(i * 31 + tile));
        }
    }
    for (int tile : { (int)T_TUFT, (int)T_TUFT_B }) {   // grass tufts: blades fanning from the bottom centre (v = 1 is the ground)
        Rng r(555 + tile);
        bool broad = tile == T_TUFT_B;
        for (int i = 0; i < (broad ? 17 : 13); ++i) {
            float x0 = 0.5f + r.range(-0.06f, 0.06f) * (broad ? 2.5f : 1.f), lean = r.range(-0.36f, 0.36f) * (broad ? 1.25f : 1.f), curve = lean * r.range(0.2f, 0.9f), h = r.range(0.5f, 0.92f), w0 = r.range(0.012f, 0.022f), lum = r.range(0.6f, 1.f);
            for (int k = 0; k < 400; ++k) {
                float t = k / 400.f, cx = x0 + lean * t + curve * t * t, cy = 0.985f - h * t, wd = w0 * (1.f - t * 0.9f);
                for (float o = -wd; o <= wd; o += 0.4f / T) put(tile, cx + o, cy, vec3(mix(0.74f, 0.86f + 0.14f * lum, t)), 1.f);      // dark at the foot, where it sinks into the ground; light at the tip
            }
        }
    }
    {   // a bloom: five petals around a darker eye
        Rng r(99);
        for (int i = 0; i < 5; ++i) {
            float a = i * 1.2566f + 0.3f;
            leaf(T_BLOOM, vec2(0.5f + 0.2f * std::cos(a), 0.5f + 0.2f * std::sin(a)), 0.23f, 0.17f, a, r.range(0.85f, 1.f), vec3(1.f), 99 + i);
        }
        dab(T_BLOOM, vec2(0.5f), 0.09f, 0.45f);
    }
    {   // needles: twigs from the middle, each a comb of short strokes
        Rng r(404);
        for (int i = 0; i < 7; ++i) {
            float a = i * 0.8976f + r.range(-0.25f, 0.25f), len = r.range(0.28f, 0.42f);
            vec2 d(std::cos(a), std::sin(a)), nrm(-d.y, d.x), p0 = vec2(0.5f) + d * 0.03f;
            stroke(T_NEEDLE, p0, p0 + d * len, 0.012f, 0.005f, 0.5f);
            for (int k = 2; k < 22; ++k) {
                float t = k / 22.f; vec2 at = p0 + d * (len * t);
                float nl = r.range(0.06f, 0.10f) * (1.f - 0.5f * t), lum = r.range(0.6f, 1.f);
                for (int sgn = -1; sgn <= 1; sgn += 2) stroke(T_NEEDLE, at, at + (nrm * (float)sgn + d * 0.7f) * nl, 0.007f, 0.003f, lum);
            }
        }
    }
    {   // fern: fronds arching out of the bottom centre, leaflets shrinking to the tip
        Rng r(505);
        for (int i = 0; i < 7; ++i) {
            float lean = (i - 3) * 0.14f + r.range(-0.03f, 0.03f), h = r.range(0.62f, 0.9f) * (1.f - 0.3f * std::abs(lean)), lum = r.range(0.62f, 1.f);
            vec2 prev(0.5f, 0.985f);
            for (int k = 1; k <= 26; ++k) {
                float t = k / 26.f;
                vec2 at(0.5f + lean * t * 1.3f + lean * t * t * 1.6f, 0.985f - h * t * (1.f - 0.22f * t * std::abs(lean) * 6.f));
                stroke(T_FERN, prev, at, 0.006f, 0.005f, lum * 0.7f);
                vec2 d = normalize(at - prev), nrm(-d.y, d.x);
                float pl = 0.075f * std::sin(std::min(t * 1.25f, 1.f) * 3.14159f) + 0.008f;
                if (k > 2) for (int sgn = -1; sgn <= 1; sgn += 2) stroke(T_FERN, at, at + (nrm * (float)sgn + d * 0.45f) * pl, 0.010f, 0.003f, lum * r.range(0.85f, 1.05f));
                prev = at;
            }
        }
    }
    {   // reeds: tall straight blades, some carrying a dark head
        Rng r(606);
        for (int i = 0; i < 9; ++i) {
            float x0 = 0.5f + r.range(-0.16f, 0.16f), lean = r.range(-0.12f, 0.12f), h = r.range(0.6f, 0.93f), lum = r.range(0.62f, 1.f);
            vec2 top(x0 + lean, 0.985f - h);
            stroke(T_REED, vec2(x0, 0.985f), top, 0.014f, 0.004f, lum);
            if (i % 3 == 0) stroke(T_REED, top + vec2(0, 0.10f), top + vec2(0, 0.01f), 0.022f, 0.016f, 0.42f);
        }
    }
    {   // heather: a low bush of wiry twigs, their ends beaded with bloom
        Rng r(707);
        for (int i = 0; i < 16; ++i) {
            float x0 = 0.5f + r.range(-0.12f, 0.12f), lean = r.range(-0.42f, 0.42f), h = r.range(0.45f, 0.9f), lum = r.range(0.55f, 0.8f);
            vec2 base(x0, 0.985f), top(x0 + lean, 0.985f - h);
            stroke(T_HEATHER, base, top, 0.010f, 0.005f, lum);
            for (int k = 0; k < 9; ++k) { float t = r.range(0.45f, 1.f); dab(T_HEATHER, mix(base, top, t) + vec2(r.range(-0.03f, 0.03f), r.range(-0.03f, 0.03f)), r.range(0.014f, 0.026f), r.range(0.85f, 1.f)); }
        }
    }
    {   // ivy: broad leaves, and blossom: clusters of small round petals among a few leaves
        Rng r(808);
        for (int i = 0; i < 22; ++i) {
            float rad = std::sqrt(r.f()) * 0.34f, th = r.range(0, 6.2831853f), a = r.range(0.09f, 0.13f);
            leaf(T_IVY, vec2(0.5f + rad * std::cos(th), 0.5f + rad * std::sin(th)), a, a * r.range(0.78f, 0.95f), r.range(0, 6.2831853f), r.range(0.6f, 1.f), vec3(1.f), hashU(i * 53 + 8));
        }
        for (int i = 0; i < 8; ++i) {
            float rad = std::sqrt(r.f()) * 0.34f, th = r.range(0, 6.2831853f), a = r.range(0.07f, 0.10f);
            leaf(T_BLOSSOM, vec2(0.5f + rad * std::cos(th), 0.5f + rad * std::sin(th)), a, a * 0.5f, r.range(0, 6.2831853f), r.range(0.5f, 0.7f), vec3(1.f), hashU(i * 59 + 9));
        }
        for (int i = 0; i < 26; ++i) {
            float rad = std::sqrt(r.f()) * 0.36f, th = r.range(0, 6.2831853f);
            vec2 c(0.5f + rad * std::cos(th), 0.5f + rad * std::sin(th));
            for (int k = 0; k < 5; ++k) dab(T_BLOSSOM, c + vec2(std::cos(k * 1.2566f), std::sin(k * 1.2566f)) * 0.026f, 0.022f, r.range(0.86f, 1.f));
        }
    }
    return px;
}

// ------------------------------------------------------------------------------------------------
// GL plumbing
// ------------------------------------------------------------------------------------------------
static std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { fprintf(stderr, "cannot open %s\n", path.c_str()); return ""; }
    std::stringstream ss; ss << f.rdbuf();
    return ss.str();
}
static GLuint buildProgram(const std::string& dir, const char* vsName, const char* fsName) {
    const std::string head = "#version 410 core\n", common = slurp(dir + "/painted_common.glsl");
    auto stage = [&](GLenum type, const std::string& src, const char* name) {
        GLuint s = glCreateShader(type);
        const char* c = src.c_str();
        glShaderSource(s, 1, &c, nullptr); glCompileShader(s);
        GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[8192]; glGetShaderInfoLog(s, sizeof(log), nullptr, log); fprintf(stderr, "shader compile error in %s:\n%s\n", name, log); }
        return s;
    };
    GLuint v = stage(GL_VERTEX_SHADER, head + slurp(dir + "/" + vsName), vsName);
    GLuint f = stage(GL_FRAGMENT_SHADER, head + common + "\n#line 1\n" + slurp(dir + "/" + fsName), fsName);
    GLuint p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[8192]; glGetProgramInfoLog(p, sizeof(log), nullptr, log); fprintf(stderr, "program link error (%s + %s):\n%s\n", vsName, fsName, log); return 0; }
    glDeleteShader(v); glDeleteShader(f);
    return p;
}
static GLint U(GLuint p, const char* n) { return glGetUniformLocation(p, n); }

bool PaintedWorld::init(const std::string& dir) {
    progLand = buildProgram(dir, "painted.vert", "painted.frag");
    progCard = buildProgram(dir, "painted_card.vert", "painted_card.frag");
    progSky = buildProgram(dir, "fullscreen.vert", "painted_sky.frag");
    progDepth = buildProgram(dir, "painted.vert", "painted_depth.frag");
    progCardDepth = buildProgram(dir, "painted_card.vert", "painted_card_depth.frag");
    progShaft = buildProgram(dir, "fullscreen.vert", "painted_shafts.frag");
    progPost = buildProgram(dir, "fullscreen.vert", "painted_post.frag");
    progMotes = buildProgram(dir, "painted_motes.vert", "painted_motes.frag");
    if (!progMotes) return false;
    {   // motes: four corners each, all placed by the vertex shader
        const int N = 2600;
        std::vector<float> seed((size_t)N * 16); std::vector<uint32_t> idx;
        Rng r(4242);
        for (int i = 0; i < N; ++i) {
            float v[4] = { r.f(), r.f(), r.f(), r.f() };
            for (int k = 0; k < 4; ++k) memcpy(&seed[((size_t)i * 4 + k) * 4], v, sizeof(v));
            for (uint32_t k : { 0u, 1u, 2u, 0u, 2u, 3u }) idx.push_back((uint32_t)i * 4 + k);
        }
        glGenVertexArrays(1, &motesVao); glBindVertexArray(motesVao);
        GLuint vbo, ibo;
        glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, seed.size() * 4, seed.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &ibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 4, idx.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 16, (void*)0);
        glBindVertexArray(0);
        motesCount = (GLsizei)idx.size();
    }
    if (!progLand || !progCard || !progSky || !progDepth || !progCardDepth || !progShaft || !progPost) return false;

    auto brush = makeBrush(512);
    glGenTextures(1, &brushTex);
    glBindTexture(GL_TEXTURE_2D, brushTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 512, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, brush.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

    auto atlas = makeAtlas(256);
    glGenTextures(1, &atlasTex);
    glBindTexture(GL_TEXTURE_2D, atlasTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1024, 1024, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 5);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    for (int i = 0; i < 2; ++i) {
        glGenTextures(1, &shadowTex[i]);
        glBindTexture(GL_TEXTURE_2D, shadowTex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadowSize, shadowSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glGenFramebuffers(1, &shadowFbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex[i], 0);
        glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fprintf(stderr, "painted: shadow framebuffer incomplete\n");
    }
    glGenFramebuffers(1, &shaftFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

// ------------------------------------------------------------------------------------------------
// groups: meshed on worker threads, swapped in on the main thread
// ------------------------------------------------------------------------------------------------
namespace {
void meshChunk(const VoxelWorld& w, Scratch& S, int s, ivec3 o, bool nearRing, MeshOut& out) {
    if (!sampleChunk(w, S, s, o, !nearRing)) return;
    meshSampled(S, s, o, nearRing, vec3(0), out);
}
constexpr int FARC = 4;          // coarse cells per far chunk side (6.4 m)
constexpr int GROUPC = 2;        // far chunks per group side (12.8 m)
constexpr float GROUP_M = GROUPC * FARC * COARSE_VOX * VOXEL_SIZE;

bool uniformCells(const VoxelWorld& world, ivec3 a, ivec3 b) {      // every coarse cell in [a-1, b+1) open, or every one solid
    bool anyOpen = false, anySolid = false;
    for (int z = a.z - 1; z <= b.z; ++z) for (int y = a.y - 1; y <= b.y; ++y) for (int x = a.x - 1; x <= b.x; ++x) {
        if (y < 0) { anySolid = true; if (anyOpen) return false; continue; }
        if (x < 0 || z < 0 || x >= world.cdim.x || y >= world.cdim.y || z >= world.cdim.z) { anyOpen = true; if (anySolid) return false; continue; }
        uint32_t e = world.coarse[world.coarseIndex(x, y, z)];
        if (entryEmpty(e)) anyOpen = true; else if (e & SOLID_BIT) anySolid = true; else return false;
        if (anyOpen && anySolid) return false;
    }
    return true;
}
void meshGroup(const VoxelWorld& world, Scratch& S, ivec2 g, int level, float eyeY, MeshOut& out) {
    for (int fz = 0; fz < GROUPC; ++fz) for (int fx = 0; fx < GROUPC; ++fx) {
        ivec2 col(g.x * GROUPC + fx, g.y * GROUPC + fz);
        if (level == 0) {
            // one chunk per coarse cell, 5 cm cells
            for (int cz = 0; cz < FARC; ++cz) for (int cx = 0; cx < FARC; ++cx) for (int cy = 0; cy < world.cdim.y; ++cy) {
                ivec3 q(col.x * FARC + cx, cy, col.y * FARC + cz);
                if (uniformCells(world, q, q + 1)) continue;
                meshChunk(world, S, 2, q * NCORE, true, out);
            }
        } else {
            // one chunk per 4 x 4 x 4 coarse cells, 20 cm cells
            for (int cy = 0; cy < world.cdim.y; cy += FARC) {
                ivec3 q(col.x * FARC, cy, col.y * FARC);
                if ((cy + FARC) * COARSE_VOX * VOXEL_SIZE < eyeY - 12.f) continue;     // far land deep underground is never seen from here
                if (uniformCells(world, q, q + FARC)) continue;
                meshChunk(world, S, 8, q * 8, false, out);
            }
        }
    }
}
}  // namespace

struct PaintedJobs {
    struct Job { ivec2 g; int level; uint32_t serial; float eyeY; bool urgent; };
    struct Result { Job job; MeshOut mesh; };
    std::mutex m; std::condition_variable cv;
    std::vector<Job> queue; std::vector<Result> results;
    ivec2 camG{0}; int inFlight = 0; bool stop = false;
    std::vector<std::thread> threads;
    const VoxelWorld* world = nullptr;
    void start(const VoxelWorld* w) {
        world = w;
        unsigned n = std::max(1u, std::thread::hardware_concurrency() > 3 ? std::thread::hardware_concurrency() - 2 : 1u);
        for (unsigned i = 0; i < n; ++i) threads.emplace_back([this]() { run(); });
    }
    void run() {
#ifdef __APPLE__
        pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);     // meshing gives way to the game's own threads
#endif
        Scratch S;
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lk(m);
                cv.wait(lk, [&]() { return stop || !queue.empty(); });
                if (stop) return;
                // edits first, then whatever is closest to the camera
                size_t best = 0; int bestScore = 1 << 30;
                for (size_t i = 0; i < queue.size(); ++i) {
                    ivec2 d = abs(queue[i].g - camG);
                    int score = std::max(d.x, d.y) - (queue[i].urgent ? 1000 : 0);
                    if (score < bestScore) { bestScore = score; best = i; }
                }
                job = queue[best]; queue[best] = queue.back(); queue.pop_back();
                ++inFlight;
            }
            Result r; r.job = job;
            meshGroup(*world, S, job.g, job.level, job.eyeY, r.mesh);
            { std::lock_guard<std::mutex> lk(m); results.push_back(std::move(r)); --inFlight; }
        }
    }
    ~PaintedJobs() {
        { std::lock_guard<std::mutex> lk(m); stop = true; }
        cv.notify_all();
        for (auto& t : threads) t.join();
    }
};

PaintedWorld::~PaintedWorld() { delete jobs; }

static void uploadLand(GLuint& vao, GLuint& vbo, GLuint& ibo, const void* v, size_t vbytes, const uint32_t* idx, size_t n) {
    glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, vbytes, v, GL_STATIC_DRAW);
    glGenBuffers(1, &ibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, n * 4, idx, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(PVert), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_BYTE, GL_TRUE, sizeof(PVert), (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(PVert), (void*)16);
}
static void uploadCards(GLuint& vao, GLuint& vbo, GLuint& ibo, const void* v, size_t vbytes, const uint32_t* idx, size_t n) {
    glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, vbytes, v, GL_STATIC_DRAW);
    glGenBuffers(1, &ibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, n * 4, idx, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(CVert), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_BYTE, GL_TRUE, sizeof(CVert), (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(CVert), (void*)16);
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_UNSIGNED_SHORT, GL_TRUE, sizeof(CVert), (void*)20);
}

// ------------------------------------------------------------------------------------------------
// falling bodies (a felled tree, a beam): the same mesher on the body's own voxels
// ------------------------------------------------------------------------------------------------
// The cells are world voxels at the moment the body breaks loose, so the grid, the chunks and the card
// seeds are the land's own: the painted body is the painted tree it replaces, minus its surroundings.
void PaintedWorld::meshBody(const ivec3* cells, const uint8_t* mats, size_t n, vec3 pivot, PaintedBodyData& out) {
    if (!n) return;
    ivec3 mn(1 << 30), mx(-(1 << 30));
    for (size_t i = 0; i < n; ++i) { ivec3 c = cells[i] >> 1; mn = min(mn, c); mx = max(mx, c); }
    ivec3 dim = mx - mn + 1;
    size_t total = (size_t)dim.x * dim.y * dim.z;
    if (total > (size_t)400 << 20) return;                       // absurdly large: the caller falls back to cubes
    // up to eight voxels per 5 cm cell
    std::vector<uint8_t> cnt(total, 0), vm(total * 8);
    for (size_t i = 0; i < n; ++i) {
        ivec3 c = (cells[i] >> 1) - mn;
        size_t at = (size_t)c.x + (size_t)dim.x * ((size_t)c.y + (size_t)dim.y * c.z);
        if (cnt[at] < 8) vm[at * 8 + cnt[at]++] = mats[i];
    }
    auto floorDiv = [](int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
    ivec3 q0(floorDiv(mn.x - 1, NCORE), floorDiv(mn.y - 1, NCORE), floorDiv(mn.z - 1, NCORE)), q1(floorDiv(mx.x + 1, NCORE), floorDiv(mx.y + 1, NCORE), floorDiv(mx.z + 1, NCORE));
    const Paint* P = paintTable();
    static thread_local Scratch* scratch = nullptr;
    if (!scratch) scratch = new Scratch;
    Scratch& S = *scratch;
    MeshOut mo;
    for (int qz = q0.z; qz <= q1.z; ++qz) for (int qy = q0.y; qy <= q1.y; ++qy) for (int qx = q0.x; qx <= q1.x; ++qx) {
        ivec3 o = ivec3(qx, qy, qz) * NCORE, c0 = o - ivec3(PAD);
        std::fill(S.occ.begin(), S.occ.end(), 0); std::fill(S.fol.begin(), S.fol.end(), 0); std::fill(S.folMat.begin(), S.folMat.end(), 0);
        std::fill(S.dens.begin(), S.dens.end(), 0.f); std::fill(S.can.begin(), S.can.end(), 0.f);
        bool any = false;
        ivec3 lo = max(c0, mn), hi = min(c0 + G - 1, mx);
        for (int z = lo.z; z <= hi.z; ++z) for (int y = lo.y; y <= hi.y; ++y) for (int x = lo.x; x <= hi.x; ++x) {
            size_t at = (size_t)(x - mn.x) + (size_t)dim.x * ((size_t)(y - mn.y) + (size_t)dim.y * (z - mn.z));
            int k = cnt[at];
            if (!k) continue;
            uint8_t ms[8]; int tl[8]; int nt = 0;
            for (int i = 0; i < k; ++i) {
                uint8_t v = vm[at * 8 + i];
                int j = 0; for (; j < nt; ++j) if (ms[j] == v) break;
                if (j == nt) { ms[nt] = v; tl[nt] = 0; ++nt; }
                tl[j]++;
            }
            putCell(S, ci(x - c0.x, y - c0.y, z - c0.z), P, tl, nt, ms, 8, false);
            any = true;
        }
        if (any) meshSampled(S, 2, o, true, pivot, mo);
    }
    out.verts.resize(mo.v.size() * sizeof(PVert)); if (!mo.v.empty()) memcpy(out.verts.data(), mo.v.data(), out.verts.size());
    out.cards.resize(mo.cv.size() * sizeof(CVert)); if (!mo.cv.empty()) memcpy(out.cards.data(), mo.cv.data(), out.cards.size());
    out.idx = std::move(mo.idx); out.cidx = std::move(mo.cidx);
}

// ------------------------------------------------------------------------------------------------
// heroes, creatures, items: the voxel model as one smooth surface
// ------------------------------------------------------------------------------------------------
// Every exposed voxel face becomes a quad between shared corner vertices; the corners are then pulled toward
// their neighbours (never further than 0.4 voxel from where they began, so thin parts keep their thickness).
// Steps and box edges turn into rounded, sculpted forms. Colour is the materials' own, blended at each corner.
void paintedModelMesh(const VoxelModel& m, MeshData& md) {
    const ivec3 d = m.fdim, L = d + 1;
    if ((size_t)L.x * L.y * L.z > (size_t)64 << 20) return;
    const float vs = VOXEL_SIZE / (float)m.res;
    const vec3 fp = m.pivot * (float)m.res;
    const Paint* P = paintTable();
    static const ivec3 N[6] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
    static const ivec3 Uv[6] = { {0,1,0},{0,0,1},{0,0,1},{1,0,0},{1,0,0},{0,1,0} };
    static const ivec3 Wv[6] = { {0,0,1},{0,1,0},{1,0,0},{0,0,1},{0,1,0},{1,0,0} };
    std::vector<int32_t> vid((size_t)L.x * L.y * L.z, -1);
    std::vector<ivec3> corner; std::vector<uint32_t> quads;
    auto vert = [&](ivec3 c) { size_t at = (size_t)c.x + (size_t)L.x * ((size_t)c.y + (size_t)L.y * c.z); if (vid[at] < 0) { vid[at] = (int32_t)corner.size(); corner.push_back(c); } return (uint32_t)vid[at]; };
    for (int z = 0; z < d.z; ++z) for (int y = 0; y < d.y; ++y) for (int x = 0; x < d.x; ++x) {
        if (!m.getFine(x, y, z)) continue;
        ivec3 p(x, y, z);
        for (int f = 0; f < 6; ++f) {
            ivec3 o = p + N[f];
            if (m.getFine(o.x, o.y, o.z)) continue;
            ivec3 base = p + max(N[f], ivec3(0));
            ivec3 c[4] = { base, base + Uv[f], base + Uv[f] + Wv[f], base + Wv[f] };
            bool flip = dot(cross(vec3(c[1] - c[0]), vec3(c[2] - c[0])), vec3(N[f])) < 0;
            if (flip) std::swap(c[1], c[3]);
            for (int k = 0; k < 4; ++k) quads.push_back(vert(c[k]));
        }
    }
    size_t nv = corner.size();
    if (!nv) return;
    std::vector<vec3> pos(nv), acc(nv); std::vector<float> cnt(nv), lim(nv);
    for (size_t i = 0; i < nv; ++i) pos[i] = vec3(corner[i]);
    // How far a corner may move depends on how thick the model is behind it: a torso rounds off by a couple
    // of voxels, a blade or a strap keeps its section.
    {
        std::vector<vec3> n0(nv, vec3(0));
        for (size_t q = 0; q < quads.size(); q += 4) {
            vec3 n = cross(pos[quads[q + 2]] - pos[quads[q]], pos[quads[q + 3]] - pos[quads[q + 1]]);
            for (int k = 0; k < 4; ++k) n0[quads[q + k]] += n;
        }
        for (size_t i = 0; i < nv; ++i) {
            vec3 n = dot(n0[i], n0[i]) > 0 ? normalize(n0[i]) : vec3(0, 1, 0);
            int t = 0;
            for (; t < 12; ++t) { ivec3 c = ivec3(floor(pos[i] - n * (0.6f + (float)t))); if (!m.getFine(c.x, c.y, c.z)) break; }
            lim[i] = t <= 2 ? 0.2f : clamp(0.22f * (float)t, 0.35f, 2.2f);     // sheets and rods one or two voxels thick barely move, or their edges fray
        }
    }
    for (int it = 0; it < 14; ++it) {
        std::fill(acc.begin(), acc.end(), vec3(0)); std::fill(cnt.begin(), cnt.end(), 0.f);
        for (size_t q = 0; q < quads.size(); q += 4) for (int k = 0; k < 4; ++k) {
            uint32_t a = quads[q + k], b = quads[q + ((k + 1) & 3)];
            acc[a] += pos[b]; cnt[a] += 1; acc[b] += pos[a]; cnt[b] += 1;
        }
        for (size_t i = 0; i < nv; ++i) {
            vec3 t = mix(pos[i], acc[i] / std::max(cnt[i], 1.f), 0.7f), c0 = vec3(corner[i]);
            pos[i] = clamp(t, c0 - lim[i], c0 + lim[i]);
        }
    }
    std::vector<vec3> nrm(nv, vec3(0));
    for (size_t q = 0; q < quads.size(); q += 4) {
        const vec3 &a = pos[quads[q]], &b = pos[quads[q + 1]], &c = pos[quads[q + 2]], &e = pos[quads[q + 3]];
        vec3 n = cross(c - a, e - b);            // quad normal, weighted by its area
        for (int k = 0; k < 4; ++k) nrm[quads[q + k]] += n;
    }
    std::vector<PVert> out(nv);
    for (size_t i = 0; i < nv; ++i) {
        ivec3 c = corner[i];
        vec3 n = dot(nrm[i], nrm[i]) > 1e-12f ? normalize(nrm[i]) : vec3(0, 1, 0);
        vec3 col(0); int k = 0, metal = 0, skin = 0, cloth = 0;
        for (int dz = -1; dz <= 0; ++dz) for (int dy = -1; dy <= 0; ++dy) for (int dx = -1; dx <= 0; ++dx) {
            uint8_t v = m.getFine(c.x + dx, c.y + dy, c.z + dz);
            if (!v) continue;
            col += P[v].col; ++k;
            using namespace Mat;
            metal += (v == Steel || v == SteelDark || v == SteelLight || v == Chain || v == Gold || v == GoldDark || v == Iron || v == Gem || v == Brass || v == Rust);
            skin += (v == Skin || v == SkinDark || v == GoblinSkin || v == GoblinDark || v == TrollSkin || v == TrollDark || v == Tongue || v == BatWing || v == BatWingDark);
            cloth += (v == ClothRed || v == ClothRedDark || v == ClothBlue || v == ClothBlueDark || v == ClothPurple || v == ClothPurpleDark || v == ClothGreen || v == ClothGreenDark
                      || v == Linen || v == LinenDark || v == Hair || v == HairRed || v == HairRedDark || v == BatFur || v == BatFurDark || v == ArrowFletch);
        }
        col /= (float)std::max(k, 1);
        // shade of the hollows: how much of the model sits in front of this point
        ivec3 s = ivec3(floor(pos[i] + n * 2.5f));
        int solid = 0, all = 0;
        for (int dz = -2; dz <= 2; ++dz) for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) { if (dx * dx + dy * dy + dz * dz > 6) continue; ++all; solid += m.getFine(s.x + dx, s.y + dy, s.z + dz) != 0; }
        float ao = clamp(1.15f - 1.5f * (float)solid / (float)all, 0.f, 1.f);
        PVert& pv = out[i];
        vec3 w = (pos[i] - fp) * vs;
        pv.x = w.x; pv.y = w.y; pv.z = w.z;
        pv.nx = (int8_t)(n.x * 127.f); pv.ny = (int8_t)(n.y * 127.f); pv.nz = (int8_t)(n.z * 127.f); pv.ao = (int8_t)(ao * 127.f);
        pv.r = toSrgb8(col.r); pv.g = toSrgb8(col.g); pv.b = toSrgb8(col.b);
        pv.kind = (uint8_t)(metal * 2 > k ? K_METAL : skin * 2 > k ? K_SKIN : cloth * 2 > k ? K_CLOTH : K_FIGURE);
    }
    md.smoothVerts.resize(nv * sizeof(PVert)); memcpy(md.smoothVerts.data(), out.data(), md.smoothVerts.size());
    md.smoothIdx.reserve(quads.size() / 4 * 6);
    for (size_t q = 0; q < quads.size(); q += 4) {
        // split along the shorter diagonal, so curved quads do not fold
        const vec3 &a = pos[quads[q]], &b = pos[quads[q + 1]], &c = pos[quads[q + 2]], &e = pos[quads[q + 3]];
        vec3 d0 = c - a, d1 = e - b;
        if (dot(d0, d0) <= dot(d1, d1)) for (int k : { 0, 1, 2, 0, 2, 3 }) md.smoothIdx.push_back(quads[q + k]);
        else for (int k : { 1, 2, 3, 1, 3, 0 }) md.smoothIdx.push_back(quads[q + k]);
    }
}

// Figures move every frame, so their shadows get a small map of their own around the camera, drawn each frame
// from where they stood in the last one. The land multiplies it into the sun shadow.
void PaintedWorld::figureShadows(const FrameParams& p) {
    const int size = 2048;
    if (!figFbo) {
        glGenTextures(1, &figTex); glBindTexture(GL_TEXTURE_2D, figTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glGenFramebuffers(1, &figFbo); glBindFramebuffer(GL_FRAMEBUFFER, figFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, figTex, 0);
        glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
    }
    figPrev.swap(figNow); figNow.clear();
    const float R = 22.f;
    vec3 sun = look.sunDir;
    vec3 up = std::abs(sun.y) > 0.95f ? vec3(1, 0, 0) : vec3(0, 1, 0);
    mat4 vp = ortho(-R, R, -R, R, 1.f, 160.f) * lookAt(p.camPos + sun * 80.f, p.camPos, up);
    figMat = translate(mat4(1), vec3(0.5f)) * scale(mat4(1), vec3(0.5f)) * vp;
    glBindFramebuffer(GL_FRAMEBUFFER, figFbo);
    glViewport(0, 0, size, size);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE);
    glClearDepth(1.0); glClear(GL_DEPTH_BUFFER_BIT);
    if (sun.y < 0.03f) return;                   // sun down: nothing to cast
    glDisable(GL_CULL_FACE);
    glUseProgram(progDepth);
    glUniformMatrix4fv(U(progDepth, "uViewProj"), 1, GL_FALSE, value_ptr(vp));
    for (auto& f : figPrev) {
        if (f.first < 0 || f.first >= (int)bodies.size() || !bodies[f.first].used || !bodies[f.first].vao) continue;
        glUniformMatrix4fv(U(progDepth, "uModel"), 1, GL_FALSE, value_ptr(f.second));
        glBindVertexArray(bodies[f.first].vao); glDrawElements(GL_TRIANGLES, bodies[f.first].count, GL_UNSIGNED_INT, nullptr);
    }
    const mat4 one(1);
    glUniformMatrix4fv(U(progDepth, "uModel"), 1, GL_FALSE, value_ptr(one));
}

int PaintedWorld::addBody(const PaintedBodyData& d, bool figure) {
    Body b; b.figure = figure;
    if (!d.idx.empty()) { uploadLand(b.vao, b.vbo, b.ibo, d.verts.data(), d.verts.size(), d.idx.data(), d.idx.size()); b.count = (GLsizei)d.idx.size(); }
    if (!d.cidx.empty()) { uploadCards(b.cvao, b.cvbo, b.cibo, d.cards.data(), d.cards.size(), d.cidx.data(), d.cidx.size()); b.ccount = (GLsizei)d.cidx.size(); }
    glBindVertexArray(0);
    b.used = true;
    for (size_t i = 0; i < bodies.size(); ++i) if (!bodies[i].used) { bodies[i] = b; return (int)i; }
    bodies.push_back(b);
    return (int)bodies.size() - 1;
}
void PaintedWorld::freeBody(int id) {
    if (id < 0 || id >= (int)bodies.size() || !bodies[id].used) return;
    Body& b = bodies[id];
    if (b.vao) { glDeleteVertexArrays(1, &b.vao); glDeleteBuffers(1, &b.vbo); glDeleteBuffers(1, &b.ibo); }
    if (b.cvao) { glDeleteVertexArrays(1, &b.cvao); glDeleteBuffers(1, &b.cvbo); glDeleteBuffers(1, &b.cibo); }
    b = Body();
    shadowStale = true;
}
void PaintedWorld::drawBody(int id, const mat4& model, vec4 tint) {
    if (id < 0 || id >= (int)bodies.size() || !bodies[id].used) return;
    Body& b = bodies[id];
    b.model = model; b.drawnFrame = frame;
    if (b.figure) figNow.push_back({ id, model });
    glEnable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, figTex);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, brushTex);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, shadowTex[shadowFront]);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, atlasTex);
    glActiveTexture(GL_TEXTURE0);
    const mat4 one(1);
    if (b.vao) {
        glUseProgram(progLand);
        glUniformMatrix4fv(U(progLand, "uModel"), 1, GL_FALSE, value_ptr(model));
        glUniform4fv(U(progLand, "uTint"), 1, value_ptr(tint));
        glBindVertexArray(b.vao); glDrawElements(GL_TRIANGLES, b.count, GL_UNSIGNED_INT, nullptr);
        glUniformMatrix4fv(U(progLand, "uModel"), 1, GL_FALSE, value_ptr(one));
        glUniform4f(U(progLand, "uTint"), 0, 0, 0, 0);
        drawnTris += b.count / 3;
    }
    if (b.cvao) {
        glDisable(GL_CULL_FACE);
        glUseProgram(progCard);
        glUniformMatrix4fv(U(progCard, "uModel"), 1, GL_FALSE, value_ptr(model));
        glBindVertexArray(b.cvao); glDrawElements(GL_TRIANGLES, b.ccount, GL_UNSIGNED_INT, nullptr);
        glUniformMatrix4fv(U(progCard, "uModel"), 1, GL_FALSE, value_ptr(one));
        glEnable(GL_CULL_FACE);
        drawnTris += b.ccount / 3;
    }
}

void PaintedWorld::freeGroup(Group& g) {
    if (g.vao) { glDeleteVertexArrays(1, &g.vao); glDeleteBuffers(1, &g.vbo); glDeleteBuffers(1, &g.ibo); }
    if (g.cvao) { glDeleteVertexArrays(1, &g.cvao); glDeleteBuffers(1, &g.cvbo); glDeleteBuffers(1, &g.cibo); }
    builtTris -= g.count / 3; builtCards -= g.ccount / 6;
    g.vao = g.vbo = g.ibo = g.cvao = g.cvbo = g.cibo = 0; g.count = g.ccount = 0;
}

void PaintedWorld::build(VoxelWorld& w, vec3 c) {
    auto t0 = std::chrono::steady_clock::now();
    world = &w;
    if (!jobs) { jobs = new PaintedJobs; jobs->start(world); }
    world->paintMin = ivec3(1 << 30); world->paintMax = ivec3(-(1 << 30));
    update(c, true);
    double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("[painted] meshed %.0f m near (5 cm) and %.0f m far (20 cm) around (%.0f %.0f %.0f) in %.1fs on %zu threads: %.2f M triangles, %.0f k cards, %zu groups\n",
           nearRadius, farRadius, c.x, c.y, c.z, sec, jobs->threads.size(), builtTris / 1e6, builtCards / 1e3, groups.size());
    fflush(stdout);
}

void PaintedWorld::update(vec3 cam, bool wait) {
    if (!world || !jobs) return;
    center = cam;
    ivec2 camG((int)std::floor(cam.x / GROUP_M), (int)std::floor(cam.z / GROUP_M));
    int nearG = std::max(1, (int)std::floor(nearRadius / GROUP_M)), farG = std::max(nearG + 1, (int)std::lround(farRadius / GROUP_M));
    ivec2 maxG((int)(world->dim.x * VOXEL_SIZE / GROUP_M), (int)(world->dim.z * VOXEL_SIZE / GROUP_M));
    std::vector<PaintedJobs::Job> ask;
    auto request = [&](Group& g, int level, bool urgent) { g.asked = level; ++g.serial; ask.push_back({ g.g, level, g.serial, cam.y, urgent }); };

    // edits: the near groups the changed box touches are meshed again, ahead of everything else
    if (world->paintMax.x >= world->paintMin.x) {
        vec3 mn = vec3(world->paintMin) * VOXEL_SIZE - 0.45f, mx = vec3(world->paintMax + 1) * VOXEL_SIZE + 0.45f;
        world->paintMin = ivec3(1 << 30); world->paintMax = ivec3(-(1 << 30));
        for (Group& g : groups) {
            vec2 lo = vec2(g.g) * GROUP_M, hi = lo + GROUP_M;
            if (mx.x < lo.x || mn.x > hi.x || mx.z < lo.y || mn.z > hi.y) continue;
            if (g.asked == 0) { request(g, 0, true); ++remeshed; }
        }
    }
    // which groups should exist, and at which level (only when the camera enters another group)
    bool entered = camG != lastG; lastG = camG;
    for (size_t i = 0; entered && i < groups.size();) {
        ivec2 d = abs(groups[i].g - camG);
        if (std::max(d.x, d.y) > farG + 1) { freeGroup(groups[i]); groups[i] = groups.back(); groups.pop_back(); } else ++i;
    }
    for (int z = camG.y - farG; entered && z <= camG.y + farG; ++z) for (int x = camG.x - farG; x <= camG.x + farG; ++x) {
        if (x < 0 || z < 0 || x > maxG.x || z > maxG.y) continue;
        int d = std::max(std::abs(x - camG.x), std::abs(z - camG.y));
        Group* g = nullptr;
        for (Group& q : groups) if (q.g.x == x && q.g.y == z) { g = &q; break; }
        if (!g) { groups.emplace_back(); g = &groups.back(); g->g = ivec2(x, z); }
        // a group turns near at the near radius and stays near one group further out, so walking back and forth does not thrash
        int want = d <= nearG ? 0 : (g->asked == 0 && d <= nearG + 1) ? 0 : 1;
        if (g->asked != want) request(*g, want, false);
    }
    {
        std::lock_guard<std::mutex> lk(jobs->m);
        jobs->camG = camG;
        for (const auto& a : ask) {
            // a newer request for the same group replaces one still waiting
            bool replaced = false;
            for (auto& q : jobs->queue) if (q.g == a.g) { q = a; replaced = true; break; }
            if (!replaced) jobs->queue.push_back(a);
        }
    }
    if (!ask.empty()) jobs->cv.notify_all();

    // take what is finished
    uploadsThisFrame = 0;
    for (;;) {
        std::vector<PaintedJobs::Result> got;
        bool idle;
        {
            std::lock_guard<std::mutex> lk(jobs->m);
            size_t take = jobs->results.size();
            if (!wait) {       // a frame takes one near group (megabytes of vertices) or up to three far ones
                take = 0; int cost = 0;
                while (take < jobs->results.size() && cost < 3) { cost += jobs->results[take].job.level == 0 ? 3 : 1; ++take; }
            }
            for (size_t i = 0; i < take; ++i) got.push_back(std::move(jobs->results[i]));
            jobs->results.erase(jobs->results.begin(), jobs->results.begin() + take);
            pendingJobs = (int)(jobs->queue.size() + jobs->results.size()) + jobs->inFlight;
            idle = pendingJobs == 0;
        }
        for (auto& r : got) {
            Group* g = nullptr;
            for (Group& q : groups) if (q.g == r.job.g) { g = &q; break; }
            if (!g || g->serial != r.job.serial) continue;       // gone, or asked again since
            MeshOut& o = r.mesh;
            freeGroup(*g);
            g->mn = o.mn; g->mx = o.mx; g->level = r.job.level;
            if (!o.idx.empty()) { uploadLand(g->vao, g->vbo, g->ibo, o.v.data(), o.v.size() * sizeof(PVert), o.idx.data(), o.idx.size()); g->count = (GLsizei)o.idx.size(); builtTris += o.idx.size() / 3; }
            if (!o.cidx.empty()) { uploadCards(g->cvao, g->cvbo, g->cibo, o.cv.data(), o.cv.size() * sizeof(CVert), o.cidx.data(), o.cidx.size()); g->ccount = (GLsizei)o.cidx.size(); builtCards += o.cidx.size() / 6; }
            ++uploadsThisFrame;
            if (r.job.urgent) shadowStale = true;
        }
        glBindVertexArray(0);
        if (!wait || idle) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

// Draws the next groups of the shadow map under construction (a new one is begun if none is), up to a
// budget of triangles, and swaps it in when the last group is done. Spread over frames because drawing
// the whole near ring at once costs a visible hitch.
void PaintedWorld::shadowStep(double triBudget) {
    int back = 1 - shadowFront;
    bool fresh = !shadowBuilding;
    if (fresh) {
        float R = nearRadius * 1.5f + 8.f;
        vec3 up = std::abs(look.sunDir.y) > 0.95f ? vec3(1, 0, 0) : vec3(0, 1, 0);
        shadowBuildCenter = center; shadowBuildSun = look.sunDir;
        shadowBuildVP = ortho(-R, R, -R, R, 1.f, 440.f) * lookAt(center + look.sunDir * 220.f, center, up);
        shadowBuildMat = translate(mat4(1), vec3(0.5f)) * scale(mat4(1), vec3(0.5f)) * shadowBuildVP;
        shadowList.clear();
        for (const Group& g : groups) if (g.level == 0) shadowList.push_back(g.g);
        shadowNext = 0; shadowBuilding = true; shadowStale = false;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo[back]);
    glViewport(0, 0, shadowSize, shadowSize);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE);
    if (fresh) { glClearDepth(1.0); glClear(GL_DEPTH_BUFFER_BIT); }
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(2.0f, 4.0f);
    const mat4 one(1);
    glUseProgram(progDepth);
    glUniformMatrix4fv(U(progDepth, "uViewProj"), 1, GL_FALSE, value_ptr(shadowBuildVP));
    glUniformMatrix4fv(U(progDepth, "uModel"), 1, GL_FALSE, value_ptr(one));
    glUseProgram(progCardDepth);
    glUniformMatrix4fv(U(progCardDepth, "uViewProj"), 1, GL_FALSE, value_ptr(shadowBuildVP));
    glUniformMatrix4fv(U(progCardDepth, "uModel"), 1, GL_FALSE, value_ptr(one));
    glUniform1f(U(progCardDepth, "uTime"), 0.f);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, atlasTex);
    glUniform1i(U(progCardDepth, "uAtlas"), 0);
    double tris = 0;
    for (; shadowNext < shadowList.size() && tris < triBudget; ++shadowNext) {
        const Group* g = nullptr;
        for (const Group& q : groups) if (q.g == shadowList[shadowNext]) { g = &q; break; }
        if (!g || g->level != 0) continue;
        if (g->vao) { glUseProgram(progDepth); glBindVertexArray(g->vao); glDrawElements(GL_TRIANGLES, g->count, GL_UNSIGNED_INT, nullptr); tris += g->count / 3; }
        if (g->cvao) { glUseProgram(progCardDepth); glBindVertexArray(g->cvao); glDrawElements(GL_TRIANGLES, g->ccount, GL_UNSIGNED_INT, nullptr); tris += g->ccount / 3; }
    }
    if (shadowNext >= shadowList.size()) {
        // falling bodies go in last, where they are now, so their shadow is at most one rebuild behind
        for (const Body& b : bodies) {
            if (!b.used || b.figure || b.drawnFrame + 2 < frame) continue;
            if (b.vao) { glUseProgram(progDepth); glUniformMatrix4fv(U(progDepth, "uModel"), 1, GL_FALSE, value_ptr(b.model)); glBindVertexArray(b.vao); glDrawElements(GL_TRIANGLES, b.count, GL_UNSIGNED_INT, nullptr); }
            if (b.cvao) { glUseProgram(progCardDepth); glUniformMatrix4fv(U(progCardDepth, "uModel"), 1, GL_FALSE, value_ptr(b.model)); glBindVertexArray(b.cvao); glDrawElements(GL_TRIANGLES, b.ccount, GL_UNSIGNED_INT, nullptr); }
        }
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    if (shadowNext >= shadowList.size()) {
        shadowFront = back; shadowBuilding = false; shadowReady = true;
        shadowMat = shadowBuildMat; shadowSun = shadowBuildSun; shadowCenter = shadowBuildCenter; shadowTime = glfwGetTime();
    }
}

void PaintedWorld::setLook(GLuint prog, const FrameParams& p, const mat4& viewProj) {
    glUseProgram(prog);
    glUniformMatrix4fv(U(prog, "uViewProj"), 1, GL_FALSE, value_ptr(viewProj));
    glUniformMatrix4fv(U(prog, "uShadowMat"), 1, GL_FALSE, value_ptr(shadowMat));
    glUniform3fv(U(prog, "uSunDir"), 1, value_ptr(look.sunDir));
    glUniform3fv(U(prog, "uSunColor"), 1, value_ptr(look.sunColor));
    glUniform3fv(U(prog, "uAmbSky"), 1, value_ptr(look.ambSky));
    glUniform3fv(U(prog, "uAmbGround"), 1, value_ptr(look.ambGround));
    glUniform3fv(U(prog, "uHaze"), 1, value_ptr(look.haze));
    glUniform3fv(U(prog, "uSkyTop"), 1, value_ptr(look.skyTop)); glUniform3fv(U(prog, "uSkyLow"), 1, value_ptr(look.skyLow));
    glUniform3fv(U(prog, "uScatter"), 1, value_ptr(look.scatter));
    glUniform1f(U(prog, "uHazeDensity"), look.hazeDensity);
    glUniform3fv(U(prog, "uCamPos"), 1, value_ptr(p.camPos));
    glUniform1f(U(prog, "uTime"), p.time);
    glUniform1i(U(prog, "uBrush"), 0);
    glUniform1i(U(prog, "uShadow"), 1);
    glUniform1i(U(prog, "uAtlas"), 2);
    glUniform1i(U(prog, "uFigShadow"), 5);
    glUniformMatrix4fv(U(prog, "uFigShadowMat"), 1, GL_FALSE, value_ptr(figMat));
    glUniform4f(U(prog, "uTint"), 0, 0, 0, 0);
    { const mat4 one(1); glUniformMatrix4fv(U(prog, "uModel"), 1, GL_FALSE, value_ptr(one)); }
    vec4 lp[8], lc[8];
    int nl = std::min((int)p.lights.size(), 8);
    for (int i = 0; i < nl; ++i) { lp[i] = vec4(p.lights[i].pos, p.lights[i].radius); lc[i] = vec4(p.lights[i].color, std::max(p.lights[i].soft, 0.01f)); }
    glUniform1i(U(prog, "uLight"), 6);
    glUniform3f(U(prog, "uLightMin"), (float)p.lightMin.x, (float)p.lightMin.y, (float)p.lightMin.z);
    glUniform3f(U(prog, "uLightMax"), (float)p.lightMax.x, (float)p.lightMax.y, (float)p.lightMax.z);
    glUniform3f(U(prog, "uLightDim"), (float)lightDim.x, (float)lightDim.y, (float)lightDim.z);
    glUniform1f(U(prog, "uLightDeep"), p.lightDeep);
    glUniform3fv(U(prog, "uOrbDir"), 1, value_ptr(p.orbDir));
    glUniform3fv(U(prog, "uOrbColor"), 1, value_ptr(p.orbColor));
    glUniform3fv(U(prog, "uCloudColor"), 1, value_ptr(p.cloudColor));
    glUniform1f(U(prog, "uStars"), p.stars);
    glUniform4fv(U(prog, "uMist"), 1, value_ptr(mist));
    glUniform1i(U(prog, "uCloudTex"), 12);          // the renderer's cloud layer, bound by the caller
    glUniform4f(U(prog, "uCloud"), p.cloudDrift.x, p.cloudDrift.y, cloudLevel(p.cloudCover), p.cloudShade);
    glUniform4f(U(prog, "uWeather"), p.rain, p.wet, p.flash, 0.f);
    glUniform4f(U(prog, "uBolt"), p.boltDir.x, p.boltShape, p.boltDir.y, p.bolt);
    glUniform4f(U(prog, "uWind"), p.windDir.x, p.windDir.y, p.wind, p.windPhase);
    glUniform1i(U(prog, "uNumLights"), nl);
    if (nl) { glUniform4fv(U(prog, "uLightPos"), nl, value_ptr(lp[0])); glUniform4fv(U(prog, "uLightCol"), nl, value_ptr(lc[0])); }
}

void PaintedWorld::drawWorld(const FrameParams& p, const mat4& viewProj, GLuint fbo, int w, int h, GLuint vaoEmpty) {
    // the game's own sun, sky and fog: only the way they are painted differs
    look.sunDir = p.sunDir; look.sunColor = p.sunColor;
    look.ambSky = p.skyColor * 0.85f; look.ambGround = p.horizonColor * 0.45f;
    look.haze = p.fogColor; look.scatter = p.sunColor * 0.16f;
    look.hazeDensity = std::max(p.fogDensity * 2.2f, 0.007f);
    look.skyTop = p.skyColor; look.skyLow = p.horizonColor;
    ++frame;
    // The baked light volume is the renderer's texture on unit 6 (bound by the caller); its size is asked now and then.
    if (lightDim.x <= 1 || frame % 120 == 1) {
        GLint w3 = 0, h3 = 0, d3 = 0;
        glActiveTexture(GL_TEXTURE6);
        glGetIntegerv(GL_TEXTURE_BINDING_3D, &w3);
        if (w3) {
            glGetTexLevelParameteriv(GL_TEXTURE_3D, 0, GL_TEXTURE_WIDTH, &w3); glGetTexLevelParameteriv(GL_TEXTURE_3D, 0, GL_TEXTURE_HEIGHT, &h3); glGetTexLevelParameteriv(GL_TEXTURE_3D, 0, GL_TEXTURE_DEPTH, &d3);
            if (w3 > 0 && h3 > 0 && d3 > 0) lightDim = ivec3(w3, h3, d3);
        }
        glActiveTexture(GL_TEXTURE0);
    }
    // Ground mist: a layer two metres thick lying on the land around the camera, thin at noon, thicker at
    // dawn, dusk and by night, none underground. The ground's height is followed slowly so it does not jump.
    {
        const float underSky = clamp((0.03f - p.fogDensity) / 0.0268f, 0.f, 1.f);       // the game thickens its fog as the sky is lost
        if (world && frame % 20 == 1) {
            const float brickM = 8 * VOXEL_SIZE;
            int bx = (int)std::floor(p.camPos.x / brickM), bz = (int)std::floor(p.camPos.z / brickM), by = std::min((int)std::floor(p.camPos.y / brickM), world->dim.y / 8 - 1);
            uint8_t m = 0; const uint8_t* d = nullptr;
            for (; by > 0; --by) if (brickState(*world, bx, by, bz, m, d) == 1) break;
            float g = (by + 1) * brickM;
            mistGround = mistGround < -1e8f ? g : mix(mistGround, g, 0.08f);
        }
        float lowSun = smoothstep(0.45f, 0.10f, p.orbDir.y);
        float amount = (0.1f + 0.8f * std::max(p.stars, lowSun)) * underSky;
        mist = vec4(mistGround + 0.5f, 1.f / 2.f, amount, 0.f);
    }
    { double t0 = glfwGetTime(); update(p.camPos); double ms = (glfwGetTime() - t0) * 1000.0; worstUpdateMs = std::max(worstUpdateMs, ms); }
    // A new shadow map is begun when the sun moves, when the camera has left the middle of the current one,
    // or when an edit changed the land under it; it is drawn over several frames (all at once the first time).
    if (!shadowReady) shadowStep(1e12);
    else {
        bool moved = distance(vec2(p.camPos.x, p.camPos.z), vec2(shadowCenter.x, shadowCenter.z)) > nearRadius * 0.25f;
        bool falling = false;
        for (const Body& b : bodies) falling |= b.used && !b.figure && b.drawnFrame + 2 >= frame;
        bool want = dot(shadowSun, look.sunDir) < 0.9999f || moved || (shadowStale && glfwGetTime() - shadowTime > 0.3) || falling;
        if (shadowBuilding || want) shadowStep(1.5e6);
    }
    figureShadows(p);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, figTex);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glClearDepth(1.0);
    glClear(GL_DEPTH_BUFFER_BIT);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, brushTex);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, shadowTex[shadowFront]);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, atlasTex);
    glActiveTexture(GL_TEXTURE0);

    // sky
    glDepthFunc(GL_ALWAYS); glDepthMask(GL_FALSE);
    setLook(progSky, p, viewProj);
    mat4 inv = inverse(viewProj);
    glUniformMatrix4fv(U(progSky, "uInvViewProj"), 1, GL_FALSE, value_ptr(inv));
    glBindVertexArray(vaoEmpty);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDepthMask(GL_TRUE); glDepthFunc(GL_LEQUAL);

    // frustum planes
    vec4 pl[6];
    mat4 m = transpose(viewProj);
    pl[0] = m[3] + m[0]; pl[1] = m[3] - m[0]; pl[2] = m[3] + m[1]; pl[3] = m[3] - m[1]; pl[4] = m[3] + m[2]; pl[5] = m[3] - m[2];
    auto visible = [&](const Group& g) {
        for (const vec4& q : pl) {
            vec3 v(q.x > 0 ? g.mx.x : g.mn.x, q.y > 0 ? g.mx.y : g.mn.y, q.z > 0 ? g.mx.z : g.mn.z);
            if (dot(vec3(q), v) + q.w < 0) return false;
        }
        return true;
    };
    drawnTris = 0;
    glEnable(GL_CULL_FACE); glCullFace(GL_BACK);
    setLook(progLand, p, viewProj);
    for (const Group& g : groups) if (g.vao && visible(g)) { glBindVertexArray(g.vao); glDrawElements(GL_TRIANGLES, g.count, GL_UNSIGNED_INT, nullptr); drawnTris += g.count / 3; }
    glDisable(GL_CULL_FACE);
    setLook(progCard, p, viewProj);
    for (const Group& g : groups) if (g.cvao && visible(g)) { glBindVertexArray(g.cvao); glDrawElements(GL_TRIANGLES, g.ccount, GL_UNSIGNED_INT, nullptr); drawnTris += g.ccount / 3; }
    // motes in the air, added on top of the land (they do not write depth)
    setLook(progMotes, p, viewProj);
    glUniform3f(U(progMotes, "uCamRight"), p.view[0][0], p.view[1][0], p.view[2][0]);
    glUniform3f(U(progMotes, "uCamUp"), p.view[0][1], p.view[1][1], p.view[2][1]);
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); glDepthMask(GL_FALSE);
    glBindVertexArray(motesVao); glDrawElements(GL_TRIANGLES, motesCount, GL_UNSIGNED_INT, nullptr);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    // what the game draws next (heroes, creatures, falling bodies) uses the land program
    glUseProgram(progLand);
    glEnable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE0);
}

void PaintedWorld::post(const FrameParams& p, const mat4& viewProj, GLuint colorTex, GLuint depthTex, int rw, int rh, int fbW, int fbH, GLuint vaoEmpty) {
    int sw = std::max(rw / 4, 16), sh = std::max(rh / 4, 16);
    if (sw != shaftW || sh != shaftH) {
        if (shaftTex) glDeleteTextures(1, &shaftTex);
        glGenTextures(1, &shaftTex);
        glBindTexture(GL_TEXTURE_2D, shaftTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R11F_G11F_B10F, sw, sh, 0, GL_RGB, GL_HALF_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, shaftFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, shaftTex, 0);
        shaftW = sw; shaftH = sh;
    }
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
    mat4 inv = inverse(viewProj);
    // sunlit air between the camera and what it sees, at a quarter of the resolution
    glBindFramebuffer(GL_FRAMEBUFFER, shaftFbo);
    glViewport(0, 0, shaftW, shaftH);
    setLook(progShaft, p, viewProj);
    glUniformMatrix4fv(U(progShaft, "uInvViewProj"), 1, GL_FALSE, value_ptr(inv));
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, shadowTex[shadowFront]);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, depthTex);
    glUniform1i(U(progShaft, "uDepth"), 3);
    glBindVertexArray(vaoEmpty);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, fbW, fbH);
    setLook(progPost, p, viewProj);
    glUniformMatrix4fv(U(progPost, "uInvViewProj"), 1, GL_FALSE, value_ptr(inv));
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, brushTex);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, colorTex);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, shaftTex);
    glUniform1i(U(progPost, "uScene"), 3);
    glUniform1i(U(progPost, "uShafts"), 4);
    glUniform2f(U(progPost, "uRes"), (float)rw, (float)rh);
    glUniform1f(U(progPost, "uExposure"), p.exposure);
    glUniform1f(U(progPost, "uDamage"), p.damage);
    glUniform1f(U(progPost, "uMood"), p.mood);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glActiveTexture(GL_TEXTURE0);
}
