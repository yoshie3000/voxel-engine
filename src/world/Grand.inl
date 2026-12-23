// Included in WorldGen.cpp. Architecture on a colossal scale, for the great cavern of the dwarven city: arcades,
// clustered columns, corbelled vaults, balustrades, long bridges, statues as tall as a tower, and the raw rock they
// are cut from. Everything here is sampled once a voxel (2.5 cm), never with fine bricks: at this size nobody would
// see the difference, and a cavern of sixty meters has more surface than the pool of fine bricks has room for.

enum GrandStyle : uint8_t {
    GS_ARCADE = 0,   // a wall of pointed openings side by side. ra: width of a bay, rb: how wide the pier beside each opening is (one side)
    GS_CLUSTER,      // a round column of eight shafts about a core, from floor to roof
    GS_PILLAR,       // a massive square pillar with bands of zigzag
    GS_RIB,          // an angular corbelled arch across a passage. ra: how high it rises, rb: how wide its shoulders are
    GS_OCTAGON,      // a wall with an eight-sided portal in stepped frames. ra: height of its middle over the box's foot, rb: from middle to side
    GS_BALUSTER,     // a parapet of turned posts
    GS_SPAN,         // a bridge's single arch with its solid flanks. ra: how thick it is at the crown
    GS_FALL,         // a sheet of falling water
    GS_CRAG,         // a pinnacle of raw rock, broken into ledges
};
enum : uint8_t { GA_X = 1,           // the piece runs along x (else z)
                 GA_BLIND = 2 };     // an arcade against a wall: it has one face only, toward the low side (GA_BLIND) or
constexpr uint8_t GA_BLIND_HI = 4;   // toward the high side

// ---- the raw rock of the cavern (P_VOID) ----
// How far a point stands inside the hollow (voxels, positive: air). The walls stand up to ra in from the box, in
// ledges and buttresses; the floor is where the box ends.
float voidEdge(const Prim& pr, vec3 p) {
    const float side = std::min(std::min(p.x - pr.a.x, pr.b.x - p.x), std::min(p.z - pr.a.z, pr.b.z - p.z));
    const float roof = (pr.b.y - p.y) * 1.6f, d = std::min(side, roof);
    if (d > pr.ra + 16.f) return d - pr.ra;
    const vec3 m = p / VPM;
    const float q = m.y / 4.5f + 0.9f * perlin3(m.x * 0.045f + 3.f, m.y * 0.02f, m.z * 0.045f), fl = std::floor(q);
    const float yy = (fl + smoothstep(0.55f, 0.95f, q - fl)) * 4.5f;
    const float n = fbm3(m.x * 0.085f, yy * 0.05f + 11.f, m.z * 0.085f, 3) * 1.5f + 0.35f * fbm3(m.x * 0.3f, m.y * 0.22f, m.z * 0.3f, 2);
    return d - pr.ra * clamp(0.45f + n, 0.f, 1.f);
}
// voidEdge at the middle of a box tells of the whole of it, but for this much (r: half its diagonal, voxels)
inline float voidSlack(float r) { return 8.f + 2.4f * r; }
// The same for single voxels: a brick's walls are laid through 27 points and roughened a little.
float voidEdgeAt(const Prim& pr, int ix, int iy, int iz) {
    struct Block { const Prim* pr = nullptr; ivec3 b{0}; float e[27]; };
    static thread_local Block cache[64];
    const ivec3 b(ix >> 3, iy >> 3, iz >> 3);
    Block& c = cache[(b.x & 3) | ((b.y & 3) << 2) | ((b.z & 3) << 4)];
    if (c.pr != &pr || c.b != b) {
        c.pr = &pr; c.b = b;
        for (int i = 0; i < 27; ++i) c.e[i] = voidEdge(pr, vec3(b * 8 + ivec3(i % 3, (i / 3) % 3, i / 9) * 4));
    }
    const vec3 f = (vec3(ix & 7, iy & 7, iz & 7) + 0.5f) / 4.f;
    const ivec3 i = min(ivec3(f), ivec3(1)); const vec3 t = f - vec3(i);
    auto L = [&](int x, int y, int z) { return c.e[(i.x + x) + 3 * (i.y + y) + 9 * (i.z + z)]; };
    const float e = mix(mix(mix(L(0,0,0), L(1,0,0), t.x), mix(L(0,1,0), L(1,1,0), t.x), t.y), mix(mix(L(0,0,1), L(1,0,1), t.x), mix(L(0,1,1), L(1,1,1), t.x), t.y), t.z);
    return std::fabs(e) > 8.f ? e : e - 3.f * perlin3(ix * 0.055f, iy * 0.055f, iz * 0.055f);
}

