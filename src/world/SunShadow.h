#pragma once
// Sun shadow map: for a fixed sun direction, the distance from a plane above the world to the
// first voxel along each sun ray, one ray per texel (about one voxel wide). The shader uses it to
// answer most "is this point in sunlight" queries with one texture read and only traces a real
// shadow ray where the surrounding texels disagree (shadow edges), so shadows stay voxel-exact.
#include <vector>
#include <glm/glm.hpp>
#include "world/VoxelWorld.h"

struct SunShadowMap {
    int w = 0, h = 0;
    glm::vec3 s{0, 1, 0}, u{1, 0, 0}, v{0, 0, 1};   // sun direction and the two map axes
    glm::vec2 org{0};                                 // map-space position of texel (0,0)'s corner, voxels
    float top = 0;                                    // dot(p, s) of the plane rays start from
    float texel = 1.0f;                               // voxels per texel
    std::vector<float> depth;                         // distance below the plane, voxels (1e9 = nothing hit)

    void bake(const VoxelWorld& world, glm::vec3 sunDir, int threads = 0);
    // Recompute texels whose rays pass near a sphere (voxels). Returns x0, y0, x1, y1 (exclusive).
    glm::ivec4 rebake(const VoxelWorld& world, glm::vec3 centerVox, float radiusVox);
    float cast(const VoxelWorld& world, int x, int y) const;
    // Texel rectangle (x0, y0, x1, y1 exclusive) covering a sphere, and a partial refresh of rows of it.
    glm::ivec4 rectFor(glm::vec3 centerVox, float radiusVox) const;
    void rebakeRows(const VoxelWorld& world, glm::ivec4 rect, int row0, int row1);
};
