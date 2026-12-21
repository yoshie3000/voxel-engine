// Voxel models for the bestiary. Eighty-odd creatures are too many to carve one by one, so each is described
// by a body plan (see rpg::Body) and a handful of measures, colours and features, and built from those.
// Like the hand-made models everything is made twice: in 2.5 cm voxels for the distance and in 1.25 cm
// voxels with rounded edges for close up. Models face +Z; +X is the creature's left.
#include "game/Game.h"
#include "game/Bestiary.h"
#include "core/Noise.h"
#include "world/Materials.h"
#include <cstring>

using namespace glm;
using namespace Mat;

namespace {
const float V = VOXEL_SIZE;
typedef uint8_t u8;

int cells(float meters) { return std::max(1, (int)std::lround(meters / V)); }

// Builds a part at both resolutions; the sink keeps them until the main thread can hand them to the renderer.
template <class F> int part(MeshSink& r, F build, std::vector<u8>* debris = nullptr) {
    VoxelModel::buildRes = 1;
    VoxelModel lo = build();
    if (debris) { std::vector<vec4> sv; lo.surfaceVoxels(sv, 9); for (auto& s : sv) debris->push_back((u8)s.w); }
    MeshData a = lo.mesh();
    VoxelModel::buildRes = 2;
    MeshData b = build().mesh();
    VoxelModel::buildRes = 1;
    return r.add(std::move(a), std::move(b));
}

// A rounded limb from a to b (cells), radius ra at a and rb at b.
void limb(VoxelModel& m, vec3 a, vec3 b, float ra, float rb, u8 mat) {
    float len = length(b - a);
    int n = std::max(1, (int)std::ceil(len * 2.f));
    for (int i = 0; i <= n; ++i) {
        float t = (float)i / n, rr = mix(ra, rb, t);
        m.ellipsoid(mix(a, b, t), vec3(rr), mat);
    }
}
void speckle(VoxelModel& m, u8 a, u8 b, int oneIn, int cell, uint32_t seed) {
    if (VoxelModel::organic) {             // smooth figures: patches a few centimetres across, not dots
        const float above = oneIn >= 12 ? 0.34f : oneIn >= 7 ? 0.24f : 0.14f;
        m.paintAt([=](glm::vec3 q, uint8_t c) -> uint8_t {
            if (c != a) return c;
            glm::vec3 w = q * 0.45f + glm::vec3((float)(seed % 97));
            return noise::fbm3(w.x, w.y, w.z, 2) > above ? b : c;
        });
        return;
    }
    m.paint([=](int x, int y, int z, u8 c) -> u8 { return c == a && (noise::hash3i(x / cell, y / cell, z / cell, seed) % (uint32_t)oneIn) == 0 ? b : c; });
}
// Paint the first filled voxel met looking from the front (+z) at column x, y. Returns its z, or -1.
int face(VoxelModel& m, int x, int y, u8 mat, int depth = 1) {
    for (int z = m.dim.z - 1; z >= 0; --z) if (m.get(x, y, z)) { for (int k = 0; k < depth; ++k) if (m.get(x, y, z - k)) m.set(x, y, z - k, mat); return z; }
    return -1;
}
// Add a voxel in front of the surface (noses, teeth, brows).
int stud(VoxelModel& m, int x, int y, u8 mat, int out = 1) {
    for (int z = m.dim.z - 1; z >= 0; --z) if (m.get(x, y, z)) { for (int k = 1; k <= out; ++k) m.set(x, y, z + k, mat); return z + out; }
    return -1;
}
u8 chain(int x, int y, int z) { return ((x + z) & 1) == (y & 1) ? Chain : SteelDark; }

// ---------------------------------------------------------------------------
// weapons, shared between creatures
// ---------------------------------------------------------------------------
enum Weapon { W_NONE = 0, W_CLUB, W_SWORD, W_AXE, W_SPEAR, W_MACE, W_PICK, W_DAGGER, W_STAFF, W_HAMMER, W_TRIDENT, W_SCIMITAR, W_GREATAXE, W_BOW, W_SHIELD, W_SHIELD_WOOD, W_COUNT };

VoxelModel makeWeapon(int w) {
    switch (w) {
    case W_CLUB: {
        VoxelModel m(7, 34, 7, vec3(3.5f, 5, 3.5f));
        m.box(3, 0, 3, 4, 14, 4, BowWood);
        limb(m, vec3(3.5f, 15, 3.5f), vec3(3.5f, 30, 3.5f), 1.6f, 3.2f, Bark);
        speckle(m, Bark, BarkDark, 4, 1, 301);
        m.box(1, 26, 3, 1, 27, 3, Iron); m.box(5, 22, 3, 6, 23, 3, Iron); m.box(3, 29, 6, 3, 30, 6, Iron);
        for (int y = 2; y < 12; y += 3) m.box(3, y, 3, 4, y, 4, Leather);
        return m; }
    case W_SWORD: case W_SCIMITAR: case W_DAGGER: {
        int len = w == W_DAGGER ? 18 : (w == W_SCIMITAR ? 40 : 44);
        VoxelModel m(13, len + 14, 3, vec3(6.5f, 5, 1.5f));
        m.box(6, 0, 0, 6, 8, 2, LeatherDark); m.box(5, 0, 0, 7, 1, 2, w == W_SCIMITAR ? Gold : Iron);
        m.box(w == W_DAGGER ? 4 : 2, 9, 0, w == W_DAGGER ? 8 : 10, 10, 2, w == W_SCIMITAR ? Gold : Iron);
        for (int y = 11; y < 11 + len; ++y) {
            float t = (y - 11) / (float)len;
            int half = t > 0.9f ? 0 : (w == W_SCIMITAR ? (t > 0.5f ? 2 : 1) : 1);
            int xo = w == W_SCIMITAR ? (int)(4.5f * t * t) : 0;
            m.box(6 - half + xo, y, 1, 6 + half + xo, y, 1, Steel);
            m.set(6 + half + xo, y, 1, SteelLight);
            if ((y * 5) % 17 == 0 && w != W_SCIMITAR) m.set(6 - half + xo, y, 1, Rust);
        }
        return m; }
    case W_AXE: case W_GREATAXE: {
        int len = w == W_GREATAXE ? 52 : 34;
        VoxelModel m(19, len + 4, 3, vec3(9.5f, w == W_GREATAXE ? 14 : 6, 1.5f));
        m.box(9, 0, 1, 9, len, 1, BowWood); m.box(9, 0, 0, 9, len - 12, 2, BowWood);
        for (int y = 3; y < 14; y += 4) m.box(9, y, 0, 9, y, 2, Leather);
        for (int y = len - 13; y <= len - 1; ++y) {
            int d = std::abs(y - (len - 7));
            int reach = 8 - d * d / 5;
            m.box(10, y, 1, 10 + reach, y, 1, Iron); m.set(10 + reach, y, 1, SteelLight);
            if (w == W_GREATAXE) { m.box(8 - reach, y, 1, 8, y, 1, Iron); m.set(8 - reach, y, 1, SteelLight); }
        }
        m.box(8, len - 9, 0, 10, len - 5, 2, SteelDark); m.set(9, len + 1, 1, Iron); m.set(9, len + 2, 1, Iron);
        return m; }
    case W_SPEAR: case W_TRIDENT: {
        VoxelModel m(9, 78, 3, vec3(4.5f, 26, 1.5f));
        m.box(4, 0, 1, 4, 66, 1, BowWood);
        for (int y = 22; y < 32; y += 3) m.box(4, y, 0, 4, y, 2, Leather);
        if (w == W_SPEAR) {
            for (int y = 66; y < 77; ++y) { int half = y < 70 ? 1 + (y - 66) / 2 : (76 - y) / 3; m.box(4 - half, y, 1, 4 + half, y, 1, y < 68 ? Iron : Steel); }
            m.box(3, 63, 0, 5, 65, 2, Leather); m.set(3, 62, 1, ClothRed); m.set(5, 61, 1, ClothRed); m.set(3, 60, 1, ClothRedDark);
        } else {
            m.box(1, 66, 1, 7, 67, 1, SteelDark);
            for (int x = 1; x <= 7; x += 3) { m.box(x, 68, 1, x, 75, 1, Steel); m.set(x, 76, 1, SteelLight); }
            m.set(0, 74, 1, Steel); m.set(8, 74, 1, Steel);
        }
        return m; }
    case W_MACE: {
        VoxelModel m(9, 36, 9, vec3(4.5f, 5, 4.5f));
        m.box(4, 0, 4, 4, 24, 4, Iron); m.box(3, 0, 3, 5, 1, 5, SteelDark);
        for (int y = 2; y < 10; y += 3) m.box(3, y, 3, 5, y, 5, Leather);
        m.ellipsoid(vec3(4.5f, 28, 4.5f), vec3(3.2f, 4, 3.2f), SteelDark);
        for (int i = 0; i < 8; ++i) { float a = i * 0.785f; int x = (int)(4.5f + 3.6f * std::cos(a)), z = (int)(4.5f + 3.6f * std::sin(a)); m.box(x, 26 + (i & 1) * 2, z, x, 27 + (i & 1) * 2, z, Steel); }
        m.set(4, 33, 4, Steel); m.set(4, 34, 4, SteelLight);
        return m; }
    case W_PICK: {
        VoxelModel m(21, 36, 3, vec3(10.5f, 5, 1.5f));
        m.box(10, 0, 1, 10, 31, 1, BowWood); m.box(10, 0, 0, 10, 10, 2, Leather);
        for (int x = 0; x <= 20; ++x) { int y = 30 - (x - 10) * (x - 10) / 22; m.box(x, y, 1, x, y + (std::abs(x - 10) < 6 ? 1 : 0), 1, x < 2 || x > 18 ? SteelLight : Iron); }
        m.box(9, 28, 0, 11, 32, 2, SteelDark);
        return m; }
    case W_STAFF: {
        VoxelModel m(7, 76, 7, vec3(3.5f, 28, 3.5f));
        for (int y = 0; y < 66; ++y) { int ox = (int)std::floor(0.8f * std::sin(y * 0.2f) + 0.5f); m.box(3 + ox, y, 3, 3 + ox, y, 3 + (y % 9 < 6 ? 1 : 0), (y * 7 % 5) == 0 ? BarkDark : BowWood); }
        m.box(2, 66, 2, 5, 67, 5, Bone); m.ellipsoid(vec3(3.5f, 71, 3.5f), vec3(2.6f), CrystalPurple); m.ellipsoid(vec3(3.5f, 71, 3.5f), vec3(1.3f), ArcaneGlow);
        m.set(1, 64, 3, Bone); m.set(1, 63, 3, ClothRed); m.set(5, 62, 4, Bone);
        return m; }
    case W_HAMMER: {
        VoxelModel m(15, 42, 9, vec3(7.5f, 6, 4.5f));
        m.box(7, 0, 4, 7, 32, 4, Iron); m.box(6, 0, 3, 8, 1, 5, Brass);
        for (int y = 3; y < 12; y += 3) m.box(6, y, 3, 8, y, 5, Leather);
        m.box(1, 30, 1, 13, 38, 7, Iron); m.box(0, 31, 2, 14, 37, 6, SteelDark);
        m.paint([](int x, int y, int z, u8 c) -> u8 { return c == Iron && y >= 30 && (noise::hash3i(x, y, z, 311) % 4) == 0 ? (u8)Ember : c; });
        m.box(5, 39, 3, 9, 40, 5, Flame); m.box(6, 41, 4, 8, 41, 4, FlameCore); m.set(2, 39, 4, Flame); m.set(12, 39, 4, Flame);
        return m; }
    case W_BOW: {
        VoxelModel m(3, 54, 13, vec3(1.5f, 27, 10.5f));
        for (int y = 0; y < 54; ++y) {
            float t = (y - 26.5f) / 26.5f;
            int z = 1 + (int)(9.f * (1.f - t * t) + 0.5f);
            m.box(1, y, z, 1, y, z + 1, BowWood);
            if (std::abs(y - 27) < 4) m.box(0, y, z, 2, y, z + 1, Leather);
            m.set(1, y, 1, String);
        }
        return m; }
    default: {   // shields: steel-rimmed or wooden, drawn strapped to the forearm, facing +z
        VoxelModel m(19, 23, 3, vec3(9.5f, 11.5f, 1.5f));
        for (int y = 0; y < 23; ++y) for (int x = 0; x < 19; ++x) {
            float dx = x + 0.5f - 9.5f, dy = y + 0.5f - 11.5f, dd = std::sqrt(dx * dx + dy * dy * 0.72f);
            if (dd > 9.4f) continue;
            bool rim = dd > 8.1f;
            if (w == W_SHIELD) { m.set(x, y, 1, rim ? Steel : ((x < 9) == (y < 11) ? ClothRedDark : SteelDark)); if (dd < 2.2f) m.set(x, y, 2, Steel); }
            else { m.set(x, y, 1, rim ? Iron : ((x / 3) & 1 ? Plank : PlankDark)); if (dd < 2.4f) m.set(x, y, 2, Iron); }
            m.set(x, y, 0, LeatherDark);
        }
        return m; }
    }
}
int gWeapon[W_COUNT];
int weaponMesh(MeshSink&, int w) { return w > W_NONE && w < W_COUNT ? gWeapon[w] : -1; }

// ---------------------------------------------------------------------------
// bipeds
// ---------------------------------------------------------------------------
enum HeadStyle { HS_HUMAN = 0, HS_HOOD, HS_HELM, HS_CAP, HS_GOBLINOID, HS_ORC, HS_SNOUT, HS_CORPSE, HS_FISH, HS_SACK, HS_MUSHROOM, HS_HORNED,
                 HS_DWARF, HS_APE, HS_COBRA, HS_SPIDER, HS_ELF, HS_BLANK, HS_BEAST, HS_LIZARD, HS_PIG, HS_RAT };
enum BipedExtra { X_HALO = 1, X_STRAW = 2, X_SPINES = 4, X_FLAME = 8, X_CREST = 16, X_PAINT = 32, X_RAGS = 64, X_HUNCH = 128, X_FEMALE = 256, X_BEARD = 512,
                  X_FOURARMS = 1024, X_SASH = 2048, X_SKULLBELT = 4096, X_STRIPES = 8192, X_TALONS = 16384 };

struct Biped {
    float h = 1.75f, build = 1.f, legs = 0.46f, arms = 1.f, headScale = 1.f;
    u8 skin = Skin, skinDark = SkinDark;
    u8 cloth = 0, clothDark = 0;      // what covers the body (0: nothing but skin)
    u8 legCloth = 0;
    int armor = 0;                    // 0 none, 1 leather, 2 mail, 3 plate
    bool robe = false, boots = true, claws = false;
    u8 hair = 0;
    int head = HS_HUMAN;
    u8 eye = Black;
    int weapon = W_NONE; bool shield = false, bow = false;
    int wings = 0;                    // 1 feathered, 2 leathery, 3 gossamer
    int tail = 0;                     // 1 thin, 2 thick
    int extra = 0;
    uint32_t seed = 1;
};

struct BipedDims { int H, L, TH, HH, TW, TD, LW, AW, AL, R; };
BipedDims dimsOf(const Biped& b) {
    BipedDims d;
    d.H = cells(b.h);
    d.L = std::max(4, (int)std::lround(d.H * b.legs));
    d.TH = std::max(5, (int)std::lround(d.H * 0.34f));
    d.HH = std::max(5, d.H - d.L - d.TH);
    d.TW = std::max(6, (int)std::lround(d.H * 0.27f * b.build));
    d.TD = std::max(4, (int)std::lround(d.H * 0.16f * b.build));
    d.LW = std::max(2, (int)std::lround(d.TW * 0.36f));
    d.AW = std::max(2, (int)std::lround(d.LW * 0.85f));
    d.AL = std::max(5, (int)std::lround(d.H * 0.40f * b.arms));
    d.R = std::max(3, (int)std::lround(d.HH * 0.5f * b.headScale));
    return d;
}
u8 armorMat(const Biped& b, int x, int y, int z) {
    if (b.armor == 3) return Steel;
    if (b.armor == 2) return chain(x, y, z);
    if (b.armor == 1) return ((x + y) % 5 == 0) ? LeatherDark : Leather;
    return b.cloth;
}

VoxelModel bipedLeg(const Biped& b) {
    BipedDims d = dimsOf(b);
    int LW = d.LW, L = d.L;
    VoxelModel m(LW + 2, L, LW + 6, vec3(LW * 0.5f + 1, (float)L, LW * 0.5f + 1));
    bool bare = !b.legCloth && b.armor < 2;
    if (bare) limb(m, vec3(LW * 0.5f + 1, L - 1.f, LW * 0.5f + 1), vec3(LW * 0.5f + 1, 1, LW * 0.5f + 1), LW * 0.55f, LW * 0.42f, b.skin);
    else m.box(1, 0, 1, LW, L - 1, LW, b.skin);
    int knee = L / 2;
    m.paint([&](int x, int y, int z, u8 c) -> u8 {
        if (b.armor == 3) return y == knee || y == knee + 1 ? SteelLight : (y % 6 == 0 ? SteelDark : Steel);
        if (b.armor == 2 && y > knee) return chain(x, y, z);
        if (b.legCloth && y > (b.boots ? L * 0.3f : 2)) return ((x + z) % 4 == 0 && b.clothDark) ? b.clothDark : b.legCloth;
        if (bare && (noise::hash3i(x, y / 2, z, b.seed + 5) % 6) == 0) return b.skinDark;
        return c;
    });
    if (b.boots) {
        int top = std::max(2, (int)(L * 0.3f));
        for (int y = 0; y <= top; ++y) for (int z = 1; z <= LW; ++z) for (int x = 1; x <= LW; ++x) if (m.get(x, y, z)) m.set(x, y, z, b.armor == 3 ? SteelDark : LeatherDark);
        m.box(1, top, 1, LW, top, LW, b.armor == 3 ? Steel : Leather);
        m.box(1, 0, 1, LW, 1, LW + 2, b.armor == 3 ? SteelDark : LeatherDark); m.box(1, 0, 1, LW, 0, LW + 2, Black);
    } else {
        m.box(0, 0, 0, LW + 1, 1, LW + 3, b.skinDark);
        if (b.claws) for (int x = 0; x <= LW + 1; x += std::max(1, LW / 2)) m.set(x, 0, LW + 4, (b.extra & X_TALONS) ? Black : White);
    }
    if (b.armor == 3) m.box(LW / 2 + 1, knee, LW + 1, LW / 2 + 1, knee + 1, LW + 1, Gold);
    if (b.extra & X_RAGS) for (int x = 1; x <= LW; ++x) if (noise::hash3i(x, 0, 0, b.seed) & 1) m.set(x, L / 3, LW + 1, b.clothDark ? b.clothDark : LeatherDark);
    return m;
}

VoxelModel bipedArm(const Biped& b) {
    BipedDims d = dimsOf(b);
    int AW = d.AW, AL = d.AL;
    VoxelModel m(AW + 4, AL + 4, AW + 4, vec3(AW * 0.5f + 2, (float)AL, AW * 0.5f + 2));
    vec3 top(AW * 0.5f + 2, AL + 0.5f, AW * 0.5f + 2), bot(AW * 0.5f + 2, 1.5f, AW * 0.5f + 2);
    bool sleeve = b.cloth || b.armor;
    if (!sleeve) limb(m, top, bot, AW * 0.58f, AW * 0.45f, b.skin);
    else m.box(2, 0, 2, AW + 1, AL + 1, AW + 1, b.skin);
    int wrist = std::max(2, AL / 6);
    m.paint([&](int x, int y, int z, u8 c) -> u8 {
        if (y < wrist) return b.claws ? b.skinDark : c;
        if (b.armor == 3) return y == AL / 2 || y == AL / 2 + 1 ? SteelLight : Steel;
        if (b.armor == 2) return chain(x, y, z);
        if (b.armor == 1 && y > AL * 0.55f) return Leather;
        if (b.cloth && (b.robe || y > AL * 0.5f)) return (b.clothDark && (y % 5 == 0)) ? b.clothDark : b.cloth;
        if ((noise::hash3i(x, y / 2, z, b.seed + 9) % 6) == 0) return b.skinDark;
        return c;
    });
    if (b.armor >= 2) { m.ellipsoid(top + vec3(0, 0.5f, 0), vec3(AW * 0.5f + 1.6f, 2.6f, AW * 0.5f + 1.6f), b.armor == 3 ? Steel : SteelDark); if (b.armor == 3) m.set((int)top.x, AL + 3, (int)top.z, Gold); }
    else if (b.armor == 1) m.box(1, AL - 1, 1, AW + 2, AL + 1, AW + 2, LeatherDark);
    if (b.robe) m.box(1, wrist, 1, AW + 2, wrist + 2, AW + 2, b.clothDark ? b.clothDark : b.cloth);          // wide cuff
    if (b.armor >= 1 && !b.robe) m.box(1, wrist + 1, 1, AW + 2, wrist + 3, AW + 2, b.armor == 3 ? SteelDark : LeatherDark);   // bracer
    if (b.claws) for (int x = 2; x <= AW + 1; x += std::max(1, AW / 2)) { m.set(x, 0, AW + 2, (b.extra & X_TALONS) ? Black : White); if (d.H > 60) m.set(x, 1, AW + 2, b.skinDark); }
    if (b.extra & X_SPINES) for (int y = wrist + 2; y < AL; y += 3) { m.set(1, y, (int)top.z, Bone); m.set(0, y + 1, (int)top.z, White); }
    if (b.extra & X_STRAW) for (int x = 2; x <= AW + 1; ++x) { m.set(x, 0, 2 + (x & 1), Hay); m.set(x, 1, 2 + (x & 1), HayDark); }
    return m;
}

VoxelModel bipedTorso(const Biped& b) {
    BipedDims d = dimsOf(b);
    int TW = d.TW, TH = d.TH, TD = d.TD;
    int skirt = b.robe ? (int)(d.L * 0.72f) : ((b.cloth || b.armor) ? std::max(2, d.L / 5) : 0);
    int X = TW + 6, Z = TD + 8;
    VoxelModel m(X, TH + skirt + 5, Z, vec3(X * 0.5f, (float)skirt, Z * 0.5f));
    float cx = X * 0.5f, cz = Z * 0.5f;
    int x0 = (X - TW) / 2, x1 = x0 + TW - 1, z0 = (Z - TD) / 2, z1 = z0 + TD - 1;
    bool dressed = b.cloth || b.armor;
    float hunch = (b.extra & X_HUNCH) ? 1.5f : 0.f;
    if (dressed) {
        m.box(x0, skirt, z0, x1, skirt + TH - 1, z1, b.skin);
        m.ellipsoid(vec3(cx, skirt + TH * 0.62f, cz), vec3(TW * 0.5f + 0.6f, TH * 0.4f, TD * 0.5f + 0.8f), b.skin);     // chest
    } else {
        m.ellipsoid(vec3(cx, skirt + TH * 0.5f, cz - hunch * 0.5f), vec3(TW * 0.5f, TH * 0.56f, TD * 0.55f), b.skin);
        m.ellipsoid(vec3(cx, skirt + TH * 0.7f, cz - hunch), vec3(TW * 0.52f, TH * 0.34f, TD * 0.6f), b.skin);
    }
    if (hunch > 0) m.ellipsoid(vec3(cx, skirt + TH * 0.8f, cz - TD * 0.4f), vec3(TW * 0.4f, TH * 0.25f, TD * 0.45f), b.skin);
    if (skirt > 0) for (int y = 0; y < skirt; ++y) {
        int grow = b.robe ? (skirt - y) / 5 : 0;
        for (int z = z0 - grow; z <= z1 + grow; ++z) for (int x = x0 - (grow > 1 ? 1 : 0); x <= x1 + (grow > 1 ? 1 : 0); ++x) {
            bool rim = x == x0 - (grow > 1 ? 1 : 0) || x == x1 + (grow > 1 ? 1 : 0) || z == z0 - grow || z == z1 + grow;
            if (!rim) continue;
            if ((b.extra & X_RAGS) && y < 3 && (noise::hash3i(x, y, z, b.seed + 3) & 1)) continue;
            if (!b.robe && z > z0 && z < z1 && b.armor != 2) continue;         // a tunic hangs front and back, mail all round
            m.set(x, y, z, b.skin);
        }
    }
    const u8 trim = b.armor == 3 ? Gold : (b.clothDark ? b.clothDark : LeatherDark);
    m.paint([&](int x, int y, int z, u8 c) -> u8 {
        int ry = y - skirt;
        if (!dressed) {
            if ((b.extra & X_STRIPES) && ((y + x / 2) % 5 == 0)) return b.skinDark;
            if (z < cz - 1 && (noise::hash3i(x / 2, y / 2, z / 2, b.seed + 1) % 3) == 0) return b.skinDark;     // darker back
            if ((noise::hash3i(x, y, z, b.seed + 2) % 9) == 0) return b.skinDark;
            return c;
        }
        if (ry < 0) {                                                                                 // skirt
            if (b.armor == 2 && !b.cloth) return chain(x, y, z);
            u8 base = b.cloth ? b.cloth : armorMat(b, x, y, z);
            if (y <= 1 && b.robe) return trim;
            return (b.clothDark && (x % 4) == 1) ? b.clothDark : base;
        }
        if (ry >= 1 && ry <= 2) return (std::abs(x - (int)cx) <= 1 && z >= z1) ? (u8)Gold : (u8)LeatherDark;   // belt and buckle
        if (b.armor == 3) return (ry % 7 == 0) ? SteelDark : ((std::abs(x - (int)cx) < 1 && z >= z1) ? SteelLight : Steel);
        if (b.armor == 2) return (b.cloth && std::abs(x - cx) < TW * 0.28f && (z >= z1 || z <= z0)) ? b.cloth : chain(x, y, z);     // tabard over mail
        if (b.armor == 1) return (z >= z1 && std::abs(x - (int)cx) < 1) ? LeatherDark : (b.cloth && ry > TH * 0.75f ? b.cloth : ((x + ry) % 6 == 0 ? LeatherDark : Leather));
        return (b.clothDark && ((x + (ry > TH / 2 ? 0 : 1)) % 4) == 1) ? b.clothDark : b.cloth;
    });
    int chestY = skirt + (int)(TH * 0.68f);
    if (b.extra & X_SASH) for (int i = 0; i < TW; ++i) { int y = skirt + 2 + i * (TH - 4) / TW; face(m, x0 + i, y, ClothRed); face(m, x0 + i, y + 1, ClothRedDark); }
    if (b.extra & X_PAINT) for (int x = x0 + 1; x < x1; ++x) if ((x - x0) % 3 != 1) face(m, x, chestY, ClothRed);
    if (b.extra & X_SKULLBELT) { int sx = x0 + 1; stud(m, sx, skirt + 1, Bone); stud(m, sx + 1, skirt + 1, Bone); stud(m, sx, skirt + 2, Bone); stud(m, sx + 1, skirt + 2, Bone); }
    if (b.extra & X_FEMALE) { m.ellipsoid(vec3(cx - TW * 0.22f, chestY, z1 + 0.3f), vec3(TW * 0.17f), dressed ? b.cloth : b.skin); m.ellipsoid(vec3(cx + TW * 0.22f, chestY, z1 + 0.3f), vec3(TW * 0.17f), dressed ? b.cloth : b.skin); }
    if (b.extra & X_SPINES) for (int y = skirt + 2; y < skirt + TH; y += 3) { m.set((int)cx, y, z0 - 1, Bone); m.set((int)cx, y + 1, z0 - 2, White); m.set(x0 - 1, y, (int)cz, Bone); m.set(x1 + 1, y + 1, (int)cz, Bone); }
    if (b.extra & X_STRAW) { for (int x = x0; x <= x1; ++x) if (noise::hash3i(x, 1, 0, b.seed) % 3) { m.set(x, std::max(0, skirt - 1), z1 + 1, Hay); m.set(x, skirt + TH, (int)cz + (x & 1), HayDark); } face(m, (int)cx, chestY, Hay); face(m, (int)cx + 1, chestY - 2, HayDark); }
    if (b.bow) {                                                                                     // quiver on the back
        int qx = (int)cx + 1, qy = skirt + 2, len = std::max(6, TH - 3);
        m.box(qx, qy, z0 - 2, qx + 2, qy + len, z0 - 1, Leather); m.box(qx, qy, z0 - 2, qx + 2, qy, z0 - 1, LeatherDark);
        for (int i = 0; i < 3; ++i) { m.set(qx + i, qy + len + 1, z0 - 2 + (i & 1), BowWood); m.set(qx + i, qy + len + 2, z0 - 2 + (i & 1), ArrowFletch); }
    }
    if (b.armor == 3) { m.box((int)cx - 2, skirt + TH, (int)cz - 2, (int)cx + 2, skirt + TH + 1, (int)cz + 2, SteelDark); }      // gorget
    else m.box((int)cx - 1, skirt + TH - 1, (int)cz - 1, (int)cx + 1, skirt + TH + (dressed ? 0 : 1), (int)cz + 1, b.skin);          // neck
    if (b.armor == 0 && b.cloth && !b.robe) { m.box((int)cx - 1, skirt + TH - 2, z1, (int)cx + 1, skirt + TH - 1, z1, b.skin); }    // open collar
    return m;
}

VoxelModel bipedHead(const Biped& b) {
    BipedDims d = dimsOf(b);
    int R = d.R, P = 7;
    VoxelModel m(2 * R + 2 * P, 2 * R + 12, 2 * R + 2 * P, vec3(R + P, 0, R + P));
    const float cx = (float)(R + P), cy = R + 1.f, cz = (float)(R + P);
    const int ix = R + P, ey = (int)(cy + R * 0.12f), ex = std::max(1, (int)(R * 0.42f)), my = (int)(cy - R * 0.5f);
    vec3 rad(R * 0.92f, (float)R, R * 0.95f);
    const int hs = b.head;
    if (hs == HS_FISH) rad = vec3(R * 1.05f, R * 0.9f, R * 1.1f);
    if (hs == HS_COBRA) rad = vec3(R * 0.85f, R * 0.8f, R * 1.1f);
    m.ellipsoid(vec3(cx, cy, cz), rad, b.skin);
    speckle(m, b.skin, b.skinDark, 9, 1, b.seed + 20);
    auto eyes = [&](u8 mat, int dy = 0, int w = 1) { for (int k = 0; k < w; ++k) { face(m, ix - ex - k, ey + dy, mat); face(m, ix + ex - 1 + k, ey + dy, mat); } };
    auto mouth = [&](u8 mat, int half) { for (int x = ix - half; x < ix + half; ++x) face(m, x, my, mat); };
    auto hairCap = [&](u8 mat, float low, float longBack) {
        m.paint([&](int x, int y, int z, u8 c) -> u8 {
            if (c != b.skin && c != b.skinDark) return c;
            bool top = y > cy + R * low && (z < cz + R * 0.45f || y > cy + R * 0.72f);
            bool back = z < cz - R * 0.25f && y > cy - R * longBack;
            return top || back ? mat : c;
        });
    };
    auto ears = [&](float len, float up, u8 mat) {
        for (int s = -1; s <= 1; s += 2) limb(m, vec3(cx + s * R * 0.85f, cy + R * 0.1f, cz), vec3(cx + s * (R * 0.85f + len), cy + R * 0.1f + up, cz - 1), 1.1f, 0.5f, mat);
    };
    auto horns = [&](float len, u8 mat) {
        for (int s = -1; s <= 1; s += 2) { limb(m, vec3(cx + s * R * 0.55f, cy + R * 0.75f, cz), vec3(cx + s * (R * 0.8f), cy + R * 0.9f + len, cz + 1), 1.0f, 0.5f, mat); }
    };
    auto snout = [&](float len, float w, float h, u8 mat, u8 nose) {
        m.ellipsoid(vec3(cx, cy - R * 0.3f, cz + R * 0.7f + len * 0.4f), vec3(w, h, len), mat);
        int nz = (int)(cz + R * 0.7f + len * 1.35f);
        m.set(ix - 1, (int)(cy - R * 0.2f), nz, nose); m.set(ix, (int)(cy - R * 0.2f), nz, nose);
    };
    switch (hs) {
    case HS_HUMAN: case HS_ELF: case HS_DWARF: default: {
        eyes(b.eye); mouth(b.skinDark, std::max(1, R / 3));
        stud(m, ix - 1, (int)cy - 1, b.skinDark); stud(m, ix, (int)cy - 1, b.skinDark);                 // nose
        if (b.hair) hairCap(b.hair, 0.3f, hs == HS_ELF || (b.extra & X_FEMALE) ? 1.4f : 0.2f);
        if (hs == HS_ELF) ears(2.5f, 2.5f, b.skin);
        if (hs == HS_DWARF || (b.extra & X_BEARD)) {
            u8 beard = b.hair ? b.hair : (u8)FurWhite;
            if (hs == HS_DWARF && !(b.extra & X_FLAME)) beard = FurWhite;
            if (b.extra & X_FLAME) beard = Flame;
            for (int y = my - R; y <= my + 1; ++y) for (int x = ix - R + 1; x < ix + R - 1; ++x) {
                int w = (R - 1) * (y - (my - R) + 2) / (R + 2);
                if (std::abs(x - ix + 0.5f) <= w && y < my + 1) { int z = stud(m, x, std::max(y, 1), beard); (void)z; }
            }
            mouth(b.skinDark, 1);
            stud(m, ix - 1, (int)cy - 1, b.skinDark, 2); stud(m, ix, (int)cy - 1, b.skinDark, 2);         // a big nose
        }
        if (b.extra & X_FLAME) { for (int i = 0; i < 9; ++i) { int x = ix - 3 + (i * 5) % 7, z = (int)cz - 2 + (i * 3) % 5; int top = (int)(cy + R) + 1 + (i % 3); m.box(x, (int)(cy + R * 0.7f), z, x, top, z, i % 3 == 2 ? FlameCore : Flame); } }
        break; }
    case HS_HOOD: {
        m.paint([&](int x, int y, int z, u8 c) -> u8 {
            bool faceHole = z > cz + R * 0.35f && std::abs(x - cx + 0.5f) < R * 0.6f && y < cy + R * 0.45f && y > cy - R * 0.75f;
            return faceHole ? (y < cy - R * 0.1f ? b.skin : (u8)Black) : (b.clothDark && (x + z) % 5 == 0 ? b.clothDark : b.cloth);
        });
        m.ellipsoid(vec3(cx, cy + R * 0.2f, cz - R * 0.5f), vec3(R * 0.8f, R * 0.9f, R * 0.8f), b.cloth);       // the hood's fall
        for (int x = ix - R; x < ix + R; ++x) { int z = (int)(cz + R * 0.35f + std::sqrt(std::max(0.f, R * R * 0.6f - (x - cx + 0.5f) * (x - cx + 0.5f))) * 0.6f); m.set(x, (int)(cy + R * 0.5f), z, b.clothDark ? b.clothDark : b.cloth); }
        eyes(b.eye == Black ? (u8)White : b.eye);
        mouth(b.skinDark, 1);
        break; }
    case HS_HELM: {
        m.paint([&](int x, int y, int z, u8 c) -> u8 { return y == (int)(cy + R * 0.45f) ? SteelLight : Steel; });
        for (int x = ix - ex - 1; x <= ix + ex; ++x) face(m, x, ey, Black);
        if (b.eye != Black) eyes(b.eye);
        for (int x = ix - 2; x <= ix + 1; x += 3) { face(m, x, my, SteelDark); face(m, x, my - 1, SteelDark); }
        for (int z = (int)cz - R + 2; z < (int)cz + R - 1; ++z) { int top = (int)(cy + R) + 1 + (int)(2.f * std::sin((z - cz + R) / (2.f * R) * 3.14159f)); for (int y = (int)(cy + R) - 1; y <= top; ++y) m.set(ix, y, z, b.hair ? b.hair : (u8)ClothRed); }
        break; }
    case HS_CAP: {
        m.paint([&](int x, int y, int z, u8 c) -> u8 { return y > cy + R * 0.3f || z < cz - R * 0.5f ? (y == (int)(cy + R * 0.3f) + 1 ? SteelLight : Steel) : c; });
        for (int y = (int)cy - 1; y <= (int)(cy + R * 0.3f); ++y) stud(m, ix, y, Steel);                    // nasal bar
        eyes(b.eye); mouth(b.skinDark, std::max(1, R / 3));
        if (b.extra & X_BEARD) for (int x = ix - 2; x <= ix + 1; ++x) { stud(m, x, my - 1, b.hair ? b.hair : (u8)Hair); stud(m, x, my - 2, b.hair ? b.hair : (u8)Hair); }
        break; }
    case HS_GOBLINOID: {
        ears(R * 0.9f, R * 0.5f, b.skin);
        eyes(b.eye == Black ? (u8)EyeGlow : b.eye, 0, R > 4 ? 2 : 1);
        m.ellipsoid(vec3(cx, cy - R * 0.2f, cz + R * 0.95f), vec3(R * 0.25f, R * 0.3f, R * 0.4f), b.skinDark);     // nose
        mouth(Black, std::max(2, R / 2)); face(m, ix - std::max(2, R / 2), my + 1, White); face(m, ix + std::max(2, R / 2) - 1, my + 1, White);
        if (b.hair) { hairCap(b.hair, 0.55f, -1.f); }
        break; }
    case HS_ORC: {
        m.ellipsoid(vec3(cx, cy - R * 0.45f, cz + R * 0.35f), vec3(R * 0.85f, R * 0.5f, R * 0.75f), b.skin);       // heavy jaw
        ears(R * 0.4f, R * 0.3f, b.skinDark);
        for (int x = ix - ex - 1; x <= ix + ex; ++x) stud(m, x, ey + 1, b.skinDark);                              // brow
        eyes(b.eye == Black ? (u8)EyeRed : b.eye);
        mouth(Black, std::max(2, R / 2));
        for (int s = -1; s <= 1; s += 2) { int x = ix + (s < 0 ? -std::max(2, R / 2) : std::max(2, R / 2) - 1); stud(m, x, my, White); stud(m, x, my + 1, White); stud(m, x, my + 2, Bone); }   // tusks
        if (b.hair) hairCap(b.hair, 0.6f, 0.6f);
        break; }
    case HS_SNOUT: case HS_RAT: case HS_PIG: case HS_LIZARD: case HS_BEAST: {
        float len = hs == HS_LIZARD ? R * 1.0f : (hs == HS_PIG ? R * 0.45f : (hs == HS_RAT ? R * 0.8f : R * 0.65f));
        snout(len, R * (hs == HS_PIG ? 0.5f : 0.42f), R * 0.38f, hs == HS_BEAST ? b.skinDark : b.skin, hs == HS_PIG ? (u8)Tongue : (u8)Black);
        eyes(b.eye == Black && hs != HS_BEAST ? (u8)EyeGlow : b.eye);
        if (hs == HS_RAT) { for (int s = -1; s <= 1; s += 2) m.ellipsoid(vec3(cx + s * R * 0.7f, cy + R * 0.85f, cz - 1), vec3(R * 0.4f, R * 0.45f, 1.0f), Tongue); }
        else if (hs == HS_SNOUT) for (int s = -1; s <= 1; s += 2) limb(m, vec3(cx + s * R * 0.55f, cy + R * 0.7f, cz), vec3(cx + s * R * 0.75f, cy + R * 1.5f, cz - 1), 1.3f, 0.5f, b.skinDark);   // upright ears
        else if (hs == HS_PIG) ears(R * 0.5f, -R * 0.2f, b.skinDark);
        else if (hs == HS_BEAST) { horns(R * 0.6f, Bone); hairCap(b.hair ? b.hair : b.skinDark, 0.2f, 1.2f); }
        if (hs == HS_LIZARD || (b.extra & X_CREST)) for (int z = (int)cz - R; z < (int)cz + R; ++z) { int top = (int)(cy + R) + ((z & 1) ? 2 : 1); for (int y = (int)(cy + R * 0.6f); y <= top; ++y) m.set(ix, y, z, hs == HS_LIZARD ? b.skinDark : (u8)ClothRed); }
        {   // teeth along the muzzle
            int nz = (int)(cz + R * 0.7f + len * 1.0f);
            m.set(ix - 2, (int)(cy - R * 0.55f), nz, White); m.set(ix + 1, (int)(cy - R * 0.55f), nz, White);
            if (hs == HS_RAT) { m.set(ix - 1, (int)(cy - R * 0.6f), nz + 1, Bone); m.set(ix, (int)(cy - R * 0.6f), nz + 1, Bone); }
            if (hs == HS_PIG) { m.set(ix - 2, (int)(cy - R * 0.35f), nz, Bone); m.set(ix + 1, (int)(cy - R * 0.35f), nz, Bone); }
        }
        if (b.hair && hs == HS_SNOUT) m.paint([&](int x, int y, int z, u8 c) -> u8 { return (c == b.skin) && z < cz - R * 0.2f && y > cy && (noise::hash3i(x, y, z, b.seed) & 1) ? b.hair : c; });   // mane
        break; }
    case HS_CORPSE: {
        for (int k = 0; k < 2; ++k) { face(m, ix - ex - k, ey, Black, 2); face(m, ix + ex - 1 + k, ey, Black, 2); face(m, ix - ex - k, ey + 1, Black); face(m, ix + ex - 1 + k, ey + 1, Black); }
        if (b.eye != Black) eyes(b.eye);
        for (int x = ix - 2; x <= ix + 1; ++x) { face(m, x, my, Black); face(m, x, my - 1, (x & 1) ? Bone : Black); }
        face(m, ix, (int)cy - 1, Black);
        if (b.hair) m.paint([&](int x, int y, int z, u8 c) -> u8 { return c == b.skin && y > cy + R * 0.55f && (noise::hash3i(x, y, z, b.seed + 31) % 3) == 0 ? b.hair : c; });
        speckle(m, b.skin, Blood, 23, 1, b.seed + 32);
        break; }
    case HS_FISH: {
        for (int s = -1; s <= 1; s += 2) { m.ellipsoid(vec3(cx + s * R * 0.8f, cy + R * 0.35f, cz + R * 0.45f), vec3(R * 0.32f), b.eye == Black ? (u8)WaspYellow : b.eye); m.set((int)(cx + s * R * 0.95f + (s < 0 ? -1 : 0)), (int)(cy + R * 0.35f), (int)(cz + R * 0.6f), Black); }
        for (int x = ix - R + 1; x < ix + R - 1; ++x) { face(m, x, my, Black); if (x & 1) face(m, x, my + 1, White); }
        for (int z = (int)cz - R; z < (int)cz + R - 1; ++z) { int top = (int)(cy + R * 0.9f) + 1 + (int)(2.5f * std::sin((z - cz + R) / (2.f * R) * 3.14159f)); for (int y = (int)(cy + R * 0.5f); y <= top; ++y) m.set(ix, y, z, (z & 1) ? b.skinDark : (u8)ScaleSea); }   // fin
        for (int s = -1; s <= 1; s += 2) for (int k = 0; k < 3; ++k) m.set((int)(cx + s * R * 0.9f), (int)(cy - R * 0.3f) + k, (int)cz - 1 - k, b.skinDark);     // gills
        break; }
    case HS_SACK: {
        m.paint([&](int x, int y, int z, u8 c) -> u8 { return (noise::hash3i(x / 2, y, z / 2, b.seed) % 4) == 0 ? (u8)HayDark : (u8)Rope; });
        eyes(b.eye == Black ? (u8)EyeGlow : b.eye, 0, 2); face(m, ix - ex, ey + 1, Black); face(m, ix + ex - 1, ey + 1, Black);
        for (int x = ix - 3; x <= ix + 2; ++x) { face(m, x, my + ((x & 1) ? 1 : 0), Black); }                          // stitched grin
        m.box(ix - R, 0, (int)cz - R + 1, ix + R - 1, 0, (int)cz + R - 2, Rope);
        for (int x = ix - R - 3; x <= ix + R + 2; ++x) for (int z = (int)cz - R - 3; z <= (int)cz + R + 2; ++z) { float dd = length(vec2(x + 0.5f - cx, z + 0.5f - cz)); if (dd < R + 3.2f) m.set(x, (int)(cy + R * 0.55f), z, (x + z) % 5 == 0 ? HayDark : Hay); }   // straw hat
        m.ellipsoid(vec3(cx, cy + R * 0.9f, cz), vec3(R * 0.7f, R * 0.5f, R * 0.7f), Hay);
        for (int i = 0; i < 6; ++i) m.set(ix - 3 + i, 1, (int)cz + R - 1 - (i & 1), Hay);
        break; }
    case HS_MUSHROOM: {
        m.ellipsoid(vec3(cx, cy + R * 0.75f, cz), vec3(R + 5.f, R * 0.7f, R + 5.f), MushCap);
        m.paint([&](int x, int y, int z, u8 c) -> u8 {
            if (c != MushCap) return c;
            if (y < cy + R * 0.5f) return MushStem;                                                    // gills underneath
            return (noise::hash3i(x / 2, y / 2, z / 2, b.seed + 40) % 5) == 0 ? (u8)MushSpot : c;
        });
        eyes(Black, 0, 1); face(m, ix - ex, ey - 1, Black); face(m, ix + ex - 1, ey - 1, Black);
        mouth(b.skinDark, 1);
        break; }
    case HS_HORNED: {
        horns(R * 0.9f, b.extra & X_FLAME ? (u8)Charcoal : (u8)Bone);
        ears(R * 0.6f, R * 0.4f, b.skin);
        eyes(b.eye == Black ? (u8)WaspYellow : b.eye, 0, R > 4 ? 2 : 1);
        for (int x = ix - ex - 1; x <= ix + ex; ++x) if (x != ix && x != ix - 1) stud(m, x, ey + 1 + (std::abs(x - ix) > ex - 1 ? 1 : 0), b.skinDark);
        mouth(Black, std::max(2, R / 2)); for (int x = ix - 2; x <= ix + 1; x += 3) face(m, x, my + 1, White);
        stud(m, ix - 1, my - R / 2, b.skinDark); stud(m, ix, my - R / 2 - 1, b.skinDark);                 // pointed chin
        break; }
    case HS_APE: {
        m.ellipsoid(vec3(cx, cy - R * 0.25f, cz + R * 0.55f), vec3(R * 0.6f, R * 0.5f, R * 0.6f), SkinDark);      // bare muzzle
        for (int x = ix - ex - 1; x <= ix + ex; ++x) { stud(m, x, ey + 1, b.skinDark, 2); }
        eyes(b.eye);
        for (int x = ix - 2; x <= ix + 1; ++x) face(m, x, my, Black);
        face(m, ix - 1, (int)cy - 1, Black); face(m, ix, (int)cy - 1, Black);
        m.ellipsoid(vec3(cx, cy + R * 0.8f, cz - R * 0.2f), vec3(R * 0.6f, R * 0.5f, R * 0.7f), b.skin);          // crest
        break; }
    case HS_COBRA: {
        for (int y = 0; y <= (int)(cy + R * 0.6f); ++y) {                                             // spread hood
            float t = y / (cy + R * 0.6f), w = (R + 3.5f) * std::sin(t * 2.6f + 0.3f);
            for (int x = (int)(cx - w); x <= (int)(cx + w - 1); ++x) { m.set(x, y, (int)cz - 2, (std::abs(x - ix) % 3 == 0) ? b.skinDark : b.skin); m.set(x, y, (int)cz - 3, b.skinDark); }
        }
        snout(R * 0.5f, R * 0.5f, R * 0.35f, b.skin, Black);
        eyes(b.eye == Black ? (u8)WaspYellow : b.eye);
        { int nz = (int)(cz + R * 1.2f); m.set(ix - 2, (int)(cy - R * 0.6f), nz, White); m.set(ix + 1, (int)(cy - R * 0.6f), nz, White); m.set(ix, (int)(cy - R * 0.5f), nz + 1, Tongue); m.set(ix, (int)(cy - R * 0.5f), nz + 2, Tongue); }
        break; }
    case HS_SPIDER: {
        for (int k = 0; k < 4; ++k) { face(m, ix - 1 - k, ey + (k & 1) * 2 - (k / 2), k < 2 ? EyeRed : Black); face(m, ix + k, ey + (k & 1) * 2 - (k / 2), k < 2 ? EyeRed : Black); }
        for (int s = -1; s <= 1; s += 2) limb(m, vec3(cx + s * R * 0.4f, cy - R * 0.5f, cz + R * 0.7f), vec3(cx + s * R * 0.15f, cy - R * 1.0f, cz + R * 1.2f), 1.2f, 0.5f, Chitin);   // mandibles
        m.paint([&](int x, int y, int z, u8 c) -> u8 { return c == b.skin && y > cy + R * 0.3f && (noise::hash3i(x, y, z, b.seed) % 3) ? b.skinDark : c; });
        break; }
    case HS_BLANK: {
        eyes(b.eye == Black ? (u8)White : b.eye, 0, 2);
        break; }
    }
    if (b.extra & X_HALO) for (int i = 0; i < 24; ++i) { float a = i * 0.2618f; m.set((int)(cx + std::cos(a) * (R + 0.5f)), (int)(cy + R + 3), (int)(cz + std::sin(a) * (R + 0.5f)), HolyGlow); }
    return m;
}

// A wing for an upright creature: a panel in the x-y plane reaching out to +x (the left wing) or -x.
VoxelModel bipedWing(const Biped& b, bool right) {
    BipedDims d = dimsOf(b);
    int span = b.wings == 3 ? (int)(d.H * 0.45f) : (int)(d.H * (b.wings == 1 ? 0.62f : 0.5f)), tall = b.wings == 3 ? (int)(d.H * 0.4f) : (int)(d.H * 0.55f);
    span = std::max(span, 6); tall = std::max(tall, 6);
    VoxelModel m(span + 2, tall + 2, 3, vec3(right ? span + 1.5f : 0.5f, tall * 0.75f, 1.5f));
    for (int i = 0; i <= span; ++i) {
        float t = (float)i / span;
        int x = right ? span - i : i;
        int top = (int)(tall * (0.75f + 0.25f * std::sin(t * 2.2f)));
        int bot;
        u8 a, c;
        if (b.wings == 1) { bot = (int)(tall * (0.55f - 0.55f * std::sin(t * 1.9f + 0.4f))) + (i % 3 == 0 ? 1 : 0); a = b.hair == FeatherDark ? (u8)FeatherDark : (u8)Feather; c = b.hair == FeatherDark ? (u8)FurBlack : (u8)LinenDark; }
        else if (b.wings == 2) { bot = (int)(tall * (0.35f + 0.25f * std::fabs(std::sin(t * 9.f)))); a = b.skinDark; c = b.skin; }
        else { bot = (int)(tall * (0.5f - 0.45f * std::sin(t * 3.0f))); a = Linen; c = ArcaneGlow; top = (int)(tall * (0.6f + 0.4f * std::sin(t * 2.8f))); }
        bot = clamp(bot, 0, top);
        for (int y = bot; y <= top; ++y) {
            bool edge = y == top || y == bot;
            u8 mat = b.wings == 1 ? ((i % 3 == 0 || edge) ? c : a) : (b.wings == 2 ? ((i % (span / 3 + 1) == 0 || y == top) ? c : a) : ((i + y) % 4 == 0 ? c : a));
            m.set(x, y, 1, mat);
        }
        if (b.wings != 3) m.set(x, top, 1 + (i < span / 2 ? 1 : 0), b.wings == 1 ? a : c);        // the leading bone
    }
    return m;
}
VoxelModel bipedTail(const Biped& b) {
    BipedDims d = dimsOf(b);
    int len = (int)(d.H * (b.tail == 2 ? 0.5f : 0.45f));
    float r0 = b.tail == 2 ? d.LW * 0.75f : 1.1f;
    VoxelModel m((int)(r0 * 2) + 6, (int)(len * 0.6f) + 6, len + 4, vec3(r0 + 3, len * 0.6f + 2, len + 2.f));
    vec3 a(r0 + 3, len * 0.6f + 2, len + 1.f), mid(r0 + 3, len * 0.15f + 2, len * 0.45f), end(r0 + 3, len * 0.3f + 2, 2.f);
    limb(m, a, mid, r0, r0 * 0.6f, b.skin); limb(m, mid, end, r0 * 0.6f, 0.5f, b.tail == 2 ? b.skinDark : b.skin);
    if (b.tail == 1 && (b.head == HS_HORNED)) { m.set((int)end.x, (int)end.y + 1, 1, b.skinDark); m.set((int)end.x - 1, (int)end.y, 1, b.skinDark); m.set((int)end.x + 1, (int)end.y, 1, b.skinDark); m.set((int)end.x, (int)end.y, 0, b.skinDark); }
    speckle(m, b.skin, b.skinDark, 5, 1, b.seed + 60);
    return m;
}

void buildBiped(MeshSink& r, ActorDef& d, const Biped& b) {
    BipedDims q = dimsOf(b);
    d.leg = part(r, [&]() { return bipedLeg(b); });
    d.torso = part(r, [&]() { return bipedTorso(b); }, &d.debrisMats);
    d.head = part(r, [&]() { return bipedHead(b); }, &d.debrisMats);
    d.arm = part(r, [&]() { return bipedArm(b); });
    d.weapon = weaponMesh(r, b.weapon);
    if (b.bow) d.offhand = weaponMesh(r, W_BOW);
    if (b.shield) { d.offItem = weaponMesh(r, b.armor >= 2 ? W_SHIELD : W_SHIELD_WOOD); d.shield = true; }
    if (b.wings) { d.part[0] = part(r, [&]() { return bipedWing(b, false); }); d.part[1] = part(r, [&]() { return bipedWing(b, true); }); }
    if (b.tail) d.part[2] = part(r, [&]() { return bipedTail(b); });
    d.hipX = (q.TW * 0.5f - q.LW * 0.5f - 0.2f) * V; d.legLen = q.L * V;
    d.shoulderX = (q.TW * 0.5f + q.AW * 0.5f + 0.4f) * V; d.shoulderY = (q.L + q.TH - 2) * V; d.neckY = (q.L + q.TH) * V; d.armLen = (q.AL - 1) * V;
    d.radius = clamp(q.TW * V * 0.62f, 0.16f, 0.5f); d.height = q.H * V;
    d.m[0] = q.TD * 0.5f * V;          // how far behind the spine wings and tail attach
    d.m[1] = (b.extra & X_FOURARMS) ? 1.f : 0.f;
    d.stride = 3.6f * 1.85f / std::max(0.5f, b.h);
}

// ---------------------------------------------------------------------------
// four-legged beasts, and the two-legged ones built the same way (raptor, cockatrice)
// ---------------------------------------------------------------------------
enum QuadHead { QH_DOG = 0, QH_CAT, QH_HORSE, QH_BOAR, QH_RAT, QH_BADGER, QH_CAMEL, QH_FROG, QH_EAGLE, QH_RAPTOR, QH_ROOSTER, QH_SABRE, QH_NONE };
enum QuadTail { QT_NONE = 0, QT_THIN, QT_BUSHY, QT_HORSE, QT_STUB, QT_RAT, QT_THICK, QT_TUFT, QT_FAN };
enum QuadExtra { QX_MANE = 1, QX_STRIPE = 2, QX_SPOTS = 4, QX_HUMP = 8, QX_SPIKES = 16, QX_SADDLE = 32, QX_WARTS = 64, QX_HOOVES = 128, QX_FEATHERED = 256, QX_COLLAR = 512, QX_BRISTLES = 1024 };

struct Quad {
    float len = 1.1f, tall = 0.7f, girth = 0.2f;      // body length, height of the back, body half-thickness (meters)
    u8 fur = FurBrown, furDark = FurBrownDark, belly = FurTan;
    int head = QH_DOG; float headSize = 0.14f, neck = 0.25f, neckUp = 0.5f;
    int tail = QT_THIN;
    int legs = 4; float legThick = 0.05f;
    int wings = 0;
    int extra = 0;
    u8 eye = Black;
    uint32_t seed = 1;
};

VoxelModel quadBody(const Quad& q) {
    int gl = cells(q.len), gr = cells(q.girth);
    int X = gr * 2 + 8, Y = gr * 2 + 12, Z = gl + 8;
    VoxelModel m(X, Y, Z, vec3(X * 0.5f, gr + 3.f, Z * 0.5f));
    vec3 c(X * 0.5f, gr + 3.f, Z * 0.5f);
    m.ellipsoid(c, vec3(gr * 0.95f, (float)gr, gl * 0.5f), q.fur);
    m.ellipsoid(c + vec3(0, gr * 0.12f, gl * 0.25f), vec3(gr * 1.02f, gr * 1.05f, gl * 0.3f), q.fur);       // chest and shoulders
    m.ellipsoid(c + vec3(0, 0, -gl * 0.27f), vec3(gr * 0.95f, gr * 0.98f, gl * 0.26f), q.fur);              // haunches
    if (q.extra & QX_HUMP) m.ellipsoid(c + vec3(0, gr * 0.95f, -gl * 0.02f), vec3(gr * 0.7f, gr * 0.75f, gl * 0.22f), q.fur);
    m.paint([&](int x, int y, int z, u8 col) -> u8 {
        float ry = (y - c.y) / gr;
        if (ry < -0.45f) return q.belly;
        if ((q.extra & QX_STRIPE) && ry > -0.1f && ((z + (int)(std::fabs(x - c.x) * 0.7f)) % 6) < 2) return q.furDark;
        if ((q.extra & QX_SPOTS) && (noise::hash3i(x / 3, y / 3, z / 3, q.seed + 1) % 4) == 0) return q.furDark;
        if ((q.extra & QX_WARTS) && (noise::hash3i(x / 2, y / 2, z / 2, q.seed + 2) % 5) == 0) return q.furDark;
        if (ry > 0.55f && (noise::hash3i(x, y, z / 2, q.seed + 3) % 3) != 0) return q.furDark;                   // darker along the back
        return (noise::hash3i(x, y, z, q.seed + 4) % 11) == 0 ? q.furDark : col;
    });
    if (q.extra & (QX_SPIKES | QX_BRISTLES)) for (int z = 5; z < Z - 5; z += (q.extra & QX_SPIKES) ? 3 : 1) { int y = (int)(c.y + gr * 0.95f); if (m.get((int)c.x, y - 1, z) || m.get((int)c.x, y - 2, z)) { m.set((int)c.x, y, z, (q.extra & QX_SPIKES) ? Bone : q.furDark); m.set((int)c.x, y + 1, z, (q.extra & QX_SPIKES) ? White : q.furDark); } }
    if (q.extra & QX_SADDLE) { for (int z = (int)c.z - 4; z <= (int)c.z + 4; ++z) for (int x = (int)(c.x - gr); x < (int)(c.x + gr); ++x) for (int y = (int)c.y; y < Y; ++y) if (m.get(x, y, z) && !m.get(x, y + 1, z)) { m.set(x, y + 1, z, (z == (int)c.z - 4 || z == (int)c.z + 4) ? ClothRedDark : ClothRed); } }
    return m;
}

VoxelModel quadHead(const Quad& q) {
    int R = std::max(2, cells(q.headSize)), nl = cells(q.neck), nr = std::max(1, (int)(cells(q.girth) * 0.55f));
    float up = nl * q.neckUp, fw = nl * std::sqrt(std::max(0.f, 1.f - q.neckUp * q.neckUp));
    int P = R * 2 + 8;
    VoxelModel m(P * 2, (int)up + 2 * R + P, (int)fw + 3 * R + P + 10, vec3((float)P, R + 4.f, R + 5.f));
    vec3 base((float)P, R + 4.f, R + 5.f), hc = base + vec3(0, up, fw);
    const int ix = P; const int hs = q.head;
    if (hs != QH_FROG) limb(m, base, hc, (float)nr * 1.15f, std::max(1.f, nr * 0.8f), q.fur);
    float mz = R * (hs == QH_HORSE || hs == QH_CAMEL ? 1.5f : (hs == QH_CAT || hs == QH_SABRE ? 0.6f : (hs == QH_RAPTOR ? 1.4f : 1.0f)));   // muzzle length
    u8 skull = q.fur;
    if (hs == QH_FROG) { m.ellipsoid(hc, vec3(R * 1.25f, R * 0.8f, R * 1.1f), q.fur); }
    else if (hs == QH_EAGLE || hs == QH_ROOSTER) { m.ellipsoid(hc, vec3(R * 0.85f, R * 0.95f, R * 0.95f), hs == QH_EAGLE ? (u8)Feather : q.fur); skull = hs == QH_EAGLE ? (u8)Feather : q.fur; }
    else m.ellipsoid(hc, vec3(R * 0.9f, R * 0.9f, (float)R), q.fur);
    vec3 mc = hc + vec3(0, -R * 0.25f, R * 0.6f + mz * 0.5f);
    auto eyeAt = [&](float ex, float eyy, float ez) { for (int s = -1; s <= 1; s += 2) { int x = (int)(hc.x + s * ex + (s < 0 ? -0.5f : 0)); m.set(x, (int)(hc.y + eyy), (int)(hc.z + ez), q.eye == Black ? (u8)Black : q.eye); } };
    switch (hs) {
    case QH_DOG: case QH_RAT: case QH_BADGER: case QH_BOAR: default: {
        m.ellipsoid(mc, vec3(R * (hs == QH_BOAR ? 0.6f : 0.48f), R * 0.45f, mz * 0.75f), hs == QH_BADGER ? (u8)FurWhite : q.fur);
        m.set(ix - 1, (int)mc.y, (int)(mc.z + mz * 0.75f), Black); m.set(ix, (int)mc.y, (int)(mc.z + mz * 0.75f), Black);         // nose
        for (int s = -1; s <= 1; s += 2) {
            if (hs == QH_RAT) m.ellipsoid(hc + vec3(s * R * 0.75f, R * 0.8f, -1), vec3(R * 0.5f, R * 0.55f, 1.f), Tongue);
            else if (hs == QH_BADGER || hs == QH_BOAR) m.ellipsoid(hc + vec3(s * R * 0.7f, R * 0.75f, -1), vec3(1.2f), q.furDark);
            else limb(m, hc + vec3(s * R * 0.55f, R * 0.6f, -1), hc + vec3(s * R * 0.7f, R * 1.5f, -1), 1.2f, 0.5f, q.furDark);
            m.set((int)(mc.x + s * R * 0.35f + (s < 0 ? -0.5f : 0)), (int)(mc.y - R * 0.4f), (int)(mc.z + mz * 0.45f), White);           // fangs
            if (hs == QH_BOAR) limb(m, mc + vec3(s * R * 0.55f, -R * 0.2f, mz * 0.4f), mc + vec3(s * R * 0.8f, R * 0.5f, mz * 0.7f), 0.8f, 0.5f, Bone);   // tusks
        }
        if (hs == QH_BADGER) for (int z = (int)(hc.z - R); z < (int)(mc.z + mz); ++z) for (int s = -1; s <= 1; s += 2) for (int y = (int)hc.y; y < (int)(hc.y + R + 1); ++y) { int x = (int)(hc.x + s * R * 0.45f + (s < 0 ? -0.5f : 0)); if (m.get(x, y, z)) m.set(x, y, z, FurBlack); }   // face stripes
        eyeAt(R * 0.55f, R * 0.15f, R * 0.75f);
        break; }
    case QH_CAT: case QH_SABRE: {
        m.ellipsoid(mc, vec3(R * 0.55f, R * 0.42f, mz * 0.9f), q.belly);
        m.set(ix - 1, (int)(mc.y + 1), (int)(mc.z + mz * 0.9f), Tongue); m.set(ix, (int)(mc.y + 1), (int)(mc.z + mz * 0.9f), Tongue);
        for (int s = -1; s <= 1; s += 2) {
            m.ellipsoid(hc + vec3(s * R * 0.6f, R * 0.85f, -R * 0.2f), vec3(1.3f, 1.5f, 1.f), q.furDark);
            int fx = (int)(mc.x + s * R * 0.35f + (s < 0 ? -0.5f : 0)), fz = (int)(mc.z + mz * 0.6f);
            int fl = hs == QH_SABRE ? R : 1;
            for (int k = 1; k <= fl; ++k) m.set(fx, (int)(mc.y - R * 0.3f) - k, fz, k > 2 ? Bone : White);
        }
        eyeAt(R * 0.5f, R * 0.2f, R * 0.8f);
        break; }
    case QH_HORSE: case QH_CAMEL: {
        m.ellipsoid(mc + vec3(0, -R * 0.2f, 0), vec3(R * 0.5f, R * 0.5f, mz * 0.8f), q.fur);
        m.ellipsoid(mc + vec3(0, -R * 0.3f, mz * 0.6f), vec3(R * 0.42f, R * 0.4f, R * 0.4f), hs == QH_CAMEL ? q.belly : q.furDark);
        for (int s = -1; s <= 1; s += 2) { limb(m, hc + vec3(s * R * 0.5f, R * 0.7f, -1), hc + vec3(s * R * 0.6f, R * 1.4f, -1), 1.0f, 0.5f, q.fur); m.set((int)(mc.x + s * 1.5f), (int)(mc.y - R * 0.2f), (int)(mc.z + mz * 0.95f), Black); }
        eyeAt(R * 0.75f, R * 0.2f, R * 0.5f);
        break; }
    case QH_FROG: {
        for (int s = -1; s <= 1; s += 2) { m.ellipsoid(hc + vec3(s * R * 0.75f, R * 0.7f, R * 0.2f), vec3(R * 0.38f), WaspYellow); m.set((int)(hc.x + s * R * 0.75f + (s < 0 ? -0.5f : 0)), (int)(hc.y + R * 0.75f), (int)(hc.z + R * 0.5f), Black); }
        for (int x = ix - R; x < ix + R; ++x) { int z = (int)(hc.z + std::sqrt(std::max(0.f, 1.f - (x - hc.x + 0.5f) * (x - hc.x + 0.5f) / (R * R * 1.5f))) * R * 1.05f); m.set(x, (int)(hc.y - R * 0.15f), z, Black); }
        m.paint([&](int x, int y, int z, u8 c) -> u8 { return c == q.fur && y < hc.y - R * 0.2f ? q.belly : c; });
        break; }
    case QH_EAGLE: case QH_ROOSTER: {
        u8 beak = hs == QH_EAGLE ? (u8)WaspYellow : (u8)Brass;
        limb(m, hc + vec3(0, -R * 0.1f, R * 0.8f), hc + vec3(0, -R * 0.5f, R * 0.8f + mz * 0.9f), R * 0.38f, 0.6f, beak);
        m.set(ix - 1, (int)(hc.y - R * 0.8f), (int)(hc.z + R * 0.8f + mz * 0.8f), beak); m.set(ix, (int)(hc.y - R * 0.8f), (int)(hc.z + R * 0.8f + mz * 0.8f), beak);
        if (hs == QH_ROOSTER) { for (int z = (int)(hc.z - R * 0.6f); z < (int)(hc.z + R * 0.8f); ++z) { int top = (int)(hc.y + R) + 1 + ((z & 1) ? 2 : 0); for (int y = (int)(hc.y + R * 0.6f); y <= top; ++y) m.set(ix, y, z, ClothRed); } m.box(ix - 1, (int)(hc.y - R * 1.3f), (int)(hc.z + R * 0.5f), ix, (int)(hc.y - R * 0.6f), (int)(hc.z + R * 0.6f), ClothRedDark); }
        eyeAt(R * 0.7f, R * 0.2f, R * 0.5f);
        if (q.eye != Black) eyeAt(R * 0.7f, R * 0.2f, R * 0.5f);
        break; }
    case QH_RAPTOR: {
        m.ellipsoid(mc, vec3(R * 0.5f, R * 0.5f, mz * 0.8f), q.fur);
        for (int z = (int)(mc.z - mz * 0.3f); z < (int)(mc.z + mz * 0.75f); z += 2) for (int s = -1; s <= 1; s += 2) m.set((int)(mc.x + s * R * 0.3f + (s < 0 ? -0.5f : 0)), (int)(mc.y - R * 0.5f), z, White);
        for (int z = (int)(mc.z - mz * 0.4f); z < (int)(mc.z + mz * 0.8f); ++z) for (int x = ix - R; x < ix + R; ++x) if (m.get(x, (int)(mc.y - R * 0.15f), z) && !m.get(x - 1, (int)(mc.y - R * 0.15f), z)) { m.set(x, (int)(mc.y - R * 0.15f), z, Black); }
        eyeAt(R * 0.7f, R * 0.3f, R * 0.3f);
        break; }
    case QH_NONE: break;
    }
    if (q.extra & QX_MANE) {
        u8 mane = hs == QH_HORSE ? q.furDark : q.furDark;
        if (hs == QH_CAT) m.ellipsoid(hc + vec3(0, -R * 0.1f, -R * 0.6f), vec3(R * 1.5f, R * 1.5f, R * 0.9f), mane);
        else for (int i = 0; i <= nl; ++i) { vec3 p = mix(base, hc, (float)i / std::max(1, nl)) + vec3(0, nr * 1.0f, -nr * 0.6f); m.box(ix - 1, (int)p.y, (int)p.z, ix, (int)p.y + 2, (int)p.z + 1, mane); }
        if (hs == QH_CAT) { m.ellipsoid(hc, vec3(R * 0.9f, R * 0.9f, (float)R), q.fur); m.ellipsoid(mc, vec3(R * 0.55f, R * 0.42f, mz * 0.9f), q.belly); eyeAt(R * 0.5f, R * 0.2f, R * 0.8f); m.set(ix - 1, (int)(mc.y + 1), (int)(mc.z + mz * 0.9f), Tongue); m.set(ix, (int)(mc.y + 1), (int)(mc.z + mz * 0.9f), Tongue); }
    }
    if (q.extra & QX_COLLAR) { vec3 p = mix(base, hc, 0.6f); for (int x = ix - nr - 1; x <= ix + nr; ++x) for (int z = (int)p.z - 1; z <= (int)p.z; ++z) for (int y = (int)p.y - nr - 1; y <= (int)p.y + nr + 1; ++y) if (m.get(x, y, z)) m.set(x, y, z, (x == ix && y < p.y) ? Iron : LeatherDark); }
    (void)skull;
    speckle(m, q.fur, q.furDark, 8, 1, q.seed + 12);
    return m;
}

VoxelModel quadLeg(const Quad& q, float lenM) {
    int L = cells(lenM), T = std::max(1, cells(q.legThick));
    VoxelModel m(T * 2 + 5, L + 2, T * 2 + 7, vec3(T + 2.5f, (float)L, T + 2.5f));
    vec3 top(T + 2.5f, L - 0.5f, T + 2.5f), knee(T + 2.5f, L * 0.48f, T + 2.5f + (q.legs == 2 ? T * 1.2f : T * 0.5f)), foot(T + 2.5f, 1.2f, T + 2.5f);
    limb(m, top, knee, T * 1.25f, T * 0.85f, q.fur);
    limb(m, knee, foot, T * 0.85f, T * 0.7f, q.legs == 2 ? q.furDark : q.fur);
    if (q.extra & QX_HOOVES) m.box((int)foot.x - T, 0, (int)foot.z - T, (int)foot.x + T - 1, 1, (int)foot.z + T, Black);
    else { m.box((int)foot.x - T, 0, (int)foot.z - T, (int)foot.x + T - 1, 0, (int)foot.z + T + 1, q.furDark); for (int x = (int)foot.x - T; x < (int)foot.x + T; x += std::max(1, T)) m.set(x, 0, (int)foot.z + T + 2, q.legs == 2 ? Black : White); }
    if (q.legs == 2 && T > 1) { m.set((int)foot.x - T, 1, (int)foot.z + T + 1, Black); m.set((int)foot.x - T, 2, (int)foot.z + T + 2, Bone); }      // the killing claw
    speckle(m, q.fur, q.furDark, 6, 1, q.seed + 14);
    return m;
}

VoxelModel quadTail(const Quad& q) {
    int gr = cells(q.girth), L = cells(q.tail == QT_STUB ? q.girth * 0.6f : (q.tail == QT_THICK ? q.len * 0.9f : (q.tail == QT_FAN ? q.len * 0.5f : q.len * 0.55f)));
    float r0 = q.tail == QT_THICK ? gr * 0.7f : (q.tail == QT_BUSHY ? gr * 0.4f : (q.tail == QT_FAN ? 1.2f : std::max(0.7f, gr * 0.16f)));
    int X = (int)(r0 * 2) + 12, Y = L + 8;
    VoxelModel m(X, Y, L + 6, vec3(X * 0.5f, Y * 0.6f, L + 3.f));
    vec3 a(X * 0.5f, Y * 0.6f, L + 2.f), end;
    switch (q.tail) {
    case QT_THICK: end = a + vec3(0, -L * 0.12f, -(float)L); limb(m, a, end, r0, 0.6f, q.fur); for (int z = 3; z < L; z += 3) m.set((int)a.x, (int)(a.y + r0 * (float)z / L), z, q.furDark); break;
    case QT_BUSHY: end = a + vec3(0, -L * 0.35f, -L * 0.9f); limb(m, a, mix(a, end, 0.6f), r0 * 0.7f, r0 * 1.2f, q.fur); limb(m, mix(a, end, 0.6f), end, r0 * 1.2f, 0.6f, q.furDark); break;
    case QT_HORSE: end = a + vec3(0, -L * 0.9f, -L * 0.35f); limb(m, a, a + vec3(0, 0, -2), r0, r0, q.fur); for (int i = 0; i < 5; ++i) limb(m, a + vec3(0, 0, -2), end + vec3((i - 2) * 0.8f, (i & 1) * 2.f, 0), 0.8f, 0.5f, q.furDark); break;
    case QT_TUFT: end = a + vec3(0, -L * 0.7f, -L * 0.5f); limb(m, a, end, r0, r0 * 0.8f, q.fur); m.ellipsoid(end, vec3(r0 * 2.2f), q.furDark); break;
    case QT_RAT: end = a + vec3(0, -L * 0.3f, -(float)L); limb(m, a, end, r0 * 1.2f, 0.5f, Tongue); break;
    case QT_FAN: for (int i = -3; i <= 3; ++i) { end = a + vec3(i * 1.2f, L * 0.55f - std::abs(i) * 1.0f, -L * 0.7f); limb(m, a, end, 0.8f, 0.6f, (i & 1) ? q.furDark : (u8)ScaleGreen); } break;
    default: end = a + vec3(0, q.tail == QT_STUB ? 1.f : -L * 0.45f, -(float)L * 0.85f); limb(m, a, end, r0, 0.5f, q.fur); break;
    }
    return m;
}

// A feathered or leathery wing for a four-legged flyer: a panel in the x-z plane reaching out to +x (left) or -x.
VoxelModel quadWing(const Quad& q, bool right) {
    int span = cells(q.len * 1.15f), chord = cells(q.len * 0.6f);
    VoxelModel m(span + 2, 3, chord + 2, vec3(right ? span + 1.5f : 0.5f, 1.5f, chord * 0.7f));
    for (int i = 0; i <= span; ++i) {
        float t = (float)i / span;
        int x = right ? span - i : i;
        int front = (int)(chord * (0.7f + 0.3f * std::sin(t * 2.0f))), back = (int)(chord * (0.45f - 0.45f * std::sin(t * 2.2f + 0.5f)));
        if (i % 3 == 0) back += 1;
        back = clamp(back, 0, front);
        for (int z = back; z <= front; ++z) m.set(x, 1, z, (i % 3 == 0 || z == back) ? (q.wings == 2 ? q.furDark : (u8)LinenDark) : (q.wings == 2 ? q.fur : (u8)Feather));
        m.set(x, 2, front, q.wings == 2 ? q.furDark : (u8)Feather);
    }
    return m;
}

void buildQuad(MeshSink& r, ActorDef& d, const Quad& q) {
    float bodyY = q.tall - q.girth * 0.75f, legLen = bodyY - q.girth * 0.35f;
    d.part[0] = part(r, [&]() { return quadBody(q); }, &d.debrisMats);
    if (q.head != QH_NONE) d.part[1] = part(r, [&]() { return quadHead(q); });
    d.part[2] = part(r, [&]() { return quadLeg(q, legLen); });
    if (q.tail != QT_NONE) d.part[3] = part(r, [&]() { return quadTail(q); });
    if (q.wings) { d.part[4] = part(r, [&]() { return quadWing(q, false); }); d.part[5] = part(r, [&]() { return quadWing(q, true); }); }
    d.m[0] = bodyY; d.m[1] = q.legs == 2 ? 0.f : q.len * 0.34f; d.m[2] = std::max(q.girth * 0.55f, q.legThick * 1.3f); d.m[3] = legLen;
    d.m[4] = q.girth * (q.head == QH_FROG ? 0.1f : 0.35f); d.m[5] = q.len * (q.head == QH_FROG ? 0.3f : 0.4f); d.m[6] = -q.len * 0.45f; d.m[7] = q.girth * 0.35f;
    d.m[8] = (float)q.legs; d.m[9] = q.girth * 0.7f;
    d.radius = clamp(std::max(q.girth * 1.3f, q.len * 0.3f), 0.16f, 0.6f);
    d.height = q.tall + (q.head == QH_FROG ? 0.f : q.neck * q.neckUp * 0.7f);
    d.stride = clamp(2.6f / std::max(0.3f, q.tall), 2.5f, 9.f);
}

// ---------------------------------------------------------------------------
// winged things: a body and head carried between two jointed wings
// ---------------------------------------------------------------------------
enum WingKind { WK_BAT = 0, WK_BIRD, WK_INSECT, WK_MANTLE };
struct Winged {
    float len = 0.35f, girth = 0.1f, span = 0.5f;    // body length and half-thickness, length of one wing (meters)
    u8 fur = BatFur, furDark = BatFurDark, wing = BatWing, wingDark = BatWingDark;
    int kind = WK_BAT;
    u8 eye = EyeRed;
    bool sting = false, beak = false, stripes = false, baldHead = false;
    uint32_t seed = 1;
};
VoxelModel wingedBody(const Winged& w) {
    int gl = cells(w.len), gr = std::max(2, cells(w.girth));
    VoxelModel m(gr * 2 + 6, gr * 2 + 8, gl + 12, vec3(gr + 3.f, gr + 3.f, gl * 0.5f + 6.f));
    vec3 c(gr + 3.f, gr + 3.f, gl * 0.5f + 6.f);
    if (w.kind == WK_MANTLE) {      // a fleshy cone with a ring of tentacles
        limb(m, c + vec3(0, 0, gl * 0.4f), c + vec3(0, 0, -gl * 0.4f), gr * 0.6f, (float)gr, w.fur);
        for (int i = 0; i < 6; ++i) { float a = i * 1.047f; limb(m, c + vec3(std::cos(a) * gr * 0.7f, std::sin(a) * gr * 0.7f, -gl * 0.4f), c + vec3(std::cos(a) * gr * 0.9f, std::sin(a) * gr * 0.9f - 1, -gl * 0.5f - 4), 0.9f, 0.5f, w.furDark); }
    } else if (w.kind == WK_INSECT) {
        m.ellipsoid(c + vec3(0, 0, gl * 0.2f), vec3(gr * 0.8f, gr * 0.8f, gl * 0.22f), w.furDark);                 // thorax
        m.ellipsoid(c + vec3(0, -gr * 0.2f, -gl * 0.2f), vec3((float)gr, (float)gr, gl * 0.3f), w.fur);          // abdomen
        if (w.sting) limb(m, c + vec3(0, -gr * 0.3f, -gl * 0.45f), c + vec3(0, -gr * 0.9f, -gl * 0.5f - 4), 0.9f, 0.4f, Black);
        for (int s = -1; s <= 1; s += 2) for (int k = 0; k < 3; ++k) limb(m, c + vec3(s * gr * 0.5f, -gr * 0.5f, gl * (0.3f - 0.1f * k)), c + vec3(s * gr * 1.1f, -gr * 1.6f, gl * (0.3f - 0.12f * k)), 0.6f, 0.4f, Black);   // dangling legs
    } else {
        m.ellipsoid(c, vec3(gr * 0.95f, (float)gr, gl * 0.5f), w.fur);
        if (w.sting) limb(m, c + vec3(0, 0, -gl * 0.45f), c + vec3(0, -gr * 0.5f, -gl * 0.5f - 5), 1.0f, 0.4f, w.furDark);
        if (w.kind == WK_BIRD) { for (int i = -2; i <= 2; ++i) limb(m, c + vec3(0, 0, -gl * 0.4f), c + vec3(i * 1.3f, 0, -gl * 0.5f - 5), 0.9f, 0.6f, w.furDark); for (int s = -1; s <= 1; s += 2) { limb(m, c + vec3(s * gr * 0.4f, -gr * 0.6f, -gl * 0.1f), c + vec3(s * gr * 0.4f, -gr * 1.5f, 0), 0.7f, 0.5f, Brass); } }
    }
    m.paint([&](int x, int y, int z, u8 col) -> u8 {
        if (col != w.fur) return col;
        if (w.stripes && ((z / 2) & 1)) return Black;
        if (y > c.y + gr * 0.4f && (noise::hash3i(x, y, z, w.seed) & 1)) return w.furDark;
        return (noise::hash3i(x, y, z, w.seed + 1) % 7) == 0 ? w.furDark : col;
    });
    return m;
}
VoxelModel wingedHead(const Winged& w) {
    int R = std::max(2, (int)(cells(w.girth) * (w.kind == WK_BIRD ? 0.75f : 0.9f)));
    VoxelModel m(R * 2 + 10, R * 2 + 12, R * 2 + 14, vec3(R + 5.f, R + 2.f, R + 2.f));
    vec3 c(R + 5.f, R + 2.f, R + 4.f);
    const int ix = R + 5;
    if (w.kind == WK_MANTLE) {      // one great eye in the cone's mouth
        m.ellipsoid(c, vec3(R * 0.9f), w.furDark); m.ellipsoid(c + vec3(0, 0, R * 0.5f), vec3(R * 0.6f), WaspYellow); m.set(ix - 1, (int)c.y, (int)(c.z + R * 1.05f), Black); m.set(ix, (int)c.y, (int)(c.z + R * 1.05f), Black);
        for (int i = 0; i < 6; ++i) { float a = i * 1.047f + 0.5f; m.set((int)(c.x + std::cos(a) * R * 0.8f), (int)(c.y + std::sin(a) * R * 0.8f), (int)(c.z + R * 0.7f), White); }
        return m;
    }
    m.ellipsoid(c, vec3(R * 0.95f, R * 0.95f, (float)R), w.baldHead ? (u8)Tongue : (w.kind == WK_INSECT ? w.fur : w.fur));
    for (int s = -1; s <= 1; s += 2) {
        int ex = (int)(c.x + s * R * 0.5f + (s < 0 ? -0.5f : 0));
        if (w.kind == WK_INSECT) { m.ellipsoid(c + vec3(s * R * 0.6f, R * 0.2f, R * 0.4f), vec3(R * 0.45f), Black); limb(m, c + vec3(s * R * 0.3f, R * 0.7f, R * 0.5f), c + vec3(s * R * 0.9f, R * 1.6f, R * 1.4f), 0.5f, 0.4f, Black); limb(m, c + vec3(s * R * 0.3f, -R * 0.6f, R * 0.7f), c + vec3(s * 0.4f, -R * 1.0f, R * 1.3f), 0.7f, 0.4f, Black); }
        else {
            m.set(ex, (int)(c.y + R * 0.2f), (int)(c.z + R * 0.85f), w.eye);
            if (w.kind == WK_BAT) limb(m, c + vec3(s * R * 0.5f, R * 0.6f, 0), c + vec3(s * R * 0.9f, R * 1.9f, 0), 1.1f, 0.5f, w.furDark);
        }
    }
    if (w.beak) { limb(m, c + vec3(0, -R * 0.1f, R * 0.8f), c + vec3(0, -R * 0.5f, R * 0.8f + R * 1.6f), R * 0.4f, 0.5f, w.kind == WK_BIRD ? (u8)Brass : (u8)Bone); }
    else if (w.kind == WK_BAT) { m.box(ix - 1, (int)(c.y - R * 0.5f), (int)(c.z + R * 0.8f), ix, (int)(c.y - R * 0.2f), (int)(c.z + R), w.furDark); m.set(ix - 1, (int)(c.y - R * 0.8f), (int)(c.z + R * 0.8f), White); m.set(ix, (int)(c.y - R * 0.8f), (int)(c.z + R * 0.8f), White); }
    if (w.baldHead) limb(m, c + vec3(0, -R * 0.3f, -R * 0.5f), c + vec3(0, -R * 0.8f, -R * 1.2f), R * 0.5f, R * 0.7f, FurWhite);    // ruff
    return m;
}
// One half of a wing: a panel in the x-z plane. Its hinge is the inner edge (x = 0 for a left wing).
VoxelModel wingPanel(const Winged& w, bool outer, bool right) {
    int len = std::max(4, cells(w.span * 0.5f)), chord = std::max(4, cells(w.len * (w.kind == WK_INSECT ? 0.5f : 0.9f)));
    VoxelModel m(len + 1, 3, chord + 2, vec3(right ? len + 0.5f : 0.5f, 1.5f, chord * 0.6f));
    for (int i = 0; i < len; ++i) {
        float t = (i + (outer ? len : 0)) / (2.f * len);
        int x = right ? len - 1 - i : i;
        int front = (int)(chord * (0.75f + 0.25f * std::sin(t * 2.4f))) - (outer ? (int)(t * t * chord * 0.3f) : 0);
        int back;
        if (w.kind == WK_BAT || w.kind == WK_MANTLE) back = (int)(chord * (0.25f + 0.18f * std::fabs(std::sin(t * 10.f))) + (outer ? (t - 0.5f) * chord * 0.6f : 0));
        else if (w.kind == WK_BIRD) back = (int)(chord * (0.1f + 0.35f * t * t)) + ((i % 3) == 0 ? 1 : 0);
        else back = (int)(chord * (0.35f - 0.3f * std::sin(t * 3.14f)));
        back = clamp(back, 0, front);
        for (int z = back; z <= front; ++z) {
            u8 mat = w.kind == WK_INSECT ? ((i + z) % 4 == 0 ? (u8)LinenDark : (u8)Linen) : ((z == front || (i % (len / 2 + 1)) == 0 || (w.kind == WK_BIRD && i % 3 == 0)) ? w.wingDark : w.wing);
            m.set(x, 1, z, mat);
        }
        if (w.kind != WK_INSECT) m.set(x, 2, front, w.wingDark);
    }
    return m;
}
void buildWinged(MeshSink& r, ActorDef& d, const Winged& w) {
    d.torso = part(r, [&]() { return wingedBody(w); }, &d.debrisMats);
    d.head = part(r, [&]() { return wingedHead(w); });
    d.wing[0] = part(r, [&]() { return wingPanel(w, false, false); }); d.wing[1] = part(r, [&]() { return wingPanel(w, true, false); });
    d.wing[2] = part(r, [&]() { return wingPanel(w, false, true); }); d.wing[3] = part(r, [&]() { return wingPanel(w, true, true); });
    d.m[0] = w.girth * 0.7f; d.m[1] = w.girth * (w.kind == WK_INSECT ? 0.7f : 0.3f); d.m[2] = std::max(4, cells(w.span * 0.5f)) * V;
    d.m[3] = w.kind == WK_MANTLE ? 0.f : w.girth * 0.3f; d.m[4] = w.len * (w.kind == WK_MANTLE ? 0.35f : 0.5f); d.m[5] = w.kind == WK_INSECT ? 60.f : (w.kind == WK_BIRD ? 9.f : 19.f);
    d.radius = clamp(w.girth + 0.1f, 0.16f, 0.35f); d.height = w.girth * 2.f + 0.1f;
}

// ---------------------------------------------------------------------------
// crawlers: spiders, beetles, scorpions and the burrowing ankheg
// ---------------------------------------------------------------------------
enum CrawlerKind { CK_SPIDER = 0, CK_BEETLE, CK_SCORPION, CK_ANKHEG };
struct Crawler {
    float len = 0.8f, width = 0.3f, high = 0.35f;     // body length, half-width, height of the belly above the ground
    int kind = CK_SPIDER, pairs = 4;
    float reach = 0.5f;                              // how far the feet stand out from the body
    u8 shell = Chitin, shellDark = ChitinDark, mark = EyeRed;
    uint32_t seed = 1;
};
VoxelModel crawlerBody(const Crawler& c) {
    int gl = cells(c.len), gw = cells(c.width);
    VoxelModel m(gw * 2 + 8, gw * 2 + 10, gl + 10, vec3(gw + 4.f, gw * 0.6f + 2.f, gl * 0.5f + 5.f));
    vec3 o(gw + 4.f, gw * 0.6f + 2.f, gl * 0.5f + 5.f);
    if (c.kind == CK_SPIDER) {
        m.ellipsoid(o + vec3(0, gw * 0.35f, -gl * 0.22f), vec3(gw * 1.0f, gw * 0.95f, gl * 0.36f), c.shell);      // abdomen
        m.ellipsoid(o + vec3(0, 0, gl * 0.25f), vec3(gw * 0.7f, gw * 0.55f, gl * 0.25f), c.shellDark);           // head and chest
        for (int k = 0; k < 4; ++k) { int z = (int)(o.z - gl * 0.22f) - 3 + k * 2; int y = (int)(o.y + gw * 1.3f); for (int x = (int)o.x - 1 - (k == 1 || k == 2); x <= (int)o.x + (k == 1 || k == 2); ++x) for (int yy = y; yy > y - 4; --yy) if (m.get(x, yy, z)) { m.set(x, yy, z, c.mark); break; } }
        speckle(m, c.shell, c.shellDark, 4, 1, c.seed);         // bristles
    } else if (c.kind == CK_BEETLE) {
        m.ellipsoid(o + vec3(0, gw * 0.3f, -gl * 0.08f), vec3((float)gw, gw * 0.9f, gl * 0.42f), c.shell);
        m.ellipsoid(o + vec3(0, 0, gl * 0.3f), vec3(gw * 0.8f, gw * 0.6f, gl * 0.2f), c.shellDark);
        m.paint([&](int x, int y, int z, u8 col) -> u8 { if (col != c.shell) return col; if (x == (int)o.x || x == (int)o.x - 1) return c.shellDark; return ((z / 2) % 4 == 0) ? c.shellDark : (y > o.y + gw * 0.7f && (noise::hash3i(x, y, z, c.seed) % 5) == 0 ? c.mark : col); });   // wing-case seam and ridges
    } else {
        int segs = c.kind == CK_SCORPION ? 5 : 7;
        for (int i = 0; i < segs; ++i) { float t = (float)i / (segs - 1), z = mix(gl * 0.42f, -gl * 0.42f, t), w = gw * (c.kind == CK_ANKHEG ? 0.9f - 0.3f * t : 0.75f + 0.25f * std::sin(t * 3.14f)); m.ellipsoid(o + vec3(0, 0, z), vec3(w, w * 0.6f, gl * 0.5f / segs + 1.2f), (i & 1) ? c.shellDark : c.shell); }
        m.paint([&](int x, int y, int z, u8 col) -> u8 { return (col == c.shell || col == c.shellDark) && y < o.y - gw * 0.15f ? c.mark : col; });       // pale belly
    }
    return m;
}
VoxelModel crawlerHead(const Crawler& c) {
    int gw = cells(c.width), R = std::max(2, (int)(gw * (c.kind == CK_ANKHEG ? 0.8f : 0.55f)));
    int claw = c.kind == CK_SCORPION ? cells(c.len * 0.55f) : (c.kind == CK_ANKHEG ? cells(c.len * 0.3f) : R * 2);
    VoxelModel m(R * 2 + claw + 12 + gw * 2, R * 2 + 12, R * 2 + claw + 10, vec3(R + claw * 0.5f + 6.f + gw, R + 3.f, R + 2.f));
    vec3 o(R + claw * 0.5f + 6.f + gw, R + 3.f, R + 3.f);
    m.ellipsoid(o, vec3((float)R, R * 0.8f, (float)R), c.kind == CK_SPIDER ? c.shellDark : c.shell);
    for (int s = -1; s <= 1; s += 2) {
        if (c.kind == CK_SPIDER) {
            limb(m, o + vec3(s * R * 0.4f, -R * 0.2f, R * 0.7f), o + vec3(s * R * 0.25f, -R * 1.2f, R * 1.3f), 1.2f, 0.5f, c.shell); m.set((int)(o.x + s * R * 0.25f), (int)(o.y - R * 1.3f), (int)(o.z + R * 1.3f), White);   // fangs
            limb(m, o + vec3(s * R * 0.8f, 0, R * 0.5f), o + vec3(s * R * 1.3f, -R * 0.6f, R * 1.9f), 0.9f, 0.6f, c.shell);                // feelers
            for (int k = 0; k < 4; ++k) m.set((int)(o.x + s * (0.6f + k * 0.9f) + (s < 0 ? -0.5f : 0)), (int)(o.y + R * 0.35f + (k & 1)), (int)(o.z + R * 0.8f - k * 0.4f), k < 2 ? c.mark : (u8)Black);
        } else if (c.kind == CK_BEETLE) {
            m.set((int)(o.x + s * R * 0.6f + (s < 0 ? -0.5f : 0)), (int)(o.y + R * 0.3f), (int)(o.z + R * 0.8f), Black);
            limb(m, o + vec3(s * R * 0.5f, R * 0.5f, R * 0.5f), o + vec3(s * R * 1.5f, R * 1.0f, R * 1.3f), 0.5f, 0.4f, c.shellDark);       // antennae
        } else if (c.kind == CK_SCORPION) {
            vec3 e = o + vec3(s * gw * 1.6f, 0, R * 0.5f), h = e + vec3(-s * gw * 0.5f, 0, claw * 0.75f);
            limb(m, o + vec3(s * R * 0.6f, 0, R * 0.3f), e, 1.3f, 1.2f, c.shell); limb(m, e, h, 1.2f, 1.6f, c.shell);
            m.ellipsoid(h, vec3(gw * 0.42f, gw * 0.3f, gw * 0.55f), c.shellDark);
            limb(m, h + vec3(-s * 1.2f, 0, gw * 0.4f), h + vec3(-s * 0.5f, 0, gw * 0.4f + claw * 0.35f), 1.0f, 0.5f, c.shell); limb(m, h + vec3(s * 1.4f, 0, gw * 0.4f), h + vec3(s * 0.7f, 0, gw * 0.4f + claw * 0.35f), 0.9f, 0.5f, c.shell);
            m.set((int)(o.x + s * 1.0f), (int)(o.y + R * 0.7f), (int)(o.z + R * 0.5f), Black);
        } else {
            limb(m, o + vec3(s * R * 0.5f, -R * 0.2f, R * 0.7f), o + vec3(s * R * 1.1f, -R * 0.3f, R * 0.7f + claw * 0.6f), 1.5f, 1.0f, c.shellDark);    // mandibles
            limb(m, o + vec3(s * R * 1.1f, -R * 0.3f, R * 0.7f + claw * 0.6f), o + vec3(s * R * 0.2f, -R * 0.3f, R * 0.7f + (float)claw), 1.0f, 0.5f, Black);
            m.ellipsoid(o + vec3(s * R * 0.75f, R * 0.35f, R * 0.4f), vec3(R * 0.3f), Black);
            limb(m, o + vec3(s * R * 0.4f, R * 0.6f, R * 0.5f), o + vec3(s * R * 1.6f, R * 1.6f, R * 1.8f), 0.6f, 0.4f, c.shellDark);
        }
    }
    if (c.kind == CK_BEETLE) { limb(m, o + vec3(0, R * 0.2f, R * 0.8f), o + vec3(0, R * 1.3f, R * 2.2f), 1.3f, 0.9f, c.shellDark); m.box((int)o.x - 3, (int)(o.y + R * 1.3f), (int)(o.z + R * 2.2f), (int)o.x + 2, (int)(o.y + R * 1.3f) + 1, (int)(o.z + R * 2.2f) + 1, c.shellDark); }   // the T-shaped horn
    return m;
}
// A jointed leg that rises from the body (at the pivot) to a knee and comes down to the ground, reaching out to +x.
VoxelModel crawlerLeg(const Crawler& c) {
    int reach = cells(c.reach), drop = cells(c.high), up = std::max(2, (int)(drop * 0.6f));
    float t = c.kind == CK_SPIDER ? 0.9f : 1.3f;
    VoxelModel m(reach + 5, drop + up + 5, 5, vec3(1.5f, drop + 2.f, 2.5f));
    vec3 a(1.5f, drop + 2.f, 2.5f), knee(reach * 0.5f + 1.5f, drop + up + 2.f, 2.5f), foot(reach + 1.5f, 1.f, 2.5f);
    limb(m, a, knee, t, t * 0.8f, c.shellDark); limb(m, knee, foot, t * 0.8f, 0.5f, c.shell);
    m.set((int)knee.x, (int)knee.y + 1, 2, c.kind == CK_SPIDER ? c.shell : c.mark);
    return m;
}
VoxelModel crawlerTail(const Crawler& c) {
    int gw = cells(c.width), L = cells(c.len * 0.9f);
    VoxelModel m(gw + 8, L + 8, L + 8, vec3(gw * 0.5f + 4.f, 3.f, L * 0.6f + 4.f));
    vec3 p(gw * 0.5f + 4.f, 3.f, L * 0.6f + 4.f);
    float rr = gw * 0.42f;
    for (int i = 0; i < 6; ++i) {       // segments arching up and forward over the back
        float a0 = i * 0.5f, a1 = (i + 1) * 0.5f;
        vec3 q0 = p + vec3(0, L * 0.5f * (1 - std::cos(a0)), -L * 0.5f * std::sin(a0)), q1 = p + vec3(0, L * 0.5f * (1 - std::cos(a1)), -L * 0.5f * std::sin(a1));
        limb(m, q0, q1, rr * (1.f - i * 0.08f), rr * (1.f - i * 0.1f), (i & 1) ? c.shellDark : c.shell);
        if (i == 5) { m.ellipsoid(q1, vec3(rr * 1.1f), c.shellDark); limb(m, q1, q1 + vec3(0, -rr * 1.5f, rr * 2.4f), 0.9f, 0.4f, Black); }
    }
    return m;
}
void buildCrawler(MeshSink& r, ActorDef& d, const Crawler& c) {
    d.part[0] = part(r, [&]() { return crawlerBody(c); }, &d.debrisMats);
    d.part[1] = part(r, [&]() { return crawlerHead(c); });
    d.part[2] = part(r, [&]() { return crawlerLeg(c); });
    if (c.kind == CK_SCORPION) d.part[3] = part(r, [&]() { return crawlerTail(c); });
    d.m[0] = c.high + c.width * 0.3f; d.m[1] = (float)c.pairs;
    float span = c.len * (c.kind == CK_SPIDER ? 0.32f : 0.62f);
    d.m[2] = c.pairs > 1 ? span / (c.pairs - 1) : 0; d.m[3] = c.kind == CK_SPIDER ? c.len * 0.32f : span * 0.5f; d.m[4] = c.width * 0.55f;
    d.m[5] = c.len * (c.kind == CK_SPIDER ? 0.42f : 0.5f); d.m[6] = -c.len * 0.45f; d.m[7] = c.kind == CK_SPIDER ? 1.f : 0.f;
    d.radius = clamp(std::max(c.width, c.len * 0.38f), 0.2f, 0.7f); d.height = c.high + c.width * 1.6f;
    d.stride = 7.f;
}

// ---------------------------------------------------------------------------
// serpents, oozes, plants, swarms, fish and lights
// ---------------------------------------------------------------------------
struct Serpent { float radius = 0.05f, spacing = 0.09f; int count = 12; u8 skin = ScaleGreen, skinDark = ScaleGreenDark, belly = FurTan; int kind = 0 /* 0 cobra, 1 centipede, 2 leech */; float raise = 0; uint32_t seed = 1; };
void buildSerpent(MeshSink& r, ActorDef& d, const Serpent& s) {
    int R = std::max(1, cells(s.radius)), L = cells(s.spacing);
    d.part[0] = part(r, [&]() {
        VoxelModel m(R * 2 + 8, R * 2 + 4, L + 6, vec3(R + 4.f, 1.f, L * 0.5f + 3.f));
        vec3 c(R + 4.f, R + 1.f, L * 0.5f + 3.f);
        m.ellipsoid(c, vec3((float)R, s.kind == 1 ? R * 0.7f : (float)R, L * 0.5f + 1.5f), s.skin);
        m.paint([&](int x, int y, int z, u8 col) -> u8 { if (y < c.y - R * 0.4f) return s.belly; if (s.kind == 0 && z == (int)c.z) return s.skinDark; if (s.kind == 1 && (z == (int)c.z - L / 2 || z == (int)c.z + L / 2)) return s.skinDark; return (noise::hash3i(x, y, z, s.seed) % 5) == 0 ? s.skinDark : col; });
        if (s.kind == 1) for (int sd = -1; sd <= 1; sd += 2) limb(m, c + vec3(sd * R * 0.8f, -R * 0.2f, 0), c + vec3(sd * (R + 2.5f), -R - 0.f, 0), 0.6f, 0.4f, s.belly);     // a pair of legs per segment
        return m; }, &d.debrisMats);
    d.part[1] = part(r, [&]() {
        int H = s.kind == 0 ? R * 2 + 4 : R;
        VoxelModel m(R * 2 + 14, R * 2 + 6, R * 4 + 12, vec3(R + 7.f, 1.f, R + 3.f));
        vec3 c(R + 7.f, R + 1.f, R + 4.f);
        m.ellipsoid(c + vec3(0, 0, R * 0.8f), vec3(R * 1.1f, R * 0.85f, R * 1.7f), s.skin);
        if (s.kind == 0) { for (int z = 2; z < (int)c.z + 1; ++z) { float w = (R + 3.f) * std::sin((z - 2) / (c.z - 1) * 2.4f + 0.4f); for (int x = (int)(c.x - w); x <= (int)(c.x + w - 1); ++x) m.set(x, (int)c.y, z, (std::abs(x - (int)c.x) % 3 == 1) ? s.skinDark : s.skin); } }   // hood
        for (int sd = -1; sd <= 1; sd += 2) {
            int ex = (int)(c.x + sd * R * 0.7f + (sd < 0 ? -0.5f : 0));
            m.set(ex, (int)(c.y + R * 0.4f), (int)(c.z + R * 1.6f), s.kind == 2 ? s.skinDark : (u8)WaspYellow);
            if (s.kind == 0) m.set((int)(c.x + sd * 0.8f + (sd < 0 ? -0.5f : 0)), (int)(c.y - R * 0.6f), (int)(c.z + R * 2.3f), White);
            if (s.kind == 1) { limb(m, c + vec3(sd * R * 0.5f, 0, R * 2.2f), c + vec3(sd * (R + 3.f), R * 0.5f, R * 3.3f), 0.5f, 0.4f, s.skinDark); limb(m, c + vec3(sd * R * 0.6f, -R * 0.3f, R * 2.0f), c + vec3(sd * 0.5f, -R * 0.5f, R * 3.0f), 0.8f, 0.4f, Black); }
        }
        if (s.kind == 0) { m.set((int)c.x, (int)(c.y - R * 0.3f), (int)(c.z + R * 2.6f), Tongue); m.set((int)c.x, (int)(c.y - R * 0.3f), (int)(c.z + R * 2.6f) + 1, Tongue); }
        if (s.kind == 2) { for (int i = 0; i < 8; ++i) { float a = i * 0.785f; m.set((int)(c.x + std::cos(a) * R * 0.6f), (int)(c.y + std::sin(a) * R * 0.5f), (int)(c.z + R * 2.4f), i & 1 ? White : Blood); } }    // ring of teeth
        (void)H;
        return m; });
    d.m[0] = s.spacing; d.m[1] = (float)s.count; d.m[2] = s.kind == 2 ? 0.02f : 0.06f; d.m[3] = s.raise; d.m[4] = s.radius;
    d.radius = clamp(s.radius * 2.5f, 0.16f, 0.3f); d.height = std::max(0.25f, s.radius * 2 + s.raise * s.spacing * 1.2f);
    d.stride = 9.f;
}

void buildBlob(MeshSink& r, ActorDef& d, float radius, u8 a, u8 b) {
    int R = cells(radius);
    d.part[0] = part(r, [&]() {
        VoxelModel m(R * 2 + 10, R + 6, R * 2 + 10, vec3(R + 5.f, 0, R + 5.f));
        m.ellipsoid(vec3(R + 5.f, 0, R + 5.f), vec3((float)R, R * 0.6f, (float)R), a);
        m.ellipsoid(vec3(R + 5.f + R * 0.4f, 0, R + 5.f - R * 0.5f), vec3(R * 0.7f, R * 0.45f, R * 0.7f), a);
        m.ellipsoid(vec3(R + 5.f - R * 0.55f, 0, R + 5.f + R * 0.5f), vec3(R * 0.6f, R * 0.5f, R * 0.6f), a);
        m.paint([&](int x, int y, int z, u8 c) -> u8 { return (noise::hash3i(x / 3, y / 2, z / 3, 77) % 3) == 0 ? b : ((noise::hash3i(x, y, z, 78) % 37) == 0 ? (u8)Bone : c); });
        return m; }, &d.debrisMats);
    d.part[1] = part(r, [&]() {     // a reaching pseudopod
        VoxelModel m(7, R + 8, 7, vec3(3.5f, 0, 3.5f));
        limb(m, vec3(3.5f, 0, 3.5f), vec3(3.5f, R + 5.f, 3.5f), 2.4f, 1.0f, a);
        speckle(m, a, b, 3, 2, 79);
        return m; });
    d.radius = clamp(radius * 0.9f, 0.2f, 0.6f); d.height = radius * 0.7f; d.m[0] = radius;
}

void buildPlant(MeshSink& r, ActorDef& d, bool fungus) {
    if (!fungus) {      // rot flower: a stalk from a rosette of leaves, with a fanged bloom as large as a person
        d.part[0] = part(r, [&]() {
            VoxelModel m(41, 46, 41, vec3(20.5f, 0, 20.5f));
            for (int i = 0; i < 7; ++i) { float a = i * 0.9f; limb(m, vec3(20.5f, 1, 20.5f), vec3(20.5f + std::cos(a) * 16, 4 + (i & 1) * 3, 20.5f + std::sin(a) * 16), 2.6f, 1.0f, (i & 1) ? Leaf1 : Leaf0); }
            for (int y = 0; y < 44; ++y) { float sx = 20.5f + 1.5f * std::sin(y * 0.15f), sz = 20.5f + 1.2f * std::cos(y * 0.11f); m.ellipsoid(vec3(sx, (float)y, sz), vec3(2.6f - y * 0.02f), (y % 7) == 0 ? Leaf0 : Fern); }
            for (int i = 0; i < 4; ++i) { int y = 10 + i * 8; m.set(18 + (i & 1) * 5, y, 20, White); m.set(17 + (i & 1) * 7, y, 20, Bone); }     // thorns
            return m; }, &d.debrisMats);
        d.part[1] = part(r, [&]() {
            VoxelModel m(41, 30, 34, vec3(20.5f, 8, 8));
            vec3 c(20.5f, 12, 12);
            for (int i = 0; i < 8; ++i) { float a = i * 0.785f; vec3 tip = c + vec3(std::cos(a) * 15, std::sin(a) * 13, 9); limb(m, c, tip, 4.2f, 1.6f, (i & 1) ? FlowerRed : ClothRedDark); }      // petals
            m.ellipsoid(c + vec3(0, 0, 2), vec3(7, 7, 5), Blood);
            m.ellipsoid(c + vec3(0, 0, 5), vec3(4.5f, 4.5f, 3), Black);
            for (int i = 0; i < 10; ++i) { float a = i * 0.628f; limb(m, c + vec3(std::cos(a) * 5.5f, std::sin(a) * 5.5f, 5), c + vec3(std::cos(a) * 3.5f, std::sin(a) * 3.5f, 9), 0.9f, 0.4f, White); }    // teeth
            m.paint([](int x, int y, int z, u8 col) -> u8 { return col == FlowerRed && (noise::hash3i(x / 2, y / 2, z / 2, 91) % 5) == 0 ? (u8)MushSpot : col; });
            return m; });
        d.m[0] = 1.08f; d.radius = 0.35f; d.height = 1.6f;
    } else {            // violet fungus: a squat purple cap on a thick stem, with whipping roots
        d.part[0] = part(r, [&]() {
            VoxelModel m(36, 40, 36, vec3(18, 0, 18));
            limb(m, vec3(18, 0, 18), vec3(18, 24, 18), 7.5f, 5.f, MushStem);
            m.ellipsoid(vec3(18, 27, 18), vec3(16.5f, 10, 16.5f), SkinViolet);
            m.paint([](int x, int y, int z, u8 col) -> u8 {
                if (col == SkinViolet) { if (y < 25) return SkinVioletDark; return (noise::hash3i(x / 2, y / 2, z / 2, 93) % 6) == 0 ? (u8)CrystalPurple : col; }
                return (noise::hash3i(x, y / 3, z, 94) % 5) == 0 ? (u8)SkinVioletDark : col; });
            for (int x = 13; x <= 22; x += 4) { m.set(x, 14, 25, Black); m.set(x + 1, 14, 25, Black); }     // dark pits like eyes
            return m; }, &d.debrisMats);
        d.part[1] = part(r, [&]() {     // one tendril, lying along +z from its root
            VoxelModel m(7, 9, 52, vec3(3.5f, 2, 1));
            for (int z = 1; z < 50; ++z) m.ellipsoid(vec3(3.5f + 1.2f * std::sin(z * 0.3f), 2.5f + 1.5f * std::sin(z * 0.12f), (float)z), vec3(2.0f - z * 0.03f), (z % 6) < 2 ? SkinViolet : SkinVioletDark);
            return m; });
        d.m[0] = 0.25f; d.radius = 0.3f; d.height = 0.95f;
    }
}

// One member of a swarm. kind 0 spider, 1 fish, 2 scarab, 3 skull.
// A bare skull looking along +z, about 22 cm across at size 1 (the flying skull, and each one of a skull cloud).
VoxelModel skullVox(float size) {
    const float k = size;
    VoxelModel m((int)(19 * k) + 2, (int)(19 * k) + 2, (int)(21 * k) + 2, vec3(9.5f * k + 1, 9.f * k + 1, 10.f * k + 1));
    const vec3 c(9.5f * k + 1, 11.f * k + 1, 9.f * k + 1);
    m.ellipsoid(c, vec3(8.f * k, 7.5f * k, 9.f * k), Bone);                                     // the dome
    m.ellipsoid(c + vec3(0, -6.f * k, 4.f * k), vec3(5.f * k, 4.5f * k, 4.5f * k), BoneDark);    // jaw
    for (int sx = -1; sx <= 1; sx += 2) m.ellipsoid(c + vec3(sx * 3.4f * k, -1.f * k, 7.8f * k), vec3(2.2f * k, 2.2f * k, 2.f * k), ArcaneGlow);   // sockets
    m.ellipsoid(c + vec3(0, -4.f * k, 8.6f * k), vec3(1.f * k, 1.4f * k, 1.f * k), Black);       // nose
    return m;
}

void buildSkull(MeshSink& r, ActorDef& d) {
    d.torso = part(r, [&]() { return skullVox(1.3f); }, &d.debrisMats);
    d.m[5] = 19.f; d.radius = 0.2f; d.height = 0.3f;
}

void buildSwarm(MeshSink& r, ActorDef& d, int kind) {
    d.part[0] = part(r, [&]() {
        if (kind == 1) {
            VoxelModel m(5, 9, 16, vec3(2.5f, 4.5f, 8));
            m.ellipsoid(vec3(2.5f, 4.5f, 9), vec3(1.6f, 3.6f, 5.5f), Steel);
            m.paint([](int x, int y, int z, u8 c) -> u8 { return y < 4 ? (u8)ClothRed : (y > 6 ? (u8)SteelDark : ((z & 1) ? (u8)SteelLight : c)); });
            for (int y = 2; y <= 7; ++y) m.box(2, y, 0, 2, y, 3 - std::abs(y - 4) / 2, SteelDark);      // tail fin
            m.set(1, 5, 13, Black); m.set(3, 5, 13, Black); m.set(2, 3, 14, White); m.set(2, 4, 15, White); m.box(2, 8, 7, 2, 8, 10, SteelDark);
            return m;
        }
        if (kind == 3) return skullVox(1.f);
        VoxelModel m(13, 7, 13, vec3(6.5f, 0, 6.5f));
        if (kind == 0) {
            m.ellipsoid(vec3(6.5f, 3.2f, 4.5f), vec3(2.8f, 2.6f, 3.2f), Chitin); m.ellipsoid(vec3(6.5f, 2.6f, 8.5f), vec3(1.8f, 1.6f, 1.8f), ChitinDark);
            for (int k = 0; k < 4; ++k) for (int s = -1; s <= 1; s += 2) { limb(m, vec3(6.5f + s * 1.5f, 2.5f, 6 + k * 0.9f), vec3(6.5f + s * 4.f, 4.5f, 5 + k * 1.6f), 0.5f, 0.4f, ChitinDark); limb(m, vec3(6.5f + s * 4.f, 4.5f, 5 + k * 1.6f), vec3(6.5f + s * 5.8f, 0.5f, 4.5f + k * 2.0f), 0.4f, 0.4f, Chitin); }
            m.set(6, 3, 10, EyeRed); m.set(7, 3, 10, EyeRed); m.set(6, 5, 4, EyeRed);
        } else {
            m.ellipsoid(vec3(6.5f, 2.6f, 6), vec3(3.0f, 2.4f, 4.2f), ScaleSeaDark); m.ellipsoid(vec3(6.5f, 2.2f, 10.5f), vec3(2.f, 1.6f, 1.6f), Chitin);
            m.paint([](int x, int y, int z, u8 c) -> u8 { return c == ScaleSeaDark && (x == 6 || y > 4) ? (u8)Gold : c; });
            for (int s = -1; s <= 1; s += 2) { for (int z = 3; z <= 9; ++z) m.set(6 + s * 5 + (s < 0 ? 1 : 0), 4, z, Linen); m.set(6 + s * 2, 2, 12, Black); }
        }
        return m; }, &d.debrisMats);
    d.m[0] = kind == 0 ? 14.f : (kind == 1 ? 12.f : (kind == 3 ? 9.f : 16.f)); d.m[1] = kind == 0 ? 0.55f : 0.7f; d.m[2] = kind == 0 ? 0.f : (kind == 3 ? 0.9f : 0.5f); d.m[3] = (float)kind;
    d.radius = 0.5f; d.height = kind == 0 ? 0.35f : 1.0f;
}

struct Fish { float len = 2.2f, girth = 0.3f; u8 skin = FurGrey, belly = FurWhite; bool mer = false; };
void buildFish(MeshSink& r, ActorDef& d, const Fish& f) {
    int gl = cells(f.len * 0.62f), gr = cells(f.girth), tl = cells(f.len * 0.38f);
    d.part[0] = part(r, [&]() {
        VoxelModel m(gr * 2 + 16, gr * 2 + 14, gl + 8, vec3(gr + 8.f, gr + 4.f, 3.f));
        vec3 c(gr + 8.f, gr + 4.f, gl * 0.5f + 3.f);
        if (f.mer) { limb(m, vec3(c.x, c.y, 3.f), vec3(c.x, c.y, gl + 1.f), gr * 0.6f, (float)gr, f.skin); }
        else {
            m.ellipsoid(c, vec3((float)gr, gr * 1.05f, gl * 0.5f), f.skin);
            limb(m, c + vec3(0, 0, gl * 0.3f), c + vec3(0, -gr * 0.2f, gl * 0.5f + 2), gr * 0.7f, 1.5f, f.skin);                       // snout
            for (int z = (int)(c.z - gl * 0.1f); z < (int)(c.z + gl * 0.15f); ++z) { int top = (int)(c.y + gr) + (int)((z - (c.z - gl * 0.1f)) * 0.9f); for (int y = (int)(c.y + gr * 0.6f); y <= std::min(top, (int)(c.y + gr) + 8); ++y) m.set((int)c.x, y, (int)(2 * (c.z + gl * 0.02f) - z), f.skin); }   // dorsal fin
            for (int s = -1; s <= 1; s += 2) { limb(m, c + vec3(s * gr * 0.7f, -gr * 0.5f, gl * 0.12f), c + vec3(s * (gr + 6.f), -gr * 1.0f, gl * 0.0f), 2.0f, 0.6f, f.skin); m.set((int)(c.x + s * gr * 0.75f + (s < 0 ? -0.5f : 0)), (int)(c.y + gr * 0.2f), (int)(c.z + gl * 0.36f), Black); for (int k = 0; k < 3; ++k) m.set((int)(c.x + s * gr * 0.85f + (s < 0 ? -0.5f : 0)), (int)(c.y - 1 + k), (int)(c.z + gl * 0.22f) - k, FurGreyDark); }
            for (int x = (int)c.x - gr + 2; x < (int)c.x + gr - 2; ++x) { m.set(x, (int)(c.y - gr * 0.55f), (int)(c.z + gl * 0.42f), Black); if (x & 1) m.set(x, (int)(c.y - gr * 0.55f) - 1, (int)(c.z + gl * 0.42f), White); }
        }
        m.paint([&](int x, int y, int z, u8 col) -> u8 { if (col != f.skin) return col; if (!f.mer && y < c.y - gr * 0.25f) return f.belly; return (noise::hash3i(x, y, z, 55) % (f.mer ? 3 : 9)) == 0 ? (f.mer ? (u8)ScaleSeaDark : (u8)FurGreyDark) : col; });
        return m; }, &d.debrisMats);
    d.part[1] = part(r, [&]() {
        VoxelModel m(gr * 2 + 6, gr * 2 + 20, tl + 6, vec3(gr + 3.f, gr + 10.f, tl + 3.f));
        vec3 a(gr + 3.f, gr + 10.f, tl + 2.f), e(gr + 3.f, gr + 10.f, 5.f);
        limb(m, a, e, gr * (f.mer ? 0.6f : 0.75f), 1.2f, f.skin);
        if (f.mer) { for (int s = -1; s <= 1; s += 2) limb(m, e, e + vec3(s * (gr + 2.f), 0, -4.f), 1.2f, 0.6f, ScaleSeaDark); }
        else { limb(m, e, e + vec3(0, gr + 8.f, -4.f), 1.4f, 0.6f, f.skin); limb(m, e, e + vec3(0, -(gr + 5.f), -3.f), 1.3f, 0.6f, f.skin); }
        speckle(m, f.skin, f.mer ? (u8)ScaleSeaDark : (u8)FurGreyDark, f.mer ? 3 : 9, 1, 56);
        return m; });
    d.m[0] = 0.f; d.m[1] = gl * V; d.m[2] = f.mer ? 1.f : 0.f;
    d.radius = clamp(f.girth * 1.4f, 0.25f, 0.6f); d.height = f.girth * 2.f;
}

void buildOrb(MeshSink& r, ActorDef& d) {
    d.part[0] = part(r, [&]() {
        VoxelModel m(11, 11, 11, vec3(5.5f));
        m.ellipsoid(vec3(5.5f), vec3(4.6f), ArcaneGlow);
        m.paint([](int x, int y, int z, u8 c) { return (noise::hash3i(x, y, z, 97) & 3) == 0 ? (u8)0 : c; });
        m.ellipsoid(vec3(5.5f), vec3(2.8f), WispGlow);
        return m; });
    d.radius = 0.2f; d.height = 0.3f;
}

// ---------------------------------------------------------------------------
// the creatures themselves
// ---------------------------------------------------------------------------
Biped man(u8 cloth, u8 clothDark, u8 legCloth, u8 hair, int weapon) {
    Biped b; b.cloth = cloth; b.clothDark = clothDark; b.legCloth = legCloth; b.hair = hair; b.weapon = weapon; return b;
}

void buildByName(MeshSink& r, ActorDef& d, const char* n, uint32_t seed) {
    auto is = [&](const char* s) { return std::strcmp(n, s) == 0; };
    Biped b; b.seed = seed;
    Quad q; q.seed = seed;
    Winged w; w.seed = seed;
    Crawler c; c.seed = seed;
    Serpent s; s.seed = seed;
    // ---- folk ----
    if (is("ACOLYTE")) { b = man(Linen, LinenDark, Linen, Hair, W_MACE); b.robe = true; b.extra = X_SASH; b.h = 1.7f; }
    else if (is("APPRENTICE")) { b = man(ClothBlue, ClothBlueDark, ClothBlueDark, HairRed, W_STAFF); b.robe = true; b.head = HS_HOOD; b.h = 1.65f; b.build = 0.9f; b.eye = ArcaneGlow; }
    else if (is("BANDIT")) { b = man(ClothGreenDark, LeatherDark, Leather, Hair, W_CLUB); b.armor = 1; b.head = HS_HOOD; b.cloth = ClothGreenDark; b.clothDark = ClothGreen; b.shield = true; b.bow = true; b.extra = X_RAGS; }
    else if (is("BEASTMAN")) { b.skin = FurBrown; b.skinDark = FurBrownDark; b.head = HS_BEAST; b.hair = FurBrownDark; b.weapon = W_SPEAR; b.boots = false; b.claws = true; b.build = 1.15f; b.arms = 1.1f; b.extra = X_HUNCH | X_SKULLBELT; b.h = 1.8f; }
    else if (is("FAIRY")) { b = man(ClothGreen, Leaf2, 0, FlowerYellow, W_DAGGER); b.h = 0.45f; b.wings = 3; b.head = HS_ELF; b.boots = false; b.extra = X_FEMALE; b.headScale = 1.15f; }
    else if (is("GUARD")) { b = man(ClothBlue, ClothBlueDark, LeatherDark, Hair, W_SPEAR); b.armor = 2; b.head = HS_CAP; b.shield = true; }
    else if (is("ORC")) { b.skin = SkinGrey; b.skinDark = SkinGreyDark; b.head = HS_ORC; b.hair = Black; b.armor = 2; b.shield = true; b.weapon = W_AXE; b.build = 1.2f; b.h = 1.9f; b.legCloth = LeatherDark; b.extra = X_SKULLBELT; }
    else if (is("PEASANT")) { b = man(Linen, LinenDark, FurBrown, Hay, W_CLUB); b.extra = X_RAGS; b.h = 1.7f; }
    else if (is("PIRATE")) { b = man(ClothRed, ClothRedDark, ClothBlueDark, Black, W_SCIMITAR); b.armor = 1; b.extra = X_SASH | X_BEARD; b.head = HS_HUMAN; }
    else if (is("THUG")) { b = man(FurBrown, FurBrownDark, LeatherDark, Black, W_SWORD); b.armor = 1; b.shield = true; b.build = 1.15f; b.extra = X_BEARD; }
    else if (is("ANIMATED ARMOR")) { b.armor = 3; b.head = HS_HELM; b.weapon = W_SWORD; b.skin = SteelDark; b.skinDark = Black; b.eye = ArcaneGlow; b.hair = ClothBlueDark; b.build = 1.1f; b.h = 1.9f; }
    else if (is("APE")) { b.skin = FurBlack; b.skinDark = FurGreyDark; b.head = HS_APE; b.boots = false; b.build = 1.35f; b.arms = 1.3f; b.legs = 0.36f; b.h = 1.5f; b.extra = X_HUNCH; }
    else if (is("BERSERKER")) { b = man(0, 0, FurBrown, HairRed, W_GREATAXE); b.build = 1.2f; b.extra = X_PAINT | X_BEARD | X_SKULLBELT; b.h = 1.9f; b.hair = HairRed; }
    else if (is("CULTIST")) { b = man(ClothPurpleDark, Black, Black, 0, W_SWORD); b.robe = true; b.head = HS_HOOD; b.armor = 0; b.shield = true; b.eye = EyeRed; b.cloth = ClothPurpleDark; b.clothDark = ClothRedDark; }
    else if (is("DEEP ONE")) { b.skin = ScaleSea; b.skinDark = ScaleSeaDark; b.head = HS_FISH; b.weapon = W_SPEAR; b.boots = false; b.claws = true; b.extra = X_HUNCH; b.build = 1.1f; b.h = 1.7f; }
    else if (is("DRETCH")) { b.skin = Slime; b.skinDark = ScaleGreenDark; b.head = HS_PIG; b.boots = false; b.claws = true; b.build = 1.5f; b.legs = 0.34f; b.arms = 1.25f; b.h = 1.25f; b.extra = X_HUNCH; b.eye = EyeRed; }
    else if (is("IMP")) { b.skin = ScaleRed; b.skinDark = ScaleRedDark; b.head = HS_HORNED; b.h = 0.5f; b.wings = 2; b.tail = 1; b.boots = false; b.claws = true; b.headScale = 1.2f; }
    else if (is("DROW")) { b = man(ClothPurpleDark, Black, Black, FurWhite, W_SWORD); b.skin = SkinGreyDark; b.skinDark = Charcoal; b.armor = 2; b.head = HS_ELF; b.eye = EyeRed; b.build = 0.9f; b.cloth = ClothPurpleDark; }
    else if (is("DUERGAR")) { b = man(FurGreyDark, Black, LeatherDark, 0, W_PICK); b.skin = SkinGrey; b.skinDark = SkinGreyDark; b.armor = 2; b.shield = true; b.head = HS_DWARF; b.h = 1.25f; b.build = 1.45f; b.legs = 0.36f; b.headScale = 1.1f; }
    else if (is("ELF")) { b = man(ClothGreen, ClothGreenDark, FurBrown, Hay, W_SWORD); b.head = HS_ELF; b.bow = true; b.build = 0.88f; b.h = 1.85f; b.armor = 1; }
    else if (is("GHOUL")) { b.skin = SkinGrey; b.skinDark = SkinGreyDark; b.head = HS_CORPSE; b.boots = false; b.claws = true; b.arms = 1.2f; b.extra = X_HUNCH | X_RAGS; b.eye = EyeGlow; b.build = 0.9f; }
    else if (is("GNOLL")) { b.skin = FurTan; b.skinDark = FurTanDark; b.head = HS_SNOUT; b.hair = FurBrownDark; b.armor = 1; b.weapon = W_SPEAR; b.bow = true; b.boots = false; b.claws = true; b.h = 2.0f; b.extra = X_HUNCH; b.legCloth = 0; }
    else if (is("HOBGOBLIN")) { b.skin = SkinRusset; b.skinDark = SkinRussetDark; b.head = HS_GOBLINOID; b.hair = Black; b.armor = 2; b.shield = true; b.weapon = W_SWORD; b.bow = true; b.cloth = ClothRedDark; b.h = 1.85f; b.build = 1.1f; b.legCloth = Black; }
    else if (is("LIZARDFOLK")) { b.skin = ScaleGreen; b.skinDark = ScaleGreenDark; b.head = HS_LIZARD; b.weapon = W_SPEAR; b.shield = true; b.tail = 2; b.boots = false; b.claws = true; b.armor = 0; b.h = 1.9f; b.extra = X_STRIPES; }
    else if (is("SAHUAGIN")) { b.skin = ScaleSeaDark; b.skinDark = ScaleSea; b.head = HS_FISH; b.weapon = W_TRIDENT; b.shield = true; b.boots = false; b.claws = true; b.eye = EyeRed; b.h = 1.8f; b.extra = X_SPINES; }
    else if (is("SOLDIER")) { b = man(ClothRed, ClothRedDark, LeatherDark, Hair, W_SWORD); b.armor = 2; b.head = HS_CAP; b.shield = true; b.bow = true; b.extra = X_BEARD; }
    else if (is("ZOMBIE")) { b = man(FurGreyDark, Black, FurBrownDark, Hair, W_NONE); b.skin = SkinPale; b.skinDark = SkinPaleDark; b.head = HS_CORPSE; b.boots = false; b.extra = X_RAGS; b.arms = 1.05f; }
    else if (is("SERAPH")) { b = man(Linen, Gold, Linen, FlowerYellow, W_SWORD); b.robe = true; b.armor = 2; b.wings = 1; b.extra = X_HALO | X_FEMALE; b.h = 1.95f; b.eye = HolyGlow; b.cloth = Linen; b.clothDark = Gold; }
    else if (is("AZER")) { b = man(Leather, LeatherDark, LeatherDark, HairRed, W_HAMMER); b.skin = Brass; b.skinDark = GoldDark; b.head = HS_DWARF; b.extra = X_FLAME; b.h = 1.3f; b.build = 1.45f; b.legs = 0.36f; b.armor = 1; b.eye = FlameCore; b.bow = true; }
    else if (is("BUGBEAR")) { b.skin = FurBrown; b.skinDark = FurBrownDark; b.head = HS_GOBLINOID; b.armor = 1; b.shield = true; b.weapon = W_MACE; b.h = 2.15f; b.build = 1.3f; b.arms = 1.15f; b.boots = false; b.claws = true; b.extra = X_HUNCH; b.eye = WaspYellow; }
    else if (is("BARBED DEVIL")) { b.skin = ScaleRedDark; b.skinDark = Charcoal; b.head = HS_HORNED; b.tail = 1; b.boots = false; b.claws = true; b.extra = X_SPINES | X_FLAME; b.h = 2.1f; b.eye = FlameCore; b.arms = 1.1f; }
    else if (is("ETTERCAP")) { b.skin = SkinViolet; b.skinDark = SkinVioletDark; b.head = HS_SPIDER; b.boots = false; b.claws = true; b.arms = 1.3f; b.legs = 0.5f; b.build = 0.9f; b.extra = X_HUNCH | X_TALONS; b.h = 1.8f; }
    else if (is("GLADIATOR")) { b = man(0, 0, Leather, Black, W_SWORD); b.shield = true; b.build = 1.2f; b.head = HS_HELM; b.hair = ClothRed; b.extra = X_SASH; b.armor = 0; b.legCloth = Leather; b.h = 1.9f; }
    else if (is("DEEP GNOME")) { b = man(FurGrey, FurGreyDark, FurGreyDark, FurWhite, W_PICK); b.skin = SkinGrey; b.skinDark = SkinGreyDark; b.armor = 1; b.shield = true; b.h = 0.95f; b.build = 1.3f; b.legs = 0.38f; b.headScale = 1.2f; b.extra = X_BEARD; }
    else if (is("HARPY")) { b.skin = Skin; b.skinDark = SkinDark; b.hair = FurBlack; b.wings = 1; b.boots = false; b.claws = true; b.extra = X_FEMALE | X_TALONS; b.legCloth = FeatherDark; b.clothDark = FurBlack; b.h = 1.6f; b.hair = FeatherDark; b.eye = WaspYellow; }
    else if (is("KNIGHT")) { b = man(ClothBlue, Gold, 0, 0, W_SWORD); b.armor = 3; b.head = HS_HELM; b.shield = true; b.hair = ClothBlue; b.h = 1.9f; b.build = 1.1f; }
    else if (is("KOBOLD SORCERER")) { b.skin = ScaleRed; b.skinDark = ScaleRedDark; b.head = HS_SNOUT; b.extra = X_CREST | X_STRIPES; b.weapon = W_STAFF; b.tail = 1; b.boots = false; b.claws = true; b.h = 0.95f; b.headScale = 1.15f; b.eye = WaspYellow; }
    else if (is("MUSHROOMFOLK")) { b.skin = MushStem; b.skinDark = LinenDark; b.head = HS_MUSHROOM; b.boots = false; b.build = 1.25f; b.legs = 0.36f; b.arms = 1.15f; b.h = 1.7f; }
    else if (is("SCARECROW")) { b = man(FurBrown, FurBrownDark, ClothBlueDark, 0, W_NONE); b.skin = Rope; b.skinDark = HayDark; b.head = HS_SACK; b.extra = X_STRAW | X_RAGS; b.boots = false; b.build = 0.85f; b.arms = 1.15f; b.h = 1.9f; b.eye = Ember; }
    else if (is("SHADOW")) { b.skin = ShadowStuff; b.skinDark = Black; b.head = HS_BLANK; b.boots = false; b.claws = true; b.arms = 1.25f; b.build = 0.85f; b.eye = White; b.h = 1.8f; b.extra = X_HUNCH; }
    else if (is("STRANGLER")) { b.skin = SkinGrey; b.skinDark = SkinGreyDark; b.head = HS_BLANK; b.eye = Black; b.boots = false; b.claws = true; b.arms = 1.45f; b.build = 0.75f; b.legs = 0.5f; b.extra = X_HUNCH | X_FOURARMS | X_TALONS; b.h = 1.75f; }
    else if (is("THIEF")) { b = man(Black, FurGreyDark, Black, 0, W_SWORD); b.head = HS_HOOD; b.armor = 1; b.cloth = Black; b.clothDark = FurGreyDark; b.build = 0.9f; b.eye = White; }
    else if (is("VIPERIAN")) { b = man(ClothGreenDark, Gold, 0, 0, W_SCIMITAR); b.skin = ScaleGreen; b.skinDark = ScaleGreenDark; b.head = HS_COBRA; b.tail = 2; b.boots = false; b.claws = true; b.extra = X_SASH; b.h = 1.85f; b.build = 0.9f; }
    else if (is("WERERAT")) { b.skin = FurGrey; b.skinDark = FurGreyDark; b.head = HS_RAT; b.armor = 1; b.tail = 1; b.boots = false; b.claws = true; b.extra = X_HUNCH | X_RAGS; b.h = 1.6f; b.eye = EyeRed; b.weapon = W_DAGGER; }
    else if (is("WIGHT")) { b = man(Black, FurGreyDark, 0, FurWhite, W_SWORD); b.skin = SkinPale; b.skinDark = SkinPaleDark; b.head = HS_CORPSE; b.armor = 2; b.eye = ArcaneGlow; b.h = 1.9f; b.extra = X_RAGS; }
    // ---- beasts on four legs (or two) ----
    else if (is("BADGER")) { q.len = 0.7f; q.tall = 0.3f; q.girth = 0.13f; q.fur = FurGrey; q.furDark = FurGreyDark; q.belly = FurBlack; q.head = QH_BADGER; q.headSize = 0.08f; q.neck = 0.1f; q.neckUp = 0.1f; q.tail = QT_STUB; q.legThick = 0.04f; }
    else if (is("MASTIFF")) { q.len = 0.95f; q.tall = 0.75f; q.girth = 0.19f; q.fur = FurTan; q.furDark = FurTanDark; q.belly = FurTan; q.head = QH_DOG; q.headSize = 0.12f; q.neck = 0.22f; q.neckUp = 0.55f; q.tail = QT_THIN; q.extra = QX_COLLAR; q.legThick = 0.045f; }
    else if (is("GIANT RAT")) { q.len = 0.6f; q.tall = 0.28f; q.girth = 0.11f; q.fur = FurBrownDark; q.furDark = FurBlack; q.belly = FurGrey; q.head = QH_RAT; q.headSize = 0.075f; q.neck = 0.08f; q.neckUp = 0.2f; q.tail = QT_RAT; q.legThick = 0.025f; q.eye = EyeRed; }
    else if (is("DIRE RAT")) { q.len = 1.0f; q.tall = 0.5f; q.girth = 0.18f; q.fur = FurGreyDark; q.furDark = FurBlack; q.belly = FurGrey; q.head = QH_RAT; q.headSize = 0.12f; q.neck = 0.12f; q.neckUp = 0.25f; q.tail = QT_RAT; q.legThick = 0.04f; q.eye = EyeRed; q.extra = QX_SPIKES; }
    else if (is("CAMEL")) { q.len = 1.9f; q.tall = 1.85f; q.girth = 0.36f; q.fur = FurTan; q.furDark = FurTanDark; q.belly = FurTan; q.head = QH_CAMEL; q.headSize = 0.17f; q.neck = 0.9f; q.neckUp = 0.85f; q.tail = QT_TUFT; q.extra = QX_HUMP | QX_HOOVES; q.legThick = 0.07f; }
    else if (is("HORSE")) { q.len = 1.9f; q.tall = 1.6f; q.girth = 0.33f; q.fur = FurBrown; q.furDark = FurBrownDark; q.belly = FurBrown; q.head = QH_HORSE; q.headSize = 0.17f; q.neck = 0.75f; q.neckUp = 0.75f; q.tail = QT_HORSE; q.extra = QX_MANE | QX_HOOVES; q.legThick = 0.065f; }
    else if (is("PEGASUS")) { q.len = 1.9f; q.tall = 1.6f; q.girth = 0.33f; q.fur = FurWhite; q.furDark = LinenDark; q.belly = FurWhite; q.head = QH_HORSE; q.headSize = 0.17f; q.neck = 0.75f; q.neckUp = 0.8f; q.tail = QT_HORSE; q.extra = QX_MANE | QX_HOOVES; q.legThick = 0.065f; q.wings = 1; }
    else if (is("CENTAUR")) { q.len = 1.8f; q.tall = 1.5f; q.girth = 0.32f; q.fur = FurBrownDark; q.furDark = FurBlack; q.belly = FurBrown; q.head = QH_NONE; q.tail = QT_HORSE; q.extra = QX_HOOVES; q.legThick = 0.065f; }
    else if (is("GIANT FROG")) { q.len = 1.1f; q.tall = 0.75f; q.girth = 0.4f; q.fur = ScaleGreen; q.furDark = ScaleGreenDark; q.belly = Linen; q.head = QH_FROG; q.headSize = 0.3f; q.neck = 0.05f; q.neckUp = 0.3f; q.tail = QT_NONE; q.extra = QX_WARTS; q.legThick = 0.085f; }
    else if (is("WOLF")) { q.len = 1.15f; q.tall = 0.8f; q.girth = 0.18f; q.fur = FurGrey; q.furDark = FurGreyDark; q.belly = FurWhite; q.head = QH_DOG; q.headSize = 0.12f; q.neck = 0.25f; q.neckUp = 0.45f; q.tail = QT_BUSHY; q.eye = WaspYellow; q.legThick = 0.04f; }
    else if (is("WORG")) { q.len = 1.6f; q.tall = 1.1f; q.girth = 0.27f; q.fur = FurBlack; q.furDark = FurGreyDark; q.belly = FurGreyDark; q.head = QH_DOG; q.headSize = 0.17f; q.neck = 0.3f; q.neckUp = 0.4f; q.tail = QT_BUSHY; q.eye = EyeRed; q.extra = QX_BRISTLES; q.legThick = 0.06f; }
    else if (is("BOAR")) { q.len = 1.3f; q.tall = 0.85f; q.girth = 0.3f; q.fur = FurBrownDark; q.furDark = FurBlack; q.belly = FurBrown; q.head = QH_BOAR; q.headSize = 0.17f; q.neck = 0.12f; q.neckUp = 0.05f; q.tail = QT_THIN; q.extra = QX_BRISTLES | QX_HOOVES; q.legThick = 0.055f; }
    else if (is("LION")) { q.len = 1.8f; q.tall = 1.1f; q.girth = 0.28f; q.fur = FurTan; q.furDark = FurBrown; q.belly = FurWhite; q.head = QH_CAT; q.headSize = 0.18f; q.neck = 0.3f; q.neckUp = 0.5f; q.tail = QT_TUFT; q.extra = QX_MANE; q.legThick = 0.07f; q.eye = WaspYellow; }
    else if (is("PANTHER")) { q.len = 1.5f; q.tall = 0.8f; q.girth = 0.2f; q.fur = FurBlack; q.furDark = ChitinDark; q.belly = FurBlack; q.head = QH_CAT; q.headSize = 0.13f; q.neck = 0.25f; q.neckUp = 0.4f; q.tail = QT_THIN; q.legThick = 0.05f; q.eye = WaspYellow; }
    else if (is("SMILODON")) { q.len = 1.9f; q.tall = 1.15f; q.girth = 0.31f; q.fur = FurTan; q.furDark = FurBrownDark; q.belly = FurWhite; q.head = QH_SABRE; q.headSize = 0.19f; q.neck = 0.3f; q.neckUp = 0.45f; q.tail = QT_STUB; q.extra = QX_STRIPE; q.legThick = 0.08f; q.eye = WaspYellow; }
    else if (is("HIPPOGRIFF")) { q.len = 1.9f; q.tall = 1.55f; q.girth = 0.33f; q.fur = FurBrown; q.furDark = FurBrownDark; q.belly = FurTan; q.head = QH_EAGLE; q.headSize = 0.17f; q.neck = 0.6f; q.neckUp = 0.75f; q.tail = QT_HORSE; q.legThick = 0.065f; q.wings = 1; q.eye = WaspYellow; }
    else if (is("VELOCIRAPTOR")) { q.len = 0.9f; q.tall = 0.62f; q.girth = 0.13f; q.fur = ScaleGreen; q.furDark = ScaleGreenDark; q.belly = FurTan; q.head = QH_RAPTOR; q.headSize = 0.085f; q.neck = 0.28f; q.neckUp = 0.6f; q.tail = QT_THICK; q.legs = 2; q.legThick = 0.04f; q.extra = QX_STRIPE; q.eye = WaspYellow; }
    else if (is("COCKATRICE")) { q.len = 0.6f; q.tall = 0.55f; q.girth = 0.15f; q.fur = FurTanDark; q.furDark = ScaleGreenDark; q.belly = FurTan; q.head = QH_ROOSTER; q.headSize = 0.07f; q.neck = 0.2f; q.neckUp = 0.85f; q.tail = QT_THICK; q.legs = 2; q.legThick = 0.025f; q.wings = 2; q.extra = QX_SPOTS; q.eye = EyeRed; }
    // ---- wings ----
    else if (is("DARKMANTLE")) { w.kind = WK_MANTLE; w.len = 0.45f; w.girth = 0.16f; w.span = 0.5f; w.fur = CaveRockDark; w.furDark = CaveWet; w.wing = CaveRock; w.wingDark = CaveRockDark; }
    else if (is("STINGBAT")) { w.kind = WK_BAT; w.len = 0.22f; w.girth = 0.07f; w.span = 0.42f; w.fur = FurBrown; w.furDark = FurBrownDark; w.wing = ScaleRedDark; w.wingDark = BatWingDark; w.beak = true; w.sting = true; w.eye = WaspYellow; }
    else if (is("VULTURE")) { w.kind = WK_BIRD; w.len = 0.6f; w.girth = 0.16f; w.span = 1.1f; w.fur = FurBlack; w.furDark = FeatherDark; w.wing = FeatherDark; w.wingDark = FurBlack; w.beak = true; w.baldHead = true; w.eye = Black; }
    else if (is("GIANT WASP")) { w.kind = WK_INSECT; w.len = 1.2f; w.girth = 0.2f; w.span = 1.0f; w.fur = WaspYellow; w.furDark = Black; w.sting = true; w.stripes = true; }
    // ---- many legs ----
    else if (is("GIANT DUNG BEETLE")) { c.kind = CK_BEETLE; c.len = 1.0f; c.width = 0.36f; c.high = 0.22f; c.pairs = 3; c.reach = 0.42f; c.shell = Chitin; c.shellDark = ChitinDark; c.mark = ScaleSeaDark; }
    else if (is("ANKHEG")) { c.kind = CK_ANKHEG; c.len = 2.3f; c.width = 0.42f; c.high = 0.6f; c.pairs = 3; c.reach = 0.85f; c.shell = ChitinRust; c.shellDark = ChitinRustDark; c.mark = FurTan; }
    else if (is("GIANT SCORPION")) { c.kind = CK_SCORPION; c.len = 1.9f; c.width = 0.42f; c.high = 0.5f; c.pairs = 4; c.reach = 0.8f; c.shell = ChitinRustDark; c.shellDark = Chitin; c.mark = FurTanDark; }
    else if (is("GIANT SPIDER")) { c.kind = CK_SPIDER; c.len = 1.3f; c.width = 0.36f; c.high = 0.5f; c.pairs = 4; c.reach = 1.0f; c.shell = FurBlack; c.shellDark = ChitinDark; c.mark = EyeRed; }
    // ---- no legs at all ----
    else if (is("COBRA")) { s.kind = 0; s.radius = 0.04f; s.spacing = 0.085f; s.count = 14; s.raise = 4; s.skin = FurTanDark; s.skinDark = FurBrownDark; s.belly = FurTan; }
    else if (is("GIANT CENTIPEDE")) { s.kind = 1; s.radius = 0.06f; s.spacing = 0.1f; s.count = 12; s.raise = 0; s.skin = ChitinRust; s.skinDark = ChitinRustDark; s.belly = WaspYellow; }
    else if (is("GIANT LEECH")) { s.kind = 2; s.radius = 0.09f; s.spacing = 0.11f; s.count = 5; s.raise = 0; s.skin = FurBlack; s.skinDark = ChitinDark; s.belly = SkinVioletDark; }
    else if (is("GRAY OOZE")) { buildBlob(r, d, 0.6f, OozeGrey, OozeGreyDark); return; }
    else if (is("ROT FLOWER")) { buildPlant(r, d, false); return; }
    else if (is("VIOLET FUNGUS")) { buildPlant(r, d, true); return; }
    else if (is("SPIDER SWARM")) { buildSwarm(r, d, 0); return; }
    else if (is("PIRANHA SWARM")) { buildSwarm(r, d, 1); return; }
    else if (is("SCARAB SWARM")) { buildSwarm(r, d, 2); return; }
    else if (is("SHARK")) { Fish f; buildFish(r, d, f); return; }
    else if (is("MERFOLK")) {
        Fish f; f.mer = true; f.len = 1.5f; f.girth = 0.17f; f.skin = ScaleSea; f.belly = ScaleSea; buildFish(r, d, f);
        Biped t = man(0, 0, 0, ClothGreen, W_TRIDENT); t.extra = X_FEMALE; t.h = 1.7f; t.seed = seed;
        float keepR = d.radius; float m0 = d.m[0], m1 = d.m[1], m2 = d.m[2];
        d.torso = part(r, [&]() { return bipedTorso(t); }); d.head = part(r, [&]() { return bipedHead(t); }); d.arm = part(r, [&]() { return bipedArm(t); }); d.weapon = weaponMesh(r, W_TRIDENT);
        BipedDims bd = dimsOf(t);
        d.shoulderX = (bd.TW * 0.5f + bd.AW * 0.5f + 0.4f) * V; d.shoulderY = (bd.TH - 2) * V; d.neckY = bd.TH * V; d.armLen = (bd.AL - 1) * V;
        d.radius = keepR; d.m[0] = m0; d.m[1] = m1; d.m[2] = m2; d.height = 0.9f;
        return; }
    else if (is("WILL-O'-WISP")) { buildOrb(r, d); return; }
    // ---- the Crypt of Death's own ----
    else if (is("FLYING SKULL")) { buildSkull(r, d); return; }
    else if (is("SKULL CLOUD")) { buildSwarm(r, d, 3); return; }
    else if (is("CRYSTAL OOZE")) { buildBlob(r, d, 0.55f, CrystalBlue, CrystalCore); return; }
    else if (is("SHADOW GIBBERER")) { buildBlob(r, d, 0.45f, ShadowStuff, Black); d.height = 0.8f; return; }
    else if (is("GUARDIAN STATUE")) { b.skin = Stone; b.skinDark = StoneDark; b.cloth = StoneLight; b.clothDark = StoneDark; b.robe = true; b.head = HS_CORPSE; b.hair = 0; b.boots = false; b.weapon = W_MACE; b.eye = EyeRed; b.build = 1.1f; b.h = 1.95f; }
    else if (is("HEADLESS SKELETON")) { b.skin = Bone; b.skinDark = BoneDark; b.head = HS_CORPSE; b.boots = false; b.build = 0.8f; b.h = 1.55f; b.weapon = W_CLUB; b.extra = X_RAGS; }
    else if (is("SPIDER")) { c.kind = CK_SPIDER; c.len = 0.34f; c.width = 0.1f; c.high = 0.14f; c.pairs = 4; c.reach = 0.26f; c.shell = FurGrey; c.shellDark = FurGreyDark; c.mark = Bone; }
    else if (is("BEAR")) { q.len = 2.0f; q.tall = 1.25f; q.girth = 0.42f; q.fur = FurBrown; q.furDark = FurBrownDark; q.belly = FurBrown; q.head = QH_BADGER; q.headSize = 0.22f; q.neck = 0.22f; q.neckUp = 0.2f; q.tail = QT_STUB; q.legThick = 0.11f; }

    const rpg::Creature* cr = nullptr;
    for (int i = 0; i < rpg::creatureCount(); ++i) if (std::strcmp(rpg::creature(i).name, n) == 0) cr = &rpg::creature(i);
    int body = cr ? cr->body : rpg::B_BIPED;
    if (body == rpg::B_QUAD || body == rpg::B_BIRD) {
        buildQuad(r, d, q);
        if (is("CENTAUR")) {        // a rider's body where the horse's neck would be
            Biped t = man(0, 0, 0, FurBrownDark, W_SPEAR); t.build = 1.1f; t.extra = X_BEARD; t.seed = seed; t.bow = true;
            d.torso = part(r, [&]() { return bipedTorso(t); }); d.head = part(r, [&]() { return bipedHead(t); }); d.arm = part(r, [&]() { return bipedArm(t); });
            d.weapon = weaponMesh(r, W_SPEAR); d.offhand = weaponMesh(r, W_BOW);
            BipedDims bd = dimsOf(t);
            d.shoulderX = (bd.TW * 0.5f + bd.AW * 0.5f + 0.4f) * V; d.shoulderY = (bd.TH - 2) * V; d.neckY = bd.TH * V; d.armLen = (bd.AL - 1) * V;
            d.height = q.tall + 0.9f;
        }
    } else if (body == rpg::B_WINGED) buildWinged(r, d, w);
    else if (body == rpg::B_CRAWLER) buildCrawler(r, d, c);
    else if (body == rpg::B_SERPENT) buildSerpent(r, d, s);
    else buildBiped(r, d, b);
    if (is("HEADLESS SKELETON")) d.head = -1;         // what the name says
}
}  // namespace

