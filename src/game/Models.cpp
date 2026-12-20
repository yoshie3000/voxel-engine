// Procedural voxel models for the characters and their weapons (2.5 cm voxels).
// Models face +Z; +X is the character's left.
#include "render/SkinnedModel.h"
#include "game/Game.h"
#include <map>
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
VoxelModel pad(const VoxelModel& m, ivec3 lo, ivec3 hi) { return m.padded(lo, hi); }
// Sprinkle material b over material a (surface texture such as warts, cracks, stains).
void speckle(VoxelModel& m, uint8_t a, uint8_t b, int oneIn, int cell, uint32_t seed) {
    if (VoxelModel::organic) {             // smooth figures: patches a few centimetres across, not dots
        const float above = oneIn >= 12 ? 0.34f : oneIn >= 7 ? 0.24f : 0.14f;
        m.paintAt([=](glm::vec3 q, uint8_t c) -> uint8_t {
            if (c != a) return c;
            glm::vec3 w = q * 0.45f + glm::vec3((float)(seed % 97));
            return noise::fbm3(w.x, w.y, w.z, 2) > above ? b : c;
        });
        return;
    }
    m.paint([=](int x, int y, int z, uint8_t c) -> uint8_t { return c == a && (noise::hash3i(x / cell, y / cell, z / cell, seed) % (uint32_t)oneIn) == 0 ? b : c; });
}
// Is this voxel on the outside of the model?
bool exposed(const VoxelModel& m, int x, int y, int z) {
    return !m.get(x + 1, y, z) || !m.get(x - 1, y, z) || !m.get(x, y + 1, z) || !m.get(x, y - 1, z) || !m.get(x, y, z + 1) || !m.get(x, y, z - 1);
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

VoxelModel makeSwordSculpt() {
    const int keep = VoxelModel::buildRes; VoxelModel::buildRes = 4;
    VoxelModel m(15, 62, 5, vec3(7.5f, 6, 2.5f));
    const vec3 flat(1, 1, 0.26f);
    m.limb(vec3(7.5f, 12, 2.5f), vec3(7.5f, 50, 2.5f), 2.5f, 2.1f, Steel, flat);          // blade, a flattened diamond
    m.limb(vec3(7.5f, 50, 2.5f), vec3(7.5f, 60.5f, 2.5f), 2.1f, 0.3f, Steel, flat);       // point
    m.paintAt([](vec3 p, uint8_t c) -> uint8_t {
        float ax = std::abs(p.x - 7.5f);
        if (ax < 0.55f && p.y > 14 && p.y < 47) return SteelDark;                         // fuller
        if (ax > 1.7f - std::max(0.f, p.y - 50) * 0.17f) return SteelLight;               // honed edges
        return c;
    });
    m.limb(vec3(1.2f, 11.2f, 2.5f), vec3(13.8f, 11.2f, 2.5f), 0.95f, 0.95f, Gold);        // guard
    m.ellipsoid(vec3(1.0f, 10.6f, 2.5f), vec3(1.1f), GoldDark); m.ellipsoid(vec3(14.0f, 10.6f, 2.5f), vec3(1.1f), GoldDark);
    m.ellipsoid(vec3(7.5f, 11.2f, 2.5f), vec3(1.7f, 1.5f, 1.5f), Gold);
    m.limb(vec3(7.5f, 10, 2.5f), vec3(7.5f, 3, 2.5f), 1.05f, 1.0f, Leather);              // grip
    m.paintAt([](vec3 p, uint8_t c) -> uint8_t { return c == Leather && std::fmod(p.y + p.x * 0.5f, 1.6f) < 0.55f ? (uint8_t)LeatherDark : c; });
    m.ellipsoid(vec3(7.5f, 1.6f, 2.5f), vec3(1.6f, 1.6f, 1.5f), Gold);                    // pommel
    m.ellipsoid(vec3(7.5f, 1.6f, 3.8f), vec3(0.6f), Gem); m.ellipsoid(vec3(7.5f, 1.6f, 1.2f), vec3(0.6f), Gem);
    VoxelModel::buildRes = keep;
    return m;
}

VoxelModel makeBowSculpt() {
    const int keep = VoxelModel::buildRes; VoxelModel::buildRes = 4;
    VoxelModel m(3, 60, 14, vec3(1.5f, 30, 11.5f));
    auto at = [](float y) { float t = (y - 30.f) / 29.5f; return vec3(1.5f, y, 1.5f + 10.f * (1.f - t * t)); };
    for (float y = 0.6f; y < 59.f; y += 0.5f) {
        float k = std::abs(y - 30.f) / 30.f;
        m.limb(at(y), at(y + 0.5f), 0.95f - 0.5f * k, 0.95f - 0.5f * k, std::abs(y - 30.f) < 5 ? Leather : (k > 0.93f ? Bone : BowWood), vec3(1.25f, 1, 1));
    }
    m.limb(at(0.8f), at(59.2f), 0.2f, 0.2f, String);
    VoxelModel::buildRes = keep;
    return m;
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
    for (int y = 17; y < 44; y += 9) { m.set(7, y, 0, Gem); m.set(7, y, 2, Gem); m.set(7, y + 2, 0, GoldDark); m.set(7, y + 2, 2, GoldDark); }   // runes down the fuller
    m.box(5, 12, 1, 9, 13, 1, SteelLight); m.set(7, 59, 1, SteelLight);          // ricasso and point
    m.set(6, 5, 0, Gold); m.set(8, 7, 2, Gold);                                  // wire in the grip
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
    m.set(1, 0, 0, ClothRed); m.set(1, 2, 0, ClothRed); m.set(0, 1, 0, ClothRed); m.set(2, 1, 0, ClothRed);   // cock feather tips and nock
    m.set(1, 1, 0, Bone); m.box(1, 1, 6, 1, 1, 7, LeatherDark);                                              // binding
    m.set(0, 1, 27, SteelDark); m.set(2, 1, 27, SteelDark); m.set(1, 0, 27, SteelDark); m.set(1, 2, 27, SteelDark);   // barbs
    return m;
}

VoxelModel makeFireball() {
    VoxelModel m(13, 13, 13, vec3(6.5f));
    m.ellipsoid(vec3(6.5f), vec3(6.2f), FireOuter);
    m.paint([](int x, int y, int z, uint8_t c) { return (noise::hash3i(x, y, z, 3) & 3) == 0 ? (uint8_t)0 : c; });
    m.ellipsoid(vec3(6.5f), vec3(3.6f), FireCore);
    return m;
}


// ---- shared pieces of the sculpted figures ----
// A human face on an egg-shaped skull of radius r around c: jaw, nose, eyes with irises, brows, mouth, ears.
void humanFace(VoxelModel& m, vec3 c, float r, uint8_t skin, uint8_t skinDark, uint8_t iris, uint8_t brow) {
    m.ellipsoid(c, vec3(0.92f, 1.f, 0.96f) * r, skin);
    m.ellipsoid(c + vec3(0, -0.45f, 0.12f) * r, vec3(0.70f, 0.62f, 0.76f) * r, skin);
    m.ellipsoid(c + vec3(0, -0.20f, 0.55f) * r, vec3(0.62f, 0.34f, 0.42f) * r, skin);                 // cheeks
    m.limb(c + vec3(0, 0.10f, 0.92f) * r, c + vec3(0, -0.24f, 1.14f) * r, 0.13f * r, 0.19f * r, skin);
    for (float sx : { -1.f, 1.f }) {
        m.ellipsoid(c + vec3(sx * 0.36f, 0.13f, 0.84f) * r, vec3(0.21f, 0.14f, 0.12f) * r, White);
        m.ellipsoid(c + vec3(sx * 0.36f, 0.13f, 0.92f) * r, vec3(0.105f, 0.115f, 0.07f) * r, iris);
        m.limb(c + vec3(sx * 0.16f, 0.33f, 0.90f) * r, c + vec3(sx * 0.58f, 0.36f, 0.74f) * r, 0.075f * r, 0.06f * r, brow);
        m.ellipsoid(c + vec3(sx * 0.93f, 0.0f, 0.0f) * r, vec3(0.13f, 0.26f, 0.20f) * r, skinDark);
    }
    m.limb(c + vec3(-0.24f, -0.52f, 0.92f) * r, c + vec3(0.24f, -0.52f, 0.92f) * r, 0.06f * r, 0.06f * r, skinDark);   // mouth
}
// A hand at the end of an arm that hangs down -y: palm, four fingers curled forward, a thumb.
void hand(VoxelModel& m, vec3 wrist, float r, uint8_t mat, uint8_t nail) {
    m.limb(wrist, wrist + vec3(0, -1.9f, 0.3f) * r, 0.9f * r, 1.0f * r, mat, vec3(1, 1, 0.75f));
    for (int i = 0; i < 4; ++i) {
        float x = (i - 1.5f) * 0.52f * r;
        vec3 k = wrist + vec3(x, -2.5f * r, 0.5f * r);
        m.limb(k, k + vec3(0, -0.9f, 0.5f) * r, 0.26f * r, 0.24f * r, mat);
        m.limb(k + vec3(0, -0.9f, 0.5f) * r, k + vec3(0, -1.3f, -0.1f) * r, 0.24f * r, 0.2f * r, nail);
    }
    m.limb(wrist + vec3(0.9f, -1.0f, 0.4f) * r, wrist + vec3(1.2f, -2.0f, 1.0f) * r, 0.3f * r, 0.24f * r, mat);
}
// Broad darker patches in a hide or cloth, from smooth noise (not per-voxel speckle).
void mottle(VoxelModel& m, uint8_t a, uint8_t b, float scale, float above, float salt) {
    m.paintAt([=](vec3 p, uint8_t c) -> uint8_t {
        if (c != a) return c;
        vec3 q = p * scale + vec3(salt * 17.3f, salt * 5.1f, salt * 9.7f);
        return noise::fbm3(q.x, q.y, q.z, 3) > above ? b : c;
    });
}
struct ResGuard { int keep; ResGuard(int r) : keep(VoxelModel::buildRes) { VoxelModel::buildRes = r; } ~ResGuard() { VoxelModel::buildRes = keep; } };

// The wizard: long robe with gold trim and stars, wide sleeves, a white beard, a tall bent hat.
void wizardSculpt(Renderer& r, ActorDef& d) {
    ResGuard guard(4);
    auto stars = [](VoxelModel& m, uint8_t on, uint32_t seed) {
        m.paintAt([=](vec3 p, uint8_t c) -> uint8_t {
            if (c != on) return c;
            ivec3 cell = ivec3(floor(p / 4.5f)); vec3 f = p - (vec3(cell) + 0.5f) * 4.5f;
            return (noise::hash3i(cell.x, cell.y, cell.z, seed) % 4) == 0 && dot(f, f) < 0.9f ? (uint8_t)Gold : c;
        });
    };
    VoxelModel leg(11, 35, 13, vec3(5.5f, 35, 5.5f));
    leg.limb(vec3(5.5f, 33, 5.5f), vec3(5.5f, 7, 5.5f), 3.6f, 3.0f, ClothPurpleDark);
    leg.limb(vec3(5.5f, 8, 5.5f), vec3(5.5f, 3, 5.3f), 2.9f, 2.7f, Leather);
    leg.limb(vec3(5.5f, 2.3f, 5.0f), vec3(5.5f, 1.8f, 10.8f), 2.7f, 1.9f, Leather, vec3(1, 0.8f, 1));
    leg.ellipsoid(vec3(5.5f, 2.6f, 11.6f), vec3(1.2f, 1.5f, 1.2f), LeatherDark);          // turned-up toe
    leg.paintAt([](vec3 p, uint8_t c) -> uint8_t { return p.y < 0.5f ? (uint8_t)LeatherDark : (c == Leather && p.y > 7.0f ? (uint8_t)Gold : c); });

    const float P = 34, HEM = P - 31;                                                                   // the robe falls to the ankle
    VoxelModel torso(28, 66, 24, vec3(14, P, 12));
    const vec3 flat(1, 1, 0.8f);
    torso.limb(vec3(14, HEM, 12), vec3(14, P + 7, 12), 11.2f, 7.0f, ClothPurple, flat);                 // skirt of the robe
    torso.limb(vec3(14, P + 6, 12), vec3(14, P + 14, 12), 7.0f, 7.6f, ClothPurple, vec3(1, 1, 0.72f));
    torso.ellipsoid(vec3(14, P + 18, 12), vec3(9.0f, 7.0f, 5.9f), ClothPurple);
    torso.limb(vec3(6.6f, P + 22.2f, 12), vec3(21.4f, P + 22.2f, 12), 3.5f, 3.5f, ClothPurple);
    torso.limb(vec3(14, P + 23, 12), vec3(14, P + 27, 12.3f), 3.4f, 2.6f, Skin);                        // neck
    torso.paintAt([=](vec3 p, uint8_t c) -> uint8_t {
        if (c != ClothPurple) return c;
        const float ax = std::abs(p.x - 14), e = length(vec2(p.x - 14, (p.z - 12) / 0.8f));
        if (p.y < P + 2 && e < 10.0f - (p.y - HEM) * 0.105f) return 0;                                  // open below
        if (p.y < HEM + 1.0f) return Gold;                                                             // hem
        if (p.z > 12 && ax < 1.0f) return Gold;                                                        // trim down the front
        if (p.y > P + 4.6f && p.y < P + 7.2f) return Leather;                                          // belt
        if (p.y > P + 22.6f && e < 5.0f) return Gold;                                                  // collar
        float fold = std::sin(std::atan2(p.z - 12, p.x - 14) * 9.f + p.y * 0.12f);
        return p.y < P + 4 && fold > 0.55f ? (uint8_t)ClothPurpleDark : c;                             // folds of the skirt
    });
    stars(torso, ClothPurple, 11);
    torso.ellipsoid(vec3(14, P + 6, 12 + 6.0f), vec3(1.6f, 1.5f, 0.9f), Gold);
    torso.limb(vec3(19.5f, P + 5.5f, 16.5f), vec3(20.5f, P + 0.5f, 16.8f), 1.7f, 2.0f, LeatherDark);    // pouch
    torso.limb(vec3(8.6f, P + 5, 17.0f), vec3(8.2f, P + 1, 17.4f), 0.9f, 0.9f, Linen);                  // scroll
    torso.ellipsoid(vec3(8.6f, P + 5.2f, 17.0f), vec3(1.1f, 0.5f, 1.1f), ClothRed);

    VoxelModel head(18, 42, 20, vec3(9, 9, 9));
    const vec3 hc(9, 15.6f, 9.4f);
    head.ellipsoid(hc + vec3(0, 0.4f, -1.6f), vec3(5.9f, 5.8f, 5.4f), White);                           // hair
    humanFace(head, hc, 5.4f, Skin, SkinDark, ClothBlue, White);
    head.limb(hc + vec3(0, -3.6f, 4.4f), vec3(9, 3.5f, 13.4f), 3.3f, 0.7f, White, vec3(1, 1, 0.62f));   // beard
    head.limb(hc + vec3(-2.6f, -3.4f, 3.4f), hc + vec3(-3.4f, -7.0f, 3.2f), 1.5f, 0.5f, White); head.limb(hc + vec3(2.6f, -3.4f, 3.4f), hc + vec3(3.4f, -7.0f, 3.2f), 1.5f, 0.5f, White);
    head.limb(hc + vec3(-0.4f, -1.9f, 5.6f), hc + vec3(-3.0f, -3.0f, 5.0f), 0.8f, 0.4f, White); head.limb(hc + vec3(0.4f, -1.9f, 5.6f), hc + vec3(3.0f, -3.0f, 5.0f), 0.8f, 0.4f, White);   // moustache
    head.paintAt([](vec3 p, uint8_t c) -> uint8_t { return c == White && p.y < 14 && std::sin(p.x * 3.3f + p.y * 0.4f) > 0.72f ? (uint8_t)Linen : c; });
    head.ellipsoid(vec3(9, 21.4f, 9), vec3(8.7f, 1.1f, 8.7f), ClothPurpleDark);                         // brim
    head.limb(vec3(9, 21.6f, 9), vec3(9.6f, 30, 8.0f), 5.4f, 2.6f, ClothPurple);
    head.limb(vec3(9.6f, 30, 8.0f), vec3(11.6f, 37.5f, 5.0f), 2.6f, 0.5f, ClothPurple);                 // the bent tip
    head.paintAt([](vec3 p, uint8_t c) -> uint8_t { return c == ClothPurple && p.y > 22.0f && p.y < 23.8f ? (uint8_t)Gold : c; });
    stars(head, ClothPurple, 23);

    VoxelModel arm(11, 35, 11, vec3(5.5f, 29, 5.5f));
    arm.ellipsoid(vec3(5.5f, 28.6f, 5.5f), vec3(3.8f, 3.6f, 3.8f), ClothPurple);
    arm.limb(vec3(5.5f, 27, 5.5f), vec3(5.5f, 7.5f, 5.5f), 3.0f, 4.2f, ClothPurple);                    // the sleeve widens to the cuff
    arm.paintAt([](vec3 p, uint8_t c) -> uint8_t {
        if (c != ClothPurple) return c;
        if (p.y < 5.2f) return length(vec2(p.x - 5.5f, p.z - 5.5f)) < 3.0f ? (uint8_t)0 : (uint8_t)ClothPurpleDark;   // hollow cuff
        if (p.y < 6.6f) return Gold;
        return std::sin(p.y * 0.9f + p.x) > 0.8f ? (uint8_t)ClothPurpleDark : c;
    });
    stars(arm, ClothPurple, 31);
    arm.limb(vec3(5.5f, 9, 5.5f), vec3(5.5f, 4.4f, 5.5f), 2.0f, 1.8f, Skin);
    hand(arm, vec3(5.5f, 5.2f, 5.5f), 1.7f, Skin, SkinDark);
    d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh());
}

