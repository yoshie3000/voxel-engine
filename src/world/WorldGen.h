#pragma once
// Procedural "forest + cave system" demo world.
#include "world/VoxelWorld.h"
#include <cmath>
#include <string>
#include <vector>

struct LightSource {
    glm::vec3 pos;     // meters
    glm::vec3 color;   // linear HDR intensity
};

// A place where creatures may be met. The game decides what lives there from the tier: 0 is open land,
// 1 the first level of a dungeon, the ground floor of a tower or the top level of an underground city,
// and every level deeper (or floor higher) adds one. Deeper means harder.
struct EncounterSpot {
    glm::vec3 pos;      // meters: standing room on a floor, or a point in the air for ES_AIR
    int16_t tier;
    uint8_t site;       // ES_LAND ...
    uint8_t flags;      // ES_WATER ...
};
enum : uint8_t { ES_LAND = 0, ES_DUNGEON = 1, ES_CAVE = 2, ES_TOWER = 3, ES_CITY = 4,
                 ES_CASTLE = 5,      // tier 1 the yard and the grounds, 2 the wall walk, 3 the keep
                 ES_TOWN = 6 };      // nobody hostile: tier 1 townsfolk, 2 the watch, 3-7 the keepers of the inn, temple, smithy, fighting school, market
enum : uint8_t { ES_WATER = 1,       // water within a few meters (swimmers)
                 ES_HIGH = 2,        // ceiling at least 4 m up (flyers)
                 ES_LARGE = 4,       // a large room (packs)
                 ES_FIRE = 8,        // a forge or open fire nearby
                 ES_AIR = 16 };      // pos is a roost in the air, not a floor

enum : uint8_t { ES_ROOM = 32 };
enum : uint8_t { ES_LAIR = 64 };    // a lair in the open country: who lives there is rolled on the encounter table of its biome    // the place is a room of a rolled site: what it holds is decided by the room (WorldInfo::rooms)

// An adventuring site rolled by the rules (world/SitePlan.h): its name, how large and how dangerous it is.
struct SiteInfo {
    char name[48];
    glm::vec3 pos;                 // the way in, meters
    uint8_t kind;                  // ES_DUNGEON, ES_CAVE or ES_TOWER
    uint8_t size, type, danger;    // SiteSize, SiteType, SiteDanger
    uint16_t firstRoom, rooms;     // its rooms in WorldInfo::rooms
    int16_t boss, levels;          // the room with the highest roll (index into WorldInfo::rooms); how many levels or floors
};
// One room of a site: where it is, what its die showed and where its creatures stand.
enum PropKind { PK_THRONE = 0, PK_RACK, PK_STILL, PK_TOMB, PK_HOARD, PK_ALTAR, PK_CAGE, PK_FORGE, PK_SHROOMS, PK_STALAG, PK_STATUE, PK_ANVIL, PK_CART, PK_COUNT };
constexpr int kMegaSpots = 4;
struct RoomInfo {
    glm::vec3 pos;                 // the middle of the floor
    glm::vec2 half;                // half size along x and z
    float height;
    glm::vec3 feature;             // the trap's plate, the pit, the pool or the chest
    glm::vec2 featureHalf;         // pits and pools: half size along x and z (0: the room has no such thing)
    glm::vec3 chest;               // where its treasure lies (treasure rooms and the site's objective)
    int32_t spot, spot2;           // encounter spots: the room's own, and one for minions or a guard (-1: none)
    int16_t tier;                  // how deep or how high: decides how strong its creatures are
    uint8_t site, type, a, b, roll, flags;   // RoomType, the two detail d6, the d10; flags: RF_
    // A room of a mega dungeon: its level (from 1) and the number of its keyed encounter area (0: none). A keyed
    // area owns kMegaSpots encounter spots from `spot` on, one for each kind of creature its key may name.
    int16_t megaLevel, megaKey;
};
enum : uint8_t { RF_OBJECTIVE = 1, RF_CAVE = 2, RF_ENTRANCE = 4, RF_FLOOR = 8 /* a tower's floor */ };

