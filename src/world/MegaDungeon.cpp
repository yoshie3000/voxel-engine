// Mega dungeons: reading megadungeons/<name>/mega.txt (docs/MEGA_DUNGEONS.md).
#include "world/MegaDungeon.h"
#include <map>
#include "world/SitePlan.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace worldgen {
namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}
std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }
uint32_t mixu(uint32_t h) { h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16; return h; }
uint32_t mixs(uint32_t h, const std::string& s) { for (char c : s) h = mixu(h ^ (uint8_t)c); return mixu(h ^ 0xA5u); }
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out; std::string cur;
    for (char c : s) { if (c == sep) { out.push_back(trim(cur)); cur.clear(); } else cur += c; }
    cur = trim(cur); if (!cur.empty()) out.push_back(cur);
    return out;
}
const struct { const char* word; int type; } kKinds[] = {
    { "empty", RT_EMPTY }, { "trap", RT_TRAP }, { "hazard", RT_MINOR }, { "monster", RT_SOLO }, { "npc", RT_NPC }, { "mob", RT_MOB },
    { "danger", RT_MAJOR }, { "treasure", RT_TREASURE }, { "boss", RT_BOSS } };

// the looks, each with the words that name it
const struct { const char* word; int look; } kLooks[] = {
    { "throne room", RL_THRONE }, { "throne", RL_THRONE }, { "vault", RL_VAULT }, { "treasury", RL_VAULT },
    { "torture chamber", RL_TORTURE }, { "torture", RL_TORTURE }, { "wizard's lab", RL_LAB }, { "wizards lab", RL_LAB }, { "lab", RL_LAB }, { "laboratory", RL_LAB },
    { "cells", RL_CELLS }, { "cell room", RL_CELLS }, { "prison", RL_CELLS }, { "crypt", RL_CRYPT }, { "altar chamber", RL_ALTAR }, { "altar", RL_ALTAR }, { "temple", RL_ALTAR },
    { "storeroom", RL_STORE }, { "store", RL_STORE }, { "pillared hall", RL_HALL }, { "hall", RL_HALL }, { "battle room", RL_ARENA }, { "arena", RL_ARENA }, { "round room", RL_ARENA },
    { "forge", RL_FORGE }, { "smithy", RL_FORGE }, { "none", RL_NONE }, { "plain", RL_NONE } };

std::string gChoice;
std::vector<MegaDungeon> gMegas;
bool gLoaded = false;

}  // namespace

const char* megaEventName(int kind) {
    static const char* n[ME_COUNT] = { "gravity", "lightning", "curse", "dim", "lock", "trap" };
    return kind >= 0 && kind < ME_COUNT ? n[kind] : "";
}
bool parseMegaEvent(const std::string& line, MegaEvent& ev, std::string& err) {
    ev = MegaEvent();
    std::vector<std::string> parts;
    { std::string cur; for (char c : line) { if (c == ';') { parts.push_back(cur); cur.clear(); } else cur += c; } parts.push_back(cur); }
    auto trim = [](std::string s) { while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back(); size_t i = 0; while (i < s.size() && std::isspace((unsigned char)s[i])) ++i; return s.substr(i); };
    const std::string kind = lower(trim(parts[0]));
    ev.kind = -1;
    for (int k = 0; k < ME_COUNT; ++k) if (kind.compare(0, strlen(megaEventName(k)), megaEventName(k)) == 0) ev.kind = k;
    if (ev.kind < 0) { err = "event: begins with gravity, lightning, curse, dim, lock or trap, as in \"event: gravity; every 2 rounds; DEX 15 or 3d6\""; return false; }
    static const char* stats[6] = { "str", "dex", "con", "int", "wis", "cha" };
    for (size_t i = 1; i < parts.size(); ++i) {
        const std::string raw = trim(parts[i]), p = lower(raw);
        if (p.empty()) continue;
        bool known = false;
        int n = 0, a = 0, b = 0;
        if (p.find("every other round") != std::string::npos) { ev.every = 2; ev.repeats = true; known = true; }
        else if (sscanf(p.c_str(), "every %d round", &n) == 1) { ev.every = std::max(1, std::min(n, 100)); ev.repeats = true; known = true; }
        else if (p.find("every round") != std::string::npos) { ev.every = 1; ev.repeats = true; known = true; }
        if (p.find("treasure is taken") != std::string::npos) { ev.untilLoot = true; known = true; }
        if (sscanf(p.c_str(), "light burns %d times", &n) == 1) { ev.factor = (float)std::max(1, std::min(n, 60)); known = true; }
        for (int s = 0; s < 6; ++s) {
            const size_t at = p.find(stats[s]);
            if (at == std::string::npos || (at > 0 && std::isalpha((unsigned char)p[at - 1]))) continue;
            if (sscanf(p.c_str() + at + 3, " %d", &n) == 1) { ev.stat = s; ev.dc = n; known = true; }
        }
        { const size_t at = p.find("or "); const char* q = at != std::string::npos ? p.c_str() + at + 3 : p.c_str();
          if (sscanf(q, "lose %dd%d", &a, &b) == 2 || sscanf(q, "%dd%d", &a, &b) == 2) { ev.dice = a; ev.sides = b; ev.xp = p.find("xp") != std::string::npos; known = true; } }
        if (!known) { ev.text = raw; }
    }
    return true;
}
const char* megaLookName(int look) {
    static const char* n[RL_COUNT] = { "", "throne room", "vault", "torture chamber", "wizard's lab", "cells", "crypt", "altar chamber", "storeroom", "pillared hall", "battle room", "forge" };
    return look > 0 && look < RL_COUNT ? n[look] : "";
}
int megaThemeKind(const std::string& theme) {
    const std::string t = lower(theme);
    if (t == "ruin" || t == "ruins" || t == "dungeon") return MK_DUNGEON;
    if (t == "mine" || t == "mines" || t == "dwarven mine") return MK_MINE;
    if (t == "castle") return MK_CASTLE;
    if (t == "tower") return MK_TOWER;
    if (t == "cave" || t == "caves") return MK_CAVE;
    return -1;
}

