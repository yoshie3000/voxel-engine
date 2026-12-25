#pragma once
// Sun shadow map: for a fixed sun direction, the distance from a plane above the world to the
// first voxel along each sun ray, one ray per texel (about one voxel wide). The shader uses it to
// answer most "is this point in sunlight" queries with one texture read and only traces a real
// shadow ray where the surrounding texels disagree (shadow edges), so shadows stay voxel-exact.
//
// The map is a window that follows the camera: a square of `size` texels in the plane across the sun's
// direction, stored toroidally (texel (x, y) lives at (x mod size, y mod size)) and kept up to date in
// tiles of 256 x 256 texels. A tile is baked when it enters the window and again when the land under it
// changes between its near and far form. Beyond the window the shader does without the map.
#include <cmath>
#include <vector>
#include <glm/glm.hpp>
#include "world/VoxelWorld.h"

struct SunShadowMap {
    static constexpr int TILE = 256;
    int size = 0;                                     // texels per side, a power of two
    glm::vec3 s{0, 1, 0}, u{1, 0, 0}, v{0, 0, 1};   // sun direction and the two map axes
    float top = 0;                                    // dot(p, s) of the plane rays start from
    float texel = 1.0f;                               // voxels per texel
    glm::ivec2 center{0};                             // texel under the camera
    uint32_t gen = 0;                                 // counts init() calls, so that work begun for an earlier direction can be told apart
    std::vector<glm::ivec2> slotTile;                 // the tile each slot holds
    std::vector<uint8_t> slotState;                   // 0 = nothing, 1 = current, 2 = out of date (still usable)
    bool complete = false;                            // the whole window has been baked once; until then only usable() of it counts

    void init(const VoxelWorld& world, glm::vec3 sunDir, int sizeTexels = 8192);
    int tiles() const { return size / TILE; }
    int slot(glm::ivec2 t) const { int n = tiles(); return (t.x & (n - 1)) + n * (t.y & (n - 1)); }
    glm::ivec2 texelOf(glm::vec3 voxel) const { return glm::ivec2((int)std::floor(glm::dot(voxel, u) / texel), (int)std::floor(glm::dot(voxel, v) / texel)); }
    int reach() const { return size / 2 - 2 * TILE; }   // the shader uses the map within this many texels of the centre
    // As reach(), or less while tiles are still missing: up to the nearest of them.
    int usable() const;
    bool missing(glm::ivec2 t) const { const int i = slot(t); return slotState[i] == 0 || slotTile[i] != t; }
    float cast(const VoxelWorld& world, int x, int y) const;
    // The map itself lives only on the GPU (Renderer's sun textures): a tile is cast into a buffer of TILE x TILE
    // distances below the plane, in voxels (1e9 = nothing hit), and uploaded from there.
    void bakeTile(const VoxelWorld& world, glm::ivec2 tile, std::vector<float>& out) const;
    void markBaked(glm::ivec2 tile) { int i = slot(tile); slotTile[i] = tile; slotState[i] = 1; }
    // Tiles of the window that are missing or out of date, the most urgent last.
    void wanted(std::vector<glm::ivec2>& out) const;
    void window(glm::ivec2& t0, glm::ivec2& t1) const;      // the tiles of the window, t1 included
    // The land inside a box (voxels) changed: tiles whose rays may cross it are out of date.
    void invalidateBox(glm::vec3 mn, glm::vec3 mx);
    // Texel rectangle (x0, y0, x1, y1 exclusive) covering a sphere, and a partial refresh of rows of it.
    glm::ivec4 rectFor(glm::vec3 centerVox, float radiusVox) const;
    void rebakeRows(const VoxelWorld& world, glm::ivec4 rect, int row0, int row1, std::vector<float>& out) const;
};
