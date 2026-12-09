#include "world/VoxelWorld.h"
#include "world/Materials.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <atomic>
#include <thread>

void VoxelWorld::init(glm::ivec3 d) {
    dim = d;
    cdim = d / COARSE_VOX;
    coarse.assign((size_t)cdim.x * cdim.y * cdim.z, 0u);
    pages.assign(512, 0u);
    bricks.assign(512, 0u);
    fineBits.assign(FINE_WORDS, 0u);
    fineOf.assign(1, 0u);
    freeFine.clear();
    fineStart = 0;
    clearDirty();
}

bool VoxelWorld::solid(int x, int y, int z) const { return matSolid(get(x, y, z)); }

uint32_t VoxelWorld::addPage(const uint32_t* entries) {
    std::lock_guard<std::mutex> lk(allocMutex);
    uint32_t idx = (uint32_t)(pages.size() / 512);
    pages.insert(pages.end(), entries, entries + 512);
    return idx;
}
uint32_t VoxelWorld::addFine(const uint32_t* bits) {
    std::lock_guard<std::mutex> lk(allocMutex);
    if (!freeFine.empty()) {
        uint32_t idx = freeFine.back(); freeFine.pop_back();
        memcpy(&fineBits[(size_t)idx * FINE_WORDS], bits, FINE_WORDS * 4);
        return idx;
    }
    uint32_t idx = (uint32_t)(fineBits.size() / FINE_WORDS);
    fineBits.insert(fineBits.end(), bits, bits + FINE_WORDS);
    return idx;
}
uint32_t VoxelWorld::addBrick(const uint8_t* data) {
    std::lock_guard<std::mutex> lk(allocMutex);
    if (!freeBricks.empty()) {
        uint32_t idx = freeBricks.back(); freeBricks.pop_back();
        memcpy(&bricks[(size_t)idx * 512], data, 512);
        updateBrickMask(idx);
        return idx;
    }
    uint32_t idx = (uint32_t)(bricks.size() / 512);
    bricks.insert(bricks.end(), data, data + 512);
    masks.resize((size_t)(idx + 1) * MASK_WORDS, 0u);
    if (fineOf.size() <= idx) fineOf.resize((size_t)idx + 1, 0u);
    updateBrickMask(idx);
    return idx;
}

void VoxelWorld::releaseEmptyBricks() {
    if (dirtyBricks.empty()) return;
    if (brickOwner.size() < brickCount()) {
        brickOwner.assign(brickCount() + 65536, 0xFFFFFFFFu);
        for (size_t i = 512; i < pages.size(); ++i) { uint32_t e = pages[i]; if (!entryEmpty(e) && !(e & SOLID_BIT) && e < brickOwner.size()) brickOwner[e] = (uint32_t)i; }
    }
    for (uint32_t b : dirtyBricks) {
        if (b == 0 || b >= brickOwner.size()) continue;
        const uint64_t* q = reinterpret_cast<const uint64_t*>(&bricks[(size_t)b * 512]);
        bool empty = true;
        for (int i = 0; i < 64 && empty; ++i) empty = q[i] == 0;
        uint32_t owner = brickOwner[b];
        if (!empty || owner == 0xFFFFFFFFu || pages[owner] != b) continue;
        pages[owner] = EMPTY_BIT | 1u;
        dirtyPages.push_back(owner / 512);
        brickOwner[b] = 0xFFFFFFFFu;
        if (!(b < fineOf.size() && fineOf[b])) freeBricks.push_back(b);   // a fine brick's slot is tied to its index and is not reused
    }
}

