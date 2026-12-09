#include "world/WorldStream.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using glm::ivec3; using glm::vec3;

namespace {
const uint32_t kIndexMagic = 0x58495856u;    // "VXIX"
const uint32_t kRegionMagic = 0x47525856u;   // "VXRG"
const uint32_t kFineFlag = 0x40000000u;      // in a stored entry: the brick is the n-th fine brick of the region
inline bool isBrick(uint32_t e) { return e != 0 && (e & 0xC0000000u) == 0; }
template <class T> bool wr(FILE* f, const T* p, size_t n) { return n == 0 || fwrite(p, sizeof(T), n, f) == n; }
template <class T> bool rd(FILE* f, T* p, size_t n) { return n == 0 || fread(p, sizeof(T), n, f) == n; }
}

// A brick seen from far away: one block of its commonest material when at least an eighth of it is filled,
// otherwise nothing (but still counted as occupied by the distance transform).
uint32_t WorldStream::farEntry(const uint8_t* b) {
    uint16_t cnt[256];
    memset(cnt, 0, sizeof(cnt));
    int n = 0;
    for (int i = 0; i < 512; ++i) if (b[i]) { ++cnt[b[i]]; ++n; }
    if (n < 64) return EMPTY_BIT | SPARSE_BIT | 1u;
    int best = 1;
    for (int m = 2; m < 256; ++m) if (cnt[m] > cnt[best]) best = m;
    return SOLID_BIT | (uint32_t)best;
}

WorldStream::~WorldStream() {
    if (worker.joinable()) {
        { std::lock_guard<std::mutex> lk(qMutex); quit = true; }
        qCv.notify_all();
        worker.join();
    }
    if (data) fclose(data);
}

void WorldStream::layout(const std::vector<int>& ycuts) {
    VoxelWorld& w = *world;
    ycut = ycuts;
    rdim = ivec3((w.cdim.x + REGION_CELLS - 1) / REGION_CELLS, (int)ycut.size() - 1, (w.cdim.z + REGION_CELLS - 1) / REGION_CELLS);
    regions.clear();
    regions.resize((size_t)rdim.x * rdim.y * rdim.z);
    for (int z = 0; z < rdim.z; ++z) for (int y = 0; y < rdim.y; ++y) for (int x = 0; x < rdim.x; ++x) {
        Region& R = regions[regionIndex(x, y, z)];
        R.c0 = ivec3(x * REGION_CELLS, ycut[y], z * REGION_CELLS);
        R.c1 = glm::min(ivec3((x + 1) * REGION_CELLS, ycut[y + 1], (z + 1) * REGION_CELLS), w.cdim);
    }
}

int WorldStream::regionAt(ivec3 c) const {
    int ry = 0;
    while (ry + 1 < rdim.y && c.y >= ycut[ry + 1]) ++ry;
    return regionIndex(glm::clamp(c.x / REGION_CELLS, 0, rdim.x - 1), ry, glm::clamp(c.z / REGION_CELLS, 0, rdim.z - 1));
}

float WorldStream::distanceTo(const Region& R, vec3 cam) const {
    const float cs = COARSE_VOX * VOXEL_SIZE;
    vec3 a = vec3(R.c0) * cs, b = vec3(R.c1) * cs;
    vec3 d = glm::max(glm::max(a - cam, cam - b), vec3(0));
    // Rock hides the other layer: from the surface only what lies right under the camera's feet is wanted
    // (the head of a stair, a shaft), and from deep down the land overhead only once the way up is near.
    d.y *= cam.y > b.y ? cfg.belowWeight : cfg.aboveWeight;
    return glm::length(d);
}

int WorldStream::loadedCount() const { int n = 0; for (auto& R : regions) n += R.state == Loaded; return n; }
bool WorldStream::idle() const { for (auto& R : regions) if (R.state != Loaded && R.state != Unloaded) return false; return true; }

std::string WorldStream::status() const {
    int busy = 0;
    for (auto& R : regions) busy += (R.state != Loaded && R.state != Unloaded);
    char buf[160];
    snprintf(buf, sizeof(buf), "REGIONS %d/%zu LOADED%s  BRICKS %zuK OF %zuK", loadedCount(), regions.size(), busy ? " (PAGING)" : "",
             world->brickCount() / 1000, world->brickCap / 1000);
    return buf;
}

