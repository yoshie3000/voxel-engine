#pragma once
// Procedural "forest + cave system" demo world.
#include "world/VoxelWorld.h"
#include <string>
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
    float spawnYaw = 0.6f;                // the hero looks down the path
    glm::vec3 abbeyDoor{29.2f, 14, 114};  // just outside the abbey's west door
    std::vector<glm::vec3> botCaveRoute, botDungeonRoute;      // waypoints for --bot (y unused)
    std::vector<glm::vec3> benchForest, benchCastle, benchSouth;   // camera routes for --benchmark
    int benchCaveStart = 0, benchDungeonStart = 0;             // index of the first point underground
};

namespace worldgen {
constexpr int kVersion = 14;   // bump when the generator changes so cached worlds are rebuilt
// World size in voxels (multiples of 64).
glm::ivec3 demoWorldSize();
// Generates the world for a seed: the seed decides where the castle, the abbey with its dungeon, the cave
// hill, the water and the roads lie (see WorldPlan.h) as well as the shape of the ground and what grows on it.
// Prints progress. threads = 0 -> hardware concurrency.
void generate(VoxelWorld& world, WorldInfo& info, uint32_t seed, int threads = 0);
// Recreates WorldInfo spawn lists and routes for a loaded world (deterministic for a seed).
void fillSpawns(const VoxelWorld& world, WorldInfo& info, uint32_t seed);
// Writes a top-down map of the land a seed gives (24-bit BMP, 5 pixels per meter) without generating voxels.
bool writeMap(uint32_t seed, const std::string& path);
std::vector<uint8_t> serializeLights(const WorldInfo& info);
void deserializeLights(const std::vector<uint8_t>& data, WorldInfo& info);
}