void VoxelWorld::set(int x, int y, int z, uint8_t m) {
    if (!inBounds(x, y, z)) return;
    int ci = coarseIndex(x >> 6, y >> 6, z >> 6);
    uint32_t c = coarse[ci];
    if (entryEmpty(c) || (c & SOLID_BIT)) {
        bool wasEmpty = entryEmpty(c);
        uint8_t cur = wasEmpty ? 0 : (uint8_t)(c & 0xFF);
        if (cur == m) return;
        uint32_t fill[512];
        for (auto& f : fill) f = wasEmpty ? 0u : c;  // empty stays empty, uniform becomes uniform bricks
        c = addPage(fill);
        coarse[ci] = c;
        coarseDirty = true;
        structureGrew = true;
        if (wasEmpty && distancesValid) onCoarseFilled(x >> 6, y >> 6, z >> 6);
    }
    size_t pi = (size_t)c * 512 + localIndex((x >> 3) & 7, (y >> 3) & 7, (z >> 3) & 7);
    uint32_t b = pages[pi];
    if (entryEmpty(b) || (b & SOLID_BIT)) {
        bool wasEmpty = entryEmpty(b);
        uint8_t cur = wasEmpty ? 0 : (uint8_t)(b & 0xFF);
        if (cur == m) return;
        uint8_t fill[512];
        memset(fill, cur, 512);
        b = addBrick(fill);
        pages[pi] = b;
        if (b < brickOwner.size()) brickOwner[b] = (uint32_t)pi; else if (!brickOwner.empty()) brickOwner.clear();   // rebuilt on demand
        dirtyPages.push_back(c);
        structureGrew = true;
        if (wasEmpty && distancesValid) onBrickFilled(x >> 3, y >> 3, z >> 3);
    }
    uint8_t& v = bricks[(size_t)b * 512 + localIndex(x & 7, y & 7, z & 7)];
    if (v != m) {
        v = m;   // the occupancy mask is refreshed once per frame by the renderer
        if (b < fineOf.size() && fineOf[b]) {      // an edit replaces all eight parts of the voxel
            uint32_t f = fineOf[b];
            uint32_t* fb = &fineBits[(size_t)f * FINE_WORDS];
            int fx = (x & 7) * 2, fy = (y & 7) * 2, fz = (z & 7) * 2;
            for (int k = 0; k < 4; ++k) {
                int i = fx + (fy + (k & 1)) * 16 + (fz + (k >> 1)) * 256;
                if (m) fb[i >> 5] |= 3u << (i & 31); else fb[i >> 5] &= ~(3u << (i & 31));
            }
            dirtyFine.push_back(f);
        }
        dirtyBricks.push_back(b);
        ++editVersion;
    }
}

void VoxelWorld::reserveForEdits() {
    bricks.reserve(bricks.size() + (size_t)40000 * 512);
    masks.reserve(bricks.capacity() / 512 * MASK_WORDS + MASK_WORDS);
    fineOf.reserve(bricks.capacity() / 512 + 1);
    pages.reserve(pages.size() + (size_t)1024 * 512);
}
bool VoxelWorld::editHeadroom() const {
    return bricks.capacity() - bricks.size() >= (size_t)6000 * 512 && pages.capacity() - pages.size() >= (size_t)64 * 512 &&
           masks.capacity() >= (bricks.size() / 512 + 6000) * MASK_WORDS && fineOf.capacity() >= bricks.size() / 512 + 6000;
}

void VoxelWorld::updateBrickMask(uint32_t b) {
    const uint8_t* p = &bricks[(size_t)b * 512];
    uint32_t lo = 0, hi = 0;
    for (int i = 0; i < 512; ++i) {
        if (!p[i]) continue;
        int x = i & 7, y = (i >> 3) & 7, z = i >> 6;
        int bit = (x >> 1) + (y >> 1) * 4 + (z >> 1) * 16;
        if (bit < 32) lo |= 1u << bit; else hi |= 1u << (bit - 32);
    }
    uint32_t* mk = &masks[(size_t)b * MASK_WORDS];
    mk[0] = lo; mk[1] = hi;
}

void VoxelWorld::computeMasks(int threads) {
    if (threads <= 0) threads = std::max(1u, std::thread::hardware_concurrency());
    size_t n = brickCount();
    masks.assign(n * MASK_WORDS, 0u);
    fineOf.resize(n, 0u);
    std::atomic<size_t> next{0};
    auto work = [&]() { for (size_t b; (b = next.fetch_add(4096)) < n;) for (size_t i = b; i < std::min(n, b + 4096); ++i) updateBrickMask((uint32_t)i); };
    std::vector<std::thread> th;
    for (int i = 0; i < threads; ++i) th.emplace_back(work);
    for (auto& t : th) t.join();
}