// ---------------------------------------------------------------------------------------------------
// region data
// ---------------------------------------------------------------------------------------------------
bool WorldStream::writeRegion(int r, FILE* f, uint64_t& bytes) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    std::vector<uint32_t> pageIdx, entries, normal, fine;
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x) {
        uint32_t c = w.coarse[w.coarseIndex(x, y, z)];
        if (!isBrick(c)) continue;
        const uint32_t* pg = &w.pages[(size_t)c * 512];
        bool any = false;
        size_t at = entries.size();
        entries.resize(at + 512, 0u);
        for (int i = 0; i < 512; ++i) {
            uint32_t e = pg[i];
            if (!isBrick(e)) continue;
            any = true;
            if (e >= w.fineStart) { fine.push_back(e); entries[at + i] = kFineFlag | (uint32_t)fine.size(); }
            else { normal.push_back(e); entries[at + i] = (uint32_t)normal.size(); }
        }
        if (any) pageIdx.push_back(c); else entries.resize(at);
    }
    uint32_t hdr[4] = { kRegionMagic, (uint32_t)pageIdx.size(), (uint32_t)normal.size(), (uint32_t)fine.size() };
    bool ok = wr(f, hdr, 4) && wr(f, pageIdx.data(), pageIdx.size()) && wr(f, entries.data(), entries.size());
    for (size_t i = 0; ok && i < normal.size();) {        // runs of neighbouring bricks in one write
        size_t j = i;
        while (j + 1 < normal.size() && normal[j + 1] == normal[j] + 1) ++j;
        ok = wr(f, &w.bricks[(size_t)normal[i] * 512], (j - i + 1) * 512);
        i = j + 1;
    }
    for (size_t i = 0; ok && i < fine.size(); ++i) ok = wr(f, &w.bricks[(size_t)fine[i] * 512], 512);
    for (size_t i = 0; ok && i < fine.size(); ++i) ok = wr(f, &w.fineBits[(size_t)w.fineOf(fine[i]) * VoxelWorld::FINE_WORDS], VoxelWorld::FINE_WORDS);
    R.nPages = hdr[1]; R.nNormal = hdr[2]; R.nFine = hdr[3];
    bytes = 16 + (uint64_t)pageIdx.size() * 4 + (uint64_t)entries.size() * 4 + (uint64_t)normal.size() * 512 + (uint64_t)fine.size() * 1024;
    return ok;
}

