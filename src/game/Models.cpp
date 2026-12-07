// Procedural voxel models for the characters and their weapons (2.5 cm voxels).
// Models face +Z; +X is the character's left.
#include "game/Game.h"
#include "core/Noise.h"
#include "world/Materials.h"

using namespace glm;
using namespace Mat;

namespace {
const float V = VOXEL_SIZE;

void collectDebris(const VoxelModel& m, std::vector<uint8_t>& out) {
    std::vector<vec4> sv;
    m.surfaceVoxels(sv, 7);
    for (auto& s : sv) out.push_back((uint8_t)s.w);
}

// Mail: alternating links, so the surface reads as woven rings instead of a flat plate.
uint8_t chain(int x, int y, int z) { return ((x + z) & 1) == (y & 1) ? Chain : SteelDark; }

// Grow a model's grid (lo cells before the origin, hi after it) so details can stick out.
VoxelModel pad(const VoxelModel& m, ivec3 lo, ivec3 hi) {
    VoxelModel o(m.dim.x + lo.x + hi.x, m.dim.y + lo.y + hi.y, m.dim.z + lo.z + hi.z, m.pivot + vec3(lo));
    for (int z = 0; z < m.dim.z; ++z) for (int y = 0; y < m.dim.y; ++y) for (int x = 0; x < m.dim.x; ++x)
        o.set(x + lo.x, y + lo.y, z + lo.z, m.get(x, y, z));
    return o;
}
// Sprinkle material b over material a (surface texture such as warts, cracks, stains).
void speckle(VoxelModel& m, uint8_t a, uint8_t b, int oneIn, int cell, uint32_t seed) {
    m.paint([=](int x, int y, int z, uint8_t c) -> uint8_t { return c == a && (noise::hash3i(x / cell, y / cell, z / cell, seed) % (uint32_t)oneIn) == 0 ? b : c; });
}
// A quiver with arrows, slung across the back. The model's back is at z = z0 (lower z is further back).
void quiver(VoxelModel& m, int x0, int y0, int z0, int len) {
    m.box(x0, y0, z0 - 3, x0 + 3, y0 + len, z0 - 1, Leather);
    m.box(x0, y0, z0 - 3, x0 + 3, y0 + 1, z0 - 1, LeatherDark);
    m.box(x0, y0 + len - 2, z0 - 3, x0 + 3, y0 + len - 1, z0 - 1, LeatherDark);
    m.box(x0, y0 + len / 2, z0 - 3, x0 + 3, y0 + len / 2, z0 - 1, Gold);
    for (int i = 0; i < 3; ++i) {
        int ax = x0 + i + (i > 0), az = z0 - 3 + (i & 1);
        m.box(ax, y0 + len + 1, az, ax, y0 + len + 2, az, BowWood);
        m.box(ax, y0 + len + 3, az, ax, y0 + len + 5, az, ArrowFletch);
    }
}

VoxelModel makeSword() {
    VoxelModel m(15, 62, 3, vec3(7.5f, 6, 1.5f));
    m.box(6, 0, 0, 8, 2, 2, Gold);
    m.box(7, 2, 1, 8, 10, 2, LeatherDark); m.box(6, 3, 0, 8, 9, 2, Leather);
    m.box(1, 10, 0, 13, 11, 2, Gold); m.box(0, 11, 1, 14, 11, 1, Gold);
    for (int y = 12; y < 60; ++y) {
        int half = y < 52 ? 2 : (y < 56 ? 1 : 0);
        m.box(7 - half, y, 1, 7 + half, y, 1, Steel);
        if (half == 2) { m.set(7, y, 0, SteelDark); m.set(7, y, 2, SteelDark); m.set(5, y, 1, SteelLight); m.set(9, y, 1, SteelLight); }
        if (half == 2 && y > 14 && y < 46) m.set(7, y, 1, SteelDark);          // fuller
    }
    m.set(7, 1, 0, Gem); m.set(7, 1, 2, Gem);                                    // pommel stone
    m.box(0, 9, 1, 0, 10, 1, GoldDark); m.box(14, 9, 1, 14, 10, 1, GoldDark);    // down-turned guard tips
    m.box(6, 10, 0, 8, 12, 2, Gold); m.set(7, 11, 0, Gem); m.set(7, 11, 2, Gem); // guard block
    for (int y = 4; y < 9; y += 2) m.box(6, y, 0, 8, y, 2, LeatherDark);         // grip binding
    return m;
}

VoxelModel makeBow() {
    VoxelModel m(3, 60, 14, vec3(1.5f, 30, 11.5f));
    for (int y = 0; y < 60; ++y) {
        float t = (y - 29.5f) / 29.5f;
        int z = 1 + (int)(10.f * (1.f - t * t) + 0.5f);
        m.box(1, y, z, 1, y, z + 1, BowWood);
        if (std::abs(y - 30) < 5) m.box(0, y, z, 2, y, z + 1, Leather);
        m.set(1, y, 1, String);
        if (y < 3 || y > 56) m.box(1, y, z, 1, y, z + 1, Bone);                // horn nocks
        else if (std::abs(y - 30) > 5 && (y % 9) == 0) m.box(1, y, z, 1, y, z + 1, LeatherDark);   // sinew wraps
    }
    return m;
}

VoxelModel makeArrow() {
    VoxelModel m(3, 3, 32, vec3(1.5f, 1.5f, 16));
    m.box(1, 1, 2, 1, 1, 29, BowWood);
    m.box(0, 0, 28, 2, 2, 29, Steel); m.set(1, 1, 30, Steel); m.set(1, 1, 31, Steel);
    m.box(1, 0, 0, 1, 2, 5, ArrowFletch); m.box(0, 1, 0, 2, 1, 5, ArrowFletch);
    return m;
}

VoxelModel makeFireball() {
    VoxelModel m(13, 13, 13, vec3(6.5f));
    m.ellipsoid(vec3(6.5f), vec3(6.2f), FireOuter);
    m.paint([](int x, int y, int z, uint8_t c) { return (noise::hash3i(x, y, z, 3) & 3) == 0 ? (uint8_t)0 : c; });
    m.ellipsoid(vec3(6.5f), vec3(3.6f), FireCore);
    return m;
}

void knight(Renderer& r, ActorDef& d) {
    VoxelModel leg(9, 35, 12, vec3(4.5f, 35, 4.5f));
    leg.box(1, 16, 1, 7, 34, 7, Steel);
    leg.paint([](int x, int y, int z, uint8_t c) { return chain(x, y, z); });
    leg.box(0, 14, 0, 8, 19, 8, Steel); leg.box(2, 15, 9, 6, 18, 9, Steel);
    leg.box(1, 5, 1, 7, 13, 7, SteelDark); leg.box(2, 5, 8, 6, 13, 8, Steel);
    leg.box(0, 0, 0, 8, 4, 11, Leather); leg.box(0, 0, 0, 8, 0, 11, LeatherDark);
    leg.box(1, 22, 8, 7, 32, 8, Steel); leg.box(4, 21, 9, 4, 32, 9, SteelLight);          // thigh plate with a ridge
    leg.box(1, 22, 8, 7, 22, 8, SteelDark); leg.box(1, 27, 8, 7, 27, 8, SteelDark);       // lames
    leg.box(4, 16, 10, 4, 17, 10, Gold); leg.box(3, 15, 9, 5, 18, 9, SteelLight);         // knee boss
    leg.box(4, 5, 9, 4, 13, 9, SteelLight);                                              // greave ridge
    leg.box(1, 7, 0, 7, 7, 0, Leather); leg.box(1, 11, 0, 7, 11, 0, Leather);             // greave straps
    leg.box(0, 7, 3, 0, 7, 4, Gold); leg.box(0, 11, 3, 0, 11, 4, Gold);                   // buckles
    leg.box(1, 1, 9, 7, 3, 11, Steel); leg.box(1, 3, 6, 7, 4, 8, Steel);                  // sabaton
    leg.box(1, 2, 9, 7, 2, 11, SteelDark); leg.box(3, 3, 11, 5, 3, 11, SteelLight);

    VoxelModel torso(22, 27, 14, vec3(11, 0, 7));
    torso.box(1, 0, 2, 20, 24, 11, Steel);
    torso.paint([](int x, int y, int z, uint8_t c) { return chain(x, y, z); });
    torso.box(2, 9, 12, 19, 24, 12, Steel); torso.box(3, 22, 13, 18, 23, 13, SteelDark);
    torso.box(7, 2, 12, 14, 21, 13, ClothRed);
    torso.box(10, 9, 13, 11, 19, 13, Gold); torso.box(8, 15, 13, 13, 16, 13, Gold);
    torso.box(0, 2, 1, 21, 5, 12, Leather); torso.box(9, 2, 13, 12, 5, 13, Gold);
    torso.box(8, 25, 5, 13, 26, 9, SteelDark);
    torso.box(3, 0, 0, 18, 24, 1, ClothBlue); torso.box(2, 20, 0, 19, 24, 2, ClothBlue);
    torso.paint([](int x, int y, int z, uint8_t c) -> uint8_t {                           // folds and a hem on the cape
        if (c != ClothBlue) return c;
        if (y <= 1) return Gold;
        return ((x + (y > 12 ? 0 : 1)) % 4) == 1 ? (uint8_t)ClothBlueDark : c;
    });
    for (int y = 2; y <= 21; ++y) { torso.set(7, y, 13, Gold); torso.set(14, y, 13, Gold); }   // tabard trim
    torso.box(7, 2, 13, 14, 2, 13, Gold);
    torso.box(8, 6, 13, 13, 6, 13, ClothRedDark);
    torso.box(1, 0, 12, 6, 1, 12, Steel); torso.box(15, 0, 12, 20, 1, 12, Steel);         // fauld plates
    torso.box(1, 7, 12, 6, 7, 12, SteelDark); torso.box(15, 7, 12, 20, 7, 12, SteelDark);
    torso.box(3, 12, 13, 5, 20, 13, SteelLight); torso.box(16, 12, 13, 18, 20, 13, SteelLight);   // breastplate highlights
    torso.set(3, 22, 13, Gold); torso.set(18, 22, 13, Gold); torso.set(3, 10, 13, Gold); torso.set(18, 10, 13, Gold);   // rivets
    torso.box(16, 1, 12, 19, 5, 13, LeatherDark); torso.box(16, 4, 13, 19, 5, 13, Leather); torso.set(17, 3, 13, Gold);  // belt pouch
    torso.box(2, 2, 13, 4, 5, 13, LeatherDark); torso.set(3, 4, 13, SteelLight);          // dagger sheath
    torso.box(6, 24, 3, 15, 26, 10, Steel); torso.box(6, 26, 3, 15, 26, 10, SteelLight);  // gorget
    torso.box(8, 25, 5, 13, 26, 8, 0);
    torso.box(4, 23, 12, 5, 24, 13, Gold); torso.box(16, 23, 12, 17, 24, 13, Gold);       // cape clasps
    torso = pad(torso, ivec3(0, 0, 3), ivec3(0, 6, 0));
    quiver(torso, 12, 6, 3, 19);

    VoxelModel head(12, 17, 13, vec3(6, 0, 6));
    head.ellipsoid(vec3(6, 6.5f, 6), vec3(6, 6.5f, 6), Steel);
    head.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (z >= 9 && (y == 6 || y == 7) && x >= 2 && x <= 9) return Black;
        if (z >= 9 && y >= 2 && y <= 4 && (x == 4 || x == 6 || x == 8)) return SteelDark;
        if (y == 9) return Gold;
        return c;
    });
    head.box(5, 12, 1, 6, 16, 9, ClothRed); head.box(5, 12, 0, 6, 14, 0, ClothRed);
    head.box(5, 12, 1, 6, 12, 9, ClothRedDark); head.box(5, 5, 0, 6, 11, 0, ClothRed);    // plume root and tail
    head.box(5, 5, 0, 6, 6, 0, ClothRedDark);
    head.box(5, 4, 12, 6, 8, 12, SteelLight);                                            // nasal bar
    head.set(2, 9, 10, Gold); head.set(9, 9, 10, Gold); head.set(1, 5, 8, SteelLight); head.set(10, 5, 8, SteelLight);
    head.box(5, 10, 11, 6, 12, 11, SteelLight);                                          // brow ridge
    head = pad(head, ivec3(1, 0, 1), ivec3(1, 0, 1));
    for (int z = 1; z <= 12; ++z) for (int x = 1; x <= 12; ++x) {                         // mail aventail around the neck
        float dx = x - 6.5f, dz = z - 6.5f, d = std::sqrt(dx * dx + dz * dz);
        if (d > 4.6f && d < 6.4f && z < 10) for (int y = 0; y <= 2; ++y) head.set(x, y, z, chain(x, y, z));
    }

    VoxelModel arm(9, 33, 9, vec3(4.5f, 29, 4.5f));
    arm.box(2, 14, 2, 6, 27, 6, Steel);
    arm.paint([](int x, int y, int z, uint8_t c) { return chain(x, y, z); });
    arm.ellipsoid(vec3(4.5f, 28.5f, 4.5f), vec3(4.5f, 4.f, 4.5f), Steel);
    arm.box(1, 13, 1, 7, 16, 7, Steel);
    arm.box(1, 3, 1, 7, 12, 7, SteelDark); arm.box(1, 11, 1, 7, 12, 7, Gold);
    arm.box(2, 0, 2, 6, 2, 6, Leather);
    arm.box(0, 24, 0, 8, 25, 8, Steel);                                                  // pauldron rim
    arm.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (y == 24 && (x == 0 || x == 8 || z == 0 || z == 8)) return Gold;
        if (c == Steel && y >= 27 && y <= 31 && (y & 1) && (x == 0 || x == 8 || z == 0 || z == 8)) return SteelDark;   // lames
        return c;
    });
    arm.box(4, 30, 4, 4, 32, 4, SteelLight);
    arm.box(3, 14, 0, 5, 15, 0, SteelLight); arm.set(4, 14, 0, Gold);                    // elbow cop
    arm.box(1, 3, 7, 7, 6, 8, Steel); arm.box(1, 5, 8, 7, 5, 8, SteelLight);              // knuckle plate
    arm.box(1, 8, 1, 7, 8, 7, Steel);
    arm.set(3, 0, 6, LeatherDark); arm.set(5, 0, 6, LeatherDark); arm.set(3, 1, 6, LeatherDark); arm.set(5, 1, 6, LeatherDark);   // fingers

    d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh());
    d.weapon = r.addMesh(makeSword().mesh()); d.offhand = r.addMesh(makeBow().mesh());
    d.hipX = 5 * V; d.legLen = 35 * V; d.shoulderX = 14.5f * V; d.shoulderY = 58 * V; d.neckY = 62 * V; d.armLen = 29 * V;
    d.radius = 0.3f; d.height = 1.85f; d.speed = 4.4f; d.maxHp = 100;
    d.meleeRange = 2.2f; d.meleeDamage = 34; d.attackTime = 0.42f; d.attackHit = 0.2f; d.attackCooldown = 0.05f;
    d.name = "KNIGHT";
    collectDebris(torso, d.debrisMats);
}