std::string MegaDungeon::creatureFor(const std::string& name) const {
    const std::string n = lower(name);
    for (const auto& s : standIns) if (lower(s.first) == n) return s.second;
    return name;
}
const MegaArea* MegaDungeon::area(int level, int key) const {
    if (level < 1 || level > (int)levels.size()) return nullptr;
    for (const MegaArea& a : levels[(size_t)level - 1].areas) if (a.key == key) return &a;
    return nullptr;
}

bool parseMega(const std::string& text, MegaDungeon& md, std::string& err) {
    md = MegaDungeon();
    std::istringstream in(text);
    std::string line;
    int lineNo = 0;
    bool underSet = false;
    MegaLevel* lv = nullptr; MegaArea* ar = nullptr;
    auto fail = [&](const std::string& what) { err = "line " + std::to_string(lineNo) + ": " + what; return false; };
    std::string head;                   // the head of the level being read, handed to parseGridText with its drawing
    auto closeArea = [&]() { ar = nullptr; };
    while (std::getline(in, line)) {
        ++lineNo;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trim(line);
        if (t.empty() || t[0] == ';') continue;
        if (t == "map") {
            if (!lv) return fail("\"map\" comes after a \"level:\" line");
            if (lv->grid.W > 0) return fail("this level already has its drawing");
            std::string g = head + "map\n";
            int W = 0, H = 0;
            { std::istringstream hs(head); std::string hl; while (std::getline(hs, hl)) if (hl.rfind("squares:", 0) == 0) sscanf(hl.c_str() + 8, "%d %d", &W, &H); }
            if (W < 3 || H < 3) return fail("the level needs a line \"squares: across down\" before its drawing");
            for (int r = 0; r <= 2 * H; ++r) { if (!std::getline(in, line)) line.clear(); ++lineNo; if (!line.empty() && line.back() == '\r') line.pop_back(); g += line + "\n"; }
            std::string e;
            if (!parseGridText(g, lv->grid, e)) return fail("level " + std::to_string(md.levels.size()) + ": " + e);
            lv->grid.name = lv->name;
            continue;
        }
        const size_t c = t.find(':');
        if (c == std::string::npos) return fail("\"" + t + "\" is not understood (lines read \"key: value\")");
        std::string key = lower(trim(t.substr(0, c)));
        const std::string val = trim(t.substr(c + 1)), vl = lower(val);
        if (key.rfind("area", 0) == 0 && (key.size() == 4 || key[4] == ' ')) {
            if (!lv || lv->grid.W == 0) return fail("an encounter area comes after the drawing of its level");
            MegaArea a; a.key = key.size() > 4 ? atoi(key.c_str() + 4) : (int)lv->areas.size() + 1; a.name = val;
            if (a.key < 1 || a.key > 999) return fail("an encounter area is numbered 1 to 999");
            for (const MegaArea& o : lv->areas) if (o.key == a.key) return fail("this level already has an area " + std::to_string(a.key));
            lv->areas.push_back(a); ar = &lv->areas.back();
            continue;
        }
        if (key == "level") {
            closeArea();
            if (md.levels.size() >= 8) return fail("a mega dungeon has at most 8 levels");
            md.levels.emplace_back(); lv = &md.levels.back(); lv->name = val; head.clear();
            continue;
        }
        if (ar) {
            if (key == "at") {
                int a, b, x, y;
                if (sscanf(val.c_str(), "%d %d %d %d", &a, &b, &x, &y) != 4 || x < a || y < b) return fail("at: wants four numbers, the first and the last square across and down");
                ar->x0 = a; ar->y0 = b; ar->x1 = x + 1; ar->y1 = y + 1;
            } else if (key == "look") {
                ar->look = -1;
                for (const auto& k : kLooks) if (vl == k.word) ar->look = k.look;
                if (ar->look < 0) return fail("look: is one of throne room, vault, torture chamber, wizard's lab, cells, crypt, altar chamber, storeroom, pillared hall, battle room, none");
            } else if (key == "kind") {
                ar->type = -2;
                for (const auto& k : kKinds) if (vl == k.word) ar->type = k.type;
                if (ar->type == -2) return fail("kind: is one of empty, trap, hazard, monster, npc, mob, danger, treasure, boss");
            } else if (key == "creatures") {
                for (const std::string& part : split(val, ',')) {
                    MegaGroup g; size_t i = 0;
                    while (i < part.size() && std::isdigit((unsigned char)part[i])) ++i;
                    if (i > 0) g.count = std::max(1, atoi(part.substr(0, i).c_str()));
                    g.creature = trim(part.substr(i));
                    { const std::string lc = lower(g.creature); const size_t at = lc.rfind(" at ");      // "3 rust monster at 40 22": the square it stands on
                      int px, py; if (at != std::string::npos && sscanf(lc.c_str() + at + 4, "%d %d", &px, &py) == 2) { g.x = px; g.y = py; g.creature = trim(g.creature.substr(0, at)); } }
                    { const std::string lc = lower(g.creature);                                       // "2 friendly automaton", "1 wary bandit": how they take to the hero
                      if (lc.rfind("friendly ", 0) == 0) { g.mood = 1; g.creature = trim(g.creature.substr(9)); }
                      else if (lc.rfind("wary ", 0) == 0) { g.mood = 2; g.creature = trim(g.creature.substr(5)); } }
                    for (char& ch : g.creature) ch = (char)std::toupper((unsigned char)ch);
                    if (g.creature.empty()) return fail("creatures: reads like \"4 goblin, 1 ogre\"");
                    if ((int)ar->creatures.size() >= kMegaGroups) return fail("an encounter area holds at most 4 kinds of creature");
                    ar->creatures.push_back(g);
                }
            } else if (key == "gold") ar->gold = std::max(0, atoi(val.c_str()));
            else if (key == "items") { for (const std::string& s : split(val, ',')) ar->items.push_back(s); }
            else if (key == "text") { if (!ar->text.empty()) ar->text += ' '; ar->text += val; }
            else if (key == "notes") { if (!ar->notes.empty()) ar->notes += ' '; ar->notes += val; }
            else if (key == "event") { MegaEvent ev; std::string why; if (!parseMegaEvent(val, ev, why)) return fail(why.c_str()); ar->events.push_back(ev); }
            else if (key == "art") { if (!ar->art.empty()) ar->art += ' '; ar->art += val; }
            else return fail("an encounter area has no line \"" + key + "\" (known: at, kind, look, creatures, gold, items, text, notes, art)");
            continue;
        }
        if (lv) {
            if (key == "squares" || key == "feet") { head += key + ": " + val + "\n"; continue; }
            if (key == "trace") { lv->trace = val; continue; }
            return fail("a level has no line \"" + key + "\" (known: squares, feet, trace, then \"map\" and the drawing, then its areas)");
        }
        if (key == "megadungeon" || key == "name") md.name = val;
        else if (key == "theme") { const int k = megaThemeKind(val); if (k < 0) return fail("theme: is one of ruin, mine, castle, tower, cave"); md.theme = vl; if (!underSet) md.kind = k; }
        else if (key == "under") { const int k = mapKindOf(val); if (k < 0) return fail("under: is one of dungeon, cave, tower, castle, mine"); md.kind = k; underSet = true; }
        else if (key == "danger") { md.danger = vl == "unsafe" ? SD_UNSAFE : vl == "risky" ? SD_RISKY : vl == "deadly" ? SD_DEADLY : -1; if (md.danger < 0) return fail("danger: is unsafe, risky or deadly"); }
        else if (key == "table") { md.table = vl == "cave" ? ST_CAVE : vl == "tomb" ? ST_TOMB : vl == "tunnels" ? ST_TUNNELS : vl == "ruins" ? ST_RUINS : -2; if (md.table == -2) return fail("table: is cave, tomb, tunnels or ruins"); }
        else if (key == "fixed") { if (vl != "yes" && vl != "no") return fail("fixed: is yes or no"); md.fixed = vl == "yes"; }
        else if (key == "rest") { if (vl != "rolled" && vl != "empty") return fail("rest: is rolled or empty"); md.restRolled = vl == "rolled"; }
        else if (key == "story") { if (!md.story.empty()) md.story += ' '; md.story += val; }
        else if (key == "reference") md.refs.push_back(val);
        else if (key == "art") { if (!md.art.empty()) md.art += ' '; md.art += val; }
        else if (key == "wandering") {                  // "1d4 rust monster", "2 gargoyle", "ghoul": one line of the place's own table
            MegaWander w; const char* c = val.c_str(); int n = 0, sd = 0, used = 0;
            if (sscanf(c, "%dd%d%n", &n, &sd, &used) == 2 && n > 0 && sd > 0) { w.dice = n; w.sides = sd; w.add = 0; c += used; }
            else if (sscanf(c, "%d%n", &n, &used) == 1 && n > 0) { w.add = n; c += used; }
            w.creature = trim(c);
            const size_t sc = w.creature.find(';'); if (sc != std::string::npos) { w.note = trim(w.creature.substr(sc + 1)); w.creature = trim(w.creature.substr(0, sc)); }
            for (char& ch : w.creature) ch = (char)std::toupper((unsigned char)ch);
            if (w.creature.empty()) return fail("wandering: reads like \"1d4 giant rat\"");
            md.wander.push_back(w);
        }
        else if (key == "creature") {                   // "metallic sister = animated armor": a creature of the key played by one the bestiary has
            const size_t eq = val.find('=');
            if (eq == std::string::npos) return fail("creature: reads like \"metallic sister = animated armor\"");
            md.standIns.push_back({ trim(val.substr(0, eq)), trim(val.substr(eq + 1)) });
        }
        else if (key == "pen" || key == "cave pen") { (key == "pen" ? md.pen : md.cavePen) = val; }       // how the creator draws the map; nothing the game builds
        else return fail("the head has no line \"" + key + "\" (known: megadungeon, theme, under, danger, table, fixed, rest, story, art, pen, cave pen, wandering, creature, reference, level)");
    }
    if (md.name.empty()) { err = "the file has no \"megadungeon: name\" line"; return false; }
    if (md.levels.empty()) { err = "the mega dungeon has no levels"; return false; }
    uint32_t h = mixs(0x4D454741u, md.theme);
    h = mixu(h ^ (uint32_t)md.kind ^ ((uint32_t)md.danger << 8) ^ ((uint32_t)(md.table + 1) << 12) ^ (md.restRolled ? 0x10000u : 0u));
    h = mixs(h, md.name);
    for (size_t i = 0; i < md.levels.size(); ++i) {
        MegaLevel& L = md.levels[i];
        const std::string at = "level " + std::to_string(i + 1) + (L.name.empty() ? "" : " (" + L.name + ")") + ": ";
        if (L.grid.W == 0) { err = at + "it has no drawing"; return false; }
        if (i + 1 < md.levels.size() && L.grid.exitX < 0) { err = at + "it has no stair down to the next level (an X square)"; return false; }
        if (i + 1 == md.levels.size()) L.grid.exitX = L.grid.exitY = -1;
        if (i > 0 && L.grid.entX < 0) { err = at + "it has no way in (an E square) for the stair from the level above"; return false; }
        std::vector<GridRoom> keyed;
        for (const MegaArea& a : L.areas) {
            if (a.x1 <= a.x0) { err = at + "area " + std::to_string(a.key) + " has no \"at:\" line"; return false; }
            keyed.push_back({ a.x0, a.y0, a.x1, a.y1, 0, false, a.key });
        }
        std::string e;
        if (!planGrid(L.grid, L.plan, e, &keyed, md.restRolled ? 14 : 0)) { err = at + e; return false; }
        h = mixs(h, writeGridText(L.grid)); h = mixs(h, L.name);
        for (const MegaArea& a : L.areas) {
            // what an area is built as: its kind, or what its contents make it
            h = mixu(h ^ (uint32_t)a.key); h = mixu(h ^ (uint32_t)(a.x0 + a.y0 * 256 + a.x1 * 65536)); h = mixu(h ^ (uint32_t)(a.y1 * 16 + a.type + 2)); h = mixu(h ^ (uint32_t)(a.look * 977)); for (const MegaGroup& g : a.creatures) if (g.x >= 0) h = mixu(h ^ (uint32_t)(g.x * 4099 + g.y + 17));
            h = mixu(h ^ (a.creatures.empty() ? 0u : 1u) ^ (a.gold > 0 || !a.items.empty() ? 2u : 0u));
        }
    }
    md.shape = h ? h : 1u;
    return true;
}