uint8_t cavernRock(int x, int y, int z) {
    const uint32_t h = noise::hash3i(x, y, z, 99);
    if (perlin3(x * 0.02f, y * 0.006f, z * 0.02f) > 0.36f) return (h & 3) ? Mat::CaveWet : Mat::CaveRockDark;      // where water runs down
    const float band = y + 26.f * perlin3(x * 0.012f, y * 0.012f, z * 0.012f) + 6.f * perlin3(x * 0.06f, y * 0.06f, z * 0.06f);
    return (noise::hash32((uint32_t)(int)std::floor(band / 13.f) * 31u) % 3) == 0 ? Mat::CaveRockDark : Mat::CaveRock;
}

// ---- the colossal statue (P_COLOSS) ----
// assets/world/colossus.vol: a grid of how full each cell is (0..15), x fastest, then z, then y; written as runs, a byte
// each (the value in the low four bits, the length in the high four; length 0: two more bytes hold it). It faces +x.
struct StatueVolume {
    int nx = 0, ny = 0, nz = 0, pad = 0; std::vector<uint8_t> v;
    ivec3 bn{0}; std::vector<uint8_t> lo, hi;                // least and most of every block of 8 x 8 x 8 cells
    float at(int x, int y, int z) const { return (unsigned)x < (unsigned)nx && (unsigned)y < (unsigned)ny && (unsigned)z < (unsigned)nz ? (float)v[(size_t)x + (size_t)nx * ((size_t)z + (size_t)nz * (size_t)y)] : 0.f; }
    float sample(vec3 c) const {
        c -= vec3(0.5f);
        const vec3 f0 = floor(c), t = c - f0; const ivec3 i(f0);
        auto row = [&](int y, int z) { return mix(at(i.x, y, z), at(i.x + 1, y, z), t.x); };
        return mix(mix(row(i.y, i.z), row(i.y + 1, i.z), t.y), mix(row(i.y, i.z + 1), row(i.y + 1, i.z + 1), t.y), t.z);
    }
};
const StatueVolume& colossus() {
    static const StatueVolume vol = [] {
        StatueVolume s;
        FILE* f = fopen("assets/world/colossus.vol", "rb");
        if (!f) f = fopen("../assets/world/colossus.vol", "rb");
        uint8_t hd[12];
        if (!f || fread(hd, 1, 12, f) != 12 || memcmp(hd, "VOL1", 4)) { fprintf(stderr, "[worldgen] assets/world/colossus.vol is missing: the great statues are left out\n"); if (f) fclose(f); return s; }
        auto u16 = [](const uint8_t* q) { return (int)q[0] | ((int)q[1] << 8); };
        s.nx = u16(hd + 4); s.ny = u16(hd + 6); s.nz = u16(hd + 8); s.pad = u16(hd + 10);
        const size_t n = (size_t)s.nx * s.ny * s.nz;
        s.v.reserve(n);
        for (int c; s.v.size() < n && (c = fgetc(f)) != EOF; ) {
            size_t len = (size_t)c >> 4;
            if (!len) { uint8_t l[2]; if (fread(l, 1, 2, f) != 2) break; len = (size_t)u16(l); }
            s.v.insert(s.v.end(), std::min(len, n - s.v.size()), (uint8_t)(c & 15));
        }
        fclose(f);
        s.v.resize(n, 0);
        s.bn = (ivec3(s.nx, s.ny, s.nz) + 7) / 8;
        s.lo.assign((size_t)s.bn.x * s.bn.y * s.bn.z, 15); s.hi.assign(s.lo.size(), 0);
        for (int y = 0; y < s.ny; ++y) for (int z = 0; z < s.nz; ++z) for (int x = 0; x < s.nx; ++x) {
            const uint8_t q = (uint8_t)s.at(x, y, z); const size_t b = (size_t)(x >> 3) + (size_t)s.bn.x * ((size_t)(z >> 3) + (size_t)s.bn.z * (size_t)(y >> 3));
            s.lo[b] = std::min(s.lo[b], q); s.hi[b] = std::max(s.hi[b], q);
        }
        return s;
    }();
    return vol;
}
// a: the middle of its foot, ra: its height, mat: the way it faces (Kit::dirCode)
vec3 colossusCell(const Prim& pr, vec3 p) {                 // from the land into the cells of the volume
    const StatueVolume& s = colossus();
    const vec3 d = p - pr.a;
    const float front = pr.mat == 0 ? d.x : pr.mat == 1 ? -d.x : pr.mat == 2 ? d.z : -d.z, across = pr.mat == 0 ? d.z : pr.mat == 1 ? -d.z : pr.mat == 2 ? -d.x : d.x;
    const float k = (float)(s.ny - 2 * s.pad) / pr.ra;
    return vec3(front * k + s.nx * 0.5f, d.y * k + (float)s.pad, across * k + s.nz * 0.5f);
}
int colossusWhole(const Prim& pr, vec3 lo, vec3 hi) {       // 2: a box is all stone, 3: it holds none, 0: some
    const StatueVolume& s = colossus();
    if (s.v.empty()) return 3;
    const vec3 p = colossusCell(pr, lo), q = colossusCell(pr, hi), a = min(p, q) - 1.f, b = max(p, q) + 1.f;
    const ivec3 n(s.nx, s.ny, s.nz), i0 = max(ivec3(floor(a)), ivec3(0)), i1 = min(ivec3(floor(b)), n - 1);
    if (any(greaterThan(i0, i1))) return 3;
    bool full = all(greaterThanEqual(a, vec3(0))) && all(lessThan(b, vec3(n))), none = true;
    for (int y = i0.y >> 3; y <= i1.y >> 3; ++y) for (int z = i0.z >> 3; z <= i1.z >> 3; ++z) for (int x = i0.x >> 3; x <= i1.x >> 3; ++x) {
        const size_t c = (size_t)x + (size_t)s.bn.x * ((size_t)z + (size_t)s.bn.z * (size_t)y);
        none = none && s.hi[c] < 7; full = full && s.lo[c] > 8;
        if (!none && !full) return 0;
    }
    return none ? 3 : 2;
}
uint8_t evalColossus(const Prim& pr, vec3 p, int ix, int iy, int iz) {
    const StatueVolume& s = colossus();
    if (s.v.empty()) return 0;
    const vec3 c = colossusCell(pr, p);
    const float f = s.sample(c);
    if (f < 7.5f) return 0;
    // built of great blocks: a joint every two meters, weathered darker where water has run
    if (imod(iy, 80) == 0) return Mat::StandingStoneDark;
    const float n = perlin3(ix * 0.02f, iy * 0.005f, iz * 0.02f);
    return n * 14.f - 3.f > (float)(noise::hash3i(ix, iy, iz, 21) & 15) ? Mat::StandingStoneDark : Mat::StandingStone;
}