// The thief: slight, in a leather jerkin over green, high boots, red hair tied back under a headband.
void thiefSculpt(Renderer& r, ActorDef& d) {
    ResGuard guard(4);
    VoxelModel leg(9, 35, 12, vec3(4.5f, 34, 4.5f));
    leg.limb(vec3(4.5f, 32.2f, 4.5f), vec3(4.5f, 18, 4.7f), 3.3f, 2.5f, ClothGreen);
    leg.limb(vec3(4.5f, 18.5f, 4.7f), vec3(4.5f, 4, 4.3f), 2.7f, 2.0f, Leather);                       // high boot
    leg.ellipsoid(vec3(4.5f, 13, 3.6f), vec3(2.2f, 3.6f, 2.2f), Leather);
    leg.limb(vec3(4.5f, 2.0f, 4.0f), vec3(4.5f, 1.5f, 9.4f), 2.2f, 1.6f, Leather, vec3(1, 0.8f, 1));
    leg.paintAt([](vec3 p, uint8_t c) -> uint8_t {
        if (p.y < 0.5f) return LeatherDark;
        if (c == Leather && p.y > 17.2f) return LeatherDark;                                           // cuff
        if (c == Leather && p.z > 5.2f && std::abs(p.x - 4.5f) < 0.5f && p.y > 5) return LeatherDark;   // lacing
        return c;
    });
    mottle(leg, ClothGreen, ClothGreenDark, 0.5f, 0.15f, 1);

    const float P = 6;
    VoxelModel torso(22, 36, 16, vec3(11, P, 8));
    torso.ellipsoid(vec3(11, P + 1.5f, 8), vec3(6.4f, 4.6f, 4.9f), ClothGreen);                         // hips
    torso.limb(vec3(11, P + 3, 8), vec3(11, P + 11, 8), 5.2f, 4.7f, Leather, vec3(1, 1, 0.78f));        // waist
    torso.ellipsoid(vec3(11, P + 15.5f, 8.5f), vec3(6.6f, 5.6f, 4.9f), Leather);                        // chest
    torso.limb(vec3(4.6f, P + 19.4f, 8), vec3(17.4f, P + 19.4f, 8), 2.8f, 2.8f, Leather);
    torso.limb(vec3(11, P + 20, 8), vec3(11, P + 24.6f, 8.3f), 2.5f, 2.1f, Skin);
    torso.limb(vec3(11, P + 20.6f, 8), vec3(11, P + 22.4f, 8.2f), 3.6f, 3.2f, ClothGreen);              // scarf
    torso.paintAt([=](vec3 p, uint8_t c) -> uint8_t {
        if (c != Leather) return c;
        const float ax = std::abs(p.x - 11);
        if (p.y > P + 3.0f && p.y < P + 5.0f) return LeatherDark;                                      // belt
        if (p.z > 8 && ax < 0.5f) return LeatherDark;                                                  // front seam
        if (p.z > 8 && ax < 2.2f && std::fmod(p.y, 2.4f) < 0.5f && p.y > P + 6) return LeatherDark;     // lacing
        return c;
    });
    torso.ellipsoid(vec3(11, P + 4, 12.3f), vec3(1.3f, 1.2f, 0.7f), Brass);
    torso.limb(vec3(5.2f, P + 19, 12.4f), vec3(16.4f, P + 5, 12.6f), 0.7f, 0.7f, LeatherDark);          // baldric
    torso.limb(vec3(5.2f, P + 19, 3.4f), vec3(16.4f, P + 5, 3.6f), 0.7f, 0.7f, LeatherDark);
    torso.limb(vec3(13.5f, P + 21, 2.2f), vec3(8.5f, P + 5, 2.6f), 1.7f, 1.6f, Leather);                // quiver on the back
    for (float x : { 12.8f, 13.6f, 14.4f }) torso.limb(vec3(x, P + 21, 2.2f), vec3(x + 0.6f, P + 25, 2.0f), 0.3f, 0.6f, ArrowFletch);
    torso.limb(vec3(16.2f, P + 3.5f, 9.5f), vec3(17.6f, P - 2.5f, 9.0f), 1.5f, 1.7f, LeatherDark);      // pouch

    VoxelModel head(14, 20, 22, vec3(7, 0, 13));
    const vec3 hc(7, 8.2f, 13);
    head.ellipsoid(hc + vec3(0, 0.7f, -1.2f), vec3(5.5f, 5.4f, 5.6f), HairRed);                         // hair
    head.limb(vec3(7, -0.5f, 13), vec3(7, 5, 13.2f), 2.4f, 2.3f, Skin);                                 // neck, down into the scarf
    humanFace(head, hc, 4.9f, Skin, SkinDark, ClothGreen, HairRedDark);
    head.limb(hc + vec3(-3.9f, 2.6f, 2.6f), hc + vec3(-4.6f, -2.5f, 1.4f), 1.3f, 0.8f, HairRed); head.limb(hc + vec3(3.9f, 2.6f, 2.6f), hc + vec3(4.6f, -2.5f, 1.4f), 1.3f, 0.8f, HairRed);   // locks by the cheeks
    head.limb(hc + vec3(0, 2.0f, -5.0f), hc + vec3(0, -1.0f, -8.6f), 2.0f, 1.5f, HairRed);              // ponytail
    head.limb(hc + vec3(0, -1.0f, -8.6f), hc + vec3(0, -6.6f, -9.2f), 1.5f, 0.5f, HairRedDark);
    head.paintAt([=](vec3 p, uint8_t c) -> uint8_t {
        if (c == HairRed && p.y > hc.y + 2.4f && p.y < hc.y + 3.6f && p.z > hc.z - 5.2f) return ClothGreen;   // headband
        return c == HairRed && std::sin(p.x * 2.6f + p.z * 0.9f) > 0.7f ? (uint8_t)HairRedDark : c;
    });
    head.ellipsoid(hc + vec3(0, 2.2f, -5.4f), vec3(1.0f, 1.0f, 1.0f), ClothGreenDark);                  // tie

    VoxelModel arm(9, 33, 9, vec3(4.5f, 28, 4.5f));
    arm.ellipsoid(vec3(4.5f, 27.8f, 4.5f), vec3(2.9f, 2.8f, 2.9f), Leather);                            // shoulder cap
    arm.limb(vec3(4.5f, 26.5f, 4.5f), vec3(4.5f, 15, 4.4f), 2.2f, 1.8f, ClothGreen);
    arm.limb(vec3(4.5f, 14.5f, 4.4f), vec3(4.5f, 5, 4.7f), 1.9f, 1.5f, ClothGreen);
    arm.limb(vec3(4.5f, 11.5f, 4.5f), vec3(4.5f, 5.4f, 4.7f), 2.1f, 1.8f, Leather);                     // bracer
    arm.paintAt([](vec3 p, uint8_t c) -> uint8_t { return c == Leather && p.y < 12 && std::fmod(p.y, 1.7f) < 0.45f ? (uint8_t)LeatherDark : c; });
    mottle(arm, ClothGreen, ClothGreenDark, 0.5f, 0.15f, 2);
    hand(arm, vec3(4.5f, 5.2f, 4.7f), 1.4f, Skin, SkinDark);
    d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh());
}

// The troll: a hunched hill of mossy hide, arms to its knees, small red eyes under a brow, tusks.
void trollSculpt(Renderer& r, ActorDef& d) {
    ResGuard guard(2);                                     // big enough that 1.25 cm is fine
    VoxelModel leg(18, 45, 24, vec3(9, 43, 9));
    leg.limb(vec3(9, 40, 9), vec3(9.5f, 23, 10.5f), 7.4f, 5.8f, TrollSkin);
    leg.ellipsoid(vec3(9.5f, 22, 11.2f), vec3(5.6f, 4.6f, 5.6f), TrollDark);
    leg.limb(vec3(9.5f, 21, 10.5f), vec3(9, 6, 8.6f), 5.6f, 4.8f, TrollSkin);
    leg.limb(vec3(9, 3.2f, 8), vec3(9, 2.6f, 18.5f), 5.4f, 4.6f, TrollSkin, vec3(1.15f, 0.7f, 1));      // foot
    for (float x : { 5.0f, 9.0f, 13.0f }) leg.limb(vec3(x, 2.0f, 21.2f), vec3(x, 0.8f, 23.4f), 1.5f, 0.5f, White);
    const float P = 6;
    VoxelModel torso(48, 58, 34, vec3(24, P, 16));
    torso.ellipsoid(vec3(24, P + 13, 18.5f), vec3(16.5f, 14.5f, 13.0f), TrollSkin);                    // belly
    torso.ellipsoid(vec3(24, P + 30, 15.0f), vec3(19.5f, 12.5f, 12.5f), TrollSkin);                    // chest
    torso.ellipsoid(vec3(24, P + 36, 9.5f), vec3(15.0f, 9.5f, 8.5f), TrollDark);                       // hump
    torso.limb(vec3(24, P + 41, 14), vec3(5.5f, P + 36.5f, 14), 8.0f, 6.6f, TrollSkin); torso.limb(vec3(24, P + 41, 14), vec3(42.5f, P + 36.5f, 14), 8.0f, 6.6f, TrollSkin);
    torso.limb(vec3(24, P + 40, 16), vec3(24, P + 49, 19), 7.4f, 6.2f, TrollSkin);
    torso.limb(vec3(24, P - 5, 16.5f), vec3(24, P + 4, 17), 15.0f, 14.6f, Leather, vec3(1, 1, 0.82f));  // hide kilt
    torso.paintAt([=](vec3 p, uint8_t c) -> uint8_t {
        if (c != Leather) return c;
        if (length(vec2(p.x - 24, (p.z - 16.8f) / 0.82f)) < 13.4f && p.y < P + 2.5f) return 0;
        if (p.y < P - 3.6f + 1.4f * std::sin(std::atan2(p.z - 16.8f, p.x - 24) * 8.f)) return 0;
        return p.y > P + 2.6f ? (uint8_t)LeatherDark : (std::fmod(p.x + p.z * 0.6f, 4.f) < 0.6f ? (uint8_t)LeatherDark : c);
    });
    for (float a = -2.2f; a <= 2.21f; a += 0.55f) torso.ellipsoid(vec3(24 + 15.2f * std::sin(a), P + 3.5f, 16.8f + 12.4f * std::cos(a)), vec3(1.4f), Iron);
    torso.ellipsoid(vec3(24, P + 13, 31.0f), vec3(1.6f, 1.2f, 0.8f), TrollDark);                       // navel
    for (float sx : { -1.f, 1.f }) {                                                                   // skulls hung from the belt, as on the older troll
        const vec3 c(24 + sx * 8.5f, P + 0.5f, 28.4f);
        torso.ellipsoid(c, vec3(2.6f, 2.8f, 2.4f), Bone);
        torso.ellipsoid(c + vec3(-1.0f, 0.5f, 2.1f), vec3(0.7f, 0.8f, 0.5f), Black); torso.ellipsoid(c + vec3(1.0f, 0.5f, 2.1f), vec3(0.7f, 0.8f, 0.5f), Black);
        torso.ellipsoid(c + vec3(0, -1.9f, 1.4f), vec3(1.5f, 0.9f, 1.2f), BoneDark);
        torso.limb(c + vec3(0, 2.6f, 0), c + vec3(0, 4.4f, -0.6f), 0.5f, 0.5f, Rope);
    }
    torso.paintAt([=](vec3 p, uint8_t c) -> uint8_t {                                                  // old scars across chest and belly
        if (c != TrollSkin || p.z < 16) return c;
        const float s1 = std::abs((p.y - (P + 31)) - (p.x - 24) * 0.55f), s2 = std::abs((p.y - (P + 16)) + (p.x - 30) * 0.8f);
        if ((s1 < 0.55f && std::abs(p.x - 24) < 9) || (s2 < 0.5f && std::abs(p.x - 30) < 5)) return SkinPale;
        return c;
    });
    VoxelModel head(26, 24, 26, vec3(13, 0, 12));
    head.ellipsoid(vec3(13, 10.5f, 11.5f), vec3(9.6f, 9.0f, 9.6f), TrollSkin);
    head.ellipsoid(vec3(13, 6.0f, 15.5f), vec3(8.6f, 5.4f, 7.6f), TrollSkin);                          // jaw
    head.ellipsoid(vec3(13, 13.6f, 18.6f), vec3(8.0f, 2.3f, 3.2f), TrollDark);                         // brow
    head.limb(vec3(13, 11.5f, 20.2f), vec3(13, 7.8f, 23.6f), 2.6f, 2.9f, TrollDark);                   // nose
    for (float sx : { -1.f, 1.f }) {
        head.ellipsoid(vec3(13 + sx * 4.2f, 11.3f, 19.9f), vec3(1.6f, 1.1f, 1.0f), EyeRed);
        head.ellipsoid(vec3(13 + sx * 4.2f, 11.3f, 20.7f), vec3(0.6f, 0.7f, 0.4f), Black);
        head.limb(vec3(13 + sx * 5.4f, 4.6f, 20.6f), vec3(13 + sx * 6.2f, 10.2f, 22.0f), 1.3f, 0.4f, White);          // tusks
        head.limb(vec3(13 + sx * 9.0f, 11, 10), vec3(13 + sx * 12.2f, 13.5f, 8.5f), 2.2f, 0.8f, TrollDark);           // ears
        head.limb(vec3(13 + sx * 6.0f, 17.5f, 11), vec3(13 + sx * 8.4f, 23, 12.5f), 1.9f, 0.5f, Bone);                // horns
    }
    head.paintAt([](vec3 p, uint8_t c) -> uint8_t {
        const float ax = std::abs(p.x - 13);
        if (c == TrollSkin && p.z > 19.0f && p.y > 4.2f && p.y < 5.8f + ax * 0.12f && ax < 6.2f) return Black;         // mouth
        return c;
    });
    for (float x = 8.4f; x <= 17.61f; x += 1.84f) head.ellipsoid(vec3(x, 5.8f, 22.6f - std::abs(x - 13) * 0.25f), vec3(0.75f, 1.0f, 0.6f), White);
    VoxelModel arm(16, 63, 16, vec3(8, 56, 8));
    arm.ellipsoid(vec3(8, 55.5f, 8), vec3(7.2f, 6.8f, 7.2f), TrollSkin);
    arm.limb(vec3(8, 53, 8), vec3(8, 32, 7.6f), 5.8f, 4.6f, TrollSkin);
    arm.ellipsoid(vec3(8, 31, 7.0f), vec3(4.8f, 4.4f, 5.0f), TrollDark);
    arm.limb(vec3(8, 30, 7.6f), vec3(8, 11, 8.4f), 4.8f, 5.8f, TrollSkin);                             // forearm, thicker at the wrist
    arm.limb(vec3(8, 17, 8.2f), vec3(8, 12, 8.4f), 6.1f, 6.3f, Leather);
    for (float a = 0; a < 6.28f; a += 0.785f) arm.ellipsoid(vec3(8 + 6.3f * std::sin(a), 14.5f, 8.3f + 6.3f * std::cos(a)), vec3(1.1f), Iron);
    hand(arm, vec3(8, 10.5f, 8.4f), 3.6f, TrollSkin, TrollDark);
    int salt = 0;
    for (VoxelModel* m : { &leg, &torso, &head, &arm }) { ++salt; mottle(*m, TrollSkin, TrollDark, 0.12f, 0.22f, (float)salt); mottle(*m, TrollSkin, Lichen, 0.3f, 0.42f, salt + 9.f); }
    d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh());
}

