// The maps. M opens and closes them; there are three, from the widest to the closest:
//
//   the world   the whole land with every named place on it
//   the biome   the stretch of country the hero is in (one biome, as far as it reaches unbroken), larger
//   the area    the encounter area the hero stands in, as a floor plan, level by level
//
// The world and the biome are drawn from the seed's plan by the generator's own map code (worldgen::drawMap), on a
// thread of their own, so they show roads, water, woods and relief exactly as the land has them. The floor plan of
// an encounter area is read from the voxels themselves: from where the hero stands, and from every room and guard
// post of the area, every 20 cm square of floor that can be walked to is found, so the plan shows what is really
// there (passages, stairs, pits, pillars, and whatever has been knocked down since).
//
// Game::drawMapPage draws the open map into any rectangle and Game::mapKeys reads its keys, so a menu with pages can
// show the maps as one of them; Game::updateMap / Game::drawMap are the screen of its own that M opens.
#include "game/Game.h"
#include "game/Input.h"
#include "game/GameUtil.h"
#include "game/Travel.h"
#include "world/Overland.h"
#include "world/Materials.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <unordered_set>

using namespace glm;
using namespace gameutil;

namespace {
constexpr float kBrickM = BRICK * VOXEL_SIZE;      // 20 cm: the square of the floor plans
constexpr float kBiomeMax = 704.f;                 // the biome map shows at most this many meters across
constexpr float kBiomeMin = 224.f;
constexpr int kWorldPx = 1024, kBiomePx = 768;

const vec4 kPaper(0.055f, 0.05f, 0.045f, 0.95f);
const vec4 kGold(1.f, 0.85f, 0.4f, 1.f);
const vec4 kText(0.92f, 0.88f, 0.78f, 1.f);
const vec4 kDim(0.62f, 0.6f, 0.55f, 1.f);

vec4 dangerColor(int d) {
    static const vec4 c[4] = { { 0.45f, 0.95f, 0.5f, 1 }, { 1.f, 0.93f, 0.35f, 1 }, { 1.f, 0.6f, 0.15f, 1 }, { 1.f, 0.25f, 0.2f, 1 } };
    return c[clamp(d, 0, 3)];
}

// The signs of the named places: 7 x 7 squares, a bit per square, the top row first.
enum { IC_TOWN = AR_COUNT, IC_COUNT };
const uint8_t kIcon[IC_COUNT][7] = {
    { 0x08, 0x1C, 0x08, 0x08, 0x3E, 0x3E, 0x7F },     // dungeon: a grave
    { 0x55, 0x7F, 0x7F, 0x3E, 0x36, 0x36, 0x7F },     // castle: battlements over a gate
    { 0x2A, 0x3E, 0x1C, 0x1C, 0x1C, 0x1C, 0x3E },     // tower
    { 0x1C, 0x3E, 0x77, 0x63, 0x63, 0x63, 0x00 },     // caves: a mouth in the rock
    { 0x3E, 0x49, 0x08, 0x08, 0x08, 0x08, 0x08 },     // mines: a pick
    { 0x08, 0x1C, 0x3E, 0x7F, 0x36, 0x36, 0x3E },     // town: a house
};

struct Rect { float x0, y0, x1, y1; bool hits(const Rect& o) const { return x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1; } };

// A name broken at its spaces into lines no wider than `width` pixels.
std::vector<std::string> wrapped(std::string t, float width, float scale) {
    const size_t fit = (size_t)std::max(8.f, width / (6 * scale));
    std::vector<std::string> out;
    while (!t.empty()) {
        size_t cut = t.size();
        if (cut > fit) { cut = t.rfind(' ', fit); if (cut == std::string::npos || cut == 0) cut = fit; }
        out.push_back(t.substr(0, cut));
        t = cut < t.size() ? t.substr(cut + (t[cut] == ' ' ? 1 : 0)) : "";
    }
    return out;
}

void icon(Renderer* r, int which, vec2 at, float u, vec4 color, vec4 frame = vec4(0)) {
    const float h = 3.5f * u;
    if (frame.a > 0) r->hudRect(at.x - h - 2 * u, at.y - h - 2 * u, 11 * u, 11 * u, frame);
    r->hudRect(at.x - h - u, at.y - h - u, 9 * u, 9 * u, vec4(0.04f, 0.03f, 0.03f, 0.88f));
    for (int row = 0; row < 7; ++row) for (int c = 0; c < 7; ++c)
        if (kIcon[which][row] & (0x40 >> c)) r->hudRect(at.x - h + c * u, at.y - h + row * u, u, u, color);
}

// Where the hero is: an arrow pointing the way they look.
void arrow(Renderer* r, vec2 at, float yaw, float size, vec4 color) {
    const vec2 f(std::sin(yaw), std::cos(yaw)), s(f.y, -f.x);       // the map's x is the land's x, its y the land's z
    for (int pass = 0; pass < 2; ++pass) {
        const float k = pass ? size : size * 1.45f;
        const vec4 c = pass ? color : vec4(0.03f, 0.02f, 0.02f, 0.95f);
        const vec2 o = pass ? at : at - f * size * 0.08f;
        r->hudTri(o + f * k, o - f * k * 0.75f + s * k * 0.7f, o - f * k * 0.3f, c);
        r->hudTri(o + f * k, o - f * k * 0.75f - s * k * 0.7f, o - f * k * 0.3f, c);
    }
}
}

// ---------------------------------------------------------------------------
// which map shows what
// ---------------------------------------------------------------------------

// The encounter area the hero stands in (index into WorldInfo::areas), or -1.
int Game::mapArea() const {
    if (areaNow >= 0) return areaNow;
    int site = siteNow;
    if (site < 0) {                                              // the game is not keeping track (a run without creatures): the room the hero is in
        const vec3 p = player.pos;
        for (const RoomInfo& rm : info->rooms)
            if (std::fabs(p.x - rm.pos.x) < rm.half.x && std::fabs(p.z - rm.pos.z) < rm.half.y && p.y > rm.pos.y - 4.2f && p.y < rm.pos.y + rm.height) { site = rm.site; break; }
    }
    if (site >= 0) for (size_t i = 0; i < info->areas.size(); ++i) if (info->areas[i].site == site) return (int)i;
    return -1;
}

bool Game::mapAllowed() const {
    return !choosing && !packOpen && !sheetOpen && svc.keeper == 0 && !combat.on && !opt.gallery && !opt.benchmark && camp.lie <= 0;
}