int VoxelWorld::brickSolidCount(int bx, int by, int bz) const {
    int cx = bx >> 3, cy = by >> 3, cz = bz >> 3;
    if (cx < 0 || cy < 0 || cz < 0 || cx >= cdim.x || cy >= cdim.y || cz >= cdim.z) return 0;
    uint32_t c = coarse[coarseIndex(cx, cy, cz)];
    if (entryEmpty(c)) return 0;
    if (c & SOLID_BIT) return matSolid((uint8_t)c) ? 512 : 0;
    uint32_t b = pages[(size_t)c * 512 + localIndex(bx & 7, by & 7, bz & 7)];
    if (entryEmpty(b)) return 0;
    if (b & SOLID_BIT) return matSolid((uint8_t)b) ? 512 : 0;
    const uint8_t* p = &bricks[(size_t)b * 512];
    int n = 0;
    for (int i = 0; i < 512; ++i) n += (p[i] != 0) ? ((materials()[p[i]].flags & MF_SOLID) ? 2 : 1) : 0;
    return n / 2;
}

// A brick that was empty now holds voxels: shrink the leap distances stored around it.
void VoxelWorld::onBrickFilled(int bx, int by, int bz) {
    glm::ivec3 bd = dim / 8;
    for (int z = std::max(bz - 7, 0); z <= std::min(bz + 7, bd.z - 1); ++z)
        for (int y = std::max(by - 7, 0); y <= std::min(by + 7, bd.y - 1); ++y)
            for (int x = std::max(bx - 7, 0); x <= std::min(bx + 7, bd.x - 1); ++x) {
                uint32_t c = coarse[coarseIndex(x >> 3, y >> 3, z >> 3)];
                if (entryEmpty(c) || (c & SOLID_BIT)) continue;
                uint32_t& e = pages[(size_t)c * 512 + localIndex(x & 7, y & 7, z & 7)];
                if ((e & 0xC0000000u) != EMPTY_BIT) continue;
                uint32_t d = (uint32_t)std::max(std::abs(x - bx), std::max(std::abs(y - by), std::abs(z - bz)));
                if ((e & 0xFFu) > d) { e = EMPTY_BIT | d; dirtyPages.push_back(c); }
            }
    // the wide flat leaps of the same layer (bits 8-11)
    for (int z = std::max(bz - 15, 0); z <= std::min(bz + 15, bd.z - 1); ++z)
        for (int x = std::max(bx - 15, 0); x <= std::min(bx + 15, bd.x - 1); ++x) {
            uint32_t c = coarse[coarseIndex(x >> 3, by >> 3, z >> 3)];
            if (entryEmpty(c) || (c & SOLID_BIT)) continue;
            uint32_t& e = pages[(size_t)c * 512 + localIndex(x & 7, by & 7, z & 7)];
            if ((e & 0xC0000000u) != EMPTY_BIT) continue;
            uint32_t d = (uint32_t)std::max(std::abs(x - bx), std::abs(z - bz));
            if (((e >> 8) & 15u) > d) { e = (e & ~0xF00u) | (d << 8); dirtyPages.push_back(c); }
        }
}
void VoxelWorld::onCoarseFilled(int cx, int cy, int cz) {
    for (int z = std::max(cz - 7, 0); z <= std::min(cz + 7, cdim.z - 1); ++z)
        for (int y = std::max(cy - 7, 0); y <= std::min(cy + 7, cdim.y - 1); ++y)
            for (int x = std::max(cx - 7, 0); x <= std::min(cx + 7, cdim.x - 1); ++x) {
                uint32_t& e = coarse[coarseIndex(x, y, z)];
                if ((e & 0xC0000000u) != EMPTY_BIT) continue;
                uint32_t d = (uint32_t)std::max(std::abs(x - cx), std::max(std::abs(y - cy), std::abs(z - cz)));
                if ((e & 0xFFu) > d) e = EMPTY_BIT | d;
            }
    for (int z = std::max(cz - 15, 0); z <= std::min(cz + 15, cdim.z - 1); ++z)
        for (int x = std::max(cx - 15, 0); x <= std::min(cx + 15, cdim.x - 1); ++x) {
            uint32_t& e = coarse[coarseIndex(x, cy, z)];
            if ((e & 0xC0000000u) != EMPTY_BIT) continue;
            uint32_t d = (uint32_t)std::max(std::abs(x - cx), std::abs(z - cz));
            if (((e >> 8) & 15u) > d) e = (e & ~0xF00u) | (d << 8);
        }
    coarseDirty = true;
}