// ---- sculpted figures (painted renderer) ----------------------------------------------------------------
// The painted renderer draws models as smooth surfaces, so these are built from rounded limbs and ellipsoids
// at 0.625 cm instead of boxes: tapered arms and legs, plates that curve, joints whose ball ends sit inside
// the neighbouring part so no gap opens when they turn. Sizes, pivots and colours are the box models' own.
void knightSculpt(Renderer& r, ActorDef& d, bool priest = false) {
    const int keep = VoxelModel::buildRes; VoxelModel::buildRes = 4;
    auto band = [](VoxelModel& m, float y0, float y1, uint8_t from, uint8_t to) { m.paintAt([=](vec3 p, uint8_t c) -> uint8_t { return c == from && p.y >= y0 && p.y < y1 ? to : c; }); };

    // leg: hip ball at the pivot, mail thigh under a curved cuisse, knee cop, greave, sabaton
    VoxelModel leg(11, 37, 15, vec3(5.5f, 35, 5.5f));
    leg.limb(vec3(5.5f, 32.6f, 5.5f), vec3(5.5f, 19, 5.5f), 4.3f, 3.5f, Chain);
    leg.ellipsoid(vec3(5.5f, 26.5f, 6.4f), vec3(3.9f, 6.6f, 3.6f), Steel);
    leg.ellipsoid(vec3(5.5f, 26.5f, 8.2f), vec3(0.7f, 6.0f, 2.0f), SteelLight);          // ridge down the cuisse
    leg.limb(vec3(5.5f, 15.5f, 5.5f), vec3(5.5f, 5.2f, 5.5f), 3.7f, 2.9f, Steel);
    leg.ellipsoid(vec3(5.5f, 12.f, 4.3f), vec3(3.1f, 4.6f, 3.0f), SteelDark);            // calf
    band(leg, 14.6f, 15.5f, Steel, Gold); band(leg, 5.0f, 5.9f, Steel, Gold);
    leg.ellipsoid(vec3(5.5f, 17.6f, 6.3f), vec3(3.8f, 3.0f, 3.9f), Steel);               // knee cop
    leg.ellipsoid(vec3(5.5f, 17.6f, 10.0f), vec3(1.0f, 1.0f, 0.8f), Gold);
    leg.ellipsoid(vec3(1.9f, 17.6f, 5.6f), vec3(1.0f, 2.0f, 2.4f), SteelLight); leg.ellipsoid(vec3(9.1f, 17.6f, 5.6f), vec3(1.0f, 2.0f, 2.4f), SteelLight);   // wings
    leg.limb(vec3(5.5f, 3.6f, 4.8f), vec3(5.5f, 2.2f, 5.2f), 3.0f, 3.1f, Steel);         // ankle and heel
    leg.limb(vec3(5.5f, 2.3f, 5.5f), vec3(5.5f, 1.7f, 11.6f), 3.0f, 2.0f, Steel, vec3(1, 0.8f, 1));   // sabaton
    leg.paintAt([](vec3 p, uint8_t c) -> uint8_t {
        if (p.y < 0.5f) return LeatherDark;                                               // sole
        if (c == Steel && p.y < 3.6f && p.z > 7.f && std::fmod(p.z, 1.5f) < 0.35f) return SteelDark;   // lames across the foot
        if (c == Steel && p.y > 20.5f && p.y < 32.f && std::fmod(p.y, 3.4f) < 0.4f) return SteelDark;  // lames of the cuisse
        return c;
    });

    // torso: mail skirt over the hips, fauld, a breastplate that swells at the chest, yoke, gorget
    const float P = 12;                                    // the pivot (hip line) in this grid
    VoxelModel torso(26, 44, 22, vec3(13, P, 11));
    const vec3 flat(1, 1, 0.7f);
    torso.limb(vec3(13, P - 6.5f, 11), vec3(13, P + 5, 11), 8.6f, 7.2f, Chain, flat);
    torso.paintAt([=](vec3 p, uint8_t c) -> uint8_t {                                     // the skirt is open below, with a scalloped hem
        float e = length(vec2(p.x - 13, (p.z - 11) / 0.7f));
        if (p.y < P + 1.5f && e < 7.6f - (P + 1.5f - p.y) * 0.05f) return 0;
        if (p.y < P - 6.0f + 0.35f * std::cos(std::atan2(p.z - 11, p.x - 13) * 12.f)) return 0;
        return c;
    });
    torso.limb(vec3(13, P + 3.5f, 11), vec3(13, P + 12, 11), 7.3f, 7.9f, Steel, flat);
    torso.ellipsoid(vec3(13, P + 17.5f, 11.4f), vec3(9.9f, 8.2f, 6.9f), Steel);
    torso.limb(vec3(7.0f, P + 21.6f, 11), vec3(19.0f, P + 21.6f, 11), 4.2f, 4.2f, Steel, vec3(1, 0.9f, 1.15f));
    torso.limb(vec3(13, P + 23.5f, 11), vec3(13, P + 27.2f, 11), 4.2f, 3.4f, Steel);
    torso.paintAt([=](vec3 p, uint8_t c) -> uint8_t {
        const float ax = std::abs(p.x - 13);
        if (c == Steel && p.y > P + 26.2f) return Gold;                                   // gorget rim
        if (c == Steel && p.y > P + 4.5f && p.y < P + 7.5f) return Leather;               // belt
        if (c == Steel && p.z > 11 && ax < 4.3f && p.y > P + 2.5f && p.y < P + 22.5f) {  // tabard on the breastplate
            if (ax > 3.5f) return Gold;
            if ((ax < 0.8f && p.y > P + 11 && p.y < P + 20.5f) || (std::abs(p.y - (P + 17)) < 0.8f && ax < 2.7f)) return Gold;
            return ClothRed;
        }
        if (c == Chain && p.z > 11 && ax < 4.3f && p.y > P - 4.5f) return ax > 3.5f || p.y < P - 3.7f ? Gold : ClothRed;   // and hanging below the belt
        if (c == Steel && p.y > P + 8 && p.y < P + 12 && std::fmod(p.y, 1.7f) < 0.35f) return SteelDark;   // fauld lames
        if (c == Steel && p.z > 11 && ax > 5.5f && ax < 7.6f && p.y > P + 14 && p.y < P + 21 && std::abs(ax - 6.5f) < 0.45f) return SteelLight;   // flutes
        return c;
    });
    torso.ellipsoid(vec3(13, P + 6, 11 + 5.6f), vec3(1.7f, 1.5f, 0.9f), Gold); torso.ellipsoid(vec3(13, P + 6, 11 + 6.2f), vec3(0.8f, 0.7f, 0.5f), Steel);   // buckle
    for (float sx : { -1.f, 1.f }) { torso.ellipsoid(vec3(13 + sx * 5.2f, P + 23.4f, 15.2f), vec3(1.0f), Gold); }     // cape clasps
    for (float a = -2.4f; a <= 2.41f; a += 0.8f) torso.ellipsoid(vec3(13 + 7.4f * std::sin(a), P + 6, 11 + 5.2f * std::cos(a)), vec3(0.55f), SteelLight);   // belt studs
    // the cape: a sheet from the shoulders to the knee that swells in folds
    for (int fy = 0; fy < torso.fdim.y; ++fy) for (int fx = 0; fx < torso.fdim.x; ++fx) {
        vec2 q = vec2(fx + 0.5f, fy + 0.5f) / 4.f;
        float down = (P + 24.f) - q.y;                                                    // cells below the shoulders
        if (down < 0 || q.y < 1.2f) continue;
        float half = 9.4f + down * 0.05f, ax = q.x - 13;
        if (std::abs(ax) > half) continue;
        if (q.y < 2.2f + 0.5f * std::sin(q.x * 2.3f)) continue;                           // uneven hem
        float fold = std::sin(ax * 1.15f + down * 0.05f) * std::min(down * 0.09f, 1.1f);
        float zc = 11 - 5.6f - std::min(down, 6.f) * 0.22f - down * 0.04f + fold * 0.8f + (1 - std::cos(ax / half * 1.5708f)) * (3.4f * std::max(0.f, 1 - down * 0.07f) + 1.0f);
        uint8_t c = q.y < 3.1f + 0.5f * std::sin(q.x * 2.3f) ? Gold : (fold < -0.25f ? ClothBlueDark : ClothBlue);
        for (int k = -3; k <= 2; ++k) torso.setFine(fx, fy, (int)std::floor(zc * 4.f) + k, c);
    }
    torso.limb(vec3(22.0f, P + 6.5f, 12), vec3(23.2f, P - 9, 7.5f), 1.25f, 1.0f, LeatherDark);        // scabbard
    torso.ellipsoid(vec3(22.0f, P + 6.3f, 12), vec3(1.5f), Gold); torso.ellipsoid(vec3(23.2f, P - 9, 7.5f), vec3(1.2f), Gold);
    if (!priest) {
        // the knight's own gear, as on the older model: a quartered shield slung over the cape, and a quiver at the right hip
        torso.ellipsoid(vec3(13, P + 13, 1.5f), vec3(6.0f, 7.4f, 0.9f), White);
        torso.paintAt([=](vec3 p, uint8_t c) -> uint8_t {
            if (c != White) return c;
            const float e = length(vec2((p.x - 13) / 6.0f, (p.y - (P + 13)) / 7.4f));
            if (e > 0.86f) return Gold;                                                     // rim
            return (p.x < 13) != (p.y < P + 13) ? (uint8_t)ClothBlue : (uint8_t)White;
        });
        torso.ellipsoid(vec3(13, P + 13, 0.7f), vec3(1.3f, 1.3f, 0.7f), Gold);             // boss
        torso.limb(vec3(4.2f, P + 7.5f, 10.5f), vec3(2.8f, P - 7, 7.5f), 1.5f, 1.3f, Leather);
        torso.ellipsoid(vec3(4.2f, P + 7.5f, 10.5f), vec3(1.7f, 0.8f, 1.7f), LeatherDark);
        for (vec2 o : { vec2(-0.6f, 0.3f), vec2(0.5f, -0.4f), vec2(0.2f, 0.7f) })
            torso.limb(vec3(4.2f + o.x, P + 8.2f, 10.5f + o.y), vec3(4.4f + o.x, P + 11.2f, 10.8f + o.y), 0.3f, 0.6f, ArrowFletch);
    }

    // head: a great helm with a pointed crown, eye slit, breaths, mail aventail and a plume
    VoxelModel head(14, 26, 16, vec3(7, 0, 7.5f));
    head.limb(vec3(7, 0.2f, 7.5f), vec3(7, 3.4f, 7.5f), 5.6f, 4.7f, Chain);
    head.ellipsoid(vec3(7, 8.2f, 7.5f), vec3(5.9f, 6.3f, 6.3f), Steel);
    head.ellipsoid(vec3(7, 11.6f, 7.2f), vec3(4.7f, 4.9f, 5.1f), Steel);
    head.limb(vec3(7, 5.f, 13.4f), vec3(7, 10.4f, 13.2f), 0.7f, 0.6f, SteelLight);                    // nasal
    head.paintAt([](vec3 p, uint8_t c) -> uint8_t {
        const float ax = std::abs(p.x - 7);
        if (c != Steel) return c;
        if (p.z > 10.2f && p.y > 7.7f && p.y < 8.9f && ax > 0.7f && ax < 4.6f) return p.z > 12.6f - ax * ax * 0.07f - 0.6f ? (uint8_t)0 : (uint8_t)Black;   // eye slit, cut in
        if (p.z > 10.5f && p.y > 3.6f && p.y < 6.6f && ax > 1.2f && std::fmod(ax, 1.3f) < 0.5f && std::fmod(p.y, 1.4f) < 0.6f) return Black;                // breaths
        if (p.y > 10.0f && p.y < 10.9f) return Gold;                                                  // brow band
        if (p.y < 3.6f) return SteelDark;
        return c;
    });
    for (float t = 0; t <= 1.001f; t += 0.06f) {                                                      // plume: over the crown and down the back
        float a = t * 2.6f - 0.35f;
        vec3 c(7, 14.2f + 4.2f * std::sin(a) - (t > 0.6f ? (t - 0.6f) * 16.f : 0.f), 9.5f - 8.6f * t - (t > 0.6f ? (t - 0.6f) * 2.f : 0.f));
        head.ellipsoid(c, vec3(1.0f, 2.3f - t, 1.6f), (int)(t * 16.f) % 3 == 0 ? ClothRedDark : ClothRed);
    }
    head.ellipsoid(vec3(7, 15.4f, 8.6f), vec3(1.2f, 1.4f, 1.2f), Gold);                               // crest holder

    // arm: pauldron over the shoulder ball, mail sleeve, elbow cop, vambrace, gauntlet
    VoxelModel arm(11, 35, 11, vec3(5.5f, 29, 5.5f));
    arm.limb(vec3(5.5f, 28, 5.5f), vec3(5.5f, 16.5f, 5.5f), 3.3f, 2.8f, Chain);
    arm.ellipsoid(vec3(5.5f, 29.4f, 5.5f), vec3(5.3f, 4.6f, 5.3f), Steel);
    arm.paintAt([](vec3 p, uint8_t c) -> uint8_t {
        if (c != Steel) return c;
        if (p.y < 26.2f) return Gold;                                                                 // pauldron rim
        return std::fmod(p.y, 1.8f) < 0.4f && p.y < 31.5f ? (uint8_t)SteelDark : c;
    });
    arm.ellipsoid(vec3(5.5f, 33.3f, 5.5f), vec3(1.0f, 1.2f, 1.0f), SteelLight);
    arm.limb(vec3(5.5f, 13.6f, 5.5f), vec3(5.5f, 5.2f, 5.5f), 3.1f, 2.4f, Steel);
    band(arm, 4.8f, 5.8f, Steel, Gold); band(arm, 12.6f, 13.4f, Steel, SteelDark);
    arm.ellipsoid(vec3(5.5f, 15.2f, 5.0f), vec3(3.4f, 2.7f, 3.6f), Steel);                           // elbow cop
    arm.ellipsoid(vec3(5.5f, 15.2f, 1.6f), vec3(1.2f, 1.2f, 0.8f), Gold);
    hand(arm, vec3(5.5f, 5.6f, 5.5f), 1.75f, LeatherDark, Steel);          // gauntlet: leather palm, plated fingers
    arm.ellipsoid(vec3(5.5f, 3.4f, 6.9f), vec3(2.1f, 1.7f, 1.0f), Steel);   // knuckle plate

    if (priest) {                                          // white and gold, a halo in place of the plume
        head.paintAt([](vec3, uint8_t c) -> uint8_t { return c == ClothRed || c == ClothRedDark ? (uint8_t)0 : c; });
        for (VoxelModel* m : { &leg, &torso, &head, &arm }) m->paintAt([](vec3, uint8_t c) -> uint8_t {
            return c == ClothRed || c == ClothBlue ? (uint8_t)Linen : c == ClothBlueDark ? (uint8_t)LinenDark : c;
        });
        for (float a = 0; a < 6.283f; a += 0.16f) head.ellipsoid(vec3(7 + 4.8f * std::cos(a), 18.4f, 7.5f + 4.8f * std::sin(a)), vec3(0.75f, 0.6f, 0.75f), HolyGlow);     // just over the crown
    }
    d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh());
    VoxelModel::buildRes = keep;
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

    // ---- second detail pass ----
    leg.box(0, 15, 3, 0, 18, 5, SteelLight); leg.box(8, 15, 3, 8, 18, 5, SteelLight);     // poleyn wings
    leg.set(2, 30, 8, Gold); leg.set(6, 30, 8, Gold); leg.set(2, 24, 8, Gold); leg.set(6, 24, 8, Gold);   // cuisse rivets
    leg.box(4, 2, 0, 4, 3, 0, Gold); leg.set(4, 1, 0, GoldDark);                          // spur
    leg.box(1, 33, 0, 7, 34, 0, Leather); leg.set(4, 33, 0, Gold);                        // arming strap
    leg.box(2, 0, 2, 6, 0, 9, Black);                                                    // sole
    leg.set(1, 9, 8, SteelLight); leg.set(7, 9, 8, SteelLight);
    torso = pad(torso, ivec3(0, 10, 0), ivec3(2, 0, 0));
    for (int y = 4; y <= 9; ++y) for (int x = 1; x <= 20; ++x) for (int z = 5; z <= 14; ++z) {     // mail skirt with a scalloped hem
        bool rim = x == 1 || x == 20 || z == 5 || z == 14;
        if (rim && !(y == 4 && (x + z) % 3 == 0)) torso.set(x, y, z, chain(x, y, z));
    }
    for (int y = 1; y <= 9; ++y) for (int x = 3; x <= 18; ++x) {                          // the cape hangs to the knee
        if (y <= 2 && ((x * 7 + y) % 5) == 0) continue;                                    // frayed hem
        torso.set(x, y, 3, (x % 4) == 1 ? ClothBlueDark : ClothBlue); torso.set(x, y, 4, ClothBlueDark);
    }
    for (int x = 3; x <= 18; ++x) { if (torso.get(x, 3, 3)) torso.set(x, 3, 3, Gold); torso.set(x, 12, 3, Gold); }
    for (int x = 5; x <= 16; x += 3) { torso.set(x, 5, 3, Gold); torso.set(x + 1, 6, 3, GoldDark); }    // embroidery
    for (int y = 14; y <= 31; ++y) {                                                      // heater shield slung on the back
        int half = y >= 20 ? 4 : (y - 14) * 4 / 6;
        for (int x = 6 - half; x <= 6 + half; ++x) {
            bool rim = x == 6 - half || x == 6 + half || y == 31 || y == 14;
            uint8_t c = rim ? Steel : ((x < 6) == (y < 24) ? ClothBlue : White);
            if (!rim && std::abs(x - 6) + std::abs(y - 24) <= 1) c = Gold;
            torso.set(x, y, 1, c); torso.set(x, y, 2, SteelDark);
        }
    }
    torso.box(5, 22, 0, 7, 26, 0, Gold); torso.set(6, 24, 0, Gem);                        // boss
    torso.box(21, 2, 9, 22, 16, 11, LeatherDark);                                         // scabbard on the left hip
    torso.box(21, 2, 9, 22, 3, 11, Gold); torso.box(21, 14, 9, 22, 16, 11, Gold); torso.set(22, 9, 10, Gold);
    torso.box(20, 14, 10, 20, 15, 12, Leather);
    torso.box(8, 13, 16, 13, 14, 16, Gold); torso.box(10, 12, 16, 11, 15, 16, GoldDark); torso.set(10, 13, 16, Steel);   // belt buckle
    for (int x = 2; x <= 19; x += 4) torso.set(x, 14, 15, SteelLight);                    // belt studs
    torso.box(9, 24, 16, 12, 24, 16, Gold); torso.box(10, 27, 16, 11, 30, 16, Gold);      // cross on the tabard, bolder
    head = pad(head, ivec3(0, 0, 0), ivec3(0, 5, 0));
    for (int z = 2; z <= 10; ++z) {                                                       // a fuller plume
        int top = 17 + (int)(3.5f * std::sin((z - 2) / 8.f * 3.14159f));
        for (int y = 17; y <= top; ++y) { head.set(6, y, z, (z + y) & 1 ? ClothRed : ClothRedDark); head.set(7, y, z, (z + y) & 1 ? ClothRedDark : ClothRed); }
    }
    head.box(6, 8, 0, 7, 15, 1, ClothRed); head.box(6, 8, 0, 7, 9, 0, ClothRedDark);
    for (int x = 3; x <= 10; x += 7) { head.set(x, 3, 10, Gold); head.set(x, 12, 9, Gold); head.set(x, 8, 4, SteelLight); }   // rivets
    head.box(4, 3, 13, 4, 4, 13, Black); head.box(9, 3, 13, 9, 4, 13, Black);             // breaths
    head.box(6, 14, 11, 7, 16, 12, Gold);                                                 // crest holder
    arm.box(4, 4, 0, 4, 10, 0, SteelLight); arm.box(4, 4, 8, 4, 6, 8, SteelLight);        // fluted vambrace
    arm.box(0, 14, 3, 0, 15, 5, SteelLight); arm.box(8, 14, 3, 8, 15, 5, SteelLight);     // couter wings
    arm.box(3, 21, 8, 5, 23, 8, Gold); arm.set(4, 22, 8, Steel);                          // rondel
    arm.box(1, 18, 0, 7, 18, 0, Leather); arm.set(4, 18, 0, Gold);                        // rerebrace strap
    for (int x = 2; x <= 6; x += 2) { arm.set(x, 2, 7, SteelDark); arm.set(x, 1, 7, Steel); }   // finger plates

    if (VoxelModel::sculpted) knightSculpt(r, d);
    else { d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh()); }
    d.weapon = r.addMesh((VoxelModel::sculpted ? makeSwordSculpt() : makeSword()).mesh()); d.offhand = r.addMesh((VoxelModel::sculpted ? makeBowSculpt() : makeBow()).mesh());
    d.hipX = 5 * V; d.legLen = 35 * V; d.shoulderX = 14.5f * V; d.shoulderY = 58 * V; d.neckY = 62 * V; d.armLen = 29 * V;
    d.radius = 0.3f; d.height = 1.85f; d.speed = 4.4f; d.maxHp = 100;
    d.meleeRange = 2.2f; d.meleeDamage = 34; d.attackTime = 0.42f; d.attackHit = 0.2f; d.attackCooldown = 0.05f;
    d.takePace();
    d.name = "KNIGHT";
    collectDebris(torso, d.debrisMats);
}


