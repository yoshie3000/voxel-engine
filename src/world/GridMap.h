#pragma once
// Encounter areas from maps drawn on squared paper (docs/DUNGEON_MAPS.md): a picture of a map, or the text
// file the map creator (tools/map_creator.html) saves, is read into a grid of 5 ft squares. Hatched or blank
// paper is stone, squares with a grid are floor, bold lines are walls, a rectangle on a line is a door, a
// circle is a pillar, a row of strokes that grow shorter is a flight of steps leading down toward its short
// end, and floor inside a wandering outline with a faint grid is cave floor.
// Nothing here knows of voxels or of the land: WorldGen.cpp places and builds what planGrid works out.
#include "world/SitePlan.h"

namespace worldgen {

// The kinds of encounter area a map can stand in for. A map takes the place of one named area of its kind.
enum MapKind : uint8_t { MK_DUNGEON = 0, MK_CAVE, MK_TOWER, MK_CASTLE, MK_MINE, MK_COUNT };
const char* mapKindName(int kind);                // "dungeon", "cave", "tower", "castle", "mine"
int mapKindOf(const std::string& word);           // also plurals and "caves", "mines", "towers"; -1: not a kind

enum GridCell : uint8_t { GC_STONE = 0, GC_FLOOR, GC_CAVE };
// What stands on a floor square. Steps are named for the side they lead DOWN to.
enum GridFeat : uint8_t { GF_NONE = 0, GF_PILLAR, GF_DOWN_E, GF_DOWN_W, GF_DOWN_S, GF_DOWN_N, GF_MARK, GF_LAVA, GF_WATER };       // GF_LAVA: the square is a pool of lava, sunk below the floor; GF_WATER: a pool of water to wade through
enum GridEdge : uint8_t { GE_OPEN = 0, GE_WALL, GE_DOOR, GE_SECRET };     // GE_SECRET: a door that passes for wall until it is found (sign S)

struct GridMap {
    std::string name;
    int W = 0, H = 0;                 // squares; x runs east, y south (down the page)
    float feet = 5.f;                 // one square
    int kind = 0;                     // MapKind: which kind of encounter area the map is for
    int dungeon = 0;                  // which of the land's areas of that kind (0: the next free one)
    int entX = -1, entY = -1;         // the square the way in leads to (-1: found by findEntrance)
    int exitX = -1, exitY = -1;       // a level of a mega dungeon: the square the stair down to the next level leaves from (-1: none)
    std::vector<uint8_t> cell, feat;  // W * H
    std::vector<uint8_t> ev;          // (W + 1) * H: the edge west of square (x, y)
    std::vector<uint8_t> eh;          // W * (H + 1): the edge north of square (x, y)
    std::vector<uint8_t> corner;      // (W + 1) * (H + 1): 1 a pillar on the crossing north-west of square (x, y)

    void resize(int w, int h);
    bool in(int x, int y) const { return x >= 0 && y >= 0 && x < W && y < H; }
    uint8_t at(int x, int y) const { return in(x, y) ? cell[(size_t)(y * W + x)] : (uint8_t)GC_STONE; }
    uint8_t featAt(int x, int y) const { return in(x, y) ? feat[(size_t)(y * W + x)] : (uint8_t)GF_NONE; }
    bool floor(int x, int y) const { return at(x, y) != GC_STONE; }
    // the edge crossed by a step from (x, y) toward dir (0 east, 1 west, 2 south, 3 north)
    uint8_t edge(int x, int y, int dir) const;
    void setEdge(int x, int y, int dir, uint8_t v);
    float meters() const { return feet * 0.3048f; }
    int floors() const;
};
inline int gridDx(int dir) { return dir == 0 ? 1 : dir == 1 ? -1 : 0; }
inline int gridDy(int dir) { return dir == 2 ? 1 : dir == 3 ? -1 : 0; }
inline int gridStairDir(uint8_t f) { return f >= GF_DOWN_E && f <= GF_DOWN_N ? (int)f - (int)GF_DOWN_E : -1; }

// One door in four is locked. n: the door's number within its map.
inline bool gridDoorLocked(uint32_t seed, int n) { uint32_t h = seed * 0x9E3779B9u ^ ((uint32_t)n + 1u) * 0x85EBCA6Bu; h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15; return (h & 3u) == 0; }

// A picture (.png, .jpg): black ink on white paper. The number of squares across and down is taken from the
// file's name ("The Lost Citadel 68 wide x 44 high.jpg", "crypt 30x20.png"); what comes before is the map's name.
bool readGridImage(const std::string& file, GridMap& out, std::string& err);
// The same from pixels (gray, one byte each); squaresW x squaresH squares fill the picture.
bool readGridPixels(const uint8_t* gray, int pw, int ph, int squaresW, int squaresH, GridMap& out, std::string& err);
// The text form: a head (name:, squares:, feet:, dungeon:, entrance:) and a drawing with one character for
// every square, every edge and every crossing.
bool isGridText(const std::string& text);
bool parseGridText(const std::string& text, GridMap& out, std::string& err);
std::string writeGridText(const GridMap& g);

// What the builder needs beyond the squares.
struct GridRoom { int x0, y0, x1, y1; int h; bool mark; int key = 0; };      // squares x0..x1-1, y0..y1-1; key: the number of a keyed encounter area (0: a room the planner found)
struct GridPlan {
    int entX = 0, entY = 0, entDir = 2;      // the way in, and the direction that leads on into the map
    int exitDir = -1;                        // the direction the stair down to the next level leaves the exit square by (-1: no exit)
    std::vector<int16_t> h;                  // W * H: height of every floor square in flights (0 at the way in; a
                                             // square with steps has the height of its upper end); kNoH: not reached
    int hMin = 0, hMax = 0;
    std::vector<GridRoom> rooms;             // rooms[0] is the largest reachable ... see planGrid
    std::vector<std::vector<glm::ivec2>> ways;   // ways[i]: squares from the way in to the middle of room i
    std::vector<glm::ivec2> exitWay;         // squares from the way in to the exit square (empty: no exit)
    std::vector<glm::ivec3> seams;           // (x, y, dir): open edges where two floors of different height meet; walled
    int reached = 0;
    static constexpr int16_t kNoH = 32767;
};
// keyed: encounter areas set by hand (x0..x1-1, y0..y1-1, key); they become rooms first, each as drawn. autoRooms: how
// many further rooms the planner may find by itself (the largest clear rectangles left over).
bool planGrid(const GridMap& g, GridPlan& out, std::string& err, const std::vector<GridRoom>* keyed = nullptr, int autoRooms = 14);

}  // namespace worldgen