// The land is divided into biomes by its terrain, and into encounter areas: the places adventures happen in.
enum : uint8_t { BI_NONE = 0 /* open water */, BI_PLAINS, BI_FOREST, BI_MOUNTAIN, BI_SWAMP, BI_COUNT,
                 BI_WATERSIDE = 8 };     // flag: a river, a lake or the sea is within a few meters
enum : uint8_t { AR_DUNGEON = 0, AR_CASTLE, AR_TOWER, AR_CAVES, AR_MINES, AR_COUNT };
// An encounter area: its name by the rules' name table, how dangerous it is, and the encounter table its
// creatures are rolled on (a SiteType: cave, tomb, deep tunnels, ruins).
struct AreaInfo {
    char name[48];
    glm::vec3 pos;                 // the way in (the castle: the middle of the yard), meters
    float radius;                  // how far the area reaches from pos, roughly
    uint8_t kind;                  // AR_
    uint8_t danger;                // HD_UNSAFE, HD_RISKY or HD_DEADLY
    uint8_t table;                 // SiteType
    uint8_t biome;                 // the biome it stands in (BI_)
    int16_t site;                  // index into WorldInfo::sites, or -1 (the castle and the mines are not rolled room by room)
    int16_t pad;
};

// A settlement rolled by the rules (world/Overland.h): its name, its kind (SettleType), its alignment and its
// districts, each with the die that made it and its points of interest (SettleBuilding).
struct SettlementInfo {
    char name[32];
    glm::vec3 pos;                 // the middle, at street level
    glm::vec2 half;                // half its size along x and z
    glm::vec3 gate;                // where its gate street meets its edge
    uint8_t type, alignment, dir, districts, seat, walled, ruined, pad;
    struct District { glm::vec3 pos; uint8_t type, roll, pois, pad; uint8_t poi[4]; } d[8];
};
// A point of interest of a hex (world/Overland.h): what stands there and what has become of it.
struct PoiInfo {
    glm::vec3 pos;                 // where it stands (a tower: its door; a settlement: its gate)
    glm::vec3 cache;               // where its treasure lies, when its development hides one
    float radius;                  // how far it reaches
    uint8_t location, development, cataclysm, flags;   // PoiLocation, PoiDevelopment, the cataclysm's d8 (0: none), PF_
    int16_t col, row;              // its hex
    int16_t settlement;            // index into WorldInfo::settlements, -2 the town the hero starts in, -1 neither
    int16_t pad;
};
enum : uint8_t { PF_CHOSEN = 1,    // set on the map and not rolled (the first town, a tower the dice did not ask for)
                 PF_TREASURE = 2 };

