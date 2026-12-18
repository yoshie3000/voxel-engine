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

struct Blow { float arm, elbow, weapon, twist, lean, spread, offArm, offElbow, crouch, step, k; };
// An overhand blow with the right arm. t: 0..1 through the blow, hitT: when it lands, side: +1/-1 which way it cuts.
// The hand is drawn back over the shoulder with the elbow folded, the shoulder leads the cut and the elbow snaps
// straight as it lands, then the arm folds again as it comes back to rest. `weapon` is the weapon's angle to the
// upper arm, as in the walk. `k` is how far the pose is from rest (0..1), to blend the other limbs by.
inline Blow meleeBlow(float t, float hitT, float side, float restArm, float restElbow, float restWeapon) {
    Blow b; const float wind = hitT * 0.75f, land = hitT + 0.08f;
    const float cockArm = 2.15f, cockElbow = 1.7f, cockWeapon = -0.35f, hitArm = 0.55f, hitElbow = 0.12f, hitWeapon = 1.9f;
    if (t < wind) {
        const float k = ease(t / wind);
        b.arm = mix(restArm, cockArm, k); b.elbow = mix(restElbow, cockElbow, ease(std::min(1.f, t / wind * 1.25f))); b.weapon = mix(restWeapon, cockWeapon, k);
        b.twist = -0.38f * k * side; b.lean = -0.1f * k; b.offArm = 0.55f * k; b.offElbow = 0.8f * k; b.crouch = 0.12f * k; b.step = 0; b.k = k;
    } else if (t < land) {
        const float u = (t - wind) / (land - wind), k = ease(u), late = k * k;      // the forearm and the weapon whip through late
        b.arm = mix(cockArm, hitArm, k); b.elbow = mix(cockElbow, hitElbow, late); b.weapon = mix(cockWeapon, hitWeapon, late);
        b.twist = mix(-0.38f, 0.45f, k) * side; b.lean = mix(-0.1f, 0.3f, k); b.offArm = mix(0.55f, -0.45f, k); b.offElbow = mix(0.8f, 0.55f, k);
        b.crouch = mix(0.12f, 0.42f, k); b.step = k; b.k = 1;
    } else {
        const float u = (t - land) / std::max(1.f - land, 0.01f), k = ease(u);
        b.arm = mix(hitArm, restArm, k); b.elbow = mix(hitElbow, restElbow, k) + 0.35f * std::sin(3.14159265f * clamp(u, 0.f, 1.f)) * (1.f - 0.5f * k);
        b.weapon = mix(hitWeapon, restWeapon, k); b.twist = 0.45f * (1 - k) * side; b.lean = 0.3f * (1 - k);
        b.offArm = -0.45f * (1 - k); b.offElbow = 0.55f * (1 - k); b.crouch = 0.42f * (1 - k); b.step = 1 - k; b.k = 1 - k;
    }
    b.spread = 0.25f * side * std::sin(clamp(t, 0.f, 1.f) * 3.14f);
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
