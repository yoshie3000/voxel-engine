#include "world/WorldStream.h"
#include "world/Sketch.h"
#include "world/Lighting.h"
#include <unordered_map>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <filesystem>
#include <zstd.h>

using glm::ivec3; using glm::vec3;

namespace {
const uint32_t kIndexMagic = 0x32495856u;    // "VXI2"
const uint32_t kRegionMagic = 0x32525856u;   // "VXR2"
const uint32_t kFarMagic = 0x32465856u;      // "VXF2"
const uint32_t kSketchMagic = 0x32535856u;   // "VXS2"
const size_t BRICKS_SPARE = 30000;           // bricks paging leaves free for edits
const uint32_t kFineFlag = 0x40000000u;      // in a stored entry: the brick is the n-th fine brick of the region
inline bool isBrick(uint32_t e) { return e != 0 && (e & 0xC0000000u) == 0; }
inline bool isPage(uint32_t c) { return c != 0 && (c & 0xC0000000u) == 0; }
template <class T> bool wr(FILE* f, const T* p, size_t n) { return n == 0 || fwrite(p, sizeof(T), n, f) == n; }
template <class T> bool rd(FILE* f, T* p, size_t n) { return n == 0 || fread(p, sizeof(T), n, f) == n; }

// A block of bytes on disk: a count of chunks, each chunk's raw and packed size, then the packed chunks (zstd).
// Chunks are packed independently, so a large block can be packed on several threads.
const size_t kChunk = 4u << 20;
bool writePacked(FILE* f, const uint8_t* raw, size_t n, int level, int threads, uint64_t& bytes) {
    uint32_t nc = (uint32_t)((n + kChunk - 1) / kChunk);
    std::vector<std::vector<uint8_t>> out(nc);
    std::atomic<uint32_t> next{0};
    std::atomic<bool> ok{true};
    auto work = [&]() {
        for (uint32_t c; (c = next++) < nc;) {
            size_t at = (size_t)c * kChunk, len = std::min(kChunk, n - at);
            out[c].resize(ZSTD_compressBound(len));
            size_t k = ZSTD_compress(out[c].data(), out[c].size(), raw + at, len, level);
            if (ZSTD_isError(k)) { ok = false; k = 0; }
            out[c].resize(k);
        }
    };
    if (threads > 1 && nc > 1) {
        std::vector<std::thread> th;
        for (int i = 0; i < std::min<int>(threads, (int)nc); ++i) th.emplace_back(work);
        for (auto& t : th) t.join();
    } else work();
    std::vector<uint32_t> head{ nc };
    for (uint32_t c = 0; c < nc; ++c) { head.push_back((uint32_t)std::min(kChunk, n - (size_t)c * kChunk)); head.push_back((uint32_t)out[c].size()); }
    bool good = ok && wr(f, head.data(), head.size());
    bytes = head.size() * 4;
    for (uint32_t c = 0; good && c < nc; ++c) { good = wr(f, out[c].data(), out[c].size()); bytes += out[c].size(); }
    return good;
}
bool readPacked(FILE* f, std::vector<uint8_t>& raw) {
    uint32_t nc = 0;
    if (!rd(f, &nc, 1) || nc > (1u << 16)) return false;
    std::vector<uint32_t> head((size_t)nc * 2);
    if (!rd(f, head.data(), head.size())) return false;
    size_t total = 0;
    for (uint32_t c = 0; c < nc; ++c) total += head[c * 2];
    raw.resize(total);
    std::vector<uint8_t> buf;
    size_t at = 0;
    for (uint32_t c = 0; c < nc; ++c) {
        buf.resize(head[c * 2 + 1]);
        if (!rd(f, buf.data(), buf.size())) return false;
        size_t k = ZSTD_decompress(raw.data() + at, head[c * 2], buf.data(), buf.size());
        if (ZSTD_isError(k) || k != head[c * 2]) return false;
        at += k;
    }
    return true;
}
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

// A page seen from very far away: one block when at least a quarter of it is filled, of the material that
// shows most on top (grass rather than the earth under it); otherwise nothing, but still counted as occupied.
uint32_t WorldStream::distantEntry(const uint32_t* pg) {
    uint16_t top[256], all[256];
    memset(top, 0, sizeof(top)); memset(all, 0, sizeof(all));
    int n = 0;
    for (int i = 0; i < 512; ++i) {
        uint32_t e = pg[i];
        if (!(e & SOLID_BIT)) continue;
        ++n; ++all[e & 255u];
        int y = (i >> 3) & 7;
        if (y == 7 || !(pg[i + 8] & SOLID_BIT)) ++top[e & 255u];
    }
    if (n < 128) return EMPTY_BIT | SPARSE_BIT | 1u;
    int best = 0;
    for (int m = 1; m < 256; ++m) if (top[m] > top[best]) best = m;
    if (!top[best]) for (int m = 1; m < 256; ++m) if (all[m] > all[best]) best = m;
    return SOLID_BIT | (uint32_t)best;
}

WorldStream::~WorldStream() {
    if (worker.joinable()) {
        { std::lock_guard<std::mutex> lk(qMutex); quit = true; }
        qCv.notify_all();
        worker.join();
    }
    if (data) fclose(data);
    if (farFile) fclose(farFile);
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

float WorldStream::farDistanceTo(const Region& R, vec3 cam) const {
    const float cs = COARSE_VOX * VOXEL_SIZE;
    float dx = std::max(std::max(R.c0.x * cs - cam.x, cam.x - R.c1.x * cs), 0.f), dz = std::max(std::max(R.c0.z * cs - cam.z, cam.z - R.c1.z * cs), 0.f);
    return std::sqrt(dx * dx + dz * dz);
}

int WorldStream::loadedCount() const { int n = 0; for (auto& R : regions) n += R.state == Loaded; return n; }
bool WorldStream::idle() const { for (auto& R : regions) if (!resting(R.state)) return false; return true; }

std::string WorldStream::status() const {
    int busy = 0, far = 0;
    for (auto& R : regions) { busy += !resting(R.state); far += R.state >= Unloaded; }
    char buf[320];
    int mid = 0;
    for (auto& R : regions) mid += R.sketched;
    snprintf(buf, sizeof(buf), "REGIONS %d FULL, %d MID, %d FAR OF %zu%s  BRICKS %zuK OF %zuK  PAGES %zuK OF %zuK  SKETCHES %zuK OF %zuK", loadedCount(), mid, far, regions.size(), busy ? " (PAGING)" : "",
             world->brickCount() / 1000, world->brickCap / 1000, world->pageCount() / 1000, world->pageCap / 1000, sketchCount() / 1000, (size_t)(world->skCap - world->skStatic) / 1000);
    return buf;
}

// ---------------------------------------------------------------------------------------------------
// region data
// ---------------------------------------------------------------------------------------------------
bool WorldStream::writeRegion(int r, FILE* f, uint64_t& bytes, int threads, int level) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    std::vector<uint32_t> cellIdx, entries, normal, fine;
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x) {
        int ci = w.coarseIndex(x, y, z);
        uint32_t c = w.coarse[ci];
        if (!isPage(c)) continue;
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
        if (any) cellIdx.push_back((uint32_t)ci); else entries.resize(at);
    }
    uint32_t hdr[4] = { kRegionMagic, (uint32_t)cellIdx.size(), (uint32_t)normal.size(), (uint32_t)fine.size() };
    std::vector<uint8_t> raw(cellIdx.size() * 4 + entries.size() * 4 + normal.size() * 512 + fine.size() * 1024);
    uint8_t* o = raw.data();
    auto put = [&](const void* p, size_t n) { if (n) memcpy(o, p, n); o += n; };
    put(cellIdx.data(), cellIdx.size() * 4); put(entries.data(), entries.size() * 4);
    for (uint32_t b : normal) put(&w.bricks[(size_t)b * 512], 512);
    for (uint32_t b : fine) put(&w.bricks[(size_t)b * 512], 512);
    for (uint32_t b : fine) put(&w.fineBits[(size_t)w.fineOf(b) * VoxelWorld::FINE_WORDS], VoxelWorld::FINE_WORDS * 4);
    uint64_t packed = 0;
    bool ok = wr(f, hdr, 4) && writePacked(f, raw.data(), raw.size(), level, threads, packed);
    R.nNormal = hdr[2]; R.nFine = hdr[3];
    bytes = 16 + packed;
    return ok;
}

