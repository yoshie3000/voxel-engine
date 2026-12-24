#pragma once
// Seeded layout of the land: where the castle, the abbey with its dungeon, the cave hill, the water,
// the roads and the smaller landmarks go. Everything here is in meters and independent of the voxel size.
// The terrain and the structures are generated from a Plan (see WorldGen.cpp); structures only need their
// anchor points, so they can be built or stamped separately from the terrain.
#include "world/Overland.h"
#include <glm/glm.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace worldgen {

struct UserLand;     // WorldMap.h: a hand-drawn world map laid over the land

// Segments of several polylines in a coarse grid, for fast "distance to the nearest line" queries.
struct LineIndex {
    struct Seg { glm::vec2 a, b; int line; };
    std::vector<Seg> segs;
    std::vector<std::vector<uint32_t>> cells;
    int nx = 0, nz = 0;
    float cell = 4.f, reach = 8.f;
    void build(const std::vector<const std::vector<glm::vec2>*>& lines, float sizeX, float sizeZ, float reach);
    // Distance to the nearest segment, or `reach` when none is that close. dir = direction of that segment.
    float dist(glm::vec2 p, glm::vec2* dir = nullptr, int* line = nullptr) const;
};

struct Lake { glm::vec2 c; float scale; };                // a further lake: about 12.5 m * scale across, with a ragged shore
struct Tor { glm::vec2 c; float outer, height; };          // a rocky outcrop: outer radius and height in meters
struct CaveCover { glm::vec2 c; float r, minY; };          // ground over a cave is kept at least this high
// A tower that can be climbed. kind: 0 round watchtower, 1 square keep, 2 wizard's spire. dir: the side its door is on
// (0 +x, 1 -x, 2 +z, 3 -z). baseY is filled in by the generator (the ground is levelled around the tower).
struct TowerSite { glm::vec2 c; int kind = 0, floors = 3, dir = 0; float baseY = 12.f; };

// The dwarven city is authored in its own frame: u runs from the gate into the mountain, v to the side.
constexpr float kCityLen = 190.f, kCityHalf = 82.f;        // its footprint: u in [0, kCityLen], |v| < kCityHalf
constexpr float kGateY = 12.5f;                            // the floor of the gate
constexpr float kTownHalf = 24.f;                          // the walled town is a square of this half size

// A mountain range: a ridge line with the half width of its foot and the height of its crest.
// spur: a side ridge that branches off another range (it carries no pass of its own).
struct Range { std::vector<glm::vec2> ridge; float width = 60.f, height = 28.f; bool spur = false; };
// A pass: a way over a range, from the foot on one side (a) across the crest at c to the foot on the other (b).
// Along it the range is cut down to a saddle and the crags that wall the range in are broken.
struct Pass { glm::vec2 a, c, b; int range = 0; };
// A stretch of country of one kind (a swamp, a deep forest): roughly a disc, its edge drawn ragged by noise.
struct Patch { glm::vec2 c; float r = 100.f; };
// A cave system: the middle of its hill and the frame its tunnels are laid out in (cave coordinates are authored
// relative to the hill centre with the mouth toward -z; every system is turned, mirrored and bent differently).
struct CaveSite {
    glm::vec2 hill{54, 62}; float yaw = 0; bool mirror = false; glm::vec4 warp{0};
    glm::vec2 dir(glm::vec2 localDir) const;               // rotates a direction (no warp)
    glm::vec2 toWorld(glm::vec2 local) const;
    float hillAmount(float x, float z) const;              // 0 outside its hill, 1 on its top
};
// A dwarven city (the mines): its gate, which way the gate looks out (0 +x, 1 -x, 2 +z, 3 -z), and the mountain over it.
struct CitySite {
    glm::vec2 gate{-1000, -1000}, mountain{-1000, -1000}; int gateDir = 1; float mountainR = 44.f, mountainH = 26.f;
    glm::vec2 U() const { return gateDir == 0 ? glm::vec2(-1, 0) : gateDir == 1 ? glm::vec2(1, 0) : gateDir == 2 ? glm::vec2(0, -1) : glm::vec2(0, 1); }   // into the mountain
    glm::vec2 V() const { glm::vec2 u = U(); return glm::vec2(-u.y, u.x); }
    glm::vec2 toWorld(glm::vec2 uv) const { return gate + U() * uv.x + V() * uv.y; }
    glm::vec2 toCity(glm::vec2 p) const { return glm::vec2(glm::dot(p - gate, U()), glm::dot(p - gate, V())); }
    float mountainAmount(float x, float z) const;          // 0 outside its mountain, 1 on its top
};
// A settlement rolled by the rules (Overland.h): a village, a town, a city or a metropolis. Its street grid runs
// along dir (0 +x, 1 -x, 2 +z, 3 -z), the side its gate or its way in is on. y, the level of its streets, is filled
// in by the generator.
struct Settlement {
    glm::vec2 c{0}; int dir = 0; float y = 12.f;
    uint32_t id = 0;                                         // the id its dice were rolled with
    SettlePlan plan;
    glm::vec2 U() const { return dir == 0 ? glm::vec2(1, 0) : dir == 1 ? glm::vec2(-1, 0) : dir == 2 ? glm::vec2(0, 1) : glm::vec2(0, -1); }
    glm::vec2 V() const { glm::vec2 u = U(); return glm::vec2(-u.y, u.x); }
    glm::vec2 worldHalf() const { glm::vec2 h = plan.half(); return dir < 2 ? h : glm::vec2(h.y, h.x); }
    glm::vec2 toWorld(glm::vec2 uv) const { return c + U() * uv.x + V() * uv.y; }
    glm::vec2 gate() const { return toWorld(glm::vec2(plan.half().x, plan.gateV())); }   // where the gate street meets the edge
    float box(float x, float z) const;                       // signed distance to its edge
};
constexpr float kHexAcross = 64.f;     // the travel hexes: meters from flat side to flat side
constexpr int kTowerOneIn = 4;         // towers and keeps: one in this many of the hexes whose dice show one still has it (the land is to feel empty)
constexpr int kLeastTowers = 3;        // a small land is filled up to this many
constexpr float kCragAt = 0.7f;        // how far up the flank of a range (0 foot, 1 crest) the wall of crags stands: below it lie slopes anyone can climb
constexpr float kWaterLevel = 11.25f;  // the level of the sea, the lakes and the rivers (meters, generator height)
constexpr float kPassHalf = 64.f;      // a pass is a valley this wide to either side of its line (meters); its floor is far narrower
constexpr float kPassOpen = 0.8f;      // where passAmount is above this the crags are broken: the floor of the pass, some 25 m to either side