void buildCreatureWeapons(Renderer& r) {
    gWeapon[0] = -1;
    for (int w = 1; w < W_COUNT; ++w) {
        VoxelModel::buildRes = 1; int a = r.addMesh(makeWeapon(w).mesh());
        VoxelModel::buildRes = 2; int b = r.addMesh(makeWeapon(w).mesh());
        VoxelModel::buildRes = 1; r.setLod(b, a);
        gWeapon[w] = b;
    }
    // smooth textured models in place of the voxel items, each set into the frame of the item it stands for
    struct { int w; const char* file; float tall, grip, yaw; int side; } held[] = {
        { W_CLUB, "club.glb", 34, 5, 0, 0 }, { W_SWORD, "sword.glb", 58, 5, 0, 0 }, { W_SCIMITAR, "scimitar.glb", 54, 5, 0, 0 },
        { W_DAGGER, "dagger.glb", 32, 5, 0, 0 }, { W_AXE, "axe.glb", 38, 6, 0, 0 }, { W_GREATAXE, "greataxe.glb", 56, 14, 0, 0 },
        { W_SPEAR, "spear.glb", 78, 26, 0, 0 }, { W_TRIDENT, "trident.glb", 78, 26, 0, 0 }, { W_MACE, "mace.glb", 36, 5, 0, 0 },
        { W_PICK, "pick.glb", 36, 5, 0, 0 }, { W_STAFF, "staff.glb", 76, 28, 0, 0 }, { W_HAMMER, "hammer.glb", 42, 6, 1.5708f, 0 },
        { W_BOW, "bow.glb", 54, 27, -1.5708f, 1 }, { W_SHIELD, "steel_shield.glb", 23, 11.5f, 0, 2 }, { W_SHIELD_WOOD, "round_shield.glb", 23, 11.5f, 0, 2 } };
    for (auto& h : held) setHeldModel(r, h.file, h.tall, h.grip, h.yaw, h.side, { gWeapon[h.w] });
}

