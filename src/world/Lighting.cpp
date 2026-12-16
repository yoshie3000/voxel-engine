#include "world/Lighting.h"
#include "world/Materials.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <thread>
#include <zstd.h>

using namespace glm;

void LightVolume::init(ivec3 worldVoxels, ivec3 windowCells, float deepMeters) {
    world = worldVoxels / LIGHT_CELL;
    ivec3 wb = (world + LIGHT_BLOCK - 1) / LIGHT_BLOCK * LIGHT_BLOCK;
    dim = min(windowCells / LIGHT_BLOCK * LIGHT_BLOCK, wb);
    org = ivec3(0);
    validMin = validMax = ivec3(0);
    deep = deepMeters * VOXELS_PER_METER / LIGHT_CELL;
    rgba.assign((size_t)dim.x * dim.y * dim.z * 4, 0);
    bounce.assign((size_t)dim.x * dim.y * dim.z * 4, 0);
    pending.clear();
}

bool LightVolume::recenter(vec3 cam, bool force) {
    ivec3 c = ivec3(floor(cam * VOXELS_PER_METER / (float)LIGHT_CELL));
    ivec3 wb = (world + LIGHT_BLOCK - 1) / LIGHT_BLOCK * LIGHT_BLOCK;
    ivec3 want;
    for (int a = 0; a < 3; ++a) {
        int o = (int)std::floor((c[a] - dim[a] / 2) / (float)LIGHT_BLOCK + 0.5f) * LIGHT_BLOCK;
        // hysteresis: only follow once the camera is more than three quarters of a block off centre
        if (!force && std::abs(o - org[a]) == LIGHT_BLOCK && std::abs(c[a] - (org[a] + dim[a] / 2)) < LIGHT_BLOCK * 3 / 4) o = org[a];
        want[a] = clamp(o, 0, std::max(0, wb[a] - dim[a]));
    }
    if (!force && want == org) return false;
    ivec3 old0 = org, old1 = org + dim;
    if (force) old1 = old0;
    org = want;
    // blocks of the old window that were never read are still missing in the new one
    std::vector<ivec3> missing;
    if (!force) missing.swap(pending);
    pending.clear();
    auto inside = [&](ivec3 b) { ivec3 c0 = b * LIGHT_BLOCK; return all(greaterThanEqual(c0, org)) && all(lessThan(c0, org + dim)); };
    if (force) taken.clear();
    taken.erase(std::remove_if(taken.begin(), taken.end(), [&](ivec3 b) { return !inside(b); }), taken.end());
    auto isMissing = [&](ivec3 b) { return std::find(missing.begin(), missing.end(), b) != missing.end(); };
    auto isTaken = [&](ivec3 b) { return std::find(taken.begin(), taken.end(), b) != taken.end(); };
    ivec3 b0 = org / LIGHT_BLOCK, b1 = (org + dim) / LIGHT_BLOCK;
    for (int z = b0.z; z < b1.z; ++z) for (int y = b0.y; y < b1.y; ++y) for (int x = b0.x; x < b1.x; ++x) {
        ivec3 c0 = ivec3(x, y, z) * LIGHT_BLOCK;
        bool had = all(greaterThanEqual(c0, old0)) && all(lessThan(c0, old1));
        if (isTaken(ivec3(x, y, z))) continue;
        if (!had || isMissing(ivec3(x, y, z))) pending.push_back(ivec3(x, y, z));
    }
    // nearest blocks first
    ivec3 cb = c / LIGHT_BLOCK;
    std::sort(pending.begin(), pending.end(), [&](ivec3 a, ivec3 b) { ivec3 da = abs(a - cb), db = abs(b - cb); return da.x + da.y + da.z > db.x + db.y + db.z; });
    validMin = max(old0, org); validMax = min(old1, org + dim);
    if (any(greaterThanEqual(validMin, validMax))) validMin = validMax = ivec3(0);
    return true;
}

