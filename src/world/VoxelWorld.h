#pragma once
// Sparse two-level brick grid.
//
//   coarse cell = 8x8x8 bricks = 64^3 voxels (1.6 m)
//   brick       = 8x8x8 voxels             (20 cm)
//   voxel       = 1 byte material id       (2.5 cm)
//
// coarse[]  : one uint32 per coarse cell. empty, SOLID_BIT|mat = uniform, else page index.
// pages[]   : 512 uint32 per page (one per brick). empty, SOLID_BIT|mat = uniform, else brick index.
// An empty page entry with SPARSE_BIT stands for a brick that holds only a few voxels while its region is not
// loaded (see WorldStream.h): rays pass through it, the distance transform counts it as occupied.
// An empty entry is 0 or EMPTY_BIT|d, where d is the Chebyshev distance (in cells of that
// level, capped at 8) to the nearest non-empty cell. Rays use d to leap over open space:
// the cube of cells within d-1 of an empty cell is guaranteed empty.
// bricks[]  : 512 bytes per brick (x + y*8 + z*64).
// Index 0 of pages and bricks is a reserved dummy so 0 can mean "empty".
// The GPU uses exactly the same arrays (bricks are read as packed uint32).
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include <mutex>
#include <glm/glm.hpp>

// A fixed block of zeroed memory. The voxel pools are sized once and never move, so worker threads can read
// them while the game edits, and memory that is never touched is never committed by the operating system.
template <class T> struct PoolBuf {
    T* p = nullptr; size_t n = 0;
    PoolBuf() = default;
    PoolBuf(const PoolBuf&) = delete; PoolBuf& operator=(const PoolBuf&) = delete;
    ~PoolBuf() { free(p); }
    void alloc(size_t count) { free(p); n = count; p = count ? (T*)calloc(count, sizeof(T)) : nullptr; }
    T* data() { return p; } const T* data() const { return p; }
    size_t size() const { return n; }
    T& operator[](size_t i) { return p[i]; } const T& operator[](size_t i) const { return p[i]; }
};

// Free runs of slot indices in a pool.
struct RangeAlloc {
    std::map<uint32_t, uint32_t> runs;   // start -> length
    size_t freeCount = 0;
    void reset(uint32_t first, uint32_t count) { runs.clear(); freeCount = 0; if (count) { runs[first] = count; freeCount = count; } }
    // Takes n slots as few runs as possible (one, when a free run is long enough). False (and nothing taken) when fewer are free.
    bool take(uint32_t n, std::vector<std::pair<uint32_t, uint32_t>>& out);
    uint32_t takeOne();                  // 0 when the pool is full
    void give(uint32_t start, uint32_t count);
};

constexpr int BRICK = 8;
constexpr int BRICK_VOXELS = 512;
constexpr int COARSE_VOX = 64;
constexpr uint32_t SOLID_BIT = 0x80000000u;
constexpr uint32_t EMPTY_BIT = 0x40000000u;
constexpr uint32_t SPARSE_BIT = 0x00001000u;
inline bool entryEmpty(uint32_t e) { return e == 0 || (e & 0xC0000000u) == EMPTY_BIT; }
constexpr float VOXEL_SIZE = 0.025f;       // meters
constexpr float VOXELS_PER_METER = 40.0f;

struct RayHit {
    bool hit = false;
    float t = 0;               // meters along the ray
    glm::vec3 pos{0};          // meters
    glm::ivec3 voxel{0};
    glm::ivec3 normal{0};
    uint8_t mat = 0;
};

class VoxelWorld {
public:
    // brickCap bricks in all, the last fineCap of them able to carry a fine brick; pageCap pages.
    void init(glm::ivec3 dimVoxels, size_t brickCap = 400000, size_t fineCap = 60000, size_t pageCap = 20000);
    glm::ivec3 dim{0};    // voxels
    glm::ivec3 cdim{0};   // coarse cells