bool WorldStream::readRegion(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    R.flipPage.clear(); R.flipData.clear(); R.runs.clear();
    R.skCount.clear(); R.skData.clear(); R.skAt = 0; R.skOr = false;
    R.runAt = R.runDone = R.flipAt = 0; R.failed = false;
    FILE* f;
    if (R.overlay) f = fopen((dir + "/overlay_" + std::to_string(r) + ".bin").c_str(), "rb");
    else {
        f = fopen((dir + "/regions.bin").c_str(), "rb");
        if (f) fseeko(f, (off_t)R.offset, SEEK_SET);
    }
    if (!f) { R.failed = true; return false; }
    uint32_t hdr[4] = { 0, 0, 0, 0 };
    static thread_local std::vector<uint8_t> raw;
    bool ok = rd(f, hdr, 4) && hdr[0] == kRegionMagic && readPacked(f, raw);
    fclose(f);
    uint32_t nP = hdr[1], nN = hdr[2], nF = hdr[3];
    ok = ok && raw.size() == (size_t)nP * 4 + (size_t)nP * 2048 + (size_t)nN * 512 + (size_t)nF * 1024;
    std::vector<std::pair<uint32_t, uint32_t>> runsN, runsF;
    if (ok) {
        std::lock_guard<std::mutex> lk(w.allocMutex);
        ok = w.brickFree.freeCount >= (size_t)nN + 8000 && w.fineFree.freeCount >= nF;
        if (ok) { w.brickFree.take(nN, runsN); w.fineFree.take(nF, runsF); }
    }
    if (!ok) { R.failed = true; return false; }
    const uint8_t* in = raw.data();
    R.flipPage.resize(nP); R.flipData.resize((size_t)nP * 512);
    memcpy(R.flipPage.data(), in, (size_t)nP * 4); in += (size_t)nP * 4;
    memcpy(R.flipData.data(), in, (size_t)nP * 2048); in += (size_t)nP * 2048;
    // local index -> pool index
    std::vector<uint32_t> mapN(nN), mapF(nF);
    { size_t k = 0; for (auto& run : runsN) { for (uint32_t i = 0; i < run.second; ++i) mapN[k++] = run.first + i; } }
    { size_t k = 0; for (auto& run : runsF) { for (uint32_t i = 0; i < run.second; ++i) mapF[k++] = run.first + i; } }
    for (auto& run : runsN) { memcpy(&w.bricks[(size_t)run.first * 512], in, (size_t)run.second * 512); in += (size_t)run.second * 512; }
    for (auto& run : runsF) { memcpy(&w.bricks[(size_t)run.first * 512], in, (size_t)run.second * 512); in += (size_t)run.second * 512; }
    for (auto& run : runsF) { memcpy(&w.fineBits[(size_t)w.fineOf(run.first) * VoxelWorld::FINE_WORDS], in, (size_t)run.second * VoxelWorld::FINE_WORDS * 4); in += (size_t)run.second * VoxelWorld::FINE_WORDS * 4; }
    for (size_t p = 0; p < nP; ++p) {
        // the record names the coarse cell; the page that cell has at the moment is where its bricks go
        uint32_t cell = R.flipPage[p];
        uint32_t page = cell < w.coarse.size() ? w.coarse[cell] : 0u;
        if (!isPage(page)) { page = 0; ok = false; }
        R.flipPage[p] = page;
        for (int i = 0; i < 512; ++i) {
            uint32_t& e = R.flipData[p * 512 + i];
            if (!e) continue;
            uint32_t local = (e & ~kFineFlag) - 1;
            bool fine = (e & kFineFlag) != 0;
            if (!page || local >= (fine ? nF : nN)) { e = 0; ok = false; continue; }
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

// ---------------------------------------------------------------------------------------------------
// pages: far form <-> distant
// ---------------------------------------------------------------------------------------------------
bool WorldStream::readFar(int r, bool withSketches) {
    Region& R = regions[r];
    R.farCell.clear(); R.farData.clear(); R.farAt = 0;
    R.skCount.clear(); R.skData.clear(); R.skAt = 0;
    if (R.nPages == 0) return true;
    FILE* f = fopen((dir + "/far.bin").c_str(), "rb");
    if (!f) return false;
    fseeko(f, (off_t)R.farOffset, SEEK_SET);
    uint32_t hdr[2] = { 0, 0 };
    static thread_local std::vector<uint8_t> raw;
    bool ok = rd(f, hdr, 2) && hdr[0] == kFarMagic && readPacked(f, raw) && raw.size() == (size_t)hdr[1] * 2052;
    fclose(f);
    if (!ok) { fprintf(stderr, "[stream] the pages of region %d could not be read\n", r); return false; }
    R.farCell.resize(hdr[1]); R.farData.resize((size_t)hdr[1] * 512);
    memcpy(R.farCell.data(), raw.data(), (size_t)hdr[1] * 4);
    memcpy(R.farData.data(), raw.data() + (size_t)hdr[1] * 4, (size_t)hdr[1] * 2048);
    // The pages arrive with their bricks' sketches, so the land goes from 40 cm cells straight to 5 cm cells and
    // is never seen as 20 cm blocks. That takes the region's bricks from disk: this thread's time, not the game's.
    uint32_t rh[4] = { 0, 0, 0, 0 };
    static thread_local std::vector<uint8_t> bricks;
    if (!withSketches || R.nNormal + R.nFine == 0 || !readRaw(r, rh, bricks)) return true;
    const uint32_t nP = rh[1], nN = rh[2], nF = rh[3];
    const uint32_t* cell = (const uint32_t*)bricks.data();
    const uint32_t* ent = cell + nP;
    const uint8_t* normal = bricks.data() + (size_t)nP * 2052, *fine = normal + (size_t)nN * 512;
    std::unordered_map<uint32_t, uint32_t> at;
    for (uint32_t q = 0; q < nP; ++q) at[cell[q]] = q;
    R.skCount.assign(R.farCell.size(), 0);
    R.skData.reserve((size_t)(nN + nF) * 4);
    for (size_t p = 0; p < R.farCell.size(); ++p) {
        auto it = at.find(R.farCell[p]);
        if (it == at.end()) continue;
        const uint32_t* be = ent + (size_t)it->second * 512;
        uint32_t* fe = &R.farData[p * 512];
        uint32_t k = 0;
        for (int i = 0; i < 512; ++i) {
            if (!be[i] || !(fe[i] & 0xC0000000u)) continue;
            const uint32_t local = (be[i] & ~kFineFlag) - 1;
            const bool isFine = (be[i] & kFineFlag) != 0;
            uint32_t s[4];
            if (local >= (isFine ? nF : nN) || !sketch::ofBrick((isFine ? fine : normal) + (size_t)local * 512, s)) continue;
            fe[i] |= ++k << sketch::SHIFT;
            R.skData.insert(R.skData.end(), s, s + 4);
        }
        R.skCount[p] = (uint16_t)k;
    }
    return true;
}

void WorldStream::placeFar(Region& R, int budget) {
    VoxelWorld& w = *world;
    size_t end = std::min(R.farCell.size(), R.farAt + (size_t)budget);
    for (; R.farAt < end; ++R.farAt) {
        uint32_t cell = R.farCell[R.farAt];
        const uint32_t n = R.skCount.empty() ? 0u : R.skCount[R.farAt];
        const size_t from = R.skAt;
        R.skAt += n;
        if (cell >= w.coarse.size() || isPage(w.coarse[cell])) continue;
        uint32_t* ent = &R.farData[R.farAt * 512];
        uint32_t base = 0;
        const bool named = n && w.pagesUsed - w.pageHoles.size() < w.pageCap && takeSketches(R, n, &R.skData[from * 4], base);
        if (n && !named) for (int i = 0; i < 512; ++i) if (ent[i] & 0xC0000000u) ent[i] &= ~(sketch::BRICK_BITS << sketch::SHIFT);
        uint32_t pg = w.addPage(ent, cell);
        if (pg && named) nameSketches(pg, base, n);
        if (!pg) { static bool said = false; if (!said) { said = true; fprintf(stderr, "[stream] out of pages: far land stays coarse (raise --pages)\n"); } R.farAt = R.farCell.size(); break; }
        w.coarse[cell] = pg;
        w.dirtyPages.push_back(pg);
        w.dirtyCoarse.push_back(cell);
    }
    if (R.farAt >= R.farCell.size()) {
        R.farCell.clear(); R.farData.clear(); R.farCell.shrink_to_fit(); R.farData.shrink_to_fit();
        R.skCount.clear(); R.skData.clear(); R.skCount.shrink_to_fit(); R.skData.shrink_to_fit(); R.skAt = 0;
        R.state = Unloaded;
    }
}

bool WorldStream::promote(int r) {
    Region& R = regions[r];
    if (R.state != Distant) return R.state >= Unloaded;
    if (!readFar(r, false)) return false;       // at once, so without sketches: they follow (MidLoading)
    R.state = FarPlacing;
    placeFar(R, 1 << 30);
    return true;
}

void WorldStream::promoteAt(ivec3 c) {
    if (c.x < 0 || c.z < 0 || c.x >= world->cdim.x || c.z >= world->cdim.z) return;
    for (int ry = 0; ry < rdim.y; ++ry) promote(regionIndex(c.x / REGION_CELLS, ry, c.z / REGION_CELLS));
}

void WorldStream::demote(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    if (R.state != Unloaded) return;
    if (R.sketched) releaseSketches(R);      // its pages go, and the entries that named the sketches with them
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x) {
        int ci = w.coarseIndex(x, y, z);
        uint32_t c = w.coarse[ci];
        if (!isPage(c)) continue;
        w.coarse[ci] = distantEntry(&w.pages[(size_t)c * 512]) | cellSketchBits(ci);
        w.freePage(c);
        w.dirtyCoarse.push_back((uint32_t)ci);
    }
    R.state = Distant;
}

bool WorldStream::storeFar(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    std::vector<uint32_t> cells;
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x)
        if (isPage(w.coarse[w.coarseIndex(x, y, z)])) cells.push_back((uint32_t)w.coarseIndex(x, y, z));
    R.nPages = (uint32_t)cells.size();
    R.farOffset = farPos; R.farBytes = 0;
    if (cells.empty()) return true;
    std::vector<uint8_t> raw(cells.size() * 2052);
    memcpy(raw.data(), cells.data(), cells.size() * 4);
    for (size_t i = 0; i < cells.size(); ++i) memcpy(raw.data() + cells.size() * 4 + i * 2048, &w.pages[(size_t)w.coarse[cells[i]] * 512], 2048);
    uint32_t hdr[2] = { kFarMagic, (uint32_t)cells.size() };
    uint64_t packed = 0;
    fseeko(farFile, (off_t)farPos, SEEK_SET);
    if (!wr(farFile, hdr, 2) || !writePacked(farFile, raw.data(), raw.size(), 3, 1, packed)) return false;
    R.farBytes = 8 + packed;
    farPos += R.farBytes;
    return true;
}

// Far-form entries for every brick of the region, the list of its bricks, and a copy on disk if it was edited.
// far: the region goes on to its distant form at once, so its bricks need leave no sketches.
void WorldStream::prepareLeave(int r, bool far) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    if (R.failed && !creating) {          // "failed" doubles as the edited flag while a region is leaving
        std::string path = dir + "/overlay_" + std::to_string(r) + ".bin";
        FILE* f = fopen(path.c_str(), "wb");
        uint64_t bytes = 0;
        if (f) { R.overlay = writeRegion(r, f, bytes, 1, 1); fclose(f); }
    }
    R.failed = false;
    R.flipPage.clear(); R.flipData.clear(); R.runs.clear();
    R.skCount.clear(); R.skData.clear(); R.skAt = 0; R.skOr = false;
    R.runAt = R.runDone = R.flipAt = 0;
    // On its way out of full detail a region is still within the middle tier: its bricks leave a sketch each.
    const bool sk = !far && !creating && cfg.sketches && cfg.brickSketches && w.skCap > w.skStatic && !R.sketched;
    std::vector<uint32_t> all;
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x) {
        uint32_t c = w.coarse[w.coarseIndex(x, y, z)];
        if (!isPage(c)) continue;
        const uint32_t* pg = &w.pages[(size_t)c * 512];
        size_t at = R.flipData.size();
        bool any = false;
        uint32_t k = 0;
        R.flipData.resize(at + 512, 0u);
        for (int i = 0; i < 512; ++i) {
            uint32_t e = pg[i];
            if (!isBrick(e)) continue;
            any = true;
            all.push_back(e);
            R.flipData[at + i] = farEntry(&w.bricks[(size_t)e * 512]);
            uint32_t s[4];
            if (sk && sketch::ofBrick(&w.bricks[(size_t)e * 512], s)) { R.flipData[at + i] |= ++k << sketch::SHIFT; R.skData.insert(R.skData.end(), s, s + 4); }
        }
        if (any) { R.flipPage.push_back(c); if (sk) R.skCount.push_back((uint16_t)k); } else R.flipData.resize(at);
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
    const uint32_t skBits = sketch::BRICK_BITS << sketch::SHIFT;
    for (size_t p = R.flipAt; p < end; ++p) {
        uint32_t page = R.flipPage[p];
        // the sketches the entries of this page name: a run of the pool, if there is room for one
        const uint32_t n = R.skCount.empty() ? 0u : R.skCount[p];
        const size_t from = R.skAt;
        R.skAt += n;
        if (!page) continue;
        bool named = false;
        uint32_t base = 0;
        if (n && takeSketches(R, n, &R.skData[from * 4], base)) { nameSketches(page, base, n); named = true; }
        uint32_t* pg = &w.pages[(size_t)page * 512];
        const uint32_t* src = &R.flipData[p * 512];
        if (R.skOr) {       // entries in far form gain the number of their sketch
            if (!named) continue;
            for (int i = 0; i < 512; ++i) if (src[i] && (pg[i] & 0xC0000000u) && !(pg[i] & skBits)) pg[i] |= src[i];
        } else for (int i = 0; i < 512; ++i) if (src[i]) pg[i] = named ? src[i] : ((src[i] & 0xC0000000u) ? src[i] & ~skBits : src[i]);
        w.dirtyPages.push_back(page);
    }
    R.flipAt = end;
}