glm::vec4 LightVolume::sample(glm::vec3 p) const {
    ivec3 c = ivec3(floor(p * VOXELS_PER_METER / (float)LIGHT_CELL));
    if (rgba.empty() || !valid(c)) return vec4(0, 0, 0, (float)c.y >= deep ? 1.f : 0.f);
    const uint8_t* t = &rgba[at(c.x, c.y, c.z)];
    vec4 v(t[0], t[1], t[2], t[3]);
    v /= 255.f; v *= v;
    return vec4(vec3(v) * 4.f, v.a);
}

// ---------------------------------------------------------------------------------------------------
bool LightStore::create(const std::string& path, ivec3 worldCells) {
    bdim = (worldCells + LIGHT_BLOCK - 1) / LIGHT_BLOCK;
    table.assign((size_t)bdim.x * bdim.y * bdim.z, 0);
    if (f) fclose(f);
    f = fopen(path.c_str(), "wb");
    if (!f) return false;
    uint64_t hdr[4] = { 0x334C5856u, (uint64_t)bdim.x, (uint64_t)bdim.y, (uint64_t)bdim.z };
    fwrite(hdr, 8, 4, f);
    fwrite(table.data(), 8, table.size(), f);
    return true;
}
void LightStore::put(int block, int kind, const uint8_t* texels) {
    std::unique_lock<std::mutex> lk(mutex);
    if (kind < 2) { table[block] = (uint64_t)kind; return; }
    const size_t n = LIGHT_BLOCK_BYTES;
    lk.unlock();
    std::vector<uint8_t> packed(ZSTD_compressBound(n));
    size_t k = ZSTD_compress(packed.data(), packed.size(), texels, n, 3);
    if (ZSTD_isError(k)) return;
    uint32_t len = (uint32_t)k;
    lk.lock();
    fseeko(f, 0, SEEK_END);
    table[block] = (uint64_t)ftello(f);
    fwrite(&len, 4, 1, f);
    fwrite(packed.data(), 1, k, f);
}
bool LightStore::finish() {
    if (!f) return false;
    fseeko(f, 32, SEEK_SET);
    bool ok = fwrite(table.data(), 8, table.size(), f) == table.size();
    fclose(f); f = nullptr;
    return ok;
}
bool LightStore::open(const std::string& path, ivec3 worldCells) {
    bdim = (worldCells + LIGHT_BLOCK - 1) / LIGHT_BLOCK;
    table.assign((size_t)bdim.x * bdim.y * bdim.z, 0);
    edited.clear();
    if (f) fclose(f);
    f = fopen(path.c_str(), "rb");
    if (!f) return false;
    uint64_t hdr[4];
    bool ok = fread(hdr, 8, 4, f) == 4 && hdr[0] == 0x334C5856u && (int)hdr[1] == bdim.x && (int)hdr[2] == bdim.y && (int)hdr[3] == bdim.z;
    ok = ok && fread(table.data(), 8, table.size(), f) == table.size();
    return ok;
}
void LightStore::read(int block, uint8_t* out) {
    const size_t n = LIGHT_BLOCK_BYTES, n4 = LIGHT_BLOCK_TEXELS * 4;
    std::unique_lock<std::mutex> lk(mutex);
    auto it = edited.find(block);
    if (it != edited.end()) { memcpy(out, it->second.data(), n); return; }
    uint64_t t = block >= 0 && block < (int)table.size() ? table[block] : 1;
    if (t >= 2 && f) {
        static thread_local std::vector<uint8_t> packed;
        uint32_t len = 0;
        fseeko(f, (off_t)t, SEEK_SET);
        if (fread(&len, 4, 1, f) == 1 && len <= ZSTD_compressBound(n)) {
            packed.resize(len);
            if (fread(packed.data(), 1, len, f) == len) {
                lk.unlock();
                if (ZSTD_decompress(out, n, packed.data(), len) == n) return;
            }
        }
        t = 0;
    }
    memset(out, 0, n);
    if (t != 0) for (size_t i = 0; i < n4; i += 4) out[i + 3] = 255;
}