// Builds the model of one bestiary creature: meshes into the sink, measures into the definition. The mesh
// fields of the definition hold places in the sink until uploadCreatureModel swaps them for renderer ids
// (weapons excepted: those are shared and already real).
void buildCreatureModel(int creatureId, ActorDef& d, MeshSink& sink) {
    const rpg::Creature& c = rpg::creature(creatureId);
    d.body = c.body; d.creature = creatureId;
    d.name = c.name;
    buildByName(sink, d, c.name, 1000u + (uint32_t)creatureId * 37u);
}

void uploadCreatureModel(Renderer& r, ActorDef& d, MeshSink& sink) {
    std::vector<int> id(sink.lo.size());
    for (size_t i = 0; i < sink.lo.size(); ++i) {
        int a = r.addMesh(sink.lo[i]), b = r.addMesh(sink.hi[i]);
        r.setLod(b, a);
        id[i] = b;
    }
    auto fix = [&](int& v) { if (v >= 0 && v < (int)id.size()) v = id[v]; };
    fix(d.torso); fix(d.head); fix(d.arm); fix(d.leg);
    for (int& w : d.wing) fix(w);
    for (int& p : d.part) fix(p);
    sink.lo.clear(); sink.hi.clear(); sink.lo.shrink_to_fit(); sink.hi.shrink_to_fit();
    d.built = true;
}
