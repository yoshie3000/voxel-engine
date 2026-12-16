#pragma once
// Small dense voxel models (characters, weapons, projectiles) at the same
// 2.5 cm resolution as the world, meshed into face quads for rasterization.
#include <cmath>
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>

struct MeshVertex {
    float x, y, z;              // meters, relative to the model pivot
    uint8_t normal, mat, ao, pad;
    int8_t sx = 0, sy = 0, sz = 0, pad2 = 0;   // the way the form as a whole faces here (x127), 0 = not known: for lighting only
};
struct MeshData {
    float voxelsPerMeter = 40.f;   // size of the voxels the mesh was cut from
    std::vector<MeshVertex> verts;
    std::vector<uint32_t> indices;
    // Painted renderer: the same model as one smooth surface (vertex bytes as its land shader takes them).
    std::vector<uint8_t> smoothVerts;
    std::vector<uint32_t> smoothIdx;
};
struct VoxelModel;
// Set by the painted renderer: fills MeshData::smoothVerts / smoothIdx for a model. Null = cubes only.
extern void (*g_smoothMesher)(const VoxelModel&, MeshData&);

struct ModelCell { int16_t x, y, z; uint8_t mat, pad; };

struct VoxelModel {
    // Models are authored in 2.5 cm cells. With buildRes 2 each cell holds 2x2x2 voxels of 1.25 cm: boxes fill
    // whole cells, ellipsoids are rasterized at the fine size (so curves come out rounder), and mesh()
    // bevels the edges of anything thick enough. All coordinates below are cells unless they say fine.
    static thread_local int buildRes;      // per thread: creature models are built on workers
    int res;
    glm::ivec3 dim;             // cells
    glm::ivec3 fdim;            // voxels
    glm::vec3 pivot;            // cells
    std::vector<uint8_t> v;

