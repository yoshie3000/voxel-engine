// Adventuring sites, game side: the dungeon, the caves and the towers are rolled by the rules (world/SitePlan.h)
// and built by the generator; here their rooms are filled. What a room's die showed decides what waits in it:
// nothing, a trap, a hazard, a lone monster, someone to meet, a mob, treasure, or the site's boss. While the
// hero is inside a site the crawl is counted in rounds, and wandering monsters are checked for as the site's
// danger level asks, from the d100 table of its kind (Travel.cpp).
#include "audio/Audio.h"
#include "game/Game.h"
#include "game/GameUtil.h"
#include "game/Travel.h"
#include "core/Noise.h"
#include "world/Materials.h"
#include "world/SitePlan.h"
#include "world/MegaDungeon.h"
#include <cctype>
#include <cstdio>

using namespace glm;
using namespace gameutil;
using worldgen::RT_BOSS; using worldgen::RT_EMPTY; using worldgen::RT_MAJOR; using worldgen::RT_MINOR; using worldgen::RT_MOB;
using worldgen::RT_NPC; using worldgen::RT_SOLO; using worldgen::RT_TRAP; using worldgen::RT_TREASURE;

namespace {
bool inWater(const VoxelWorld& w, vec3 p) { ivec3 v = ivec3(floor(p * VOXELS_PER_METER)); return matWater(w.get(v.x, v.y, v.z)); }
int roomDetail(const RoomInfo& r, int column) { return worldgen::detailIndex(r.type, column, column ? r.b : r.a); }
bool hasPit(const RoomInfo& r) { return !(r.flags & RF_FLOOR) && r.featureHalf.x > 0.f && (r.type == RT_MINOR || r.type == RT_MAJOR); }
// A creature of the bestiary that fits, tried over a few hashes: the first that passes the test, else the first found.
template <class F> int pickWhere(int tier, const EncounterSpot& es, float far, uint32_t h, int& count, F&& fits) {
    int first = -1, firstCount = 0;
    for (uint32_t k = 0; k < 24; ++k) {
        int n = 0;
        int id = rpg::pickEncounter(tier, es.site, es.flags & ~ES_ROOM, far, h + k * 0x9E3779B9u, n);
        if (id < 0) continue;
        if (first < 0) { first = id; firstCount = n; }
        if (fits(rpg::creature(id))) { count = n; return id; }
    }
    count = firstCount;
    return first;
}
int firstKnown(std::initializer_list<const char*> names, uint32_t h) {
    std::vector<int> ids;
    for (const char* n : names) { int id = rpg::creatureByName(n); if (id >= 0) ids.push_back(id); }
    return ids.empty() ? -1 : ids[h % ids.size()];
}
}  // namespace

const worldgen::MegaArea* Game::megaArea(const RoomInfo& r) {
    if (r.megaKey <= 0) return nullptr;
    const worldgen::MegaDungeon* md = megaOf(r.megaLevel);
    return md ? md->area(worldgen::megaLevelOf(r.megaLevel), r.megaKey) : nullptr;
}
const worldgen::MegaDungeon* Game::megaOf(int megaLevel) {
    if (megaLevel <= 0) return nullptr;
    const auto& picks = worldgen::megasFor(opt.seed);
    const int slot = worldgen::megaSlotOf(megaLevel);
    return slot < (int)picks.size() ? picks[(size_t)slot] : nullptr;
}
void Game::showStory(const std::string& head, const std::string& text) {
    storyText = head;
    if (!text.empty()) { if (!storyText.empty()) storyText += "\n"; storyText += text; }
    for (char& c : storyText) c = (char)std::toupper((unsigned char)c);
    storyLife = storyT = 3.5f + 0.055f * (float)storyText.size();
    if (getenv("VX_SHOTS") && storyShots < 40) { ++storyShots; storyShotT = 1.2f; }      // test hook: a picture of the panel
}
void Game::drawStory(int fbW, int fbH, float s) {
    if (storyT <= 0 || storyText.empty()) return;
    const float ts = s * 1.5f, maxW = fbW * 0.56f, lineH = 11.f * ts;
    std::vector<std::string> lines;
    {   // the head on a line of its own, the text wrapped at words
        size_t at = 0;
        while (at <= storyText.size()) {
            size_t nl = storyText.find('\n', at); if (nl == std::string::npos) nl = storyText.size();
            std::string para = storyText.substr(at, nl - at), line;
            size_t w0 = 0;
            while (w0 < para.size()) {
                size_t w1 = para.find(' ', w0); if (w1 == std::string::npos) w1 = para.size();
                const std::string word = para.substr(w0, w1 - w0);
                if (!line.empty() && Renderer::textWidth(line + " " + word, ts) > maxW) { lines.push_back(line); line.clear(); }
                line += (line.empty() ? "" : " ") + word;
                w0 = w1 + 1;
            }
            if (!line.empty()) lines.push_back(line);
            at = nl + 1;
        }
    }
    if (lines.empty()) return;
    const float a = clamp(std::min((storyLife - storyT) / 0.4f, storyT / 0.8f), 0.f, 1.f);
    float widest = 0; for (const std::string& l : lines) widest = std::max(widest, Renderer::textWidth(l, ts));
    const float h = lineH * (float)lines.size() + 10.f * ts, w = widest + 16.f * ts, x = (fbW - w) * 0.5f, y = fbH * 0.74f - h;
    r->hudRect(x, y, w, h, vec4(0.04f, 0.035f, 0.03f, 0.78f * a));
    r->hudRect(x, y, w, 1.5f * s, vec4(0.75f, 0.6f, 0.3f, 0.9f * a)); r->hudRect(x, y + h - 1.5f * s, w, 1.5f * s, vec4(0.75f, 0.6f, 0.3f, 0.9f * a));
    for (size_t i = 0; i < lines.size(); ++i)
        r->hudText(x + 8.f * ts, y + 5.f * ts + lineH * (float)i, ts, lines[i], i == 0 ? vec4(1.f, 0.85f, 0.45f, a) : vec4(0.93f, 0.9f, 0.82f, a));
}