const std::vector<MegaDungeon>& megaDungeons() {
    if (gLoaded) return gMegas;
    gLoaded = true;
    namespace fs = std::filesystem;
    std::vector<std::string> dirs;
    if (const char* e = std::getenv("VX_MEGA")) dirs.push_back(e);
    else { dirs.push_back("megadungeons"); dirs.push_back("../megadungeons"); }
    std::error_code ec;
    for (const std::string& d : dirs) {
        if (!fs::is_directory(d, ec)) continue;
        std::vector<std::string> files;
        for (const auto& e : fs::directory_iterator(d, ec)) {
            if (e.is_directory(ec)) { const fs::path f = e.path() / "mega.txt"; if (fs::is_regular_file(f, ec)) files.push_back(f.string()); }
            else if (e.is_regular_file(ec) && lower(e.path().extension().string()) == ".txt" && lower(e.path().filename().string()) != "readme.txt") files.push_back(e.path().string());
        }
        std::sort(files.begin(), files.end());
        for (const std::string& f : files) {
            std::ifstream in(f, std::ios::binary);
            std::stringstream ss; ss << in.rdbuf();
            MegaDungeon md; std::string err;
            if (!parseMega(ss.str(), md, err)) { printf("[mega] %s is not used: %s\n", f.c_str(), err.c_str()); continue; }
            md.file = f;
            gMegas.push_back(std::move(md));
        }
        break;
    }
    return gMegas;
}

