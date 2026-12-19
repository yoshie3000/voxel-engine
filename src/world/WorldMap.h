#pragma once
// The world generator's hand-drawn world map (docs/WORLD_MAPS.md): a grid of squares, each of one kind of
// country (sea, plains, moor, hills, forest, deep forest, swamp, mountains, lake, river), with the town, the
// castle, the dungeons, the cave systems, the mines and the towers marked on it. Each marked place may name a
// hand-drawn area map of its own (docs/DUNGEON_MAPS.md). The planner (WorldPlan.cpp) lays the land out from it
// in place of the seed's own layout; the seed still decides everything the map leaves open.
#include <glm/glm.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace worldgen {

enum WorldTerrain : uint8_t { WT_SEA = 0, WT_PLAINS, WT_MOOR, WT_HILLS, WT_FOREST, WT_WOODHILLS, WT_DEEP, WT_SWAMP, WT_MOUNT, WT_PASS, WT_LAKE, WT_RIVER, WT_COUNT };
enum WorldSiteKind : uint8_t { WS_TOWN = 0, WS_CASTLE, WS_DUNGEON, WS_CAVES, WS_MINES, WS_TOWER, WS_SETTLEMENT, WS_COUNT };
const char* worldSiteName(int kind);           // "town", "castle", "dungeon", "caves", "mines", "tower", "settlement"
char worldTerrainChar(int terrain);            // the sign of a kind of country in the map text
char worldSiteChar(int kind);
const uint8_t* worldTerrainColour(int terrain);  // r, g, b: the colour of a kind of country in a picture of a world map

struct WorldSite {
    int kind = WS_TOWER, number = 1;           // number: 1, 2, 3 ... among the places of its kind, in reading order
    float x = 0, y = 0;                        // in squares from the map's top left corner (the middle of square 0,0 is 0.5, 0.5)
    std::string name, map;                     // its name in the game, and the file of its own area map (both optional)
    int towerKind = -1, floors = 0;            // towers: 0 watchtower, 1 keep, 2 spire; floors 0 = by the kind. Settlements: 0 village, 1 town, 2 city, 3 metropolis (-1: rolled)
};
// How a picture or a PDF of a world map is read: which page, how much of its margins to cut off (parts of the
// width and height: left, top, right, bottom), and what its own colours stand for (none: the creator's colours).
struct WorldColour { uint8_t r, g, b, terrain; };
struct WorldPicture { int page = 1; float margin[4] = { 0, 0, 0, 0 }; std::vector<WorldColour> colours; };
struct WorldMap {
    std::string file, name, picture;
    int W = 0, H = 0;                          // squares; x runs east, y south (down the page)
    float size = 0;                            // meters along the longer side of the map (0: the full grid)
    std::vector<uint8_t> cell;                 // W * H WorldTerrain: what lies under a river or a marked place is taken from the squares around
    std::vector<uint8_t> river;                // W * H: 1 a river runs through the square
    std::vector<WorldSite> sites;
    uint8_t at(int x, int y) const { return x >= 0 && y >= 0 && x < W && y < H ? cell[(size_t)(y * W + x)] : (uint8_t)WT_SEA; }
    bool riverAt(int x, int y) const { return x >= 0 && y >= 0 && x < W && y < H && river[(size_t)(y * W + x)]; }
    int count(int kind) const { int n = 0; for (const WorldSite& s : sites) n += s.kind == kind; return n; }
    const WorldSite* site(int kind, int number) const { for (const WorldSite& s : sites) if (s.kind == kind && s.number == number) return &s; return nullptr; }
};

bool isWorldText(const std::string& text);     // a map text whose head has a "world:" line
// dir: the folder of the file, where a "picture:" line's file is looked for.
bool parseWorldText(const std::string& text, const std::string& dir, WorldMap& out, std::string& err);
std::string writeWorldText(const WorldMap& m);
// A picture painted in the colours of worldTerrainColour, squaresW by squaresH squares filling it edge to edge.
// A PDF is turned into a picture first, with pdftoppm (poppler) or, on a Mac, sips.
bool readWorldImage(const std::string& file, int squaresW, int squaresH, WorldMap& out, std::string& err, const WorldPicture* how = nullptr);
int worldTerrainNamed(const std::string& name);   // "sea", "plains", "moor", "hills", "forest", "wooded hills", "deep forest", "swamp", "mountains", "pass", "lake", "river"; -1

// The world map in use: the file named by setWorldFile (--world) or $VX_WORLD, or else the first map text with a
// "world:" line in the maps folder ($VX_MAPS, maps/, ../maps). nullptr: the land is laid out by the seed alone.
void setWorldFile(const std::string& file);
const WorldMap* userWorld();
uint32_t userWorldHash();                      // 0 without a world map
int userWorldRegions(int fullRegions);         // regions along one side of the grid the map asks for (0: no map, or it names no size)

// The map laid over the land's grid: fields on points 8 m apart that the plan reads the shore, the lakes, the
// ranges and the kinds of country from. The borders between the squares are drawn ragged by noise first, so
// nothing in the land shows the squares of the map.
struct UserLand {
    static constexpr float g = 8.f;
    int nx = 0, nz = 0;
    float cell = 0;                            // meters to one square of the map
    glm::vec2 origin{0};                       // where the map's top left corner lies on the land
    float landKm2 = 0;
    // meters inside (positive) or outside (negative) the sea's shore, the lakes, the mountains, the swamps, the
    // deep forests, all woodland and the moors
    std::vector<float> coast, lake, mount, swamp, deep, forest, moor;
    std::vector<float> hills;                  // 0 plains ... 1 hill country
    std::vector<float> mountW, mountH;         // on a range: how far in its crest lies, and the height of the crest
    std::vector<uint8_t> lakeId;               // which lake a point of water belongs to
    struct Blob { glm::vec2 c; float r, in; }; // the middle, the radius of a disc of the same area, and how far the middle of it lies from its edge
    std::vector<Blob> lakes, mounts, swamps, deeps;
    std::vector<std::vector<glm::vec2>> rivers;
    std::vector<glm::vec2> passes;             // where the map marks a way over a range
    struct Mark { int kind, number; glm::vec2 p; std::string name, map; int towerKind, floors; };
    std::vector<Mark> sites;
    int count(int kind) const { int n = 0; for (const Mark& s : sites) n += s.kind == kind; return n; }
    float at(const std::vector<float>& f, float x, float z) const;      // between the points
    int lakeAt(float x, float z) const;
};
// Needs noise::init(seed).
std::shared_ptr<const UserLand> buildUserLand(const WorldMap& m, float sizeX, float sizeZ);

}  // namespace worldgen
