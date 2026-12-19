#pragma once
// The overland rules: what the dice say about a hex of the open land, and how a settlement is rolled.
//
// Hexes. Every hex has a danger level (d6: 1 safe, 2-3 unsafe, 4-5 risky, 6 deadly). A second d6 is rolled for
// each hex: on a 1 the hex holds one point of interest, a d20 for what stands there and a d20 for what has become
// of it; a result of "Disaster!" asks a d8 on the cataclysm table. The kind of country is not rolled: it is read
// off the land when the map is made.
//
// Settlements. A d6 gives the kind (village, town, city, metropolis) and with it the dice that are dropped on the
// sheet: 3d4, 4d4, 6d6 or 8d8. Where each die falls lies a district, what it shows is the kind of district
// (1 slums ... 8 castle district); the district with the highest roll holds the seat of government. Each
// district has 1d4 points of interest, a d6 each on the table of its kind. A d6 gives the alignment of the whole
// settlement; a chaotic one is treated as risky country when random encounters are checked for. Its name is a d8
// on the settlement name table.
//
// Like SitePlan.h this knows nothing of voxels: WorldPlan.cpp finds the ground, WorldGen.cpp builds.
#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace worldgen {

// ---- hexes ----
// Rows of pointy-topped hexes, `across` meters from flat side to flat side; every second row is shifted by half a hex.
inline glm::vec2 hexCentreOf(int col, int row, float across) { return glm::vec2((col + ((row & 1) ? 0.5f : 0.f)) * across, row * across * 0.8660254f); }
void hexAtPoint(glm::vec2 p, float across, int& col, int& row);

// What stands at a point of interest (the d20: 1 small tower, 2 fortified keep, 3-4 natural landmark, 5 temple,
// 6 barrow mounds, 7-8 village, 9-10 town, 11 city/metropolis, 12 ravine, 13-14 monster nest, 15 hermit's abode,
// 16-17 cave formation, 18 ancient dolmens, 19 barbarian camp, 20 holy shrine).
enum PoiLocation : uint8_t { PL_NONE = 0, PL_TOWER, PL_KEEP, PL_LANDMARK, PL_TEMPLE, PL_BARROWS, PL_VILLAGE, PL_TOWN, PL_CITY, PL_RAVINE,
                             PL_NEST, PL_HERMIT, PL_CAVES, PL_DOLMENS, PL_CAMP, PL_SHRINE, PL_COUNT };
int poiLocationOf(int d20);
const char* poiLocationName(int location);
inline bool poiIsSettlement(int location) { return location == PL_VILLAGE || location == PL_TOWN || location == PL_CITY; }
// What has become of it (the d20; rows that share a result give the same index 0..14).
enum PoiDevelopment : uint8_t { PD_DISASTER = 0, PD_TOMB, PD_INVADER, PD_ORACLE, PD_DRAGON, PD_RUINS, PD_GUARDED, PD_SIEGE, PD_CULT, PD_WIZARDS,
                                 PD_KING, PD_SORCERER, PD_GUARDIAN, PD_TREASURE, PD_DOOR, PD_COUNT };
int poiDevelopmentOf(int d20);
const char* poiDevelopmentName(int development);
const char* cataclysmName(int d8);          // 1 volcano ... 8 magical disaster
// What a development means in play. Ruined: what stands there is broken and nobody keeps it. Dwellers: so many
// lairs stand there, whose creatures are rolled on the encounter table of the country as a lair's are.
bool developmentRuined(int development);
int developmentDwellers(int development);
int hexDangerOf(int d6);                    // 0 safe, 1 unsafe, 2 risky, 3 deadly (== HD_ in WorldGen.h)

struct HexRoll {
    int dangerD6 = 1, danger = 0;
    int poiD6 = 6;                          // 1: the hex holds a point of interest
    int locationD20 = 0, location = PL_NONE;
    int developmentD20 = 0, development = 0;
    int cataclysm = 0;                      // the d8, when the development is a disaster
    bool dropped = false;                   // the d20 showed a settlement and the map's settlements are set for themselves
    bool poi() const { return poiD6 == 1 && !dropped; }
};
// The dice of one hex. settlements: false leaves a hex whose d20 shows a village, a town or a city without a point
// of interest (a land's settlements are placed for themselves, a set number to a map).
HexRoll rollHex(uint32_t seed, int col, int row, bool settlements = false);
// The development alone, for a place that was set on the map and not rolled (a settlement, the first town).
void rollDevelopment(uint32_t seed, int col, int row, HexRoll& h);