void goblin(Renderer& r, ActorDef& d) {
    VoxelModel leg(7, 20, 9, vec3(3.5f, 20, 3.5f));
    leg.box(1, 3, 1, 5, 19, 5, GoblinSkin); leg.box(1, 12, 1, 5, 19, 5, LeatherDark);
    leg.box(0, 0, 0, 6, 2, 8, GoblinDark);
    leg.set(1, 0, 8, White); leg.set(3, 0, 8, White); leg.set(5, 0, 8, White);            // toe claws
    leg.box(0, 3, 0, 6, 4, 6, Leather); leg.box(1, 9, 5, 5, 11, 6, Leather);              // ankle wrap, knee patch
    leg.set(2, 10, 6, Black); leg.set(4, 10, 6, Black);                                   // stitches
    leg.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == LeatherDark && y == 12 && (noise::hash3i(x, y, z, 77) & 1) ? (uint8_t)GoblinSkin : c; });
    speckle(leg, GoblinSkin, GoblinDark, 7, 1, 31);

    VoxelModel torso(16, 18, 12, vec3(8, 0, 6));
    torso.ellipsoid(vec3(8, 9, 6), vec3(8, 10, 5.5f), GoblinSkin);
    torso.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (y < 5) return LeatherDark;
        if (std::abs((x - 3) - (y - 5)) < 2 && z > 5) return Leather;
        if (y > 4 && y < 7) return Leather;
        if ((noise::hash3i(x / 2, y / 2, z / 2, 21) & 7) == 0) return GoblinDark;
        return c;
    });
    torso.box(7, 5, 11, 8, 6, 11, Gold);
    torso.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (c == GoblinSkin && z >= 9 && (y == 9 || y == 11) && x >= 5 && x <= 10) return GoblinDark;     // ribs
        if (c == Leather && std::abs((x - 3) - (y - 5)) < 2 && ((x + y) % 3) == 0) return Black;          // strap stitches
        if (c == LeatherDark && y == 0 && (noise::hash3i(x, y, z, 12) & 1)) return 0;                     // ragged hem
        return c;
    });
    torso.box(11, 3, 10, 14, 6, 11, Leather); torso.set(12, 5, 11, Bone);                 // pouch with a bone toggle
    torso.box(0, 12, 3, 4, 15, 9, LeatherDark); torso.box(0, 15, 4, 3, 15, 8, Leather);   // shoulder guard
    torso.box(1, 16, 5, 2, 17, 6, Iron); torso.set(1, 17, 6, SteelLight);
    for (int x = 4; x <= 11; x += 2) torso.set(x, 14, x > 5 && x < 10 ? 11 : 10, White);  // tooth necklace
    torso = pad(torso, ivec3(0, 0, 2), ivec3(0, 0, 0));
    torso.box(5, 4, 0, 6, 14, 1, Leather); torso.box(5, 13, 0, 6, 16, 1, Iron); torso.set(5, 17, 0, Rust);   // dagger on the back

    VoxelModel head(28, 15, 17, vec3(14, 0, 7));
    head.ellipsoid(vec3(14, 7, 7), vec3(6.5f, 7, 6.5f), GoblinSkin);
    for (int i = 0; i < 7; ++i) {
        int h = 4 - i / 2;
        head.box(20 + i, 7 + i / 2, 5, 20 + i, 7 + i / 2 + h, 7, i > 4 ? GoblinDark : GoblinSkin);
        head.box(7 - i, 7 + i / 2, 5, 7 - i, 7 + i / 2 + h, 7, i > 4 ? GoblinDark : GoblinSkin);
    }
    head.box(13, 4, 13, 14, 7, 15, GoblinDark); head.box(13, 5, 16, 14, 6, 16, GoblinDark);
    head.box(10, 8, 12, 11, 9, 13, EyeGlow); head.box(16, 8, 12, 17, 9, 13, EyeGlow);
    head.box(10, 10, 12, 12, 10, 13, GoblinDark); head.box(15, 10, 12, 17, 10, 13, GoblinDark);
    head.box(11, 2, 12, 16, 2, 13, Black); head.set(11, 3, 13, White); head.set(16, 3, 13, White);
    head.set(13, 1, 13, White); head.set(14, 3, 13, White); head.set(12, 1, 13, Bone);    // more teeth
    head.set(11, 8, 13, Black); head.set(16, 8, 13, Black);                               // pupils
    head.box(13, 12, 2, 14, 14, 10, Hair); head.box(13, 13, 1, 14, 13, 1, Hair);          // crest of hair
    head.set(24, 7, 6, Gold); head.set(24, 6, 6, Gold); head.set(25, 12, 6, 0);           // earring, notched ear
    head.set(2, 12, 6, 0); head.set(4, 8, 5, GoblinDark);
    head.box(12, 5, 14, 15, 5, 15, GoblinDark);                                           // nostrils
    speckle(head, GoblinSkin, GoblinDark, 9, 1, 44);

    VoxelModel arm(5, 25, 5, vec3(2.5f, 23, 2.5f));
    arm.box(1, 0, 1, 3, 24, 3, GoblinSkin);
    arm.box(0, 20, 0, 4, 24, 4, Leather); arm.box(0, 4, 0, 4, 7, 4, LeatherDark);
    arm.box(0, 0, 0, 4, 1, 4, GoblinDark);
    arm.set(0, 5, 2, Iron); arm.set(4, 5, 2, Iron); arm.set(2, 5, 0, Iron); arm.set(2, 5, 4, Iron);   // bracer studs
    arm.set(0, 0, 4, White); arm.set(2, 0, 4, White); arm.set(4, 0, 4, White);            // claws
    arm.box(0, 22, 0, 4, 22, 4, LeatherDark);
    speckle(arm, GoblinSkin, GoblinDark, 7, 1, 52);

    VoxelModel sc(10, 36, 2, vec3(2, 4, 1));
    sc.box(1, 0, 0, 2, 7, 1, Leather); sc.box(0, 8, 0, 4, 8, 1, Iron);
    for (int y = 9; y < 35; ++y) {
        int xo = (y - 9) * (y - 9) / 110;
        int w = y < 30 ? 3 : (34 - y) / 2;
        sc.box(1 + xo, y, 0, 1 + xo + w, y, 0, ((y * 7) % 5 == 0) ? Rust : SteelDark);
        sc.set(1 + xo + w, y, 0, Steel);
    }

    d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh());
    d.weapon = r.addMesh(sc.mesh());
    d.hipX = 4 * V; d.legLen = 20 * V; d.shoulderX = 10 * V; d.shoulderY = 35 * V; d.neckY = 37 * V; d.armLen = 23 * V;
    d.radius = 0.28f; d.height = 1.3f; d.speed = 3.3f; d.maxHp = 60;
    d.meleeRange = 1.55f; d.meleeDamage = 9; d.attackTime = 0.55f; d.attackHit = 0.3f; d.attackCooldown = 0.9f;
    d.name = "GOBLIN";
    collectDebris(torso, d.debrisMats); collectDebris(head, d.debrisMats);
}