bool WorldStream::readRegion(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    R.flipPage.clear(); R.flipData.clear(); R.runs.clear();
    R.runAt = R.runDone = R.flipAt = 0; R.failed = false;
    FILE* f;
    if (R.overlay) f = fopen((dir + "/overlay_" + std::to_string(r) + ".bin").c_str(), "rb");
    else {
        f = fopen((dir + "/regions.bin").c_str(), "rb");
        if (f) fseeko(f, (off_t)R.offset, SEEK_SET);
    }
    if (!f) { R.failed = true; return false; }
    uint32_t hdr[4] = { 0, 0, 0, 0 };
    bool ok = rd(f, hdr, 4) && hdr[0] == kRegionMagic;
    uint32_t nP = hdr[1], nN = hdr[2], nF = hdr[3];
    std::vector<std::pair<uint32_t, uint32_t>> runsN, runsF;
    if (ok) {
        R.flipPage.resize(nP); R.flipData.resize((size_t)nP * 512);
        ok = rd(f, R.flipPage.data(), nP) && rd(f, R.flipData.data(), (size_t)nP * 512);
    }
    if (ok) {
        std::lock_guard<std::mutex> lk(w.allocMutex);
        ok = w.brickFree.freeCount >= (size_t)nN + 8000 && w.fineFree.freeCount >= nF;
        if (ok) { w.brickFree.take(nN, runsN); w.fineFree.take(nF, runsF); }
    }
    if (!ok) { fclose(f); R.flipPage.clear(); R.flipData.clear(); R.failed = true; return false; }
    // local index -> pool index
    std::vector<uint32_t> mapN(nN), mapF(nF);
    { size_t k = 0; for (auto& run : runsN) { for (uint32_t i = 0; i < run.second; ++i) mapN[k++] = run.first + i; } }
    { size_t k = 0; for (auto& run : runsF) { for (uint32_t i = 0; i < run.second; ++i) mapF[k++] = run.first + i; } }
    for (auto& run : runsN) ok = ok && rd(f, &w.bricks[(size_t)run.first * 512], (size_t)run.second * 512);
    for (auto& run : runsF) ok = ok && rd(f, &w.bricks[(size_t)run.first * 512], (size_t)run.second * 512);
    for (auto& run : runsF) ok = ok && rd(f, &w.fineBits[(size_t)w.fineOf(run.first) * VoxelWorld::FINE_WORDS], (size_t)run.second * VoxelWorld::FINE_WORDS);
    fclose(f);
    for (size_t p = 0; p < nP; ++p) {
        uint32_t page = R.flipPage[p];
        for (int i = 0; i < 512; ++i) {
            uint32_t& e = R.flipData[p * 512 + i];
            if (!e) continue;
            uint32_t local = (e & ~kFineFlag) - 1;
            bool fine = (e & kFineFlag) != 0;
            if (local >= (fine ? nF : nN)) { e = 0; ok = false; continue; }
            e = fine ? mapF[local] : mapN[local];
            w.brickOwner[e] = page * 512 + i;
        }
    }
    for (auto& run : runsN) for (uint32_t i = 0; i < run.second; ++i) w.updateBrickMask(run.first + i);
    for (auto& run : runsF) for (uint32_t i = 0; i < run.second; ++i) w.updateBrickMask(run.first + i);
    R.runs = runsN;
    R.runs.insert(R.runs.end(), runsF.begin(), runsF.end());
    if (!ok) fprintf(stderr, "[stream] region %d could not be read completely\n", r);
    return true;
}

// Far-form entries for every brick of the region, the list of its bricks, and a copy on disk if it was edited.
void WorldStream::prepareLeave(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    if (R.failed && !creating) {          // "failed" doubles as the edited flag while a region is leaving
        std::string path = dir + "/overlay_" + std::to_string(r) + ".bin";
        FILE* f = fopen(path.c_str(), "wb");
        uint64_t bytes = 0;
        if (f) { R.overlay = writeRegion(r, f, bytes); fclose(f); }
    }
    R.failed = false;
    R.flipPage.clear(); R.flipData.clear(); R.runs.clear();
    R.runAt = R.runDone = R.flipAt = 0;
    std::vector<uint32_t> all;
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x) {
        uint32_t c = w.coarse[w.coarseIndex(x, y, z)];
        if (!isBrick(c)) continue;
        const uint32_t* pg = &w.pages[(size_t)c * 512];
        size_t at = R.flipData.size();
        bool any = false;
        R.flipData.resize(at + 512, 0u);
        for (int i = 0; i < 512; ++i) {
            uint32_t e = pg[i];
            if (!isBrick(e)) continue;
            any = true;
            all.push_back(e);
            R.flipData[at + i] = farEntry(&w.bricks[(size_t)e * 512]);
        }
        if (any) R.flipPage.push_back(c); else R.flipData.resize(at);
    }
    std::sort(all.begin(), all.end());
    for (size_t i = 0; i < all.size();) {
        size_t j = i;
        while (j + 1 < all.size() && all[j + 1] == all[j] + 1 && (all[j + 1] != w.fineStart)) ++j;
        R.runs.push_back({ all[i], (uint32_t)(j - i + 1) });
        i = j + 1;
    }
}

void WorldStream::applyFlips(Region& R, int budget) {
    VoxelWorld& w = *world;
    size_t end = std::min(R.flipPage.size(), R.flipAt + (size_t)budget);
    for (size_t p = R.flipAt; p < end; ++p) {
        uint32_t page = R.flipPage[p];
        uint32_t* pg = &w.pages[(size_t)page * 512];
        const uint32_t* src = &R.flipData[p * 512];
        for (int i = 0; i < 512; ++i) if (src[i]) pg[i] = src[i];
        w.dirtyPages.push_back(page);
    }
    R.flipAt = end;
}