// ---- settlements ----
enum SettleType : uint8_t { SE_VILLAGE = 0, SE_TOWN, SE_CITY, SE_METROPOLIS, SE_COUNT };      // d6: 1, 2-3, 4-5, 6
enum SettleDistrictType : uint8_t { DS_SLUMS = 1, DS_LOW, DS_ARTISAN, DS_MARKET, DS_HIGH, DS_TEMPLE, DS_UNIVERSITY, DS_CASTLE };
enum SettleAlignment : uint8_t { AL_LAWFUL = 0, AL_NEUTRAL, AL_CHAOTIC };                       // d6: 1-3, 4-5, 6
// What a point of interest of a district is built as.
enum SettleBuilding : uint8_t { SB_HOUSE = 0, SB_FLOPHOUSE, SB_TAVERN_POOR, SB_TAVERN, SB_TAVERN_RICH, SB_SAFEHOUSE, SB_SHOP_POOR, SB_SHOP, SB_SHOP_RICH,
                                SB_HOVEL, SB_GRAVEYARD, SB_SHEDS, SB_STOCKS, SB_TEMPLE, SB_FORTUNE, SB_EXOTIC, SB_APOTHECARY, SB_BLACKMARKET,
                                SB_GUILD, SB_MANOR, SB_WATCH, SB_TEMPLE_RUIN, SB_CHAPEL, SB_SHRINE, SB_TEMPLE_MAJOR, SB_HOLY, SB_LIBRARY, SB_LECTURE,
                                SB_WIZARD, SB_BATH, SB_GARRISON, SB_THEATER, SB_CASTLE, SB_COUNT };
const char* settleTypeName(int type);        // "VILLAGE", "TOWN", "CITY", "METROPOLIS"
int settleDice(int type);                    // 3, 4, 6, 8
int settleSides(int type);                   // 4, 4, 6, 8
const char* districtName(int district);      // 1..8
const char* alignmentName(int alignment);
int districtBuilding(int district, int d6);  // SettleBuilding
const char* buildingName(int building);
const char* settlementNameOf(int type, int d8);

struct SettleDistrict {
    glm::vec2 at{0};                         // where the die fell on the sheet, 0..1 along both sides
    int roll = 1;                            // the die: the kind of district
    int pois = 1;                            // 1d4
    int poi[4] = { 1, 1, 1, 1 };             // a d6 each on the district's table
    int cell = 0;                            // the block of the street grid it took: column + row * cols
    bool seat = false;                       // the highest roll: the seat of government
};
struct SettlePlan {
    std::string name;
    int type = SE_VILLAGE, typeD6 = 1, alignment = AL_LAWFUL, nameD8 = 1;
    int cols = 2, rows = 2;                  // the street grid the dice were laid out on
    int seat = 0;
    std::vector<SettleDistrict> districts;
    bool walled() const { return type != SE_VILLAGE; }
    // Meters: one block and the street beside it, and half the size of the whole along the two sides of its grid.
    static constexpr float kPitch = 27.f, kBlock = 22.f, kEdge = 3.5f;
    glm::vec2 half() const { return glm::vec2(cols * kPitch * 0.5f + kEdge, rows * kPitch * 0.5f + kEdge); }
    glm::vec2 blockCentre(int cell) const { return glm::vec2((cell % cols - (cols - 1) * 0.5f) * kPitch, (cell / cols - (rows - 1) * 0.5f) * kPitch); }
    // The street the gate stands on: the middle of the side for an even count of rows, else between the middle row and the next.
    float gateV() const { return (rows & 1) ? kPitch * 0.5f : 0.f; }
};
// Rolls a settlement. The same seed and id always give the same one. type >= 0 sets the kind (a map that marks a
// place as a village); attempt > 0 gives another name, for when two places of a land would share one.
SettlePlan rollSettlement(uint32_t seed, uint32_t id, int type = -1, int attempt = 0);

}  // namespace worldgen