void skeleton(Renderer& r, ActorDef& d) {
    VoxelModel leg(5, 36, 7, vec3(2.5f, 36, 2.5f));
    leg.box(1, 17, 1, 3, 35, 3, Bone); leg.box(0, 15, 0, 4, 18, 4, BoneDark);
    leg.box(1, 3, 1, 3, 14, 3, Bone); leg.box(0, 0, 0, 4, 2, 6, BoneDark);
    for (int y = 4; y <= 13; ++y) { leg.set(2, y, 1, 0); leg.set(2, y, 3, 0); leg.set(1, y, 2, 0); leg.set(3, y, 2, 0); leg.set(2, y, 2, 0); }   // shin: two thin bones
    leg.box(1, 16, 4, 3, 17, 4, Bone);                                                    // kneecap
    for (int z = 4; z <= 6; ++z) for (int y = 0; y <= 2; ++y) { leg.set(1, y, z, 0); leg.set(3, y, z, 0); }   // toes
    leg.box(0, 34, 0, 4, 35, 4, Bone);
    speckle(leg, Bone, BoneDark, 9, 1, 61);

    VoxelModel torso(18, 27, 9, vec3(9, 0, 4.5f));
    torso.box(3, 0, 1, 14, 4, 7, Bone); torso.box(6, 1, 0, 11, 3, 8, 0);
    for (int y = 9; y <= 21; y += 3) {
        torso.box(2, y, 1, 15, y + 1, 7, Bone);
        torso.box(4, y, 3, 13, y + 1, 5, 0);
    }
    torso.box(8, 0, 3, 9, 26, 5, BoneDark);
    torso.box(1, 23, 3, 16, 24, 5, Bone);
    torso.box(4, 5, 0, 13, 9, 0, ClothRed); torso.box(5, 2, 8, 12, 6, 8, LeatherDark);
    torso.box(8, 9, 7, 9, 21, 7, Bone);                                                   // sternum
    torso.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (c == BoneDark && x >= 8 && x <= 9 && (y % 3) == 2) return Bone;               // vertebrae
        if (c == ClothRed && (noise::hash3i(x, y, z, 5) % 3) == 0) return y < 7 ? (uint8_t)0 : (uint8_t)ClothRedDark;
        if (c == LeatherDark && (noise::hash3i(x, y / 2, z, 6) % 4) == 0) return 0;       // rotten loincloth
        return c;
    });
    torso.box(2, 2, 1, 4, 6, 7, Bone); torso.box(13, 2, 1, 15, 6, 7, Bone);               // hip bones
    torso.box(3, 3, 3, 3, 5, 5, 0); torso.box(14, 3, 3, 14, 5, 5, 0);
    torso.box(3, 17, 0, 6, 22, 0, Bone); torso.box(11, 17, 0, 14, 22, 0, Bone);           // shoulder blades
    torso.box(0, 22, 2, 2, 25, 6, Bone); torso.box(15, 22, 2, 17, 25, 6, Bone);           // shoulder joints
    speckle(torso, Bone, BoneDark, 11, 1, 62);
    torso = pad(torso, ivec3(0, 0, 3), ivec3(0, 5, 0));
    quiver(torso, 10, 8, 3, 16);
    torso.box(3, 21, 2, 12, 22, 2, LeatherDark);                                          // quiver strap

    VoxelModel head(11, 14, 12, vec3(5.5f, 0, 5.5f));
    head.ellipsoid(vec3(5.5f, 8, 5.5f), vec3(5.5f, 6, 5.5f), Bone);
    head.box(2, 0, 3, 8, 3, 10, BoneDark);
    head.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (z >= 8 && y >= 7 && y <= 9 && ((x >= 2 && x <= 4) || (x >= 6 && x <= 8))) return (x == 3 || x == 7) && y == 8 ? EyeRed : Black;
        if (z >= 9 && x == 5 && (y == 5 || y == 6)) return Black;
        if (z >= 9 && y == 3 && (x & 1)) return Black;
        if (c == Bone && y >= 11 && (y > 11 || (noise::hash3i(x, y, z, 8) & 1))) return LeatherDark;   // remains of a hood
        if (c == Bone && (noise::hash3i(x, y, z, 9) % 13) == 0) return BoneDark;          // cracks and stains
        return c;
    });
    head.box(2, 10, 10, 8, 10, 10, BoneDark);                                             // brow
    head.set(1, 6, 9, BoneDark); head.set(9, 6, 9, BoneDark);                             // cheek hollows
    head.set(3, 2, 10, Bone); head.set(5, 2, 10, Bone); head.set(7, 2, 10, Bone);         // lower teeth

    VoxelModel arm(4, 32, 4, vec3(2, 30, 2));
    arm.box(1, 15, 1, 2, 29, 2, Bone); arm.box(0, 13, 0, 3, 15, 3, BoneDark);
    arm.box(1, 2, 1, 2, 12, 2, Bone); arm.box(0, 0, 0, 3, 2, 3, BoneDark); arm.box(0, 28, 0, 3, 31, 3, Bone);
    for (int y = 3; y <= 11; ++y) { arm.set(1, y, 2, 0); arm.set(2, y, 1, 0); }           // forearm: radius and ulna
    arm.box(0, 6, 0, 3, 8, 3, LeatherDark); arm.set(0, 7, 1, Iron);                       // archer's bracer
    arm.set(1, 0, 3, 0); arm.set(2, 1, 0, 0);                                             // finger gaps
    speckle(arm, Bone, BoneDark, 9, 1, 63);

    d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh());
    d.offhand = r.addMesh(makeBow().mesh());
    d.hipX = 3.5f * V; d.legLen = 36 * V; d.shoulderX = 11 * V; d.shoulderY = 60 * V; d.neckY = 63 * V; d.armLen = 30 * V;
    d.radius = 0.28f; d.height = 1.85f; d.speed = 2.6f; d.maxHp = 45;
    d.meleeRange = 0; d.meleeDamage = 12; d.attackTime = 1.1f; d.attackHit = 0.9f; d.attackCooldown = 1.6f;
    d.ranged = true; d.name = "SKELETON ARCHER";
    collectDebris(torso, d.debrisMats); collectDebris(head, d.debrisMats);
}