// ---- the pieces (P_GRAND) ----
// a pointed arch of half width w, struck from the opposite springers: is the point c from its middle line and dy over the springers inside?
inline bool underPoint(float c, float dy, float w) { return dy <= 0.f ? c < w : (c + w) * (c + w) + dy * dy < 4.f * w * w; }
inline bool zigzag(int s, int y, int period, int width) { return imod(y + std::abs(imod(s, period) - period / 2), period / 2) < width; }

// how far a pinnacle reaches from its axis at height y of H, at the most
inline float cragRadius(float R, float y, float H) { const float k = clamp(1.f - y / H, 0.f, 1.f); return R * (0.12f + 0.88f * std::pow(k, 0.62f)) * smoothstep(0.f, 0.02f, k); }

uint8_t evalGrand(const Prim& pr, vec3 p, int ix, int iy, int iz) {
    if (p.x < pr.a.x || p.x >= pr.b.x || p.y < pr.a.y || p.y >= pr.b.y || p.z < pr.a.z || p.z >= pr.b.z) return 0;
    const bool ax = pr.mat & GA_X;
    const float s = ax ? p.x - pr.a.x : p.z - pr.a.z, L = ax ? pr.b.x - pr.a.x : pr.b.z - pr.a.z;      // along
    const float t = ax ? p.z - pr.a.z : p.x - pr.a.x, T = ax ? pr.b.z - pr.a.z : pr.b.x - pr.a.x;      // through
    const float y = p.y - pr.a.y, H = pr.b.y - pr.a.y;
    const int is = (int)std::floor(s), hy = (int)std::floor(y);
#define wall dwarfWall(ix, iy, iz, ix + iz)
    switch (pr.mat2) {
    case GS_ARCADE: {
        const float d = (pr.mat & GA_BLIND) ? t : (pr.mat & GA_BLIND_HI) ? T - t : std::min(t, T - t);
        const float bay = pr.ra, c = std::fabs(s - bay * std::floor(s / bay) - bay * 0.5f);
        const float o = std::min(12.f, pr.rb * 0.3f), w0 = bay * 0.5f - pr.rb;
        const int order = d < o ? 2 : d < 2.f * o ? 1 : 0;                       // the frame steps in, order behind order
        const float sy = H - 1.732f * (w0 + 2.f * o) - 14.f;                     // where the arches spring
        float w = w0 + order * o;
        const bool cap = y > sy - 14.f && y <= sy + 2.f, foot = y < 26.f;
        if (cap || foot) w -= 5.f;
        if (underPoint(c, y - sy, w)) return kAir;
        if (y >= H - 14.f) return y >= H - 5.f || y < H - 11.f ? Mat::DwarfStoneLight : Mat::DwarfStoneDark;       // the string course over them
        if (cap || foot) return (hy & 7) == 0 ? Mat::DwarfStoneDark : Mat::DwarfStoneLight;
        if (!underPoint(c, y - sy, w + 5.f)) {
            const float e = bay * 0.5f - c, dy = y - (sy + 1.35f * w0);         // a lozenge cut into the wall over each pier
            const float r = pr.rb * 0.85f;
            if (e + std::fabs(dy) * 0.6f < r) return d < 6.f ? kAir : e + std::fabs(dy) * 0.6f < r * 0.45f ? (uint8_t)Mat::GoldDark : (uint8_t)Mat::DwarfStoneDark;
            return wall;
        }
        return order == 2 ? Mat::DwarfStoneLight : wall;                        // the edge of every order is a paler moulding
    }
    case GS_CLUSTER: {
        const float R = L * 0.5f, dx = s - R, dz = t - T * 0.5f, r = std::sqrt(dx * dx + dz * dz), sq = std::max(std::fabs(dx), std::fabs(dz));
        const float base = R * 0.55f, capH = R * 1.3f;
        if (y < base) { const float st = std::floor(y / (base / 3.f)); return sq < R * (1.f - 0.055f * st) ? (imod(hy, (int)(base / 3.f)) < 3 ? (uint8_t)Mat::DwarfStoneDark : wall) : (uint8_t)0; }
        if (y >= H - 14.f) return sq < R ? (uint8_t)Mat::DwarfStoneLight : (uint8_t)0;
        float k = y > H - capH ? 1.f + 0.34f * smoothstep(0.f, 1.f, (y - (H - capH)) / capH) : 1.f;
        const int ring = imod(hy - (int)base, 400);
        const bool band = ring < 18 || (y > H - capH - 14.f && y <= H - capH);
        const float Rr = R * 0.76f * k;
        if (r > Rr + 6.f) return 0;
        if (band) { if (r > Rr + 3.f) return 0; return ring < 4 || ring >= 14 ? Mat::DwarfStoneLight : Mat::DwarfStoneDark; }
        const float a = std::atan2(dz, dx), sec = 0.785398f, af = a - sec * std::floor(a / sec + 0.5f);        // eight shafts about the core
        const float qx = r * std::cos(af) - Rr * 0.77f, qz = r * std::sin(af), sh = Rr * 0.23f;
        if (qx * qx + qz * qz < sh * sh) return imod(iy, 72) == 0 ? Mat::StandingStoneDark : Mat::StandingStone;
        return r < Rr * 0.80f ? (r > Rr * 0.72f ? (uint8_t)Mat::StandingStoneDark : (uint8_t)Mat::DwarfStone) : (uint8_t)0;
    }
    case GS_PILLAR: {
        const float R = std::min(L, T) * 0.5f, dx = std::fabs(s - L * 0.5f), dz = std::fabs(t - T * 0.5f), sq = std::max(dx, dz), lo = std::min(dx, dz);
        float h = R - 14.f;                                                     // the shaft; foot and head stand out in steps
        const float head = H - y;
        if (y < 40.f) h = R - 5.f * std::floor(y / 14.f); else if (head < 56.f) h = R - 5.f * std::floor(head / 19.f);
        const int v = imod(hy, 150);
        const bool shaft = y >= 40.f && head >= 56.f;
        if (shaft && v < 10) h += 5.f;                                          // a collar
        if (shaft && v >= 10 && lo > h - 7.f) return 0;                         // the corners are cut back
        if (sq >= h) return 0;
        if (!shaft) return imod(hy, 14) < 3 ? Mat::DwarfStoneDark : Mat::DwarfStoneLight;
        if (v < 10) return v < 3 || v > 7 ? Mat::GoldDark : Mat::DwarfStoneDark;
        if (v >= 20 && v < 64 && lo < h - 12.f) {                               // the zigzag is carved into the face
            const bool cut = zigzag((int)std::floor(lo), hy, 28, 6);
            if (cut) return sq >= h - 3.f ? (uint8_t)0 : (uint8_t)Mat::DwarfStoneDark;
            return Mat::DwarfStoneLight;
        }
        return wall;
    }
    case GS_RIB: {
        const float c = std::fabs(s - L * 0.5f), W = L * 0.5f - pr.rb, st = 24.f;
        const float d = std::min(t, T - t), o = d < 12.f ? 12.f : 0.f;          // two orders here too
        if (c >= W + o) return y >= H - pr.ra - 60.f && y < H - pr.ra - 40.f ? (uint8_t)Mat::DwarfStoneLight : wall;
        const float open = H - 30.f + o - pr.ra * std::floor(c / st + 0.5f) * st / W;       // it climbs to the middle in steps, like a flight of stairs from below
        if (y < open) return kAir;
        if (y < open + 5.f) return Mat::DwarfStoneLight;
        return y < open + 26.f && zigzag(is, hy, 32, 6) ? (uint8_t)Mat::DwarfStoneDark : wall;
    }
    case GS_OCTAGON: {
        const float d = std::min(t, T - t);
        const int order = d < 24.f ? 3 : d < 52.f ? 2 : d < 84.f ? 1 : 0;
        const float x = std::fabs(s - L * 0.5f), yy = std::fabs(y - pr.ra), oc = std::max(std::max(x, yy), (x + yy) * 0.70711f);
        const float w = pr.rb + 30.f * order;
        if (oc < w) return kAir;
        if (oc < w + 4.f) return Mat::DwarfStoneLight;
        if (oc < w + 26.f) {
            const float along = std::atan2(y - pr.ra, s - L * 0.5f) * pr.rb;
            return zigzag((int)std::floor(along), (int)std::floor(oc), 24, 4) ? (order & 1 ? (uint8_t)Mat::Gold : (uint8_t)Mat::GoldDark) : (uint8_t)Mat::DwarfStoneDark;
        }
        return wall;
    }
    case GS_BALUSTER: {
        const float c = std::fabs(t - T * 0.5f), h = T * 0.5f;
        const int ped = imod(is, 200);
        if (ped < 22) return c < h && y < H ? (hy > (int)H - 5 || hy < 5 ? (uint8_t)Mat::DwarfStoneLight : wall) : (uint8_t)0;
        const float Hr = H - 6.f;                                               // the rail lies a little below the heads of the piers
        if (y >= Hr) return 0;
        if (y >= Hr - 7.f || y < 6.f) return c < h - 1.f ? (uint8_t)Mat::DwarfStoneLight : (uint8_t)0;
        const float f = std::fabs((float)imod(ped - 22, 14) + 0.5f - 7.f), u = (y - 6.f) / (Hr - 13.f);
        const float rr = 2.2f + 2.4f * std::sin(3.14159f * std::min(1.f, u * 1.35f)) * (u < 0.74f ? 1.f : 0.f) + (u > 0.92f ? 1.5f : 0.f);
        return f * f + c * c < rr * rr ? (uint8_t)Mat::DwarfStone : (uint8_t)0;
    }
    case GS_SPAN: {
        const float x = (s - L * 0.5f) / (L * 0.5f), rise = H - pr.ra, arc = rise * std::sqrt(std::max(0.f, 1.f - x * x));
        const float d = std::min(t, T - t);
        if (y < arc) return 0;
        if (y < arc + 18.f) return imod((int)std::floor(std::atan2(y, s - L * 0.5f) * 300.f), 28) < 2 ? Mat::DwarfJoint : Mat::DwarfStoneLight;       // the stones of the ring
        if (y >= H - 10.f) return Mat::DwarfStoneLight;
        if (y < arc + 40.f || y >= H - 26.f) return wall;
        return d < 5.f && imod(is, 60) >= 12 ? (uint8_t)0 : (d < 7.f ? (uint8_t)Mat::DwarfStoneDark : wall);       // sunk panels in the flanks
    }
    case GS_FALL: {
        const float n = perlin2(s * 0.09f + (float)(pr.seed & 255u), y * 0.004f), e = std::min(s, L - s);
        if (e < 6.f + 16.f * std::fabs(perlin2(y * 0.012f, 5.f)) + 8.f * perlin2(y * 0.05f, s * 0.02f)) return 0;
        const float c = std::fabs(t - T * 0.5f - 6.f * n);
        return c < 2.f + 3.f * std::max(0.f, n) && perlin3(s * 0.2f, y * 0.012f, t * 0.1f) > -0.42f ? (uint8_t)Mat::Waterfall : (uint8_t)0;
    }
    case GS_CRAG: {
        const float R = std::min(L, T) * 0.5f, dx = (s - L * 0.5f) * (R / (L * 0.5f)), dz = (t - T * 0.5f) * (R / (T * 0.5f)), r = std::sqrt(dx * dx + dz * dz);
        if (r > cragRadius(R, y, H) * 1.15f) return 0;
        const float q = p.y / 130.f + 0.8f * perlin3(p.x * 0.012f, 0.f, p.z * 0.012f), fl = std::floor(q), yy = fl + smoothstep(0.6f, 0.95f, q - fl);
        const float n = fbm3(p.x * 0.011f + (float)(pr.seed & 63u), yy * 0.55f, p.z * 0.011f, 3);
        return r < cragRadius(R, y, H) * (0.8f + 0.9f * clamp(n, -0.45f, 0.38f)) ? cavernRock(ix, iy, iz) : (uint8_t)0;
    }
    default: return 0;
    }
#undef wall
}

