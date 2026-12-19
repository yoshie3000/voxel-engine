// Saved games: the heroes' sheets (as heroes.sav keeps them) and where the adventure stands, a pair of files to a
// slot in saves/ beside the game. Six slots are the player's; "auto" is written when the game is left through the
// menu or the window is closed; "start" is where RESTART goes back to (the setting out, or the game last loaded).
// The land itself is not saved: it comes from its seed. What was cut or broken in it is not kept, and creatures
// are met afresh at the places that have not been cleared.
#include "audio/Audio.h"
#include "game/Game.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>

using namespace glm;

namespace {
const char* kDir = "saves";
std::string pathOf(const std::string& slot, const char* ext) { return std::string(kDir) + "/" + slot + ext; }
struct Body { bool have = false; vec3 pos{0}; float yaw = 0, hp = 1; int alive = 1, dying = 0, stable = 0, dead = 0, rounds = 0; };
std::string upper(std::string s) { for (char& c : s) c = (char)toupper((unsigned char)c); return s; }
}

bool Game::canSave(std::string* why) const {
    const char* no = nullptr;
    if (menu.title || choosing) no = "NO GAME IS BEING PLAYED";
    else if (opt.gallery || opt.benchmark) no = "NOT IN THIS KIND OF RUN";
    else if (combat.on) no = "NOT IN THE MIDDLE OF A FIGHT";
    else if (!player.alive) no = "NOT WHILE THE HERO IS DOWN";
    else if (camp.asleep || camp.lie > 0) no = "NOT WHILE THE HERO SLEEPS";
    if (no && why) *why = no;
    return !no;
}

std::string Game::saveSummary() const {
    char b[200];
    const rpg::Sheet& sh = party.sheet[hero];
    const int area = musicArea();
    snprintf(b, sizeof(b), "%s LEVEL %d%s   DAY %d %02d:%02d   %s", rpg::className(sh.cls), sh.level, partyOn ? " AND PARTY" : "", dayNumber, (int)dayHours, (int)(std::fmod(dayHours, 1.f) * 60.f),
             area >= 0 && area < audio::areaCount() ? audio::areaInfo(area).label.c_str() : "");
    return upper(b);
}

bool Game::saveGame(const std::string& slot) {
    std::error_code ec;
    std::filesystem::create_directories(kDir, ec);
    if (!party.save(pathOf(slot, ".heroes"))) return false;
    FILE* f = fopen(pathOf(slot, ".sav").c_str(), "w");
    if (!f) return false;
    const std::time_t now = std::time(nullptr);
    char when[64] = "";
    if (const std::tm* tm = std::localtime(&now)) std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M", tm);
    fprintf(f, "voxelsave 1\n");
    fprintf(f, "land %u %d %d\n", opt.seed, worldgen::kVersion, worldgen::landRegions());
    fprintf(f, "stamp %lld %s\n", (long long)now, when);
    fprintf(f, "summary %s\n", saveSummary().c_str());
    fprintf(f, "hero %d %d %d\n", hero, (int)partyOn, viewNow());
    fprintf(f, "cam %.4f %.4f\n", camYaw, camPitch);
    fprintf(f, "clock %.4f %d %.3f\n", dayHours, dayNumber, travelHours);
    fprintf(f, "tally %d %d\n", kills, (int)trollSlain);
    fprintf(f, "light %d %d %.2f %.2f %d\n", (int)lights.torchLit, (int)lights.lanternLit, lights.torchT, lights.lanternT, lightBearer);
    fprintf(f, "fire %.3f %.3f %.3f %.3f\n", campfire.pos.x, campfire.pos.y, campfire.pos.z, campfire.left);
    fprintf(f, "foraged %d %d %d %d\n", foragedDay[0], foragedDay[1], foragedDay[2], foragedDay[3]);
    fprintf(f, "weather %d %d\n", wx.kind, (int)wx.held);
    for (int h = 0; h < HERO_COUNT; ++h) {
        if (h != hero && !partyOn) continue;
        const Actor& a = heroActor(h);
        fprintf(f, "body %d %.3f %.3f %.3f %.4f %.2f %d %d %d %d %d\n", h, a.pos.x, a.pos.y, a.pos.z, a.yaw, a.hp, (int)a.alive, (int)down[h].dying, (int)down[h].stable, (int)down[h].dead, down[h].rounds);
    }
    for (size_t i = 0; i < spots.size(); ++i) if (spots[i].cleared || spots[i].restT > 0) fprintf(f, "spot %zu %d %.1f\n", i, (int)spots[i].cleared, spots[i].restT);
    for (size_t i = 0; i < roomStates.size(); ++i) {
        const RoomState& q = roomStates[i];
        if (q.entered || q.sprung || q.looted || q.fell) fprintf(f, "room %zu %d %d %d %d\n", i, (int)q.entered, (int)q.sprung, (int)q.looted, (int)q.fell);
    }
    for (const Loot& l : loot) fprintf(f, "loot %.3f %.3f %.3f %d %d %d %d %d %s\n", l.pos.x, l.pos.y, l.pos.z, l.item, l.count, (int)l.dropped, l.what.gp, l.what.xp, l.what.name.c_str());
    fprintf(f, "end\n");
    const bool ok = fclose(f) == 0;
    printf("[save] %s: %s  at (%.1f %.1f %.1f)%s\n", slot.c_str(), saveSummary().c_str(), player.pos.x, player.pos.y, player.pos.z, ok ? "" : "  (could not be written)"); fflush(stdout);
    return ok;
}