struct Plan {
    uint32_t seed = 0;
    int attempt = 0;                 // -1 = the hand-made fallback layout
    float sizeX = 153.6f, sizeZ = 153.6f;

    // ---- sites ----
    glm::vec2 castle{118, 38};       // centre of the castle yard; gate and bridge face west (-x)
    glm::vec2 abbey{40, 114};        // centre of the abbey nave; its door faces west, the dungeon lies under and east of it
    glm::vec2 hill{54, 62};          // centre of the cave hill
    float caveYaw = 0; bool caveMirror = false; glm::vec4 caveWarp{0};   // the cave system's frame (see caveToWorld)
    glm::vec2 spawn{16, 12};         // the carters' camp outside the town gate, where the road to the caves begins
    // the walled town where the hero starts: a square with its gate on side townDir (0 +x, 1 -x, 2 +z, 3 -z).
    // townY (the level of its streets) is filled in by the generator.
    bool hasTown = false;
    glm::vec2 town{-1000, -1000}; int townDir = 0; float townY = 12.f;
    std::string townName;            // by the settlement name table
    // the further settlements of the land, each rolled by the rules; townBox answers for them as for the first town
    std::vector<Settlement> settlements;
    float spawnYaw = 0.6f;           // the hero looks down the path
    glm::vec2 circle{22, 97};        // standing stones
    glm::vec2 lake{108, 122}; float lakeScale = 1.f;      // the lake below the castle (the one with the jetty)
    std::vector<Lake> lakes;         // the other lakes: the head of the castle's river and those in the open country
    int jettySide = -1;              // the jetty stands on the west (-1) or east (+1) shore
    glm::vec2 paddock{90, 56.5f}, graveyard{143, 49};
    std::vector<Tor> tors;
    std::vector<TowerSite> towers;
    // the mountain over the gate of the dwarven city
    bool city = false;
    glm::vec2 mountain{-1000, -1000}; float mountainR = 44.f, mountainH = 26.f;
    glm::vec2 gate{-1000, -1000}; int gateDir = 1;         // the gate looks out along 0 +x, 1 -x, 2 +z, 3 -z

    // The land holds several cave systems, dungeons (each under an abbey ruin) and mines. The fields above (hill and
    // the cave frame, abbey, gate and mountain) are the one of each kind that is being built at the moment: the first
    // of each list unless useCave / useAbbey / useCity chose another. Everything that asks about the land as a whole
    // (hillAmount, mountainAmount, ...) answers for all of them.
    std::vector<CaveSite> caves;     // the first is the one the hero's road from the camp leads to
    std::vector<glm::vec2> abbeys;
    std::vector<CitySite> cities;
    void useCave(int i) { const CaveSite& c = caves[(size_t)i]; hill = c.hill; caveYaw = c.yaw; caveMirror = c.mirror; caveWarp = c.warp; }
    void useAbbey(int i) { abbey = abbeys[(size_t)i]; }
    void useCity(int i) { const CitySite& c = cities[(size_t)i]; gate = c.gate; mountain = c.mountain; gateDir = c.gateDir; mountainR = c.mountainR; mountainH = c.mountainH; }
    CaveSite caveNow() const { CaveSite c; c.hill = hill; c.yaw = caveYaw; c.mirror = caveMirror; c.warp = caveWarp; return c; }
    glm::vec2 hillNear(glm::vec2 q) const;                 // the middle of the nearest cave hill
    glm::vec2 abbeyNear(glm::vec2 q) const;                // the middle of the nearest abbey
    int cityAt(glm::vec2 q, float margin) const;           // the city whose gate, forecourt or halls q lies over (within margin), or -1