void troll(Renderer& r, ActorDef& d) {
    auto warts = [](int x, int y, int z, uint8_t c) -> uint8_t {
        if (c == TrollSkin && (noise::hash3i(x / 2, y / 2, z / 2, 5) % 9) == 0) return TrollDark;
        return c;
    };
    VoxelModel leg(16, 43, 20, vec3(8, 43, 8));
    leg.ellipsoid(vec3(8, 23, 8), vec3(8, 22, 8), TrollSkin);
    leg.box(0, 0, 0, 15, 4, 19, TrollDark);
    for (int x = 1; x < 15; x += 5) leg.box(x, 0, 19, x + 2, 2, 19, White);
    leg.paint(warts);
    leg.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (c == TrollSkin && (y == 20 || y == 22) && z > 9) return TrollDark;            // knee folds
        if (c != 0 && y >= 5 && y <= 8 && (noise::hash3i(x, y, z, 15) % 3) != 0) return Hair;   // fur anklet
        return c;
    });
    leg.box(6, 38, 14, 9, 41, 16, TrollDark);

    VoxelModel torso(40, 46, 28, vec3(20, 0, 13));
    torso.ellipsoid(vec3(20, 22, 13), vec3(20, 24, 13), TrollSkin);
    torso.ellipsoid(vec3(20, 16, 18), vec3(15, 13, 10), TrollSkin);
    torso.paint(warts);
    torso.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return y < 9 ? (uint8_t)LeatherDark : (y < 12 ? (uint8_t)Leather : c); });
    torso.box(17, 9, 27, 22, 12, 27, Bone);
    torso.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (c == LeatherDark && y == 0 && (noise::hash3i(x, y, z, 3) & 1)) return 0;      // torn loincloth
        if (c == TrollSkin && z > 20 && y > 24 && y < 38 && std::abs((x - 10) - (y - 24)) < 1) return ClothRedDark;   // old scar
        if (c == TrollSkin && z > 16 && y > 30 && y < 40 && x > 12 && x < 28 && (noise::hash3i(x, y, z, 4) % 5) == 0) return Hair;   // chest hair
        if ((c == TrollSkin || c == TrollDark) && z < 6 && y > 18 && (noise::hash3i(x / 2, y / 2, z / 2, 5) % 3) == 0) return Moss;   // mossy back
        if (c == TrollSkin && y >= 14 && y <= 15 && z > 20 && x > 8 && x < 32) return TrollDark;   // belly fold
        return c;
    });
    torso.box(17, 9, 27, 22, 12, 27, Bone); torso.set(18, 11, 27, Black); torso.set(21, 11, 27, Black); torso.box(19, 9, 27, 20, 9, 27, Black);   // skull buckle
    for (int x = 6; x <= 32; x += 5) torso.box(x, 6, 25, x, 8, 26, Bone);                 // bone trophies on the belt
    torso.box(8, 10, 2, 31, 11, 3, Leather);
    for (int i = 0; i < 4; ++i) torso.box(11 + i * 6, 30 + (i & 1) * 5, 0, 12 + i * 6, 33 + (i & 1) * 5, 1, StoneDark);   // stony lumps on the back

    VoxelModel head(22, 21, 22, vec3(11, 0, 10));
    head.ellipsoid(vec3(11, 10, 10), vec3(10, 10, 10), TrollSkin);
    head.paint(warts);
    head.box(3, 12, 17, 18, 14, 20, TrollDark);
    head.box(5, 10, 18, 7, 11, 20, EyeRed); head.box(14, 10, 18, 16, 11, 20, EyeRed);
    head.box(4, 1, 13, 17, 5, 20, TrollSkin); head.box(6, 4, 20, 15, 4, 20, Black);
    head.box(5, 5, 19, 6, 10, 21, White); head.box(15, 5, 19, 16, 10, 21, White);
    head.box(0, 9, 8, 1, 13, 11, TrollDark); head.box(20, 9, 8, 21, 13, 11, TrollDark);
    head.box(9, 7, 20, 12, 10, 21, TrollDark); head.set(9, 7, 21, Black); head.set(12, 7, 21, Black);   // nose
    for (int x = 7; x <= 14; x += 2) head.set(x, 4, 20, White);                           // teeth
    head.set(6, 10, 20, Black); head.set(15, 10, 20, Black);                              // pupils
    head.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return (c == TrollSkin || c == TrollDark) && y > 15 && z < 12 && (noise::hash3i(x, y, z, 2) % 4) != 0 ? (uint8_t)Hair : c; });   // mane
    head.box(1, 14, 8, 2, 17, 10, Bone); head.box(0, 17, 9, 1, 20, 10, Bone);             // horns
    head.box(19, 14, 8, 20, 17, 10, Bone); head.box(20, 17, 9, 21, 20, 10, Bone);
    head.set(0, 20, 9, BoneDark); head.set(21, 20, 9, BoneDark);
    head.set(0, 10, 9, Gold); head.set(0, 9, 9, Gold);                                    // ear ring

    VoxelModel arm(14, 61, 14, vec3(7, 56, 7));
    arm.ellipsoid(vec3(7, 43, 7), vec3(7, 17, 7), TrollSkin);
    arm.ellipsoid(vec3(7, 19, 7), vec3(6, 18, 6), TrollSkin);
    arm.paint(warts);
    arm.box(1, 0, 1, 12, 8, 12, TrollDark); arm.box(0, 22, 0, 13, 25, 13, LeatherDark);
    for (int x = 2; x <= 11; x += 3) { arm.box(x, 0, 12, x + 1, 1, 13, White); arm.box(x, 6, 12, x + 1, 7, 13, TrollSkin); }   // nails, knuckles
    for (int i = 1; i < 13; i += 4) { arm.set(i, 23, 0, Iron); arm.set(i, 24, 13, Iron); arm.set(0, 23, i, Iron); arm.set(13, 24, i, Iron); }   // studs
    arm.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == TrollSkin && y > 50 && (noise::hash3i(x / 2, y / 2, z / 2, 7) % 3) == 0 ? (uint8_t)Moss : c; });

    VoxelModel club(18, 84, 18, vec3(9, 8, 9));
    club.box(7, 0, 7, 10, 34, 10, BowWood);
    club.ellipsoid(vec3(9, 56, 9), vec3(7, 26, 7), Bark);
    club.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == Bark && (noise::hash3i(x / 2, y / 3, z / 2, 9) & 3) == 0 ? (uint8_t)BarkDark : c; });
    club.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (c == Bark && (y == 38 || y == 39 || y == 58 || y == 59 || y == 76 || y == 77)) return Iron;   // iron bands
        if (c == BowWood && (y % 6) < 2) return Leather;                                  // wrapped grip
        return c;
    });
    for (int i = 0; i < 10; ++i) {
        int y = 40 + i * 4;
        int side = i & 3;
        if (side == 0) club.box(0, y, 8, 3, y + 1, 9, Iron);
        if (side == 1) club.box(14, y, 8, 17, y + 1, 9, Iron);
        if (side == 2) club.box(8, y, 0, 9, y + 1, 3, Iron);
        if (side == 3) club.box(8, y, 14, 9, y + 1, 17, Iron);
    }

    d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh());
    d.weapon = r.addMesh(club.mesh());
    d.hipX = 10 * V; d.legLen = 43 * V; d.shoulderX = 26 * V; d.shoulderY = 82 * V; d.neckY = 87 * V; d.armLen = 54 * V;
    d.radius = 0.6f; d.height = 2.7f; d.speed = 2.3f; d.maxHp = 320;
    d.meleeRange = 2.9f; d.meleeDamage = 26; d.attackTime = 1.0f; d.attackHit = 0.55f; d.attackCooldown = 1.3f;
    d.name = "CAVE TROLL";
    collectDebris(torso, d.debrisMats);
}
} // namespace

void buildActorModels(Renderer& r, ActorDef defs[AK_COUNT], int& arrowMesh, int& fireballMesh) {
    knight(r, defs[AK_PLAYER]);
    goblin(r, defs[AK_GOBLIN]);
    skeleton(r, defs[AK_SKELETON]);
    troll(r, defs[AK_TROLL]);
    arrowMesh = r.addMesh(makeArrow().mesh());
    fireballMesh = r.addMesh(makeFireball().mesh());
}