// The goblin: hunched, pot-bellied, long arms, a big head with wide ears, a hooked nose and a toothy grin.
void goblinSculpt(Renderer& r, ActorDef& d) {
    const int keep = VoxelModel::buildRes; VoxelModel::buildRes = 4;
    VoxelModel leg(9, 22, 12, vec3(4.5f, 20, 4.5f));
    leg.limb(vec3(4.5f, 18.6f, 4.5f), vec3(4.7f, 11, 5.4f), 2.9f, 2.2f, GoblinSkin);     // thigh, knee forward
    leg.ellipsoid(vec3(4.7f, 10.6f, 5.6f), vec3(2.2f, 2.0f, 2.3f), GoblinDark);          // knobbly knee
    leg.limb(vec3(4.7f, 10.4f, 5.4f), vec3(4.5f, 3.2f, 4.2f), 2.1f, 1.5f, GoblinSkin);
    leg.limb(vec3(4.5f, 4.6f, 4.2f), vec3(4.5f, 3.0f, 4.2f), 2.3f, 2.2f, Leather);       // wrapped ankle
    leg.limb(vec3(4.5f, 1.6f, 3.8f), vec3(4.5f, 1.3f, 9.2f), 2.1f, 1.8f, GoblinSkin, vec3(1.1f, 0.75f, 1));   // big flat foot
    for (float x : { 3.2f, 4.5f, 5.8f }) leg.ellipsoid(vec3(x, 0.9f, 10.6f), vec3(0.6f, 0.6f, 0.9f), Bone);  // claws
    leg.paintAt([](vec3 p, uint8_t c) -> uint8_t { return c == Leather && std::fmod(p.y * 2.f + p.x * 0.6f, 1.4f) < 0.5f ? (uint8_t)LeatherDark : c; });

    const float P = 6;
    VoxelModel torso(22, 28, 18, vec3(11, P, 8));
    torso.ellipsoid(vec3(11, P + 4.5f, 8.8f), vec3(6.6f, 6.2f, 6.0f), GoblinSkin);       // pot belly
    torso.ellipsoid(vec3(11, P + 11.5f, 7.4f), vec3(7.4f, 5.6f, 5.2f), GoblinSkin);      // chest and hunched shoulders
    torso.limb(vec3(4.2f, P + 14, 7.2f), vec3(17.8f, P + 14, 7.2f), 2.6f, 2.6f, GoblinSkin);
    torso.limb(vec3(11, P + 15, 8), vec3(11, P + 18, 9), 2.6f, 2.3f, GoblinDark);        // neck, forward
    torso.ellipsoid(vec3(11, P + 10, 2.6f), vec3(3.0f, 5.0f, 1.6f), GoblinDark);         // spine ridge
    torso.limb(vec3(11, P - 3.5f, 8.2f), vec3(11, P + 2.5f, 8.6f), 6.9f, 6.5f, Leather, vec3(1, 1, 0.88f));   // loincloth and hide skirt
    torso.paintAt([=](vec3 p, uint8_t c) -> uint8_t {
        if (c == Leather) {
            if (p.y < P - 2.6f + 0.9f * std::sin(std::atan2(p.z - 8, p.x - 11) * 7.f)) return 0;       // ragged hem
            if (length(vec2(p.x - 11, (p.z - 8.4f) / 0.88f)) < 5.9f && p.y < P + 1.0f) return 0;        // open below
            if (p.y > P + 1.3f) return LeatherDark;                                                    // belt
            return std::fmod(p.x * 1.3f + p.z, 2.6f) < 0.5f ? (uint8_t)LeatherDark : c;
        }
        if (c == GoblinSkin && p.z > 8 && p.y < P + 8 && length(vec2(p.x - 11, p.y - (P + 4.5f))) < 3.6f) return GoblinSkin;
        if (c == GoblinSkin && noise::hash3i((int)(p.x * 0.9f), (int)(p.y * 0.9f), (int)(p.z * 0.9f), 44) % 11 == 0) return GoblinDark;   // warts
        return c;
    });
    torso.paintAt([=](vec3 p, uint8_t c) -> uint8_t {                                     // a laced leather jerkin, open down the front, as the older goblin wore
        if (c != GoblinSkin && c != GoblinDark) return c;
        const float ax = std::abs(p.x - 11);
        if (p.y < P + 6.8f || p.y > P + 14.6f - ax * 0.12f) return c;
        if (p.z > 8 && ax < 1.5f) return c;                                               // the gap of the lacing
        if (p.z > 8 && ax < 2.1f) return LeatherDark;                                     // its edges
        if (p.z > 8 && ax < 3.4f && std::fmod(p.y, 2.0f) < 0.45f) return Bone;            // toggles
        return std::fmod(p.y + ax * 0.3f, 2.6f) < 0.4f ? (uint8_t)LeatherDark : (uint8_t)Leather;
    });
    torso.ellipsoid(vec3(17.0f, P + 0.4f, 12.6f), vec3(1.9f, 2.0f, 1.6f), LeatherDark);  // belt pouch
    torso.ellipsoid(vec3(17.0f, P + 1.4f, 14.0f), vec3(0.6f, 0.5f, 0.4f), Bone);
    torso.ellipsoid(vec3(11, P + 2.0f, 15.0f), vec3(1.3f, 1.2f, 0.7f), Iron);            // buckle
    torso.limb(vec3(5.0f, P + 15.5f, 11.6f), vec3(16.6f, P + 2.5f, 13.6f), 0.8f, 0.8f, LeatherDark);   // strap across the chest
    torso.limb(vec3(5.0f, P + 15.5f, 3.2f), vec3(16.6f, P + 2.5f, 2.6f), 0.8f, 0.8f, LeatherDark);
    for (float t = 0.25f; t < 0.9f; t += 0.3f) torso.ellipsoid(mix(vec3(5.0f, P + 15.5f, 12.0f), vec3(16.6f, P + 2.5f, 14.0f), t), vec3(0.8f), Bone);   // trophies

    VoxelModel head(30, 18, 20, vec3(15, 0, 8));
    head.ellipsoid(vec3(15, 7.4f, 8), vec3(6.6f, 6.8f, 6.6f), GoblinSkin);
    head.ellipsoid(vec3(15, 4.4f, 10.4f), vec3(5.2f, 3.6f, 5.0f), GoblinSkin);           // heavy jaw
    head.ellipsoid(vec3(15, 10.6f, 11.6f), vec3(5.0f, 1.5f, 2.6f), GoblinDark);          // brow
    for (float sx : { -1.f, 1.f }) {
        for (float t = 0; t <= 1.001f; t += 0.08f)                                        // ears: long leaves swept back and up
            head.ellipsoid(vec3(15 + sx * (6.0f + 7.6f * t), 8.0f + 3.6f * t * t + 1.2f * t, 7.0f - 2.2f * t), vec3(1.5f, 2.7f * (1 - t * 0.8f) + 0.3f, 0.9f), t > 0.75f ? GoblinDark : GoblinSkin);
        head.ellipsoid(vec3(15 + sx * 8.6f, 8.6f, 7.5f), vec3(1.8f, 1.4f, 0.5f), GoblinDark);   // inner ear
        head.ellipsoid(vec3(15 + sx * 2.7f, 8.6f, 13.3f), vec3(1.6f, 1.25f, 1.1f), EyeGlow);    // eyes
        head.ellipsoid(vec3(15 + sx * 2.5f, 8.6f, 14.2f), vec3(0.55f, 0.75f, 0.45f), Black);
        head.limb(vec3(15 + sx * 3.4f, 3.4f, 14.2f), vec3(15 + sx * 3.5f, 5.4f, 14.6f), 0.55f, 0.2f, White);   // tusks
    }
    head.limb(vec3(15, 8.4f, 13.6f), vec3(15, 5.8f, 17.6f), 1.5f, 1.1f, GoblinDark);     // hooked nose
    head.ellipsoid(vec3(15, 5.2f, 17.4f), vec3(1.3f, 1.2f, 1.2f), GoblinDark);
    head.paintAt([](vec3 p, uint8_t c) -> uint8_t {
        const float ax = std::abs(p.x - 15);
        if (c == GoblinSkin && p.z > 12.4f && p.y > 2.6f && p.y < 3.9f + ax * 0.22f && ax < 4.2f) return p.z > 14.2f ? (uint8_t)0 : (uint8_t)Black;   // grin, cut in
        return c;
    });
    for (float x = 12.0f; x <= 18.01f; x += 1.2f) head.ellipsoid(vec3(x, 3.9f + std::abs(x - 15) * 0.2f, 14.3f), vec3(0.45f, 0.7f, 0.4f), std::abs(x - 15) < 0.3f ? Bone : White);   // teeth
    for (float t = 0; t <= 1.001f; t += 0.1f) head.ellipsoid(vec3(15, 13.6f + 2.2f * std::sin(t * 3.14f), 11.5f - 10.f * t), vec3(0.9f, 2.0f, 1.4f), Hair);   // crest of hair
    head.limb(vec3(27.6f, 9.0f, 5.4f), vec3(27.6f, 7.2f, 5.4f), 0.7f, 0.7f, Gold);       // earring

    VoxelModel arm(9, 27, 9, vec3(4.5f, 23, 4.5f));
    arm.ellipsoid(vec3(4.5f, 23, 4.5f), vec3(2.9f, 2.8f, 2.9f), GoblinSkin);             // shoulder ball
    arm.limb(vec3(4.5f, 22, 4.5f), vec3(4.5f, 13, 4.2f), 2.2f, 1.7f, GoblinSkin);
    arm.ellipsoid(vec3(4.5f, 12.6f, 3.9f), vec3(1.9f, 1.8f, 2.0f), GoblinDark);          // elbow
    arm.limb(vec3(4.5f, 12.4f, 4.2f), vec3(4.5f, 4.6f, 4.8f), 1.8f, 1.5f, GoblinSkin);
    arm.limb(vec3(4.5f, 8.6f, 4.5f), vec3(4.5f, 5.4f, 4.8f), 2.1f, 1.9f, Leather);       // bracer
    arm.paintAt([](vec3 p, uint8_t c) -> uint8_t { return c == Leather && std::fmod(p.y, 1.3f) < 0.4f ? (uint8_t)LeatherDark : c; });
    hand(arm, vec3(4.5f, 5.0f, 4.8f), 1.45f, GoblinSkin, GoblinDark);   // big hand
    int salt = 0;
    for (VoxelModel* m : { &leg, &torso, &head, &arm }) {                                // darker patches and paler undersides in the hide
        ++salt;
        m->paintAt([=](vec3 p, uint8_t c) -> uint8_t {
            if (c != GoblinSkin) return c;
            vec3 q = p * 0.33f + vec3(salt * 17.f);
            float nz = noise::fbm3(q.x, q.y, q.z, 3);
            return nz > 0.2f ? (uint8_t)GoblinDark : c;
        });
    }
    d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh());
    VoxelModel::buildRes = keep;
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

    // ---- second detail pass ----
    leg.paint([&](int x, int y, int z, uint8_t c) -> uint8_t { return c == GoblinSkin && y >= 5 && y <= 8 && ((x + y + z) & 1) && exposed(leg, x, y, z) ? (uint8_t)Leather : c; });   // shin wraps
    leg.set(3, 10, 7, Bone); leg.set(3, 11, 7, Bone); leg.set(3, 12, 7, White);            // knee spike
    leg.box(1, 15, 6, 5, 17, 6, Leather); leg.set(2, 16, 6, Black); leg.set(4, 16, 6, Black);   // patch on the breeches
    torso.paint([&](int x, int y, int z, uint8_t c) -> uint8_t {
        if (c == GoblinSkin && z >= 10 && (y == 12 || y == 13) && x >= 4 && x <= 11 && ((x + y) % 3) != 0) return ClothRed;     // war paint
        if (c == GoblinSkin && z <= 4 && y > 8 && y < 15 && std::abs((x - 8) + (y - 11)) < 1) return ClothRedDark;              // old scar on the back
        if (c == LeatherDark && y >= 1 && y <= 3 && x >= 9 && x <= 12 && z >= 10) return Leather;                               // loincloth patch
        return c;
    });
    torso = pad(torso, ivec3(0, 0, 0), ivec3(0, 4, 0));
    torso.box(1, 16, 5, 1, 20, 5, Bone); torso.set(1, 21, 5, White); torso.box(3, 16, 7, 3, 18, 7, Bone); torso.set(3, 19, 7, White);   // spikes on the shoulder guard
    for (int x = 3; x <= 12; ++x) for (int z = 3; z <= 12; ++z) {                          // fur collar
        float dx = x - 7.5f, dz = z - 7.5f, dd = std::sqrt(dx * dx + dz * dz);
        if (dd > 3.2f && dd < 5.2f && (noise::hash3i(x, 0, z, 81) & 3)) { torso.set(x, 16, z, Hair); if (noise::hash3i(x, 1, z, 82) & 1) torso.set(x, 17, z, Hair); }
    }
    torso.box(2, 5, 13, 4, 7, 13, Bone); torso.set(2, 6, 13, Black); torso.set(4, 6, 13, Black); torso.set(3, 5, 13, Black);   // skull on the belt
    torso.box(13, 1, 12, 14, 3, 13, Rope); torso.set(13, 0, 13, Rope);                    // frayed rope end
    head.box(13, 3, 16, 14, 3, 16, Gold); head.set(13, 2, 16, Gold); head.set(14, 2, 16, Gold);   // nose ring
    head.box(9, 7, 13, 11, 7, 13, ClothRed); head.box(16, 7, 13, 18, 7, 13, ClothRed);    // paint under the eyes
    head.set(10, 6, 13, ClothRed); head.set(17, 6, 13, ClothRed);
    head.set(11, 4, 13, White); head.set(16, 4, 13, White); head.set(11, 5, 13, White);   // fangs
    head.set(17, 11, 13, GoblinDark); head.set(18, 12, 13, GoblinDark); head.set(16, 10, 12, GoblinDark);   // scar through the brow
    head.set(22, 10, 6, 0); head.set(5, 10, 6, 0); head.set(3, 8, 6, Gold); head.set(3, 7, 6, Gold);         // torn ears, second ring
    head.box(13, 14, 4, 14, 14, 8, Hair); head.set(13, 14, 9, 0); head.set(14, 12, 11, Hair);
    for (int x = 9; x <= 18; x += 3) head.set(x, 12, 12, GoblinDark);                     // forehead wrinkles
    arm.paint([&](int x, int y, int z, uint8_t c) -> uint8_t { return c == GoblinSkin && y == 14 && exposed(arm, x, y, z) ? (uint8_t)ClothRed : c; });   // painted band
    arm.set(0, 3, 0, White); arm.set(4, 3, 4, White); arm.set(0, 3, 4, White); arm.set(4, 3, 0, White);       // tooth bracelet
    arm.box(1, 9, 3, 3, 11, 3, Leather); arm.set(2, 10, 3, Black);                        // bandage
    sc.set(4, 14, 0, 0); sc.set(6, 22, 0, 0); sc.set(5, 18, 0, Rust);                     // notched edge
    sc.box(1, 2, 0, 2, 2, 1, ClothRed); sc.box(1, 5, 0, 2, 5, 1, ClothRed); sc.box(0, 0, 0, 3, 0, 1, Iron);   // grip wrap, pommel

    if (VoxelModel::sculpted) goblinSculpt(r, d);
    else { d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh()); }
    d.weapon = r.addMesh(sc.mesh());
    d.hipX = 4 * V; d.legLen = 20 * V; d.shoulderX = 10 * V; d.shoulderY = 35 * V; d.neckY = 37 * V; d.armLen = 23 * V;
    d.radius = 0.28f; d.height = 1.3f; d.speed = 3.3f; d.maxHp = 60;
    d.meleeRange = 1.55f; d.meleeDamage = 9; d.attackTime = 0.55f; d.attackHit = 0.3f; d.attackCooldown = 0.9f;
    d.takePace();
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

    // ---- second detail pass ----
    leg.box(0, 3, 0, 4, 3, 0, Iron); leg.box(0, 3, 4, 4, 3, 4, Iron); leg.box(0, 3, 0, 0, 3, 4, Iron); leg.box(4, 3, 0, 4, 3, 4, Rust);   // shackle
    leg.set(0, 2, 2, Chain); leg.set(0, 1, 2, SteelDark);
    leg.set(1, 26, 3, BoneDark); leg.set(3, 22, 1, BoneDark); leg.set(2, 30, 3, Black);    // cracks in the thigh bone
    leg.box(1, 0, 0, 3, 1, 0, LeatherDark); leg.set(2, 2, 0, LeatherDark);                 // what is left of a boot
    torso = pad(torso, ivec3(0, 0, 1), ivec3(0, 0, 5));
    for (int y = 4; y <= 24; ++y) for (int x = 3; x <= 14; ++x) {                          // tattered cloak down the back
        uint32_t hh = noise::hash3i(x, y / 2, 0, 91);
        if (y < 12 && (hh % 3) == 0) continue;
        if (y < 7 && ((x + y) & 1)) continue;
        torso.set(x, y, 2, (x % 3) == 0 ? ClothBlueDark : ClothBlue);
        if (y > 20) torso.set(x, y, 3, ClothBlueDark);
    }
    torso.box(3, 25, 2, 14, 25, 3, LeatherDark); torso.set(8, 25, 12, Gold);               // cloak cord and clasp
    torso.box(5, 15, 12, 5, 15, 17, BowWood);                                              // an arrow still lodged between the ribs
    torso.box(5, 14, 15, 5, 16, 17, ArrowFletch); torso.box(4, 15, 15, 6, 15, 17, ArrowFletch);
    for (int i = 0; i < 9; ++i) torso.set(10 + (i % 3), 13 + i / 3, 9 + ((i * 5) % 3), Cobweb);   // cobweb in the rib cage
    torso.box(14, 27, 5, 17, 29, 11, Iron);                                                // one rusted pauldron
    torso.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == Iron && y >= 27 && (noise::hash3i(x, y, z, 92) % 3) == 0 ? (uint8_t)Rust : c; });
    torso.box(4, 9, 12, 13, 9, 12, LeatherDark); torso.box(8, 9, 12, 9, 9, 12, Gold);      // belt
    head.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (y == 10 && c != Black && c != EyeRed) return (noise::hash3i(x, y, z, 93) % 3) == 0 ? (uint8_t)Rust : (uint8_t)Iron;   // rusted circlet
        return c;
    });
    head.set(5, 11, 10, Rust); head.set(5, 12, 10, Iron);
    head.set(7, 12, 9, Black); head.set(8, 11, 9, Black); head.set(8, 12, 8, Black);       // crack in the skull
    head.set(4, 3, 10, 0); head.set(7, 2, 10, 0);                                          // missing teeth
    head.set(5, 4, 10, Black);
    arm.box(0, 22, 0, 3, 23, 3, LeatherDark); arm.set(0, 22, 1, Iron);                     // strap of the lost armour
    arm.set(0, 1, 1, Bone); arm.set(3, 1, 2, Bone); arm.set(1, 0, 0, Bone); arm.set(2, 0, 3, Bone);   // finger bones
    arm.set(1, 20, 2, BoneDark); arm.set(2, 18, 1, Black);

    d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh());
    d.offhand = r.addMesh(makeBow().mesh());
    d.hipX = 3.5f * V; d.legLen = 36 * V; d.shoulderX = 11 * V; d.shoulderY = 60 * V; d.neckY = 63 * V; d.armLen = 30 * V;
    d.radius = 0.28f; d.height = 1.85f; d.speed = 2.6f; d.maxHp = 45;
    d.meleeRange = 0; d.meleeDamage = 12; d.attackTime = 1.1f; d.attackHit = 0.9f; d.attackCooldown = 1.6f;
    d.takePace();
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

    // ---- second detail pass ----
    leg.paint([&](int x, int y, int z, uint8_t c) -> uint8_t {
        if (c != 0 && (y == 10 || y == 11) && exposed(leg, x, y, z)) return ((x + z) % 3) == 0 ? (uint8_t)Bone : (uint8_t)Rope;      // bone anklet
        if (c == TrollSkin && y > 30 && z > 12 && std::abs((x - 4) - (y - 32)) < 1) return ClothRedDark;                              // scar on the thigh
        return c;
    });
    torso.paint([&](int x, int y, int z, uint8_t c) -> uint8_t {
        if (!exposed(torso, x, y, z)) return c;
        if (c == TrollSkin && z > 14) {
            float dx = x - 29.f, dy = y - 33.f, dd = std::sqrt(dx * dx + dy * dy);
            if (std::fabs(dd - 5.f) < 0.8f || std::fabs(dd - 2.4f) < 0.7f) return ClothBlueDark;                                      // woad spiral on the chest
            if (x >= 19 && x <= 20 && y >= 17 && y <= 18 && z > 24) return TrollDark;                                               // navel
        }
        if (c != 0 && z > 12 && (y == 39 || y == 40) && y - 39 == ((x / 3) & 1)) return Rope;                                       // cord of the necklace
        return c;
    });
    for (int x = 9; x <= 31; x += 4) for (int z = 27; z >= 13; --z) if (torso.get(x, 38, z)) {     // finger bones and teeth strung on it
        torso.set(x, 38, z + 1, Bone); torso.set(x, 37, z + 1, Bone); torso.set(x, 36, z + 1, (x & 4) ? White : BoneDark); break;
    }
    torso = pad(torso, ivec3(0, 0, 0), ivec3(0, 4, 0));
    for (int i = 0; i < 3; ++i) {                                                          // toadstools growing on the shoulders
        int mx = i == 0 ? 7 : (i == 1 ? 31 : 11), mz = i == 2 ? 8 : 12, top = 45;
        while (top > 30 && !torso.get(mx, top, mz)) --top;
        torso.box(mx, top + 1, mz, mx, top + 2, mz, MushStem);
        torso.box(mx - 1, top + 3, mz - 1, mx + 1, top + 3, mz + 1, MushCap); torso.set(mx, top + 4, mz, MushCap); torso.set(mx + 1, top + 3, mz, MushSpot);
    }
    head.paint([&](int x, int y, int z, uint8_t c) -> uint8_t {
        if ((c == TrollSkin || c == TrollDark) && z > 14 && (y == 7 || y == 8) && (x < 8 || x > 13) && exposed(head, x, y, z)) return ClothRedDark;   // war paint on the cheeks
        return c;
    });
    head.set(10, 6, 21, Gold); head.set(11, 6, 21, Gold); head.set(10, 5, 21, Gold); head.set(11, 5, 21, Gold);   // nose ring
    head.box(5, 11, 20, 6, 12, 21, White); head.box(15, 11, 20, 16, 12, 21, White);        // tusks curl higher
    head.set(21, 20, 9, 0); head.set(21, 19, 10, BoneDark);                                // one horn tip broken off
    head.box(4, 13, 20, 8, 13, 20, Hair); head.box(13, 13, 20, 17, 13, 20, Hair);          // heavy brows
    arm.paint([&](int x, int y, int z, uint8_t c) -> uint8_t {
        if (c != 0 && y >= 10 && y <= 12 && exposed(arm, x, y, z)) return (noise::hash3i(x, y, z, 95) % 4) == 0 ? (uint8_t)Rust : (uint8_t)Iron;   // broken shackle
        if (c == TrollSkin && y > 34 && y < 46 && z > 8 && std::abs((x - 3) - (y - 36) / 2) < 1) return ClothBlueDark;                         // woad stripe
        return c;
    });
    arm.box(0, 6, 6, 0, 9, 7, Chain); arm.set(0, 5, 6, SteelDark); arm.set(0, 4, 7, Chain);   // dangling links
    club.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return (c == Bark || c == BarkDark) && y > 62 && (noise::hash3i(x / 2, y / 2, z / 2, 96) % 6) == 0 ? (uint8_t)ClothRedDark : c; });   // old stains
    club.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c != 0 && (y == 46 || y == 47 || y == 68 || y == 69) && c != Iron ? (uint8_t)Rope : c; });   // rope bindings
    club.box(8, 82, 8, 9, 83, 9, Bone);

    if (VoxelModel::sculpted) trollSculpt(r, d);
    else { d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh()); }
    d.weapon = r.addMesh(club.mesh());
    d.hipX = 10 * V; d.legLen = 43 * V; d.shoulderX = 26 * V; d.shoulderY = 82 * V; d.neckY = 87 * V; d.armLen = 54 * V;
    d.radius = 0.6f; d.height = 2.7f; d.speed = 2.3f; d.maxHp = 320;
    d.meleeRange = 2.9f; d.meleeDamage = 26; d.attackTime = 1.0f; d.attackHit = 0.55f; d.attackCooldown = 1.3f;
    d.takePace();
    d.name = "CAVE TROLL";
    collectDebris(torso, d.debrisMats);
}

