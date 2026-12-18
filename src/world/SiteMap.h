#pragma once
// Dungeons from maps drawn by hand (docs/DUNGEON_MAPS.md): text files in the maps folder, one grid per level,
// read into the SiteLayout a rolled site has.
#include "world/GridMap.h"
#include "world/SitePlan.h"

namespace worldgen {

struct UserMapInfo { int dungeon = 0; std::string name; };
// Reads a map. spec gives the ground the dungeon may use and where its entrance room must stand; the seed rolls
// what the map leaves open (the contents of rooms the legend does not name, the danger, the name).
// Returns false and says why in err if the map cannot be built.
bool parseSiteMap(const std::string& text, const SiteSpec& spec, uint32_t seed, SiteLayout& out, std::string& err, UserMapInfo* info = nullptr);

struct UserMap {
    std::string file, text, name; int dungeon = 1;         // dungeon: the number of the area of its kind it stands in for (1, 2, ...)
    int kind = MK_DUNGEON;
    bool isGrid = false; GridMap grid; GridPlan plan;      // a map on squared paper: a picture, or the map creator's text
};
// The .txt files and the pictures (.png, .jpg) of the maps folder ($VX_MAPS, or maps/ beside the game, or ../maps), in name order. A map's
// "dungeon: n" line says which of the land's dungeons it is used for; without it the maps fill them in order.
const std::vector<UserMap>& userMaps();
const UserMap* userMapFor(int dungeon);      // dungeon: 1, 2, 3 ...
const UserMap* userMapFor(int kind, int number);     // the map for the n-th cave system, tower, mine ... (1, 2, ...); the castle is 1
uint32_t userMapsHash();                     // 0 without maps: part of the name of the world's folder

}  // namespace worldgen
