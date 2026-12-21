#pragma once
// Mega dungeons (docs/MEGA_DUNGEONS.md): an encounter area made by hand, of several large levels, each a map on
// squared paper (GridMap.h), with numbered encounter areas that say who and what waits there. A mega dungeon is
// saved as a folder megadungeons/<name>/ holding mega.txt (everything the game reads), the pictures the levels
// were traced from and reference pictures for its look. When a world is made, the seed picks one of the saved
// mega dungeons and it is built under an area of the kind its theme asks for.
// The shape of the place (levels, encounter areas, their kinds) is built into the world; who lives in an area,
// its treasure and its text are read from the file each time the game starts, so they can be changed without
// building the world again.
#include "world/GridMap.h"

namespace worldgen {

struct MegaGroup { std::string creature; int count = 1; int x = -1, y = -1; int mood = 0; };  // mood: 0 hostile, 1 friendly, 2 wary ("2 automaton, friendly" is written "2 friendly automaton");     // x, y: the square it stands on (its letter on the map), -1: placed by the game
struct MegaWander { std::string creature; int dice = 0, sides = 0, add = 1; std::string note; };      // one line of the wandering table: dice d sides + add of a creature
// Something that happens in an encounter area while the hero is in it (docs/MEGA_DUNGEONS.md, "Room events").
// One `event:` line each: "gravity; every 2 rounds; DEX 15 or 3d6".
enum MegaEventKind : uint8_t { ME_GRAVITY = 0, ME_LIGHTNING, ME_CURSE, ME_DIM, ME_LOCK, ME_TRAP, ME_COUNT };
struct MegaEvent {
    int kind = ME_GRAVITY;
    int every = 1;                        // rounds of the rules (6 s) between two happenings
    bool repeats = false;                 // ME_TRAP: `every ...` was written, so it goes off again; without it a trap is sprung once
    int stat = -1, dc = 0;                // the save that wards it off (rpg::Ability; -1: none)
    int dice = 0, sides = 0;              // what it costs: damage, or experience when `xp`
    bool xp = false;
    bool untilLoot = false;               // it stops when the area's treasure has been taken
    float factor = 4.f;                   // ME_DIM: how many times as fast light burns
    std::string text;                     // shown when it happens, in place of the event's own words
};
const char* megaEventName(int kind);      // "gravity", "lightning", "curse", "dim", "lock", "trap"
// One event line; false with err when it names no known event.
bool parseMegaEvent(const std::string& line, MegaEvent& out, std::string& err);
struct MegaArea {
    int key = 0;                          // its number on the map
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // squares x0..x1-1, y0..y1-1
    int type = -1;                        // RoomType; -1: decided from what the area holds
    int look = 0;                         // RoomLook: what the room is furnished as
    std::string name, text;               // text: read to the player on first entering
    std::string notes, art;               // notes: events and rulings for whoever builds the room; art: how it should look. Neither is shown in the game.
    std::vector<MegaGroup> creatures;     // at most kMegaGroups kinds
    int gold = 0;
    std::vector<std::string> items;
    std::vector<MegaEvent> events;
};
constexpr int kMegaGroups = 4;
struct MegaLevel {
    std::string name, trace;              // trace: the picture the level was drawn over (the editor's, not the game's)
    GridMap grid; GridPlan plan;
    std::vector<MegaArea> areas;
};
struct MegaDungeon {
    bool fixed = false;                   // `fixed: yes`: this one is in every world, whatever the seed would pick
    std::string pen, cavePen;             // the pens the creator draws its maps with (docs/MEGA_DUNGEONS.md); the game ignores them
    std::string file, name, theme = "ruin", story;
    int kind = MK_DUNGEON;                // the kind of area it is built under
    int danger = 0;                       // SiteDanger; 0: rolled
    int table = -1;                       // SiteType of its encounter table; -1: by theme
    bool restRolled = true;               // rooms outside the encounter areas are filled by the dice (false: left empty)
    std::vector<MegaLevel> levels;
    std::vector<std::string> refs;        // reference pictures
    std::string art;                      // art direction for the whole place (not shown in the game)
    std::vector<MegaWander> wander;       // its own wandering monsters; empty: the table of its kind of site
    std::vector<std::pair<std::string, std::string>> standIns;      // a creature of the key the bestiary lacks, and the one that plays it
    std::string creatureFor(const std::string& name) const;         // the bestiary name behind a name of the key
    uint32_t shape = 0;                   // hash of everything that is built into the world
    const MegaArea* area(int level, int key) const;      // level from 1
};

// The themes: what a mega dungeon is, which decides the area it hangs under and its stonework.
const char* megaLookName(int look);     // the word of a look in mega.txt; "" for none
int megaThemeKind(const std::string& theme);            // MapKind, -1: not a theme
bool parseMega(const std::string& text, MegaDungeon& out, std::string& err);

// The saved mega dungeons: megadungeons/<name>/mega.txt and megadungeons/<name>.txt ($VX_MEGA names another folder),
// in name order. Those that cannot be read are reported once and left out.
const std::vector<MegaDungeon>& megaDungeons();
// "none": no mega dungeon; a name (or the start of one, or a folder's name): that one; "": the seed picks.
void setMegaChoice(const std::string& name);
// The mega dungeons of a world: every fixed one, then the one the seed picks among the others. A chosen one stands alone.
const std::vector<const MegaDungeon*>& megasFor(uint32_t seed);
const MegaDungeon* megaFor(uint32_t seed);              // the first of them
// A room's megaLevel holds which of the world's mega dungeons it belongs to and its level there.
constexpr int kMegaSlotMul = 100;
inline int megaSlotOf(int megaLevel) { return megaLevel / kMegaSlotMul; }
inline int megaLevelOf(int megaLevel) { return megaLevel % kMegaSlotMul; }
uint32_t megaHash(uint32_t seed);                       // 0: this world has none

}  // namespace worldgen