void loadLightBlocks(LightVolume& lv, LightStore& store, int maxBlocks, std::vector<std::pair<ivec3, ivec3>>& boxes) {
    static thread_local std::vector<uint8_t> buf(LIGHT_BLOCK_BYTES);
    while (maxBlocks-- > 0 && !lv.pending.empty()) {
        ivec3 b = lv.pending.back(); lv.pending.pop_back();
        store.read(store.index(b), buf.data());
        ivec3 c0 = b * LIGHT_BLOCK;
        for (int z = 0; z < LIGHT_BLOCK; ++z) for (int y = 0; y < LIGHT_BLOCK; ++y)
        {
            const size_t row = 4 * ((size_t)LIGHT_BLOCK * (y + (size_t)LIGHT_BLOCK * z));
            memcpy(&lv.rgba[lv.at(c0.x, c0.y + y, c0.z + z)], &buf[row], (size_t)LIGHT_BLOCK * 4);
            memcpy(&lv.bounce[lv.at(c0.x, c0.y + y, c0.z + z)], &buf[LIGHT_BLOCK_TEXELS * 4 + row], (size_t)LIGHT_BLOCK * 4);
        }
        boxes.push_back({ c0, ivec3(LIGHT_BLOCK) });
    }
    if (lv.pending.empty() && lv.taken.empty()) { lv.validMin = lv.org; lv.validMax = lv.org + lv.dim; }
}

std::vector<ivec3> takeLightBlocks(LightVolume& lv, int maxBlocks) {
    std::vector<ivec3> out;
    while (maxBlocks-- > 0 && !lv.pending.empty()) { out.push_back(lv.pending.back()); lv.taken.push_back(lv.pending.back()); lv.pending.pop_back(); }
    return out;
}
std::vector<LightRead> readLightBlocks(LightStore& store, const std::vector<ivec3>& blocks) {
    std::vector<LightRead> out(blocks.size());
    for (size_t i = 0; i < blocks.size(); ++i) {
        out[i].block = blocks[i];
        out[i].texels.resize(LIGHT_BLOCK_BYTES);
        store.read(store.index(blocks[i]), out[i].texels.data());
    }
    return out;
}
bool placeLightBlock(LightVolume& lv, const LightRead& r, std::vector<std::pair<ivec3, ivec3>>& boxes) {
    auto it = std::find(lv.taken.begin(), lv.taken.end(), r.block);
    if (it == lv.taken.end()) return false;
    lv.taken.erase(it);
    ivec3 c0 = r.block * LIGHT_BLOCK;
    for (int z = 0; z < LIGHT_BLOCK; ++z) for (int y = 0; y < LIGHT_BLOCK; ++y)
    {
        const size_t row = 4 * ((size_t)LIGHT_BLOCK * (y + (size_t)LIGHT_BLOCK * z));
        memcpy(&lv.rgba[lv.at(c0.x, c0.y + y, c0.z + z)], &r.texels[row], (size_t)LIGHT_BLOCK * 4);
        memcpy(&lv.bounce[lv.at(c0.x, c0.y + y, c0.z + z)], &r.texels[LIGHT_BLOCK_TEXELS * 4 + row], (size_t)LIGHT_BLOCK * 4);
    }
    boxes.push_back({ c0, ivec3(LIGHT_BLOCK) });
    if (lv.pending.empty() && lv.taken.empty()) { lv.validMin = lv.org; lv.validMax = lv.org + lv.dim; }
    return true;
}

// ---------------------------------------------------------------------------------------------------
namespace {
const ivec3 kNb[6] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };

// The light of a box of cells: transmittance in, flood fill, texels out.
struct Field {
    ivec3 o{0}, n{0};
    std::vector<float> T, sky, blk[3], bnc[3];
    std::vector<uint8_t> M;          // surface material of a cell, 0 none
    std::deque<uint32_t> q;
    size_t idx(int x, int y, int z) const { return (size_t)x + (size_t)n.x * ((size_t)y + (size_t)n.y * z); }
    void init(ivec3 c0, ivec3 c1) {
        o = c0; n = c1 - c0;
        size_t N = (size_t)n.x * n.y * n.z;
        T.assign(N, 0.f); sky.assign(N, 0.f);
        for (auto& b : blk) b.assign(N, 0.f);
        for (auto& b : bnc) b.assign(N, 0.f);
        M.assign(N, 0);
        q.clear();
    }
    void relax(std::vector<float>& f, float decay) {
        while (!q.empty()) {
            uint32_t i = q.front(); q.pop_front();
            int x = i % n.x, y = (i / n.x) % n.y, z = i / (n.x * n.y);
            float v = f[i] * decay;
            if (v < 0.01f) continue;
            for (auto& d : kNb) {
                int X = x + d.x, Y = y + d.y, Z = z + d.z;
                if (X < 0 || Y < 0 || Z < 0 || X >= n.x || Y >= n.y || Z >= n.z) continue;
                size_t j = idx(X, Y, Z);
                float c = v * T[j];
                if (c > f[j] + 0.01f) { f[j] = c; q.push_back((uint32_t)j); }
            }
        }
    }
    void seedLights(const std::vector<LightSource>& lights, int ch) {
        for (const auto& L : lights) {
            ivec3 c = ivec3(floor(L.pos * VOXELS_PER_METER / (float)LIGHT_CELL)) - o;
            if (c.x < 0 || c.y < 0 || c.z < 0 || c.x >= n.x || c.y >= n.y || c.z >= n.z) continue;
            size_t best = idx(c.x, c.y, c.z);      // the best open cell near the light
            for (auto& d : kNb) {
                ivec3 e = clamp(c + d, ivec3(0), n - 1);
                if (T[idx(e.x, e.y, e.z)] > T[best]) best = idx(e.x, e.y, e.z);
            }
            if (L.color[ch] > blk[ch][best]) { blk[ch][best] = L.color[ch]; q.push_back((uint32_t)best); }
        }
    }
    // Sunlight thrown back: every open cell beside a surface takes that surface's colour, as far as the cell lies
    // under open sky, and passes it on through the open cells around it. Call after the sky has been relaxed.
    void bounceLight() {
        const auto& mats = materials();
        bool any = false;
        for (uint8_t m : M) if (m) { any = true; break; }
        if (!any) return;
        for (int ch = 0; ch < 3; ++ch) {
            q.clear();
            for (int z = 0; z < n.z; ++z) for (int y = 0; y < n.y; ++y) for (int x = 0; x < n.x; ++x) {
                size_t i = idx(x, y, z);
                if (!M[i]) continue;
                const float a = mats[M[i]].albedo[ch];
                for (int k = -1; k < 6; ++k) {      // the cell itself where it is mostly open (grass, leaves), and its open neighbours
                    int X = x, Y = y, Z = z;
                    if (k >= 0) { X += kNb[k].x; Y += kNb[k].y; Z += kNb[k].z; }
                    if (X < 0 || Y < 0 || Z < 0 || X >= n.x || Y >= n.y || Z >= n.z) continue;
                    size_t j = idx(X, Y, Z);
                    if (T[j] < 0.5f) continue;
                    float v = a * sky[j];
                    if (v > bnc[ch][j] + 0.01f) { bnc[ch][j] = v; q.push_back((uint32_t)j); }
                }
            }
            relax(bnc[ch], 0.78f);
        }
    }
    // Texel of a cell; solid cells take the average of their open neighbours so filtering does not darken surfaces.
    void texel(int x, int y, int z, uint8_t* out, uint8_t* out2) const {
        size_t i = idx(x, y, z);
        float v[7] = { blk[0][i], blk[1][i], blk[2][i], sky[i], bnc[0][i], bnc[1][i], bnc[2][i] };
        if (T[i] < 0.5f) {
            float acc[7] = { 0, 0, 0, 0, 0, 0, 0 }, wsum = 0;
            for (auto& d : kNb) {
                int X = x + d.x, Y = y + d.y, Z = z + d.z;
                if (X < 0 || Y < 0 || Z < 0 || X >= n.x || Y >= n.y || Z >= n.z) continue;
                size_t j = idx(X, Y, Z);
                if (T[j] < 0.5f) continue;
                acc[0] += blk[0][j]; acc[1] += blk[1][j]; acc[2] += blk[2][j]; acc[3] += sky[j]; wsum += 1;
                acc[4] += bnc[0][j]; acc[5] += bnc[1][j]; acc[6] += bnc[2][j];
            }
            if (wsum > 0) for (int k = 0; k < 7; ++k) v[k] = std::max(v[k], acc[k] / wsum);
        }
        for (int k = 0; k < 3; ++k) out2[k] = (uint8_t)(255.f * std::sqrt(clamp(v[4 + k], 0.f, 1.f)) + 0.5f);
        out2[3] = 0;
        for (int k = 0; k < 3; ++k) out[k] = (uint8_t)(255.f * std::sqrt(clamp(v[k] / 4.f, 0.f, 1.f)) + 0.5f);
        out[3] = (uint8_t)(255.f * std::sqrt(clamp(v[3], 0.f, 1.f)) + 0.5f);
    }
};