static void startPic(Game::MapPic& p, uint32_t seed, vec2 lo, vec2 hi, int px, std::vector<uint8_t> mask, int cols, int rows, float cell) {
    p.lo = lo; p.hi = hi; p.w = p.h = px; p.ready = false; p.busy = true;
    p.job = std::async(std::launch::async, [seed, lo, hi, px, mask = std::move(mask), cols, rows, cell]() {
        std::vector<uint8_t> img;
        worldgen::drawMap(seed, lo, hi, px, px, img, 2);
        if (mask.empty()) return img;
        // the biome map: what lies outside the hero's stretch of country is greyed, and a dark line runs round it
        auto in = [&](float mx, float mz) {         // the cells' 0 / 1, blended between their centres: the edge runs smooth
            const float fx = mx / cell - 0.5f, fz = mz / cell - 0.5f;
            const int c0 = (int)std::floor(fx), r0 = (int)std::floor(fz);
            const float tx = fx - c0, tz = fz - r0;
            auto at = [&](int c, int r) { return c < 0 || r < 0 || c >= cols || r >= rows ? 0.f : (float)mask[(size_t)r * cols + c]; };
            return mix(mix(at(c0, r0), at(c0 + 1, r0), tx), mix(at(c0, r0 + 1), at(c0 + 1, r0 + 1), tx), tz);
        };
        const vec2 step = (hi - lo) / (float)px;
        for (int y = 0; y < px; ++y) for (int x = 0; x < px; ++x) {
            const float m = in(lo.x + (x + 0.5f) * step.x, lo.y + (y + 0.5f) * step.y);
            uint8_t* o = &img[((size_t)y * px + x) * 4];
            if (std::fabs(m - 0.5f) < 0.045f) { o[0] = 22; o[1] = 18; o[2] = 16; continue; }
            if (m >= 0.5f) continue;
            const float g = o[0] * 0.3f + o[1] * 0.55f + o[2] * 0.15f;
            for (int k = 0; k < 3; ++k) o[k] = (uint8_t)((o[k] * 0.35f + g * 0.65f) * 0.42f + 14.f);
        }
        return img;
    });
}

// The world map is begun as soon as the game runs, so it is there when M is first pressed.
void Game::startMaps() {
    maps.started = true;
    if (const char* e = getenv("VX_MAP")) { maps.script = e; const char* at = getenv("VX_MAP_AT"); maps.scriptAt = at ? (float)atof(at) : 3.f; }
    const vec2 land(world->dim.x / VOXELS_PER_METER, world->dim.z / VOXELS_PER_METER);
    startPic(maps.world, opt.seed, vec2(0), land, kWorldPx, {}, 0, 0, 0);
}

