#include "render/VoxelModel.h"
#include "world/VoxelWorld.h"

using namespace glm;

thread_local int VoxelModel::buildRes = 1;
bool VoxelModel::organic = false;
bool VoxelModel::sculpted = false;
bool VoxelModel::meshFigures = false;
void (*g_smoothMesher)(const VoxelModel&, MeshData&) = nullptr;

void VoxelModel::emitFaces(MeshData& md, int x, int y, int z, uint8_t m) const {
    static const ivec3 N[6] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
    static const ivec3 U[6] = { {0,1,0},{0,0,1},{0,0,1},{1,0,0},{1,0,0},{0,1,0} };
    static const ivec3 W[6] = { {0,0,1},{0,1,0},{1,0,0},{0,0,1},{0,1,0},{1,0,0} };
        ivec3 p(x, y, z);
        for (int f = 0; f < 6; ++f) {
            ivec3 o = p + N[f];
            if (get(o.x, o.y, o.z)) continue;
            ivec3 base = p + max(N[f], ivec3(0));
            uint32_t i0 = (uint32_t)md.verts.size();
            uint8_t aos[4];
            for (int k = 0; k < 4; ++k) {
                int i = (k == 1 || k == 2), j = (k >= 2);
                ivec3 c = base + U[f] * i + W[f] * j;
                ivec3 su = o + U[f] * (i ? 1 : -1), sw = o + W[f] * (j ? 1 : -1), sc = su + W[f] * (j ? 1 : -1);
                bool s1 = get(su.x, su.y, su.z), s2 = get(sw.x, sw.y, sw.z), s3 = get(sc.x, sc.y, sc.z);
                uint8_t ao = (s1 && s2) ? 0 : (uint8_t)(3 - (int)s1 - (int)s2 - (int)s3);
                aos[k] = ao;
                vec3 pos = (vec3(c) - pivot) * VOXEL_SIZE;
                md.verts.push_back({ pos.x, pos.y, pos.z, (uint8_t)f, m, ao, 0 });
            }
            if (aos[0] + aos[2] >= aos[1] + aos[3]) {
                for (uint32_t k : { 0u, 1u, 2u, 0u, 2u, 3u }) md.indices.push_back(i0 + k);
            } else {
                for (uint32_t k : { 1u, 2u, 3u, 1u, 3u, 0u }) md.indices.push_back(i0 + k);
            }
        }
}

// Faces whose four corners are unoccluded and that share a material are merged into larger rectangles; the
// fragment shader finds the voxel under each pixel from the position, so the picture is the same with a
// fraction of the triangles. Faces with corner shading stay single quads.
// Round off the model: a voxel on an edge or corner of something at least three voxels thick is removed,
// which turns every hard 2.5 cm step into two 1.25 cm ones. Thin parts (one cell) keep their full section.
void VoxelModel::bevel() {
    std::vector<uint8_t> src = v;
    auto g = [&](int x, int y, int z) -> bool { return inFine(x, y, z) && src[x + fdim.x * (y + fdim.y * z)]; };
    for (int z = 0; z < fdim.z; ++z) for (int y = 0; y < fdim.y; ++y) for (int x = 0; x < fdim.x; ++x) {
        if (!g(x, y, z)) continue;
        int exposedAxes = 0;
        static const int D[3][3] = { {1,0,0}, {0,1,0}, {0,0,1} };
        for (int a = 0; a < 3; ++a) {
            int dx = D[a][0], dy = D[a][1], dz = D[a][2];
            bool neg = g(x - dx, y - dy, z - dz), pos = g(x + dx, y + dy, z + dz);
            if (!neg && pos && g(x + 2 * dx, y + 2 * dy, z + 2 * dz)) ++exposedAxes;
            else if (!pos && neg && g(x - 2 * dx, y - 2 * dy, z - 2 * dz)) ++exposedAxes;
        }
        if (exposedAxes >= 2) v[x + fdim.x * (y + fdim.y * z)] = 0;
    }
}

MeshData VoxelModel::mesh() const {
    if (g_smoothMesher) { MeshData md; md.voxelsPerMeter = (float)res / VOXEL_SIZE; g_smoothMesher(*this, md); if (!md.smoothIdx.empty()) return md; }
    if (res > 1) { VoxelModel soft = *this; soft.bevel(); return soft.meshFine(); }
    return meshFine();
}