// Chebyshev distance transform of a binary grid (0 where occupied), capped at 8.
// With flat set, only x and z are swept and the cap is 15: the distance within each horizontal layer.
static void chebyshev(std::vector<uint8_t>& d, glm::ivec3 n, int threads, bool flat = false) {
    const int cap = flat ? 15 : 8;
    std::vector<uint8_t> tmp(d.size());
    auto idx = [&](int x, int y, int z) { return (size_t)x + (size_t)n.x * ((size_t)y + (size_t)n.y * z); };
    for (int axis = 0; axis < 3; ++axis) {
        if (flat && axis == 1) continue;
        std::atomic<int> zi{0};
        auto work = [&]() {
            for (int z; (z = zi++) < n.z;)
                for (int y = 0; y < n.y; ++y) for (int x = 0; x < n.x; ++x) {
                    int p[3] = { x, y, z };
                    int best = d[idx(x, y, z)];
                    for (int k = 1; k < best && k < cap; ++k) {
                        for (int sgn = -1; sgn <= 1; sgn += 2) {
                            int q[3] = { x, y, z };
                            q[axis] = p[axis] + sgn * k;
                            if (q[axis] < 0 || q[axis] >= n[axis]) continue;
                            int v = std::max<int>(d[idx(q[0], q[1], q[2])], k);
                            if (v < best) best = v;
                        }
                    }
                    tmp[idx(x, y, z)] = (uint8_t)best;
                }
        };
        std::vector<std::thread> th;
        for (int i = 0; i < threads; ++i) th.emplace_back(work);
        for (auto& t : th) t.join();
        d.swap(tmp);
    }
}

void VoxelWorld::compactRegion(glm::ivec3 mn, glm::ivec3 mx) {
    glm::ivec3 bd = dim / 8;
    glm::ivec3 b0 = glm::clamp(mn >> 3, glm::ivec3(0), bd - 1), b1 = glm::clamp(mx >> 3, glm::ivec3(0), bd - 1);
    auto entry = [&](int x, int y, int z) -> uint32_t* {
        uint32_t c = coarse[coarseIndex(x >> 3, y >> 3, z >> 3)];
        if (entryEmpty(c) || (c & SOLID_BIT)) return nullptr;
        return &pages[(size_t)c * 512 + localIndex(x & 7, y & 7, z & 7)];
    };
    for (int z = b0.z; z <= b1.z; ++z) for (int y = b0.y; y <= b1.y; ++y) for (int x = b0.x; x <= b1.x; ++x) {
        uint32_t* e = entry(x, y, z);
        if (!e || entryEmpty(*e) || (*e & SOLID_BIT)) continue;
        uint32_t b = *e;
        const uint64_t* q = reinterpret_cast<const uint64_t*>(&bricks[(size_t)b * 512]);
        bool empty = true;
        for (int i = 0; i < 64 && empty; ++i) empty = q[i] == 0;
        if (!empty) continue;
        *e = EMPTY_BIT | 1u;
        if (b < brickOwner.size()) brickOwner[b] = 0xFFFFFFFFu;
        freeBricks.push_back(b);
        dirtyBricks.push_back(b);
        dirtyPages.push_back(coarse[coarseIndex(x >> 3, y >> 3, z >> 3)]);
    }
    // Distances are valid up to 8 cells, so a 16-cell margin of context is enough to rewrite an 8-cell margin.
    glm::ivec3 g0 = glm::max(b0 - 16, glm::ivec3(0)), g1 = glm::min(b1 + 16, bd - 1), n = g1 - g0 + 1;
    std::vector<uint8_t> d((size_t)n.x * n.y * n.z, 8);
    auto di = [&](int x, int y, int z) { return (size_t)(x - g0.x) + (size_t)n.x * ((size_t)(y - g0.y) + (size_t)n.y * (z - g0.z)); };
    for (int z = g0.z; z <= g1.z; ++z) for (int y = g0.y; y <= g1.y; ++y) for (int x = g0.x; x <= g1.x; ++x) {
        uint32_t c = coarse[coarseIndex(x >> 3, y >> 3, z >> 3)];
        if (entryEmpty(c)) continue;
        if ((c & SOLID_BIT) || !entryEmpty(pages[(size_t)c * 512 + localIndex(x & 7, y & 7, z & 7)])) d[di(x, y, z)] = 0;
    }
    chebyshev(d, n, std::max(1u, std::min(4u, std::thread::hardware_concurrency() / 2)));
    glm::ivec3 w0 = glm::max(b0 - 8, glm::ivec3(0)), w1 = glm::min(b1 + 8, bd - 1);
    for (int z = w0.z; z <= w1.z; ++z) for (int y = w0.y; y <= w1.y; ++y) for (int x = w0.x; x <= w1.x; ++x) {
        uint32_t* e = entry(x, y, z);
        if (!e || !entryEmpty(*e)) continue;
        uint32_t v = EMPTY_BIT | std::max<uint32_t>(1, d[di(x, y, z)]);
        if (*e != v) { *e = v; dirtyPages.push_back(coarse[coarseIndex(x >> 3, y >> 3, z >> 3)]); }
    }
}