inline float cellT(const VoxelWorld& w, int x, int y, int z) {
    int cnt = 0;
    for (int k = 0; k < 8; ++k) cnt += w.brickSolidCount(x * 2 + (k & 1), y * 2 + ((k >> 1) & 1), z * 2 + (k >> 2));
    return clamp(1.f - (cnt / 4096.f) * 1.6f, 0.f, 1.f);
}
// The material a cell shows to the sky: the topmost voxel of four columns through it, by majority. 0 where the
// cell is empty, or full with nothing but full bricks above it (buried: most of the land's cells, so this is tested first).
inline uint8_t cellMat(const VoxelWorld& w, int x, int y, int z, float t) {
    if (t >= 1.f) return 0;
    if (t <= 0.f) {
        int above = 0;
        for (int k = 0; k < 4; ++k) above += w.brickSolidCount(x * 2 + (k & 1), y * 2 + 2, z * 2 + (k >> 1));
        if (above == 4 * 512) return 0;
    }
    uint8_t found[4]; int nf = 0;
    for (int k = 0; k < 4; ++k) {
        const int vx = x * LIGHT_CELL + 4 + 8 * (k & 1), vz = z * LIGHT_CELL + 4 + 8 * (k >> 1);
        for (int vy = y * LIGHT_CELL + LIGHT_CELL - 1; vy >= y * LIGHT_CELL; vy -= 2) {
            uint8_t m = w.get(vx, vy, vz);
            if (m) { found[nf++] = m; break; }
        }
    }
    if (!nf) return 0;
    int best = 0, bestN = 0;
    for (int i = 0; i < nf; ++i) { int c = 0; for (int j = 0; j < nf; ++j) c += found[j] == found[i]; if (c > bestN) { bestN = c; best = i; } }
    return found[best];
}
}

void fillTransmittance(const VoxelWorld& w, ivec3 c0, ivec3 c1, TransField& T, int threads) {
    if (threads <= 0) threads = std::max(1u, std::thread::hardware_concurrency());
    for (int bz = c0.z / LIGHT_BLOCK; bz <= (c1.z - 1) / LIGHT_BLOCK; ++bz) for (int bx = c0.x / LIGHT_BLOCK; bx <= (c1.x - 1) / LIGHT_BLOCK; ++bx) T.column(bx, bz);
    std::atomic<int> zi{c0.z};
    auto work = [&]() {
        for (int z; (z = zi++) < c1.z;)
            for (int y = c0.y; y < c1.y; ++y) for (int x = c0.x; x < c1.x; ++x) {
                // most of the land is solid rock or open air through and through: no need to count voxels there
                uint32_t c = w.coarse[w.coarseIndex(x >> 2, y >> 2, z >> 2)];
                uint8_t t, m = 0;
                if (entryEmpty(c)) t = 255;
                else { const float ft = cellT(w, x, y, z); t = (uint8_t)(255.f * ft + 0.5f); m = cellMat(w, x, y, z, ft); }
                T.col[(size_t)(z / LIGHT_BLOCK) * T.bx + x / LIGHT_BLOCK][TransField::at(x, y, z, T.wc.y)] = t;
                T.mat[(size_t)(z / LIGHT_BLOCK) * T.bx + x / LIGHT_BLOCK][TransField::at(x, y, z, T.wc.y)] = m;
            }
    };
    std::vector<std::thread> th;
    for (int i = 0; i < threads; ++i) th.emplace_back(work);
    for (auto& t : th) t.join();
}