    // ---- lines (xz polylines) ----
    std::vector<glm::vec2> pathCave;      // spawn -> cave mouth
    std::vector<glm::vec2> roadCastle;    // fork -> castle bridge
    std::vector<glm::vec2> trackAbbey;    // fork -> abbey door
    std::vector<glm::vec2> trackCircle;   // fork -> stone circle (may be empty)
    std::vector<std::vector<glm::vec2>> tracks;   // nearest road -> each tower door and the mountain gate; the roads over the passes
    std::vector<Pass> passes;             // the ways over the mountain ranges
    std::vector<Patch> swamps, deepwoods; // the swamps and the deep forests
    std::vector<glm::vec2> riverIn, riverMid, riverOut;   // head lake -> moat, moat -> lake, lake -> sea (in flow order)
    std::vector<std::vector<glm::vec2>> streams;          // the other rivers: from a lake to the sea
    std::vector<glm::vec2> fords;         // where a road crosses the river

    // ---- terrain character ----
    float relief = 1.5f;             // height of the broad undulation
    float hillHeight = 12.f;
    float forestBias = 0, moorBias = 0;
    // The land is an island. `island` = 0 for the old square land that ends at the edge of the grid.
    float island = 0;                // meters of sea kept, on average, between the shore and the edge of the grid
    float coastWobble = 0;           // how far bays and headlands swing about that line
    float rollHeight = 0;            // height of the rolling hills (0 = none)
    float spread = 0;                // 0 = the 435 m land, 1 = the land ten times its area: how far apart things are set
    float landKm2 = 0;               // the island's area in square kilometers (0 = no island)
    float more() const { return landKm2 > 1.9f ? landKm2 / 1.894f : 1.f; }   // how much more land than the island of ten times: scales how many of a thing there are

    // ---- a hand-drawn world map (WorldMap.h, docs/WORLD_MAPS.md) ----
    // With one, the shore, the lakes, the ranges, the swamps, the woods, the moors and the hill country are read from
    // the map's fields in place of the seed's noise, and the sites stand where the map marks them.
    std::shared_ptr<const UserLand> user;
    int userLakes = 0;               // the first lakes of `lakes` are the map's (their shores come from its field)
    // what the map calls its places and the area maps it names for them: [WorldSiteKind][index in the plan's list]
    std::vector<std::string> userName[8], userArea[8];
    std::string worldName;

    // ---- derived ----
    LineIndex paths, rivers;
    std::vector<uint8_t> waterMask; int wmx = 0, wmz = 0;   // coarse cells near water or the castle
    // mountain ranges. The first one starts at the mountain over the dwarven gate and runs on over the city.
    std::vector<Range> ranges;
    std::vector<uint8_t> rangeNear;                         // 16 m cells: a range lies within reach (a quick no for most of the land)
    std::vector<float> rangeAmt, rangeHgt; int rgx = 0, rgz = 0;   // 4 m cells: how far up the flank (0 foot, 1 crest), crest height
    void buildRangeGrid();
    float rangeDist(glm::vec2 q) const;                    // meters outside the foot of the nearest range (negative inside)
    // How far up the flank (0 foot, 1 crest) and the height of the crest there. pass: 0 away from any pass, 1 on its line.
    float rangeAmount(float x, float z, float* height = nullptr, float* pass = nullptr) const;
    LineIndex passLines;
    float passAmount(glm::vec2 q) const;                   // 0 away from any pass, 1 on its line
    bool cragged(float x, float z) const;                  // on a range above its wall of crags, and in no pass
    float swampIn(float x, float z) const;                 // meters inside the nearest swamp (negative outside; a large negative number far away)
    float deepIn(float x, float z) const;                  // the same for the deep forests
    float patchDist(const std::vector<Patch>& v, glm::vec2 q) const;   // meters outside the nearest patch as a plain disc (negative inside)
    std::vector<float> swampGrid, deepGrid; int pgx = 0, pgz = 0;   // the two fields above on a 4 m grid (built with the range grid)
    std::vector<float> hillMask; int hmx = 0, hmz = 0;      // 8 m cells: 0 where the ground must stay level (sites, water, shore), 1 in open country
    std::vector<CaveCover> covers;

