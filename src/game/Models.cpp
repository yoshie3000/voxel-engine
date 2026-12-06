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

uint8_t chain(int x, int y, int z) { return Chain; }

VoxelModel makeSword() {
    VoxelModel m(15, 62, 3, vec3(7.5f, 6, 1.5f));
    m.box(6, 0, 0, 8, 2, 2, Gold);
    m.box(7, 2, 1, 8, 10, 2, LeatherDark); m.box(6, 3, 0, 8, 9, 2, Leather);
    m.box(1, 10, 0, 13, 11, 2, Gold); m.box(0, 11, 1, 14, 11, 1, Gold);
    for (int y = 12; y < 60; ++y) {
        int half = y < 52 ? 2 : (y < 56 ? 1 : 0);
        m.box(7 - half, y, 1, 7 + half, y, 1, Steel);
        if (half == 2) { m.set(7, y, 0, SteelDark); m.set(7, y, 2, SteelDark); }
    }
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

    VoxelModel torso(22, 27, 14, vec3(11, 0, 7));
    torso.box(1, 0, 2, 20, 24, 11, Steel);
    torso.paint([](int x, int y, int z, uint8_t c) { return chain(x, y, z); });
    torso.box(2, 9, 12, 19, 24, 12, Steel); torso.box(3, 22, 13, 18, 23, 13, SteelDark);
    torso.box(7, 2, 12, 14, 21, 13, ClothRed);
    torso.box(10, 9, 13, 11, 19, 13, Gold); torso.box(8, 15, 13, 13, 16, 13, Gold);
    torso.box(0, 2, 1, 21, 5, 12, Leather); torso.box(9, 2, 13, 12, 5, 13, Gold);
    torso.box(8, 25, 5, 13, 26, 9, SteelDark);
    torso.box(3, 0, 0, 18, 24, 1, ClothBlue); torso.box(2, 20, 0, 19, 24, 2, ClothBlue);

    VoxelModel head(12, 17, 13, vec3(6, 0, 6));
    head.ellipsoid(vec3(6, 6.5f, 6), vec3(6, 6.5f, 6), Steel);
    head.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (z >= 9 && (y == 6 || y == 7) && x >= 2 && x <= 9) return Black;
        if (z >= 9 && y >= 2 && y <= 4 && (x == 4 || x == 6 || x == 8)) return SteelDark;
        if (y == 9) return Gold;
        return c;
    });
    head.box(5, 12, 1, 6, 16, 9, ClothRed); head.box(5, 12, 0, 6, 14, 0, ClothRed);

    VoxelModel arm(9, 33, 9, vec3(4.5f, 29, 4.5f));
    arm.box(2, 14, 2, 6, 27, 6, Steel);
    arm.paint([](int x, int y, int z, uint8_t c) { return chain(x, y, z); });
    arm.ellipsoid(vec3(4.5f, 28.5f, 4.5f), vec3(4.5f, 4.f, 4.5f), Steel);
    arm.box(1, 13, 1, 7, 16, 7, Steel);
    arm.box(1, 3, 1, 7, 12, 7, SteelDark); arm.box(1, 11, 1, 7, 12, 7, Gold);
    arm.box(2, 0, 2, 6, 2, 6, Leather);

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

    VoxelModel arm(5, 25, 5, vec3(2.5f, 23, 2.5f));
    arm.box(1, 0, 1, 3, 24, 3, GoblinSkin);
    arm.box(0, 20, 0, 4, 24, 4, Leather); arm.box(0, 4, 0, 4, 7, 4, LeatherDark);
    arm.box(0, 0, 0, 4, 1, 4, GoblinDark);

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

    VoxelModel torso(18, 27, 9, vec3(9, 0, 4.5f));
    torso.box(3, 0, 1, 14, 4, 7, Bone); torso.box(6, 1, 0, 11, 3, 8, 0);
    for (int y = 9; y <= 21; y += 3) {
        torso.box(2, y, 1, 15, y + 1, 7, Bone);
        torso.box(4, y, 3, 13, y + 1, 5, 0);
    }
    torso.box(8, 0, 3, 9, 26, 5, BoneDark);
    torso.box(1, 23, 3, 16, 24, 5, Bone);
    torso.box(4, 5, 0, 13, 9, 0, ClothRed); torso.box(5, 2, 8, 12, 6, 8, LeatherDark);

    VoxelModel head(11, 14, 12, vec3(5.5f, 0, 5.5f));
    head.ellipsoid(vec3(5.5f, 8, 5.5f), vec3(5.5f, 6, 5.5f), Bone);
    head.box(2, 0, 3, 8, 3, 10, BoneDark);
    head.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (z >= 8 && y >= 7 && y <= 9 && ((x >= 2 && x <= 4) || (x >= 6 && x <= 8))) return (x == 3 || x == 7) && y == 8 ? EyeRed : Black;
        if (z >= 9 && x == 5 && (y == 5 || y == 6)) return Black;
        if (z >= 9 && y == 3 && (x & 1)) return Black;
        return c;
    });

    VoxelModel arm(4, 32, 4, vec3(2, 30, 2));
    arm.box(1, 15, 1, 2, 29, 2, Bone); arm.box(0, 13, 0, 3, 15, 3, BoneDark);
    arm.box(1, 2, 1, 2, 12, 2, Bone); arm.box(0, 0, 0, 3, 2, 3, BoneDark); arm.box(0, 28, 0, 3, 31, 3, Bone);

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

    VoxelModel torso(40, 46, 28, vec3(20, 0, 13));
    torso.ellipsoid(vec3(20, 22, 13), vec3(20, 24, 13), TrollSkin);
    torso.ellipsoid(vec3(20, 16, 18), vec3(15, 13, 10), TrollSkin);
    torso.paint(warts);
    torso.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return y < 9 ? (uint8_t)LeatherDark : (y < 12 ? (uint8_t)Leather : c); });
    torso.box(17, 9, 27, 22, 12, 27, Bone);

    VoxelModel head(22, 21, 22, vec3(11, 0, 10));
    head.ellipsoid(vec3(11, 10, 10), vec3(10, 10, 10), TrollSkin);
    head.paint(warts);
    head.box(3, 12, 17, 18, 14, 20, TrollDark);
    head.box(5, 10, 18, 7, 11, 20, EyeRed); head.box(14, 10, 18, 16, 11, 20, EyeRed);
    head.box(4, 1, 13, 17, 5, 20, TrollSkin); head.box(6, 4, 20, 15, 4, 20, Black);
    head.box(5, 5, 19, 6, 10, 21, White); head.box(15, 5, 19, 16, 10, 21, White);
    head.box(0, 9, 8, 1, 13, 11, TrollDark); head.box(20, 9, 8, 21, 13, 11, TrollDark);

    VoxelModel arm(14, 61, 14, vec3(7, 56, 7));
    arm.ellipsoid(vec3(7, 43, 7), vec3(7, 17, 7), TrollSkin);
    arm.ellipsoid(vec3(7, 19, 7), vec3(6, 18, 6), TrollSkin);
    arm.paint(warts);
    arm.box(1, 0, 1, 12, 8, 12, TrollDark); arm.box(0, 22, 0, 13, 25, 13, LeatherDark);

    VoxelModel club(18, 84, 18, vec3(9, 8, 9));
    club.box(7, 0, 7, 10, 34, 10, BowWood);
    club.ellipsoid(vec3(9, 56, 9), vec3(7, 26, 7), Bark);
    club.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == Bark && (noise::hash3i(x / 2, y / 3, z / 2, 9) & 3) == 0 ? (uint8_t)BarkDark : c; });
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
