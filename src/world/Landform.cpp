// The lie of the land: a height field for the whole island, shaped by the methods of terrain modelling that are
// freely published.
//   1. The raw land is laid out from the plan: level ground round the sites and the water, plains and hill country
//      chosen by slow noise, foothills that rise toward the ranges, and the ranges themselves. The noise is read
//      through a warped domain (Quilez) and the crests are ridged noise (Musgrave), so nothing lies on a grid.
//   2. Running water wears it. Every cell drains to the sea, a lake, a river or a swamp: the order is found by a
//      priority flood from those outlets (Barnes, Lehman, Mulla 2014), which also carries the water out of hollows.
//      The stream-power law (the ground falls by K * A^m * S, A = the land draining through the cell, S = the slope)
//      is solved implicitly from the outlets upward in that order (Braun and Willett 2013), so a step can be long.
//      This is what cuts branching valleys into the flanks and leaves spurs and ridges between them.
//   3. Scree: where a slope is steeper than loose rock can lie, the excess slides to the cell below (thermal
//      erosion, Musgrave, Kolb and Mace 1989), and a little creep rounds the crests of the hills.
//   4. Where enough land drains through a cell a brook runs. The brooks are followed down to their outlet and kept
//      as lines with the level of their water, which only ever falls on the way.
// This file is compiled without floating point contraction and uses no library function but sqrt, so the same seed
// wears into the same land on every machine.
#include "world/WorldPlan.h"
#include "world/WorldMap.h"
#include "core/Noise.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <queue>

using namespace glm;
using noise::perlin2; using noise::fbm2;