static bool pollPic(Renderer* r, Game::MapPic& p, bool wait) {
    if (!p.busy) return p.ready;
    if (!wait && p.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    const std::vector<uint8_t> img = p.job.get();
    p.tex = r->hudTexture(p.tex, p.w, p.h, img.data(), true);
    p.busy = false; p.ready = true;
    return true;
}

// The biome map: the cells of the hero's biome that hang together with the one they stand in, and the square of
// land that shows them (all of it when it is small, otherwise the part around the hero).
void Game::buildBiomeMap() {
    if (maps.world.busy || maps.biome.busy) return;              // one map is drawn at a time: they share the plan
    const int cols = info->biomeCols, rows = info->biomeRows; const float cell = info->biomeCell;
    const vec2 land(world->dim.x / VOXELS_PER_METER, world->dim.z / VOXELS_PER_METER);
    const vec2 hp(player.pos.x, player.pos.z);
    std::vector<uint8_t> mask;
    int kind = BI_NONE, key = -1;
    vec2 bLo = hp - vec2(kBiomeMin * 0.5f), bHi = hp + vec2(kBiomeMin * 0.5f);
    if (!info->biomes.empty()) {
        auto kindAt = [&](int c, int r) { return c < 0 || r < 0 || c >= cols || r >= rows ? (int)BI_NONE : (info->biomes[(size_t)r * cols + c] & 7); };
        int c0 = clamp((int)std::floor(hp.x / cell), 0, cols - 1), r0 = clamp((int)std::floor(hp.y / cell), 0, rows - 1);
        if (kindAt(c0, r0) == BI_NONE) {                         // on the water: the nearest shore's country
            int best = 1 << 20;
            for (int dr = -6; dr <= 6; ++dr) for (int dc = -6; dc <= 6; ++dc)
                if (kindAt(c0 + dc, r0 + dr) != BI_NONE && dc * dc + dr * dr < best) { best = dc * dc + dr * dr; key = (r0 + dr) * cols + c0 + dc; }
            if (key >= 0) { c0 = key % cols; r0 = key / cols; }
        }
        kind = kindAt(c0, r0);
        if (kind != BI_NONE) {
            mask.assign((size_t)cols * rows, 0);
            std::vector<int> todo{ r0 * cols + c0 };
            mask[(size_t)todo[0]] = 1; key = todo[0];
            ivec2 mn(c0, r0), mx(c0, r0);
            while (!todo.empty()) {
                const int i = todo.back(); todo.pop_back();
                const int c = i % cols, r = i / cols;
                key = std::min(key, i); mn = min(mn, ivec2(c, r)); mx = max(mx, ivec2(c, r));
                static const int dc[4] = { 1, -1, 0, 0 }, dr[4] = { 0, 0, 1, -1 };
                for (int k = 0; k < 4; ++k) {
                    const int c2 = c + dc[k], r2 = r + dr[k];
                    if (kindAt(c2, r2) != kind || mask[(size_t)r2 * cols + c2]) continue;
                    mask[(size_t)r2 * cols + c2] = 1; todo.push_back(r2 * cols + c2);
                }
            }
            bLo = vec2(mn) * cell - vec2(cell); bHi = vec2(mx + 1) * cell + vec2(cell);
        }
    }
    // the same stretch of country as last time, and the hero still well inside the square shown: the map stands
    if (maps.biome.ready && key == maps.biomeKey && kind == maps.biomeKind) {
        const vec2 lo = maps.biome.lo, hi = maps.biome.hi, in = (hi - lo) * 0.2f;
        const bool whole = lo.x <= bLo.x && lo.y <= bLo.y && hi.x >= bHi.x && hi.y >= bHi.y;
        if (whole || (hp.x > lo.x + in.x && hp.y > lo.y + in.y && hp.x < hi.x - in.x && hp.y < hi.y - in.y)) return;
    }
    const vec2 size = bHi - bLo;
    const float side = clamp(std::max(size.x, size.y), kBiomeMin, kBiomeMax);
    vec2 mid = (bLo + bHi) * 0.5f;
    for (int k = 0; k < 2; ++k) if (size[k] > side) mid[k] = clamp(hp[k], bLo[k] + side * 0.5f, bHi[k] - side * 0.5f);
    for (int k = 0; k < 2; ++k) if (land[k] > side) mid[k] = clamp(mid[k], side * 0.5f - 24.f, land[k] - side * 0.5f + 24.f);
    maps.biomeKind = kind; maps.biomeKey = key;
    maps.biomeWhole = size.x <= side && size.y <= side;
    maps.biomeMask = mask;
    startPic(maps.biome, opt.seed, mid - vec2(side * 0.5f), mid + vec2(side * 0.5f), kBiomePx, std::move(mask), cols, rows, cell);
}

// ---------------------------------------------------------------------------
// the floor plan of an encounter area, read from the voxels
// ---------------------------------------------------------------------------
void Game::buildAreaMap() {
    const double t0 = glfwGetTime();
    Maps& M = maps;
    M.nodes.clear(); M.levelY.clear(); M.area.ready = false;
    M.areaIndex = mapArea();
    if (M.areaIndex < 0) return;
    const AreaInfo& A = info->areas[(size_t)M.areaIndex];
    const VoxelWorld& w = *world;
    const ivec3 bdim = w.dim / BRICK;

    // how far the plan may reach, and where its floors may lie under the open sky
    struct Box { vec2 lo, hi; };
    std::vector<Box> open;              // a tower's floors, the castle's platform: no roof is asked for there
    vec2 lo(A.pos.x - A.radius, A.pos.z - A.radius), hi(A.pos.x + A.radius, A.pos.z + A.radius);
    float roofReach = 24.f;
    std::vector<vec3> seeds{ player.pos };
    if (A.site >= 0 && A.site < (int)info->sites.size()) {
        const SiteInfo& si = info->sites[(size_t)A.site];
        lo = hi = vec2(si.pos.x, si.pos.z);
        seeds.push_back(si.pos);                                 // the way in: the stair down, and the building over it
        open.push_back({ lo - vec2(9.f), lo + vec2(9.f) });      // round the way in the plan reaches out under the sky: an open stairwell, the ground before a cave's mouth
        for (int i = si.firstRoom; i < si.firstRoom + si.rooms && i < (int)info->rooms.size(); ++i) {
            const RoomInfo& rm = info->rooms[(size_t)i];
            const vec2 c(rm.pos.x, rm.pos.z);
            lo = min(lo, c - rm.half); hi = max(hi, c + rm.half);
            seeds.push_back(rm.pos);
            if (rm.flags & RF_FLOOR) open.push_back({ c - rm.half - vec2(1.6f), c + rm.half + vec2(1.6f) });
        }
        lo -= vec2(16.f); hi += vec2(16.f);
    } else {
        if (A.kind == AR_CASTLE) { const float h = A.radius - 17.f; lo = vec2(A.pos.x - h, A.pos.z - h); hi = vec2(A.pos.x + h, A.pos.z + h); open.push_back({ lo, hi }); }
        else roofReach = 60.f;          // the halls under the mountain are high
        for (size_t i = 0; i < info->encounters.size() && i < spotArea.size(); ++i)
            if (spotArea[i] == M.areaIndex && !(info->encounters[i].flags & ES_AIR)) seeds.push_back(info->encounters[i].pos);
    }
    const ivec2 blo = max(ivec2(floor(lo / kBrickM)), ivec2(1)), bhi = min(ivec2(ceil(hi / kBrickM)), ivec2(bdim.x, bdim.z) - 2);

    // A brick counts as solid as it would from afar: an eighth of it or more is filled (WorldStream::farEntry), so
    // land at full detail and land held as 20 cm blocks give the same plan.
    std::vector<uint8_t> memo(w.brickCap, 0);
    auto solid = [&](int x, int y, int z) -> bool {
        if (y < 0) return true;
        if (y >= bdim.y || (unsigned)x >= (unsigned)bdim.x || (unsigned)z >= (unsigned)bdim.z) return false;
        const uint32_t c = w.coarse[(size_t)w.coarseIndex(x >> 3, y >> 3, z >> 3)];
        if (entryEmpty(c)) return false;
        if (c & SOLID_BIT) return matSolid((uint8_t)(c & 0xFF));
        const uint32_t b = w.pages[(size_t)c * 512 + VoxelWorld::localIndex(x & 7, y & 7, z & 7)];
        if (entryEmpty(b)) return false;
        if (b & SOLID_BIT) return matSolid((uint8_t)(b & 0xFF));
        if (b >= w.brickCap) return false;
        uint8_t& m = memo[b];
        if (!m) { const uint8_t* v = &w.bricks[(size_t)b * 512]; int n = 0; for (int i = 0; i < 512; ++i) n += matSolid(v[i]); m = n >= 64 ? 2 : 1; }
        return m == 2;
    };
    // a square of floor to stand on: something solid underfoot and 1.4 m of room over it
    auto stand = [&](int x, int y, int z) { if (!solid(x, y - 1, z)) return false; for (int k = 0; k < 7; ++k) if (solid(x, y + k, z)) return false; return true; };
    auto roofed = [&](int x, int y, int z) {
        const int top = std::min(bdim.y, y + 7 + (int)(roofReach / kBrickM));
        for (int k = y + 7; k < top; ++k) {
            if (entryEmpty(w.coarse[(size_t)w.coarseIndex(x >> 3, k >> 3, z >> 3)])) { k |= 7; continue; }       // open air: on to the next cell up
            if (solid(x, k, z)) return true;
        }
        return false;
    };
    auto inOpen = [&](int x, int z) { const vec2 p((x + 0.5f) * kBrickM, (z + 0.5f) * kBrickM); for (const Box& b : open) if (p.x > b.lo.x && p.y > b.lo.y && p.x < b.hi.x && p.y < b.hi.y) return true; return false; };

    std::unordered_set<uint64_t> seen;
    seen.reserve(1u << 20);
    auto keyOf = [](int x, int y, int z) { return (uint64_t)(uint32_t)x | ((uint64_t)(uint32_t)z << 20) | ((uint64_t)(uint32_t)y << 40); };
    constexpr size_t kMost = 2500000;
    auto visit = [&](int x, int y, int z) {
        if (x < blo.x || z < blo.y || x > bhi.x || z > bhi.y || M.nodes.size() >= kMost) return;
        if (!seen.insert(keyOf(x, y, z)).second) return;
        const bool roof = roofed(x, y, z);
        if (!roof && !inOpen(x, z)) return;                      // out under the sky: the plan ends at the door
        MapNode n; n.x = x; n.z = z; n.y = (int16_t)y; n.level = 0;
        n.flags = (uint8_t)((roof ? 0 : MN_OPEN) | (matWater(w.get(x * 8 + 4, y * 8 + 2, z * 8 + 4)) ? MN_WATER : 0));
        M.nodes.push_back(n);
    };
    static const int kTry[13] = { 0, 1, -1, 2, -2, 3, -3, 4, -4, 5, -5, 6, -6 };
    for (const vec3& s : seeds) {
        const int x = (int)std::floor(s.x / kBrickM), z = (int)std::floor(s.z / kBrickM), y = (int)std::floor(s.y / kBrickM + 0.5f);
        for (int dy : kTry) if (stand(x, y + dy, z)) { visit(x, y + dy, z); break; }
    }
    for (size_t i = 0; i < M.nodes.size(); ++i) {
        const MapNode n = M.nodes[i];
        static const int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
        for (int k = 0; k < 4; ++k) {
            const int x = n.x + dx[k], z = n.z + dz[k];
            static const int step[6] = { 0, 1, -1, 2, -2, -3 };      // a step up of 40 cm, down of 60: stairs, not walls or pits
            for (int dy : step) if (stand(x, n.y + dy, z)) { visit(x, n.y + dy, z); break; }
        }
    }
    if (M.nodes.empty()) return;

    // the levels: the heights most of the floor lies at, from the top down
    int y0 = 1 << 30, y1 = -(1 << 30);
    ivec2 mn(1 << 30), mx(-(1 << 30));
    for (const MapNode& n : M.nodes) { y0 = std::min<int>(y0, n.y); y1 = std::max<int>(y1, n.y); mn = min(mn, ivec2(n.x, n.z)); mx = max(mx, ivec2(n.x, n.z)); }
    std::vector<float> hist((size_t)(y1 - y0 + 1), 0.f), sm(hist.size(), 0.f);
    for (const MapNode& n : M.nodes) hist[(size_t)(n.y - y0)] += 1.f;
    for (int i = 0; i < (int)hist.size(); ++i) for (int d = -2; d <= 2; ++d) if (i + d >= 0 && i + d < (int)hist.size()) sm[(size_t)i] += hist[(size_t)(i + d)] * (3 - std::abs(d));
    const float least = std::max(200.f, (float)M.nodes.size() * 9.f * 0.02f);
    std::vector<int> levels;
    for (int n = 0; n < 12; ++n) {
        int best = 0;
        for (int i = 1; i < (int)sm.size(); ++i) if (sm[(size_t)i] > sm[(size_t)best]) best = i;
        if (sm[(size_t)best] < least && !levels.empty()) break;
        levels.push_back(y0 + best);
        for (int i = std::max(0, best - 9); i <= std::min((int)sm.size() - 1, best + 9); ++i) sm[(size_t)i] = 0;
    }
    std::sort(levels.begin(), levels.end(), std::greater<int>());
    auto levelOf = [&](int y) { int b = 0; for (int i = 1; i < (int)levels.size(); ++i) if (std::abs(levels[(size_t)i] - y) < std::abs(levels[(size_t)b] - y)) b = i; return b; };
    for (MapNode& n : M.nodes) n.level = (uint8_t)levelOf(n.y);
    for (int l : levels) M.levelY.push_back(l * kBrickM);
    M.heroLevel = M.viewLevel = levelOf((int)std::floor(player.pos.y / kBrickM + 0.5f));
    M.areaStep = std::max(mx.x - mn.x, mx.y - mn.y) > 2000 ? 2 : 1;
    M.areaLo = mn - ivec2(5 * M.areaStep);
    M.area.w = (mx.x - M.areaLo.x) / M.areaStep + 6; M.area.h = (mx.y - M.areaLo.y) / M.areaStep + 6;
    M.area.lo = vec2(M.areaLo) * kBrickM;
    M.area.hi = M.area.lo + vec2((float)M.area.w, (float)M.area.h) * (kBrickM * M.areaStep);
    paintAreaMap();
    static const bool log = getenv("VX_MAP") != nullptr || getenv("VX_AREAS") != nullptr;
    if (log || opt.bot) printf("[map] %s: %zu squares of floor on %zu level(s), %d x %d, read in %.0f ms\n", A.name, M.nodes.size(), M.levelY.size(), M.area.w, M.area.h, (glfwGetTime() - t0) * 1000.0);
}

// The picture of the level looked at: its floor light, the other levels faint under it, walls as a line round the floor.
void Game::paintAreaMap() {
    Maps& M = maps;
    if (M.nodes.empty()) return;
    const int W = M.area.w, H = M.area.h;
    std::vector<uint8_t> img((size_t)W * H * 4, 0), kind((size_t)W * H, 0);
    auto px = [&](const MapNode& n) { return (size_t)((n.z - M.areaLo.y) / M.areaStep) * W + (size_t)((n.x - M.areaLo.x) / M.areaStep); };
    auto put = [&](size_t i, vec3 c) { c = clamp(c, vec3(0.f), vec3(1.f)) * 255.f; img[i * 4] = (uint8_t)c.x; img[i * 4 + 1] = (uint8_t)c.y; img[i * 4 + 2] = (uint8_t)c.z; img[i * 4 + 3] = 255; };
    const float viewY = M.levelY[(size_t)M.viewLevel];
    for (const MapNode& n : M.nodes) {                           // the other levels first
        if (n.level == M.viewLevel) continue;
        const size_t i = px(n);
        if (kind[i]) continue;
        kind[i] = 1;
        put(i, n.y * kBrickM > viewY ? vec3(0.3f, 0.25f, 0.2f) : vec3(0.17f, 0.19f, 0.25f));     // above: warm and dim; below: cold and dim
    }
    for (const MapNode& n : M.nodes) {
        if (n.level != M.viewLevel) continue;
        const size_t i = px(n);
        kind[i] = 2;
        const float up = clamp((n.y * kBrickM - viewY) / 2.4f, -1.f, 1.f);       // higher floor lighter: stairs and ramps show as a fade
        vec3 c = (n.flags & MN_WATER) ? vec3(0.24f, 0.46f, 0.74f) : ((n.flags & MN_OPEN) ? vec3(0.56f, 0.62f, 0.44f) : vec3(0.8f, 0.73f, 0.58f));
        put(i, c * (1.f + 0.3f * up));
    }
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {    // walls: the squares that touch the floor
        const size_t i = (size_t)y * W + x;
        if (kind[i]) continue;
        int near = 0;
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            const int x2 = x + dx, y2 = y + dy;
            if (x2 >= 0 && y2 >= 0 && x2 < W && y2 < H) near = std::max<int>(near, kind[(size_t)y2 * W + x2]);
        }
        if (near) put(i, near == 2 ? vec3(0.36f, 0.27f, 0.18f) : vec3(0.15f, 0.13f, 0.12f));
    }
    M.area.tex = r->hudTexture(M.area.tex, W, H, img.data(), false);
    M.area.ready = true;
}