// What the menu shows of each slot: read from the first lines of its file.
void Game::readSlots() {
    menu.slots.clear();
    for (int i = 0; i <= 6; ++i) {
        SlotInfo sl;
        sl.id = i == 0 ? "auto" : "slot" + std::to_string(i);
        sl.label = i == 0 ? "AUTOSAVE" : "SLOT " + std::to_string(i);
        if (FILE* f = fopen(pathOf(sl.id, ".sav").c_str(), "r")) {
            char line[512]; int version = 0;
            if (fgets(line, sizeof(line), f) && sscanf(line, "voxelsave %d", &version) == 1 && version == 1) {
                sl.there = true;
                for (int n = 0; n < 3 && fgets(line, sizeof(line), f); ++n) {
                    line[strcspn(line, "\r\n")] = 0;
                    unsigned seed = 0; int v = 0, regions = 0, used = 0; long long stamp = 0;
                    if (sscanf(line, "land %u %d %d", &seed, &v, &regions) == 3) sl.fits = seed == opt.seed && v == worldgen::kVersion && regions == worldgen::landRegions();
                    else if (sscanf(line, "stamp %lld %n", &stamp, &used) >= 1) { sl.stamp = stamp; sl.when = used > 0 ? line + used : ""; }
                    else if (!strncmp(line, "summary ", 8)) sl.summary = line + 8;
                }
            }
            fclose(f);
        }
        menu.slots.push_back(sl);
    }
}

