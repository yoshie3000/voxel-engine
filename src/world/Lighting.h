#pragma once
// Baked light volume: one RGBA8 texel per 40 cm cell (16 voxels).
//   rgb = sqrt(block light / 4)   light from static torches, crystals, glowing fungi
//   a   = sqrt(sky visibility)
// Both are flood-filled through open cells, so light does not pass through rock.
// Beside it a second texel per cell (`bounce`): rgb = sqrt(the colour of the ground, walls and leaves near the cell
// that stand under open sky). Sunlight thrown back by them reaches where the sun itself does not: under eaves, into
// doorways and cave mouths, below the trees. The renderer multiplies it by the sun of the hour.
//
// The whole land's light is baked when the world is generated and kept on disk in blocks of 64^3 cells
// (LightStore). In memory and on the GPU there is only a window of it around the camera (LightVolume),
// stored toroidally: cell (x, y, z) lives at (x mod dim.x, y mod dim.y, z mod dim.z), so moving the window
// only means filling in the blocks that entered it. Outside the window the land is lit by open sky above
// `deep` and is dark below it.
#include "world/VoxelWorld.h"
#include "world/WorldGen.h"
#include <cstdio>
#include <map>

constexpr int LIGHT_CELL = 16;
constexpr int LIGHT_BLOCK = 64;

struct LightVolume {
    glm::ivec3 dim{0};        // cells in the window
    glm::ivec3 world{0};      // cells in the whole world
    glm::ivec3 org{0};        // the window is [org, org + dim)
    glm::ivec3 validMin{0}, validMax{0};   // cells that hold current data (smaller than the window while blocks are loading)
    float deep = 0;           // cells: see above
    std::vector<uint8_t> rgba;
    std::vector<uint8_t> bounce;           // 4 bytes a cell like rgba (the fourth is not used), see above
    std::vector<glm::ivec3> pending;       // blocks (in block coordinates) still to be read into the window
    std::vector<glm::ivec3> taken;         // blocks a background read is fetching; they are not in `pending`

    void init(glm::ivec3 worldVoxels, glm::ivec3 windowCells, float deepMeters);
    size_t at(int x, int y, int z) const {
        return 4 * ((size_t)(x % dim.x) + (size_t)dim.x * ((size_t)(y % dim.y) + (size_t)dim.y * (size_t)(z % dim.z)));
    }
    bool valid(glm::ivec3 c) const { return glm::all(glm::greaterThanEqual(c, validMin)) && glm::all(glm::lessThan(c, validMax)); }
    // Moves the window to follow the camera. Returns true when it moved (blocks were added to `pending`).
    bool recenter(glm::vec3 camMeters, bool force = false);
    // Returns (block rgb, sky) at a position in meters (nearest cell).
    glm::vec4 sample(glm::vec3 posMeters) const;
};

// light.bin: the baked light of the whole land.
struct LightStore {
    glm::ivec3 bdim{0};
    std::vector<uint64_t> table;          // per block: 0 = dark, 1 = open sky, otherwise the file offset of its 64^3 texels (packed)
    std::map<int, std::vector<uint8_t>> edited;   // blocks relit while playing
    FILE* f = nullptr;
    ~LightStore() { if (f) fclose(f); }
    int index(glm::ivec3 b) const { return b.x + bdim.x * (b.y + bdim.y * b.z); }
    bool create(const std::string& path, glm::ivec3 worldCells);
    void put(int block, int kind, const uint8_t* texels);     // kind 0 dark, 1 open sky, 2 texels
    bool finish();
    bool open(const std::string& path, glm::ivec3 worldCells);
    void read(int block, uint8_t* out);                       // LIGHT_BLOCK_BYTES
    std::mutex mutex;
};

// A block in a buffer (LightStore::put, read; LightRead): 64^3 texels of light, then 64^3 texels of bounce.
constexpr size_t LIGHT_BLOCK_TEXELS = (size_t)LIGHT_BLOCK * LIGHT_BLOCK * LIGHT_BLOCK;
constexpr size_t LIGHT_BLOCK_BYTES = LIGHT_BLOCK_TEXELS * 8;