void WorldStream::clearFlips(Region& R) {
    R.flipPage.clear(); R.flipData.clear(); R.skCount.clear(); R.skData.clear();
    R.flipPage.shrink_to_fit(); R.flipData.shrink_to_fit(); R.skCount.shrink_to_fit(); R.skData.shrink_to_fit();
    R.flipAt = R.skAt = 0; R.skOr = false;
}

// ---------------------------------------------------------------------------------------------------
// sketches
// ---------------------------------------------------------------------------------------------------
bool WorldStream::readRaw(int r, uint32_t hdr[4], std::vector<uint8_t>& raw) const {
    const Region& R = regions[r];
    FILE* f;
    if (R.overlay) f = fopen((dir + "/overlay_" + std::to_string(r) + ".bin").c_str(), "rb");
    else {
        f = fopen((dir + "/regions.bin").c_str(), "rb");
        if (f) fseeko(f, (off_t)R.offset, SEEK_SET);
    }
    if (!f) return false;
    bool ok = rd(f, hdr, 4) && hdr[0] == kRegionMagic && readPacked(f, raw);
    fclose(f);
    return ok && raw.size() == (size_t)hdr[1] * 4 + (size_t)hdr[1] * 2048 + (size_t)hdr[2] * 512 + (size_t)hdr[3] * 1024;
}