// ---------------------------------------------------------------------------
// opening, closing, keys
// ---------------------------------------------------------------------------
void Game::openMap(int level) {
    maps.open = true;
    maps.wasCaptured = mouseCaptured;
    const bool inArea = mapArea() >= 0;
    maps.level = level >= 0 ? level : (inArea ? 2 : 1);          // the closest map there is: the area when in one, else the biome
    if (maps.level == 2 && !inArea) maps.level = 1;
    if (maps.level == 2) buildAreaMap(); else maps.areaIndex = mapArea();
    if (maps.level == 2 && maps.nodes.empty()) maps.level = 1;
    maps.biomeAsked = false;
    player.vel.x = player.vel.z = 0;
    syncInput();             // keys held on the way in are not presses of the map's own keys
}

void Game::closeMap() { maps.open = false; }

// The keys of the open map. True: the map was closed.
bool Game::mapKeys() {
    if (actPressed(input::MAP) | keyPressed(GLFW_KEY_ESCAPE)) { closeMap(); return true; }
    int want = maps.level;
    for (int k = 0; k < 3; ++k) if (keyPressed(GLFW_KEY_1 + k)) want = k;
    if (keyPressed(GLFW_KEY_LEFT) | keyPressed(GLFW_KEY_A)) want = std::max(0, maps.level - 1);
    if (keyPressed(GLFW_KEY_RIGHT) | keyPressed(GLFW_KEY_D)) want = std::min(2, maps.level + 1);
    if (want == 2 && want != maps.level) { buildAreaMap(); if (maps.nodes.empty()) want = maps.level; }
    maps.level = want;
    if (maps.level == 2 && maps.levelY.size() > 1) {
        const bool up = keyPressed(GLFW_KEY_PAGE_UP) | keyPressed(GLFW_KEY_UP) | keyPressed(GLFW_KEY_W) | keyPressed(GLFW_KEY_RIGHT_BRACKET);
        const bool dn = keyPressed(GLFW_KEY_PAGE_DOWN) | keyPressed(GLFW_KEY_DOWN) | keyPressed(GLFW_KEY_S) | keyPressed(GLFW_KEY_LEFT_BRACKET);
        const int v = clamp(maps.viewLevel + (dn ? 1 : 0) - (up ? 1 : 0), 0, (int)maps.levelY.size() - 1);
        if (v != maps.viewLevel) { maps.viewLevel = v; paintAreaMap(); }
    }
    return false;
}