// Giant bat: furry body, big-eared head with red eyes and fangs, and two-part wings with finger bones.
VoxelModel batWing(bool outer, bool right) {
    VoxelModel m(14, 3, 16, vec3(right ? 14.f : 0.f, 1.5f, 9.f));
    for (int x = 0; x < 14; ++x) {
        float f = x / 13.f;
        int z1 = outer ? 13 - (int)(f * 3.f) : 13;                             // leading edge
        int z0 = outer ? 3 + (int)(f * f * 9.f) : 1 + (int)(2.f * std::fabs(std::sin(f * 6.2832f)));
        if (outer) z0 += (int)(1.5f * std::fabs(std::sin(f * 9.4f)));          // scalloped trailing edge
        for (int z = z0; z <= z1; ++z) {
            uint8_t c = ((x + z * 2) % 7) == 0 ? BatWingDark : BatWing;
            if (z >= z1 - 1) c = BatFurDark;                                   // arm bone
            if (!outer && x == 13) c = BatWingDark;
            if (outer && (std::abs((z - 3) - (int)(f * 9.f)) == 0 || std::abs(z - (12 - x / 2)) == 0)) c = BatWingDark;   // finger bones
            int px = right ? 13 - x : x;
            m.set(px, 1, z, c);
            if (z >= z1 - 1 && x < (outer ? 9 : 14)) { m.set(px, 2, z, BatFurDark); if (!outer) m.set(px, 0, z, BatFurDark); }
        }
    }
    if (outer) { int px = right ? 0 : 13; m.set(px, 1, 11, White); m.set(px, 2, 11, White); }                            // wing claw
    else { int px = right ? 13 : 0; m.box(px, 0, 4, px, 2, 13, BatFur); }
    return m;
}