void Game::initSites() {
    spotRoom.assign(info->encounters.size(), -1);
    for (size_t i = 0; i < info->rooms.size(); ++i) {
        const RoomInfo& r = info->rooms[i];
        if (r.megaKey > 0) for (int j = 1; j < kMegaSpots; ++j) if (r.spot + j < (int)spotRoom.size()) spotRoom[(size_t)(r.spot + j)] = (int)i;
        if (r.spot >= 0 && r.spot < (int)spotRoom.size()) spotRoom[(size_t)r.spot] = (int)i;
        if (r.spot2 >= 0 && r.spot2 < (int)spotRoom.size()) spotRoom[(size_t)r.spot2] = (int)i;
    }
    roomStates.assign(info->rooms.size(), RoomState());
    siteNow = roomNow = -1;
}

// Who lives in a room: a creature id and how many, or -1 for a room that holds none. The same seed and room
// give the same answer every time.
int Game::roomCreature(int spot, uint32_t h, int& count) {
    count = 0;
    if (spot < 0 || spot >= (int)spotRoom.size() || spotRoom[(size_t)spot] < 0) return -1;
    const RoomInfo& rm = info->rooms[(size_t)spotRoom[(size_t)spot]];
    const SiteInfo& si = info->sites[rm.site];
    const EncounterSpot& es = info->encounters[(size_t)spot];
    const float far = distance(es.pos, info->spawn);
    if (const worldgen::MegaArea* key = megaArea(rm)) {            // a keyed area of the mega dungeon: who its key names, one kind a spot
        const int g = spot - rm.spot;
        if (g < 0 || g >= (int)key->creatures.size()) return -1;
        const int id = rpg::creatureByName(megaOf(rm.megaLevel)->creatureFor(key->creatures[(size_t)g].creature).c_str());
        if (id < 0) { printf("[mega] area %d of level %d: the bestiary has no creature called %s\n", rm.megaKey, worldgen::megaLevelOf(rm.megaLevel), key->creatures[(size_t)g].creature.c_str()); return -1; }
        count = key->creatures[(size_t)g].count;
        return id;
    }
    if (rm.megaKey > 0 && spot != rm.spot) return -1;              // the key is gone: the area is filled as a rolled room
    const bool second = spot == rm.spot2;
    const int a = roomDetail(rm, 0), b = roomDetail(rm, 1);
    auto walker = [](const rpg::Creature& c) { return !(c.traits & (rpg::TR_ROOTED | rpg::TR_AQUATIC)) && c.body != rpg::B_FISH; };
    // The room's creatures are rolled on the encounter table of the site (cave, tomb, deep tunnels, ruins; a
    // tower's floors above ground now and then on that of the country around it). Where the table holds nobody
    // who fits the room's details, the bestiary's choice for that depth stands in.
    if (!areasReady) initAreas();
    int own, around; spotTables(spot, own, around);
    auto pick = [&](int tier, const std::function<bool(const rpg::Creature&)>& fits) {
        int n = 0;
        int id = rollResident(own, around, tier, h, n, fits);
        if (id >= 0) { count = n; return id; }
        return pickWhere(tier, es, far, h, count, fits);
    };
    switch (rm.type) {
    case RT_SOLO: {
        int id = pick(rm.tier + (a == 1 ? 1 : 0), [&](const rpg::Creature& c) {
            if (b == 2) return c.trick == rpg::K_BOLT || c.trick == rpg::K_FIREBLAST || c.trick == rpg::K_DARKNESS || c.trick == rpg::K_MEND;   // spellcaster
            if (b == 0) return (c.traits & rpg::TR_AMBUSH) != 0 || c.trick == rpg::K_VANISH || walker(c);                                         // ambusher
            return walker(c);
        });
        count = 1;
        return id;
    }
    case RT_MOB: {
        int id = pick(rm.tier, [&](const rpg::Creature& c) {
            if (c.group < 2) return false;
            if (b == 3) return (c.traits & rpg::TR_SMALL) != 0 || c.body == rpg::B_CRAWLER || c.body == rpg::B_SWARM;      // vermin
            if (b == 4 || a == 4) return c.body == rpg::B_BIPED;                                                           // warriors, organized
            if (b == 2 || a == 2) return c.trick != rpg::K_NONE;                                                           // tricksters, magical
            return true;
        });
        count = clamp(count + 1, 3, (es.flags & ES_LARGE) ? 6 : 5);
        return id;
    }
    case RT_BOSS: {
        if (second) {                                             // the boss's guard
            int id = pick(rm.tier, [&](const rpg::Creature& c) { return c.group >= 2 && walker(c); });
            count = a == 2 ? clamp(count + 1, 3, 5) : 2;
            return id;
        }
        // the strongest of a dungeon or a cave is the troll the land has always had (spawnAll)
        if (a == 0 && (si.kind == ES_DUNGEON || si.kind == ES_CAVE)) return -1;
        int id = pick(rm.tier + 1, [&](const rpg::Creature& c) {
            if (!walker(c) || c.foe.level < 2) return false;
            if (a == 3) return c.trick == rpg::K_BOLT || c.trick == rpg::K_FIREBLAST || c.trick == rpg::K_DARKNESS;         // sorcerer
            if (a == 1) return c.trick == rpg::K_MEND || c.foe.undead || c.body == rpg::B_BIPED;                           // religious leader
            return c.foe.level >= 3;
        });
        if (a == 1) { int lead = firstKnown({ "CULTIST", "ACOLYTE" }, h); if (lead >= 0 && rm.tier <= 2) id = lead; }
        count = 1;
        return id;
    }
    case RT_NPC: {
        if (a == 3) { count = 2 + (int)(h >> 7 & 1u); return firstKnown({ "BANDIT", "THIEF", "SOLDIER" }, h >> 3); }       // rival crawlers
        count = 1;
        return firstKnown({ "PEASANT", "ACOLYTE", "THIEF", "SOLDIER", "ELF" }, h >> 3);
    }
    case RT_TREASURE:
        if (a != 1) return -1;                                    // guarded by a monster
        count = 1;
        { int id = pick(rm.tier, walker); count = 1; return id; }
    default: return -1;                                           // empty rooms, traps and hazards hold no one
    }
}

