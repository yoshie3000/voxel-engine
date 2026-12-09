#pragma once
// Paging of the voxel world.
//
// The land is cut into regions of 16 x 16 coarse cells (25.6 m square), stacked in a few vertical layers.
// Only the regions near the camera hold their bricks in memory (and on the GPU). Every other region is
// represented by its pages alone, in which each brick is replaced by one uniform 20 cm block or by nothing
// (its "far form"). Rays, collision and lighting read both forms through the same arrays, so nothing else in
// the engine needs to know which regions are loaded.
//
//   index.bin    dimensions, coarse[], every page in far form, the region table, a blob for the game
//   regions.bin  per region: which page slots hold bricks, the bricks, the fine bricks
//   light.bin    baked light volume in blocks of 64^3 cells (see Lighting.h)
//   overlay/     regions that were edited and then left behind, for this session only
//
// Loading: a worker thread reads the bricks straight into free runs of the pool; the main thread then sends
// them to the GPU a few megabytes a frame and finally switches the page entries from far form to bricks.
// Unloading runs the other way round.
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
    } cfg;

    enum State : uint8_t { Unloaded, Loading, Uploading, Flipping, Loaded, Leaving, Unflipping };
    bool settled(glm::vec3 cam) const;   // nothing in flight and nothing near the camera left to load (or no room for it)
    struct Region {
        glm::ivec3 c0{0}, c1{0};         // coarse cells, c1 exclusive
        uint64_t offset = 0, bytes = 0;  // in regions.bin
        uint32_t nNormal = 0, nFine = 0, nPages = 0;
        State state = Unloaded;
        bool overlay = false;            // an edited copy exists in overlay/
        float dist = 0;
        // work in progress
        std::vector<uint32_t> flipPage;                           // page index
        std::vector<uint32_t> flipData;                           // 512 entries per page (0 = leave the entry alone)
        std::vector<std::pair<uint32_t, uint32_t>> runs;          // brick runs taken from / to be returned to the pool
        size_t runAt = 0, runDone = 0, flipAt = 0;
        bool failed = false;
    };
    std::vector<Region> regions;
    glm::ivec3 rdim{0};
    std::vector<int> ycut;               // layer boundaries in coarse cells: 0, ..., cdim.y

    ~WorldStream();

    // ---- building a world (generation) ----
    bool beginCreate(const std::string& dir, VoxelWorld& w, const std::vector<int>& ycuts);
    void adopt(int r);                   // the bricks of region r were just generated into the pool
    bool store(int r);                   // append region r (loaded) to regions.bin
    void evict(int r);                   // far form + free its bricks, now
    bool fetch(int r);                   // load now
    bool finishCreate(const std::vector<uint8_t>& extra);

    // ---- playing ----
    static bool exists(const std::string& dir);
    bool open(const std::string& dir, VoxelWorld& w, std::vector<uint8_t>& extra, size_t brickCap, size_t fineCap);
    void loadAround(glm::vec3 camMeters);          // blocking: everything within the load radius
    void update(glm::vec3 camMeters);              // once a frame
    bool idle() const;                             // nothing loading or leaving
    std::vector<int> changed;                      // regions whose voxels switched form since the caller last cleared this
    int loadedCount() const;
    std::string status() const;

    int regionAt(glm::ivec3 coarseCell) const;
    int regionIndex(int rx, int ry, int rz) const { return rx + rdim.x * (ry + rdim.y * rz); }
    float distanceTo(const Region& r, glm::vec3 camMeters) const;

    VoxelWorld* world = nullptr;
    std::string dir;

    static uint32_t farEntry(const uint8_t* brick);   // the far form of a brick

private:
    void layout(const std::vector<int>& ycuts);
    bool readRegion(int r);              // worker: file -> pool, fills flip lists
    void prepareLeave(int r);            // worker: far-form entries (+ overlay when edited)
    bool writeRegion(int r, FILE* f, uint64_t& bytes);
    void applyFlips(Region& R, int budget);
    void finishLoad(int r);
    void finishLeave(int r);
    void post(int r);
    void workerLoop();

    FILE* data = nullptr;                // regions.bin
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
