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