// The brick sketches of a region in far form, from its bricks on disk: flip lists that add the sketch numbers
// to the page entries (applyFlips with skOr).
bool WorldStream::readMid(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    R.flipPage.clear(); R.flipData.clear(); R.skCount.clear(); R.skData.clear();
    R.flipAt = R.skAt = 0; R.skOr = true;
    uint32_t hdr[4] = { 0, 0, 0, 0 };
    static thread_local std::vector<uint8_t> raw;
    if (!readRaw(r, hdr, raw)) { R.noSketch = true; return false; }
    const uint32_t nP = hdr[1], nN = hdr[2], nF = hdr[3];
    const uint32_t* cell = (const uint32_t*)raw.data();
    const uint32_t* ent = cell + nP;
    const uint8_t* normal = raw.data() + (size_t)nP * 2052, *fine = normal + (size_t)nN * 512;
    R.flipPage.resize(nP); R.flipData.assign((size_t)nP * 512, 0u); R.skCount.resize(nP);
    R.skData.reserve((size_t)(nN + nF) * 4);
    for (uint32_t p = 0; p < nP; ++p) {
        uint32_t page = cell[p] < w.coarse.size() ? w.coarse[cell[p]] : 0u;
        R.flipPage[p] = isPage(page) ? page : 0u;
        uint32_t k = 0;
        for (int i = 0; i < 512; ++i) {
            const uint32_t e = ent[(size_t)p * 512 + i];
            if (!e) continue;
            const uint32_t local = (e & ~kFineFlag) - 1;
            const bool isFine = (e & kFineFlag) != 0;
            if (local >= (isFine ? nF : nN)) continue;
            uint32_t s[4];
            if (!sketch::ofBrick((isFine ? fine : normal) + (size_t)local * 512, s)) continue;
            R.flipData[(size_t)p * 512 + i] = ++k << sketch::SHIFT;
            R.skData.insert(R.skData.end(), s, s + 4);
        }
        R.skCount[p] = (uint16_t)k;
    }
    return true;
}

bool WorldStream::takeSketches(Region& R, uint32_t n, const uint32_t* data, uint32_t& base) {
    VoxelWorld& w = *world;
    std::vector<std::pair<uint32_t, uint32_t>> got;
    if (!w.skFree.take(n, got) || got.size() != 1) {      // the sketches of a page lie together
        for (auto& g : got) w.skFree.give(g.first, g.second);
        return false;
    }
    base = got[0].first;
    memcpy(w.sketchAt(base), data, (size_t)n * 16);
    w.skUploads.push_back({ w.skTable + base, n });
    if (!R.skRuns.empty() && R.skRuns.back().first + R.skRuns.back().second == base) R.skRuns.back().second += n; else R.skRuns.push_back(got[0]);
    R.sketched = true;
    return true;
}
void WorldStream::nameSketches(uint32_t page, uint32_t base, uint32_t) {
    world->pageSketchBase(page) = base;
    world->skUploads.push_back({ world->skCols + page, 1u });
}

void WorldStream::releaseSketches(Region& R) {
    for (auto& run : R.skRuns) world->skFree.give(run.first, run.second);
    R.skRuns.clear(); R.skRuns.shrink_to_fit();
    R.sketched = false;
}

uint32_t WorldStream::cellSketchBits(int ci) const {
    if (colStart.empty()) return 0;
    const VoxelWorld& w = *world;
    const int cx = ci % w.cdim.x, cz = ci / (w.cdim.x * w.cdim.y);
    const int col = cx / REGION_CELLS + rdim.x * (cz / REGION_CELLS);
    auto a = colCells.begin() + colStart[col], b = colCells.begin() + colStart[col + 1];
    auto it = std::lower_bound(a, b, (uint32_t)ci);
    if (it == b || *it != (uint32_t)ci) return 0;
    const uint32_t k = (uint32_t)(it - a) + 1;
    return k <= sketch::CELL_BITS ? k << sketch::SHIFT : 0u;
}