bool Game::loadGame(const std::string& slot, std::string* why) {
    auto fail = [&](const char* w) { if (why) *why = w; printf("[save] %s not loaded: %s\n", slot.c_str(), w); fflush(stdout); return false; };
    FILE* f = fopen(pathOf(slot, ".sav").c_str(), "r");
    if (!f) return fail("THERE IS NO SUCH SAVED GAME");
    char line[512]; int version = 0;
    if (!fgets(line, sizeof(line), f) || sscanf(line, "voxelsave %d", &version) != 1 || version != 1) { fclose(f); return fail("THE FILE IS NOT A SAVED GAME OF THIS VERSION"); }
    // read everything first: a file that does not fit changes nothing
    struct SpotSave { size_t i; int cleared; float rest; };
    struct RoomSave { size_t i; int e, s, l, fl; };
    int sHero = 0, sParty = 0, sFirst = 0, sDay = 1, sKills = 0, sTroll = 0, torch = 0, lantern = 0, bearer = 0, forag[4] = { 0, 0, 0, 0 }, wKind = -1, wHeld = 0;
    float yaw = 0, pitch = 0, hours = 8, travel = 8, torchT = 0, lanternT = 0;
    vec4 fireAt(0);
    Body body[HERO_COUNT];
    std::vector<SpotSave> sSpots; std::vector<RoomSave> sRooms; std::vector<Loot> sLoot;
    bool landOk = false, ended = false;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        unsigned seed = 0; int a = 0, b = 0, c = 0, d = 0, e = 0, g = 0, used = 0; size_t idx = 0; float x = 0, y = 0, z = 0, w = 0, v = 0;
        if (sscanf(line, "land %u %d %d", &seed, &a, &b) == 3) landOk = seed == opt.seed && a == worldgen::kVersion && b == worldgen::landRegions();
        else if (sscanf(line, "hero %d %d %d", &a, &b, &c) == 3) { sHero = clamp(a, 0, HERO_COUNT - 1); sParty = b; sFirst = c; }
        else if (sscanf(line, "cam %f %f", &x, &y) == 2) { yaw = x; pitch = clamp(y, -1.2f, 1.1f); }
        else if (sscanf(line, "clock %f %d %f", &x, &a, &y) == 3) { hours = clamp(x, 0.f, 23.999f); sDay = std::max(1, a); travel = y; }
        else if (sscanf(line, "tally %d %d", &a, &b) == 2) { sKills = a; sTroll = b; }
        else if (sscanf(line, "light %d %d %f %f %d", &a, &b, &x, &y, &c) == 5) { torch = a; lantern = b; torchT = x; lanternT = y; bearer = clamp(c, 0, HERO_COUNT - 1); }
        else if (sscanf(line, "fire %f %f %f %f", &x, &y, &z, &w) == 4) fireAt = vec4(x, y, z, w);
        else if (sscanf(line, "foraged %d %d %d %d", &a, &b, &c, &d) == 4) { forag[0] = a; forag[1] = b; forag[2] = c; forag[3] = d; }
        else if (sscanf(line, "weather %d %d", &a, &b) == 2) { wKind = a; wHeld = b; }
        else if (sscanf(line, "body %d %f %f %f %f %f %d %d %d %d %d", &a, &x, &y, &z, &w, &v, &b, &c, &d, &e, &g) == 11) {
            if (a >= 0 && a < HERO_COUNT) body[a] = { true, vec3(x, y, z), w, v, b, c, d, e, g };
        }
        else if (sscanf(line, "spot %zu %d %f", &idx, &a, &x) == 3) sSpots.push_back({ idx, a, x });
        else if (sscanf(line, "room %zu %d %d %d %d", &idx, &a, &b, &c, &d) == 5) sRooms.push_back({ idx, a, b, c, d });
        else if (sscanf(line, "loot %f %f %f %d %d %d %d %d %n", &x, &y, &z, &a, &b, &c, &d, &e, &used) >= 8) {
            Loot l; l.pos = vec3(x, y, z); l.item = a; l.count = b; l.dropped = c != 0; l.what.gp = d; l.what.xp = e; l.what.name = used > 0 ? line + used : ""; l.born = 0;
            sLoot.push_back(l);
        }
        else if (!strcmp(line, "end")) ended = true;
    }
    fclose(f);
    if (!landOk) return fail("THIS GAME WAS SAVED IN ANOTHER LAND OR AN OLDER VERSION OF IT");
    if (!ended || !body[sHero].have) return fail("THE SAVED GAME IS INCOMPLETE");
    const vec3 dim = vec3(world->dim) * VOXEL_SIZE;
    for (Body& bd : body) if (bd.have && (bd.pos.x < 0 || bd.pos.z < 0 || bd.pos.y < 0 || bd.pos.x > dim.x || bd.pos.y > dim.y || bd.pos.z > dim.z)) return fail("THE SAVED GAME PUTS A HERO OUTSIDE THE LAND");
    rpg::Party saved;
    if (!saved.load(pathOf(slot, ".heroes"))) return fail("THE HEROES OF THIS SAVED GAME CANNOT BE READ");

    // from here on the game is the saved one
    party = saved;
    menu.title = false; choosing = false; sheetOpen = false; flyMode = false;
    if (packOpen) setPack(false);
    partyOn = sParty != 0;
    hero = sHero;
    spawnAll();
    setHero(sHero);
    player.hp = defs[AK_PLAYER].maxHp;
    if (partyOn) placeParty(); else { const float zoom = combat.zoom; combat = Combat(); combat.zoom = zoom; for (Down& dn : down) dn = Down(); }
    initSites();
    dayHours = hours; dayNumber = sDay; travelHours = travel;
    updateSky(0);                            // the sun stands where it stood, before the shadow map is made for the place
    jumpTo(body[sHero].pos + vec3(0, 1.4f, 0));
    streamPos = body[sHero].pos; streamPosValid = true;
    for (int h = 0; h < HERO_COUNT; ++h) {
        if (!body[h].have || (h != hero && !partyOn)) continue;
        Actor& a = heroActor(h);
        const float maxHp = h == hero ? defs[AK_PLAYER].maxHp : seatDef[h].maxHp;
        a.pos = body[h].pos + vec3(0, 0.03f, 0); a.visualY = a.pos.y; a.lastPos = a.pos; a.vel = vec3(0); a.yaw = body[h].yaw;
        a.alive = body[h].alive != 0 || h == hero;
        a.hp = a.alive ? clamp(body[h].hp, 1.f, maxHp) : 0.f;
        if (!a.alive) a.deathT = 10.f;
        down[h].dying = body[h].dying != 0 && !a.alive; down[h].stable = body[h].stable != 0 && !a.alive; down[h].dead = body[h].dead != 0 && !a.alive; down[h].rounds = body[h].rounds;
        if (h != hero) seats[h].lastPos = a.pos;
    }
    trail.clear();
    camYaw = yaw; camPitch = pitch; setView(sFirst); fpBlend = firstPerson ? 1.f : 0.f; old.k = old.on ? 1.f : 0.f;
    kills = sKills; trollSlain = sTroll != 0;
    lights.torchLit = torch != 0; lights.lanternLit = lantern != 0; lights.torchT = torchT; lights.lanternT = lanternT; lightBearer = partyOn ? bearer : hero;
    campfire.pos = vec3(fireAt); campfire.left = fireAt.w;
    for (int h = 0; h < HERO_COUNT; ++h) foragedDay[h] = forag[h];
    if (wKind >= 0 && wKind < weather::KindCount && opt.weather.empty()) { wx.hold(wKind); if (!wHeld) { wx.held = false; wx.left = 120.f; } }
    for (auto& sp : sSpots) if (sp.i < spots.size()) { spots[sp.i].cleared = sp.cleared != 0; spots[sp.i].restT = sp.rest; }
    for (auto& rs : sRooms) if (rs.i < roomStates.size()) { RoomState& q = roomStates[rs.i]; q.entered = rs.e != 0; q.sprung = rs.s != 0; q.looted = rs.l != 0; q.fell = rs.fl != 0; }
    loot = sLoot;
    for (Loot& l : loot) l.born = time;
    updateSky(0);
    saveHeroes();
    startSaved = slot == "start";            // a restart goes back to this game
    message = slot == "start" ? "BACK AT THE START" : "GAME LOADED"; messageT = 2.5f; helpT = 0;
    if (menu.open) { menu.title = false; closeMenu(); }
    if (!mouseCaptured && opt.screenshot.empty()) { glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED); mouseCaptured = true; haveMouse = false; }
    syncInput();
    printf("[save] %s loaded: %s  at (%.1f %.1f %.1f)\n", slot.c_str(), saveSummary().c_str(), player.pos.x, player.pos.y, player.pos.z); fflush(stdout);
    return true;
}

