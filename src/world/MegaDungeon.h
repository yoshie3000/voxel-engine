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

struct MegaGroup { std::string creature; int count = 1; int x = -1, y = -1; };     // x, y: the square it stands on (its letter on the map), -1: placed by the game
struct MegaWander { std::string creature; int dice = 0, sides = 0, add = 1; std::string note; };      // one line of the wandering table: dice d sides + add of a creature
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
};
constexpr int kMegaGroups = 4;
struct MegaLevel {
    std::string name, trace;              // trace: the picture the level was drawn over (the editor's, not the game's)
    GridMap grid; GridPlan plan;
    std::vector<MegaArea> areas;
};
struct MegaDungeon {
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
const MegaDungeon* megaFor(uint32_t seed);
uint32_t megaHash(uint32_t seed);                       // 0: this world has none

}  // namespace worldgen