struct WorldInfo {
    glm::vec3 spawn{16, 14, 12};          // meters
    glm::vec3 caveEntrance{54, 12, 40};
    std::vector<LightSource> lights;
    std::vector<glm::vec3> goblinSpawns, archerSpawns, trollSpawns, batSpawns;
    std::vector<EncounterSpot> encounters;      // where creatures are met, with how deep each place lies
    std::vector<SiteInfo> sites;                // the dungeon, the caves and the towers as the dice made them
    std::vector<RoomInfo> rooms;
    // Doors of plank that stand shut in a doorway until the hero opens them (game/Doors.cpp). Two entries a door:
    // the middle of its foot, then (0 the leaf spans x, 1 it spans z; 1 locked; half its width). The leaf is
    // kDoorHeight high and fills the doorway, kDoorThick deep.
    std::vector<glm::vec3> doors;
    static constexpr float kDoorHeight = 2.1f, kDoorThick = 0.2f;
    // Set pieces that the game draws as models over a plain core of voxels (game/Props.cpp). Two entries a piece: the
    // middle of its foot, then (PropKind, the way it faces as a turn about y in radians, its size in meters: its
    // height, or for the long pieces its length).
    std::vector<glm::vec3> props;
    // The great caverns of the dwarven cities, three entries each: the low and the high corner of the box they fill
    // (halls and stairs that open on them included), then (x, z: the way toward their cold end; y: the height of the water).
    std::vector<glm::vec3> voids;
    glm::vec3 castle{118, 12.3f, 38};     // centre of the castle yard
    float spawnYaw = 0.6f;                // the hero looks down the path
    glm::vec3 abbeyDoor{29.2f, 14, 114};  // just outside the west door of the first abbey
    std::vector<glm::vec3> botCaveRoute, botDungeonRoute;      // waypoints for --bot (y unused)
    std::vector<glm::vec3> botTowerRoute;                      // --bot tower: down the stair of the first tower with rooms under it, to their far end
    std::vector<glm::vec3> botCityRoute;                       // --bot city: in at the dwarven gate, down the great stair, over the bridge
    std::vector<glm::vec3> benchCity;                          // camera route through the dwarven city
    // camera routes through the wild country: under the trees of a deep forest, across a swamp, over a mountain pass
    std::vector<glm::vec3> benchDeep, benchSwamp, benchPass;
    std::vector<glm::vec3> passRoads;                          // the roads over the passes, as waypoints; y = which pass (see VX_BOT_PASS)
    // Test walks into the further cave systems, dungeons and mines (see VX_BOT_SITE). Each walk begins with a marker
    // (x = kRoadMark, y = its number: a cave system's index, 10 + a dungeon's, 20 + a mine's) and then lists its waypoints.
    static constexpr float kRoadMark = -1e6f;
    std::vector<glm::vec3> siteRoads;
    std::vector<glm::vec3> benchForest, benchCastle, benchSouth;   // camera routes for --benchmark
    int benchCaveStart = 0, benchDungeonStart = 0;             // index of the first point underground
    // The walled town where the hero starts (spawn lies in its square). townHalf = 0: this land has none.
    glm::vec3 town{0}; float townHalf = 0;
    glm::vec3 camp{0};                                         // outside the town gate, where the road to the caves begins
    // The land outside the walls is divided into hexes for travel (game/Travel.cpp). Rows of pointy-topped hexes,
    // hexAcross meters from flat side to flat side; every second row is shifted by half a hex.
    float hexAcross = 64.f; int hexCols = 0, hexRows = 0;
    float seaY = 0;                       // height of the sea around the island in meters, 0 = the land has no sea
    std::vector<uint8_t> hexes;                                // terrain (HT_) in the low four bits, danger (HD_) in the next two, HX_POI above
    // Biomes: a grid of square cells biomeCell meters across over the whole land (BI_ in the low bits).
    float biomeCell = 16.f; int biomeCols = 0, biomeRows = 0;
    std::vector<uint8_t> biomes;
    std::vector<AreaInfo> areas;                               // the dungeons, the castle, the towers, the cave systems and the mines
    char townName[32] = "THE TOWN";                            // the town the hero starts in, by the settlement name table
    std::vector<SettlementInfo> settlements;                   // the further settlements, each rolled by the rules
    std::vector<PoiInfo> pois;                                 // the points of interest of the hexes
    // The settlement a point lies in (within margin of its edge), or -1.
    int settlementAt(float x, float z, float margin = 0.f) const {
        for (size_t i = 0; i < settlements.size(); ++i) { const SettlementInfo& s = settlements[i]; if (std::fabs(x - s.pos.x) < s.half.x + margin && std::fabs(z - s.pos.z) < s.half.y + margin) return (int)i; }
        return -1;
    }
    int biomeCellAt(float x, float z) const {                  // the cell's byte, flags included; -1 where the land has no biome grid
        if (biomes.empty()) return -1;
        int c = (int)std::floor(x / biomeCell), r = (int)std::floor(z / biomeCell);
        if (c < 0 || r < 0 || c >= biomeCols || r >= biomeRows) return BI_NONE;
        return biomes[(size_t)r * biomeCols + c];
    }
    glm::vec2 hexCentre(int col, int row) const { return glm::vec2((col + ((row & 1) ? 0.5f : 0.f)) * hexAcross, row * hexAcross * 0.8660254f); }
    int hexAt(float x, float z) const {                        // index into hexes, or -1
        if (hexes.empty()) return -1;
        int r0 = (int)std::floor(z / (hexAcross * 0.8660254f) + 0.5f), best = -1; float bd = 1e30f;
        for (int r = r0 - 1; r <= r0 + 1; ++r) {
            if (r < 0 || r >= hexRows) continue;
            int c0 = (int)std::floor(x / hexAcross - ((r & 1) ? 0.5f : 0.f) + 0.5f);
            for (int c = c0 - 1; c <= c0 + 1; ++c) {
                if (c < 0 || c >= hexCols) continue;
                glm::vec2 d = hexCentre(c, r) - glm::vec2(x, z); float dd = d.x * d.x + d.y * d.y;
                if (dd < bd) { bd = dd; best = r * hexCols + c; }
            }
        }
        return best;
    }
};
enum : uint8_t { HT_GRASSLAND = 0, HT_FOREST, HT_SWAMP, HT_RIVER, HT_MOUNTAIN, HT_COUNT };
enum : uint8_t { HD_SAFE = 0, HD_UNSAFE, HD_RISKY, HD_DEADLY };
enum : uint8_t { HX_POI = 64 };      // the hex holds a point of interest (WorldInfo::pois)
inline int hexDanger(uint8_t hex) { return (hex >> 4) & 3; }