void bat(Renderer& r, ActorDef& d) {
    VoxelModel body(9, 10, 16, vec3(4.5f, 5.f, 8.f));
    body.ellipsoid(vec3(4.5f, 5.f, 8.f), vec3(4.4f, 4.6f, 7.6f), BatFur);
    body.paint([](int x, int y, int z, uint8_t c) -> uint8_t {
        if (y <= 2 && z > 3 && z < 13) return (noise::hash3i(x, y, z, 71) & 3) == 0 ? BatFur : Hair;      // paler belly
        if (y >= 7 && (noise::hash3i(x, y, z, 72) & 1)) return BatFurDark;                                 // dark back
        return (noise::hash3i(x, y, z, 73) % 5) == 0 ? BatFurDark : c;
    });
    body.box(2, 5, 11, 6, 8, 14, Hair);                                                                   // ruff at the neck
    body.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == Hair && z >= 11 && (noise::hash3i(x, y, z, 74) & 1) ? (uint8_t)BatFur : c; });
    body.box(2, 0, 2, 2, 1, 4, BatFurDark); body.box(6, 0, 2, 6, 1, 4, BatFurDark);                        // feet
    body.set(2, 0, 1, White); body.set(6, 0, 1, White); body.set(2, 0, 5, White); body.set(6, 0, 5, White);   // claws
    body.box(4, 3, 0, 4, 4, 1, BatFurDark);                                                               // stub tail

    VoxelModel head(11, 15, 10, vec3(5.5f, 4.f, 3.f));
    head.ellipsoid(vec3(5.5f, 4.f, 4.5f), vec3(4.f, 4.f, 4.3f), BatFur);
    for (int s = 0; s < 2; ++s) {                                                                         // tall pointed ears
        int x0 = s ? 7 : 1;
        for (int y = 6; y < 15; ++y) {
            int w = y < 9 ? 3 : (y < 12 ? 2 : 1);
            int xo = s ? x0 + (3 - w) : x0;
            head.box(xo, y, 3, xo + w - 1, y, 4, BatFurDark);
            if (w > 1 && y < 12) head.set(s ? xo : xo + w - 1, y, 4, Tongue);
        }
    }
    head.box(3, 4, 8, 4, 5, 8, EyeRed); head.box(6, 4, 8, 7, 5, 8, EyeRed);
    head.set(3, 6, 8, BatFurDark); head.set(7, 6, 8, BatFurDark);                                         // brow
    head.box(4, 2, 8, 6, 3, 9, BatFurDark); head.set(5, 3, 9, Tongue);                                    // snout and nose leaf
    head.box(4, 1, 8, 6, 1, 8, Black); head.set(5, 0, 8, Tongue);                                         // open mouth
    head.set(4, 0, 8, White); head.set(6, 0, 8, White); head.set(4, 1, 9, White); head.set(6, 1, 9, White);   // fangs
    speckle(head, BatFur, BatFurDark, 5, 1, 75);

    d.torso = r.addMesh(body.mesh()); d.head = r.addMesh(head.mesh());
    d.wing[0] = r.addMesh(batWing(false, false).mesh()); d.wing[1] = r.addMesh(batWing(true, false).mesh());
    d.wing[2] = r.addMesh(batWing(false, true).mesh()); d.wing[3] = r.addMesh(batWing(true, true).mesh());
    d.hipX = d.legLen = d.shoulderX = d.shoulderY = d.neckY = d.armLen = 0;
    d.radius = 0.22f; d.height = 0.3f; d.speed = 5.4f; d.maxHp = 16;
    d.meleeRange = 0.7f; d.meleeDamage = 7; d.attackTime = 0.3f; d.attackHit = 0.1f; d.attackCooldown = 1.3f;
    d.takePace();
    d.flying = true; d.name = "GIANT BAT";
    collectDebris(body, d.debrisMats);
}

// ---------------------------------------------------------------------------
// The other heroes. Same skeleton as the knight, so they share its animation.
// ---------------------------------------------------------------------------
VoxelModel makeStaff() {
    VoxelModel m(9, 84, 9, vec3(4.5f, 30, 4.5f));
    for (int y = 0; y < 66; ++y) {                                   // a gnarled shaft
        int ox = (int)std::floor(0.9f * std::sin(y * 0.21f) + 0.5f), oz = (int)std::floor(0.7f * std::sin(y * 0.13f + 1.f) + 0.5f);
        m.box(4 + ox, y, 4 + oz, 4 + ox + (y % 11 < 8 ? 1 : 0), y, 4 + oz + 1, (y * 7 % 5) == 0 ? BarkDark : BowWood);
    }
    m.box(3, 0, 3, 6, 2, 6, Iron);                                   // shod foot
    m.box(3, 27, 3, 6, 33, 6, Leather); m.box(3, 27, 3, 6, 27, 6, Gold); m.box(3, 33, 3, 6, 33, 6, Gold);   // grip
    m.box(3, 62, 3, 6, 65, 6, Gold); m.set(4, 64, 3, Gem); m.set(5, 64, 6, Gem);
    for (int k = 0; k < 4; ++k) {                                    // four claws around the orb
        int dx = k == 0 ? -1 : (k == 1 ? 1 : 0), dz = k == 2 ? -1 : (k == 3 ? 1 : 0);
        for (int i = 0; i < 12; ++i) {
            float t = i / 11.f;
            int r = (int)std::floor(1.5f + 3.2f * std::sin(t * 3.14159f * 0.85f) + 0.5f);
            m.set(4 + dx * r + (dx == 0 ? 0 : 0), 66 + i, 4 + dz * r, i > 8 ? GoldDark : Gold);
            m.set(5 + dx * r, 66 + i, 5 + dz * r, i > 8 ? GoldDark : Gold);
        }
    }
    m.ellipsoid(vec3(4.5f, 73.f, 4.5f), vec3(3.2f), ArcaneGlow);
    m.ellipsoid(vec3(4.5f, 73.f, 4.5f), vec3(1.6f), CrystalCore);
    m.set(4, 80, 4, ArcaneGlow); m.set(4, 81, 4, CrystalCore);
    m.box(4, 12, 6, 5, 12, 6, Rope); m.box(4, 13, 7, 4, 17, 7, Rope); m.set(4, 18, 7, Gem);   // a charm on a cord
    return m;
}

VoxelModel makeDagger() {
    VoxelModel m(7, 27, 3, vec3(3.5f, 4, 1.5f));
    m.box(3, 0, 0, 3, 0, 2, Gold); m.set(3, 0, 1, Gem);
    m.box(3, 1, 1, 3, 6, 1, LeatherDark); m.box(2, 1, 1, 4, 6, 1, Leather);
    for (int y = 2; y < 6; y += 2) m.box(2, y, 0, 4, y, 2, LeatherDark);
    m.box(0, 7, 1, 6, 7, 1, Gold); m.box(1, 7, 0, 5, 8, 2, Gold); m.set(0, 8, 1, GoldDark); m.set(6, 8, 1, GoldDark);
    for (int y = 9; y < 27; ++y) {
        int half = y < 20 ? 1 : 0;
        m.box(3 - half, y, 1, 3 + half, y, 1, Steel);
        if (half) { m.set(3, y, 1, SteelDark); m.set(2, y, 1, SteelLight); }
    }
    m.set(3, 26, 1, SteelLight);
    return m;
}

VoxelModel makeHammer() {
    VoxelModel m(11, 58, 21, vec3(5.5f, 7, 10.5f));
    m.box(5, 2, 10, 6, 46, 11, BowWood);
    for (int y = 3; y < 15; y += 2) m.box(4, y, 9, 7, y, 12, Leather);                    // wrapped grip
    m.box(4, 0, 9, 7, 2, 12, Gold); m.box(5, 0, 10, 6, 0, 11, GoldDark);                   // pommel
    m.box(4, 15, 9, 7, 16, 12, Gold); m.box(4, 30, 9, 7, 31, 12, Steel); m.box(4, 39, 9, 7, 40, 12, Gold);
    m.box(2, 41, 2, 8, 51, 18, Steel);                                                     // the head
    m.box(1, 42, 0, 9, 50, 3, SteelDark); m.box(1, 42, 17, 9, 50, 20, SteelDark);           // faces
    m.box(2, 43, 0, 8, 49, 0, SteelLight); m.box(2, 43, 20, 8, 49, 20, SteelLight);
    m.box(1, 41, 6, 9, 51, 7, Gold); m.box(1, 41, 13, 9, 51, 14, Gold);                     // bands
    m.box(4, 44, 1, 6, 48, 1, Gold); m.box(5, 43, 1, 5, 49, 1, Gold);                       // sun cross on each face
    m.box(4, 44, 19, 6, 48, 19, Gold); m.box(5, 43, 19, 5, 49, 19, Gold);
    m.box(4, 52, 9, 7, 53, 12, Gold); m.box(5, 54, 10, 6, 56, 11, Gold); m.set(5, 57, 10, HolyGlow);   // finial
    m.set(1, 46, 9, HolyGlow); m.set(9, 46, 11, HolyGlow);
    return m;
}

VoxelModel makeShield() {
    VoxelModel m(24, 34, 5, vec3(12, 18, 1));
    for (int y = 0; y < 34; ++y) {
        float t = y / 33.f;
        int half = y >= 14 ? 11 : (int)std::floor(2.f + 9.f * std::sqrt(y / 14.f));
        if (y >= 31) half = 11 - (y - 31);
        for (int x = 12 - half; x < 12 + half; ++x) {
            bool rim = x == 12 - half || x == 12 + half - 1 || y == 33 || y == 0 || (y < 14 && (x <= 12 - half + 1 || x >= 12 + half - 2));
            m.set(x, y, 0, PlankDark); m.set(x, y, 1, Plank); m.set(x, y, 2, rim ? Steel : (uint8_t)Linen);
            if (rim) m.set(x, y, 3, Steel);
            else {
                float dx = x + 0.5f - 12.f, dy = y + 0.5f - 19.f, d = std::sqrt(dx * dx + dy * dy), a = std::atan2(dy, dx);
                uint8_t c = Linen;
                if (d < 3.2f) c = Gold;
                else if (d < 8.5f && std::fabs(std::sin(a * 4.f)) < 0.34f) c = d < 6.f ? Gold : GoldDark;   // eight rays
                else if ((x + y) % 9 == 0 && t < 0.3f) c = LinenDark;
                m.set(x, y, 2, c);
            }
        }
    }
    m.ellipsoid(vec3(12, 19, 3.2f), vec3(2.6f, 2.6f, 1.8f), Gold); m.set(11, 19, 4, HolyGlow); m.set(12, 19, 4, HolyGlow);
    for (int k = 0; k < 6; ++k) { int y = 6 + k * 5; m.set(2 + (y < 14 ? 4 : 0), y, 3, SteelLight); m.set(21 - (y < 14 ? 4 : 0), y, 3, SteelLight); }
    m.box(8, 12, 0, 9, 26, 0, Leather); m.box(14, 12, 0, 15, 26, 0, Leather);              // arm straps
    return m;
}