int bakeLightBlock(const TransField& Tg, const std::vector<LightSource>& lights, ivec3 block, std::vector<uint8_t>& out) {
    const ivec3 wc = Tg.wc;
    const int M = 26;     // margin of context: light does not reach further in amounts that matter
    ivec3 i0 = block * LIGHT_BLOCK, i1 = min(i0 + LIGHT_BLOCK, wc);
    ivec3 d0 = max(i0 - M, ivec3(0)), d1 = min(i1 + M, wc);
    static thread_local Field F;
    static float pw[256];
    static std::once_flag once;
    std::call_once(once, []() { for (int i = 0; i < 256; ++i) pw[i] = std::pow(i / 255.f, 0.7f); });
    auto tg = [&](int x, int y, int z) { return Tg.get(x, y, z); };
    // Most blocks are solid rock or open air through and through: find that out before setting anything up.
    bool allSolid = true, allOpen = true;
    for (int z = d0.z; z < d1.z && (allSolid || allOpen); ++z) for (int x = d0.x; x < d1.x && (allSolid || allOpen); ++x) {
        const std::vector<uint8_t>& col = Tg.col[(size_t)(z / LIGHT_BLOCK) * Tg.bx + x / LIGHT_BLOCK];
        if (col.empty()) { allSolid = false; continue; }
        const uint8_t* c = &col[TransField::at(x, 0, z, wc.y)];
        for (int y = d0.y; y < d1.y; ++y) { uint8_t t = c[(size_t)y * LIGHT_BLOCK]; allSolid &= t == 0; allOpen &= t == 255; }
    }
    bool lit = false;
    for (const auto& L : lights) {
        ivec3 c = ivec3(floor(L.pos * VOXELS_PER_METER / (float)LIGHT_CELL));
        if (all(greaterThanEqual(c, d0)) && all(lessThan(c, d1))) { lit = true; break; }
    }
    out.assign(LIGHT_BLOCK_BYTES, 0);
    if (allSolid) return 0;
    if (allOpen && !lit) {                               // open air: under open sky unless something stands above it
        bool skyFull = true;
        for (int z = d0.z; z < d1.z && skyFull; ++z) for (int x = d0.x; x < d1.x && skyFull; ++x) {
            const std::vector<uint8_t>& col = Tg.col[(size_t)(z / LIGHT_BLOCK) * Tg.bx + x / LIGHT_BLOCK];
            if (col.empty()) continue;
            const uint8_t* c = &col[TransField::at(x, 0, z, wc.y)];
            for (int y = d1.y; y < wc.y; ++y) if (c[(size_t)y * LIGHT_BLOCK] != 255) { skyFull = false; break; }
        }
        if (skyFull) return 1;
    }
    F.init(d0, d1);
    for (int z = d0.z; z < d1.z; ++z) for (int y = d0.y; y < d1.y; ++y) for (int x = d0.x; x < d1.x; ++x)
    { size_t i = F.idx(x - d0.x, y - d0.y, z - d0.z); F.T[i] = tg(x, y, z) / 255.f; F.M[i] = Tg.getMat(x, y, z); }
    // sky light straight down each column, from the top of the world
    bool skyFull = true;
    for (int z = d0.z; z < d1.z; ++z) for (int x = d0.x; x < d1.x; ++x) {
        float s = 1.f;
        for (int y = wc.y - 1; y >= d0.y && s > 0.02f; --y) {
            s *= pw[tg(x, y, z)];
            if (y < d1.y) {
                size_t i = F.idx(x - d0.x, y - d0.y, z - d0.z);
                F.sky[i] = s;
                if (s > 0.02f) F.q.push_back((uint32_t)i);
            }
        }
        skyFull &= s >= 0.999f;
    }
    if (allOpen && skyFull && !lit) return 1;
    F.relax(F.sky, 0.80f);
    F.bounceLight();
    if (lit) for (int ch = 0; ch < 3; ++ch) { F.seedLights(lights, ch); F.relax(F.blk[ch], 0.86f); }
    bool dark = true;
    for (int z = i0.z; z < i1.z; ++z) for (int y = i0.y; y < i1.y; ++y) for (int x = i0.x; x < i1.x; ++x) {
        uint8_t* t = &out[4 * ((size_t)(x - i0.x) + (size_t)LIGHT_BLOCK * ((y - i0.y) + (size_t)LIGHT_BLOCK * (z - i0.z)))];
        F.texel(x - d0.x, y - d0.y, z - d0.z, t, t + LIGHT_BLOCK_TEXELS * 4);
        dark &= (t[0] | t[1] | t[2] | t[3]) == 0;
    }
    return dark ? 0 : 2;
}