// What the room's details make of a creature that has just been put into it. k: which of the room's creatures.
void Game::dressRoomActor(Actor& a, int spot, int k) {
    if (spot < 0 || spot >= (int)spotRoom.size() || spotRoom[(size_t)spot] < 0) return;
    const RoomInfo& rm = info->rooms[(size_t)spotRoom[(size_t)spot]];
    if (const worldgen::MegaArea* key = megaArea(rm)) {            // a keyed area: its key says how each group takes to the hero, the dice have no say
        const int g = spot - rm.spot;
        if (g >= 0 && g < (int)key->creatures.size()) {
            const int mood = key->creatures[(size_t)g].mood;
            a.mood = mood == 1 ? rpg::DS_FRIENDLY : (mood == 2 ? rpg::DS_NEUTRAL : std::max<uint8_t>(a.mood, rpg::DS_HOSTILE));
            if (mood == 1) a.noTreasure = true;
        }
    }
    const int da = roomDetail(rm, 0), db = roomDetail(rm, 1);
    const uint32_t h = noise::hash3i(spot, (int)opt.seed, 77, 4409u);
    if (megaArea(rm)) { if (rm.type == RT_BOSS && spot == rm.spot && k == 0) { a.hp *= 2.f; a.size = 1.25f; a.notice = 1.4f; } return; }     // a keyed area: its creatures are as the key names them
    switch (rm.type) {
    case RT_SOLO:
        if (da == 0 || db == 0) a.notice = 0.45f;                                 // sneaky, an ambusher: it lets the hero come close
        if (da == 1 || db == 1) { a.hp *= 1.5f; a.size = 1.15f; }                 // mighty, a brute
        if (da == 3) { a.hp *= 1.25f; a.size = 1.22f; }                           // mutated
        break;
    case RT_MOB:
        if (da == 0) a.notice = 0.5f;                                             // stealthy
        if (da == 1) a.notice = 1.5f;                                             // reckless
        break;
    case RT_BOSS:
        if (spot == rm.spot && k == 0) { a.hp *= 2.f; a.size = 1.25f; a.notice = 1.4f; }
        a.mood = std::max<uint8_t>(a.mood, rpg::DS_HOSTILE);                      // a master and its guard suffer no visitors
        break;
    case RT_TREASURE: a.mood = std::max<uint8_t>(a.mood, rpg::DS_HOSTILE); break;  // it guards the treasure
    case RT_NPC:
        if (da != 3) {                                                            // (rival crawlers keep the disposition they rolled)
            a.mood = rpg::DS_FRIENDLY; a.noTreasure = true;
            if (da == 2) a.hp *= 0.5f;                                            // wounded
        }
        break;
    default: break;
    }
}