    VoxelModel(int x, int y, int z, glm::vec3 pivotVox) : res(buildRes), dim(x, y, z), fdim(x * buildRes, y * buildRes, z * buildRes), pivot(pivotVox), v((size_t)fdim.x * fdim.y * fdim.z, 0) {}
    bool in(int x, int y, int z) const { return (unsigned)x < (unsigned)dim.x && (unsigned)y < (unsigned)dim.y && (unsigned)z < (unsigned)dim.z; }
    bool inFine(int x, int y, int z) const { return (unsigned)x < (unsigned)fdim.x && (unsigned)y < (unsigned)fdim.y && (unsigned)z < (unsigned)fdim.z; }
    uint8_t getFine(int x, int y, int z) const { return inFine(x, y, z) ? v[x + fdim.x * (y + fdim.y * z)] : 0; }
    void setFine(int x, int y, int z, uint8_t m) { if (inFine(x, y, z)) v[x + fdim.x * (y + fdim.y * z)] = m; }
    // A cell reads as filled if any of its voxels is (the material of the first one found).
    uint8_t get(int x, int y, int z) const {
        if (!in(x, y, z)) return 0;
        for (int k = 0; k < res; ++k) for (int j = 0; j < res; ++j) for (int i = 0; i < res; ++i) {
            uint8_t m = v[x * res + i + fdim.x * (y * res + j + fdim.y * (z * res + k))];
            if (m) return m;
        }
        return 0;
    }
    void set(int x, int y, int z, uint8_t m) {
        if (!in(x, y, z)) return;
        for (int k = 0; k < res; ++k) for (int j = 0; j < res; ++j) for (int i = 0; i < res; ++i)
            v[x * res + i + fdim.x * (y * res + j + fdim.y * (z * res + k))] = m;
    }
    // inclusive box. With `organic` set (the painted renderer), a box at least three cells thick is filled as a
    // rounded form instead: a long box becomes a limb, a wide one a cushion. Thin plates and details stay as they are.
    static bool organic;
    static bool meshFigures;     // figures that have a skinned textured mesh (assets/characters) are drawn with it
    static bool sculpted;        // heroes, goblin and troll are built from their rounded sculpts at a quarter of the voxel size (0.625 cm)
    void box(int x0, int y0, int z0, int x1, int y1, int z1, uint8_t m) {
        glm::vec3 h = glm::vec3(x1 - x0 + 1, y1 - y0 + 1, z1 - z0 + 1) * 0.5f;
        float mn = std::min(h.x, std::min(h.y, h.z));
        if (!organic || !m || mn < 1.5f) { for (int z = z0; z <= z1; ++z) for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) set(x, y, z, m); return; }
        const float r = mn * 0.9f;
        glm::vec3 c = glm::vec3(x0, y0, z0) + h;
        for (int z = z0 * res; z < (z1 + 1) * res; ++z) for (int y = y0 * res; y < (y1 + 1) * res; ++y) for (int x = x0 * res; x < (x1 + 1) * res; ++x) {
            glm::vec3 q = glm::abs(glm::vec3(x + 0.5f, y + 0.5f, z + 0.5f) / (float)res - c) - (h - r);
            glm::vec3 o = glm::max(q, glm::vec3(0));
            if (glm::dot(o, o) <= r * r) setFine(x, y, z, m);
        }
    }
    void ellipsoid(glm::vec3 c, glm::vec3 r, uint8_t m) {
        glm::vec3 fc = c * (float)res, fr = r * (float)res;
        for (int z = (int)(fc.z - fr.z - 1); z <= (int)(fc.z + fr.z + 1); ++z)
            for (int y = (int)(fc.y - fr.y - 1); y <= (int)(fc.y + fr.y + 1); ++y)
                for (int x = (int)(fc.x - fr.x - 1); x <= (int)(fc.x + fr.x + 1); ++x) {
                    glm::vec3 d = (glm::vec3(x + 0.5f, y + 0.5f, z + 0.5f) - fc) / fr;
                    if (glm::dot(d, d) <= 1.f) setFine(x, y, z, m);
                }
    }
    // A rounded limb from a to b (cells) whose radius goes from ra to rb; squash flattens its section per axis.
    void limb(glm::vec3 a, glm::vec3 b, float ra, float rb, uint8_t m, glm::vec3 squash = glm::vec3(1)) {
        float rm = std::max(ra, rb) * std::max(squash.x, std::max(squash.y, squash.z)) + 1.f;
        glm::ivec3 lo = glm::ivec3(glm::floor((glm::min(a, b) - rm) * (float)res)), hi = glm::ivec3(glm::ceil((glm::max(a, b) + rm) * (float)res));
        glm::vec3 ab = b - a; float l2 = std::max(glm::dot(ab, ab), 1e-6f);
        for (int z = lo.z; z <= hi.z; ++z) for (int y = lo.y; y <= hi.y; ++y) for (int x = lo.x; x <= hi.x; ++x) {
            glm::vec3 p = glm::vec3(x + 0.5f, y + 0.5f, z + 0.5f) / (float)res;
            float t = glm::clamp(glm::dot(p - a, ab) / l2, 0.f, 1.f);
            glm::vec3 dd = (p - (a + ab * t)) / squash;
            float r = ra + (rb - ra) * t;
            if (glm::dot(dd, dd) <= r * r) setFine(x, y, z, m);
        }
    }
    // Replace each voxel's material with f(position in cells, material); returning 0 carves it away.
    template <class F> void paintAt(F f) {
        for (int z = 0; z < fdim.z; ++z) for (int y = 0; y < fdim.y; ++y) for (int x = 0; x < fdim.x; ++x) {
            uint8_t& m = v[x + fdim.x * (y + fdim.y * z)];
            if (m) m = f(glm::vec3(x + 0.5f, y + 0.5f, z + 0.5f) / (float)res, m);
        }
    }
    // Replace each voxel's material with f(cell x, y, z, material).
    template <class F> void paint(F f) {
        for (int z = 0; z < fdim.z; ++z) for (int y = 0; y < fdim.y; ++y) for (int x = 0; x < fdim.x; ++x) {
            uint8_t& m = v[x + fdim.x * (y + fdim.y * z)];
            if (m) m = f(x / res, y / res, z / res, m);
        }
    }
    // The same model in a larger grid: lo cells added before the origin, hi after it.
    VoxelModel padded(glm::ivec3 lo, glm::ivec3 hi) const {
        int keep = buildRes; buildRes = res;
        VoxelModel o(dim.x + lo.x + hi.x, dim.y + lo.y + hi.y, dim.z + lo.z + hi.z, pivot + glm::vec3(lo));
        buildRes = keep;
        for (int z = 0; z < fdim.z; ++z) for (int y = 0; y < fdim.y; ++y) for (int x = 0; x < fdim.x; ++x)
            o.setFine(x + lo.x * res, y + lo.y * res, z + lo.z * res, v[x + fdim.x * (y + fdim.y * z)]);
        return o;
    }
    void bevel();
    MeshData mesh() const;
    MeshData meshFine() const;
    // Same, visiting only the listed cells (large sparse models such as a falling tree).
    MeshData meshCells(const ModelCell* cells, size_t n) const;
    void emitFaces(MeshData& md, int x, int y, int z, uint8_t m) const;
    // Surface voxels (position in meters relative to pivot, material) for debris effects.
    void surfaceVoxels(std::vector<glm::vec4>& out, int stride) const;
};
