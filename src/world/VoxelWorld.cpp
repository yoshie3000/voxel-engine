#include "world/VoxelWorld.h"
#include "world/Materials.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <atomic>
#include <thread>

bool RangeAlloc::take(uint32_t n, std::vector<std::pair<uint32_t, uint32_t>>& out) {
    if (n == 0) return true;
    if (freeCount < n) return false;
    for (auto it = runs.begin(); it != runs.end(); ++it)          // first run that holds all of it
        if (it->second >= n) {
            uint32_t s = it->first, len = it->second;
            runs.erase(it);
            if (len > n) runs[s + n] = len - n;
            out.push_back({ s, n });
            freeCount -= n;
            return true;
        }
    while (n > 0) {                                               // otherwise the longest runs first
        auto best = runs.begin();
        for (auto it = runs.begin(); it != runs.end(); ++it) if (it->second > best->second) best = it;
        uint32_t s = best->first, len = best->second, k = std::min(len, n);
        runs.erase(best);
        if (len > k) runs[s + k] = len - k;
        out.push_back({ s, k });
        freeCount -= k; n -= k;
    }
    return true;
}
uint32_t RangeAlloc::takeOne() {
    if (runs.empty()) return 0;
    auto it = std::prev(runs.end());                              // from the top, away from the long runs regions use
    uint32_t idx = it->first + it->second - 1;
    if (--it->second == 0) runs.erase(it);
    --freeCount;
    return idx;
}
void RangeAlloc::give(uint32_t start, uint32_t count) {
    if (!count) return;
    freeCount += count;
    auto next = runs.lower_bound(start);
    if (next != runs.begin()) {
        auto prev = std::prev(next);
        if (prev->first + prev->second == start) { start = prev->first; count += prev->second; runs.erase(prev); }
    }
    if (next != runs.end() && start + count == next->first) { count += next->second; runs.erase(next); }
    runs[start] = count;
}

void VoxelWorld::init(glm::ivec3 d, size_t brickCapacity, size_t fineCap, size_t pageCapacity) {
    dim = d;
    cdim = d / COARSE_VOX;
    coarse.assign((size_t)cdim.x * cdim.y * cdim.z, 0u);
    coarseLive.assign(coarse.size(), 1);
    brickCap = brickCapacity; pageCap = pageCapacity;
    fineCap = std::min(fineCap, brickCap - 2);
    fineStart = (uint32_t)(brickCap - fineCap);
    pages.alloc(pageCap * 512);
    pagesUsed = 1;
    pageHoles.clear();
    pageCell.assign(pageCap, 0u);
    bricks.alloc(brickCap * 512);
    masks.alloc(brickCap * MASK_WORDS);
    brickOwner.alloc(brickCap);
    fineBits.alloc((fineCap + 1) * FINE_WORDS);
    brickFree.reset(1, fineStart - 1);
    fineFree.reset(fineStart, (uint32_t)fineCap);
    distancesValid = false;
    editVersion = 0;
    clearDirty();
}

void VoxelWorld::initSketches(uint32_t colsX, uint32_t cols, uint32_t nStatic, uint32_t pool) {
    skColsX = colsX; skCols = cols; skTable = cols + (uint32_t)pageCap; skStatic = nStatic; skCap = nStatic + pool;
    sk.alloc((size_t)(skTable + skCap) * 4);
    skFree.reset(nStatic, pool);
    skUploads.clear();
}

bool VoxelWorld::solid(int x, int y, int z) const { return matSolid(get(x, y, z)); }

uint32_t VoxelWorld::addPage(const uint32_t* entries, uint32_t cell) {
    std::lock_guard<std::mutex> lk(allocMutex);
    uint32_t idx;
    if (!pageHoles.empty()) { idx = pageHoles.back(); pageHoles.pop_back(); }
    else if (pagesUsed >= pageCap) return 0;
    else idx = (uint32_t)pagesUsed++;
    memcpy(&pages[(size_t)idx * 512], entries, 512 * 4);
    pageCell[idx] = cell;
    return idx;
}
void VoxelWorld::freePage(uint32_t page) {
    if (page == 0 || page >= pagesUsed) return;
    std::lock_guard<std::mutex> lk(allocMutex);
    pageCell[page] = 0;
    pageHoles.push_back(page);
}
uint32_t VoxelWorld::addBrick(const uint8_t* data, bool fine) {
    uint32_t idx;
    {
        std::lock_guard<std::mutex> lk(allocMutex);
        idx = fine ? fineFree.takeOne() : brickFree.takeOne();
    }
    if (!idx) return 0;
    memcpy(&bricks[(size_t)idx * 512], data, 512);
    updateBrickMask(idx);
    return idx;
}
void VoxelWorld::freeBrick(uint32_t b) {
    if (b == 0 || b >= brickCap) return;
    brickOwner[b] = 0xFFFFFFFFu;
    std::lock_guard<std::mutex> lk(allocMutex);
    if (b >= fineStart) fineFree.give(b, 1); else brickFree.give(b, 1);
}