void WorldStream::finishLoad(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x)
        w.coarseLive[w.coarseIndex(x, y, z)] = 1;
    R.flipPage.clear(); R.flipData.clear(); R.runs.clear();
    R.flipPage.shrink_to_fit(); R.flipData.shrink_to_fit();
    R.state = Loaded;
    changed.push_back(r);
    static const bool log = getenv("VX_STREAM") != nullptr;
    if (log && !creating) printf("[stream] + region %d (%u bricks) %s\n", r, R.nNormal + R.nFine, status().c_str());
}

void WorldStream::finishLeave(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    {
        std::lock_guard<std::mutex> lk(w.allocMutex);
        for (auto& run : R.runs) {
            for (uint32_t i = 0; i < run.second; ++i) w.brickOwner[run.first + i] = 0xFFFFFFFFu;
            if (run.first >= w.fineStart) w.fineFree.give(run.first, run.second); else w.brickFree.give(run.first, run.second);
        }
    }
    R.flipPage.clear(); R.flipData.clear(); R.runs.clear();
    R.flipPage.shrink_to_fit(); R.flipData.shrink_to_fit();
    R.state = Unloaded;
    changed.push_back(r);
    static const bool log = getenv("VX_STREAM") != nullptr;
    if (log && !creating) printf("[stream] - region %d %s\n", r, status().c_str());
}

// ---------------------------------------------------------------------------------------------------
// building
// ---------------------------------------------------------------------------------------------------
bool WorldStream::beginCreate(const std::string& d, VoxelWorld& w, const std::vector<int>& ycuts) {
    world = &w; dir = d; creating = true;
    layout(ycuts);
    if (data) fclose(data);
    data = fopen((dir + "/regions.bin").c_str(), "wb");
    writePos = 0;
    return data != nullptr;
}

void WorldStream::adopt(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x) {
        uint32_t c = w.coarse[w.coarseIndex(x, y, z)];
        if (!isBrick(c)) continue;
        const uint32_t* pg = &w.pages[(size_t)c * 512];
        for (int i = 0; i < 512; ++i) if (isBrick(pg[i])) { w.brickOwner[pg[i]] = c * 512 + i; w.updateBrickMask(pg[i]); }
    }
    R.state = Loaded;
}

bool WorldStream::store(int r) {
    Region& R = regions[r];
    uint64_t bytes = 0;
    fseeko(data, (off_t)writePos, SEEK_SET);
    if (!writeRegion(r, data, bytes)) return false;
    R.offset = writePos; R.bytes = bytes;
    writePos += bytes;
    fflush(data);
    return true;
}

void WorldStream::evict(int r) {
    Region& R = regions[r];
    if (R.state != Loaded) return;
    VoxelWorld& w = *world;
    bool edited = false;
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x) {
        uint8_t& l = w.coarseLive[w.coarseIndex(x, y, z)];
        edited |= (l & 2) != 0;
        if (!creating) l = 0;
    }
    R.failed = edited;
    prepareLeave(r);
    applyFlips(R, 1 << 30);
    finishLeave(r);
}

bool WorldStream::fetch(int r) {
    Region& R = regions[r];
    if (R.state != Unloaded) return R.state == Loaded;
    if (R.nNormal + R.nFine > 0 || R.overlay) {
        if (!readRegion(r)) { R.failed = false; return false; }
        for (auto& run : R.runs) world->uploadRuns.push_back(run);
        applyFlips(R, 1 << 30);
    }
    finishLoad(r);
    return true;
}