    std::vector<uint32_t> coarse;
    PoolBuf<uint32_t> pages;            // pageCap * 512, the first pagesUsed pages in use
    PoolBuf<uint8_t>  bricks;           // brickCap * 512
    size_t brickCap = 0, pageCap = 0, pagesUsed = 1;   // pagesUsed: one past the highest page slot ever handed out
    std::vector<uint32_t> pageHoles;    // slots below pagesUsed that are free again (guarded by allocMutex)
    RangeAlloc brickFree, fineFree;     // free slots below fineStart / from fineStart up (guarded by allocMutex)
    // Per coarse cell: 1 = its region is loaded at full detail and may be edited, 2 = edited since it was loaded.
    std::vector<uint8_t> coarseLive;
    std::vector<uint32_t> pageCell;     // coarse cell index of every page
    // Four uint32 per brick. The first two: a 4x4x4 occupancy mask of 2x2x2-voxel cells (bit = x + y*4 + z*16).
    // Rays test it before touching voxel data, which makes sparse bricks (grass, leaves) cheap.
    // The last two are zero unless the brick holds grass or leaves: then they mark the cells that foliage
    // may be blown into (its own cells and their neighbours to the sides), see the wind in shaders/common.glsl.
    PoolBuf<uint32_t> masks;
    static constexpr int MASK_WORDS = 4;
    // Bricks with a fine brick sit together at [fineStart, fineStart + fineCount() - 1), in the order of their fine
    // bricks, so a ray knows from the brick index alone whether to descend (no extra data per brick on the GPU).
    uint32_t fineStart = 0;
    // Fine bricks: structures are stored at half the voxel size. A brick that has one keeps its 512 material
    // voxels (a voxel is set when any of its eight 1.25 cm parts is) and adds a 16x16x16 occupancy bitmap,
    // 128 words (bit = x + y*16 + z*256). Rays descend into it; collision, lighting and physics use the 2.5 cm voxels.
    static constexpr int FINE_WORDS = 128;
    PoolBuf<uint32_t> fineBits;         // index 0 is a reserved dummy; the fine brick of brick b is b - fineStart + 1
    std::vector<uint32_t> dirtyFine;
    uint32_t fineOf(uint32_t b) const { return b >= fineStart && b < brickCap ? b - fineStart + 1 : 0u; }
    size_t fineCount() const { return fineBits.size() / FINE_WORDS; }
    bool fineBit(uint32_t f, int x, int y, int z) const { int i = x + y * 16 + z * 256; return (fineBits[(size_t)f * FINE_WORDS + (i >> 5)] >> (i & 31)) & 1u; }
    void updateBrickMask(uint32_t brick);
    // Which foliage gets cells to be blown into: bit 0 rooted (grass), bit 1 hanging (leaves). Set before a world is loaded.
    static int swayClasses;
    // Worker threads (lighting, shadows, support analysis) read the arrays while the game edits voxels.
    // The pools never move; edits only need free slots.
    void reserveForEdits() {}
    bool editHeadroom() const { return brickFree.freeCount >= 6000 && pageCap - pagesUsed + pageHoles.size() >= 64; }
    // Bricks emptied by edits go back to open space (and to a free list), so rays skip them again.
    void releaseEmptyBricks();
    // After a large removal (a tree leaving the grid): free its emptied bricks and restore the
    // empty-space distances around them, so rays leap through the gap again. Voxel coordinates.
    void compactRegion(glm::ivec3 mn, glm::ivec3 mx);
    PoolBuf<uint32_t> brickOwner;       // page entry index of every brick in use

    // Sketches (see Sketch.h), laid out as the GPU reads them, four words to a texel. First a table of skTable
    // texels whose first word is the index of the first sketch of each column of regions (skCols of them), then
    // of each page (pageCap). After the table the sketches: skStatic for coarse cells, which never change, then
    // a pool for bricks, handed out in runs as regions enter and leave the middle tier.
    PoolBuf<uint32_t> sk;
    uint32_t skCols = 0, skColsX = 0, skTable = 0, skStatic = 0, skCap = 0;
    RangeAlloc skFree;                  // main thread only
    std::vector<std::pair<uint32_t, uint32_t>> skUploads;   // runs of texels to send to the GPU
    void initSketches(uint32_t colsX, uint32_t cols, uint32_t nStatic, uint32_t pool);
    uint32_t* sketchAt(uint32_t i) { return &sk[(size_t)(skTable + i) * 4]; }
    const uint32_t* sketchAt(uint32_t i) const { return &sk[(size_t)(skTable + i) * 4]; }
    uint32_t pageSketchBase(uint32_t page) const { return sk[(size_t)(skCols + page) * 4]; }
    uint32_t& colSketchBase(uint32_t col) { return sk[(size_t)col * 4]; }
    uint32_t& pageSketchBase(uint32_t page) { return sk[(size_t)(skCols + page) * 4]; }