void VoxelWorld::releaseEmptyBricks() {
    if (dirtyBricks.empty()) return;
    for (uint32_t b : dirtyBricks) {
        if (b == 0 || b >= brickCap) continue;
        const uint64_t* q = reinterpret_cast<const uint64_t*>(&bricks[(size_t)b * 512]);
        bool empty = true;
        for (int i = 0; i < 64 && empty; ++i) empty = q[i] == 0;
        uint32_t owner = brickOwner[b];
        if (!empty || owner == 0xFFFFFFFFu || owner >= pagesUsed * 512 || pages[owner] != b) continue;
        pages[owner] = EMPTY_BIT | 1u;
        dirtyPages.push_back(owner / 512);
        freeBrick(b);
    }
}

void VoxelWorld::set(int x, int y, int z, uint8_t m) {
    if (!inBounds(x, y, z)) return;
    int ci = coarseIndex(x >> 6, y >> 6, z >> 6);
    if (!(coarseLive[ci] & 1)) return;           // land that is not loaded at full detail cannot be edited
    uint32_t c = coarse[ci];
    if (entryEmpty(c) || (c & SOLID_BIT)) {
        bool wasEmpty = entryEmpty(c);
        uint8_t cur = wasEmpty ? 0 : (uint8_t)(c & 0xFF);
        if (cur == m) return;
        uint32_t fill[512];
        for (auto& f : fill) f = wasEmpty ? 0u : c;  // empty stays empty, uniform becomes uniform bricks
        c = addPage(fill, (uint32_t)ci);
        if (!c) return;
        coarse[ci] = c;
        dirtyCoarse.push_back((uint32_t)ci);
        dirtyPages.push_back(c);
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
        if (!b) return;
        pages[pi] = b;
        brickOwner[b] = (uint32_t)pi;
        dirtyPages.push_back(c);
        structureGrew = true;
        if (wasEmpty && distancesValid) onBrickFilled(x >> 3, y >> 3, z >> 3);
    }
    uint8_t& v = bricks[(size_t)b * 512 + localIndex(x & 7, y & 7, z & 7)];
    if (v != m) {
        v = m;   // the occupancy mask is refreshed once per frame by the renderer
        coarseLive[ci] |= 2;
        if (uint32_t f = fineOf(b)) {              // an edit replaces all eight parts of the voxel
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
        editMin = glm::min(editMin, glm::ivec3(x, y, z)); editMax = glm::max(editMax, glm::ivec3(x, y, z));
        paintMin = glm::min(paintMin, glm::ivec3(x, y, z)); paintMax = glm::max(paintMax, glm::ivec3(x, y, z));
    }
}

int VoxelWorld::swayClasses = 3;

void VoxelWorld::updateBrickMask(uint32_t b) {
    // (materials drawn with a shape count as foliage here too: the tracer shapes voxels only in bricks this marks)
    static const struct SwayTable { uint8_t v[256]; SwayTable() { for (int i = 0; i < 256; ++i) { int c = matSway((uint8_t)i); v[i] = (uint8_t)((c && ((swayClasses >> (c - 1)) & 1)) || matShape((uint8_t)i) >= 0); } } } sway;
    const uint8_t* p = &bricks[(size_t)b * 512];
    uint64_t occ = 0, blown = 0;
    for (int i = 0; i < 512; ++i) {
        if (!p[i]) continue;
        int x = (i & 7) >> 1, y = ((i >> 3) & 7) >> 1, z = i >> 7;
        occ |= 1ull << (x + y * 4 + z * 16);
        if (!sway.v[p[i]]) continue;
        for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) {
            int nx = x + dx, nz = z + dz;
            if (nx >= 0 && nx < 4 && nz >= 0 && nz < 4) blown |= 1ull << (nx + y * 4 + nz * 16);
        }
    }
    uint32_t* mk = &masks[(size_t)b * MASK_WORDS];
    mk[0] = (uint32_t)occ; mk[1] = (uint32_t)(occ >> 32);
    mk[2] = (uint32_t)blown; mk[3] = (uint32_t)(blown >> 32);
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
                if ((e & 0xFFu) > d) { e = (e & ~0xFFu) | d; dirtyPages.push_back(c); coarseLive[coarseIndex(x >> 3, y >> 3, z >> 3)] |= 2; }
            }
    // the wide flat leaps of the same layer (bits 8-11)
    for (int z = std::max(bz - 15, 0); z <= std::min(bz + 15, bd.z - 1); ++z)
        for (int x = std::max(bx - 15, 0); x <= std::min(bx + 15, bd.x - 1); ++x) {
            uint32_t c = coarse[coarseIndex(x >> 3, by >> 3, z >> 3)];
            if (entryEmpty(c) || (c & SOLID_BIT)) continue;
            uint32_t& e = pages[(size_t)c * 512 + localIndex(x & 7, by & 7, z & 7)];
            if ((e & 0xC0000000u) != EMPTY_BIT) continue;
            uint32_t d = (uint32_t)std::max(std::abs(x - bx), std::abs(z - bz));
            if (((e >> 8) & 15u) > d) { e = (e & ~0xF00u) | (d << 8); dirtyPages.push_back(c); coarseLive[coarseIndex(x >> 3, by >> 3, z >> 3)] |= 2; }
        }
}
void VoxelWorld::onCoarseFilled(int cx, int cy, int cz) {
    for (int z = std::max(cz - 7, 0); z <= std::min(cz + 7, cdim.z - 1); ++z)
        for (int y = std::max(cy - 7, 0); y <= std::min(cy + 7, cdim.y - 1); ++y)
            for (int x = std::max(cx - 7, 0); x <= std::min(cx + 7, cdim.x - 1); ++x) {
                uint32_t& e = coarse[coarseIndex(x, y, z)];
                if ((e & 0xC0000000u) != EMPTY_BIT) continue;
                uint32_t d = (uint32_t)std::max(std::abs(x - cx), std::max(std::abs(y - cy), std::abs(z - cz)));
                if ((e & 0xFFu) > d) { e = (e & ~0xFFu) | d; dirtyCoarse.push_back((uint32_t)coarseIndex(x, y, z)); }
            }
    for (int z = std::max(cz - 15, 0); z <= std::min(cz + 15, cdim.z - 1); ++z)
        for (int x = std::max(cx - 15, 0); x <= std::min(cx + 15, cdim.x - 1); ++x) {
            uint32_t& e = coarse[coarseIndex(x, cy, z)];
            if ((e & 0xC0000000u) != EMPTY_BIT) continue;
            uint32_t d = (uint32_t)std::max(std::abs(x - cx), std::abs(z - cz));
            if (((e >> 8) & 15u) > d) { e = (e & ~0xF00u) | (d << 8); dirtyCoarse.push_back((uint32_t)coarseIndex(x, cy, z)); }
        }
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
        freeBrick(b);
        dirtyPages.push_back(coarse[coarseIndex(x >> 3, y >> 3, z >> 3)]);
    }
    // Distances are valid up to 8 cells, so a 16-cell margin of context is enough to rewrite an 8-cell margin.
    glm::ivec3 g0 = glm::max(b0 - 16, glm::ivec3(0)), g1 = glm::min(b1 + 16, bd - 1), n = g1 - g0 + 1;
    std::vector<uint8_t> d((size_t)n.x * n.y * n.z, 8);
    auto di = [&](int x, int y, int z) { return (size_t)(x - g0.x) + (size_t)n.x * ((size_t)(y - g0.y) + (size_t)n.y * (z - g0.z)); };
    for (int z = g0.z; z <= g1.z; ++z) for (int y = g0.y; y <= g1.y; ++y) for (int x = g0.x; x <= g1.x; ++x) {
        uint32_t c = coarse[coarseIndex(x >> 3, y >> 3, z >> 3)];
        if (entryEmpty(c)) continue;
        if ((c & SOLID_BIT) || entryOccupied(pages[(size_t)c * 512 + localIndex(x & 7, y & 7, z & 7)])) d[di(x, y, z)] = 0;
    }
    chebyshev(d, n, std::max(1u, std::min(4u, std::thread::hardware_concurrency() / 2)));
    glm::ivec3 w0 = glm::max(b0 - 8, glm::ivec3(0)), w1 = glm::min(b1 + 8, bd - 1);
    for (int z = w0.z; z <= w1.z; ++z) for (int y = w0.y; y <= w1.y; ++y) for (int x = w0.x; x <= w1.x; ++x) {
        uint32_t* e = entry(x, y, z);
        if (!e || entryOccupied(*e)) continue;
        uint32_t v = EMPTY_BIT | std::max<uint32_t>(1, d[di(x, y, z)]);
        if (*e != v) { *e = v; dirtyPages.push_back(coarse[coarseIndex(x >> 3, y >> 3, z >> 3)]); }
    }
}