bool Game::antimagic() const {
    if (roomNow < 0) return false;
    const RoomInfo& r = info->rooms[(size_t)roomNow];
    return r.type == RT_MAJOR && roomDetail(r, 0) == 3;
}

void Game::updateSites(float dt) {
    if (info->rooms.empty() || !opt.enemies || overrideCam || flyMode) return;
    if (roomStates.size() != info->rooms.size()) initSites();
    const vec3 p = player.pos;
    const bool log = opt.bot || getenv("VX_SITES");
    // ---- where the hero is ----
    int in = -1;
    for (size_t i = 0; i < info->rooms.size(); ++i) {
        const RoomInfo& r = info->rooms[i];
        if (std::fabs(p.x - r.pos.x) < r.half.x && std::fabs(p.z - r.pos.z) < r.half.y && p.y > r.pos.y - 4.2f && p.y < r.pos.y + r.height) { in = (int)i; break; }
    }
    // the posts of the castle and the mines are rooms by their dice only: those areas announce themselves (Areas.cpp)
    const bool post = in >= 0 && (info->sites[info->rooms[(size_t)in].site].kind == ES_CASTLE || info->sites[info->rooms[(size_t)in].site].kind == ES_CITY);
    if (in >= 0 && !post && info->rooms[(size_t)in].site != siteNow) {
        siteNow = info->rooms[(size_t)in].site;
        const SiteInfo& si = info->sites[(size_t)siteNow];
        char b[160], sub[96];
        snprintf(b, sizeof(b), "%s  -  %s %s, %s", si.name, worldgen::sizeName(si.size), worldgen::typeName(si.type), worldgen::dangerName(si.danger));
        if (si.kind == ES_CAVE) snprintf(sub, sizeof(sub), "%s CAVES  -  %s", worldgen::sizeName(si.size), worldgen::dangerName(si.danger));
        else snprintf(sub, sizeof(sub), "%s  -  %s %s, %s", si.kind == ES_TOWER ? "TOWER" : "DUNGEON", worldgen::sizeName(si.size), worldgen::typeName(si.type), worldgen::dangerName(si.danger));
        if (const int mlAll = info->rooms[(size_t)in].megaLevel) {          // a level of a mega dungeon
            const worldgen::MegaDungeon* megaKeyFile = megaOf(mlAll); const int ml = worldgen::megaLevelOf(mlAll);
            snprintf(sub, sizeof(sub), "LEVEL %d  -  %s", ml, worldgen::dangerName(si.danger));
            if (megaKeyFile && ml > 1) { showTitle(megaKeyFile->name, std::string(sub) + "  -  " + si.name); for (char& c : titleText) c = (char)std::toupper((unsigned char)c); }
            else showTitle(si.name, sub);
            if (megaKeyFile && ml == 1 && !megaKeyFile->story.empty()) showStory("", megaKeyFile->story);
        } else
        showTitle(si.name, sub);                                            // the site's name, large across the screen
        crawlT = 0; crawlRound = 0;
        if (log) printf("[site] entered %s\n", b);
    }
    siteCheckT -= dt;
    if (in < 0 && siteNow >= 0 && siteCheckT <= 0) {                       // between rooms: still inside while there is a roof overhead and the site is near
        siteCheckT = 0.5f;
        const SiteInfo& si = info->sites[(size_t)siteNow];
        float nearest = 1e9f;
        for (int i = si.firstRoom; i < si.firstRoom + si.rooms; ++i) nearest = std::min(nearest, distance(p, info->rooms[(size_t)i].pos));
        if (nearest > 45.f || !world->raycast(p + vec3(0, 1.6f, 0), UP, 70.f, true).hit) { if (log) printf("[site] left %s\n", si.name); siteNow = -1; }
    }
    if (!player.alive) { roomNow = in; return; }

    // ---- the room ----
    if (in != roomNow) {
        roomNow = in;
        if (in >= 0) {
            RoomState& st = roomStates[(size_t)in];
            const RoomInfo& r = info->rooms[(size_t)in];
            if (!st.entered) {
                st.entered = true;
                const int a = roomDetail(r, 0);
                const char* note = nullptr;
                if (r.type == RT_MINOR) note = a == 1 ? "A BARRIER, FORCED LONG AGO" : a == 2 ? "FALLEN STONE CHOKES THE FLOOR" : a == 3 ? "THE WALLS HERE ARE READY TO FALL" : a == 4 ? "YOUR ARMS GROW HEAVY: AN OLD MAGIC SAPS YOUR STRENGTH" : nullptr;
                if (r.type == RT_MAJOR) note = a == 1 ? "A FOUL VAPOR HANGS IN THE AIR" : a == 2 ? "WEBS AND MIRE CLING TO YOUR LEGS" : a == 3 ? "NO MAGIC ANSWERS IN THIS PLACE" : a == 4 ? "DARK WATER: DO NOT LINGER IN IT" : nullptr;
                if (note && messageT <= 0.5f) { message = note; messageT = 2.5f; }
                if (const worldgen::MegaArea* key = megaArea(r)) {
                    char head[96]; snprintf(head, sizeof(head), "%d. %s", key->key, key->name.c_str());
                    if (!key->text.empty() || !key->name.empty()) showStory(head, key->text);
                    if (log) printf("[mega] area %d of level %d: %s\n", key->key, worldgen::megaLevelOf(r.megaLevel), key->name.c_str());
                }
                if (log) printf("[site] room %d of %s: %s %s %s\n", in - info->sites[r.site].firstRoom + 1, info->sites[r.site].name, worldgen::roomTypeName(r.type), worldgen::detailName(r.type, 0, r.a), worldgen::detailName(r.type, 1, r.b));
            }
        }
    }
    const float sheetHp = 10.f;                                           // one hit point of the rules is ten of the engine's
    auto hurt = [&](int dice, int sides, vec3 from) { damageActor(player, (float)this->dice.dice(dice, sides) * sheetHp, from, 2.f, kNoRoll); };
    if (in >= 0) {
        RoomState& st = roomStates[(size_t)in];
        const RoomInfo& r = info->rooms[(size_t)in];
        const SiteInfo& si = info->sites[r.site];
        const int a = roomDetail(r, 0), b = roomDetail(r, 1);
        const bool zone = r.featureHalf.x > 0.f && std::fabs(p.x - r.feature.x) < r.featureHalf.x + 0.1f && std::fabs(p.z - r.feature.z) < r.featureHalf.y + 0.1f;
        st.roundT -= dt;
        const bool round = st.roundT <= 0;                                 // things that act once a round of the rules (6 s)
        if (round) st.roundT = 6.f;
        lightDrain = 1.f;
        if (const worldgen::MegaArea* evKey = megaArea(r)) if (!evKey->events.empty()) roomEvents(*evKey, in, dt, round);
        // -- traps --
        if (r.type == RT_TRAP && !st.sprung && zone && std::fabs(p.y - r.feature.y) < 0.8f) {
            st.sprung = true;
            audio::playAt(audio::A_TRAP, r.feature);
            const rpg::TrapRule tr = rpg::trapRule(si.danger, b == 4);
            bool safe = heroSaves(rpg::DEX, tr.dc);
            if (!safe && hero == HERO_THIEF) safe = heroSaves(rpg::DEX, tr.dc);       // a thief knows traps: a second try
            static const char* kHow[5] = { "A NET DROPS", "NEEDLES SPIT FROM THE WALL", "BLADES SWEEP THE FLOOR", "A GLYPH FLARES", "THE FLOOR BITES" };
            char buf[120];
            burst(r.feature + vec3(0, 0.3f, 0), 30, b == 3 ? vec3(0.7f, 0.3f, 1.f) : (b == 1 ? vec3(0.4f, 0.9f, 0.2f) : vec3(0.7f, 0.7f, 0.7f)), 3.f, b == 3 ? 4.f : 0.f);
            if (safe) { snprintf(buf, sizeof(buf), "%s: YOU LEAP CLEAR (DEX %d)", kHow[b], tr.dc); }
            else {
                hurt(tr.dice, tr.sides, r.feature);
                if (b == 0) ail.slowT = std::max(ail.slowT, 8.f);
                if (b == 1) { ail.poisonT = std::max(ail.poisonT, 18.f); ail.poisonDmg = std::max(ail.poisonDmg, 10.f); }
                if (b == 3) { ail.weakT = std::max(ail.weakT, 30.f); ail.darkT = std::max(ail.darkT, 6.f); }
                snprintf(buf, sizeof(buf), "%s: A TRAP (%dD%d)", kHow[b], tr.dice, tr.sides);
            }
            message = buf; messageT = 2.5f;
            rollNote(buf, safe ? vec3(0.6f, 1.f, 0.6f) : vec3(1.f, 0.5f, 0.4f));
            if (log) printf("[site] trap: %s\n", buf);
        }
        // -- hazards --
        if (r.type == RT_MINOR || r.type == RT_MAJOR) {
            const bool major = r.type == RT_MAJOR;
            if (hasPit(r) && a == 0) {                                     // a fall: 1d6 for the short one, 2d6 for the long
                const float deep = major ? 1.7f : 0.9f;
                if (!st.fell && p.y < r.pos.y - deep && player.onGround) {
                    st.fell = true;
                    hurt(major ? 2 : 1, 6, p + vec3(0, 1, 0));
                    message = major ? "A LONG FALL (2D6)" : "A FALL (1D6)"; messageT = 2.f;
                    if (log) printf("[site] %s\n", message.c_str());
                } else if (st.fell && p.y > r.pos.y - 0.4f) st.fell = false;
            }
            if (!major && a == 2) ail.slowT = std::max(ail.slowT, 0.4f);                            // dense rubble
            if (!major && a == 3 && !st.sprung && std::max(std::fabs(p.x - r.pos.x) / r.half.x, std::fabs(p.z - r.pos.z) / r.half.y) < 0.55f) {
                st.sprung = true;                                                                   // collapsing walls
                audio::playAt(audio::A_TRAP, p + vec3(0, 2.2f, 0));
                burst(p + vec3(0, 2.2f, 0), 60, vec3(0.45f, 0.42f, 0.38f), 2.5f, 0.f, 0.05f, 1.2f);
                if (heroSaves(rpg::DEX, 12)) { message = "STONE FALLS: YOU DODGE IT (DEX 12)"; }
                else { hurt(1, 6, p + vec3(0, 2, 0)); message = "STONE FALLS ON YOU (1D6)"; }
                messageT = 2.f;
                if (log) printf("[site] %s\n", message.c_str());
            }
            if (!major && a == 4) ail.weakT = std::max(ail.weakT, 6.f);                             // enfeebling magic
            if (major && a == 1 && round) {                                                         // toxic vapors
                if (!heroSaves(rpg::CON, 12)) { hurt(1, 4, p); ail.poisonT = std::max(ail.poisonT, 6.f); ail.poisonDmg = std::max(ail.poisonDmg, 5.f); if (messageT <= 0) { message = "THE VAPOR BURNS YOUR LUNGS (CON 12)"; messageT = 1.5f; } }
            }
            if (major && a == 2) ail.slowT = std::max(ail.slowT, 1.2f);                             // entrapping terrain
            if (major && a == 4 && round && inWater(*world, p + vec3(0, 0.5f, 0))) {                // drowning: the water drags at whoever wades it
                if (!heroSaves(rpg::CON, 12)) { hurt(1, 6, p); message = "THE WATER DRAGS YOU UNDER (CON 12)"; messageT = 1.5f; }
            }
        }
        // -- treasure --
        const bool hoard = (r.flags & RF_OBJECTIVE) != 0;
        if (const worldgen::MegaArea* key = megaArea(r)) {                  // a keyed area holds what its key says and nothing else
            if (!st.looted) {
                st.looted = true;
                int n = 0;
                auto put = [&](const rpg::Treasure& t) { loot.push_back({ r.chest + vec3(0.28f * (float)((n + 1) / 2) * (n & 1 ? 1.f : -1.f), 0, 0.2f * (float)(n & 1)), t, time }); loot.back().room = in; ++n; };
                if (key->gold > 0) put({ "COINS", key->gold, key->gold >= 500 ? 3 : key->gold >= 100 ? 1 : 0 });
                for (const std::string& it : key->items) {                  // "silver chalice 50": a thing and what it is worth
                    std::string name = it; int gp = 0;
                    const size_t sp = name.find_last_of(' ');
                    if (sp != std::string::npos && sp + 1 < name.size() && std::isdigit((unsigned char)name[sp + 1])) { gp = atoi(name.c_str() + sp + 1); name = name.substr(0, sp); }
                    for (char& c : name) c = (char)std::toupper((unsigned char)c);
                    put({ name, gp, gp >= 500 ? 3 : gp >= 100 ? 1 : 0 });
                }
                if (n && log) printf("[mega] treasure of area %d, level %d: %d gold, %zu things at (%.1f %.1f %.1f)\n", key->key, worldgen::megaLevelOf(r.megaLevel), key->gold, key->items.size(), r.chest.x, r.chest.y, r.chest.z);
            }
        } else
        if ((r.type == RT_TREASURE || hoard) && !st.looted) {
            const bool own = r.type == RT_TREASURE;
            const float d = distance(vec2(p.x, p.z), vec2(r.chest.x, r.chest.z));
            const bool hidden = own && a == 0;
            if (own && a == 2 && !st.sprung && d < 1.5f) {                                          // the chest is trapped
                st.sprung = true;
                audio::playAt(audio::A_TRAP, r.chest);
                const rpg::TrapRule tr = rpg::trapRule(si.danger, false);
                bool safe = heroSaves(rpg::DEX, tr.dc) || (hero == HERO_THIEF && heroSaves(rpg::DEX, tr.dc));
                if (!safe) { hurt(tr.dice, tr.sides, r.chest); ail.poisonT = std::max(ail.poisonT, 12.f); ail.poisonDmg = std::max(ail.poisonDmg, 8.f); }
                message = safe ? "A NEEDLE IN THE LOCK: YOU SPOT IT IN TIME" : "A NEEDLE IN THE LOCK"; messageT = 2.5f;
                if (log) printf("[site] chest trap: %s\n", message.c_str());
            }
            if (own && a == 3 && round && d < 2.6f && !heroSaves(rpg::CON, 12)) { hurt(1, 4, r.chest); ail.weakT = std::max(ail.weakT, 12.f); message = "THE WARD ON THE HOARD SEARS YOU (CON 12)"; messageT = 1.5f; }
            if (hidden ? d < 2.2f : true) {                                 // in plain sight from the door, unless it was hidden
                st.looted = true;
                const int level = std::min(rpg::tierLevel(r.tier) + (hoard ? 2 : 1), 6);
                const int n = hoard ? 3 : 1;
                for (int k = 0; k < n; ++k) loot.push_back({ r.chest + vec3(0.25f * (k - (n - 1) * 0.5f), 0, 0.2f * (k & 1)), rpg::rollTreasure(level, dice), time });
                if (hoard) { char buf[120]; snprintf(buf, sizeof(buf), "THE HOARD OF %s", si.name); message = buf; messageT = 3.5f; }
                else if (hidden) { message = "YOU FIND A HIDDEN CACHE"; messageT = 2.5f; }
                if (log) printf("[site] treasure in room %d of %s%s\n", in - si.firstRoom + 1, si.name, hoard ? " (the hoard)" : "");
            }
        }
    }

    // ---- wandering monsters ----
    if (siteNow < 0) return;
    for (auto& e : enemies) if (e.alive && e.aware && !foeCalm(e) && distance(e.pos, p) < 32.f) return;      // the count of rounds stands still while a fight is on
    static const bool force = getenv("VX_SITE_TEST") != nullptr;          // testing: a check every round and every check a 1
    crawlT += dt;
    if (crawlT < (force ? 6.f : rpg::kCrawlRound)) return;
    crawlT = 0;
    const SiteInfo& si = info->sites[(size_t)siteNow];
    if (++crawlRound < (force ? 1 : rpg::crawlRounds(si.danger))) return;
    crawlRound = 0;
    ++crawlChecks;
    const bool met = force || rpg::encounterCheck(dice);
    if (log) printf("[site] round check in %s (%s): %s\n", si.name, worldgen::dangerName(si.danger), met ? "a 1" : "nothing");
    if (!met) return;
    size_t live = 0;
    for (auto& e : enemies) if (e.alive && e.spot <= kWildSpot) ++live;
    if (live >= 10) return;
    rpg::Encounter enc;
    bool own = false;                                                     // a mega dungeon with a wandering table of its own
    const worldgen::MegaDungeon* megaKeyFile = roomNow >= 0 ? megaOf(info->rooms[(size_t)roomNow].megaLevel) : nullptr;
    if (megaKeyFile && !megaKeyFile->wander.empty()) {
        const worldgen::MegaWander& w = megaKeyFile->wander[(size_t)(dice.dice(1, (int)megaKeyFile->wander.size()) - 1)];
        const int id = rpg::creatureByName(megaKeyFile->creatureFor(w.creature).c_str());
        if (id >= 0) { enc.bands = 1; enc.band[0].creature = id; enc.band[0].disposition = std::max(rpg::dispositionOf(rpg::creature(id), rpg::rollReaction(dice, sheet().mod(rpg::CHA))), (int)rpg::DS_HOSTILE); enc.band[0].count = std::max(1, (w.dice > 0 ? dice.dice(w.dice, w.sides) : 0) + w.add); enc.treasure = false; own = true; }
    }
    if (!own && !rpg::rollSiteEncounter(si.type, dice, sheet().mod(rpg::CHA), enc)) return;
    // they come from a room nearby that the hero is not in, by preference one out of sight
    int from = -1; float best = 1e9f;
    for (int i = si.firstRoom; i < si.firstRoom + si.rooms; ++i) {
        if (i == roomNow) continue;
        const RoomInfo& r = info->rooms[(size_t)i];
        if (hasPit(r)) continue;
        float d = distance(p, r.pos) + std::fabs(p.y - r.pos.y) * 2.f;
        if (d < 7.f || d > 60.f) continue;
        if (!world->raycast(p + vec3(0, 1.5f, 0), normalize(r.pos + vec3(0, 1.f, 0) - (p + vec3(0, 1.5f, 0))), distance(p, r.pos), true).hit) d += 25.f;
        if (d < best) { best = d; from = i; }
    }
    if (from < 0) { if (log) printf("[site] no room for them to come from\n"); return; }
    const RoomInfo& rf = info->rooms[(size_t)from];
    const int band = kWildSpot - (wildSerial++ % 100000);
    std::string what; int made = 0, n = 0;
    for (int bi = 0; bi < enc.bands; ++bi) {
        const int kind = rpg::actorKind(enc.band[bi].creature);
        const ActorDef& d0 = defs[kind];
        if (d0.swims) continue;
        const int count = std::min(enc.band[bi].count, 5); int here = 0;       // softened: no more than five of a kind come at once
        for (int i = 0; i < count && live < 12; ++i, ++n) {
            for (int tries = 0; tries < 6; ++tries) {
                float ang = (n + tries * 0.37f) * 2.4f + rf.pos.x, rad = n == 0 && tries == 0 ? 0.f : (0.6f + d0.radius * 2.f) * std::sqrt((float)(n + tries));
                vec3 q = rf.pos + vec3(std::cos(ang) * rad, 0, std::sin(ang) * rad);
                float g;
                if (!groundHeight(*world, q + vec3(0, 0.8f, 0), d0.radius, 0.6f, 3.f, g)) continue;
                q.y = g;
                if (bodyBlocked(*world, q, d0.radius, d0.height) || inWater(*world, q + vec3(0, 0.4f, 0))) continue;
                if (d0.flying) q.y += std::min(1.6f, rf.height - 1.f);
                Actor& a = spawnCreature(kind, q, band);
                a.mood = (uint8_t)enc.band[bi].disposition;
                a.noTreasure = !enc.treasure;
                a.aware = !foeCalm(a);                                          // wanderers are on the move: the hostile ones come looking
                a.notice = 1.5f;
                ++here; ++made; ++live;
                break;
            }
        }
        if (here > 0) { char b2[64]; snprintf(b2, sizeof(b2), "%s%d %s %s", what.empty() ? "" : " AND ", here, rpg::dispositionName(enc.band[bi].disposition), rpg::creature(enc.band[bi].creature).name); what += b2; }
    }
    if (!made) return;
    ++crawlMet;
    char buf[200];
    snprintf(buf, sizeof(buf), "WANDERING: %s", what.c_str());
    message = buf; messageT = 3.f;
    if (log || getenv("VX_CREATURES")) printf("[site] wandering monsters (d100 %d) from room %d: %s%s\n", enc.roll, from - si.firstRoom + 1, buf, enc.treasure ? "" : ", no treasure");
}