MeshData VoxelModel::meshFine() const {
    static const ivec3 N[6] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
    static const ivec3 U[6] = { {0,1,0},{0,0,1},{0,0,1},{1,0,0},{1,0,0},{0,1,0} };
    static const ivec3 W[6] = { {0,0,1},{0,1,0},{1,0,0},{0,0,1},{0,1,0},{1,0,0} };
    MeshData md;
    md.voxelsPerMeter = (float)res / VOXEL_SIZE;
    const ivec3 dim = fdim;                      // everything below works on voxels
    const float vs = VOXEL_SIZE / (float)res;
    const vec3 fpivot = pivot * (float)res;
    auto get = [&](int x, int y, int z) { return getFine(x, y, z); };
    auto in = [&](int x, int y, int z) { return inFine(x, y, z); };
    size_t cells = (size_t)dim.x * dim.y * dim.z;
    auto at = [&](ivec3 p) { return (size_t)p.x + (size_t)dim.x * ((size_t)p.y + (size_t)dim.y * p.z); };
    std::vector<uint8_t> flat(cells);
    for (int f = 0; f < 6; ++f) {
        std::fill(flat.begin(), flat.end(), 0);
        for (int z = 0; z < dim.z; ++z) for (int y = 0; y < dim.y; ++y) for (int x = 0; x < dim.x; ++x) {
            uint8_t m = get(x, y, z);
            if (!m) continue;
            ivec3 p(x, y, z), o = p + N[f];
            if (get(o.x, o.y, o.z)) continue;
            ivec3 base = p + max(N[f], ivec3(0));
            uint8_t aos[4]; bool open = true;
            for (int k = 0; k < 4; ++k) {
                int i = (k == 1 || k == 2), j = (k >= 2);
                ivec3 su = o + U[f] * (i ? 1 : -1), sw = o + W[f] * (j ? 1 : -1), sc = su + W[f] * (j ? 1 : -1);
                bool s1 = get(su.x, su.y, su.z), s2 = get(sw.x, sw.y, sw.z), s3 = get(sc.x, sc.y, sc.z);
                aos[k] = (s1 && s2) ? 0 : (uint8_t)(3 - (int)s1 - (int)s2 - (int)s3);
                open = open && aos[k] == 3;
            }
            if (open) { flat[at(p)] = m; continue; }
            uint32_t i0 = (uint32_t)md.verts.size();
            for (int k = 0; k < 4; ++k) {
                int i = (k == 1 || k == 2), j = (k >= 2);
                vec3 pos = (vec3(base + U[f] * i + W[f] * j) - fpivot) * vs;
                md.verts.push_back({ pos.x, pos.y, pos.z, (uint8_t)f, m, aos[k], 0 });
            }
            if (aos[0] + aos[2] >= aos[1] + aos[3]) { for (uint32_t k : { 0u, 1u, 2u, 0u, 2u, 3u }) md.indices.push_back(i0 + k); }
            else { for (uint32_t k : { 1u, 2u, 3u, 1u, 3u, 0u }) md.indices.push_back(i0 + k); }
        }
        for (int z = 0; z < dim.z; ++z) for (int y = 0; y < dim.y; ++y) for (int x = 0; x < dim.x; ++x) {
            ivec3 p(x, y, z);
            uint8_t m = flat[at(p)];
            if (!m) continue;
            auto ok = [&](ivec3 q) { return in(q.x, q.y, q.z) && flat[at(q)] == m; };
            int a = 1, b = 1;
            while (ok(p + U[f] * a)) ++a;
            for (;; ++b) {
                bool row = true;
                for (int i = 0; i < a && row; ++i) row = ok(p + U[f] * i + W[f] * b);
                if (!row) break;
            }
            for (int j = 0; j < b; ++j) for (int i = 0; i < a; ++i) flat[at(p + U[f] * i + W[f] * j)] = 0;
            ivec3 base = p + max(N[f], ivec3(0));
            uint32_t i0 = (uint32_t)md.verts.size();
            for (int k = 0; k < 4; ++k) {
                int i = (k == 1 || k == 2), j = (k >= 2);
                vec3 pos = (vec3(base + U[f] * (i * a) + W[f] * (j * b)) - fpivot) * vs;
                md.verts.push_back({ pos.x, pos.y, pos.z, (uint8_t)f, m, 3, 0 });
            }
            for (uint32_t k : { 0u, 1u, 2u, 0u, 2u, 3u }) md.indices.push_back(i0 + k);
        }
    }
    if (sculpted && res > 1) {
        // Which way the form as a whole faces at each corner: away from the weight of the solid cubes around it.
        // Lighting by this instead of by the cube faces shades a sculpt as one rounded shape.
        const int R = 3;
        for (MeshVertex& mv : md.verts) {
            const ivec3 c = ivec3(glm::round(vec3(mv.x, mv.y, mv.z) / vs + fpivot));
            vec3 g(0);
            for (int dz = -R; dz < R; ++dz) for (int dy = -R; dy < R; ++dy) for (int dx = -R; dx < R; ++dx) {
                if (!get(c.x + dx, c.y + dy, c.z + dz)) continue;
                vec3 d(dx + 0.5f, dy + 0.5f, dz + 0.5f);
                float w = 1.f - glm::length(d) / (R + 0.9f);
                if (w > 0) g -= d * w;
            }
            float l = glm::length(g);
            if (l < 1e-3f) continue;
            g /= l;
            if (glm::dot(g, vec3(N[mv.normal])) < 0.15f) continue;      // a thin sheet: keep the face's own direction
            mv.sx = (int8_t)std::lround(g.x * 127.f); mv.sy = (int8_t)std::lround(g.y * 127.f); mv.sz = (int8_t)std::lround(g.z * 127.f);
        }
    }
    return md;
}

MeshData VoxelModel::meshCells(const ModelCell* cells, size_t n) const {
    MeshData md;
    for (size_t i = 0; i < n; ++i) emitFaces(md, cells[i].x, cells[i].y, cells[i].z, cells[i].mat);
    return md;
}

void VoxelModel::surfaceVoxels(std::vector<glm::vec4>& out, int stride) const {
    int n = 0;
    for (int z = 0; z < dim.z; ++z) for (int y = 0; y < dim.y; ++y) for (int x = 0; x < dim.x; ++x) {
        uint8_t m = get(x, y, z);
        if (!m) continue;
        if (get(x + 1, y, z) && get(x - 1, y, z) && get(x, y + 1, z) && get(x, y - 1, z) && get(x, y, z + 1) && get(x, y, z - 1)) continue;
        if ((n++ % stride) != 0) continue;
        vec3 p = (vec3(x + 0.5f, y + 0.5f, z + 0.5f) - pivot) * VOXEL_SIZE;
        out.push_back(vec4(p, (float)m));
    }
}