// Once a frame, before anything else of the game. True while the map is open: the game stands still behind it.
bool Game::updateMap() {
    if (!maps.started) startMaps();
    pollPic(r, maps.world, false);
    pollPic(r, maps.biome, false);
    // test hook: VX_MAP="world,biome,area,down,up" opens the maps in turn VX_MAP_AT seconds in (3 by default) and
    // asks for a picture of each (VX_SHOTS=prefix writes them); "close" shuts the map again
    if (!maps.script.empty() && time >= maps.scriptAt && !choosing) {
        if (maps.scriptWait > 0) { if (--maps.scriptWait == 2 && maps.open) ++shotRequest; return maps.open; }
        const size_t c = maps.script.find(',');
        const std::string tok = maps.script.substr(0, c);
        maps.script = c == std::string::npos ? "" : maps.script.substr(c + 1);
        if (tok == "close") { closeMap(); return false; }
        if (tok == "up" || tok == "down") { maps.viewLevel = clamp(maps.viewLevel + (tok == "down" ? 1 : -1), 0, std::max(0, (int)maps.levelY.size() - 1)); paintAreaMap(); }
        else {
            openMap(tok == "world" ? 0 : tok == "biome" ? 1 : 2);
            pollPic(r, maps.world, true);
            if (maps.level == 1) { buildBiomeMap(); pollPic(r, maps.biome, true); }
            printf("[map] shows %s\n", maps.level == 0 ? "the world" : maps.level == 1 ? "the biome" : "the area");
        }
        maps.scriptWait = 5;
        return maps.open;
    }
    if (!maps.open) {
        const bool asked = actPressed(input::MAP);               // the map's key (M; rebound on the menu's controls page)
        if (asked && !combat.on && mapAllowed()) openMap(-1);     // in a fight fought in turns the same key is first aid (PartyMode.cpp)
        if (!maps.open) return false;
    }
    if (mapKeys()) return false;
    if (maps.level == 1) buildBiomeMap();
    return true;
}

// ---------------------------------------------------------------------------
// drawing
// ---------------------------------------------------------------------------
void Game::drawMap(int fbW, int fbH, float s) {
    const float m = std::floor(fbH * 0.035f);
    drawMapPage(m, m, fbW - 2 * m, fbH - 2 * m, s);
}

