#pragma once
// Paging of the voxel world.
//
// The land is cut into regions of 16 x 16 coarse cells (25.6 m square), stacked in a few vertical layers.
// A region is held in one of three forms, by its distance from the camera:
//
//   full      its bricks are in memory and on the GPU (within the load radius, 66 m)
//   far       only its pages: each brick is one uniform 20 cm block or nothing (within the far radius)
//   distant   not even pages: each coarse cell that had one is a uniform 1.6 m block or nothing
//
// That is what collision, lighting and the generator see. The ray tracer draws far land from sketches instead
// (Sketch.h): a far region holds one for every brick (5 cm cells), and every coarse cell of the land that has a
// page on disk has one of its own (40 cm cells), drawn whenever the page is not in memory.
//
// Rays, collision and lighting read all three forms through the same arrays, so nothing else in the engine
// needs to know which form a region is in.
//
//   index.bin    dimensions, the region table, coarse[] with every region distant, a blob for the game
//   far.bin      per region: its pages in far form
//   regions.bin  per region: which page entries hold bricks, the bricks, the fine bricks
//   light.bin    baked light volume in blocks of 64^3 cells (see Lighting.h)
//   overlay/     regions that were edited and then left behind, for this session only
// All of it is compressed with zstd, in chunks of a few megabytes.
//
// Loading: a worker thread reads the bricks straight into free runs of the pool; the main thread then sends
// them to the GPU a few megabytes a frame and finally switches the page entries from far form to bricks.
// Unloading runs the other way round. Pages come and go the same way, a few hundred a frame.
#include "world/VoxelWorld.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <string>
#include <thread>
#include <vector>

constexpr int REGION_CELLS = 16;

class WorldStream {
public:
    struct Config {
        float loadRadius = 66.f;         // meters from the camera to the nearest point of a region
        float unloadMargin = 16.f;
        float belowWeight = 10.f;        // a region below the camera counts as this many times further away than one beside,
        float aboveWeight = 4.f;         // and one above it as this many
        size_t uploadBytes = 5u << 20;   // brick bytes sent to the GPU per frame
        int flipPages = 192;             // pages switched per frame
        float farRadius = 170.f;         // meters (measured level) within which a region keeps its pages
        float farMargin = 40.f;
        int farPages = 128;              // pages brought in per frame
        // The budgets above are for light frames. On the M4 the uploads add to the frame instead of overlapping
        // the GPU, so after a frame slower than `easyMs` they shrink, down to `leanShare` of the full amount
        // after one of `heavyMs` or more: land still arrives, a little later, where the view is expensive.
        float easyMs = 8.f, heavyMs = 12.f, leanShare = 0.2f;
        // Sketches: of the land's coarse cells, and of the bricks of far regions. sketchPool: brick sketches
        // held at once (16 bytes each, in memory and on the GPU).
        bool sketches = true, brickSketches = true;
        size_t sketchPool = 20000000;
        bool waitSketches = false;       // a jump or the start also waits for the far regions' sketches (pictures, benchmarks)
    } cfg;
    float lastFrameMs = 0;               // the game's previous frame time, for the budgets above

    // Distant: no pages. FarLoading / FarPlacing: its pages are being read / put in place. Unloaded: far form.
    // MidLoading / MidPlacing: a region in far form that has no brick sketches yet (it was brought in at a jump): they are
    // being worked out from its bricks on disk / put in place.
    enum State : uint8_t { Distant, FarLoading, FarPlacing, Unloaded, Loading, Uploading, Flipping, Loaded, Leaving, Unflipping, MidLoading, MidPlacing };
    static bool resting(State s) { return s == Distant || s == Unloaded || s == Loaded; }
    bool settled(glm::vec3 cam) const;   // nothing in flight and nothing near the camera left to load (or no room for it)
    struct Region {
        glm::ivec3 c0{0}, c1{0};         // coarse cells, c1 exclusive
        uint64_t offset = 0, bytes = 0;  // in regions.bin
        uint64_t farOffset = 0, farBytes = 0;   // in far.bin
        uint32_t nNormal = 0, nFine = 0, nPages = 0;   // nPages: pages in far form
        State state = Distant;
        bool overlay = false;            // an edited copy exists in overlay/
        float dist = 0;
        // work in progress
        std::vector<uint32_t> flipPage;                           // page index
        std::vector<uint32_t> flipData;                           // 512 entries per page (0 = leave the entry alone)
        std::vector<std::pair<uint32_t, uint32_t>> runs;          // brick runs taken from / to be returned to the pool
        size_t runAt = 0, runDone = 0, flipAt = 0;
        bool failed = false;
        std::vector<uint32_t> farCell, farData;                   // pages on their way in: coarse cell, 512 entries each
        size_t farAt = 0;
        float farDist = 0;
        // brick sketches: held (sketched), or on their way in with the flip lists above
        bool sketched = false, noSketch = false, skOr = false;
        std::vector<std::pair<uint32_t, uint32_t>> skRuns;        // runs taken from the sketch pool
        std::vector<uint16_t> skCount;                            // per flipPage: how many sketches its entries name
        std::vector<uint32_t> skData;                             // 4 words each, in the order the entries number them
        size_t skAt = 0;
    };
    std::vector<Region> regions;
    glm::ivec3 rdim{0};
    std::vector<int> scan;           // the regions update() looks at this frame
    int scanAll = 2; unsigned scanFrame = 0;
    std::vector<int> ycut;               // layer boundaries in coarse cells: 0, ..., cdim.y