// Every coarse cell that has a page on disk gets a sketch, worked out from the land's voxels: the pages in far
// form say which bricks are uniform, the region records hold the others. One pass over both files, once per world.
bool WorldStream::buildSketchFile(int threads) {
    const auto t0 = std::chrono::steady_clock::now();
    const int nCols = rdim.x * rdim.z;
    std::vector<std::vector<uint32_t>> cells(regions.size()), data(regions.size());
    std::atomic<int> next{0}, done{0};
    std::atomic<bool> ok{true};
    std::mutex say;
    printf("[sketch] working out how the land looks from afar (once per world)...\n"); fflush(stdout);
    auto work = [&]() {
        std::vector<uint8_t> farRaw, raw;
        static thread_local sketch::CellSource src;
        FILE* ff = fopen((dir + "/far.bin").c_str(), "rb");
        if (!ff) { ok = false; return; }
        for (int r; (r = next++) < (int)regions.size();) {
            const Region& R = regions[r];
            if (R.nPages) {
                uint32_t fh[2] = { 0, 0 };
                fseeko(ff, (off_t)R.farOffset, SEEK_SET);
                if (!(rd(ff, fh, 2) && fh[0] == kFarMagic && readPacked(ff, farRaw) && farRaw.size() == (size_t)fh[1] * 2052)) { ok = false; continue; }
                uint32_t hdr[4] = { 0, 0, 0, 0 };
                raw.clear();
                if (R.nNormal + R.nFine > 0 && !readRaw(r, hdr, raw)) { ok = false; continue; }
                const uint32_t nP = hdr[1], nN = hdr[2], nF = hdr[3];
                const uint32_t* rCell = (const uint32_t*)raw.data();
                const uint32_t* rEnt = rCell + nP;
                const uint8_t* normal = raw.data() + (size_t)nP * 2052, *fine = normal + (size_t)nN * 512;
                std::unordered_map<uint32_t, uint32_t> at;
                for (uint32_t q = 0; q < nP; ++q) at[rCell[q]] = q;
                const uint32_t* fCell = (const uint32_t*)farRaw.data();
                const uint32_t* fEnt = fCell + fh[1];
                for (uint32_t p = 0; p < fh[1]; ++p) {
                    auto it = at.find(fCell[p]);
                    const uint32_t* be = it == at.end() ? nullptr : rEnt + (size_t)it->second * 512;
                    const uint32_t* fe = fEnt + (size_t)p * 512;
                    for (int i = 0; i < 512; ++i) {
                        src.data[i] = nullptr; src.uniform[i] = 0;
                        if (be && be[i]) {
                            const uint32_t local = (be[i] & ~kFineFlag) - 1;
                            const bool isFine = (be[i] & kFineFlag) != 0;
                            if (local < (isFine ? nF : nN)) src.data[i] = (isFine ? fine : normal) + (size_t)local * 512;
                        } else if (fe[i] & SOLID_BIT) src.uniform[i] = (uint8_t)(fe[i] & 255u);
                    }
                    uint32_t s[4];
                    if (sketch::ofCell(src, s)) { cells[r].push_back(fCell[p]); data[r].insert(data[r].end(), s, s + 4); }
                }
            }
            const int d = ++done;
            if (d % 64 == 0 || d == (int)regions.size()) {
                std::lock_guard<std::mutex> lk(say);
                printf("  far detail %d/%zu  (%.0fs)\r", d, regions.size(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()); fflush(stdout);
            }
        }
        fclose(ff);
    };
    {
        std::vector<std::thread> th;
        for (int i = 0; i < std::max(1, threads); ++i) th.emplace_back(work);
        for (auto& t : th) t.join();
    }
    if (!ok) { fprintf(stderr, "\n[sketch] the world files could not be read completely\n"); return false; }
    std::vector<uint32_t> counts((size_t)nCols, 0u), allCells, allData;
    std::vector<std::pair<uint32_t, const uint32_t*>> col;
    for (int z = 0; z < rdim.z; ++z) for (int x = 0; x < rdim.x; ++x) {
        col.clear();
        for (int y = 0; y < rdim.y; ++y) {
            const int r = regionIndex(x, y, z);
            for (size_t i = 0; i < cells[r].size(); ++i) col.push_back({ cells[r][i], &data[r][i * 4] });
        }
        std::sort(col.begin(), col.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        if (col.size() > sketch::CELL_BITS) col.resize(sketch::CELL_BITS);
        counts[(size_t)x + (size_t)rdim.x * z] = (uint32_t)col.size();
        for (auto& c : col) { allCells.push_back(c.first); allData.insert(allData.end(), c.second, c.second + 4); }
    }
    std::vector<uint8_t> raw((counts.size() + allCells.size() + allData.size()) * 4);
    memcpy(raw.data(), counts.data(), counts.size() * 4);
    if (!allCells.empty()) {
        memcpy(raw.data() + counts.size() * 4, allCells.data(), allCells.size() * 4);
        memcpy(raw.data() + (counts.size() + allCells.size()) * 4, allData.data(), allData.size() * 4);
    }
    const std::string tmp = dir + "/sketch.tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    uint32_t hdr[4] = { kSketchMagic, (uint32_t)nCols, (uint32_t)allCells.size(), 0u };
    uint64_t packed = 0;
    bool good = wr(f, hdr, 4) && writePacked(f, raw.data(), raw.size(), 3, std::max(1, threads), packed);
    good = (fclose(f) == 0) && good;
    std::error_code ec;
    if (good) std::filesystem::rename(tmp, dir + "/sketch.bin", ec);
    printf("\n[sketch] %zu cells of the land sketched in %.1fs (%.0f MB on disk)\n", allCells.size(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), (packed + 16) / 1048576.0);
    return good && !ec;
}

bool WorldStream::loadSketchFile() {
    VoxelWorld& w = *world;
    const uint32_t nCols = (uint32_t)(rdim.x * rdim.z);
    colStart.clear(); colCells.clear();
    std::vector<uint8_t> raw;
    uint32_t hdr[4] = { 0, 0, 0, 0 };
    bool ok = false;
    if (cfg.sketches) {
        FILE* f = fopen((dir + "/sketch.bin").c_str(), "rb");
        if (f) {
            ok = rd(f, hdr, 4) && hdr[0] == kSketchMagic && hdr[1] == nCols && readPacked(f, raw) && raw.size() == ((size_t)nCols + (size_t)hdr[2] * 5) * 4;
            fclose(f);
        }
    }
    const uint32_t total = ok ? hdr[2] : 0u;
    w.initSketches((uint32_t)rdim.x, nCols, total, cfg.sketches && cfg.brickSketches ? (uint32_t)cfg.sketchPool : 0u);
    if (!ok) return false;
    const uint32_t* counts = (const uint32_t*)raw.data();
    colStart.resize((size_t)nCols + 1);
    colStart[0] = 0;
    for (uint32_t c = 0; c < nCols; ++c) { colStart[c + 1] = colStart[c] + counts[c]; w.colSketchBase(c) = colStart[c]; }
    if (colStart[nCols] != total) { colStart.clear(); return false; }
    colCells.assign(counts + nCols, counts + nCols + total);
    if (total) memcpy(w.sketchAt(0), counts + nCols + total, (size_t)total * 16);
    for (uint32_t c = 0; c < nCols; ++c)
        for (uint32_t i = colStart[c]; i < colStart[c + 1]; ++i) {
            const uint32_t cell = colCells[i];
            if (cell < w.coarse.size() && (w.coarse[cell] & 0xC0000000u)) w.coarse[cell] |= (i - colStart[c] + 1) << sketch::SHIFT;
        }
    return true;
}


void WorldStream::finishLoad(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x)
        w.coarseLive[w.coarseIndex(x, y, z)] = 1;
    R.runs.clear();
    clearFlips(R);
    if (R.sketched) releaseSketches(R);      // every entry that named one names a brick now
    R.noSketch = false;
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
    R.runs.clear();
    clearFlips(R);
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
    if (farFile) fclose(farFile);
    farFile = fopen((dir + "/far.bin").c_str(), "wb");
    farPos = 0;
    for (auto& R : regions) R.state = Unloaded;      // an empty region has all its (no) pages
    return data != nullptr && farFile != nullptr;
}

void WorldStream::adopt(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x) {
        uint32_t c = w.coarse[w.coarseIndex(x, y, z)];
        if (!isPage(c)) continue;
        const uint32_t* pg = &w.pages[(size_t)c * 512];
        for (int i = 0; i < 512; ++i) if (isBrick(pg[i])) { w.brickOwner[pg[i]] = c * 512 + i; w.updateBrickMask(pg[i]); }
    }
    R.state = Loaded;
}

bool WorldStream::store(int r, int threads) {
    Region& R = regions[r];
    uint64_t bytes = 0;
    fseeko(data, (off_t)writePos, SEEK_SET);
    if (!writeRegion(r, data, bytes, threads, 3)) return false;
    R.offset = writePos; R.bytes = bytes;
    writePos += bytes;
    fflush(data);
    return true;
}

// Whether the region was edited is noted in `failed`, for prepareLeave.
void WorldStream::startLeave(int r) {
    VoxelWorld& w = *world;
    Region& R = regions[r];
    bool edited = false;
    for (int z = R.c0.z; z < R.c1.z; ++z) for (int y = R.c0.y; y < R.c1.y; ++y) for (int x = R.c0.x; x < R.c1.x; ++x) {
        uint8_t& l = w.coarseLive[w.coarseIndex(x, y, z)];
        edited |= (l & 2) != 0;
        if (!creating) l = 0;
    }
    R.failed = edited;
}

void WorldStream::evict(int r) {
    if (regions[r].state != Loaded) return;
    startLeave(r);
    prepareLeave(r);
    applyFlips(regions[r], 1 << 30);
    finishLeave(r);
}

bool WorldStream::fetch(int r) {
    Region& R = regions[r];
    if (R.state == Distant && !promote(r)) return false;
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
    if (farFile) { fclose(farFile); farFile = nullptr; }
    for (size_t r = 0; r < regions.size(); ++r) demote((int)r);      // the index holds the whole land in distant form
    FILE* f = fopen((dir + "/index.bin").c_str(), "wb");
    if (!f) return false;
    uint64_t hdr[8] = { kIndexMagic, (uint64_t)w.dim.x, (uint64_t)w.dim.y, (uint64_t)w.dim.z, 0, regions.size(), ycut.size(), extra.size() };
    bool ok = wr(f, hdr, 8) && wr(f, ycut.data(), ycut.size());
    for (auto& R : regions) {
        uint64_t rec[7] = { R.offset, R.bytes, R.nNormal, R.nFine, R.nPages, R.farOffset, R.farBytes };
        ok = ok && wr(f, rec, 7);
    }
    uint64_t packed = 0;
    ok = ok && writePacked(f, (const uint8_t*)w.coarse.data(), w.coarse.size() * 4, 3, (int)std::max(1u, std::thread::hardware_concurrency()), packed) && wr(f, extra.data(), extra.size());
    fclose(f);
    creating = false;
    return ok;
}