// The open map in a rectangle of the screen (pixels): the picture on the left, what it shows on the right.
void Game::drawMapPage(float X, float Y, float Wd, float Ht, float s) {
    Maps& M = maps;
    r->hudRect(X, Y, Wd, Ht, kPaper);
    for (int k = 0; k < 2; ++k) {                                // a thin frame
        const float o = (k ? 3.f : 0.f) * s; const vec4 c = k ? vec4(0.5f, 0.42f, 0.25f, 0.9f) : vec4(0.2f, 0.16f, 0.1f, 1);
        r->hudRect(X + o, Y + o, Wd - 2 * o, s, c); r->hudRect(X + o, Y + Ht - o - s, Wd - 2 * o, s, c);
        r->hudRect(X + o, Y + o, s, Ht - 2 * o, c); r->hudRect(X + Wd - o - s, Y + o, s, Ht - 2 * o, c);
    }
    const float pad = 10 * s;
    const float sideW = std::min(Wd * 0.3f, 216 * s);
    const float sx = X + Wd - sideW - pad;                       // the side panel
    const Rect box{ X + pad, Y + pad, sx - pad, Y + Ht - pad };  // room for the picture
    const bool inArea = mapArea() >= 0;
    const AreaInfo* A = M.level == 2 && M.areaIndex >= 0 ? &info->areas[(size_t)M.areaIndex] : nullptr;

    // The showcase places: the mega dungeons and the dwarven mines. They stand out on the world and the biome map
    // (a large framed sign, the name in large gold letters, a pointer at the map's edge when they lie outside it)
    // and the side panel lists them with how far off they are and which way.
    struct Show { const AreaInfo* a; vec3 q; int what; std::string tag; };       // what: 1 a mega dungeon, 2 the mines
    std::vector<Show> shows;
    const float pulse = 0.5f + 0.5f * std::sin((float)glfwGetTime() * 5.f);
    const vec4 kFrame(1.f, 0.78f + 0.12f * pulse, 0.25f + 0.2f * pulse, 1.f);
    if (M.level < 2) {
        std::vector<char> megaSite(info->sites.size(), 0);
        for (const RoomInfo& rm : info->rooms) if (rm.megaLevel > 0 && rm.site < megaSite.size()) megaSite[rm.site] = 1;
        for (const AreaInfo& a : info->areas) {
            const int what = a.kind == AR_MINES ? 2 : a.site >= 0 && megaSite[(size_t)a.site] ? 1 : 0;
            if (!what) continue;
            vec3 q = a.pos;
            if (a.kind == AR_DUNGEON) q = a.pos + vec3(-18.8f, 0, 0);      // the abbey's west door (the area's own place is the stair down inside)
            static const char* kWay[8] = { "NORTH", "NORTH-EAST", "EAST", "SOUTH-EAST", "SOUTH", "SOUTH-WEST", "WEST", "NORTH-WEST" };   // north is the top of the map
            const vec2 d(q.x - player.pos.x, q.z - player.pos.z);
            const float far = length(d);
            const int way = ((int)std::floor(std::atan2(d.x, -d.y) / 0.7853982f + 0.5f) % 8 + 8) % 8;
            char b[96];
            if (far < 30.f) snprintf(b, sizeof(b), "YOU ARE THERE");
            else if (far < 1000.f) snprintf(b, sizeof(b), "%.0f M %s", std::round(far / 10.f) * 10.f, kWay[way]);
            else snprintf(b, sizeof(b), "%.1f KM %s", far / 1000.f, kWay[way]);
            shows.push_back({ &a, q, what, b });
        }
        std::stable_sort(shows.begin(), shows.end(), [](const Show& x, const Show& y) { return x.what < y.what; });
    }

    // ---- the side panel: which map, its name, what the signs mean, the keys ----
    float ty = Y + pad;
    auto line = [&](const std::string& t, vec4 c, float k = 1.f) { r->hudText(sx, ty, s * k, t, c); ty += 10 * s * k; };
    static const char* kTab[3] = { "1 WORLD", "2 BIOME", "3 AREA" };
    for (float k = 0, x = sx + 3 * s; k < 3; ++k) {
        const int i = (int)k;
        const bool can = i < 2 || inArea, on = i == M.level;
        const float w = Renderer::textWidth(kTab[i], s * 1.5f) - 1.5f * s;
        if (on) r->hudRect(x - 3 * s, ty - 4 * s, w + 6 * s, 19 * s, vec4(0.5f, 0.4f, 0.2f, 0.55f));
        r->hudText(x, ty, s * 1.5f, kTab[i], on ? kGold : (can ? kText : vec4(0.4f, 0.39f, 0.36f, 1)));
        x += w + 12 * s;
    }
    ty += 26 * s;
    static const char* kThe[BI_COUNT] = { "OPEN WATER", "THE PLAINS", "THE FOREST", "THE MOUNTAINS", "THE SWAMP" };
    const int hx = info->hexAt(player.pos.x, player.pos.z);
    const int danger = hx >= 0 ? hexDanger(info->hexes[(size_t)hx]) : 0;
    const std::string title = M.level == 0 ? "THE WORLD" : M.level == 1 ? kThe[clamp(M.biomeKind, 0, BI_COUNT - 1)] : (A ? A->name : "");
    for (const std::string& part : wrapped(title, sideW, 2.f * s)) line(part, kGold, 2.f);
    ty += 4 * s;
    char buf[160];
    if (M.level == 0) {
        const vec2 land(world->dim.x / VOXELS_PER_METER, world->dim.z / VOXELS_PER_METER);
        snprintf(buf, sizeof(buf), "%.1f KM ACROSS", std::max(land.x, land.y) / 1000.f); line(buf, kText);
    } else if (M.level == 1) {
        if (hudTown || inTown(player.pos, 0.f)) { const int st = settlementAt(player.pos, 6.f); snprintf(buf, sizeof(buf), "%s: SAFE", st >= 0 ? info->settlements[(size_t)st].name : (info->townName[0] ? info->townName : "THE TOWN")); line(buf, dangerColor(0)); }
        else { snprintf(buf, sizeof(buf), "%s COUNTRY HERE", rpg::dangerName(danger)); line(buf, dangerColor(danger)); }
        if (!M.biomeWhole && M.biome.ready) line("THE PART AROUND YOU", kDim);
    } else if (A) {
        snprintf(buf, sizeof(buf), "%s  -  %s", A->kind == AR_MINES ? "DWARVEN MINES" : worldgen::areaKindName(A->kind), rpg::dangerName(A->danger));
        line(buf, dangerColor(A->danger));
        if (M.levelY.size() > 1) {
            ty += 6 * s;
            snprintf(buf, sizeof(buf), "LEVEL %d OF %zu", M.viewLevel + 1, M.levelY.size()); line(buf, kText, 1.5f);
            const float d = M.levelY[(size_t)M.viewLevel] - M.levelY[(size_t)M.heroLevel];
            if (M.viewLevel == M.heroLevel) line("YOU ARE ON THIS LEVEL", kDim);
            else { snprintf(buf, sizeof(buf), "%.0f M %s YOU", std::fabs(d), d > 0 ? "ABOVE" : "BELOW"); line(buf, kDim); }
        }
    }
    ty += 12 * s;
    r->hudRect(sx, ty, sideW, s, vec4(0.5f, 0.42f, 0.25f, 0.6f)); ty += 8 * s;
    if (!shows.empty()) {                                        // the showcase places, with the way to each
        line("SHOWCASE DUNGEONS", kGold, 1.5f); ty += 5 * s;
        for (const Show& sh : shows) {
            icon(r, sh.a->kind, vec2(sx + 6 * s, ty + 9 * s), s, dangerColor(sh.a->danger), kFrame);
            const float tx = sx + 20 * s;
            for (const std::string& part : wrapped(sh.a->name, sideW - 20 * s, s * 1.25f)) { r->hudText(tx, ty, s * 1.25f, part, vec4(1, 0.95f, 0.8f, 1)); ty += 11 * s; }
            ty += s;
            r->hudText(tx, ty, s, std::string(sh.what == 1 ? "MEGA DUNGEON, " : "DWARVEN MINES, ") + rpg::dangerName(sh.a->danger), dangerColor(sh.a->danger)); ty += 10 * s;
            r->hudText(tx, ty, s, sh.tag, kText); ty += 14 * s;
        }
        r->hudRect(sx, ty, sideW, s, vec4(0.5f, 0.42f, 0.25f, 0.6f)); ty += 8 * s;
    }
    // the signs
    auto sign = [&](int ic, const char* name, vec4 c) { icon(r, ic, vec2(sx + 5 * s, ty + 3 * s), s, c); r->hudText(sx + 16 * s, ty, s, name, kText); ty += 13 * s; };
    arrow(r, vec2(sx + 5 * s, ty + 3 * s), 2.4f, 5 * s, vec4(1, 1, 1, 1)); r->hudText(sx + 16 * s, ty, s, "YOU, AND THE WAY YOU LOOK", kText); ty += 13 * s;
    if (M.level < 2) {
        sign(IC_TOWN, "THE TOWN", dangerColor(0));
        sign(AR_CASTLE, "CASTLE", kText); sign(AR_DUNGEON, "DUNGEON", kText); sign(AR_CAVES, "CAVES", kText);
        sign(AR_TOWER, "TOWER", kText); sign(AR_MINES, "MINES", kText);
        ty += 4 * s;
        line("A SIGN'S COLOUR IS ITS DANGER:", kDim); ty += 2 * s;
        for (int d = 1; d <= 3; ++d) { r->hudRect(sx, ty, 7 * s, 7 * s, dangerColor(d)); r->hudText(sx + 16 * s, ty, s, rpg::dangerName(d), kText); ty += 11 * s; }
    } else {
        auto swatch = [&](vec3 c, const char* name) { r->hudRect(sx, ty, 7 * s, 7 * s, vec4(c, 1)); r->hudText(sx + 16 * s, ty, s, name, kText); ty += 11 * s; };
        swatch(vec3(0.8f, 0.73f, 0.58f), "FLOOR OF THIS LEVEL");
        swatch(vec3(0.56f, 0.62f, 0.44f), "UNDER THE OPEN SKY");
        swatch(vec3(0.24f, 0.46f, 0.74f), "WATER");
        swatch(vec3(0.3f, 0.25f, 0.2f), "A LEVEL ABOVE");
        swatch(vec3(0.17f, 0.19f, 0.25f), "A LEVEL BELOW");
        if (A && A->kind != AR_CASTLE) sign(AR_CAVES, "THE WAY IN", kGold);
    }
    // the keys, at the foot of the panel
    {
        float ky = Y + Ht - pad - 34 * s;
        r->hudText(sx, ky, s, "1 2 3 OR LEFT / RIGHT: WHICH MAP", kDim); ky += 11 * s;
        if (M.level == 2 && M.levelY.size() > 1) r->hudText(sx, ky, s, "UP / DOWN: THE LEVEL SHOWN", kDim);
        else if (!inArea) r->hudText(sx, ky, s, "NO AREA MAP OUT HERE", kDim);
        ky += 11 * s;
        r->hudText(sx, ky, s, "M OR ESC: CLOSE", kDim);
    }

    // ---- the picture ----
    const MapPic& P = M.level == 0 ? M.world : M.level == 1 ? M.biome : M.area;
    const float bw = box.x1 - box.x0, bh = box.y1 - box.y0;
    if (!P.ready) {
        const char* t = "THE MAP IS BEING DRAWN...";
        r->hudText(box.x0 + bw / 2 - Renderer::textWidth(t, s * 2) / 2, box.y0 + bh / 2, s * 2, t, kText);
        return;
    }
    const vec2 span = P.hi - P.lo;
    float k = std::min(bw / span.x, bh / span.y);                // pixels of the screen per meter
    if (M.level == 2) {                                          // floor plans: whole screen pixels per square, and no larger than 8
        const float per = kBrickM * M.areaStep;
        k = std::min(std::max(1.f, std::floor(k * per)), 8.f * s) / per;
        if (span.x * k > bw || span.y * k > bh) k = std::min(bw / span.x, bh / span.y);
    }
    const vec2 size = span * k, org(std::floor(box.x0 + (bw - size.x) / 2), std::floor(box.y0 + (bh - size.y) / 2));
    r->hudRect(org.x - s, org.y - s, size.x + 2 * s, size.y + 2 * s, vec4(0.2f, 0.16f, 0.1f, 1));
    if (M.level == 2) r->hudRect(org.x, org.y, size.x, size.y, vec4(0.075f, 0.068f, 0.062f, 1));
    r->hudImage(P.tex, org.x, org.y, size.x, size.y);
    const Rect pic{ org.x, org.y, org.x + size.x, org.y + size.y };
    auto at = [&](float wx, float wz) { return org + (vec2(wx, wz) - P.lo) * k; };
    auto inside = [&](vec2 p, float mrg) { return p.x > pic.x0 + mrg && p.y > pic.y0 + mrg && p.x < pic.x1 - mrg && p.y < pic.y1 - mrg; };

    // named places: their signs first, then the names where there is room
    struct Place { vec2 p; int ic; vec4 c; std::string name; bool must, faint; int show = 0; std::string tag; bool edge = false; };
    std::vector<Place> places;
    std::vector<Rect> taken;
    taken.push_back({ pic.x0, pic.y1 - 30 * s, pic.x0 + size.x * 0.22f + 14 * s, pic.y1 });       // the scale bar's corner
    const float iu = s;                                          // an icon's square
    if (M.level < 2) {
        auto mine = [&](vec3 q) {                                // biome map: does the place lie in the hero's stretch of country (or at its edge)?
            if (M.level == 0 || M.biomeMask.empty()) return true;
            const int c0 = (int)std::floor(q.x / info->biomeCell), r0 = (int)std::floor(q.z / info->biomeCell);
            for (int dr = -2; dr <= 2; ++dr) for (int dc = -2; dc <= 2; ++dc) {
                const int c = c0 + dc, rw = r0 + dr;
                if (c >= 0 && rw >= 0 && c < info->biomeCols && rw < info->biomeRows && M.biomeMask[(size_t)rw * info->biomeCols + c]) return true;
            }
            return false;
        };
        if (info->townHalf > 0) places.push_back({ at(info->town.x, info->town.z), IC_TOWN, dangerColor(0), info->townName[0] ? info->townName : "THE TOWN", true, !mine(info->town) });
        for (const SettlementInfo& st : info->settlements)       // a chaotic settlement shows as risky, an abandoned one grey
            places.push_back({ at(st.pos.x, st.pos.z), IC_TOWN, st.ruined ? vec4(0.6f, 0.6f, 0.6f, 1.f) : dangerColor(st.alignment == worldgen::AL_CHAOTIC ? 2 : 0), st.name, true, !mine(st.pos) });
        if (M.level == 1) for (const PoiInfo& q : info->pois) {  // the biome map names the points of interest of its hexes
            if (q.settlement != -1 || q.location == worldgen::PL_TOWER || q.location == worldgen::PL_KEEP || !mine(q.pos)) continue;
            places.push_back({ at(q.pos.x, q.pos.z), AR_CAVES, vec4(0.78f, 0.74f, 0.62f, 1.f), worldgen::poiLocationName(q.location), false, false });
        }
        for (const AreaInfo& a : info->areas) {
            vec3 q = a.pos;
            if (a.kind == AR_DUNGEON) q = a.pos + vec3(-18.8f, 0, 0);      // the abbey's west door (the area's own place is the stair down inside)
            const Show* sh = nullptr;
            for (const Show& o : shows) if (o.a == &a) sh = &o;
            if (sh) places.push_back({ at(q.x, q.z), a.kind, dangerColor(a.danger), a.name, true, false, sh->what, sh->what == 1 ? "MEGA DUNGEON" : "DWARVEN MINES" });
            else places.push_back({ at(q.x, q.z), a.kind, dangerColor(a.danger), a.name, M.level == 1 || a.kind != AR_TOWER, !mine(q) });
        }
    } else if (A) {
        vec3 q = A->pos;
        if (A->site >= 0) { const SiteInfo& si = info->sites[(size_t)A->site]; q = si.pos; }
        if (A->kind != AR_CASTLE) places.push_back({ at(q.x, q.z), AR_CAVES, kGold, "THE WAY IN", true, false });
    }
    for (int pass = 0; pass < 2; ++pass) for (Place& pl : places) {         // the showcase places last, over the others
        if ((pl.show != 0) != (pass == 1)) continue;
        if (pl.show) {
            const float u = 2 * iu;
            if (!inside(pl.p, 6 * u)) {                          // outside this map: a pointer at its edge, the way it lies
                const Rect in{ pic.x0 + 12 * s, pic.y0 + 12 * s, pic.x1 - 12 * s, pic.y1 - 12 * s };
                const vec2 h = at(player.pos.x, player.pos.z), from(clamp(h.x, in.x0, in.x1), clamp(h.y, in.y0, in.y1)), d = pl.p - from;    // seen from the hero
                const float fx = d.x > 0 ? (in.x1 - from.x) / d.x : d.x < 0 ? (in.x0 - from.x) / d.x : 1.f;
                const float fy = d.y > 0 ? (in.y1 - from.y) / d.y : d.y < 0 ? (in.y0 - from.y) / d.y : 1.f;
                pl.p = from + d * clamp(std::min(fx, fy), 0.f, 1.f); pl.edge = true;
                for (const Show& o : shows) if (pl.name == o.a->name) pl.tag += ", " + o.tag;
                arrow(r, pl.p, std::atan2(d.x, d.y), 8 * s, kFrame);
                taken.push_back({ pl.p.x - 10 * s, pl.p.y - 10 * s, pl.p.x + 10 * s, pl.p.y + 10 * s });
                continue;
            }
            icon(r, pl.ic, pl.p, u, pl.c, kFrame);
            taken.push_back({ pl.p.x - 5.5f * u, pl.p.y - 5.5f * u, pl.p.x + 5.5f * u, pl.p.y + 5.5f * u });
            continue;
        }
        if (!inside(pl.p, 5 * iu)) { pl.ic = -1; continue; }
        if (pl.faint) pl.c = vec4(vec3(pl.c) * 0.6f, 0.8f);
        icon(r, pl.ic, pl.p, iu, pl.c);
        taken.push_back({ pl.p.x - 5 * iu, pl.p.y - 5 * iu, pl.p.x + 5 * iu, pl.p.y + 5 * iu });
    }
    // the hero
    const vec2 hp = at(player.pos.x, player.pos.z);
    const bool heroShown = inside(hp, 2 * s);
    if (heroShown) taken.push_back({ hp.x - 8 * s, hp.y - 8 * s, hp.x + 8 * s, hp.y + 8 * s });
    for (int pass = 0; pass < 3; ++pass) for (const Place& pl : places) {       // the showcase places first, then the names that must stand, then the towers where room is left
        if (pl.ic < 0 || (pl.show ? 0 : pl.must ? 1 : 2) != pass || (pl.faint && M.level == 1)) continue;
        const float ns = pl.show ? (pl.edge ? 1.5f : 2.f) * s : s;                // a showcase place: large letters and a second line saying what it is
        const float tw = std::max(Renderer::textWidth(pl.name, ns), pl.show ? Renderer::textWidth(pl.tag, s) : 0.f);
        const float th = pl.show ? 7 * ns + 10 * s : 7 * s, g = pl.show ? (pl.edge ? 13 * s : 14 * iu) : 8 * iu;
        const float pd = pl.show ? 4 * s : 2 * s;                                 // the dark plate reaches this far past the letters
        // Under the sign, over it, beside it, then the same shifted along: the first place that covers nothing. Where
        // there is none a tower goes without its name and the others take the place that covers least.
        Rect rc{};
        float best = 1e30f;
        auto attempt = [&](float px, float py) {
            if (best <= 0) return;
            const float qx = clamp(px, pic.x0 + pd + s, std::max(pic.x0 + pd + s, pic.x1 - tw - pd - s)), qy = clamp(py, pic.y0 + pd + s, pic.y1 - th - pd - s);
            const Rect c{ qx - pd, qy - pd, qx + tw + pd, qy + th + pd };
            float over = 0;
            for (const Rect& o : taken) if (c.hits(o)) over += (std::min(c.x1, o.x1) - std::max(c.x0, o.x0)) * (std::min(c.y1, o.y1) - std::max(c.y0, o.y0));
            if (over < best) { best = over; rc = c; }
        };
        static const float along[] = { 0.5f, 0.3f, 0.7f, 0.12f, 0.88f };
        for (float f : along) {
            attempt(pl.p.x - tw * f, pl.p.y + g); attempt(pl.p.x - tw * f, pl.p.y - g - th);
            if (f == 0.5f) { attempt(pl.p.x + g, pl.p.y - th / 2); attempt(pl.p.x - g - tw, pl.p.y - th / 2); }
            if (!pl.must) break;
        }
        if (pl.show) for (float f : along) {                     // still no room: a row further off
            const float row = th + 2 * pd + 3 * s;
            attempt(pl.p.x - tw * f, pl.p.y + g + row); attempt(pl.p.x - tw * f, pl.p.y - g - th - row);
        }
        if (best > 0 && !pl.must) continue;
        taken.push_back(rc);
        if (pl.show) {
            r->hudRect(rc.x0 - s, rc.y0 - s, rc.x1 - rc.x0 + 2 * s, rc.y1 - rc.y0 + 2 * s, kFrame);
            r->hudRect(rc.x0, rc.y0, rc.x1 - rc.x0, rc.y1 - rc.y0, vec4(0.05f, 0.035f, 0.03f, 0.94f));
            r->hudText(rc.x0 + pd + (tw - Renderer::textWidth(pl.name, ns)) / 2 + ns / 2, rc.y0 + pd, ns, pl.name, kGold, false);
            r->hudText(rc.x0 + pd + (tw - Renderer::textWidth(pl.tag, s)) / 2 + s / 2, rc.y0 + pd + 3 * s + 7 * ns, s, pl.tag, pl.c, false);
            continue;
        }
        r->hudRect(rc.x0, rc.y0, rc.x1 - rc.x0, rc.y1 - rc.y0, vec4(0.04f, 0.03f, 0.03f, 0.72f));
        r->hudText(rc.x0 + 2 * s, rc.y0 + 2 * s, s, pl.name, pl.must ? vec4(1, 0.95f, 0.8f, 1) : kText, false);
    }
    // the others of a party, then the hero's arrow over everything
    if (partyOn) for (int h = 0; h < HERO_COUNT; ++h) {
        if (h == hero || !heroUp(h)) continue;
        const vec2 q = at(heroActor(h).pos.x, heroActor(h).pos.z);
        if (inside(q, 2 * s)) { r->hudRect(q.x - 3 * s, q.y - 3 * s, 6 * s, 6 * s, vec4(0, 0, 0, 0.9f)); r->hudRect(q.x - 2 * s, q.y - 2 * s, 4 * s, 4 * s, vec4(0.6f, 0.85f, 1, 1)); }
    }
    if (heroShown) {
        const bool here = M.level < 2 || M.viewLevel == M.heroLevel;
        arrow(r, hp, camYaw, (5.5f + pulse * 1.2f) * s, here ? vec4(1, 1, 1, 1) : vec4(0.6f, 0.6f, 0.6f, 0.85f));
    }
    // the scale: a bar of a round number of meters
    {
        static const float nice[] = { 2, 5, 10, 20, 50, 100, 200, 500, 1000 };
        float len = nice[0];
        for (float n : nice) if (n * k < size.x * 0.22f) len = n;
        const float bx = pic.x0 + 8 * s, by = pic.y1 - 14 * s, bl = len * k;
        snprintf(buf, sizeof(buf), "%.0f M", len);
        r->hudRect(bx - 3 * s, by - 12 * s, std::max(bl, Renderer::textWidth(buf, s)) + 6 * s, 20 * s, vec4(0.04f, 0.03f, 0.03f, 0.72f));
        r->hudText(bx, by - 9 * s, s, buf, kText, false);
        r->hudRect(bx, by + 2 * s, bl, 2 * s, kText); r->hudRect(bx, by, s, 6 * s, kText); r->hudRect(bx + bl - s, by, s, 6 * s, kText);
    }
}