    int coarseIndex(int cx, int cy, int cz) const { return cx + cdim.x * (cy + cdim.y * cz); }
    static int localIndex(int x, int y, int z) { return x + y * 8 + z * 64; }
    bool inBounds(int x, int y, int z) const {
        return (unsigned)x < (unsigned)dim.x && (unsigned)y < (unsigned)dim.y && (unsigned)z < (unsigned)dim.z;
    }

    uint8_t get(int x, int y, int z) const {
        if (!inBounds(x, y, z)) return 0;
        uint32_t c = coarse[coarseIndex(x >> 6, y >> 6, z >> 6)];
        if (entryEmpty(c)) return 0;
        if (c & SOLID_BIT) return (uint8_t)(c & 0xFF);
        uint32_t b = pages[(size_t)c * 512 + localIndex((x >> 3) & 7, (y >> 3) & 7, (z >> 3) & 7)];
        if (entryEmpty(b)) return 0;
        if (b & SOLID_BIT) return (uint8_t)(b & 0xFF);
        return bricks[(size_t)b * 512 + localIndex(x & 7, y & 7, z & 7)];
    }
    uint8_t get(glm::ivec3 p) const { return get(p.x, p.y, p.z); }
    bool solid(int x, int y, int z) const;   // collidable

    void set(int x, int y, int z, uint8_t m);

    // Fills the empty-space distances described above for the coarse level, and for the bricks of a box of
    // coarse cells (b0 inclusive, b1 exclusive). Occupancy outside the box is read, not written.
    void computeCoarseDistances(int threads = 0);
    void computeBrickDistances(glm::ivec3 c0, glm::ivec3 c1, int threads = 1);
    void computeDistanceField(int threads = 0);   // both, for the whole world
    static bool entryOccupied(uint32_t e) { return !entryEmpty(e) || (e != 0 && (e & SPARSE_BIT)); }

    // Parallel generation support: append a page / brick (thread-safe).
    uint32_t addPage(const uint32_t* entries, uint32_t cell);
    void freePage(uint32_t page);       // the caller has already taken it out of coarse[]
    uint32_t addBrick(const uint8_t* data, bool fine = false);   // 0 when the pool is full
    void freeBrick(uint32_t b);
    std::mutex allocMutex;

    // Ray cast in meters. collidableOnly ignores foliage/flames.
    RayHit raycast(glm::vec3 origin, glm::vec3 dir, float maxDist, bool collidableOnly = true) const;

    // Edits since last GPU sync.
    std::vector<uint32_t> dirtyBricks, dirtyPages;
    // Whole runs of bricks placed by the region loader, to be sent to the GPU with their masks and fine bits.
    std::vector<std::pair<uint32_t, uint32_t>> uploadRuns;
    bool coarseDirty = false;           // all of coarse[] is to be sent again
    std::vector<uint32_t> dirtyCoarse;  // single coarse cells that changed
    bool structureGrew = false; // pages/bricks were appended
    uint32_t editVersion = 0;
    glm::ivec3 editMin{1 << 30}, editMax{-(1 << 30)};   // voxels changed since resetEditBox (for relighting)
    glm::ivec3 paintMin{1 << 30}, paintMax{-(1 << 30)}; // the same box, kept for the painted renderer (it resets its own)
    void resetEditBox() { editMin = glm::ivec3(1 << 30); editMax = glm::ivec3(-(1 << 30)); }
    void clearDirty() { dirtyFine.clear(); dirtyBricks.clear(); dirtyPages.clear(); uploadRuns.clear(); dirtyCoarse.clear(); skUploads.clear(); coarseDirty = false; structureGrew = false; }

    size_t pageCount() const { return pagesUsed - 1 - pageHoles.size(); }   // pages in use
    size_t brickCount() const { return brickCap - 1 - brickFree.freeCount - fineFree.freeCount; }   // bricks in use
    size_t memoryBytes() const { return coarse.size() * 4 + pageCount() * 2048 + brickCount() * (512 + 8) + (fineCount() - 1 - fineFree.freeCount) * FINE_WORDS * 4; }

    // Count of solid voxels inside a brick-grid cell (for lighting).
    int brickSolidCount(int bx, int by, int bz) const;

private:
    void onBrickFilled(int bx, int by, int bz);
    void onCoarseFilled(int cx, int cy, int cz);
public:
    bool distancesValid = false;
};