void wizard(Renderer& r, ActorDef& d) {
    auto robe = [](int x, int y, int z, uint8_t c) -> uint8_t {       // folds, and a scatter of embroidered stars
        if (c != ClothPurple) return c;
        if ((noise::hash3i(x / 2, y / 2, z / 2, 61) % 37u) == 0) return Gold;
        return ((x + z) % 4) == 1 ? (uint8_t)ClothPurpleDark : c;
    };
    VoxelModel leg(11, 35, 13, vec3(5.5f, 35, 5.5f));
    for (int y = 3; y < 35; ++y) {                                    // each leg carries half of the robe's skirt
        int fl = y < 14 ? 1 : 0;
        leg.box(1 - fl, y, 1 - fl, 9 + fl, y, 9 + fl, ClothPurple);
    }
    leg.paint(robe);
    leg.box(0, 3, 0, 10, 4, 10, Gold); leg.box(0, 5, 0, 10, 5, 10, ClothPurpleDark);
    for (int x = 1; x < 10; x += 3) leg.set(x, 7, 10, Gold);
    leg.box(2, 0, 2, 8, 2, 10, LeatherDark); leg.box(3, 0, 11, 7, 1, 11, LeatherDark); leg.box(4, 1, 12, 6, 2, 12, Leather);   // curled slippers
    leg.box(2, 0, 2, 8, 0, 10, Black); leg.set(5, 3, 12, Gold);

    VoxelModel torso(22, 27, 14, vec3(11, 0, 7));
    torso.box(2, 0, 2, 19, 24, 11, ClothPurple);
    torso.paint(robe);
    torso.box(1, 2, 1, 20, 5, 12, Leather); torso.box(9, 2, 13, 12, 5, 13, Gold); torso.set(10, 3, 13, Gem);     // belt and buckle
    torso.box(10, 6, 12, 11, 22, 12, Gold);                                                                   // front seam
    for (int y = 8; y < 22; y += 4) { torso.set(9, y, 12, GoldDark); torso.set(12, y, 12, GoldDark); }
    torso.box(0, 19, 1, 21, 24, 12, ClothPurpleDark); torso.box(0, 19, 1, 21, 19, 12, Gold);                    // mantle over the shoulders
    for (int x = 1; x < 21; x += 3) torso.set(x, 18, 12, Gold);
    torso.box(7, 24, 4, 14, 26, 9, ClothPurpleDark); torso.box(8, 25, 5, 13, 26, 8, 0);                          // collar
    torso.box(3, 4, 0, 18, 23, 1, ClothPurpleDark);                                                           // hood and cloak down the back
    for (int x = 4; x < 18; x += 3) torso.box(x, 4, 0, x, 20, 0, ClothPurple);
    torso.box(15, 0, 12, 19, 5, 13, LeatherDark); torso.box(15, 5, 12, 19, 5, 13, Leather); torso.set(17, 3, 13, Gold);   // satchel
    torso.box(3, 1, 12, 4, 6, 13, Bone); torso.box(3, 6, 12, 4, 6, 13, ClothRed); torso.set(3, 0, 13, ClothRed);         // scroll
    torso.box(6, 0, 12, 7, 3, 13, ArcaneGlow); torso.set(6, 4, 12, Leather); torso.set(7, 4, 12, Leather);               // potion vial
    torso = pad(torso, ivec3(0, 9, 1), ivec3(0, 0, 1));
    for (int y = 0; y < 9; ++y) for (int x = 2; x <= 19; ++x) {                                                // skirt panels front and back
        bool hem = y <= 1;
        if (x >= 6 && x <= 15) torso.set(x, y, 13, hem ? Gold : ((x % 4) == 1 ? ClothPurpleDark : ClothPurple));
        torso.set(x, y, 2, hem ? Gold : ((x % 3) == 1 ? ClothPurple : ClothPurpleDark));
    }
    torso.box(10, 0, 14, 11, 8, 14, Gold);

    VoxelModel head(18, 38, 18, vec3(9, 9, 9));
    head.ellipsoid(vec3(9, 15.f, 9), vec3(5.5f, 6.f, 5.5f), Skin);
    head.box(7, 16, 14, 7, 16, 14, Black); head.box(10, 16, 14, 10, 16, 14, Black);                            // eyes
    head.box(6, 18, 14, 8, 18, 14, White); head.box(10, 18, 14, 12, 18, 14, White);                            // bushy brows
    head.box(8, 14, 14, 9, 15, 15, SkinDark);                                                                 // nose
    for (int y = 0; y <= 13; ++y) {                                                                           // a long white beard
        int half = y > 9 ? 4 : (y > 3 ? 3 : (y > 0 ? 2 : 1));
        for (int x = 9 - half; x < 9 + half; ++x) for (int z = 12; z <= 14; ++z)
            if (y < 12 || z == 14 || x < 7 || x > 10) head.set(x, y, z, ((x + y) % 3) == 0 ? LinenDark : White);
    }
    head.box(8, 12, 15, 9, 12, 15, LinenDark);                                                                // moustache
    head.box(6, 13, 14, 7, 13, 15, White); head.box(10, 13, 14, 11, 13, 15, White);
    for (int z = 3; z <= 10; ++z) for (int x = 3; x <= 14; ++x) {                                             // hair down to the shoulders
        float dx = x + 0.5f - 9.f, dz = z + 0.5f - 9.f, dd = std::sqrt(dx * dx + dz * dz);
        if (dd > 4.6f && dd < 6.2f) for (int y = 9; y <= 17; ++y) head.set(x, y, z, ((x + y) & 3) == 0 ? LinenDark : White);
    }
    for (int z = 0; z < 18; ++z) for (int x = 0; x < 18; ++x) {                                               // hat brim
        float dx = x + 0.5f - 9.f, dz = z + 0.5f - 9.f, dd = std::sqrt(dx * dx + dz * dz);
        if (dd < 8.6f) { head.set(x, 20, z, dd > 7.4f ? ClothPurpleDark : ClothPurple); if (dd < 6.4f) head.set(x, 21, z, ClothPurple); }
    }
    for (int y = 21; y < 38; ++y) {                                                                           // the cone, with a bent tip
        float t = (y - 21) / 17.f, rad = 5.6f * (1.f - t) + 0.9f;
        float cxh = 9.f, czh = 9.f - 3.4f * t * t;
        for (int z = 0; z < 18; ++z) for (int x = 0; x < 18; ++x) {
            float dx = x + 0.5f - cxh, dz = z + 0.5f - czh;
            if (dx * dx + dz * dz < rad * rad) head.set(x, y, z, y <= 23 ? (uint8_t)Gold : (((x + z + y / 2) % 5) == 0 ? ClothPurpleDark : ClothPurple));
        }
    }
    head.box(8, 22, 14, 10, 24, 15, Gold); head.set(9, 23, 15, ArcaneGlow);                                    // hat buckle
    head.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == ClothPurple && y > 24 && (noise::hash3i(x / 2, y / 2, z / 2, 8) % 19u) == 0 ? (uint8_t)Gold : c; });

    VoxelModel arm(9, 33, 9, vec3(4.5f, 29, 4.5f));
    arm.box(2, 9, 2, 6, 30, 6, ClothPurple);
    arm.ellipsoid(vec3(4.5f, 29.f, 4.5f), vec3(4.2f, 3.6f, 4.2f), ClothPurpleDark);
    for (int y = 3; y <= 12; ++y) { int w = y < 9 ? 1 : 0; arm.box(2 - w, y, 2 - w, 6 + w, y, 6 + w, ClothPurple); }   // bell sleeve
    arm.paint(robe);
    arm.box(1, 3, 1, 7, 4, 7, Gold); arm.box(2, 3, 2, 6, 3, 6, Black);
    arm.box(3, 0, 3, 5, 3, 5, Skin); arm.set(3, 0, 6, SkinDark); arm.set(5, 0, 6, SkinDark);
    arm.box(1, 26, 1, 7, 26, 7, Gold);
    arm.set(4, 1, 6, Gold);                                                                                   // a ring

    if (VoxelModel::sculpted) wizardSculpt(r, d);
    else { d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh()); }
    d.weapon = r.addMesh(makeStaff().mesh());
    d.hipX = 5.5f * V; d.legLen = 35 * V; d.shoulderX = 14.5f * V; d.shoulderY = 58 * V; d.neckY = 62 * V; d.armLen = 29 * V;
    d.radius = 0.3f; d.height = 1.85f; d.speed = 4.2f; d.maxHp = 80;
    d.meleeRange = 2.0f; d.meleeDamage = 26; d.attackTime = 0.38f; d.attackHit = 0.14f; d.attackCooldown = 0.08f;
    d.takePace();
    d.name = "WIZARD"; d.hero = 1;
    collectDebris(torso, d.debrisMats);
}

void thief(Renderer& r, ActorDef& d) {
    VoxelModel leg(8, 34, 11, vec3(4, 34, 4));
    leg.box(1, 15, 1, 6, 33, 6, ClothGreenDark);                                         // hose
    leg.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return ((x + z) % 5) == 0 ? (uint8_t)ClothGreen : c; });
    leg.box(1, 3, 1, 6, 16, 6, Leather); leg.box(0, 15, 0, 7, 17, 7, LeatherDark);         // tall boots with a folded cuff
    leg.box(1, 0, 1, 6, 2, 9, Leather); leg.box(1, 0, 1, 6, 0, 9, Black); leg.box(2, 1, 10, 5, 1, 10, LeatherDark);
    for (int y = 5; y <= 13; y += 4) { leg.box(1, y, 7, 6, y, 7, LeatherDark); leg.set(3, y, 7, Gold); }   // laces
    leg.box(2, 20, 7, 5, 23, 7, Leather); leg.set(3, 21, 7, SteelLight);                  // knee guard
    leg.box(0, 24, 2, 0, 31, 4, LeatherDark); leg.box(0, 32, 3, 0, 33, 3, Gold); leg.set(0, 28, 3, Steel);   // throwing knife on the thigh
    leg.box(1, 26, 0, 6, 26, 0, Leather);

    VoxelModel torso(18, 26, 12, vec3(9, 0, 6));
    torso.box(4, 0, 2, 13, 9, 9, LeatherDark);                                            // narrow waist
    torso.box(3, 9, 2, 14, 15, 9, Leather); torso.box(2, 15, 2, 15, 23, 10, Leather);      // jerkin
    torso.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == Leather && ((x + y * 2) % 7) == 0 ? (uint8_t)LeatherDark : c; });
    for (int y = 6; y <= 21; y += 3) { torso.set(8, y, 10, Rope); torso.set(9, y, 10, Rope); torso.set(8, y + 1, 10, LeatherDark); }   // lacing
    torso.box(3, 3, 1, 14, 5, 10, LeatherDark); torso.box(8, 3, 10, 9, 5, 10, Gold);       // belt
    torso.box(11, 0, 9, 14, 4, 10, Leather); torso.set(12, 3, 10, Gold);                   // pouches
    torso.box(4, 0, 9, 6, 3, 10, Leather); torso.box(4, 4, 9, 6, 4, 10, LeatherDark);
    for (int i = 0; i < 9; ++i) { int x = 4 + i, y = 11 + i; torso.set(x, y, 10, LeatherDark); torso.set(x, y + 1, 10, LeatherDark); if (i % 3 == 1) torso.set(x, y + 1, 11, SteelLight); }   // bandolier with knives
    torso.box(6, 22, 3, 11, 25, 8, Skin); torso.box(6, 22, 3, 11, 23, 8, ClothGreen);      // neck and scarf
    torso.box(4, 20, 1, 13, 24, 2, ClothGreen); torso.box(5, 18, 0, 12, 23, 1, ClothGreenDark);   // hood lying on the shoulders
    for (int y = 4; y < 19; ++y) for (int x = 4; x <= 13; ++x) {                           // short cloak
        if (y < 6 && ((x + y) % 3) == 0) continue;
        torso.set(x, y, 1, (x % 3) == 0 ? ClothGreenDark : ClothGreen);
    }
    torso.box(4, 22, 9, 5, 23, 10, Gold); torso.box(12, 22, 9, 13, 23, 10, Gold);          // cloak pins
    torso = pad(torso, ivec3(0, 0, 3), ivec3(0, 6, 0));
    quiver(torso, 10, 6, 4, 18);

    VoxelModel head(14, 18, 20, vec3(7, 0, 13));
    head.ellipsoid(vec3(7, 6.5f, 13), vec3(4.8f, 6.f, 4.8f), Skin);
    head.box(5, 7, 17, 5, 7, 17, Black); head.box(8, 7, 17, 8, 7, 17, Black);              // eyes with dark lashes
    head.box(4, 8, 17, 5, 8, 17, HairRedDark); head.box(8, 8, 17, 9, 8, 17, HairRedDark);
    head.set(6, 5, 18, SkinDark); head.box(6, 3, 17, 7, 3, 17, Tongue);                    // nose and lips
    for (int z = 7; z < 19; ++z) for (int y = 2; y < 16; ++y) for (int x = 1; x < 13; ++x) {   // hair: a fringe, and long behind
        vec3 q = (vec3(x + 0.5f, y + 0.5f, z + 0.5f) - vec3(7, 7.f, 13)) / vec3(5.7f, 6.9f, 5.7f);
        float dd = dot(q, q);
        if (dd > 1.f || dd < 0.62f) continue;
        bool face = z >= 16 && y < 10;
        if (!face && (y >= 9 || z < 14)) head.set(x, y, z, ((x + y + z) % 4) == 0 ? HairRedDark : HairRed);
    }
    for (int i = 0; i < 22; ++i) {                                                         // braid down the back
        int y = 12 - i * 2 / 3, z = 8 - (i < 6 ? i : 6) - (i > 14 ? 1 : 0);
        if (y < 0) break;
        head.box(6, y, z, 7, y, z + 1, (i % 3) == 0 ? HairRedDark : HairRed);
    }
    head.box(6, 0, 1, 7, 0, 2, Gold);
    head.set(2, 6, 13, Gold); head.set(11, 6, 13, Gold);                                   // earrings
    head.box(2, 10, 17, 11, 10, 17, ClothGreen); head.set(7, 10, 18, Gold);                // headband

    VoxelModel arm(7, 32, 7, vec3(3.5f, 28, 3.5f));
    arm.box(1, 18, 1, 5, 29, 5, ClothGreenDark);
    arm.ellipsoid(vec3(3.5f, 28.f, 3.5f), vec3(3.4f, 3.2f, 3.4f), Leather);
    arm.box(2, 13, 2, 4, 18, 4, Skin);
    arm.box(1, 4, 1, 5, 13, 5, Leather); arm.box(1, 6, 0, 5, 6, 0, LeatherDark); arm.box(1, 10, 0, 5, 10, 0, LeatherDark);   // bracer
    arm.set(3, 6, 0, Gold); arm.set(3, 10, 0, Gold);
    arm.box(2, 0, 2, 4, 3, 4, LeatherDark); arm.set(2, 0, 5, LeatherDark); arm.set(4, 0, 5, LeatherDark);
    arm.box(0, 24, 0, 6, 24, 6, LeatherDark); arm.set(3, 26, 6, Gold);

    if (VoxelModel::sculpted) thiefSculpt(r, d);
    else { d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh()); }
    int dagger = r.addMesh(makeDagger().mesh());
    d.weapon = dagger; d.offItem = dagger; d.offhand = r.addMesh(makeBow().mesh());
    d.hipX = 3.5f * V; d.legLen = 34 * V; d.shoulderX = 10.5f * V; d.shoulderY = 55 * V; d.neckY = 59 * V; d.armLen = 28 * V;
    d.radius = 0.27f; d.height = 1.72f; d.speed = 5.3f; d.maxHp = 85;
    d.meleeRange = 1.8f; d.meleeDamage = 17; d.attackTime = 0.24f; d.attackHit = 0.09f; d.attackCooldown = 0.02f;
    d.takePace();
    d.name = "THIEF"; d.hero = 2;
    collectDebris(torso, d.debrisMats);
}