void setMegaChoice(const std::string& name) { gChoice = name; }

const std::vector<const MegaDungeon*>& megasFor(uint32_t seed) {
    static std::map<std::pair<uint32_t, std::string>, std::vector<const MegaDungeon*>> cache;
    const std::vector<MegaDungeon>& all = megaDungeons();
    std::string want = gChoice;
    if (want.empty()) if (const char* e = std::getenv("VX_MEGA_PICK")) want = e;
    const auto key = std::make_pair(seed, want);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    std::vector<const MegaDungeon*>& out = cache[key];
    if (lower(want) == "none" || all.empty()) return out;
    if (!want.empty()) {
        const std::string w = lower(want);
        for (const MegaDungeon& m : all) if (lower(m.name) == w) { out.push_back(&m); return out; }
        for (const MegaDungeon& m : all) {
            const std::filesystem::path p(m.file);
            const std::string folder = lower(p.filename() == "mega.txt" ? p.parent_path().filename().string() : p.stem().string());
            if (folder == w || lower(m.name).rfind(w, 0) == 0) { out.push_back(&m); return out; }
        }
        static bool told = false;
        if (!told) { told = true; printf("[mega] no saved mega dungeon is called \"%s\": the seed picks\n", want.c_str()); }
    }
    std::vector<const MegaDungeon*> rest;
    for (const MegaDungeon& m : all) (m.fixed ? out : rest).push_back(&m);          // the fixed ones are in every world
    if (!rest.empty()) out.push_back(rest[mixu(seed ^ 0x4D47u) % rest.size()]);       // and one of the others, by the seed
    return out;
}
const MegaDungeon* megaFor(uint32_t seed) { const auto& v = megasFor(seed); return v.empty() ? nullptr : v[0]; }

uint32_t megaHash(uint32_t seed) {
    uint32_t h = 0;
    for (const MegaDungeon* m : megasFor(seed)) h = h ? mixu(h ^ m->shape) : m->shape;
    return h;
}

}  // namespace worldgen