void VoxelWorld::computeDistanceField(int threads) {
    if (threads <= 0) threads = std::max(1u, std::thread::hardware_concurrency());
    // coarse level
    {
        std::vector<uint8_t> d(coarse.size());
        for (size_t i = 0; i < coarse.size(); ++i) d[i] = entryEmpty(coarse[i]) ? 8 : 0;
        std::vector<uint8_t> flat(coarse.size());
        for (size_t i = 0; i < coarse.size(); ++i) flat[i] = entryEmpty(coarse[i]) ? 15 : 0;
        chebyshev(d, cdim, threads);
        chebyshev(flat, cdim, threads, true);
        // low byte: empty cube around the cell; bits 8-11: empty square within the cell's own layer, which is
        // what a ray skimming over the ground or the treetops can use
        for (size_t i = 0; i < coarse.size(); ++i) if (entryEmpty(coarse[i])) coarse[i] = EMPTY_BIT | d[i] | ((uint32_t)flat[i] << 8);
    }
    // brick level (global grid so leaps may cross page boundaries)
    glm::ivec3 bd = dim / 8;
    std::vector<uint8_t> d((size_t)bd.x * bd.y * bd.z, 8);
    auto bidx = [&](int x, int y, int z) { return (size_t)x + (size_t)bd.x * ((size_t)y + (size_t)bd.y * z); };
    for (int cz = 0; cz < cdim.z; ++cz) for (int cy = 0; cy < cdim.y; ++cy) for (int cx = 0; cx < cdim.x; ++cx) {
        uint32_t c = coarse[coarseIndex(cx, cy, cz)];
        if (entryEmpty(c)) continue;
        for (int z = 0; z < 8; ++z) for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
            bool empty = !(c & SOLID_BIT) && entryEmpty(pages[(size_t)c * 512 + localIndex(x, y, z)]);
            if (!empty) d[bidx(cx * 8 + x, cy * 8 + y, cz * 8 + z)] = 0;
        }
    }
    std::vector<uint8_t> flat(d.size());
    for (size_t i = 0; i < d.size(); ++i) flat[i] = d[i] ? 15 : 0;
    chebyshev(d, bd, threads);
    chebyshev(flat, bd, threads, true);
    for (int cz = 0; cz < cdim.z; ++cz) for (int cy = 0; cy < cdim.y; ++cy) for (int cx = 0; cx < cdim.x; ++cx) {
        uint32_t c = coarse[coarseIndex(cx, cy, cz)];
        if (entryEmpty(c) || (c & SOLID_BIT)) continue;
        for (int z = 0; z < 8; ++z) for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
            uint32_t& e = pages[(size_t)c * 512 + localIndex(x, y, z)];
            size_t bi = bidx(cx * 8 + x, cy * 8 + y, cz * 8 + z);
            if (entryEmpty(e)) e = EMPTY_BIT | std::max<uint32_t>(1, d[bi]) | ((uint32_t)flat[bi] << 8);
        }
    }
    distancesValid = true;
}