void priest(Renderer& r, ActorDef& d) {
    VoxelModel leg(9, 35, 12, vec3(4.5f, 35, 4.5f));
    leg.box(1, 16, 1, 7, 34, 7, Steel);
    leg.paint([](int x, int y, int z, uint8_t c) { return chain(x, y, z); });
    leg.box(0, 14, 0, 8, 19, 8, Steel); leg.box(2, 15, 9, 6, 18, 9, Gold);                 // knee with a gold boss
    leg.box(1, 5, 1, 7, 13, 7, Steel); leg.box(2, 5, 8, 6, 13, 8, SteelLight); leg.box(4, 5, 9, 4, 13, 9, Gold);
    leg.box(0, 0, 0, 8, 4, 11, Steel); leg.box(0, 0, 0, 8, 0, 11, Black); leg.box(1, 2, 9, 7, 2, 11, SteelDark);
    leg.box(1, 21, 8, 7, 32, 8, SteelLight); leg.box(1, 26, 8, 7, 26, 8, Gold);
    leg.box(1, 8, 0, 7, 8, 0, Leather); leg.box(1, 12, 0, 7, 12, 0, Leather);

    VoxelModel torso(22, 27, 14, vec3(11, 0, 7));
    torso.box(1, 0, 2, 20, 24, 11, Steel);
    torso.paint([](int x, int y, int z, uint8_t c) { return chain(x, y, z); });
    torso.box(2, 8, 12, 19, 24, 12, SteelLight); torso.box(2, 8, 1, 19, 24, 1, Steel);      // cuirass
    torso.box(6, 0, 12, 15, 23, 13, Linen);                                               // white tabard
    for (int y = 9; y <= 21; ++y) for (int x = 7; x <= 14; ++x) {                           // the sun on the chest
        float dx = x + 0.5f - 11.f, dy = y + 0.5f - 15.5f, dd = std::sqrt(dx * dx + dy * dy), a = std::atan2(dy, dx);
        if (dd < 2.3f) torso.set(x, y, 13, Gold);
        else if (dd < 5.6f && std::fabs(std::sin(a * 4.f)) < 0.36f) torso.set(x, y, 13, GoldDark);
    }
    torso.set(10, 15, 13, HolyGlow); torso.set(11, 15, 13, HolyGlow);
    for (int y = 0; y <= 23; ++y) { torso.set(6, y, 13, Gold); torso.set(15, y, 13, Gold); }
    torso.box(0, 2, 1, 21, 5, 12, Leather); torso.box(9, 2, 13, 12, 5, 14 > 13 ? 13 : 13, Gold);
    torso.box(16, 0, 12, 20, 6, 13, ClothRed); torso.box(16, 0, 13, 16, 6, 13, Gold); torso.box(18, 2, 13, 18, 5, 13, Gold); torso.box(17, 4, 13, 19, 4, 13, Gold);   // prayer book
    for (int i = 0; i < 6; ++i) torso.set(2 + (i > 2 ? 1 : 0), 5 - i, 13, (i == 5) ? (uint8_t)HolyGlow : (uint8_t)Gold);     // prayer beads
    torso.box(6, 24, 3, 15, 26, 10, Steel); torso.box(6, 26, 3, 15, 26, 10, Gold); torso.box(8, 25, 5, 13, 26, 8, 0);      // gorget
    torso.box(3, 0, 0, 18, 24, 1, Linen);                                                  // white cape
    torso.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == Linen && z <= 1 ? (y <= 1 ? (uint8_t)Gold : ((x % 4) == 1 ? (uint8_t)LinenDark : c)) : c; });
    torso.box(4, 23, 12, 5, 24, 13, Gold); torso.box(16, 23, 12, 17, 24, 13, Gold);
    torso = pad(torso, ivec3(0, 10, 0), ivec3(0, 0, 1));
    for (int y = 0; y <= 9; ++y) for (int x = 1; x <= 20; ++x) {                             // tabard skirt over mail
        bool hem = y <= 1;
        if (x >= 6 && x <= 15) { torso.set(x, y, 13, hem ? Gold : (uint8_t)Linen); torso.set(x, y, 0, hem ? Gold : ((x % 4) == 1 ? LinenDark : Linen)); }
        else if (y >= 4) { torso.set(x, y, 12, chain(x, y, 12)); torso.set(x, y, 2, chain(x, y, 2)); }
    }
    for (int y = 4; y <= 9; ++y) for (int z = 3; z <= 11; ++z) { torso.set(1, y, z, chain(1, y, z)); torso.set(20, y, z, chain(20, y, z)); }
    torso.box(10, 2, 14, 11, 7, 14, Gold); torso.box(9, 5, 14, 12, 5, 14, Gold);

    VoxelModel head(20, 26, 16, vec3(10, 0, 8));
    head.ellipsoid(vec3(10, 6.5f, 8), vec3(6, 6.5f, 6), Steel);
    for (int y = 2; y <= 8; ++y) for (int x = 7; x <= 12; ++x) { head.set(x, y, 13, Skin); head.set(x, y, 12, Skin); head.set(x, y, 14, 0); }   // open face
    head.box(8, 6, 13, 8, 6, 13, Black); head.box(11, 6, 13, 11, 6, 13, Black);
    head.box(7, 7, 13, 8, 7, 13, Hair); head.box(11, 7, 13, 12, 7, 13, Hair);
    head.box(9, 4, 13, 10, 5, 14, SkinDark);
    head.box(7, 1, 13, 12, 3, 13, Hair); head.box(8, 0, 13, 11, 0, 13, Hair); head.box(9, 2, 13, 10, 2, 13, SkinDark);   // short beard
    head.box(9, 6, 14, 10, 11, 14, Gold);                                                  // nasal
    head.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == Steel && (y == 9 || y == 10) ? (uint8_t)Gold : c; });   // circlet
    head.set(10, 10, 14, HolyGlow); head.set(9, 10, 14, HolyGlow);
    for (int y = 0; y < 26; ++y) for (int x = 0; x < 20; ++x) {                             // a gilded sunburst behind the head
        float dx = x + 0.5f - 10.f, dy = y + 0.5f - 12.f, dd = std::sqrt(dx * dx + dy * dy), a = std::atan2(dy, dx);
        if (dy < -4.f) continue;
        if ((dd > 7.2f && dd < 8.6f) || (dd >= 8.6f && dd < 11.5f && std::fabs(std::sin(a * 6.f)) < 0.3f)) head.set(x, y, 3, dd > 10.f ? GoldDark : Gold);
    }
    head.box(9, 12, 3, 10, 14, 6, Gold);
    for (int z = 3; z <= 11; ++z) for (int x = 4; x <= 15; ++x) {                           // mail around the neck
        float dx = x + 0.5f - 10.f, dz = z + 0.5f - 8.f, dd = std::sqrt(dx * dx + dz * dz);
        if (dd > 4.6f && dd < 6.3f && z < 12) for (int y = 0; y <= 2; ++y) head.set(x, y, z, chain(x, y, z));
    }

    VoxelModel arm(11, 34, 11, vec3(5.5f, 29, 5.5f));
    arm.box(3, 14, 3, 7, 27, 7, Steel);
    arm.paint([](int x, int y, int z, uint8_t c) { return chain(x, y, z); });
    arm.ellipsoid(vec3(5.5f, 28.5f, 5.5f), vec3(5.4f, 4.6f, 5.4f), Steel);                 // heavy pauldron
    arm.paint([](int x, int y, int z, uint8_t c) -> uint8_t { return c == Steel && y >= 24 && (y == 24 || y == 28) ? (uint8_t)Gold : c; });
    arm.box(5, 32, 5, 5, 33, 5, Gold);
    arm.box(2, 13, 2, 8, 16, 8, SteelLight); arm.box(2, 3, 2, 8, 12, 8, Steel); arm.box(2, 11, 2, 8, 12, 8, Gold); arm.box(2, 3, 2, 8, 3, 8, Gold);
    arm.box(3, 0, 3, 7, 2, 7, Leather); arm.box(2, 4, 8, 8, 6, 9, SteelLight);
    arm.box(5, 5, 1, 5, 10, 1, Gold);
    arm.box(4, 18, 9, 6, 23, 9, Linen); arm.box(5, 19, 10, 5, 22, 10, Gold); arm.box(4, 21, 10, 6, 21, 10, Gold);   // white badge with a cross

    if (VoxelModel::sculpted) knightSculpt(r, d, true);
    else { d.leg = r.addMesh(leg.mesh()); d.torso = r.addMesh(torso.mesh()); d.head = r.addMesh(head.mesh()); d.arm = r.addMesh(arm.mesh()); }
    d.weapon = r.addMesh(makeHammer().mesh()); d.offItem = r.addMesh(makeShield().mesh());
    d.hipX = 5 * V; d.legLen = 35 * V; d.shoulderX = 15.5f * V; d.shoulderY = 58 * V; d.neckY = 62 * V; d.armLen = 29 * V;
    d.radius = 0.32f; d.height = 1.88f; d.speed = 3.9f; d.maxHp = 140;
    d.meleeRange = 2.3f; d.meleeDamage = 58; d.attackTime = 0.62f; d.attackHit = 0.33f; d.attackCooldown = 0.12f;
    d.takePace();
    d.name = "PRIEST"; d.hero = 3;
    collectDebris(torso, d.debrisMats);
}

VoxelModel makeBolt() {
    VoxelModel m(7, 7, 7, vec3(3.5f));
    m.ellipsoid(vec3(3.5f), vec3(3.3f), FireOuter);
    m.paint([](int x, int y, int z, uint8_t c) { return (noise::hash3i(x, y, z, 5) & 3) == 0 ? (uint8_t)0 : c; });
    m.ellipsoid(vec3(3.5f), vec3(1.9f), FireCore);
    return m;
}

} // namespace

static void buildAll(Renderer& r, ActorDef defs[AK_COUNT], ActorDef heroes[HERO_COUNT], int& arrowMesh, int& fireballMesh, int& boltMesh) {

    knight(r, heroes[HERO_KNIGHT]); heroes[HERO_KNIGHT].hero = 0;
    wizard(r, heroes[HERO_WIZARD]);
    thief(r, heroes[HERO_THIEF]);
    priest(r, heroes[HERO_PRIEST]);
    defs[AK_PLAYER] = heroes[HERO_KNIGHT];
    boltMesh = r.addMesh(makeBolt().mesh());
    goblin(r, defs[AK_GOBLIN]);
    skeleton(r, defs[AK_SKELETON]);
    troll(r, defs[AK_TROLL]);
    bat(r, defs[AK_BAT]);
    arrowMesh = r.addMesh(makeArrow().mesh());
    fireballMesh = r.addMesh(makeFireball().mesh());
}

// Everything is built twice from the same description: once in 2.5 cm voxels, which is what a creature is
// drawn with at a distance, and once in 1.25 cm voxels with rounded edges for close up.
// Ties a weapon model (assets/characters/weapons/<file>) to the mesh ids of voxel items: the model is set into the frame
// of the voxel item it stands for (same length, same place for the grip). One file is loaded once however many items use it.
bool setHeldModel(Renderer& r, const char* file, float tall, float grip, float yaw, int side, const std::vector<int>& meshes) {
    if (!VoxelModel::meshFigures || g_assetDir.empty()) return false;
    struct Loaded { int skin; vec3 lo, hi; };
    static std::map<std::string, Loaded> cache;
    auto it = cache.find(file);
    if (it == cache.end()) {
        const std::string path = g_assetDir + "/characters/weapons/" + file;
        { FILE* f = fopen(path.c_str(), "rb"); if (!f) return false; fclose(f); }
        SkinnedData sd;
        if (!loadSkinned(path, sd) || !sd.rigid) { fprintf(stderr, "[characters] could not load %s\n", file); return false; }
        it = cache.emplace(file, Loaded{ r.addSkinned(sd), sd.lo, sd.hi }).first;
        printf("[characters] %s: %zu triangles\n", file, sd.indices.size() / 3);
    }
    const vec3 lo = it->second.lo, hi = it->second.hi, ext = hi - lo;
    vec3 at((lo.x + hi.x) * 0.5f, lo.y + ext.y * grip / tall, (lo.z + hi.z) * 0.5f);
    if (side == 1) at.x = hi.x - ext.x * 0.06f;
    if (side == 2) at.z = lo.z + ext.z * 0.15f;
    const mat4 fit = glm::rotate(mat4(1), yaw, vec3(0, 1, 0)) * glm::scale(mat4(1), vec3(tall * VOXEL_SIZE / ext.y)) * glm::translate(mat4(1), -at);
    for (int m : meshes) if (m >= 0) r.setMeshModel(m, it->second.skin, fit);
    return true;
}

void buildActorModels(Renderer& r, ActorDef* defs, ActorDef heroes[HERO_COUNT], int& arrowMesh, int& fireballMesh, int& boltMesh) {
    std::vector<ActorDef> d0(AK_COUNT), h0(HERO_COUNT);
    int a0, f0, b0;
    int first = r.meshCount();
    VoxelModel::buildRes = 1;
    buildAll(r, d0.data(), h0.data(), a0, f0, b0);
    int n = r.meshCount() - first;
    VoxelModel::buildRes = 2;
    buildAll(r, defs, heroes, arrowMesh, fireballMesh, boltMesh);
    VoxelModel::buildRes = 1;
    if (r.meshCount() - first == 2 * n) for (int i = 0; i < n; ++i) r.setLod(first + n + i, first + i);
    // Figures that have a skinned textured mesh are drawn with it; their voxel parts stay for the painted renderer,
    // for --characters voxel and for the debris they break into.
    if (VoxelModel::meshFigures && !g_assetDir.empty()) {
        struct { const char* file; ActorDef* d; float tall, hang; } list[] = {
            { "knight.glb", &heroes[HERO_KNIGHT], 2.0f, 0.2f }, { "wizard.glb", &heroes[HERO_WIZARD], 2.15f, 0.2f },
            { "thief.glb", &heroes[HERO_THIEF], 1.74f, 0.16f }, { "priest.glb", &heroes[HERO_PRIEST], 1.9f, 0.22f },
            { "goblin.glb", &defs[AK_GOBLIN], 1.43f, 0.28f }, { "skeleton.glb", &defs[AK_SKELETON], 1.9f, 0.2f }, { "troll.glb", &defs[AK_TROLL], 2.75f, 0.3f },
            { "giant_bat.glb", &defs[AK_BAT], 1.5f, 0.f } };
        defs[AK_TROLL].skinPalmBack = true; defs[AK_TROLL].skinGrip = 0.03f;
        if (const char* g = std::getenv("VX_GRIP")) { float v = (float)std::atof(g); for (auto& e : list) e.d->skinGrip = v; }
        for (auto& e : list) {
            SkinnedData sd;
            { FILE* f = fopen((g_assetDir + "/characters/" + e.file).c_str(), "rb"); if (!f) continue; fclose(f); }
            if (!loadSkinned(g_assetDir + "/characters/" + e.file, sd)) { fprintf(stderr, "[characters] could not load %s\n", e.file); continue; }
            e.d->skin = r.addSkinned(sd); e.d->skinScale = e.tall; e.d->skinHang = e.hang;
            printf("[characters] %s: %zu triangles, texture %dx%d\n", e.file, sd.indices.size() / 3, sd.texW, sd.texH);
        }
        // What they hold: each weapon is a model of its own, set into the frame of the voxel weapon it stands for (same
        // length, same place for the grip), so it goes into any hand that the voxel one went into.
        struct Held { const char* file; float tall, grip; float yaw; int side; std::vector<int> meshes; } held[] = {
            // file, length in voxels, height of the grip in voxels, turn about the upright axis, where the grip lies across (0 middle, 1 at the model's +x edge, 2 at its back)
            { "sword.glb", 62, 6, 0, 0, { heroes[HERO_KNIGHT].weapon } },
            { "bow.glb", 60, 30, -1.5708f, 1, { heroes[HERO_KNIGHT].offhand, heroes[HERO_THIEF].offhand, defs[AK_SKELETON].offhand } },
            { "staff.glb", 84, 30, 0, 0, { heroes[HERO_WIZARD].weapon } },
            { "dagger.glb", 32, 5, 0, 0, { heroes[HERO_THIEF].weapon } },
            { "hammer.glb", 46, 6, 1.5708f, 0, { heroes[HERO_PRIEST].weapon } },
            { "shield.glb", 34, 18, 0, 2, { heroes[HERO_PRIEST].offItem } },
            { "goblin_blade.glb", 36, 4, 0, 0, { defs[AK_GOBLIN].weapon } },
            { "club.glb", 84, 8, 0, 0, { defs[AK_TROLL].weapon } } };
        for (auto& h : held) setHeldModel(r, h.file, h.tall, h.grip, h.yaw, h.side, h.meshes);
        defs[AK_PLAYER].skin = heroes[HERO_KNIGHT].skin; defs[AK_PLAYER].skinScale = heroes[HERO_KNIGHT].skinScale; defs[AK_PLAYER].skinHang = heroes[HERO_KNIGHT].skinHang;
    }
}