// Reads the next few pending blocks into the window. Appends the cell box (min, size) of each for the renderer.
void loadLightBlocks(LightVolume& lv, LightStore& store, int maxBlocks, std::vector<std::pair<glm::ivec3, glm::ivec3>>& boxes);
// The same in two steps, so that the disk is read off the main thread: take blocks from `pending`, read them on any thread,
// then place each into the window. placeLightBlock returns false when the window no longer wants the block.
struct LightRead { glm::ivec3 block; std::vector<uint8_t> texels; };
std::vector<glm::ivec3> takeLightBlocks(LightVolume& lv, int maxBlocks);
std::vector<LightRead> readLightBlocks(LightStore& store, const std::vector<glm::ivec3>& blocks);
bool placeLightBlock(LightVolume& lv, const LightRead& r, std::vector<std::pair<glm::ivec3, glm::ivec3>>& boxes);

// ---- baking (world generation) ----
// How much light each cell lets through, held per column of blocks: the land is far too large to keep it all,
// so a column is dropped again once the blocks around it are baked.
struct TransField {
    glm::ivec3 wc{0};                     // cells in the whole world
    int bx = 0, bz = 0;
    std::vector<std::vector<uint8_t>> col;
    std::vector<std::vector<uint8_t>> mat;    // per cell: the material of its surface as seen from above (0: none, or buried)
    void init(glm::ivec3 worldCells) { wc = worldCells; bx = (wc.x + LIGHT_BLOCK - 1) / LIGHT_BLOCK; bz = (wc.z + LIGHT_BLOCK - 1) / LIGHT_BLOCK; col.assign((size_t)bx * bz, {}); mat.assign((size_t)bx * bz, {}); }
    std::vector<uint8_t>& column(int cx, int cz) {
        auto& c = col[(size_t)cz * bx + cx];
        if (c.empty()) { c.assign((size_t)LIGHT_BLOCK * LIGHT_BLOCK * wc.y, 255); mat[(size_t)cz * bx + cx].assign((size_t)LIGHT_BLOCK * LIGHT_BLOCK * wc.y, 0); }
        return c;
    }
    void drop(int cx, int cz) { std::vector<uint8_t>().swap(col[(size_t)cz * bx + cx]); std::vector<uint8_t>().swap(mat[(size_t)cz * bx + cx]); }
    uint8_t getMat(int x, int y, int z) const { const auto& c = mat[(size_t)(z / LIGHT_BLOCK) * bx + x / LIGHT_BLOCK]; return c.empty() ? 0 : c[at(x, y, z, wc.y)]; }
    static size_t at(int x, int y, int z, int wy) { return (size_t)(x & (LIGHT_BLOCK - 1)) + (size_t)LIGHT_BLOCK * ((size_t)y + (size_t)wy * (z & (LIGHT_BLOCK - 1))); }
    uint8_t get(int x, int y, int z) const { const auto& c = col[(size_t)(z / LIGHT_BLOCK) * bx + x / LIGHT_BLOCK]; return c.empty() ? 255 : c[at(x, y, z, wc.y)]; }
};
// Transmittance of the cells of a box (cells, c1 exclusive) from the voxels currently in the world.
void fillTransmittance(const VoxelWorld& w, glm::ivec3 c0, glm::ivec3 c1, TransField& T, int threads);
// Bakes one block from the transmittance around it. Returns its kind (see LightStore::put).
int bakeLightBlock(const TransField& T, const std::vector<LightSource>& lights, glm::ivec3 block, std::vector<uint8_t>& out);

// ---- relighting while playing ----
struct LightPatch { glm::ivec3 c0{0}, c1{0}; std::vector<uint8_t> rgba, bounce; };   // cells, c1 exclusive
// Recomputes the light of the cells around an edited box (voxels) from the world as it is now; the light
// further out is taken as given. Safe to run on a worker thread.
LightPatch relightBox(const VoxelWorld& w, const std::vector<LightSource>& lights, const LightVolume& lv, glm::ivec3 voxMin, glm::ivec3 voxMax);
void applyLightPatch(LightVolume& lv, LightStore& store, const LightPatch& p);
