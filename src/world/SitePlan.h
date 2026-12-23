#pragma once
// Adventuring sites by the rules: the dungeon under the abbey, the caves under their hill and every tower are
// rolled the way the rule book maps a site. A size (d6) says how many dice are dropped on the sheet (5, 8 or 12
// d10); where each die falls is a room and what it shows is what the room holds; the room with the highest
// roll holds the site's boss or its objective; a d6 gives the danger level and three d20 give the name.
// Everything here is in meters on the site's own sheet and knows nothing of voxels: WorldGen.cpp builds the
// rooms and passages, the game fills them (game/Sites.cpp).
#include <glm/glm.hpp>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace worldgen {

enum SiteKind : uint8_t { SK_DUNGEON = 0, SK_CAVE, SK_TOWER };                 // what stands there in this land
enum SiteType : uint8_t { ST_CAVE = 0, ST_TOMB, ST_TUNNELS, ST_RUINS };         // the rules' site type (d6: 1-2, 3, 4, 5-6)
enum SiteSize : uint8_t { SZ_SMALL = 0, SZ_MEDIUM, SZ_LARGE };                  // d6: 1-2, 3-5, 6 -> 5, 8, 12 rooms
enum SiteDanger : uint8_t { SD_UNSAFE = 1, SD_RISKY, SD_DEADLY };               // d6: 1-3, 4-5, 6 (== HD_ in WorldGen.h)
// What a room's d10 means: 1-2 empty, 3 trap, 4 minor hazard, 5 solo monster, 6 NPC, 7 monster mob,
// 8 major hazard, 9 treasure, 10 boss monster.
// What a keyed room of a mega dungeon is furnished as (its `look:` line); RL_NONE: by its kind, as rolled rooms are.
enum RoomLook : uint8_t { RL_NONE = 0, RL_THRONE, RL_VAULT, RL_TORTURE, RL_LAB, RL_CELLS, RL_CRYPT, RL_ALTAR, RL_STORE, RL_HALL, RL_ARENA, RL_FORGE, RL_COUNT };
enum RoomType : uint8_t { RT_EMPTY = 0, RT_TRAP, RT_MINOR, RT_SOLO, RT_NPC, RT_MOB, RT_MAJOR, RT_TREASURE, RT_BOSS, RT_COUNT };
RoomType roomTypeOf(int d10);
int roomsOf(int size);
const char* sizeName(int size);
const char* typeName(int type);
const char* dangerName(int danger);
const char* roomTypeName(int type);
// The detail a d6 picks on the table of a room type: column 0 or 1 (some tables have one column only: "" then).
// Rows that share a result (2-3 "Reckless") give the same index. detailIndex: 0..4 or 0..5 within that column.
const char* detailName(int roomType, int column, int d6);
int detailIndex(int roomType, int column, int d6);

struct SiteRoom {
    glm::vec2 c{0}, half{0};    // centre and half size on the sheet (a cave chamber: its radii)
    float height = 2.8f;        // floor to ceiling (a cave chamber: its vertical radius)
    float y = 0;                // floor (a cave chamber: its centre), relative to the first level
    int level = 1;              // 1 is the level the entrance is on; a tower's floors are 1, 2, 3 ... going up
    int floor = 0;              // tower floors: 1 the ground floor; 0 for everything dug into the ground
    int roll = 1;               // the d10
    RoomType type = RT_EMPTY;
    int a = 1, b = 1;           // the two d6 for the room's details
    bool objective = false;     // the highest roll of the site: the boss, or what the site is entered for
    float reach = 0;            // meters of passage from the entrance
    // A level of a mega dungeon (MegaDungeon.h): which level (from 1; 0: not one), the number of the keyed encounter
    // area the room is (0: a room the planner found), whether the area is anything but a clear rectangle of floor,
    // and up to four places in it where its creatures stand.
    int megaLevel = 0, key = 0; bool rough = false;
    int look = 0;                         // RoomLook
    // Where the stair (or gate) from above comes in, from the centre; 0: no such way. No link tells of it, so whoever
    // furnishes the room must be told here to keep that wall and the way from it clear.
    glm::vec2 wayIn{0};
    int stands = 0; glm::vec2 stand[4] = {};
};
// A passage between two rooms: a line from the centre of a to the centre of b, with at most one flight of steps.
struct SiteLink {
    int a = 0, b = 0;
    std::vector<glm::vec2> line;
    int stairSeg = -1;          // the stretch of the line the steps are on (-1: level passage)
    float stair0 = 0, stair1 = 0;   // meters from the start of that stretch: the top and the foot of the steps (a is the upper room)
};