// ---------------------------------------------------------------------------------------------------
// putting right a part of a finished world
// ---------------------------------------------------------------------------------------------------
namespace {
struct IndexFile {
    uint64_t hdr[8] = {};
    std::vector<int> ycut;
    std::vector<uint64_t> rec;               // 7 a region, as finishCreate writes them
    std::vector<uint32_t> coarse;
    std::vector<uint8_t> extra;
    bool read(const std::string& path) {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) return false;
        std::vector<uint8_t> raw;
        bool ok = rd(f, hdr, 8) && hdr[0] == kIndexMagic;
        if (ok) { ycut.resize(hdr[6]); rec.resize(hdr[5] * 7); extra.resize(hdr[7]); }
        ok = ok && rd(f, ycut.data(), ycut.size()) && rd(f, rec.data(), rec.size()) && readPacked(f, raw) && raw.size() % 4 == 0 && rd(f, extra.data(), extra.size());
        fclose(f);
        if (ok) { coarse.resize(raw.size() / 4); memcpy(coarse.data(), raw.data(), raw.size()); }
        return ok;
    }
    bool write(const std::string& path) {
        hdr[7] = extra.size();
        FILE* f = fopen(path.c_str(), "wb");
        if (!f) return false;
        uint64_t packed = 0;
        const bool ok = wr(f, hdr, 8) && wr(f, ycut.data(), ycut.size()) && wr(f, rec.data(), rec.size()) &&
                        writePacked(f, (const uint8_t*)coarse.data(), coarse.size() * 4, 3, (int)std::max(1u, std::thread::hardware_concurrency()), packed) && wr(f, extra.data(), extra.size());
        return fclose(f) == 0 && ok;
    }
};
// Appends a stretch of one file to another; at becomes where it lies there.
bool appendBytes(FILE* from, FILE* to, uint64_t& at, uint64_t bytes) {
    std::vector<uint8_t> buf(bytes);
    fseeko(from, (off_t)at, SEEK_SET);
    if (!rd(from, buf.data(), buf.size())) return false;
    fseeko(to, 0, SEEK_END);
    at = (uint64_t)ftello(to);
    return wr(to, buf.data(), buf.size());
}
}

// The files only grow, and the index that points into them is replaced last: a run that is broken off leaves the
// world as it was.
bool WorldStream::graft(const std::string& dir, const std::string& from, const std::function<bool(int, int)>& wanted,
                        const std::function<bool(const std::vector<uint8_t>& fresh, std::vector<uint8_t>& kept)>& merge) {
    IndexFile A, B;
    if (!A.read(dir + "/index.bin") || !B.read(from + "/index.bin")) return false;
    for (int i = 0; i < 7; ++i) if (A.hdr[i] != B.hdr[i]) return false;          // another size of land, or other layers
    if (A.ycut != B.ycut || A.coarse.size() != B.coarse.size() || !merge(B.extra, A.extra)) return false;
    VoxelWorld w;
    w.init(ivec3((int)A.hdr[1], (int)A.hdr[2], (int)A.hdr[3]), 64, 16, 16);
    WorldStream st;
    st.world = &w;
    st.layout(A.ycut);
    LightStore la, lb;
    const ivec3 lc = w.dim / LIGHT_CELL;
    if (st.regions.size() * 7 != A.rec.size() || w.coarse.size() != A.coarse.size() || !la.open(dir + "/light.bin", lc) || !lb.open(from + "/light.bin", lc)) return false;
    FILE* f[4] = { fopen((from + "/regions.bin").c_str(), "rb"), fopen((dir + "/regions.bin").c_str(), "r+b"), fopen((from + "/far.bin").c_str(), "rb"), fopen((dir + "/far.bin").c_str(), "r+b") };
    fclose(la.f); la.f = fopen((dir + "/light.bin").c_str(), "r+b");
    bool ok = f[0] && f[1] && f[2] && f[3] && la.f;
    std::vector<uint8_t> texels(LIGHT_BLOCK_BYTES);
    for (int z = 0; ok && z < st.rdim.z; ++z) for (int x = 0; ok && x < st.rdim.x; ++x) {
        if (!wanted(x, z)) continue;
        for (int y = 0; ok && y < st.rdim.y; ++y) {
            const int r = st.regionIndex(x, y, z);
            uint64_t* a = &A.rec[(size_t)r * 7];
            memcpy(a, &B.rec[(size_t)r * 7], 7 * 8);
            ok = appendBytes(f[0], f[1], a[0], a[1]) && appendBytes(f[2], f[3], a[5], a[6]);
            const Region& R = st.regions[r];
            for (int cz = R.c0.z; cz < R.c1.z; ++cz) for (int cy = R.c0.y; cy < R.c1.y; ++cy) for (int cx = R.c0.x; cx < R.c1.x; ++cx) { const size_t c = (size_t)w.coarseIndex(cx, cy, cz); A.coarse[c] = B.coarse[c]; }
        }
        for (int y = 0; y < la.bdim.y; ++y) {          // a block of light is as wide as a region
            const int b = la.index(ivec3(x, y, z));
            if (lb.table[b] < 2) { la.table[b] = lb.table[b]; continue; }
            lb.read(b, texels.data());
            la.put(b, 2, texels.data());
        }
    }
    for (int i = 0; i < 4; ++i) if (f[i]) ok = (fclose(f[i]) == 0) && ok;
    if (!ok) return false;
    w.coarse = A.coarse;                               // the empty space between the cells is measured over the whole land
    w.computeCoarseDistances(0);
    A.coarse = w.coarse;
    std::error_code ec;
    if (!A.write(dir + "/index.tmp") || !la.finish()) return false;
    std::filesystem::rename(dir + "/index.tmp", dir + "/index.bin", ec);
    if (!ec) std::filesystem::remove(dir + "/sketch.bin", ec);       // drawn anew when the world is next opened
    return !ec;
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

bool WorldStream::open(const std::string& d, VoxelWorld& w, std::vector<uint8_t>& extra, size_t brickCap, size_t fineCap, size_t pageCap) {
    world = &w; dir = d; creating = false;
    FILE* f = fopen((dir + "/index.bin").c_str(), "rb");
    if (!f) return false;
    uint64_t hdr[8];
    bool ok = rd(f, hdr, 8) && hdr[0] == kIndexMagic;
    if (ok) {
        std::vector<int> yc(hdr[6]);
        ok = rd(f, yc.data(), yc.size());
        w.init(ivec3((int)hdr[1], (int)hdr[2], (int)hdr[3]), brickCap, fineCap, pageCap);
        layout(yc);
        ok = ok && regions.size() == hdr[5];
        for (auto& R : regions) {
            uint64_t rec[7];
            ok = ok && rd(f, rec, 7);
            R.offset = rec[0]; R.bytes = rec[1]; R.nNormal = (uint32_t)rec[2]; R.nFine = (uint32_t)rec[3]; R.nPages = (uint32_t)rec[4];
            R.farOffset = rec[5]; R.farBytes = rec[6];
            R.state = Distant;
        }
        std::vector<uint8_t> raw;
        ok = ok && readPacked(f, raw) && raw.size() == w.coarse.size() * 4;
        if (ok) memcpy(w.coarse.data(), raw.data(), raw.size());
        extra.resize(hdr[7]);
        ok = ok && rd(f, extra.data(), extra.size());
        std::fill(w.coarseLive.begin(), w.coarseLive.end(), (uint8_t)0);
        if (ok) {
            if (cfg.sketches && !std::filesystem::exists(dir + "/sketch.bin")) buildSketchFile((int)std::max(1u, std::thread::hardware_concurrency()));
            loadSketchFile();
        }
        w.distancesValid = true;
        w.coarseDirty = false;
    }
    fclose(f);
    if (!ok) return false;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(dir, ec)) {
        std::string n = e.path().filename().string();
        if (n.rfind("overlay_", 0) == 0) std::filesystem::remove(e.path(), ec);
    }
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
        else if (R.state == FarLoading) readFar(r, cfg.sketches && cfg.brickSketches && world->skCap > world->skStatic);
        else if (R.state == MidLoading) readMid(r);
        std::lock_guard<std::mutex> lk(qMutex);
        doneList.push_back(r);
    }
}

void WorldStream::post(int r) {
    { std::lock_guard<std::mutex> lk(qMutex); queue.push_back(r); }
    qCv.notify_one();
}