namespace worldgen {

namespace {
const float kCell = 4.f;                 // meters between the points of the height field
const float kBrookCell = 8.f, kBrookReach = 6.f;

inline float segParam(vec2 p, vec2 a, vec2 b) { vec2 ab = b - a; return clamp(dot(p - a, ab) / std::max(dot(ab, ab), 1e-8f), 0.f, 1.f); }
float rectDist(vec2 q, vec2 lo, vec2 hi) { vec2 d = max(max(lo - q, q - hi), vec2(0.f)); return length(d); }
}

float Plan::landAt(float x, float z) const {
    // Catmull-Rom over the 4 x 4 points around (x, z): the ground has no creases at the cells' edges
    float fx = clamp(x / kCell, 1.f, (float)lgx - 2.001f), fz = clamp(z / kCell, 1.f, (float)lgz - 2.001f);
    int ix = (int)fx, iz = (int)fz;
    float tx = fx - ix, tz = fz - iz;
    auto w = [](float t, float* o) {
        float t2 = t * t, t3 = t2 * t;
        o[0] = -0.5f * t3 + t2 - 0.5f * t; o[1] = 1.5f * t3 - 2.5f * t2 + 1.f; o[2] = -1.5f * t3 + 2.f * t2 + 0.5f * t; o[3] = 0.5f * t3 - 0.5f * t2;
    };
    float wx[4], wz[4];
    w(tx, wx); w(tz, wz);
    float h = 0;
    for (int j = 0; j < 4; ++j) {
        const float* r = &landH[(size_t)(iz - 1 + j) * lgx + ix - 1];
        h += wz[j] * (wx[0] * r[0] + wx[1] * r[1] + wx[2] * r[2] + wx[3] * r[3]);
    }
    return h;
}

bool Plan::brookAt(float x, float z, float& d, float& waterY, float& halfWidth, vec2* flow) const {
    if (brookCells.empty()) return false;
    int cx = (int)(x * (1.f / kBrookCell)), cz = (int)(z * (1.f / kBrookCell));
    if (cx < 0 || cz < 0 || cx >= bkx || cz >= bkz) return false;
    const std::vector<uint32_t>& cell = brookCells[(size_t)cz * bkx + cx];
    if (cell.empty()) return false;
    vec2 p(x, z);
    float best = kBrookReach * kBrookReach; int bi = -1; float bt = 0;
    for (uint32_t i : cell) {
        const Brook& b = brooks[i];
        float t = segParam(p, b.a, b.b);
        vec2 e = p - (b.a + (b.b - b.a) * t);
        float d2 = dot(e, e);
        if (d2 < best) { best = d2; bi = (int)i; bt = t; }
    }
    if (bi < 0) return false;
    const Brook& b = brooks[bi];
    // The water comes down in steps of a hand's breadth, a little fall and then a level reach: one step for every
    // voxel of fall would show as a ladder of lines across the stream.
    d = std::sqrt(best); waterY = std::floor(mix(b.ya, b.yb, bt) * 10.f + 0.5f) * 0.1f; halfWidth = mix(b.wa, b.wb, bt);
    if (waterY < kWaterLevel + 0.1f) waterY = kWaterLevel;
    if (flow) { vec2 f = b.b - b.a; float l = length(f); *flow = l > 1e-5f ? f / l : vec2(1, 0); }
    return true;
}

void Plan::buildLand() {
    landH.clear(); brooks.clear(); brookCells.clear(); lgx = lgz = 0;
    if (island <= 0 || hillMask.empty()) return;
    lgx = (int)std::ceil(sizeX / kCell) + 1; lgz = (int)std::ceil(sizeZ / kCell) + 1;
    const int nx = lgx, nz = lgz; const size_t N = (size_t)nx * nz;
    std::vector<float> H(N), hard(N, 0.f);
    std::vector<uint8_t> high(N, 0);                 // above the wall of crags: no brook is drawn there (its bed would be a way through the wall)
    std::vector<uint8_t> kind(N, 0);                 // 0 land that wears, 1 outlet (water: its level is fixed), 2 a site (fixed, and no water runs over it)

    auto maskAt = [&](float x, float z) {
        float fx = clamp(x / 8.f - 0.5f, 0.f, (float)hmx - 1.001f), fz = clamp(z / 8.f - 0.5f, 0.f, (float)hmz - 1.001f);
        int ix = (int)fx, iz = (int)fz; float tx = fx - ix, tz = fz - iz;
        const float* m = &hillMask[(size_t)iz * hmx + ix];
        float v = mix(mix(m[0], m[1], tx), mix(m[hmx], m[hmx + 1], tx), tz);
        return v * v * (3.f - 2.f * v);
    };
    // distance to the nearest river, from a coarse index of its own (the plan's is built later)
    LineIndex water;
    {
        std::vector<const std::vector<vec2>*> lines = { &riverIn, &riverMid, &riverOut };
        for (const auto& t : streams) lines.push_back(&t);
        water.cell = 8.f;
        water.build(lines, sizeX, sizeZ, 24.f);
    }

    // ---- 1. the raw land ----
    for (int z = 0; z < nz; ++z) for (int x = 0; x < nx; ++x) {
        const size_t i = (size_t)z * nx + x;
        float mx = x * kCell, mz = z * kCell;
        vec2 q(mx, mz);
        float base = 12.f + relief * fbm2(mx * 0.03f, mz * 0.03f, 4);
        float m = maskAt(mx, mz);
        float crest = 0, passAmt = 0;
        float ra = rangeAmount(mx, mz, &crest, &passAmt);
        float open = passAmt * std::sqrt(passAmt);
        float h = base;
        if (m > 0.f) {
            // the domain is warped: the hills lean and curl instead of lying like eggs in a box
            float wx = mx + 70.f * fbm2(mx * 0.0031f + 11.f, mz * 0.0031f + 47.f, 2), wz = mz + 70.f * fbm2(mx * 0.0031f + 83.f, mz * 0.0031f + 29.f, 2);
            // plains here, hill country there; and the land rises toward a range long before its foot
            float country = smoothstep(-0.22f, 0.3f, fbm2(wx * 0.0021f + 5.f, wz * 0.0021f + 77.f, 2));
            // a hand-drawn world says where the hills are; its plains still roll a little, here more and there less
            if (user) country = mix(0.05f + 0.3f * country, 1.f, smoothstep(0.12f, 0.8f, user->at(user->hills, mx, mz)));
            float rd = ranges.empty() ? 1e9f : rangeDist(q);
            float foot = 1.f - smoothstep(-40.f, 340.f, rd);
            float n1 = fbm2(wx * 0.0052f + 5.f, wz * 0.0052f + 77.f, 4), n2 = fbm2(wx * 0.0135f + 91.f, wz * 0.0135f, 3);
            float swell = smoothstep(-0.45f, 0.55f, n1);
            float amp = 2.2f + 15.f * country + 9.f * foot * (0.55f + 0.45f * country);
            float hills = amp * (swell * (0.8f + 0.45f * n2) + 0.14f * smoothstep(-0.1f, 0.6f, n2));
            hills += 17.f * foot * std::sqrt(foot) * (0.75f + 0.5f * fbm2(wx * 0.004f + 33.f, wz * 0.004f, 2));      // the apron: the range stands on a broad swell of high ground
            hills *= 1.f - 0.45f * smoothstep(0.2f, 0.9f, ra);                // toward the crest the range itself is the land
            hills *= 1.f - 0.8f * open;
            h += m * std::max(hills, 0.f);
        }
        if (ra > 0.f) {
            float rae = ra * mix(1.f, 0.34f, open);
            float wx = mx + 26.f * fbm2(mx * 0.008f + 3.f, mz * 0.008f + 61.f, 2), wz = mz + 26.f * fbm2(mx * 0.008f + 57.f, mz * 0.008f + 7.f, 2);
            float peaks = 0.5f + 0.5f * smoothstep(-0.3f, 0.35f, fbm2(mx * 0.016f + 40.f, mz * 0.016f + 9.f, 2));
            // (the flank is hollow: long gentle slopes below, steepening to the crest)
            float rh = rae * (0.22f + 0.78f * rae) * (crest * peaks + 7.f * rae * noise::ridged2(wx * 0.022f + 5.f, wz * 0.022f, 4) * (1.f - 0.7f * open) + 3.f * fbm2(wx * 0.06f, wz * 0.06f, 3) * (1.f - 0.8f * open));
            h += std::min(std::max(rh, 0.f), 64.f);
            hard[i] = smoothstep(0.3f, 0.85f, ra);
            high[i] = ra > kCragAt - 0.06f;                            // the rock of the high crests wears slowly
        }
        H[i] = std::min(h, 77.f);
        // what is fixed
        float co = coast(mx, mz);
        int which = -1;
        float ld = lakeDist(mx, mz, &which);
        bool wet = co < 8.f || ld < 3.f || water.dist(q) < 4.5f || (!swamps.empty() && swampIn(mx, mz) > 3.f);
        bool site = castleBox(mx, mz) < 21.f
                 || length(q - circle) < 14.f || length(q - spawn) < 12.f || towerDist(q) < 16.f || townBox(mx, mz) < 14.f
                 || rectDist(q, paddock - vec2(10, 10), paddock + vec2(10, 10)) < 1.f || rectDist(q, graveyard - vec2(10, 10), graveyard + vec2(10, 10)) < 1.f;
        for (const Tor& t : tors) site = site || length(q - t.c) < t.outer + 6.f;
        for (vec2 ab : abbeys) site = site || rectDist(q, ab + vec2(-40, -30), ab + vec2(62, 37)) < 1.f;
        for (const CaveSite& c : caves) site = site || length(q - c.hill) < 62.f;
        for (const CitySite& c : cities) {
            vec2 uv = c.toCity(q);
            site = site || c.mountainAmount(mx, mz) > 0.f || (uv.x > -40.f && uv.x < 40.f && std::fabs(uv.y) < 26.f);
        }
        if (site) kind[i] = 2;
        else if (wet) { kind[i] = 1; H[i] = std::min(H[i], kWaterLevel + 0.3f); }
    }
    for (int z = 0; z < nz; ++z) for (int x = 0; x < nx; ++x) if (x == 0 || z == 0 || x == nx - 1 || z == nz - 1) { size_t i = (size_t)z * nx + x; if (kind[i] == 0) kind[i] = 1; }

    // ---- 2 and 3. wear ----
    const std::vector<float> H0 = H;
    const int dxs[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, dzs[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    const float dist[8] = { kCell, kCell, kCell, kCell, kCell * 1.41421356f, kCell * 1.41421356f, kCell * 1.41421356f, kCell * 1.41421356f };
    std::vector<int> recv(N), order; order.reserve(N);
    std::vector<float> key(N), area(N), tmp(N);
    std::vector<uint8_t> seen(N);
    struct Node { float k; int i; bool operator<(const Node& o) const { return k > o.k || (k == o.k && i > o.i); } };
    // The drainage: cells are reached from the outlets upward, lowest first. A hollow fills to its brim (key = the
    // level of the water in it), so every cell has a way down. Each drains to the steepest way down among the cells
    // reached before it.
    uint32_t salt = seed * 7919u + 1u;
    auto drain = [&](bool rain) {
        // (the same chances in every round: a channel stays where it was first cut)
        std::priority_queue<Node> pq;
        order.clear();
        for (size_t i = 0; i < N; ++i) { seen[i] = 0; recv[i] = (int)i; if (kind[i] == 1) { key[i] = H[i]; seen[i] = 1; pq.push({ H[i], (int)i }); } }
        while (!pq.empty()) {
            Node c = pq.top(); pq.pop();
            int x = c.i % nx, z = c.i / nx;
            if (kind[c.i] != 1) {
                float best = -1e9f; int br = c.i;
                for (int k = 0; k < 8; ++k) {
                    int xx = x + dxs[k], zz = z + dzs[k];
                    if (xx < 0 || zz < 0 || xx >= nx || zz >= nz) continue;
                    int n = zz * nx + xx;
                    if (seen[n] != 2) continue;
                    float s = (key[c.i] - key[n]) / dist[k];
                    // (rho8, Fairfield and Leymarie 1991: the slope to a diagonal neighbour is weighed by chance, so
                    // that on an even slope the water runs the true way on average and not along the lines of the grid)
                    if (k >= 4) s *= 1.41421356f / (2.f - noise::hashToFloat(noise::hash32((uint32_t)c.i * 2654435761u + salt)));
                    if (s > best) { best = s; br = n; }
                }
                recv[c.i] = br;
            }
            seen[c.i] = 2; order.push_back(c.i);
            for (int k = 0; k < 8; ++k) {
                int xx = x + dxs[k], zz = z + dzs[k];
                if (xx < 0 || zz < 0 || xx >= nx || zz >= nz) continue;
                int n = zz * nx + xx;
                if (seen[n] || kind[n] == 2) continue;
                // (across the level water of a filled hollow the way out is found by chance, not along the grid)
                seen[n] = 1; key[n] = std::max(H[n], c.k + dist[k] * (0.0001f + 0.0012f * noise::hashToFloat(noise::hash32((uint32_t)n * 2246822519u + salt))));
                pq.push({ key[n], n });
            }
        }
        // the land that drains through each cell; more rain falls on the heights
        for (size_t i = 0; i < N; ++i) area[i] = kind[i] == 0 ? kCell * kCell * (rain ? 1.f + 1.5f * smoothstep(18.f, 50.f, H[i]) : 1.f) : 0.f;
        for (size_t k = order.size(); k-- > 0;) { int i = order[k]; if (recv[i] != i) area[recv[i]] += area[i]; }
    };
    int rounds = 48;
    if (const char* e = getenv("VX_LAND_ROUNDS")) rounds = std::atoi(e);
    const float kErode = 0.006f;
    for (int it = 0; it < rounds; ++it) {
        drain(false);
        for (int i : order) {
            int r = recv[i];
            if (kind[i] != 0 || r == i) continue;
            int dx = i % nx - r % nx, dz = i / nx - r / nx;
            float d = (dx != 0 && dz != 0) ? kCell * 1.41421356f : kCell;
            // (water gathers before it cuts: a slope that drains only itself is left to the creep, or every slope
            // would be scored with rills along the lines of the grid)
            if (area[i] < 480.f) continue;
            float c = kErode * (1.f - 0.7f * hard[i]) * std::sqrt(area[i] - 480.f) * kCell / d;
            H[i] = (H[i] + c * H[r]) / (1.f + c);
        }
        // scree: no slope of loose ground stands steeper than about 37 degrees, bare rock up to about 55
        for (int z = 1; z < nz - 1; ++z) for (int x = 1; x < nx - 1; ++x) {
            int i = z * nx + x;
            if (kind[i] != 0) continue;
            float talus = mix(0.75f, 1.45f, hard[i]);
            float worst = 0; int wn = -1;
            for (int k = 0; k < 8; ++k) { int n = i + dxs[k] + dzs[k] * nx; float ex = H[i] - H[n] - talus * dist[k]; if (ex > worst) { worst = ex; wn = n; } }
            if (wn >= 0) { float mv = 0.25f * worst; H[i] -= mv; if (kind[wn] == 0) H[wn] += mv; }
        }
        // creep: soil moves slowly downhill, which rounds the hill tops and softens the lips of the valleys
        tmp = H;
        for (int z = 1; z < nz - 1; ++z) for (int x = 1; x < nx - 1; ++x) {
            int i = z * nx + x;
            if (kind[i] != 0) continue;
            float lap = tmp[i - 1] + tmp[i + 1] + tmp[i - nx] + tmp[i + nx] - 4.f * tmp[i];
            H[i] += 0.035f * (1.f - 0.8f * hard[i]) * lap;
        }
    }

    // Round a site the land is left as it was laid out and the wear fades in over some forty meters: no site
    // is left standing on a pedestal with a ditch round it.
    {
        std::vector<float> ds(N, 1e9f);
        for (size_t i = 0; i < N; ++i) if (kind[i] == 2) ds[i] = 0.f;
        for (int pass = 0; pass < 2; ++pass) {                                // a chamfer distance, forward and back
            for (int z = 1; z < nz - 1; ++z) for (int x = 1; x < nx - 1; ++x) { int i = z * nx + x; ds[i] = std::min(std::min(ds[i], ds[i - 1] + 1.f), std::min(std::min(ds[i - nx] + 1.f, ds[i - nx - 1] + 1.4142f), ds[i - nx + 1] + 1.4142f)); }
            for (int z = nz - 2; z > 0; --z) for (int x = nx - 2; x > 0; --x) { int i = z * nx + x; ds[i] = std::min(std::min(ds[i], ds[i + 1] + 1.f), std::min(std::min(ds[i + nx] + 1.f, ds[i + nx + 1] + 1.4142f), ds[i + nx - 1] + 1.4142f)); }
        }
        for (size_t i = 0; i < N; ++i) if (kind[i] == 0 && ds[i] < 10.f) { float t = ds[i] / 10.f; H[i] = mix(H0[i], H[i], t * t * (3.f - 2.f * t)); }
    }

    // ---- 4. the brooks ----
    drain(true);
    float need = 26000.f;                           // square meters of land (weighed by its rain) that keep a brook running
    if (const char* e = getenv("VX_BROOK_AREA")) need = (float)std::atof(e);
    std::vector<uint8_t> wetCell(N, 0), taken(N, 0);
    for (size_t i = 0; i < N; ++i) wetCell[i] = kind[i] == 0 && !high[i] && area[i] > need;
    std::vector<uint8_t> fed(N, 0);                 // a brook cell with a brook cell above it is no spring
    for (size_t i = 0; i < N; ++i) if (wetCell[i] && recv[i] != (int)i && wetCell[recv[i]]) fed[recv[i]] = 1;
    struct Pt { vec2 p; float y, w; };
    std::vector<std::vector<Pt>> lines;
    // the longest first, so that the main stream is one line and the others join it
    std::vector<int> springs;
    for (size_t i = 0; i < N; ++i) if (wetCell[i] && !fed[i]) springs.push_back((int)i);
    std::vector<int> lenTo(N, 0);
    for (int i : order) if (recv[i] != i) lenTo[i] = lenTo[recv[i]] + 1;
    std::sort(springs.begin(), springs.end(), [&](int a, int b) { return lenTo[a] != lenTo[b] ? lenTo[a] > lenTo[b] : a < b; });
    for (int s : springs) {
        std::vector<Pt> l;
        int i = s; float y = H[i];
        for (;;) {
            y = std::min(y, H[i]);
            float hw = clamp(0.3f + 0.0021f * std::sqrt(area[i]), 0.45f, 1.5f);
            l.push_back({ vec2((i % nx) * kCell, (i / nx) * kCell), y, hw });
            if (kind[i] != 0 || recv[i] == i) break;                         // reached the water
            if (taken[i] && i != s) break;                                    // joined a brook that is already drawn
            taken[i] = 1;
            i = recv[i];
        }
        if (l.size() < 6) continue;
        bool toWater = kind[i] == 1;
        if (toWater) {                                                        // the last stretch comes down to the level of the water it runs into, and on into it
            size_t n = l.size();
            vec2 dir = l[n - 1].p - l[n - 2].p; dir /= std::max(length(dir), 1e-3f);
            l.push_back({ l[n - 1].p + dir * 7.f, kWaterLevel, l[n - 1].w });
            l.push_back({ l[n - 1].p + dir * 14.f, kWaterLevel, l[n - 1].w });
            n = l.size();
            for (size_t k = 0; k < std::min<size_t>(7, n); ++k) { Pt& q = l[n - 1 - k]; q.y = std::min(q.y, kWaterLevel + 0.02f + 0.07f * (float)(k * k)); }
        }
        for (size_t k = 1; k < l.size(); ++k) l[k].y = std::min(l[k].y, l[k - 1].y);                 // the water never rises on its way down
        // two rounds of corner cutting turn the steps of the grid into bends
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<Pt> o; o.reserve(l.size() * 2);
            o.push_back(l.front());
            for (size_t k = 0; k + 1 < l.size(); ++k) {
                const Pt& a = l[k]; const Pt& b = l[k + 1];
                o.push_back({ mix(a.p, b.p, 0.25f), mix(a.y, b.y, 0.25f), mix(a.w, b.w, 0.25f) });
                o.push_back({ mix(a.p, b.p, 0.75f), mix(a.y, b.y, 0.75f), mix(a.w, b.w, 0.75f) });
            }
            o.push_back(l.back());
            l.swap(o);
        }
        // and the line wanders a little: a brook on gentle ground is never straight
        for (size_t k = 1; k + 1 < l.size(); ++k) {
            vec2 q = l[k].p;
            float fade = std::min(1.f, std::min((float)k, (float)(l.size() - 1 - k)) / 6.f);
            l[k].p += fade * 2.6f * vec2(fbm2(q.x * 0.045f + 17.f, q.y * 0.045f + 3.f, 2), fbm2(q.x * 0.045f + 5.f, q.y * 0.045f + 41.f, 2));
        }
        l.front().w = 0.25f;                                                  // a spring
        lines.push_back(std::move(l));
    }
    bkx = (int)std::ceil(sizeX / kBrookCell); bkz = (int)std::ceil(sizeZ / kBrookCell);
    brookCells.assign((size_t)bkx * bkz, {});
    float total = 0;
    for (const auto& l : lines) for (size_t k = 0; k + 1 < l.size(); ++k) {
        Brook b{ l[k].p, l[k + 1].p, l[k].y, l[k + 1].y, l[k].w, l[k + 1].w };
        total += length(b.b - b.a);
        vec2 lo = min(b.a, b.b) - vec2(kBrookReach), hi = max(b.a, b.b) + vec2(kBrookReach);
        for (int z = std::max(0, (int)(lo.y / kBrookCell)); z <= std::min(bkz - 1, (int)(hi.y / kBrookCell)); ++z)
            for (int x = std::max(0, (int)(lo.x / kBrookCell)); x <= std::min(bkx - 1, (int)(hi.x / kBrookCell)); ++x) brookCells[(size_t)z * bkx + x].push_back((uint32_t)brooks.size());
        brooks.push_back(b);
    }
    if (const char* e = getenv("VX_LAND_DUMP")) {       // the drainage as a picture (one cell a pixel): brighter = more land drains through
        if (FILE* f = fopen(e, "wb")) {
            fprintf(f, "P5\n%d %d\n255\n", nx, nz);
            for (size_t i = 0; i < N; ++i) { float a = area[i] / 16.f, v = 0; while (a > 1.f && v < 250.f) { a *= 0.5f; v += 14.f; } fputc((int)v, f); }
            fclose(f);
        }
    }
    landH.swap(H);
    if (getenv("VX_PLAN_DEBUG")) {
        float top = 0; for (float v : landH) top = std::max(top, v);
        printf("[plan] land worn in %d rounds: highest point %.1f m, %zu brooks, %.0f m of running water\n", rounds, top, lines.size(), total);
        std::vector<size_t> idx(lines.size());
        for (size_t k = 0; k < idx.size(); ++k) idx[k] = k;
        std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return lines[a].front().y - lines[a].back().y > lines[b].front().y - lines[b].back().y; });
        for (size_t k = 0; k < std::min<size_t>(idx.size(), 12); ++k) { const auto& l = lines[idx[k]]; const Pt& m = l[l.size() / 2];
            printf("[plan]   brook from (%.0f, %.0f) at %.1f m by (%.0f, %.0f) at %.1f m to (%.0f, %.0f) at %.1f m\n", l.front().p.x, l.front().p.y, l.front().y, m.p.x, m.p.y, m.y, l.back().p.x, l.back().p.y, l.back().y); }
    }
}

} // namespace worldgen
