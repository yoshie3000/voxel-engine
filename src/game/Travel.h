#pragma once
// Travel over open land by the rules: the land is divided into hexes, each a kind of country with a danger
// level; while the hero is abroad a check for a random encounter falls due every few hours (how often depends
// on the danger), and a d6 that shows 1 brings one. What is met comes from the d100 table of that country,
// then how far off it is, what it is doing and how it takes to the hero are rolled as the rules say.
// Like Stats.h and Bestiary.h this knows nothing about rendering or the world.
#include "game/Bestiary.h"

namespace rpg {

enum Terrain : uint8_t { TE_GRASSLAND = 0, TE_FOREST, TE_SWAMP, TE_RIVER, TE_MOUNTAIN, TE_COUNT };     // == HT_ in WorldGen.h
enum Danger : uint8_t { DG_SAFE = 0, DG_UNSAFE, DG_RISKY, DG_DEADLY };                                   // == HD_ in WorldGen.h
const char* terrainName(int terrain);
const char* dangerName(int danger);

// Crossing a hex on foot takes 4 hours.
constexpr float kHoursPerHex = 4.f;
// Hours between checks for a random encounter: unsafe 3, risky 2, deadly 1. Safe country is never checked.
int checkHours(int danger);
// The check itself: 1 on a d6.
inline bool encounterCheck(Rng& d) { return d.die(6) == 1; }

// A rest: a ration and eight hours of sleep. Where the land is dangerous the sleeper is checked for a random
// encounter as a traveller is, every three, two or one hours. An interruption asks a Constitution check against
// kRestDC: passed, the hero may lie down again and sleep the hours that are left; failed, the ration is gone
// and the rest gives nothing.
constexpr int kRestDC = 12;
struct Rest {
    float left = 0;                  // hours of sleep still owed (0: no rest under way)
    float sinceCheck = 0;            // hours slept since the last check
    void begin(float hours) { left = hours; sinceCheck = 0; }
    bool under() const { return left > 0; }
    // Sleeps up to `hours` in country checked every `every` hours (0: safe). Stops at a check that brings an
    // encounter and returns true; slept gets the hours that did pass.
    bool sleep(float hours, int every, Rng& d, float& slept);
    void spoil() { left = 0; sinceCheck = 0; }
};

enum Distance : uint8_t { DI_CLOSE = 0, DI_NEAR, DI_FAR };               // d6: 1 close, 2-4 near, 5-6 far
enum Activity : uint8_t { AC_HUNTING = 0, AC_EATING, AC_NESTING, AC_SOCIAL, AC_GUARDING, AC_SLEEPING };   // 2d6
enum Attitude : uint8_t { AT_HOSTILE = 0, AT_SUSPICIOUS, AT_NEUTRAL, AT_CURIOUS, AT_FRIENDLY };           // 2d6 + CHA
int rollDistance(Rng& d);
int rollActivity(Rng& d);
int rollAttitude(Rng& d, int chaMod, bool alwaysHostile);
const char* activityName(int a);
const char* attitudeName(int a);

// One party of a random encounter: a creature of the bestiary and how many.
struct Band { int creature = -1, count = 0; };
struct Encounter {
    Band band[4]; int bands = 0;
    int roll = 0;                    // the d100 that chose it (the first, when two were combined)
    int distance = DI_NEAR, activity = AC_HUNTING, attitude = AT_HOSTILE;
    bool treasure = true;            // half of all random encounters carry none
};
// Rolls on the table of a kind of country. Lines of the tables that call for something the game cannot show
// (a creature above level 3, a storm, a landmark) are rolled again; false if nothing came of it.
bool rollEncounter(int terrain, Rng& d, int chaMod, Encounter& out);

// The table of a biome (BI_ in WorldGen.h: 1 plains, 2 forest, 3 mountains, 4 swamp). By a river, a lake or the
// sea the river and coast table is used half the time.
int biomeTerrain(int biome);
int biomeTable(int biome, bool waterside, Rng& d);
// Residents: one roll on a table (0..TE_COUNT-1 a kind of country, TE_COUNT + SI_ a kind of site) for those who
// live at a place rather than wander into it. Gives the parties of the line (up to two) with their numbers rolled.
// Lines the game cannot show are rolled again, and so is 98-99; false if nothing came of it.
bool rollResidents(int table, Rng& d, Band out[2], int& bands, int& roll);
// True if a creature stands on any line of the table.
bool onTable(int table, int creature);

// Inside a dungeon, a cave or a tower the same check is made by crawling rounds instead of hours: every third
// round where the site is unsafe, every second where it is risky, every round where it is deadly. A round of
// exploring lasts kCrawlRound seconds here (the rules count a round as one turn of everyone at the table).
// What wanders in comes from the d100 table of the kind of site.
enum SiteTable : uint8_t { SI_CAVE = 0, SI_TOMB, SI_TUNNELS, SI_RUINS, SI_COUNT };                       // == ST_ in SitePlan.h
constexpr float kCrawlRound = 20.f;
inline int crawlRounds(int danger) { return checkHours(danger); }
bool rollSiteEncounter(int siteType, Rng& d, int chaMod, Encounter& out);
// A trap by the danger of its site: the check to avoid it and its damage dice (1d6, 2d8, 3d10).
struct TrapRule { int dc, dice, sides; };
TrapRule trapRule(int danger, bool deadly);

// For the checks in tests/stats_test.cpp. Tables TE_COUNT and up are the site tables (TE_COUNT + SI_).
int tableLines(int terrain);
bool tableLine(int terrain, int i, int& lo, int& hi, const char*& a, const char*& b);

}  // namespace rpg