    ~WorldStream();

    // ---- building a world (generation) ----
    bool beginCreate(const std::string& dir, VoxelWorld& w, const std::vector<int>& ycuts);
    void adopt(int r);                   // the bricks of region r were just generated into the pool
    bool store(int r, int threads = 1);  // append region r (loaded) to regions.bin
    void evict(int r);                   // far form + free its bricks, now
    bool fetch(int r);                   // load now
    bool storeFar(int r);                // append the pages of region r (far form, distances filled in) to far.bin
    void demote(int r);                  // far form -> distant, now
    bool promote(int r);                 // distant -> far form, now
    void promoteAt(glm::ivec3 coarseCell);   // the whole column of regions over a cell
    bool finishCreate(const std::vector<uint8_t>& extra);

    // Takes the columns of regions that `wanted` names from a second world of the same land (built only there) into the
    // world in dir. merge brings what the generator noted down (see worldgen::serializeInfo) into the kept world's.
    static bool graft(const std::string& dir, const std::string& from, const std::function<bool(int rx, int rz)>& wanted,
                      const std::function<bool(const std::vector<uint8_t>& fresh, std::vector<uint8_t>& kept)>& merge);

    // ---- playing ----
    static bool exists(const std::string& dir);
    bool open(const std::string& dir, VoxelWorld& w, std::vector<uint8_t>& extra, size_t brickCap, size_t fineCap, size_t pageCap);
    void loadAround(glm::vec3 camMeters);          // blocking: everything within the load radius
    void update(glm::vec3 camMeters);              // once a frame
    bool idle() const;                             // nothing loading or leaving
    std::vector<int> changed;                      // regions whose voxels switched form since the caller last cleared this
    std::vector<int> sketchedLate;                 // regions of far land whose sketches arrived after their pages (cleared with `changed`)
    int loadedCount() const;
    std::string status() const;

    int regionAt(glm::ivec3 coarseCell) const;
    int regionIndex(int rx, int ry, int rz) const { return rx + rdim.x * (ry + rdim.y * rz); }
    float distanceTo(const Region& r, glm::vec3 camMeters) const;

    VoxelWorld* world = nullptr;
    std::string dir;

    static uint32_t farEntry(const uint8_t* brick);   // the far form of a brick
    static uint32_t distantEntry(const uint32_t* page);   // the distant form of a page in far form
    float farDistanceTo(const Region& r, glm::vec3 camMeters) const;
    size_t sketchCount() const { return world->skCap - world->skStatic - world->skFree.freeCount; }   // brick sketches in use
    size_t pagesFree() const { return world->pageCap - world->pagesUsed + world->pageHoles.size(); }

private:
    void layout(const std::vector<int>& ycuts);
    bool readRegion(int r);              // worker: file -> pool, fills flip lists
    bool readFar(int r, bool withSketches);   // worker: file -> farCell / farData (and the bricks' sketches)
    void placeFar(Region& R, int budget);
    void prepareLeave(int r);            // worker: far-form entries (+ overlay when edited)
    bool writeRegion(int r, FILE* f, uint64_t& bytes, int threads, int level);
    void applyFlips(Region& R, int budget);
    bool readRaw(int r, uint32_t hdr[4], std::vector<uint8_t>& raw) const;   // the unpacked record of a region's bricks
    bool readMid(int r);                 // worker: file -> brick sketches in the flip lists
    void sketchNow(int r);               // the same and put in place, at once
    void releaseSketches(Region& R);
    bool takeSketches(Region& R, uint32_t n, const uint32_t* data, uint32_t& base);   // a run of the pool, filled
    void nameSketches(uint32_t page, uint32_t base, uint32_t n);
    void clearFlips(Region& R);
    bool buildSketchFile(int threads);   // sketch.bin from far.bin and regions.bin (once per world)
    bool loadSketchFile();
    uint32_t cellSketchBits(int coarseIndex) const;
    std::vector<uint32_t> colStart, colCells;   // per column of regions: the coarse cells that have a sketch, in rising order
    void finishLoad(int r);
    void finishLeave(int r);
    void post(int r);
    void workerLoop();

    FILE* data = nullptr;                // regions.bin
    FILE* farFile = nullptr;             // far.bin
    uint64_t farPos = 0;
    std::mutex fileMutex;
    std::thread worker;
    std::mutex qMutex;
    std::condition_variable qCv;
    std::deque<int> queue;
    std::vector<int> doneList;           // finished by the worker, to be picked up by update()
    bool quit = false;
    bool creating = false;
    uint64_t writePos = 0;
};
