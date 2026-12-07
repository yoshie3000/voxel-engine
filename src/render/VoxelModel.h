#pragma once
// Small dense voxel models (characters, weapons, projectiles) at the same
// 2.5 cm resolution as the world, meshed into face quads for rasterization.
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>

struct MeshVertex {
    float x, y, z;              // meters, relative to the model pivot
    uint8_t normal, mat, ao, pad;
};
struct MeshData {
    std::vector<MeshVertex> verts;
    std::vector<uint32_t> indices;
};

struct ModelCell { int16_t x, y, z; uint8_t mat, pad; };

struct VoxelModel {
    glm::ivec3 dim;
    glm::vec3 pivot;            // voxels
    std::vector<uint8_t> v;

    VoxelModel(int x, int y, int z, glm::vec3 pivotVox) : dim(x, y, z), pivot(pivotVox), v((size_t)x * y * z, 0) {}
    bool in(int x, int y, int z) const { return (unsigned)x < (unsigned)dim.x && (unsigned)y < (unsigned)dim.y && (unsigned)z < (unsigned)dim.z; }
    uint8_t get(int x, int y, int z) const { return in(x, y, z) ? v[x + dim.x * (y + dim.y * z)] : 0; }
    void set(int x, int y, int z, uint8_t m) { if (in(x, y, z)) v[x + dim.x * (y + dim.y * z)] = m; }
    // inclusive box
    void box(int x0, int y0, int z0, int x1, int y1, int z1, uint8_t m) {
        for (int z = z0; z <= z1; ++z) for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) set(x, y, z, m);
    }
    void ellipsoid(glm::vec3 c, glm::vec3 r, uint8_t m) {
        for (int z = (int)(c.z - r.z - 1); z <= (int)(c.z + r.z + 1); ++z)
            for (int y = (int)(c.y - r.y - 1); y <= (int)(c.y + r.y + 1); ++y)
                for (int x = (int)(c.x - r.x - 1); x <= (int)(c.x + r.x + 1); ++x) {
                    glm::vec3 d = (glm::vec3(x + 0.5f, y + 0.5f, z + 0.5f) - c) / r;
                    if (glm::dot(d, d) <= 1.f) set(x, y, z, m);
                }
    }
    // Replace material a with b where pred(x,y,z) holds.
    template <class F> void paint(F f) {
        for (int z = 0; z < dim.z; ++z) for (int y = 0; y < dim.y; ++y) for (int x = 0; x < dim.x; ++x) {
            uint8_t& m = v[x + dim.x * (y + dim.y * z)];
            if (m) m = f(x, y, z, m);
        }
    }
    MeshData mesh() const;
    // Same, visiting only the listed cells (large sparse models such as a falling tree).
    MeshData meshCells(const ModelCell* cells, size_t n) const;
    void emitFaces(MeshData& md, int x, int y, int z, uint8_t m) const;
    // Surface voxels (position in meters relative to pivot, material) for debris effects.
    void surfaceVoxels(std::vector<glm::vec4>& out, int stride) const;
};