LightPatch relightBox(const VoxelWorld& w, const std::vector<LightSource>& lights, const LightVolume& lv, ivec3 voxMin, ivec3 voxMax) {
    const int R = 20;     // cells around the edit whose light is recomputed
    LightPatch P;
    ivec3 lo = max(lv.validMin, ivec3(0)), hi = min(lv.validMax, lv.world);
    P.c0 = max(voxMin / LIGHT_CELL - R, lo);
    P.c1 = min(voxMax / LIGHT_CELL + 1 + R, hi);
    if (any(greaterThanEqual(P.c0, P.c1))) { P.c1 = P.c0; return P; }
    ivec3 d0 = max(P.c0 - 1, lo), d1 = min(P.c1 + 1, hi);
    Field F;
    F.init(d0, d1);
    for (int z = d0.z; z < d1.z; ++z) for (int y = d0.y; y < d1.y; ++y) for (int x = d0.x; x < d1.x; ++x)
    { size_t i = F.idx(x - d0.x, y - d0.y, z - d0.z); F.T[i] = cellT(w, x, y, z); F.M[i] = cellMat(w, x, y, z, F.T[i]); }
    auto stored = [&](int x, int y, int z, int k) { float v = lv.rgba[lv.at(x, y, z) + k] / 255.f; v *= v; return k < 3 ? v * 4.f : v; };
    auto inner = [&](int x, int y, int z) { return x >= P.c0.x && y >= P.c0.y && z >= P.c0.z && x < P.c1.x && y < P.c1.y && z < P.c1.z; };
    // the shell keeps its light and feeds the inside
    std::vector<uint32_t> shell;
    for (int z = d0.z; z < d1.z; ++z) for (int y = d0.y; y < d1.y; ++y) for (int x = d0.x; x < d1.x; ++x) {
        if (inner(x, y, z)) continue;
        size_t i = F.idx(x - d0.x, y - d0.y, z - d0.z);
        if (F.T[i] < 0.5f) continue;                 // solid shell cells hold filtered values, not light
        F.sky[i] = stored(x, y, z, 3);
        for (int k = 0; k < 3; ++k) F.blk[k][i] = stored(x, y, z, k);
        shell.push_back((uint32_t)i);
    }
    // sky light straight down from the top of the box
    for (int z = P.c0.z; z < P.c1.z; ++z) for (int x = P.c0.x; x < P.c1.x; ++x) {
        float s = d1.y > P.c1.y ? stored(x, P.c1.y, z, 3) : ((P.c1.y >= lv.world.y || (float)P.c1.y >= lv.deep) ? 1.f : 0.f);
        if (d1.y > P.c1.y && F.T[F.idx(x - d0.x, P.c1.y - d0.y, z - d0.z)] < 0.5f) s = 0.f;
        for (int y = P.c1.y - 1; y >= P.c0.y && s > 0.02f; --y) {
            size_t i = F.idx(x - d0.x, y - d0.y, z - d0.z);
            s *= std::pow(F.T[i], 0.7f);
            F.sky[i] = s;
            if (s > 0.02f) F.q.push_back((uint32_t)i);
        }
    }
    for (uint32_t i : shell) if (F.sky[i] > 0.02f) F.q.push_back(i);
    F.relax(F.sky, 0.80f);
    F.bounceLight();        // from the surfaces inside the box and its shell; what came from further off is small
    for (int ch = 0; ch < 3; ++ch) {
        for (uint32_t i : shell) if (F.blk[ch][i] > 0.02f) F.q.push_back(i);
        F.seedLights(lights, ch);
        F.relax(F.blk[ch], 0.86f);
    }
    ivec3 n = P.c1 - P.c0;
    P.rgba.resize((size_t)n.x * n.y * n.z * 4);
    P.bounce.resize(P.rgba.size());
    for (int z = P.c0.z; z < P.c1.z; ++z) for (int y = P.c0.y; y < P.c1.y; ++y) for (int x = P.c0.x; x < P.c1.x; ++x) {
        const size_t o = 4 * ((size_t)(x - P.c0.x) + (size_t)n.x * ((y - P.c0.y) + (size_t)n.y * (z - P.c0.z)));
        F.texel(x - d0.x, y - d0.y, z - d0.z, &P.rgba[o], &P.bounce[o]);
    }
    return P;
}