bool WorldStream::finishCreate(const std::vector<uint8_t>& extra) {
    VoxelWorld& w = *world;
    if (data) { fclose(data); data = nullptr; }
    FILE* f = fopen((dir + "/index.bin").c_str(), "wb");
    if (!f) return false;
    uint64_t hdr[8] = { kIndexMagic, (uint64_t)w.dim.x, (uint64_t)w.dim.y, (uint64_t)w.dim.z, w.pagesUsed, regions.size(), ycut.size(), extra.size() };
    bool ok = wr(f, hdr, 8) && wr(f, ycut.data(), ycut.size());
    for (auto& R : regions) {
        uint64_t rec[5] = { R.offset, R.bytes, R.nNormal, R.nFine, R.nPages };
        ok = ok && wr(f, rec, 5);
    }
    ok = ok && wr(f, w.coarse.data(), w.coarse.size()) && wr(f, w.pages.data(), w.pagesUsed * 512) && wr(f, w.pageCell.data(), w.pagesUsed) &&
         wr(f, extra.data(), extra.size());
    fclose(f);
    creating = false;
    return ok;
}

// ---------------------------------------------------------------------------------------------------
// playing
// ---------------------------------------------------------------------------------------------------
bool WorldStream::exists(const std::string& d) {
    FILE* f = fopen((d + "/index.bin").c_str(), "rb");
    if (!f) return false;
    uint64_t magic = 0;
    bool ok = fread(&magic, 8, 1, f) == 1 && magic == kIndexMagic;
    fclose(f);
    return ok;
}

bool WorldStream::open(const std::string& d, VoxelWorld& w, std::vector<uint8_t>& extra, size_t brickCap, size_t fineCap) {
    world = &w; dir = d; creating = false;
    FILE* f = fopen((dir + "/index.bin").c_str(), "rb");
    if (!f) return false;
    uint64_t hdr[8];
    bool ok = rd(f, hdr, 8) && hdr[0] == kIndexMagic;
    if (ok) {
        std::vector<int> yc(hdr[6]);
        ok = rd(f, yc.data(), yc.size());
        w.init(ivec3((int)hdr[1], (int)hdr[2], (int)hdr[3]), brickCap, fineCap, hdr[4] + 4096);
        layout(yc);
        ok = ok && regions.size() == hdr[5];
        for (auto& R : regions) {
            uint64_t rec[5];
            ok = ok && rd(f, rec, 5);
            R.offset = rec[0]; R.bytes = rec[1]; R.nNormal = (uint32_t)rec[2]; R.nFine = (uint32_t)rec[3]; R.nPages = (uint32_t)rec[4];
        }
        w.pagesUsed = hdr[4];
        ok = ok && rd(f, w.coarse.data(), w.coarse.size()) && rd(f, w.pages.data(), w.pagesUsed * 512) && rd(f, w.pageCell.data(), w.pagesUsed);
        extra.resize(hdr[7]);
        ok = ok && rd(f, extra.data(), extra.size());
        std::fill(w.coarseLive.begin(), w.coarseLive.end(), (uint8_t)0);
        w.distancesValid = true;
        w.coarseDirty = false;
    }
    fclose(f);
    if (!ok) return false;
    for (size_t r = 0; r < regions.size(); ++r) std::remove((dir + "/overlay_" + std::to_string(r) + ".bin").c_str());
    worker = std::thread([this]() { workerLoop(); });
    return true;
}

void WorldStream::workerLoop() {
    for (;;) {
        int r;
        {
            std::unique_lock<std::mutex> lk(qMutex);
            qCv.wait(lk, [&]() { return quit || !queue.empty(); });
            if (quit) return;
            r = queue.front(); queue.pop_front();
        }
        Region& R = regions[r];
        if (R.state == Loading) readRegion(r);
        else if (R.state == Leaving) prepareLeave(r);
        std::lock_guard<std::mutex> lk(qMutex);
        doneList.push_back(r);
    }
}

void WorldStream::post(int r) {
    { std::lock_guard<std::mutex> lk(qMutex); queue.push_back(r); }
    qCv.notify_one();
}

void WorldStream::loadAround(vec3 cam) {
    std::vector<std::pair<float, int>> order;
    for (size_t r = 0; r < regions.size(); ++r) {
        float d = distanceTo(regions[r], cam);
        if (d < cfg.loadRadius && regions[r].state == Unloaded) order.push_back({ d, (int)r });
    }
    std::sort(order.begin(), order.end());
    for (auto& o : order) if (!fetch(o.second)) break;
}