struct SiteRect { glm::vec2 lo, hi; };
struct SiteSpec {
    SiteKind kind = SK_DUNGEON;
    bool cave = false;                       // round chambers and straight tunnels, not rooms and passages
    glm::vec2 lo{0}, hi{0};                  // the sheet
    glm::vec2 lo1{0}, hi1{0};                // where the rooms of the first level may lie (lo1 == hi1: anywhere on the sheet)
    glm::vec2 entry{0}, entryHalf{4.5f, 4.f};// the room the way in leads to (always room 0, or the first room below a tower)
    glm::vec2 wayIn{0};                      // SiteRoom::wayIn of that room
    float drop = 3.4f;                       // one level lies this far below the last
    float topHeight = 3.f;                   // rooms of the first level are no higher than this
    int towerFloors = 0;                     // this many of the dice fell on the tower: one room each, stacked
    glm::vec2 towerHalf{4.f, 4.f};           // half size of a tower floor
    std::vector<SiteRect> keepOut;           // nothing but the entrance room may touch these
    std::vector<glm::vec2> keepLine;         // caves: a polyline tunnels and chambers keep away from (the way in)
    std::function<bool(glm::vec2, float)> blocked;   // sheet position, radius: true if the land forbids digging here
    int size = -1, type = -1;                // fixed by the caller, or -1: rolled
    uint32_t nameMask = 0xFFFFFu;            // which first words of the name table fit (bit d20-1)
};

struct SiteLayout {
    std::string name;
    int size = SZ_SMALL, type = ST_RUINS, danger = SD_UNSAFE;
    std::vector<SiteRoom> rooms;
    std::vector<SiteLink> links;
    int boss = 0;                // index of the room with the highest roll
    int levels = 1;
    int attempt = -1;            // which try gave the layout; -1: none did (rooms is then empty)
    // The passages from room `from` to room `to`: indices of rooms on the way, both ends included.
    std::vector<int> path(int from, int to) const;
};

// Rolls a site. The same seed, id and spec always give the same site.
SiteLayout rollSite(uint32_t seed, uint32_t id, const SiteSpec& spec);
// The dice of an encounter area whose rooms were built before the dice were thrown (the castle, the mines under
// the mountain): the size (d6: 5, 8 or 12 d10), the danger (d6), and for every die its d10 and the two d6 for its
// details, with the highest die marked as the objective. Where each die lies is for the caller to say. The first
// die is the way in; as in rollSite it changes places with the last if it shows the highest roll.
struct AreaDice { int size = SZ_SMALL, danger = SD_UNSAFE, boss = 0; std::vector<SiteRoom> dice; };
AreaDice rollAreaDice(uint32_t seed, uint32_t id, int size = -1);
// Name masks: the first words of the name table that fit a kind of site.
uint32_t nameMaskFor(SiteKind kind);

// The name of an encounter area: three d20 on the site name table, the first rolled again until it shows a word
// that suits what stands there (a castle is a castle, a keep or a fortress, never a crypt). These names are what
// the game shows; they are rolled apart from a site's rooms so that naming never changes a layout.
// attempt > 0 gives another name for the same place, for when two places of a land would share one.
enum NameFor : uint8_t { NF_DUNGEON = 0, NF_CAVES, NF_WATCHTOWER, NF_KEEP, NF_SPIRE, NF_CASTLE, NF_MINES, NF_COUNT };
uint32_t nameMaskOf(int nameFor);
std::string rollName(uint32_t seed, uint32_t id, uint32_t mask, int attempt = 0);
// The first word of the table a d20 gives (1..20), for the tests.
const char* nameWord(int column, int d20);

}  // namespace worldgen