// A new game: the land as on the first morning, and the hero selection screen.
void Game::newGame() {
    if (packOpen) setPack(false);
    sheetOpen = false; flyMode = false;
    const float zoom = combat.zoom; combat = Combat(); combat.zoom = zoom;
    for (Down& dn : down) dn = Down();
    spawnAll();
    setHero(hero);
    player.hp = defs[AK_PLAYER].maxHp;
    initSites();
    loot.clear();
    kills = 0; trollSlain = false; campfire = Campfire();
    for (int& d : foragedDay) d = 0;
    dayHours = opt.startHour >= 0 ? std::fmod(opt.startHour, 24.f) : 8.f; dayNumber = 1;
    updateSky(0);
    jumpTo(info->spawn + vec3(0, 1.4f, 0));
    streamPos = info->spawn; streamPosValid = true;
    choosing = true; chooseT = 0; newAskT = 0;
    startSaved = false;
    menu.title = false;
    closeMenu();
    if (!mouseCaptured && opt.screenshot.empty()) { glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED); mouseCaptured = true; haveMouse = false; }
    syncInput();
    printf("[save] new game\n"); fflush(stdout);
}

// Back to the title screen; the game in play is kept as the autosave.
void Game::toTitle() {
    leaving();
    if (packOpen) setPack(false);
    sheetOpen = false; flyMode = false;
    menu.title = true; choosing = true; chooseT = 0;
    menu.page = PG_GAME; menu.sub = SUB_MAIN; menu.row = 0; menu.askAct = -1;
    setMenuPage(PG_GAME);
    readSlots();
    for (auto& sl : menu.slots) if (sl.there && sl.fits) return;
    menu.row = 1;                            // nothing to continue: the cursor starts on NEW GAME
}

void Game::leaving() {
    if ((keepHeroes || getenv("VX_KEYS")) && canSave()) saveGame("auto");
}
