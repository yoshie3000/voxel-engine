// Sketches of far land (src/world/Sketch.h): what a brick and a coarse cell turn into.
#include "world/Sketch.h"
#include "world/Materials.h"
#include <cstdio>
#include <cstring>
#include <vector>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static bool cellOn(const uint32_t s[4], int x, int y, int z) { int b = x + y * 4 + z * 16; return ((b < 32 ? s[0] >> b : s[1] >> (b - 32)) & 1u) != 0; }
static uint8_t octMat(const uint32_t s[4], int x, int y, int z) { int o = x + y * 2 + z * 4; return (uint8_t)(s[2 + (o >> 2)] >> ((o & 3) * 8)); }
static int vi(int x, int y, int z) { return x + y * 8 + z * 64; }

int main() {
    using namespace Mat;
    uint32_t s[4];
    {   // an empty brick has no sketch; one voxel sets one cell and names its material
        uint8_t b[512] = {};
        CHECK(!sketch::ofBrick(b, s));
        b[vi(5, 2, 7)] = Stone;
        CHECK(sketch::ofBrick(b, s));
        CHECK(cellOn(s, 2, 1, 3) && s[0] == 0 && s[1] == (1u << (2 + 1 * 4 + 3 * 16 - 32)));
        CHECK(octMat(s, 1, 0, 1) == Stone);
    }
    {   // earth with blades of grass on it: the cells of both are set; the octant that holds the tips shows grass
        uint8_t b[512] = {};
        for (int z = 0; z < 8; ++z) for (int x = 0; x < 8; ++x) {
            for (int y = 0; y < 3; ++y) b[vi(x, y, z)] = Dirt;
            if ((x + z) % 3 == 0) { b[vi(x, 3, z)] = Grass1; b[vi(x, 4, z)] = Grass2; }
        }
        CHECK(sketch::ofBrick(b, s));
        CHECK(cellOn(s, 0, 0, 0) && cellOn(s, 0, 1, 0) && cellOn(s, 0, 2, 0) && !cellOn(s, 0, 3, 0));
        CHECK(octMat(s, 0, 0, 0) == Dirt && matSway(octMat(s, 1, 1, 1)) == 1);
    }
    std::vector<std::vector<uint8_t>> store;
    auto fresh = [&](sketch::CellSource& c) { memset(&c, 0, sizeof(c)); store.clear(); store.reserve(512); };
    auto data = [&](sketch::CellSource& c, int bx, int by, int bz) -> uint8_t* {
        store.emplace_back(512, (uint8_t)0);
        c.data[bx + by * 8 + bz * 64] = store.back().data();
        return store.back().data();
    };
    sketch::CellSource c;
    {   // nothing in it: no sketch
        fresh(c);
        CHECK(!sketch::ofCell(c, s));
    }
    {   // ground up to 90 cm (four and a half bricks): the two lower layers of cells and no more
        fresh(c);
        for (int z = 0; z < 8; ++z) for (int x = 0; x < 8; ++x) {
            for (int y = 0; y < 4; ++y) c.uniform[x + y * 8 + z * 64] = Dirt;
            uint8_t* d = data(c, x, 4, z);
            for (int k = 0; k < 64; ++k) for (int y = 0; y < 4; ++y) d[(k & 7) + y * 8 + (k >> 3) * 64] = y == 3 ? Grass1 : Dirt;
        }
        CHECK(sketch::ofCell(c, s));
        CHECK(s[0] == 0x00FF00FFu && s[1] == 0x00FF00FFu);
        // the thin layer in the third layer of cells still gives the land under it its colour
        CHECK(octMat(s, 0, 0, 0) == Grass1 && octMat(s, 1, 0, 1) == Grass1);
    }
    {   // a hand of water in the bottom of the cell is not drawn (the sea keeps its level), paving there is
        fresh(c);
        for (int z = 0; z < 8; ++z) for (int x = 0; x < 8; ++x) { uint8_t* d = data(c, x, 0, z); for (int k = 0; k < 64; ++k) for (int y = 0; y < 2; ++y) d[(k & 7) + y * 8 + (k >> 3) * 64] = Water0; }
        CHECK(!sketch::ofCell(c, s));
        fresh(c);
        for (int z = 0; z < 8; ++z) for (int x = 0; x < 8; ++x) { uint8_t* d = data(c, x, 0, z); for (int k = 0; k < 64; ++k) for (int y = 0; y < 2; ++y) d[(k & 7) + y * 8 + (k >> 3) * 64] = Stone; }
        CHECK(sketch::ofCell(c, s));
        CHECK(s[0] == 0x000F000Fu && s[1] == 0x000F000Fu && octMat(s, 0, 0, 0) == Stone);
    }
    {   // a thin crown: one voxel in sixteen, scattered. Too little to fill a cell, enough to hide what is behind it
        fresh(c);
        for (int bz = 4; bz < 6; ++bz) for (int by = 4; by < 6; ++by) for (int bx = 4; bx < 6; ++bx) {
            uint8_t* d = data(c, bx, by, bz);
            for (int i = 0; i < 512; ++i) if ((i * 7 + (i >> 3) * 5 + (i >> 6) * 3) % 16 == 0) d[i] = Leaf0;
        }
        CHECK(sketch::ofCell(c, s));
        CHECK(cellOn(s, 2, 2, 2) && !cellOn(s, 1, 2, 2) && octMat(s, 1, 1, 1) == Leaf0);
    }
    printf(failures ? "%d sketch checks FAILED\n" : "sketch checks passed\n", failures);
    return failures ? 1 : 0;
}
