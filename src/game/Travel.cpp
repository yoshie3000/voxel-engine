#include "game/Travel.h"
#include <algorithm>

namespace rpg {

namespace {
// A line of a d100 table: the range it covers and up to two parties, each N dice of M sides (N = 0: exactly M).
struct Line { uint8_t lo, hi; const char* a; uint8_t an, am; const char* b; uint8_t bn, bm; };
#define ONE(lo, hi, a, n, m) { lo, hi, a, n, m, nullptr, 0, 0 }
// Only the lines whose creatures the game has are listed; 98-99 (roll twice and combine) is handled in rollEncounter.
// Where a line names a mount, a prisoner or prey the game has no model for, the party that faces the hero is kept.
const Line kForest[] = {
    ONE(1, 1, "GIANT SPIDER", 3, 6),
    { 4, 5, "BOAR", 1, 6, "CENTAUR", 2, 4 },
    ONE(6, 7, "ELF", 2, 6),
    ONE(8, 9, "PANTHER", 0, 1),
    ONE(10, 11, "GIANT WASP", 2, 6),
    ONE(16, 17, "APE", 2, 4),
    ONE(22, 23, "BADGER", 1, 4),
    { 26, 27, "GOBLIN", 1, 6, "WORG", 1, 6 },
    ONE(30, 31, "ELF", 2, 4),
    ONE(34, 35, "FAIRY", 1, 6),
    ONE(36, 37, "VIOLET FUNGUS", 2, 20),
    ONE(38, 39, "WOLF", 2, 6),
    ONE(40, 41, "GIANT SPIDER", 1, 6),
    ONE(48, 49, "ORC", 2, 4),
    ONE(68, 69, "ORC", 2, 6),
    { 72, 73, "GIANT FROG", 1, 4, "STINGBAT", 1, 6 },
    ONE(80, 81, "GOBLIN", 2, 6),
    ONE(82, 83, "KNIGHT", 2, 4),
    ONE(90, 91, "BERSERKER", 2, 20),
};
const Line kGrassland[] = {
    ONE(4, 5, "WOLF", 2, 6),
    ONE(8, 9, "GIANT DUNG BEETLE", 1, 4),
    ONE(24, 25, "VELOCIRAPTOR", 2, 6),
    ONE(28, 29, "GNOLL", 3, 6),
    ONE(36, 37, "ORC", 0, 1),
    { 40, 41, "BERSERKER", 3, 6, "HORSE", 1, 4 },
    { 46, 47, "GNOLL", 2, 4, "GNOLL", 0, 2 },
    ONE(48, 49, "BOAR", 1, 4),
    { 50, 53, "BANDIT", 2, 6, "HORSE", 1, 4 },
    ONE(58, 59, "LION", 2, 4),
    ONE(60, 61, "PEASANT", 2, 20),
    ONE(64, 65, "PEGASUS", 2, 4),
    ONE(72, 73, "ANKHEG", 1, 4),
    ONE(80, 81, "GNOLL", 2, 6),
    ONE(90, 91, "BERSERKER", 2, 12),
};
const Line kSwamp[] = {
    { 4, 5, "GIANT FROG", 2, 4, "STINGBAT", 3, 6 },
    ONE(10, 11, "ZOMBIE", 2, 8),
    ONE(14, 15, "LIZARDFOLK", 2, 6),
    ONE(16, 17, "GNOLL", 0, 1),
    ONE(20, 21, "GNOLL", 2, 4),
    ONE(22, 23, "APE", 2, 6),
    { 28, 29, "LIZARDFOLK", 2, 6, "ELF", 2, 4 },
    ONE(34, 35, "GIANT LEECH", 1, 8),
    ONE(40, 41, "GIANT RAT", 2, 6),
    ONE(42, 43, "KNIGHT", 0, 1),
    ONE(46, 47, "MUSHROOMFOLK", 3, 6),
    ONE(56, 57, "GIANT SPIDER", 1, 6),
    ONE(58, 59, "COCKATRICE", 2, 4),
    ONE(70, 71, "ELF", 3, 6),
    ONE(80, 81, "GRAY OOZE", 0, 1),
    ONE(82, 83, "GIANT FROG", 0, 1),
};
const Line kRiver[] = {
    ONE(4, 5, "PEASANT", 3, 6),
    ONE(24, 25, "BANDIT", 3, 6),
    ONE(26, 27, "LION", 2, 8),
    ONE(28, 29, "HIPPOGRIFF", 0, 1),
    ONE(30, 31, "GOBLIN", 2, 6),
    ONE(32, 33, "APE", 2, 4),
    ONE(34, 35, "CENTAUR", 2, 4),
    ONE(48, 49, "FAIRY", 1, 4),
    ONE(50, 53, "LIZARDFOLK", 2, 6),
    ONE(56, 57, "GLADIATOR", 0, 1),
    ONE(60, 61, "PEASANT", 3, 6),
    ONE(68, 69, "GIANT LEECH", 2, 6),
    { 72, 73, "MASTIFF", 3, 6, "ELF", 0, 1 },
    ONE(78, 79, "STINGBAT", 2, 4),
    ONE(84, 85, "HORSE", 3, 6),
    ONE(86, 87, "KOBOLD SORCERER", 0, 1),
    { 88, 89, "CULTIST", 2, 4, "LIZARDFOLK", 2, 6 },
    ONE(94, 95, "GIANT FROG", 3, 8),
};
const Line kMountain[] = {
    ONE(8, 9, "GOBLIN", 2, 6),
    ONE(10, 11, "BANDIT", 2, 4),
    ONE(22, 23, "HOBGOBLIN", 3, 6),
    { 28, 29, "GOBLIN", 1, 6, "PEASANT", 2, 4 },
    ONE(30, 31, "ORC", 3, 6),
    ONE(34, 35, "HARPY", 2, 4),
    ONE(42, 43, "PEASANT", 0, 1),
    ONE(44, 45, "WILL-O'-WISP", 0, 1),
    ONE(46, 47, "BERSERKER", 2, 6),
    ONE(48, 49, "ETTERCAP", 0, 1),
    { 50, 53, "BEASTMAN", 2, 4, "SOLDIER", 1, 4 },
    ONE(58, 59, "APE", 2, 4),
    ONE(62, 63, "SOLDIER", 2, 6),
    { 72, 73, "GOBLIN", 2, 4, "COCKATRICE", 0, 1 },
    ONE(90, 91, "KNIGHT", 0, 1),
};
const Line kCave[] = {
    ONE(2, 3, "MUSHROOMFOLK", 1, 6), ONE(4, 5, "DEEP GNOME", 2, 4), ONE(6, 7, "GNOLL", 2, 6), ONE(8, 9, "GIANT FROG", 0, 1),
    ONE(10, 11, "GHOUL", 1, 6), ONE(16, 17, "BEASTMAN", 2, 6), ONE(20, 21, "BUGBEAR", 2, 4), ONE(22, 23, "ORC", 2, 6),
    ONE(26, 27, "DROW", 2, 4), ONE(34, 35, "DUERGAR", 1, 6), ONE(40, 41, "GIANT SPIDER", 1, 6), ONE(44, 45, "DARKMANTLE", 1, 6),
    ONE(50, 53, "ETTERCAP", 1, 6), { 56, 57, "DROW", 2, 6, "BUGBEAR", 2, 4 }, ONE(58, 59, "GOBLIN", 2, 8),
    ONE(64, 65, "VIOLET FUNGUS", 2, 6), ONE(72, 73, "GOBLIN", 1, 6), ONE(84, 85, "STINGBAT", 1, 6),
    { 88, 89, "LIZARDFOLK", 1, 8, "GIANT CENTIPEDE", 1, 6 }, ONE(90, 91, "SOLDIER", 2, 4),
};
const Line kTomb[] = {
    ONE(8, 9, "WERERAT", 2, 4), ONE(10, 11, "SCARAB SWARM", 0, 1), ONE(14, 15, "ROT FLOWER", 1, 6),
    { 20, 21, "WIGHT", 0, 1, "SKELETON", 3, 12 }, ONE(24, 25, "PEASANT", 3, 6), ONE(32, 33, "SHADOW", 2, 4),
    ONE(34, 35, "ORC", 2, 4), ONE(48, 49, "THIEF", 2, 6), { 50, 53, "ZOMBIE", 3, 8, "BANDIT", 0, 1 },
    ONE(56, 57, "GHOUL", 2, 4), ONE(60, 61, "ZOMBIE", 2, 6), ONE(70, 71, "CULTIST", 2, 6), ONE(78, 79, "GHOUL", 0, 1),
    ONE(80, 81, "ZOMBIE", 3, 6), ONE(82, 83, "SERAPH", 0, 1), ONE(84, 85, "ACOLYTE", 2, 4), ONE(90, 91, "WIGHT", 0, 1),
};
const Line kTunnels[] = {
    ONE(6, 7, "DUERGAR", 2, 4), ONE(8, 9, "DROW", 2, 6), ONE(10, 11, "GIANT SPIDER", 2, 6), ONE(16, 17, "GIANT LEECH", 2, 4),
    { 20, 21, "MUSHROOMFOLK", 2, 8, "DEEP GNOME", 2, 4 }, ONE(32, 33, "DUERGAR", 2, 12), ONE(34, 35, "STRANGLER", 0, 1),
    ONE(46, 47, "COCKATRICE", 2, 6), ONE(48, 49, "GIANT BAT", 2, 6), ONE(58, 59, "DARKMANTLE", 2, 12),
    ONE(60, 61, "MUSHROOMFOLK", 2, 20), ONE(62, 63, "DEEP GNOME", 0, 1), ONE(78, 79, "GHOUL", 3, 6), ONE(86, 87, "SHADOW", 0, 1),
    { 88, 89, "DROW", 2, 6, "LIZARDFOLK", 3, 6 }, ONE(90, 91, "SOLDIER", 2, 6),
};
const Line kRuins[] = {
    ONE(10, 11, "ANIMATED ARMOR", 0, 1), ONE(16, 17, "GOBLIN", 0, 1), ONE(20, 21, "HOBGOBLIN", 2, 4), ONE(22, 23, "SKELETON", 2, 4),
    ONE(24, 25, "GIANT DUNG BEETLE", 1, 4), ONE(30, 31, "BANDIT", 2, 4), ONE(32, 33, "GOBLIN", 0, 3),
    { 34, 35, "BEASTMAN", 2, 6, "GIANT CENTIPEDE", 0, 1 }, ONE(40, 41, "SCARAB SWARM", 0, 1), ONE(46, 47, "STRANGLER", 0, 1),
    ONE(60, 61, "GOBLIN", 3, 4), ONE(62, 63, "SOLDIER", 2, 4), ONE(64, 65, "GIANT WASP", 2, 4), ONE(68, 69, "SPIDER SWARM", 0, 1),
    ONE(72, 73, "GOBLIN", 1, 6), ONE(74, 75, "GIANT BAT", 2, 4), ONE(76, 77, "ETTERCAP", 0, 1), ONE(78, 79, "CULTIST", 1, 6),
    ONE(82, 83, "DEEP GNOME", 0, 1), ONE(88, 89, "DARKMANTLE", 0, 2),
};
#undef ONE
struct Table { const Line* l; int n; };
#define TAB(t) { t, (int)(sizeof(t) / sizeof(Line)) }
const Table kTables[TE_COUNT + SI_COUNT] = {
    TAB(kGrassland), TAB(kForest), TAB(kSwamp), TAB(kRiver), TAB(kMountain), TAB(kCave), TAB(kTomb), TAB(kTunnels), TAB(kRuins) };
#undef TAB

const Line* lineFor(int terrain, int roll) {
    const Table& t = kTables[terrain];
    for (int i = 0; i < t.n; ++i) if (roll >= t.l[i].lo && roll <= t.l[i].hi) return &t.l[i];
    return nullptr;
}
void addBand(Encounter& e, const char* name, int n, int m, Rng& d) {
    if (!name || e.bands >= 4) return;
    int id = creatureByName(name);
    if (id < 0) return;
    e.band[e.bands++] = { id, n == 0 ? m : d.dice(n, m) };
}
}  // namespace

const char* terrainName(int t) { static const char* n[TE_COUNT] = { "PLAINS", "FOREST", "SWAMP", "RIVERSIDE", "MOUNTAINS" }; return n[t < 0 || t >= TE_COUNT ? 0 : t]; }
const char* dangerName(int d) { static const char* n[4] = { "SAFE", "UNSAFE", "RISKY", "DEADLY" }; return n[d & 3]; }
int checkHours(int danger) { return danger == DG_UNSAFE ? 3 : (danger == DG_RISKY ? 2 : (danger == DG_DEADLY ? 1 : 0)); }

bool Rest::sleep(float hours, int every, Rng& d, float& slept) {
    slept = 0;
    while (hours > 1e-6f && left > 0) {
        float step = std::min(hours, left);
        if (every > 0) step = std::min(step, std::max(0.f, (float)every - sinceCheck));
        left -= step; hours -= step; slept += step; sinceCheck += step;
        if (left < 1e-4f) { left = 0; return false; }          // the last hour ends the rest: nothing comes at the moment of waking
        if (every > 0 && sinceCheck >= (float)every - 1e-4f) {
            sinceCheck = 0;
            if (encounterCheck(d)) return true;
        }
    }
    return false;
}

int rollDistance(Rng& d) { int r = d.die(6); return r == 1 ? DI_CLOSE : (r <= 4 ? DI_NEAR : DI_FAR); }
int rollActivity(Rng& d) {
    int r = d.dice(2, 6);
    return r <= 4 ? AC_HUNTING : (r <= 6 ? AC_EATING : (r <= 8 ? AC_NESTING : (r <= 10 ? AC_SOCIAL : (r == 11 ? AC_GUARDING : AC_SLEEPING))));
}
int rollAttitude(Rng& d, int chaMod, bool alwaysHostile) {
    if (alwaysHostile) return AT_HOSTILE;
    int r = d.dice(2, 6) + chaMod;
    return r <= 6 ? AT_HOSTILE : (r <= 8 ? AT_SUSPICIOUS : (r == 9 ? AT_NEUTRAL : (r <= 11 ? AT_CURIOUS : AT_FRIENDLY)));
}
const char* activityName(int a) { static const char* n[6] = { "HUNTING", "EATING", "NESTING", "AT PLAY", "ON GUARD", "ASLEEP" }; return n[a < 0 || a > 5 ? 0 : a]; }
const char* attitudeName(int a) { static const char* n[5] = { "HOSTILE", "SUSPICIOUS", "NEUTRAL", "CURIOUS", "FRIENDLY" }; return n[a < 0 || a > 4 ? 0 : a]; }

int biomeTerrain(int biome) { return biome == 2 ? TE_FOREST : (biome == 3 ? TE_MOUNTAIN : (biome == 4 ? TE_SWAMP : TE_GRASSLAND)); }
int biomeTable(int biome, bool waterside, Rng& d) { return waterside && d.die(6) <= 3 ? (int)TE_RIVER : biomeTerrain(biome); }
bool rollResidents(int table, Rng& d, Band out[2], int& bands, int& roll) {
    bands = 0; roll = 0;
    if (table < 0 || table >= TE_COUNT + SI_COUNT) return false;
    for (int tries = 0; tries < 40; ++tries) {
        int r = d.die(100);
        const Line* l = r == 98 || r == 99 ? nullptr : lineFor(table, r);
        if (!l) continue;
        Encounter e;
        addBand(e, l->a, l->an, l->am, d);
        addBand(e, l->b, l->bn, l->bm, d);
        if (e.bands == 0) continue;
        for (int i = 0; i < e.bands && i < 2; ++i) out[bands++] = e.band[i];
        roll = r;
        return true;
    }
    return false;
}
bool onTable(int table, int creature) {
    if (table < 0 || table >= TE_COUNT + SI_COUNT || creature < 0) return false;
    const Table& t = kTables[table];
    for (int i = 0; i < t.n; ++i) for (const char* n : { t.l[i].a, t.l[i].b }) if (n && creatureByName(n) == creature) return true;
    return false;
}

namespace { bool rollTable(int terrain, Rng& d, int chaMod, Encounter& out); }
bool rollEncounter(int terrain, Rng& d, int chaMod, Encounter& out) {
    if (terrain < 0 || terrain >= TE_COUNT) terrain = TE_GRASSLAND;
    return rollTable(terrain, d, chaMod, out);
}
bool rollSiteEncounter(int siteType, Rng& d, int chaMod, Encounter& out) {
    if (siteType < 0 || siteType >= SI_COUNT) siteType = SI_RUINS;
    return rollTable(TE_COUNT + siteType, d, chaMod, out);
}
TrapRule trapRule(int danger, bool deadly) {
    int band = danger <= DG_UNSAFE ? 0 : (danger == DG_RISKY ? 1 : 2);
    if (deadly && band < 2) ++band;                       // a deadly trap strikes like one of the next danger
    static const TrapRule r[3] = { { 9, 1, 6 }, { 12, 2, 8 }, { 15, 3, 10 } };
    return r[band];
}
namespace {
bool rollTable(int terrain, Rng& d, int chaMod, Encounter& out) {
    out = Encounter();
    // one line the game can show; 98-99 asks for two, combined (and is itself rolled again if it comes up for either)
    auto one = [&](bool allowTwo, bool& two) {
        two = false;
        for (int tries = 0; tries < 40; ++tries) {
            int roll = d.die(100);
            if (roll == 98 || roll == 99) { if (allowTwo) { two = true; return roll; } continue; }
            const Line* l = lineFor(terrain, roll);
            if (!l) continue;
            addBand(out, l->a, l->an, l->am, d);
            addBand(out, l->b, l->bn, l->bm, d);
            return roll;
        }
        return 0;
    };
    bool two = false;
    out.roll = one(true, two);
    if (two) { bool x; one(false, x); one(false, x); }
    if (out.bands == 0) return false;
    out.distance = rollDistance(d);
    out.activity = rollActivity(d);
    bool undead = false;
    for (int i = 0; i < out.bands; ++i) undead = undead || creature(out.band[i].creature).foe.undead;
    out.attitude = rollAttitude(d, chaMod, undead);
    out.treasure = d.die(2) == 1;
    return true;
}
}  // namespace

int tableLines(int terrain) { return terrain < 0 || terrain >= TE_COUNT + SI_COUNT ? 0 : kTables[terrain].n; }
bool tableLine(int terrain, int i, int& lo, int& hi, const char*& a, const char*& b) {
    if (i < 0 || i >= tableLines(terrain)) return false;
    const Line& l = kTables[terrain].l[i];
    lo = l.lo; hi = l.hi; a = l.a; b = l.b;
    return true;
}

}  // namespace rpg
