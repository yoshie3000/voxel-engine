#pragma once
// Fire: whatever is wood, leaf or plant can be set alight. It burns in cells of four voxels, glowing and
// charring while it lasts, spreads to what touches it (upwards most readily) and leaves a little ash
// that settles on the ground below. Wood that loses its footing to the flames falls like any cut wood.
#include <cstdint>
#include <unordered_map>
#include <vector>
#include <glm/glm.hpp>
#include "game/Destruction.h"
#include "world/VoxelWorld.h"

class Fire {
public:
    void init(VoxelWorld* world, Destruction* destruction) { w = world; d = destruction; }
    // Set alight everything that burns within a sphere (meters).
    void ignite(glm::vec3 center, float radius);
    void update(float dt, bool worldWritable);
    size_t burning() const { return cells.size(); }
    bool burningAt(glm::vec3 pos, float radius) const;       // meters
    // A light for the flames near a point: position (meters) and strength 0..1. False when nothing burns there.
    bool lightNear(glm::vec3 from, glm::vec3& pos, float& strength) const;

    // Outputs for the game layer, cleared by the caller: xyz meters, w = 0 flame, 1 smoke, 2 spark.
    std::vector<glm::vec4> puffs;

private:
    struct Cell { float t = 0, life = 1, tick = 0; int reach = 0; bool wood = false; };
    static uint64_t key(glm::ivec3 c) { return ((uint64_t)(uint32_t)c.x << 42) ^ ((uint64_t)(uint32_t)c.y << 21) ^ (uint64_t)(uint32_t)c.z; }
    static glm::ivec3 unkey(uint64_t k) { return glm::ivec3((int)((k >> 42) & 0x1FFFFF), (int)((k >> 21) & 0x1FFFFF), (int)(k & 0x1FFFFF)); }
    bool light(glm::ivec3 cell, int reach);
    void smoulder(glm::ivec3 cell, Cell& c);
    void finish(glm::ivec3 cell);
    void dropAsh(glm::ivec3 from, int amount);
    uint32_t rnd() { seed = seed * 1664525u + 1013904223u; return seed >> 8; }
    float frnd() { return (float)(rnd() & 0xFFFF) / 65535.f; }

    VoxelWorld* w = nullptr;
    Destruction* d = nullptr;
    std::unordered_map<uint64_t, Cell> cells;
    uint32_t seed = 0x9E3779B9u;
    float checkT = 0;
};