void applyLightPatch(LightVolume& lv, LightStore& store, const LightPatch& p) {
    ivec3 n = p.c1 - p.c0;
    if (n.x <= 0 || p.rgba.empty()) return;
    for (int z = p.c0.z; z < p.c1.z; ++z) for (int y = p.c0.y; y < p.c1.y; ++y) for (int x = p.c0.x; x < p.c1.x; ++x) {
        if (!lv.valid(ivec3(x, y, z))) continue;
        const size_t o = 4 * ((size_t)(x - p.c0.x) + (size_t)n.x * ((y - p.c0.y) + (size_t)n.y * (z - p.c0.z)));
        memcpy(&lv.rgba[lv.at(x, y, z)], &p.rgba[o], 4);
        if (!p.bounce.empty()) memcpy(&lv.bounce[lv.at(x, y, z)], &p.bounce[o], 4);
    }
    // keep the relit blocks, so the change survives the window moving away and back
    const size_t N = LIGHT_BLOCK_BYTES;
    ivec3 b0 = p.c0 / LIGHT_BLOCK, b1 = (p.c1 - 1) / LIGHT_BLOCK;
    std::lock_guard<std::mutex> lk(store.mutex);
    for (int bz = b0.z; bz <= b1.z; ++bz) for (int by = b0.y; by <= b1.y; ++by) for (int bx = b0.x; bx <= b1.x; ++bx) {
        ivec3 c0 = ivec3(bx, by, bz) * LIGHT_BLOCK;
        if (!lv.valid(c0) || !lv.valid(c0 + LIGHT_BLOCK - 1)) continue;
        std::vector<uint8_t>& blk = store.edited[store.index(ivec3(bx, by, bz))];
        blk.resize(N);
        for (int z = 0; z < LIGHT_BLOCK; ++z) for (int y = 0; y < LIGHT_BLOCK; ++y)
        {
            const size_t row = 4 * ((size_t)LIGHT_BLOCK * (y + (size_t)LIGHT_BLOCK * z));
            memcpy(&blk[row], &lv.rgba[lv.at(c0.x, c0.y + y, c0.z + z)], (size_t)LIGHT_BLOCK * 4);
            memcpy(&blk[LIGHT_BLOCK_TEXELS * 4 + row], &lv.bounce[lv.at(c0.x, c0.y + y, c0.z + z)], (size_t)LIGHT_BLOCK * 4);
        }
    }
}