RayHit VoxelWorld::raycast(glm::vec3 o, glm::vec3 d, float maxDist, bool collidableOnly) const {
    RayHit h;
    glm::vec3 ro = o * VOXELS_PER_METER;
    float len = glm::length(d);
    if (len < 1e-8f) return h;
    glm::vec3 rd = d / len;
    float tMax = maxDist * VOXELS_PER_METER;
    glm::ivec3 v = glm::ivec3(glm::floor(ro));
    glm::ivec3 step(rd.x > 0 ? 1 : -1, rd.y > 0 ? 1 : -1, rd.z > 0 ? 1 : -1);
    glm::vec3 inv(1.f / (std::fabs(rd.x) > 1e-9f ? rd.x : 1e-9f),
                  1.f / (std::fabs(rd.y) > 1e-9f ? rd.y : 1e-9f),
                  1.f / (std::fabs(rd.z) > 1e-9f ? rd.z : 1e-9f));
    glm::vec3 tDelta = glm::abs(inv);
    glm::vec3 tNext;
    for (int i = 0; i < 3; ++i) tNext[i] = ((float)v[i] + (step[i] > 0 ? 1.f : 0.f) - ro[i]) * inv[i];
    glm::ivec3 n(0);
    float t = 0;
    int maxIter = (int)(tMax * 3) + 8;
    for (int it = 0; it < maxIter && t <= tMax; ++it) {
        // Skip quickly through empty coarse cells / bricks.
        if (inBounds(v.x, v.y, v.z)) {
            uint8_t m = get(v.x, v.y, v.z);
            if (m && (!collidableOnly || matSolid(m))) {
                h.hit = true; h.t = t / VOXELS_PER_METER; h.voxel = v; h.normal = n; h.mat = m;
                h.pos = (ro + rd * t) / VOXELS_PER_METER;
                return h;
            }
        } else if ((v.y < 0 && step.y < 0) || (v.y >= dim.y && step.y > 0) ||
                   (v.x < 0 && step.x < 0) || (v.x >= dim.x && step.x > 0) ||
                   (v.z < 0 && step.z < 0) || (v.z >= dim.z && step.z > 0)) {
            break;
        }
        int a = (tNext.x < tNext.y) ? (tNext.x < tNext.z ? 0 : 2) : (tNext.y < tNext.z ? 1 : 2);
        v[a] += step[a];
        t = tNext[a];
        tNext[a] += tDelta[a];
        n = glm::ivec3(0); n[a] = -step[a];
    }
    return h;
}

static const uint32_t kMagic = 0x56585732; // "VXW2"

bool VoxelWorld::save(const std::string& path, const std::vector<uint8_t>& extra) const {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    uint64_t hdr[6] = { kMagic, (uint64_t)dim.x, (uint64_t)dim.y, (uint64_t)dim.z, pages.size(), bricks.size() };
    uint64_t ex = extra.size();
    fwrite(hdr, sizeof(hdr), 1, f);
    fwrite(&ex, 8, 1, f);
    fwrite(coarse.data(), 4, coarse.size(), f);
    fwrite(pages.data(), 4, pages.size(), f);
    fwrite(bricks.data(), 1, bricks.size(), f);
    uint64_t nf = fineBits.size(), no = fineOf.size();
    fwrite(&nf, 8, 1, f); fwrite(&no, 8, 1, f);
    fwrite(fineBits.data(), 4, fineBits.size(), f);
    fwrite(fineOf.data(), 4, fineOf.size(), f);
    if (ex) fwrite(extra.data(), 1, ex, f);
    fclose(f);
    return true;
}

bool VoxelWorld::load(const std::string& path, std::vector<uint8_t>& extra) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    uint64_t hdr[6], ex = 0;
    bool ok = fread(hdr, sizeof(hdr), 1, f) == 1 && hdr[0] == kMagic && fread(&ex, 8, 1, f) == 1;
    if (ok) {
        init(glm::ivec3((int)hdr[1], (int)hdr[2], (int)hdr[3]));
        distancesValid = true;
        pages.resize(hdr[4]);
        bricks.resize(hdr[5]);
        extra.resize(ex);
        ok = fread(coarse.data(), 4, coarse.size(), f) == coarse.size() &&
             fread(pages.data(), 4, pages.size(), f) == pages.size() &&
             fread(bricks.data(), 1, bricks.size(), f) == bricks.size();
        uint64_t nf = 0, no = 0;
        ok = ok && fread(&nf, 8, 1, f) == 1 && fread(&no, 8, 1, f) == 1;
        if (ok) {
            fineBits.resize(nf); fineOf.resize(no);
            ok = fread(fineBits.data(), 4, nf, f) == nf && fread(fineOf.data(), 4, no, f) == no;
        }
        fineStart = 0;
        for (size_t i = 0; ok && i < fineOf.size(); ++i) if (fineOf[i]) { fineStart = (uint32_t)i; break; }
        ok = ok && (ex == 0 || fread(extra.data(), 1, ex, f) == ex);
        if (ok) computeMasks();
    }
    fclose(f);
    return ok;
}
