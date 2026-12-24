#pragma once
// Small helpers shared by the gameplay sources: angles, limb rotations and how bodies meet the voxel world.
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "world/VoxelWorld.h"

namespace gameutil {
using namespace glm;
const float GRAVITY = 16.0f;
const float STEP_HEIGHT = 0.45f;
const vec3 UP(0, 1, 0);

inline float ease(float t) { t = clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
inline float approach(float v, float target, float rate) { return v + clamp(target - v, -rate, rate); }
inline float wrapAngle(float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; }
inline float turnToward(float yaw, float target, float maxStep) { return yaw + clamp(wrapAngle(target - yaw), -maxStep, maxStep); }
inline vec3 yawDir(float yaw) { return vec3(std::sin(yaw), 0, std::cos(yaw)); }
inline mat4 rotX(float a) { return rotate(mat4(1), a, vec3(1, 0, 0)); }
inline mat4 rotY(float a) { return rotate(mat4(1), a, vec3(0, 1, 0)); }
inline mat4 rotZ(float a) { return rotate(mat4(1), a, vec3(0, 0, 1)); }
inline mat4 fwd(float a) { return rotX(-a); }   // swing a limb forward by a radians

// ---------------------------------------------------------------------------
// How a two-legged body bends as it walks and strikes. Heroes and creatures share these, so they move alike.
// Index 0 is the left limb, 1 the right. Knees and elbows are given as how far they are bent, in radians.
// ---------------------------------------------------------------------------
struct WalkBend { float knee[2], elbow[2], arm[2], twist; };
// ph: the walk's phase (the right thigh swings forward as sin(ph)), m: how hard it moves (0 still, 1 full pace).
inline WalkBend walkBend(float ph, float m) {
    WalkBend w;
    for (int sd = 0; sd < 2; ++sd) {
        const float q = sd ? ph : ph + 3.14159265f, s = std::sin(q), c = std::cos(q);
        // The knee folds as the foot leaves the ground behind, is most bent early in the swing forward and is
        // straight again just before the heel lands; then it gives a little under the weight.
        const float lift = std::max(0.f, std::cos(q + 0.45f));
        const float load = (s > 0 && c < 0) ? -2.f * s * c : 0.f;
        w.knee[sd] = m * (1.1f * lift * (0.6f + 0.4f * lift) + 0.26f * load) + 0.06f;
        // Arms swing against the legs. The elbow closes as its arm comes forward and opens as it goes back,
        // the forearm a little behind the upper arm.
        const float a = -s;                                   // this arm's swing forward, -1..1
        w.arm[sd] = 0.5f * m * a;
        w.elbow[sd] = 0.16f + 0.2f * m + 0.5f * m * (0.5f - 0.5f * std::sin(q - 0.4f));
    }
    w.twist = -0.1f * m * std::sin(ph);                       // shoulders turn against the hips
    return w;
}

// One leg of a four-legged walk. q: this leg's own phase (it swings forward as sin(q)), m: how hard the body moves.
// hip: the upper leg's swing forward at the hip or shoulder; knee: how far the lower leg is folded (the fore knee folds
// back, the hock of a hind leg forward). The knee folds as the foot leaves the ground and through the swing forward,
// the hip lifts the leg with it, and both give a little as the leg takes the weight.
struct QuadLeg { float hip, knee; };
inline QuadLeg quadLeg(float q, float m, bool front) {
    const float s = std::sin(q), c = std::cos(q);
    const float lift = std::max(0.f, std::cos(q + 0.45f)), fold = lift * (0.6f + 0.4f * lift);
    const float load = (s > 0 && c < 0) ? -2.f * s * c : 0.f;
    QuadLeg g;
    if (front) { g.knee = m * (1.15f * fold + 0.1f * load); g.hip = 0.5f * m * s + 0.3f * m * fold; }
    else       { g.knee = m * (0.85f * fold + 0.2f * load); g.hip = 0.5f * m * s - 0.22f * m * fold - 0.1f * m * load; }
    return g;
}
// How far each fore leg runs behind the hind leg of its side: a quarter of a stride at a walk (four beats, one foot
// after another), half a stride at a trot (the legs move in diagonal pairs).
inline float quadFrontLag(float m) { const float k = clamp((m - 0.45f) / 0.45f, 0.f, 1.f); return mix(1.5708f, 3.14159265f, k * k * (3.f - 2.f * k)); }

// The course of any blow: the weapon is drawn back and held there a moment, goes faster and faster until it lands at hitT
// (the moment the game rolls for it), is carried on past the mark by its own weight, and is brought back to rest.
// t and hitT are shares of the whole blow. draw: how far drawn back, hit: how far struck, through: how far past the mark.
struct Strike { float draw = 0, hit = 0, through = 0; };
const float kStrikeFrom = 0.78f, kThroughTo = 0.36f;      // the stroke begins at this share of hitT; it is spent at this share of the rest
inline Strike strikeAt(float t, float hitT) {
    Strike s;
    const float back = hitT * 0.56f, go = hitT * kStrikeFrom, spent = hitT + (1.f - hitT) * kThroughTo;
    if (t <= 0 || t >= 1) return s;
    if (t < back) { const float x = 1.f - t / back; s.draw = 0.9f * (1.f - x * x); }
    else if (t < go) s.draw = 0.9f + 0.1f * (t - back) / (go - back);
    else if (t < hitT) { s.hit = std::pow((t - go) / (hitT - go), 2.f); s.draw = 1.f - s.hit; }
    else if (t < spent) { const float x = 1.f - (t - hitT) / (spent - hitT); s.hit = 1; s.through = 1.f - x * x * x; }
    else s.hit = s.through = 1.f - ease((t - spent) / (1.f - spent));
    return s;
}

struct Blow { float arm, elbow, weapon, spread, twist, lean, offArm, offElbow, crouch, step, roll, k; };
enum BlowKind { BLOW_CUT = 0, BLOW_SWEEP, BLOW_SMASH };
// A blow with the right arm (strikeAt gives its timing). A cut comes down from over the right shoulder to the left hip, a
// sweep goes level from the left to the right, so the two follow on from each other; a smash comes straight down with the
// whole body behind it. `weapon` is the weapon's angle to the upper arm, as in the walk; `roll` turns its edge to the way
// it goes; `low` aims the blow at something shorter (up to 1) or taller (below 0) than the striker; `k` is how far the pose is from rest (0..1), to blend the other limbs by.
inline Blow meleeBlow(float t, float hitT, BlowKind kind, float restArm, float restElbow, float restWeapon, float restSpread, float low = 0) {
    //                              arm    elbow  weapon  spread  twist   lean   offArm offElb crouch step   roll
    static const float P[3][3][11] = {
        { { 2.35f, 1.70f, -0.35f, -0.60f, -0.62f, -0.16f,  0.75f, 0.90f, 0.22f, -0.25f, 0.f },       // cut: drawn back,
          { 1.42f, 0.42f,  2.22f,  0.08f,  0.12f,  0.18f, -0.10f, 0.80f, 0.40f,  0.90f, 0.f },       //      landing,
          { 0.50f, 0.25f,  2.30f,  0.85f,  0.70f,  0.42f, -0.60f, 0.60f, 0.52f,  1.00f, 0.f } },     //      spent
        { { 1.05f, 1.80f, -0.75f,  1.10f,  0.85f, -0.04f, -0.25f, 0.90f, 0.28f, -0.10f, 1.57f },
          { 1.35f, 0.45f,  2.70f,  0.52f,  0.26f,  0.14f, -0.15f, 0.75f, 0.36f,  0.80f, 1.57f },
          { 1.18f, 0.30f,  2.70f, -0.95f, -0.62f,  0.22f, -0.10f, 0.70f, 0.38f,  0.75f, 1.57f } },
        { { 2.80f, 1.55f, -0.30f, -0.12f, -0.45f, -0.30f,  1.00f, 0.90f, 0.20f, -0.30f, 0.f },
          { 1.40f, 0.30f,  2.35f,  0.08f,  0.16f,  0.30f, -0.20f, 0.60f, 0.52f,  0.95f, 0.f },
          { 0.62f, 0.15f,  2.30f,  0.30f,  0.40f,  0.58f, -0.70f, 0.50f, 0.70f,  1.00f, 0.f } } };
    const float rest[11] = { restArm, restElbow, restWeapon, restSpread, 0, 0, 0, 0, 0, 0, 0 };
    const Strike s = strikeAt(t, hitT);
    const float (*K)[11] = P[kind];
    const bool before = t < hitT * kStrikeFrom, landing = !before && t < hitT, back = t >= hitT + (1.f - hitT) * kThroughTo;
    float v[11];
    for (int i = 0; i < 11; ++i) {
        if (before) v[i] = mix(rest[i], K[0][i], s.draw);
        else if (landing) v[i] = mix(K[0][i], K[1][i], i == 1 || i == 2 ? std::pow(s.hit, 1.5f) : s.hit);      // the forearm and the weapon whip through last
        else if (!back) v[i] = mix(K[1][i], K[2][i], s.through);
        else v[i] = mix(rest[i], K[2][i], s.hit);
    }
    const float aim = low * s.hit;
    v[0] -= 0.55f * aim; v[5] += 0.16f * aim; v[8] += 0.22f * std::max(aim, 0.f);
    Blow b{ v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], 1.f };
    if (before) b.k = s.draw; else if (back) b.k = s.hit;
    return b;
}

// Highest walkable surface under a footprint, searching [y - down, y + up]. Returns false if none.
inline bool groundHeight(const VoxelWorld& w, vec3 p, float radius, float up, float down, float& out) {
    static const vec2 offs[5] = { {0, 0}, {0.6f, 0}, {-0.6f, 0}, {0, 0.6f}, {0, -0.6f} };
    bool found = false;
    float best = -1e9f;
    int y1 = (int)std::floor((p.y + up) * VOXELS_PER_METER), y0 = (int)std::floor((p.y - down) * VOXELS_PER_METER);
    for (const vec2& o : offs) {
        int x = (int)std::floor((p.x + o.x * radius) * VOXELS_PER_METER), z = (int)std::floor((p.z + o.y * radius) * VOXELS_PER_METER);
        if (w.solid(x, y1, z)) continue;   // column starts inside a wall
        for (int y = y1 - 1; y >= y0; --y) {
            if (w.solid(x, y, z)) {
                float h = (y + 1) * VOXEL_SIZE;
                if (h > best) best = h;
                found = true;
                break;
            }
        }
    }
    out = best;
    return found;
}

// Is the body cylinder blocked (ignoring anything below the step height)?
inline bool bodyBlocked(const VoxelWorld& w, vec3 p, float radius, float height) {
    static const vec2 ring[9] = { {0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.7f, 0.7f}, {-0.7f, 0.7f}, {0.7f, -0.7f}, {-0.7f, -0.7f} };
    for (float h = STEP_HEIGHT + 0.05f; h < height; h += 0.14f) {
        int y = (int)std::floor((p.y + h) * VOXELS_PER_METER);
        for (const vec2& o : ring) {
            int x = (int)std::floor((p.x + o.x * radius) * VOXELS_PER_METER), z = (int)std::floor((p.z + o.y * radius) * VOXELS_PER_METER);
            if (w.solid(x, y, z)) return true;
        }
    }
    return false;
}
// How much of the body overlaps solid voxels (number of blocked samples).
inline int bodyOverlap(const VoxelWorld& w, vec3 p, float radius, float height) {
    static const vec2 ring[9] = { {0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.7f, 0.7f}, {-0.7f, 0.7f}, {0.7f, -0.7f}, {-0.7f, -0.7f} };
    int n = 0;
    for (float h = STEP_HEIGHT + 0.05f; h < height; h += 0.14f) {
        int y = (int)std::floor((p.y + h) * VOXELS_PER_METER);
        for (const vec2& o : ring) {
            int x = (int)std::floor((p.x + o.x * radius) * VOXELS_PER_METER), z = (int)std::floor((p.z + o.y * radius) * VOXELS_PER_METER);
            if (w.solid(x, y, z)) ++n;
        }
    }
    return n;
}
}  // namespace gameutil