// What a player waits for after a jump is the land close by. It comes in full, the land further out in far form, and
// the bricks' sketches of that follow while the game runs (update: wantMid) unless cfg.waitSketches asks for them now.
// Reading, unpacking and packing run on all cores; putting the results into the world is this thread's work alone.
void WorldStream::loadAround(vec3 cam) {
    VoxelWorld& w = *world;
    typedef std::chrono::steady_clock Clock;
    const Clock::time_point t0 = Clock::now();
    auto since = [&]() { return std::chrono::duration<double>(Clock::now() - t0).count(); };

    // the background thread hands over what it holds, wherever that lies
    for (bool busy = true; busy;) {
        std::vector<int> done;
        { std::lock_guard<std::mutex> lk(qMutex); done.swap(doneList); }
        for (int r : done) picked(r);
        busy = false;
        for (size_t r = 0; r < regions.size(); ++r) {
            Region& R = regions[r];
            if (R.state == FarPlacing) placeFar(R, 1 << 30);
            if (R.state == Uploading) {
                for (; R.runAt < R.runs.size(); ++R.runAt, R.runDone = 0) w.uploadRuns.push_back({ R.runs[R.runAt].first + (uint32_t)R.runDone, R.runs[R.runAt].second - (uint32_t)R.runDone });
                R.state = Flipping;
            }
            if (R.state == MidPlacing) { applyFlips(R, 1 << 30); finishMid((int)r); }
            if (R.state == Flipping) { applyFlips(R, 1 << 30); finishLoad((int)r); }
            if (R.state == Unflipping) { applyFlips(R, 1 << 30); finishLeave((int)r); }
            busy |= !resting(R.state);
        }
        if (busy) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // `read` on all cores, then `place` here in the order of the list. A batch at a time: an unpacked region is tens of MB.
    const size_t threads = std::max(1u, std::thread::hardware_concurrency());
    auto inBatches = [&](const std::vector<int>& list, const std::function<bool(int)>& read, const std::function<void(int, bool)>& place) {
        std::vector<char> ok(list.size(), 0);
        for (size_t base = 0; base < list.size(); base += threads) {
            const size_t end = std::min(list.size(), base + threads);
            std::vector<std::thread> th;
            for (size_t i = base; i < end; ++i) th.emplace_back([&, i]() { ok[i] = read(list[i]); });
            for (auto& t : th) t.join();
            for (size_t i = base; i < end; ++i) place(list[i], ok[i] != 0);
        }
    };
    auto isFar = [&](const Region& R) { return farDistanceTo(R, cam) > cfg.farRadius + cfg.farMargin; };
    typedef std::vector<std::pair<float, int>> Order;
    auto byDistance = [](Order& o) { std::sort(o.begin(), o.end()); std::vector<int> v; for (auto& e : o) v.push_back(e.second); return v; };

    // the land left behind makes room; if the new land needs it, so does what lies just outside the radius
    size_t need = 0, needFine = 0;
    for (const Region& R : regions) if (R.state != Loaded && distanceTo(R, cam) < cfg.loadRadius) { need += R.nNormal; needFine += R.nFine; }
    size_t room = w.brickFree.freeCount, roomFine = w.fineFree.freeCount;
    for (const Region& R : regions) if (R.state == Loaded && distanceTo(R, cam) > cfg.loadRadius + cfg.unloadMargin) { room += R.nNormal; roomFine += R.nFine; }
    const float keep = room >= need + BRICKS_SPARE && roomFine >= needFine ? cfg.loadRadius + cfg.unloadMargin : cfg.loadRadius;
    std::vector<int> out;
    for (size_t r = 0; r < regions.size(); ++r) if (regions[r].state == Loaded && distanceTo(regions[r], cam) > keep) { startLeave((int)r); out.push_back((int)r); }
    inBatches(out, [&](int r) { prepareLeave(r, isFar(regions[r])); return true; }, [&](int r, bool) { applyFlips(regions[r], 1 << 30); finishLeave(r); });
    for (size_t r = 0; r < regions.size(); ++r) if (regions[r].state == Unloaded && !regions[r].overlay && isFar(regions[r])) demote((int)r);
    const double tLeft = since();

    // pages, nearest first, as far as the pool goes
    Order order;
    for (size_t r = 0; r < regions.size(); ++r) {
        Region& R = regions[r];
        if (R.state != Distant) continue;
        const float d = farDistanceTo(R, cam);
        if (d >= cfg.farRadius) continue;
        if (R.nPages == 0) R.state = Unloaded; else order.push_back({ d, (int)r });
    }
    std::vector<int> list = byDistance(order);
    size_t pages = pagesFree();
    for (size_t i = 0; i < list.size(); ++i) {
        const size_t n = regions[list[i]].nPages;
        if (pages < n + 4096) { list.resize(i); break; }
        pages -= n;
    }
    inBatches(list, [&](int r) { return readFar(r, false); }, [&](int r, bool ok) { if (ok) { regions[r].state = FarPlacing; placeFar(regions[r], 1 << 30); } });
    const double tPages = since();

    // the land close by in full, nearest first, as far as the pool goes
    order.clear();
    for (size_t r = 0; r < regions.size(); ++r) {
        const float d = distanceTo(regions[r], cam);
        if (regions[r].state == Unloaded && d < cfg.loadRadius) order.push_back({ d, (int)r });
    }
    list.clear();
    room = w.brickFree.freeCount; roomFine = w.fineFree.freeCount;
    bool full = false;
    for (int r : byDistance(order)) {
        const Region& R = regions[r];
        if (R.nNormal + R.nFine == 0 && !R.overlay) { finishLoad(r); continue; }
        full = full || room < (size_t)R.nNormal + BRICKS_SPARE || roomFine < R.nFine;
        if (full) continue;
        room -= R.nNormal; roomFine -= R.nFine;
        list.push_back(r);
    }
    inBatches(list, [&](int r) { return readRegion(r); }, [&](int r, bool ok) {
        Region& R = regions[r];
        if (!ok) { R.failed = false; return; }
        for (auto& run : R.runs) w.uploadRuns.push_back(run);
        applyFlips(R, 1 << 30);
        finishLoad(r);
    });
    const double tNear = since();

    if (cfg.waitSketches && cfg.sketches && cfg.brickSketches && w.skCap > w.skStatic) {
        order.clear();
        for (size_t r = 0; r < regions.size(); ++r) {
            const Region& R = regions[r];
            if (R.state != Unloaded || R.sketched || R.noSketch || R.nNormal + R.nFine == 0) continue;
            const float d = farDistanceTo(R, cam);
            if (d < cfg.farRadius) order.push_back({ d, (int)r });
        }
        list.clear();
        size_t skRoom = w.skFree.freeCount;
        for (int r : byDistance(order)) {
            const size_t n = (size_t)regions[r].nNormal + regions[r].nFine;
            if (skRoom < n + 4096) continue;
            skRoom -= n;
            list.push_back(r);
        }
        inBatches(list, [&](int r) { return readMid(r); }, [&](int r, bool) {
            applyFlips(regions[r], 1 << 30);
            finishMid(r);
        });
    }
    scanAll = 2;
    if (getenv("VX_STREAM")) printf("[stream] around (%.0f %.0f %.0f) in %.2fs: %zu regions left %.2f, far pages %.2f, near land %.2f, sketches %.2f\n", cam.x, cam.y, cam.z, since(), out.size(), tLeft, tPages - tLeft, tNear - tPages, since() - tNear);
}

// What the background thread has finished with a region is ready to be put in place.
void WorldStream::picked(int r) {
    Region& R = regions[r];
    if (R.state == Loading) {
        if (R.failed) { R.failed = false; R.state = Unloaded; }
        else R.state = Uploading;
    } else if (R.state == Leaving) R.state = Unflipping;
    else if (R.state == FarLoading) R.state = FarPlacing;
    else if (R.state == MidLoading) R.state = MidPlacing;
}

void WorldStream::finishMid(int r) {
    Region& R = regions[r];
    if (!R.sketched) R.noSketch = true; else sketchedLate.push_back(r);
    clearFlips(R);
    R.state = Unloaded;
}

void WorldStream::update(vec3 cam) {
    VoxelWorld& w = *world;
    std::vector<int> done;
    { std::lock_guard<std::mutex> lk(qMutex); done.swap(doneList); }
    for (int r : done) picked(r);
    const float share = glm::mix(1.f, cfg.leanShare, glm::clamp((lastFrameMs - cfg.easyMs) / std::max(cfg.heavyMs - cfg.easyMs, 0.1f), 0.f, 1.f));
    size_t bytes = std::max<size_t>((size_t)(cfg.uploadBytes * share), 256u << 10);
    int flips = std::max(16, (int)(cfg.flipPages * share)), farBudget = std::max(8, (int)(cfg.farPages * share));
    bool busy = false;
    // The island has thousands of regions and nearly all of them are far away and at rest. Most frames look only
    // at the columns within reach of the camera; every 64th frame, and for as long as anything is found out
    // there (after the camera jumped), all of them.
    const float reach = cfg.farRadius + cfg.farMargin + 64.f, rs = REGION_CELLS * COARSE_VOX * VOXEL_SIZE;
    const int wx0 = std::max(0, (int)std::floor((cam.x - reach) / rs)), wx1 = std::min(rdim.x - 1, (int)std::floor((cam.x + reach) / rs));
    const int wz0 = std::max(0, (int)std::floor((cam.z - reach) / rs)), wz1 = std::min(rdim.z - 1, (int)std::floor((cam.z + reach) / rs));
    static const bool scanEverything = getenv("VX_SCAN_ALL") != nullptr;     // for comparison: look at every region every frame
    const bool all = scanEverything || scanAll > 0 || (scanFrame++ & 63u) == 0;
    scan.clear();
    if (all) { scan.resize(regions.size()); for (size_t i = 0; i < regions.size(); ++i) scan[i] = (int)i; }
    else for (int z = wz0; z <= wz1; ++z) for (int y = 0; y < rdim.y; ++y) for (int x = wx0; x <= wx1; ++x) scan.push_back(regionIndex(x, y, z));
    bool outside = false;
    if (all) {
        for (int z = 0; z < rdim.z; ++z) for (int y = 0; y < rdim.y; ++y) for (int x = 0; x < rdim.x; ++x) {
            if (x >= wx0 && x <= wx1 && z >= wz0 && z <= wz1) continue;
            const Region& Q = regions[regionIndex(x, y, z)];
            if (Q.state != Distant && !(Q.state == Unloaded && Q.overlay)) { outside = true; break; }
        }
        scanAll = outside ? 2 : std::max(scanAll - 1, 0);
    }
    for (int r : scan) {
        Region& R = regions[r];
        if (R.state == Distant || R.state == Unloaded || R.state == Loaded) continue;
        if (R.state == FarPlacing) {
            size_t before = R.farAt;
            placeFar(R, std::max(farBudget, 1));
            farBudget -= (int)(R.farAt - before);
        }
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
        if (R.state == MidPlacing) {
            size_t before = R.flipAt;
            applyFlips(R, flips);
            flips -= (int)(R.flipAt - before);
            if (R.flipAt >= R.flipPage.size()) {
                finishMid(r);
                static const bool log = getenv("VX_STREAM") != nullptr;
                if (log) printf("[stream] ~ region %d sketched %s\n", r, status().c_str());
            }
        }
        if (R.state == Flipping || R.state == Unflipping) {
            size_t before = R.flipAt;
            applyFlips(R, flips);
            flips -= (int)(R.flipAt - before);
            if (R.flipAt >= R.flipPage.size()) { if (R.state == Flipping) finishLoad((int)r); else finishLeave((int)r); }
        }
        if (!resting(R.state)) busy = true;
    }

    // What costs nothing is done at once: land far behind gives up its pages, and regions that have none
    // (open sea, solid rock) count as far the moment they come within reach.
    int want = -1, farthest = -1, wantFar = -1, wantMid = -1, demotes = 0;
    const bool mid = cfg.sketches && cfg.brickSketches && w.skCap > w.skStatic;
    for (int r : scan) {
        Region& R = regions[r];
        if (R.state == Loaded) {
            R.dist = distanceTo(R, cam);
            if (farthest < 0 || R.dist > regions[farthest].dist) farthest = (int)r;
            continue;
        }
        if (R.state != Distant && R.state != Unloaded) continue;
        R.farDist = farDistanceTo(R, cam);
        if (R.state == Unloaded && R.farDist > cfg.farRadius + cfg.farMargin && !R.overlay && (R.nPages == 0 || demotes < 2)) { demotes += R.nPages != 0; demote((int)r); continue; }
        if (R.state == Distant) {
            if (R.farDist >= cfg.farRadius) continue;
            if (R.nPages == 0) R.state = Unloaded;
            else { if (wantFar < 0 || R.farDist < regions[wantFar].farDist) wantFar = (int)r; }
        }
        // a region in far form without its sketches (brought in at a jump, or when the pool was full)
        if (mid && R.state == Unloaded && !R.sketched && !R.noSketch && R.nNormal + R.nFine > 0 && R.farDist < cfg.farRadius && (wantMid < 0 || R.farDist < regions[wantMid].farDist)) wantMid = (int)r;
        if (R.farDist >= cfg.loadRadius) continue;
        R.dist = distanceTo(R, cam);
        if (R.dist < cfg.loadRadius && (want < 0 || R.dist < regions[want].dist)) want = (int)r;
    }
    if (busy) return;

    // nothing in flight: start the most useful next step
    auto leave = [&](int r) { startLeave(r); regions[r].state = Leaving; post(r); };
    auto bringPages = [&](int r, bool withSketches) {
        Region& R = regions[r];
        // The page pool is full (a far radius too wide for it, or very dense land): the furthest land in far
        // form goes back to its distant form to make room, as long as it lies well beyond the one wanted.
        // The same when the sketch pool is full: a region comes into far form only with its bricks' sketches, since
        // without them it would look coarser there (20 cm blocks) than in its distant form (a sketch of 40 cm cells).
        // (Land about to be loaded in full comes in regardless.)
        const size_t skNeed = mid && withSketches ? (size_t)R.nNormal + R.nFine + 4096 : 0;
        for (int guard = 0; guard < 64 && (pagesFree() < (size_t)R.nPages + 4096 || w.skFree.freeCount < skNeed); ++guard) {
            int out = -1;
            for (size_t i = 0; i < regions.size(); ++i) {
                Region& Q = regions[i];
                if (Q.state != Unloaded || Q.overlay || Q.nPages == 0) continue;
                if (out < 0 || Q.farDist > regions[out].farDist) out = (int)i;
            }
            if (out < 0 || regions[out].farDist < R.farDist + 30.f) break;
            demote(out);
        }
        if (pagesFree() < (size_t)R.nPages + 4096 || w.skFree.freeCount < skNeed) return false;
        R.state = FarLoading;
        post(r);
        return true;
    };
    if (farthest >= 0 && regions[farthest].dist > cfg.loadRadius + cfg.unloadMargin) { leave(farthest); return; }
    if (want >= 0) {
        Region& R = regions[want];
        if (R.state == Distant) { if (bringPages(want, false)) return; }
        else if (R.nNormal + R.nFine == 0 && !R.overlay) { finishLoad(want); return; }
        else {
            bool room;
            { std::lock_guard<std::mutex> lk(w.allocMutex); room = w.brickFree.freeCount >= (size_t)R.nNormal + BRICKS_SPARE && w.fineFree.freeCount >= R.nFine; }
            if (room) { R.state = Loading; post(want); return; }
            if (farthest >= 0 && regions[farthest].dist > R.dist + 8.f) { leave(farthest); return; }
        }
    }
    if (wantMid >= 0 && w.skFree.freeCount >= (size_t)regions[wantMid].nNormal + regions[wantMid].nFine + 4096) {
        // (a region that is on its way into full detail anyway is not sketched first: `want` came before this)
        regions[wantMid].state = MidLoading;
        post(wantMid);
        return;
    }
    if (wantFar >= 0) bringPages(wantFar, true);
}
