#pragma once
// Procedural "forest + cave system" demo world.
#include "world/VoxelWorld.h"
#include <vector>

struct LightSource {
    glm::vec3 pos;     // meters
    glm::vec3 color;   // linear HDR intensity
};

struct WorldInfo {
    glm::vec3 spawn{16, 14, 12};          // meters
    glm::vec3 caveEntrance{54, 12, 40};
    std::vector<LightSource> lights;
    std::vector<glm::vec3> goblinSpawns, archerSpawns, trollSpawns, batSpawns;
    glm::vec3 castle{118, 12.3f, 38};     // centre of the castle yard
};

namespace worldgen {
constexpr int kVersion = 13;   // bump when the generator changes so cached worlds are rebuilt
// World size in voxels (multiples of 64).
glm::ivec3 demoWorldSize();
// Generates the world. Prints progress. threads = 0 -> hardware concurrency.
void generate(VoxelWorld& world, WorldInfo& info, uint32_t seed, int threads = 0);
// Recreates WorldInfo spawn lists for a loaded world (deterministic layout).
void fillSpawns(const VoxelWorld& world, WorldInfo& info);
std::vector<uint8_t> serializeLights(const WorldInfo& info);
void deserializeLights(const std::vector<uint8_t>& data, WorldInfo& info);
}