bool WorldStream::settled(vec3 cam) const {
    float farthest = 0;
    for (const Region& R : regions) {
        if (R.state != Loaded && R.state != Unloaded) return false;
        if (R.state == Loaded) farthest = std::max(farthest, distanceTo(R, cam));
    }
    if (farthest > cfg.loadRadius + cfg.unloadMargin) return false;        // something far away is still to be dropped
    for (const Region& R : regions) {
        if (R.state != Unloaded || distanceTo(R, cam) >= cfg.loadRadius) continue;
        if (R.nNormal + R.nFine == 0 && !R.overlay) return false;
        std::lock_guard<std::mutex> lk(world->allocMutex);
        if (world->brickFree.freeCount >= (size_t)R.nNormal + 30000 && world->fineFree.freeCount >= R.nFine) return false;
    }
    return true;
}

void WorldStream::update(vec3 cam) {
    VoxelWorld& w = *world;
    std::vector<int> done;
    { std::lock_guard<std::mutex> lk(qMutex); done.swap(doneList); }
    for (int r : done) {
        Region& R = regions[r];
        if (R.state == Loading) {
            if (R.failed) { R.failed = false; R.state = Unloaded; }
            else R.state = Uploading;
        } else if (R.state == Leaving) R.state = Unflipping;
    }
    size_t bytes = cfg.uploadBytes;
    int flips = cfg.flipPages;
    bool busy = false;
    for (size_t r = 0; r < regions.size(); ++r) {
        Region& R = regions[r];
        if (R.state == Uploading) {
            while (R.runAt < R.runs.size() && bytes > 0) {
                auto run = R.runs[R.runAt];
                uint32_t n = (uint32_t)std::min<size_t>(run.second - R.runDone, std::max<size_t>(1, bytes / 512));
                w.uploadRuns.push_back({ run.first + (uint32_t)R.runDone, n });
                bytes -= std::min(bytes, (size_t)n * 512);
                R.runDone += n;
                if (R.runDone >= run.second) { ++R.runAt; R.runDone = 0; }
            }
            if (R.runAt >= R.runs.size()) R.state = Flipping;
        }
        if (R.state == Flipping || R.state == Unflipping) {
            size_t before = R.flipAt;
            applyFlips(R, flips);
            flips -= (int)(R.flipAt - before);
            if (R.flipAt >= R.flipPage.size()) { if (R.state == Flipping) finishLoad((int)r); else finishLeave((int)r); }
        }
        if (R.state != Loaded && R.state != Unloaded) busy = true;
    }
    if (busy) return;

    // nothing in flight: start the most useful next step
    int want = -1, farthest = -1;
    for (size_t r = 0; r < regions.size(); ++r) {
        Region& R = regions[r];
        R.dist = distanceTo(R, cam);
        if (R.state == Unloaded && R.dist < cfg.loadRadius && (want < 0 || R.dist < regions[want].dist)) want = (int)r;
        if (R.state == Loaded && (farthest < 0 || R.dist > regions[farthest].dist)) farthest = (int)r;
    }
    auto leave = [&](int r) {
        Region& R = regions[r];
        bool edited = false;
        for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x) {
            uint8_t& l = w.coarseLive[w.coarseIndex(x, y, z)];
            edited |= (l & 2) != 0;
            l = 0;
        }
        R.failed = edited;
        R.state = Leaving;
        post(r);
    };
    if (farthest >= 0 && regions[farthest].dist > cfg.loadRadius + cfg.unloadMargin) { leave(farthest); return; }
    if (want >= 0) {
        Region& R = regions[want];
        if (R.nNormal + R.nFine == 0 && !R.overlay) { finishLoad(want); return; }
        bool room;
        { std::lock_guard<std::mutex> lk(w.allocMutex); room = w.brickFree.freeCount >= (size_t)R.nNormal + 30000 && w.fineFree.freeCount >= R.nFine; }
        if (room) { R.state = Loading; post(want); }
        else if (farthest >= 0 && regions[farthest].dist > R.dist + 8.f) leave(farthest);
    }
}