    // ---- the lie of the land (Landform.cpp; only the island has it) ----
    // The height of the ground on a 4 m grid: plains, hill country, foothills and ranges laid out from warped noise
    // and then worn by running water (stream-power erosion over a priority-flood drainage) and by scree (thermal
    // erosion). The ground itself adds only fine detail and the sites on top. Empty = the old land without it.
    std::vector<float> landH; int lgx = 0, lgz = 0;
    // A brook: one stretch of a stream that the erosion left behind, with the level of its water (meters) and its
    // half width at both ends. They run downhill from the heights to a lake, a river, a swamp or the sea.
    struct Brook { glm::vec2 a, b; float ya, yb, wa, wb; };
    std::vector<Brook> brooks;
    std::vector<std::vector<uint32_t>> brookCells; int bkx = 0, bkz = 0;      // 8 m cells: the brooks within reach
    void buildLand();                                      // needs the sites, the water, the ranges and the hill mask
    float landAt(float x, float z) const;                  // height of the worn land (meters); only when landH is set
    // The nearest brook within 6 m: distance to its middle line, level of its water, half width, direction of flow.
    bool brookAt(float x, float z, float& d, float& waterY, float& halfWidth, glm::vec2* flow = nullptr) const;

    // Cave coordinates are authored relative to the hill centre with the mouth toward -z; this maps them into the world.
    glm::vec2 caveToWorld(glm::vec2 local) const { return caveNow().toWorld(local); }
    glm::vec3 caveToWorld(glm::vec3 local) const { glm::vec2 w = caveToWorld(glm::vec2(local.x, local.z)); return glm::vec3(w.x, local.y, w.y); }
    glm::vec2 caveDir(glm::vec2 localDir) const { return caveNow().dir(localDir); }   // rotates a direction (no warp)

    static glm::vec2 dirVec(int d) { return d == 0 ? glm::vec2(1, 0) : d == 1 ? glm::vec2(-1, 0) : d == 2 ? glm::vec2(0, 1) : glm::vec2(0, -1); }
    glm::vec2 cityU() const { return -dirVec(gateDir); }                 // into the mountain
    glm::vec2 cityV() const { glm::vec2 u = cityU(); return glm::vec2(-u.y, u.x); }
    glm::vec2 cityToWorld(glm::vec2 uv) const { return gate + cityU() * uv.x + cityV() * uv.y; }
    glm::vec2 worldToCity(glm::vec2 p) const { return glm::vec2(glm::dot(p - gate, cityU()), glm::dot(p - gate, cityV())); }
    float mountainAmount(float x, float z, float* height = nullptr) const;   // 0 outside the mountains over the mines, 1 on a top; height: that mountain's
    float towerDist(glm::vec2 p) const;                    // distance to the nearest tower centre
    float hillAmount(float x, float z) const;              // 0 outside the cave hills, 1 on a top
    float lakeDist(float x, float z, int* which = nullptr) const;   // signed distance to the nearest lake shore (negative inside); which: -1 the castle's lake, else index into lakes
    float coast(float x, float z) const;                   // meters inland from the shoreline (negative out at sea); huge when the land is no island
    glm::vec2 seaward(float x, float z) const;             // unit vector toward the open sea
    float rolling(float x, float z) const;                 // height the rolling hills add here
    void buildHillMask();                                  // needs the sites and the water; called by the planner before the roads are laid
    float torAmount(float x, float z) const;
    float castleBox(float x, float z) const;               // signed distance to the castle platform (a square)
    // Signed distance to the outer face of the nearest town wall or settlement edge (huge where the land has none).
    // level: the height of that place's streets.
    float townBox(float x, float z, float* level = nullptr) const;
    float pathDist(glm::vec2 p) const { return paths.dist(p); }
    float riverDist(glm::vec2 p, glm::vec2* flow = nullptr) const { return rivers.dist(p, flow); }
    float fordDist(glm::vec2 p) const;
    bool waterNear(float x, float z) const;                // false = no channel, lake or castle platform within reach
    float forest(float x, float z) const;                  // > 0: woodland
    float moor(float x, float z) const;                    // > 0 (and no woodland): heather moor; otherwise meadow

    void finish();                                         // builds the derived data after the lines are set
};

constexpr float kSeaDeep = 5.05f;      // depth of the open sea (its bed lies on a brick boundary)
constexpr float kMoatBox = 13.5f;      // the castle platform is a square of this half size, the moat lies around it

// Lays out the land for a seed. Calls noise::init(seed). Always succeeds: if no valid layout is found
// it falls back to the original hand-made one.
Plan makePlan(uint32_t seed, float sizeX, float sizeZ);
Plan classicPlan(uint32_t seed);

} // namespace worldgen
