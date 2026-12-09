#pragma once
// Seeded layout of the land: where the castle, the abbey with its dungeon, the cave hill, the water,
// the roads and the smaller landmarks go. Everything here is in meters and independent of the voxel size.
// The terrain and the structures are generated from a Plan (see WorldGen.cpp); structures only need their
// anchor points, so they can be built or stamped separately from the terrain.
#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

namespace worldgen {

// Segments of several polylines in a coarse grid, for fast "distance to the nearest line" queries.
struct LineIndex {
    struct Seg { glm::vec2 a, b; int line; };
    std::vector<Seg> segs;
    std::vector<std::vector<uint16_t>> cells;
    int nx = 0, nz = 0;
    float cell = 4.f, reach = 8.f;
    void build(const std::vector<const std::vector<glm::vec2>*>& lines, float sizeX, float sizeZ, float reach);
    // Distance to the nearest segment, or `reach` when none is that close. dir = direction of that segment.
    float dist(glm::vec2 p, glm::vec2* dir = nullptr, int* line = nullptr) const;
};

struct Tor { glm::vec2 c; float outer, height; };          // a rocky outcrop: outer radius and height in meters
struct CaveCover { glm::vec2 c; float r, minY; };          // ground over a cave is kept at least this high

struct Plan {
    uint32_t seed = 0;
    int attempt = 0;                 // -1 = the hand-made fallback layout
    float sizeX = 153.6f, sizeZ = 153.6f;

    // ---- sites ----
    glm::vec2 castle{118, 38};       // centre of the castle yard; gate and bridge face west (-x)
    glm::vec2 abbey{40, 114};        // centre of the abbey nave; its door faces west, the dungeon lies under and east of it
    glm::vec2 hill{54, 62};          // centre of the cave hill
    float caveYaw = 0; bool caveMirror = false; glm::vec4 caveWarp{0};   // the cave system's frame (see caveToWorld)
    glm::vec2 spawn{16, 12};
    float spawnYaw = 0.6f;           // the hero looks down the path
    glm::vec2 circle{22, 97};        // standing stones
    glm::vec2 lake{108, 122}; float lakeScale = 1.f;
    int jettySide = -1;              // the jetty stands on the west (-1) or east (+1) shore
    glm::vec2 paddock{90, 56.5f}, graveyard{143, 49};
    std::vector<Tor> tors;

    // ---- lines (xz polylines) ----
    std::vector<glm::vec2> pathCave;      // spawn -> cave mouth
    std::vector<glm::vec2> roadCastle;    // fork -> castle bridge
    std::vector<glm::vec2> trackAbbey;    // fork -> abbey door
    std::vector<glm::vec2> trackCircle;   // fork -> stone circle (may be empty)
    std::vector<glm::vec2> riverIn, riverMid, riverOut;   // edge -> moat, moat -> lake, lake -> edge (in flow order)
    std::vector<glm::vec2> fords;         // where a road crosses the river

    // ---- terrain character ----
    float relief = 1.5f;             // height of the broad undulation
    float hillHeight = 12.f;
    float forestBias = 0, moorBias = 0;

    // ---- derived ----
    LineIndex paths, rivers;
    std::vector<uint8_t> waterMask; int wmx = 0, wmz = 0;   // coarse cells near water or the castle
    std::vector<CaveCover> covers;

    // Cave coordinates are authored relative to the hill centre with the mouth toward -z; this maps them into the world.
    glm::vec2 caveToWorld(glm::vec2 local) const;
    glm::vec3 caveToWorld(glm::vec3 local) const { glm::vec2 w = caveToWorld(glm::vec2(local.x, local.z)); return glm::vec3(w.x, local.y, w.y); }
    glm::vec2 caveDir(glm::vec2 localDir) const;           // rotates a direction (no warp)

    float hillAmount(float x, float z) const;              // 0 outside the hill, 1 on its top
    float lakeDist(float x, float z) const;                // signed distance to the lake shore (negative inside)
    float torAmount(float x, float z) const;
    float castleBox(float x, float z) const;               // signed distance to the castle platform (a square)
    float pathDist(glm::vec2 p) const { return paths.dist(p); }
    float riverDist(glm::vec2 p, glm::vec2* flow = nullptr) const { return rivers.dist(p, flow); }
    float fordDist(glm::vec2 p) const;
    bool waterNear(float x, float z) const;                // false = no channel, lake or castle platform within reach
    float forest(float x, float z) const;                  // > 0: woodland
    float moor(float x, float z) const;                    // > 0 (and no woodland): heather moor; otherwise meadow

    void finish();                                         // builds the derived data after the lines are set
};

constexpr float kMoatBox = 13.5f;      // the castle platform is a square of this half size, the moat lies around it

// Lays out the land for a seed. Calls noise::init(seed). Always succeeds: if no valid layout is found
// it falls back to the original hand-made one.
Plan makePlan(uint32_t seed, float sizeX, float sizeZ);
Plan classicPlan(uint32_t seed);

} // namespace worldgen