namespace worldgen {
constexpr int kVersion = 35;   // bump when the generator changes so cached worlds are rebuilt
// World size in voxels (multiples of 64).
glm::ivec3 demoWorldSize();
constexpr int kFullRegions = 130;   // regions (25.6 m) along one side of the full grid
int landRegions();                 // regions along one side of the grid (kFullRegions unless VX_REGIONS says otherwise)
// The voxel grid reaches this far below the generator's y = 0 (see WorldGen.cpp). Multiple of 64.
constexpr int kLiftVox = 2560;
// Generates the world for a seed into a directory (index.bin, regions.bin, light.bin; see WorldStream.h): the
// seed decides where the castle, the abbey with its dungeon, the cave hill, the water and the roads lie (see
// WorldPlan.h) as well as the shape of the ground and what grows on it. The land is built and written one
// region at a time. Prints progress. threads = 0 -> hardware concurrency.
bool generate(const std::string& dir, WorldInfo& info, uint32_t seed, int threads = 0);
// The spawn lists, routes and lights that go with a generated world (stored in its index).
// Builds the land within r meters of (x, z) anew and puts it into the finished world in dir: a mistake of the
// generator put right in minutes, where a whole island takes hours. The game must not be running on that world.
bool rebuildArea(const std::string& dir, uint32_t seed, float x, float z, float r);
std::vector<uint8_t> serializeInfo(const WorldInfo& info);
bool deserializeInfo(const std::vector<uint8_t>& data, WorldInfo& info);
// Prints the sites a seed gives (name, size, danger, every room and what its die showed) without generating voxels.
void printSites(uint32_t seed);
// The mega dungeon of this seed's world (world/MegaDungeon.h): where its first hall lies and the middle and reach of
// all its levels on the land, in world meters. False, with the reason, if the world has none.
bool megaPlace(uint32_t seed, glm::vec3& hall, glm::vec2& mid, float& radius, std::string& why);
// Where encounter area `key` of level `level` (from 1) lies: `stand` a place by its short wall, `mid` its middle (floor height, meters).
bool megaAreaAt(uint32_t seed, int level, int key, glm::vec3& stand, glm::vec3& mid);
void printMega(uint32_t seed);
const char* biomeName(int biome);      // "PLAINS", "FOREST", "MOUNTAINS", "SWAMP"
const char* areaKindName(int kind);    // "DUNGEON", "CASTLE", "TOWER", "CAVES", "MINES"
// Writes a top-down map of the land a seed gives (24-bit BMP, 5 pixels per meter) without generating voxels.
bool writeMap(uint32_t seed, const std::string& path);
// The map shown in play (game/MapScreen.cpp): the land between two corners (meters) as W x H pixels of RGBA, row 0 at
// the low z. Reads the seed's plan only; may run on its own thread while the game goes on.
void drawMap(uint32_t seed, glm::vec2 lo, glm::vec2 hi, int W, int H, std::vector<uint8_t>& rgba, int threads = 2);
}