void VoxelWorld::computeCoarseDistances(int threads) {
    if (threads <= 0) threads = std::max(1u, std::thread::hardware_concurrency());
    std::vector<uint8_t> d(coarse.size());
    // a cell that is nothing in its distant form (see WorldStream.h) still counts as occupied: it may hold a page later
    for (size_t i = 0; i < coarse.size(); ++i) d[i] = entryOccupied(coarse[i]) ? 0 : 8;
    std::vector<uint8_t> flat(coarse.size());
    for (size_t i = 0; i < coarse.size(); ++i) flat[i] = entryOccupied(coarse[i]) ? 0 : 15;
    chebyshev(d, cdim, threads);
    chebyshev(flat, cdim, threads, true);
    // low byte: empty cube around the cell; bits 8-11: empty square within the cell's own layer, which is
    // what a ray skimming over the ground or the treetops can use
    for (size_t i = 0; i < coarse.size(); ++i) if (!entryOccupied(coarse[i])) coarse[i] = EMPTY_BIT | d[i] | ((uint32_t)flat[i] << 8);
}

// Brick level, on the global brick grid so leaps may cross page boundaries. The box gets a margin of 16 bricks
// of context, which is as far as a stored distance can reach.
void VoxelWorld::computeBrickDistances(glm::ivec3 c0, glm::ivec3 c1, int threads) {
    bool any = false;                 // nothing to do where no cell has a page
    for (int cz = c0.z; cz < c1.z && !any; ++cz) for (int cy = c0.y; cy < c1.y && !any; ++cy) for (int cx = c0.x; cx < c1.x; ++cx) {
        uint32_t c = coarse[coarseIndex(cx, cy, cz)];
        if (!entryEmpty(c) && !(c & SOLID_BIT)) { any = true; break; }
    }
    if (!any) return;
    glm::ivec3 bd = dim / 8;
    glm::ivec3 b0 = c0 * 8, b1 = c1 * 8 - 1;
    glm::ivec3 g0 = glm::max(b0 - 16, glm::ivec3(0)), g1 = glm::min(b1 + 16, bd - 1), n = g1 - g0 + 1;
    std::vector<uint8_t> d((size_t)n.x * n.y * n.z, 8);
    auto di = [&](int x, int y, int z) { return (size_t)(x - g0.x) + (size_t)n.x * ((size_t)(y - g0.y) + (size_t)n.y * (z - g0.z)); };
    for (int cz = g0.z >> 3; cz <= g1.z >> 3; ++cz) for (int cy = g0.y >> 3; cy <= g1.y >> 3; ++cy) for (int cx = g0.x >> 3; cx <= g1.x >> 3; ++cx) {
        uint32_t c = coarse[coarseIndex(cx, cy, cz)];
        if (entryEmpty(c)) continue;
        const uint32_t* pg = (c & SOLID_BIT) ? nullptr : &pages[(size_t)c * 512];
        for (int z = std::max(cz * 8, g0.z); z <= std::min(cz * 8 + 7, g1.z); ++z)
            for (int y = std::max(cy * 8, g0.y); y <= std::min(cy * 8 + 7, g1.y); ++y)
                for (int x = std::max(cx * 8, g0.x); x <= std::min(cx * 8 + 7, g1.x); ++x)
                    if (!pg || entryOccupied(pg[localIndex(x & 7, y & 7, z & 7)])) d[di(x, y, z)] = 0;
    }
    std::vector<uint8_t> flat(d.size());
    for (size_t i = 0; i < d.size(); ++i) flat[i] = d[i] ? 15 : 0;
    chebyshev(d, n, threads);
    chebyshev(flat, n, threads, true);
    for (int cz = c0.z; cz < c1.z; ++cz) for (int cy = c0.y; cy < c1.y; ++cy) for (int cx = c0.x; cx < c1.x; ++cx) {
        uint32_t c = coarse[coarseIndex(cx, cy, cz)];
        if (entryEmpty(c) || (c & SOLID_BIT)) continue;
        for (int z = 0; z < 8; ++z) for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
            uint32_t& e = pages[(size_t)c * 512 + localIndex(x, y, z)];
            if (!entryEmpty(e)) continue;
            size_t bi = di(cx * 8 + x, cy * 8 + y, cz * 8 + z);
            if (e != 0 && (e & SPARSE_BIT)) e = EMPTY_BIT | SPARSE_BIT | 1u;
            else e = EMPTY_BIT | std::max<uint32_t>(1, d[bi]) | ((uint32_t)flat[bi] << 8);
        }
    }
}

void VoxelWorld::computeDistanceField(int threads) {
    computeCoarseDistances(threads);
    computeBrickDistances(glm::ivec3(0), cdim);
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