// What a piece makes of a whole box lo..hi: 1 nothing but air, 2 nothing but stone, 3 it does not touch it, 4 nothing but raw rock, 0 some of each.
int grandWhole(const Prim& pr, vec3 lo, vec3 hi) {
    const bool ax = pr.mat & GA_X;
    const float s0 = ax ? lo.x - pr.a.x : lo.z - pr.a.z, s1 = ax ? hi.x - pr.a.x : hi.z - pr.a.z, L = ax ? pr.b.x - pr.a.x : pr.b.z - pr.a.z;
    const float t0 = ax ? lo.z - pr.a.z : lo.x - pr.a.x, t1 = ax ? hi.z - pr.a.z : hi.x - pr.a.x, T = ax ? pr.b.z - pr.a.z : pr.b.x - pr.a.x;
    const float y0 = lo.y - pr.a.y, y1 = hi.y - pr.a.y, H = pr.b.y - pr.a.y;
    const bool within = s0 >= 0 && s1 <= L && t0 >= 0 && t1 <= T && y0 >= 0 && y1 <= H;
    const float sm = (s0 + s1) * 0.5f, sr = (s1 - s0) * 0.5f;
    switch (pr.mat2) {
    case GS_ARCADE: {
        if (!within) return 0;
        const float bay = pr.ra, c = std::fabs(sm - bay * std::floor(sm / bay) - bay * 0.5f), o = std::min(12.f, pr.rb * 0.3f), w0 = bay * 0.5f - pr.rb, sy = H - 1.732f * (w0 + 2.f * o) - 14.f;
        if (c + sr < bay * 0.5f && underPoint(c + sr, y1 - sy, w0 - 6.f)) return 1;
        const float d = (pr.mat & GA_BLIND) ? t0 : (pr.mat & GA_BLIND_HI) ? T - t1 : std::min(t0, T - t1);
        return d > 8.f && y1 < H - 14.f && y0 > 27.f && c - sr > 0.f && !underPoint(c - sr, y0 - sy, w0 + 2.f * o + 6.f) && (y1 < sy - 14.f || y0 > sy + 2.f) ? 2 : 0;
    }
    case GS_OCTAGON: {
        if (!within) return 0;
        const float x = std::max(std::fabs(s0 - L * 0.5f), std::fabs(s1 - L * 0.5f)), y = std::max(std::fabs(y0 - pr.ra), std::fabs(y1 - pr.ra));
        return std::max(std::max(x, y), (x + y) * 0.70711f) < pr.rb - 1.f ? 1 : 0;
    }
    case GS_RIB: return within && std::max(std::fabs(s0 - L * 0.5f), std::fabs(s1 - L * 0.5f)) < L * 0.5f - pr.rb && y1 < H - 32.f - pr.ra ? 1 : 0;
    case GS_SPAN: {
        const float rise = H - pr.ra;
        auto arc = [&](float s) { const float x = (s - L * 0.5f) / (L * 0.5f); return rise * std::sqrt(std::max(0.f, 1.f - x * x)); };
        if (y1 < std::min(arc(s0), arc(s1)) - 1.f && s0 >= 0 && s1 <= L) return 3;
        const float top = s0 < L * 0.5f && s1 > L * 0.5f ? rise : std::max(arc(s0), arc(s1));
        return within && t0 > 8.f && T - t1 > 8.f && y0 > top + 20.f && y1 < H - 11.f ? 2 : 0;
    }
    case GS_PILLAR: {
        const float R = std::min(L, T) * 0.5f - 26.f;
        return within && std::max(std::fabs(s0 - L * 0.5f), std::fabs(s1 - L * 0.5f)) < R && std::max(std::fabs(t0 - T * 0.5f), std::fabs(t1 - T * 0.5f)) < R ? 2 : 0;
    }
    case GS_CRAG: {
        const float R = std::min(L, T) * 0.5f, kx = R / (L * 0.5f), kz = R / (T * 0.5f), cx = std::fabs(sm - L * 0.5f), cz = std::fabs((t0 + t1) * 0.5f - T * 0.5f), tr = (t1 - t0) * 0.5f;
        const float n0 = std::max(cx - sr, 0.f) * kx, n1 = std::max(cz - tr, 0.f) * kz, f0 = (cx + sr) * kx, f1 = (cz + tr) * kz;
        if (std::sqrt(n0 * n0 + n1 * n1) > cragRadius(R, y0, H) * 1.15f) return 3;
        return within && std::sqrt(f0 * f0 + f1 * f1) < cragRadius(R, y1, H) * 0.38f ? 4 : 0;
    }
    default: return 0;
    }
}
