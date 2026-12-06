#pragma once
// Baked light volume: one RGBA8 texel per 40 cm cell (16 voxels).
//   rgb = sqrt(block light / 4)   light from static torches, crystals, glowing fungi
//   a   = sqrt(sky visibility)
// Both are flood-filled through open cells, so light does not pass through rock.
#include "world/VoxelWorld.h"
#include "world/WorldGen.h"

constexpr int LIGHT_CELL = 16;

struct LightVolume {
    glm::ivec3 dim{0};
    std::vector<uint8_t> rgba;
    // Returns (block rgb, sky) at a position in meters (nearest cell).
    glm::vec4 sample(glm::vec3 posMeters) const;
};

void computeLightVolume(const VoxelWorld& world, const std::vector<LightSource>& lights, LightVolume& out, int threads = 0);
