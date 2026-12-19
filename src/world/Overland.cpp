#include "world/Overland.h"
#include "core/Noise.h"
#include <algorithm>
#include <cmath>

using glm::vec2;

namespace worldgen {

namespace {

// ---- the tables (the rule book's; the game is for private play) ----
const char* kLocation[PL_COUNT] = { "", "SMALL TOWER", "FORTIFIED KEEP", "NATURAL LANDMARK", "TEMPLE", "BARROW MOUNDS", "VILLAGE", "TOWN", "CITY",
                                    "RAVINE", "MONSTER NEST", "HERMIT'S ABODE", "CAVE FORMATION", "ANCIENT DOLMENS", "BARBARIAN CAMP", "HOLY SHRINE" };
const uint8_t kLocationOf[20] = { PL_TOWER, PL_KEEP, PL_LANDMARK, PL_LANDMARK, PL_TEMPLE, PL_BARROWS, PL_VILLAGE, PL_VILLAGE, PL_TOWN, PL_TOWN,
                                  PL_CITY, PL_RAVINE, PL_NEST, PL_NEST, PL_HERMIT, PL_CAVES, PL_CAVES, PL_DOLMENS, PL_CAMP, PL_SHRINE };
const char* kDevelopment[PD_COUNT] = { "DISASTER", "OVER A LARGE TOMB", "BEING ATTACKED BY AN INVADER", "HOME TO AN ORACLE", "OVER A SLEEPING DRAGON",
                                       "ABANDONED AND IN RUINS", "GUARDED BY ITS CURRENT RESIDENTS", "UNDER SIEGE BY A WARBAND", "HOME TO A RELIGIOUS CULT",
                                       "WHERE A SECRET CIRCLE OF WIZARDS MEETS", "OCCUPIED BY A SELF-TITLED KING", "CONTROLLED BY A MALEVOLENT SORCERER",
                                       "PROTECTED BY AN AGE-OLD GUARDIAN", "HIDING A GREAT TREASURE", "WITH A DOOR TO ANOTHER PLANE" };
const uint8_t kDevelopmentOf[20] = { PD_DISASTER, PD_TOMB, PD_INVADER, PD_INVADER, PD_ORACLE, PD_DRAGON, PD_RUINS, PD_RUINS, PD_GUARDED, PD_GUARDED,
                                     PD_SIEGE, PD_CULT, PD_WIZARDS, PD_WIZARDS, PD_KING, PD_SORCERER, PD_SORCERER, PD_GUARDIAN, PD_TREASURE, PD_DOOR };
const char* kCataclysm[8] = { "VOLCANO", "FIRE", "EARTHQUAKE", "STORM", "FLOOD", "WAR", "PESTILENCE", "MAGICAL DISASTER" };

const char* kSettleType[SE_COUNT] = { "VILLAGE", "TOWN", "CITY", "METROPOLIS" };
const char* kDistrict[9] = { "", "SLUMS", "LOW DISTRICT", "ARTISAN DISTRICT", "MARKET", "HIGH DISTRICT", "TEMPLE DISTRICT", "UNIVERSITY DISTRICT", "CASTLE DISTRICT" };
const char* kAlignment[3] = { "LAWFUL", "NEUTRAL", "CHAOTIC" };
// A district's points of interest, by the face of the d6.
const uint8_t kDistrictPoi[9][6] = {
    { SB_HOUSE, SB_HOUSE, SB_HOUSE, SB_HOUSE, SB_HOUSE, SB_HOUSE },
    { SB_FLOPHOUSE, SB_TAVERN_POOR, SB_TAVERN_POOR, SB_SAFEHOUSE, SB_SHOP_POOR, SB_HOVEL },                 // slums
    { SB_GRAVEYARD, SB_TAVERN_POOR, SB_TAVERN_POOR, SB_SHOP_POOR, SB_SHOP, SB_SHEDS },                      // low district
    { SB_STOCKS, SB_TEMPLE, SB_TEMPLE, SB_TAVERN, SB_TAVERN, SB_SHOP_RICH },                                // artisan district
    { SB_FORTUNE, SB_EXOTIC, SB_EXOTIC, SB_EXOTIC, SB_APOTHECARY, SB_BLACKMARKET },                         // market
    { SB_GUILD, SB_TAVERN_RICH, SB_TAVERN_RICH, SB_MANOR, SB_SHOP_RICH, SB_WATCH },                         // high district
    { SB_TEMPLE_RUIN, SB_CHAPEL, SB_CHAPEL, SB_SHRINE, SB_TEMPLE_MAJOR, SB_HOLY },                          // temple district
    { SB_LIBRARY, SB_LECTURE, SB_LECTURE, SB_TAVERN, SB_TAVERN, SB_WIZARD },                                // university district
    { SB_BATH, SB_GARRISON, SB_GARRISON, SB_THEATER, SB_THEATER, SB_CASTLE },                               // castle district
};
const char* kBuilding[SB_COUNT] = { "HOUSE", "SEEDY FLOPHOUSE", "POOR TAVERN", "STANDARD TAVERN", "WEALTHY TAVERN", "CRIMINAL SAFEHOUSE", "POOR SHOP",
                                    "STANDARD SHOP", "WEALTHY SHOP", "WITCH'S HOVEL", "GRAVEYARD", "WAREHOUSES AND SHEDS", "STOCKS AND PILLORIES",
                                    "MODEST TEMPLE", "FORTUNE TELLER", "RARE AND EXOTIC GOODS", "APOTHECARY", "ILLICIT BLACK MARKET", "GUILDHOUSE",
                                    "MANOR HOUSE", "CITY WATCH OUTPOST", "RUINED TEMPLE", "MINOR DEITY'S CHAPEL", "FORBIDDEN SHRINE", "MAJOR GOD'S TEMPLE",
                                    "REVERED HOLY SITE", "LIBRARY", "LECTURE HALL", "WIZARD'S TOWER", "ROYAL BATHHOUSE", "CITY WATCH'S GARRISON",
                                    "THEATER", "ROYAL CASTLE" };
// The settlement name table: a d8 in the column of a village, a town, or a city or metropolis.
const char* kSettleName[3][8] = {
    { "BRUGA'S HOLD", "LASTWATCH", "DARKWATER", "OSTLIN", "TREEFALL", "VORN", "HILLSHIRE", "NIGHTHAVEN" },
    { "FAIRHOLLOW", "IVAN'S KEEP", "GALINA", "BRIGHTLANTERN", "CORVIN'S CREST", "IRONBRIDGE", "SKALVIN", "TORESK" },
    { "DORAINE", "MERIDIA", "KING'S GATE", "MYRKHOS", "RULARN", "ORDOS", "THANE", "RAHGBAT" },
};

struct Dice {
    uint32_t s;
    explicit Dice(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) { next(); next(); }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    int die(int n) { return 1 + (int)(next() % (uint32_t)n); }
    float f() { return (next() >> 8) * (1.f / 16777216.f); }
};
uint32_t mix(uint32_t h) { h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16; return h; }

}  // namespace

void hexAtPoint(vec2 p, float A, int& col, int& row) {
    int r0 = (int)std::floor(p.y / (A * 0.8660254f) + 0.5f); float bd = 1e30f;
    col = row = 0;
    for (int r = r0 - 1; r <= r0 + 1; ++r) {
        int c0 = (int)std::floor(p.x / A - ((r & 1) ? 0.5f : 0.f) + 0.5f);
        for (int c = c0 - 1; c <= c0 + 1; ++c) {
            vec2 d = hexCentreOf(c, r, A) - p; float dd = d.x * d.x + d.y * d.y;
            if (dd < bd) { bd = dd; col = c; row = r; }
        }
    }
}

int poiLocationOf(int d20) { return kLocationOf[glm::clamp(d20, 1, 20) - 1]; }
const char* poiLocationName(int l) { return kLocation[l < 0 || l >= PL_COUNT ? 0 : l]; }
int poiDevelopmentOf(int d20) { return kDevelopmentOf[glm::clamp(d20, 1, 20) - 1]; }
const char* poiDevelopmentName(int d) { return kDevelopment[d < 0 || d >= PD_COUNT ? 0 : d]; }
const char* cataclysmName(int d8) { return d8 < 1 || d8 > 8 ? "" : kCataclysm[d8 - 1]; }
bool developmentRuined(int d) { return d == PD_DISASTER || d == PD_RUINS; }
int developmentDwellers(int d) {
    switch (d) {
        case PD_SIEGE: return 3;
        case PD_INVADER: case PD_GUARDED: case PD_CULT: case PD_KING: return 2;
        case PD_TOMB: case PD_SORCERER: case PD_GUARDIAN: return 1;
        default: return 0;
    }
}
int hexDangerOf(int d6) { return d6 <= 1 ? 0 : (d6 <= 3 ? 1 : (d6 <= 5 ? 2 : 3)); }

void rollDevelopment(uint32_t seed, int col, int row, HexRoll& h) {
    Dice d(mix(noise::hash3i(col, row, (int)seed, 0xDE7E10u)));
    h.developmentD20 = d.die(20);
    h.development = poiDevelopmentOf(h.developmentD20);
    h.cataclysm = h.development == PD_DISASTER ? d.die(8) : 0;
}

HexRoll rollHex(uint32_t seed, int col, int row, bool settlements) {
    HexRoll h;
    h.dangerD6 = 1 + (int)(noise::hash3i(col, row, (int)seed, 0xD6u) % 6u);      // as the hexes have always been rolled
    h.danger = hexDangerOf(h.dangerD6);
    Dice d(mix(noise::hash3i(col, row, (int)seed, 0x901E7u)));
    h.poiD6 = d.die(6);
    if (h.poiD6 != 1) return h;
    h.locationD20 = d.die(20);
    h.location = poiLocationOf(h.locationD20);
    if (!settlements && poiIsSettlement(h.location)) { h.dropped = true; return h; }
    rollDevelopment(seed, col, row, h);
    return h;
}

const char* settleTypeName(int t) { return kSettleType[t < 0 || t >= SE_COUNT ? 0 : t]; }
int settleDice(int t) { static const int n[SE_COUNT] = { 3, 4, 6, 8 }; return n[t < 0 || t >= SE_COUNT ? 0 : t]; }
int settleSides(int t) { static const int n[SE_COUNT] = { 4, 4, 6, 8 }; return n[t < 0 || t >= SE_COUNT ? 0 : t]; }
const char* districtName(int d) { return kDistrict[d < 1 || d > 8 ? 0 : d]; }
const char* alignmentName(int a) { return kAlignment[a < 0 || a > 2 ? 0 : a]; }
int districtBuilding(int district, int d6) { return kDistrictPoi[district < 1 || district > 8 ? 0 : district][glm::clamp(d6, 1, 6) - 1]; }
const char* buildingName(int b) { return kBuilding[b < 0 || b >= SB_COUNT ? 0 : b]; }
const char* settlementNameOf(int type, int d8) { return kSettleName[type <= SE_VILLAGE ? 0 : (type == SE_TOWN ? 1 : 2)][glm::clamp(d8, 1, 8) - 1]; }

SettlePlan rollSettlement(uint32_t seed, uint32_t id, int type, int attempt) {
    SettlePlan s;
    Dice d(mix(seed * 0x9E3779B1u + id * 0x85EBCA77u + 0x5E771Eu));
    s.typeD6 = d.die(6);
    s.type = s.typeD6 == 1 ? SE_VILLAGE : (s.typeD6 <= 3 ? SE_TOWN : (s.typeD6 <= 5 ? SE_CITY : SE_METROPOLIS));
    if (type >= 0 && type < SE_COUNT) s.type = type;
    { int a = d.die(6); s.alignment = a <= 3 ? AL_LAWFUL : (a <= 5 ? AL_NEUTRAL : AL_CHAOTIC); }
    const int N = settleDice(s.type), sides = settleSides(s.type);
    s.cols = N <= 4 ? 2 : 3; s.rows = N <= 6 ? 2 : 3;
    s.districts.resize((size_t)N);
    // the dice fall on the sheet: each is a district where it lies
    for (SettleDistrict& q : s.districts) {
        q.at = vec2(d.f(), d.f());
        q.roll = d.die(sides);
        q.pois = d.die(4);
        for (int& p : q.poi) p = d.die(6);
    }
    // the seat of government: the highest roll (of equal rolls the later die)
    s.seat = 0;
    for (int i = 1; i < N; ++i) if (s.districts[(size_t)i].roll >= s.districts[(size_t)s.seat].roll) s.seat = i;
    s.districts[(size_t)s.seat].seat = true;
    // Rough lines between the dice make the main streets: here each die takes the nearest block of a street grid
    // that is still free, so the districts lie as the dice fell.
    std::vector<char> taken((size_t)(s.cols * s.rows), 0);
    for (SettleDistrict& q : s.districts) {
        int best = -1; float bd = 1e9f;
        for (int c = 0; c < s.cols * s.rows; ++c) {
            if (taken[(size_t)c]) continue;
            vec2 ctr((c % s.cols + 0.5f) / s.cols, (c / s.cols + 0.5f) / s.rows);
            float dd = glm::length(ctr - q.at);
            if (dd < bd) { bd = dd; best = c; }
        }
        q.cell = best; taken[(size_t)best] = 1;
    }
    // the name: a d8 in the column of its kind
    Dice n(mix(seed * 0x9E3779B1u + id * 0xC2B2AE35u + (uint32_t)attempt * 0x27D4EB2Fu + 0x53E77u));
    s.nameD8 = n.die(8);
    s.name = settlementNameOf(s.type, s.nameD8);
    return s;
}

}  // namespace worldgen
