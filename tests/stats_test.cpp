// Checks of the character rules that need no window: build target voxel_stats_test.
#include "game/Stats.h"
#include "game/Bestiary.h"
#include "game/Travel.h"
#include "game/TownRules.h"
#include "world/SitePlan.h"
#include "world/SiteMap.h"
#include "world/GridMap.h"
#include "world/MegaDungeon.h"
#include "world/WorldMap.h"
#include "world/Overland.h"
#include "core/Noise.h"
#include "game/DoorRules.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <algorithm>
#include <string>
#include <vector>
using namespace rpg;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

int main() {
    const int want[19] = { 0, 0, 0, -4, -3, -3, -2, -2, -1, -1, 0, 0, 1, 1, 2, 2, 3, 3, 4 };
    for (int s = 3; s <= 18; ++s) CHECK(modifier(s) == want[s]);

    Rng rng; rng.s = 4242;
    for (int trial = 0; trial < 2000; ++trial) {
        for (int c = 0; c < CLASS_COUNT; ++c) {
            Sheet s; s.create(c, rng);
            static const int prime[] = { STR, INT, DEX, WIS };
            for (int a = 0; a < ABILITY_COUNT; ++a) { CHECK(s.score[a] >= 3 && s.score[a] <= 18); CHECK(s.score[a] <= s.score[prime[c]]); }
            CHECK(s.maxHp >= 1 && s.level == 1 && s.xp == 0);
            CHECK(s.talents.size() + s.pending.size() >= 1);
            int hp = s.maxHp, levels = 0;
            for (int k = 0; k < 400; ++k) {
                int g = s.addXp(3, rng);
                levels += g;
                if (g) { CHECK(s.maxHp > hp); hp = s.maxHp; }
                CHECK(s.level == kMaxLevel || s.xp < s.xpToNext());
            }
            CHECK(s.level == kMaxLevel && levels == 9 && s.xp == 0);
            s.chooseForMe();
            CHECK(s.pending.empty());
            CHECK(s.talents.size() >= 5);          // levels 1, 3, 5, 7, 9 (a double six counts twice)
            for (int a = 0; a < ABILITY_COUNT; ++a) CHECK(s.score[a] <= 18);
            CHECK(s.armorClass() >= 6 && s.armorClass() <= 25);
            // rolls
            for (int k = 0; k < 20; ++k) {
                Roll r = s.strike(ACT_MELEE, false, 12, rng);
                CHECK(r.d20 >= 1 && r.d20 <= 20);
                CHECK(r.miss ? r.damage == 0 : (r.hp >= 1 && r.damage == r.hp * kHpScale));
                CHECK(r.crit == (r.d20 == 20));
                CHECK(r.miss == (r.d20 == 1 || (r.d20 != 20 && r.total < 12)));
                for (int kind = 1; kind <= 4; ++kind) {
                    Roll q = foeAttack(kind, s.armorClass(), rng);
                    CHECK(q.damage >= 0 && q.damage <= 200.f && (q.miss == (q.damage == 0)));
                }
            }
            // spells: exactly what the level allows once every choice is made, and only the caster's own
            for (int tier = 1; tier <= kSpellTiers; ++tier) {
                int have = s.knownInTier(tier) - s.extraSpells[tier - 1], most = 0;
                for (int i = 0; i < SPELL_COUNT; ++i) if (i != SP_TURN_UNDEAD && spell(i).tier == tier && (spell(i).classes >> c & 1)) ++most;
                CHECK(have == std::min(spellsKnownAt(c, s.level, tier), most - s.extraSpells[tier - 1]) || (!s.caster() && have == 0));
            }
            for (int i = 0; i < SPELL_COUNT; ++i) if (s.knows(i)) CHECK(spell(i).classes >> c & 1);
            CHECK(s.knows(SP_TURN_UNDEAD) == (c == PRIEST));
            if (s.caster()) for (int k = 0; k < 20; ++k) {
                Cast cr = s.castRoll(SP_LIGHT, rng);
                CHECK(cr.need == 11 && cr.ok == (cr.d20 == 20 || (cr.d20 != 1 && cr.total >= 11)));
                CHECK(s.spellRoll(c == WIZARD ? SP_MAGIC_MISSILE : SP_CURE_WOUNDS, rng) >= 1);
            }
        }
    }
    // a 20 doubles the weapon's dice only: a level 1 fighter's sword is 1d8+1, so 2d8+1 at most
    { Sheet f; f.create(FIGHTER, rng); f.mastery = 1; int top = 0; for (int i = 0; i < 4000; ++i) { Roll r = f.strike(ACT_MELEE, false, 5, rng); if (r.crit) { CHECK(r.hp >= 3 && r.hp <= 17); top = std::max(top, r.hp); } else if (!r.miss) CHECK(r.hp <= 9); } CHECK(top == 17); }
    // a new wizard knows three spells of the first tier, a new priest two and turn undead
    { Sheet w; w.create(WIZARD, rng); CHECK(w.knownInTier(1) - w.extraSpells[0] == 3 && w.knows(SP_MAGIC_MISSILE) && w.knows(SP_LIGHT)); Sheet q; q.create(PRIEST, rng); CHECK(q.knownInTier(1) == 2 && q.knows(SP_TURN_UNDEAD) && q.knows(SP_LIGHT)); }
    // magic missile is cast with the better of two dice: it fails far less often than burning hands
    { Sheet w; w.create(WIZARD, rng); int a = 0, b = 0; for (int i = 0; i < 4000; ++i) { a += w.castRoll(SP_MAGIC_MISSILE, rng).ok; b += w.castRoll(SP_BURNING_HANDS, rng).ok; } CHECK(a > b + 200); }
    // a thief's blow from the shadows is always worth more dice
    { Sheet t; t.create(THIEF, rng); int n, sides, flat, n2; t.damageDice(ACT_MELEE, false, n, sides, flat); t.damageDice(ACT_MELEE, true, n2, sides, flat); CHECK(n2 > n); }
    // treasure: the low table is mostly normal finds, some poor, a few fabulous
    {
        int xp[4] = {}, gp = 0, N = 20000;
        for (int i = 0; i < N; ++i) { Treasure t = rollTreasure(1, rng); CHECK(!t.name.empty() && (t.xp == 0 || t.xp == 1 || t.xp == 3)); ++xp[t.xp]; gp += t.gp; }
        CHECK(xp[0] > N * 0.15 && xp[0] < N * 0.27 && xp[3] > N * 0.07 && xp[3] < N * 0.11 && xp[1] > N * 0.6);
        CHECK(gp / N > 20 && gp / N < 45);
        int hi = 0; for (int i = 0; i < N; ++i) hi += rollTreasure(5, rng).gp;
        CHECK(hi / N > 50);
        Sheet s; s.create(FIGHTER, rng);
        s.pack.items.clear();
        const int purse = s.gold;
        Treasure t{ "TEST", 30, 3 };
        int gained = 0; for (int i = 0; i < 4; ++i) gained += s.collect(t, rng);
        // a treasure is carried, a slot each, until it is sold; only loose coins go straight into the purse
        CHECK(gained == 1 && s.level == 2 && s.xp == 2 && s.gold == purse && s.pack.valuablesGp() == 120 && s.finds.size() == 4);
        CHECK(s.slotsUsed() == 4);
        Treasure coppers{ "LOOSE COPPERS", 2, 0 };
        s.collect(coppers, rng);
        CHECK(s.gold == purse + 2 && s.slotsUsed() == 4);
    }
    // gear slots: as many as the Strength score or ten, whichever is more; small things share a slot
    {
        CHECK(Pack::capacity(8) == 10 && Pack::capacity(10) == 10 && Pack::capacity(16) == 16);
        CHECK(Pack::coinSlots(0) == 0 && Pack::coinSlots(100) == 0 && Pack::coinSlots(101) == 1 && Pack::coinSlots(200) == 1 && Pack::coinSlots(201) == 2);
        Pack p;
        p.add(IT_TORCH, 2); CHECK(p.used(0) == 2);
        p.add(IT_ARROWS, 20); CHECK(p.used(0) == 3);
        CHECK(p.extraSlots(IT_ARROWS, 1) == 1 && p.extraSlots(IT_TORCH, 1) == 1);
        p.remove(IT_ARROWS, 5); CHECK(p.count(IT_ARROWS) == 15 && p.used(0) == 3 && p.extraSlots(IT_ARROWS, 5) == 0);
        p.add(IT_RATIONS, 3); CHECK(p.used(0) == 4);
        p.add(IT_RATIONS, 1); CHECK(p.used(0) == 5);
        p.add(IT_PLATE, 1); CHECK(p.used(0) == 8);
        p.add(IT_MAIL, 1); CHECK(p.used(0) == 10);
        CHECK(!p.fits(IT_TORCH, 1, 0, 10) && p.fits(IT_TORCH, 1, 0, 11) && !p.fits(IT_TORCH, 1, 150, 11));
        CHECK(p.fits(IT_RATIONS, 2, 0, 10) && !p.fits(IT_RATIONS, 3, 0, 10));
        CHECK(!p.remove(IT_TORCH, 3) && p.count(IT_TORCH) == 2 && p.remove(IT_TORCH, 2) && p.count(IT_TORCH) == 0 && p.used(0) == 8);
        p.addValuable("GOLD NECKLACE", 10); CHECK(p.used(0) == 9 && p.valuablesGp() == 10);
        // every calling's starting gear fits whatever the Strength, and always holds fire and two torches
        for (int c = 0; c < CLASS_COUNT; ++c) for (int str = 3; str <= 18; ++str) {
            Pack q; startingGear(q, c, str, 53);
            CHECK(q.used(53) <= Pack::capacity(str) && q.count(IT_FLINT) == 1 && q.count(IT_TORCH) == 2 && q.count(IT_RATIONS) == 3);
        }
        for (int i = 0; i < 200; ++i) {
            Sheet s; s.create(i % CLASS_COUNT, rng);
            CHECK(s.geared && s.gold >= 3 && s.gold <= 53 && s.slotsUsed() <= s.slotsMax());
            Treasure t{ "IDOL", 40, 1 };
            int taken = 0;
            while (s.canCarry(t) && taken < 30) { s.collect(t, rng); ++taken; }
            CHECK(taken == s.slotsMax() - (s.slotsUsed() - taken) && s.slotsUsed() == s.slotsMax());
        }
        // the purse
        Sheet s; s.gold = 2; s.silver = 3;
        CHECK(s.purseSp() == 23 && !s.pay(24) && s.pay(5) && s.gold == 1 && s.silver == 8);
        s.earn(15); CHECK(s.gold == 3 && s.silver == 3);
    }
    // light: a torch burns an hour and is gone, a lantern drinks a flask an hour, fire needs flint and steel
    {
        Pack p; Lights l;
        CHECK(toggleLight(p, l) == LE_NOTHING);
        p.add(IT_TORCH, 2);
        CHECK(toggleLight(p, l) == LE_NO_FLINT && p.count(IT_TORCH) == 2);
        p.add(IT_FLINT, 1);
        CHECK(toggleLight(p, l) == LE_TORCH_LIT && l.torchLit && p.count(IT_TORCH) == 1 && lightReach(l) == kNear);
        CHECK(burnLights(p, l, 1800.f) == LE_NONE && l.torchLit);
        CHECK(toggleLight(p, l) == LE_PUT_OUT && !l.any() && lightReach(l) == 0);
        CHECK(burnLights(p, l, 5000.f) == LE_NONE && l.torchT == 1800.f);          // a torch put out keeps what is left of it
        CHECK(toggleLight(p, l) == LE_TORCH_LIT && p.count(IT_TORCH) == 1);        // and is the one lit next
        CHECK(burnLights(p, l, 1801.f) == LE_TORCH_SPENT && !l.any());
        CHECK(toggleLight(p, l) == LE_TORCH_LIT && p.count(IT_TORCH) == 0 && l.torchT == kLightSeconds);
        toggleLight(p, l);
        p.add(IT_LANTERN, 1);
        CHECK(toggleLight(p, l) == LE_TORCH_LIT);                                  // a lantern without oil is no use
        toggleLight(p, l);
        p.add(IT_OIL, 2);
        CHECK(toggleLight(p, l) == LE_LANTERN_LIT && p.count(IT_OIL) == 1 && lightReach(l) == 2 * kNear);
        CHECK(burnLights(p, l, 3601.f) == LE_REFILLED && l.lanternLit && p.count(IT_OIL) == 0);
        CHECK(burnLights(p, l, 3601.f) == LE_OIL_SPENT && !l.lanternLit);
    }
    // the backpack's grid: a square to a slot, mail two in a row and plate three, nothing on top of anything
    {
        auto sound = [&](const Pack& p) {
            std::vector<int> seen(p.cap, 0);
            for (auto& st : p.items) {
                CHECK(st.cell >= 0 && st.cell + Pack::width(st.item) <= p.cap && st.cell / kGridCols == (st.cell + Pack::width(st.item) - 1) / kGridCols);
                CHECK(st.count >= 1 && st.count <= item(st.item).perSlot);
                for (int c = st.cell; c >= 0 && c < st.cell + Pack::width(st.item) && c < p.cap; ++c) CHECK(seen[c]++ == 0);
            }
        };
        for (int c = 0; c < CLASS_COUNT; ++c) for (int str = 3; str <= 18; ++str) {
            Pack q; startingGear(q, c, str, 53);
            CHECK(q.cap == Pack::capacity(str));
            sound(q);
            int squares = 0; for (auto& st : q.items) squares += Pack::width(st.item);
            CHECK(squares == q.used(0));                                    // squares filled are the gear slots filled
        }
        Pack p; p.arrange(10);
        p.add(IT_ARROWS, 45); CHECK(p.items.size() == 3 && p.used(0) == 3 && p.count(IT_ARROWS) == 45); sound(p);
        p.remove(IT_ARROWS, 7); CHECK(p.items.size() == 2 && p.count(IT_ARROWS) == 38 && p.used(0) == 2);
        p.add(IT_PLATE, 1); CHECK(p.items.back().cell == 2 && p.at(4) == (int)p.items.size() - 1); sound(p);
        CHECK(!p.canPlace(IT_PLATE, 3) && !p.canPlace(IT_MAIL, 4) && p.canPlace(IT_MAIL, 5) && !p.canPlace(IT_MAIL, 9) && !p.canPlace(IT_TORCH, 10));
        const int plate = (int)p.items.size() - 1;
        CHECK(p.canMove(plate, 3) == Pack::MV_NONE && p.canMove(plate, 7) == Pack::MV_MOVE && p.canMove(plate, 1) == Pack::MV_NONE);
        CHECK(p.move(plate, 6) == Pack::MV_MOVE && p.items[plate].cell == 6 && p.at(8) == plate && p.at(2) < 0); sound(p);
        // a stack dropped on another of its kind tops it up; on something else of the same size they change places
        p.items[0].count = 20; p.items[1].count = 18; CHECK(p.items[1].item == IT_ARROWS);
        p.add(IT_ARROWS, 5); CHECK(p.items.size() == 4 && p.items[1].count == 20 && p.items[3].count == 3);
        p.remove(IT_ARROWS, 20); p.add(IT_TORCH, 1); sound(p);
        {
            int ar = -1, full = -1, torch = -1;
            for (int i = 0; i < (int)p.items.size(); ++i) { if (p.items[i].item == IT_TORCH) torch = i; else if (p.items[i].item == IT_ARROWS) (p.items[i].count < 20 ? ar : full) = i; }
            CHECK(ar >= 0 && full >= 0 && torch >= 0 && p.items[ar].count == 3);
            const int tc = p.items[torch].cell, fc = p.items[full].cell;
            CHECK(p.canMove(torch, fc) == Pack::MV_SWAP && p.move(torch, fc) == Pack::MV_SWAP && p.items[torch].cell == fc && p.items[full].cell == tc);
            CHECK(p.canMove(full, p.items[ar].cell) == Pack::MV_MERGE);
            const int n = p.count(IT_ARROWS), used = p.used(0);
            CHECK(p.move(full, p.items[ar].cell) == Pack::MV_MERGE && p.count(IT_ARROWS) == n && p.used(0) == used); sound(p);
            CHECK(p.canMove(torch, plate >= 0 ? 6 : 0) == Pack::MV_NONE);       // a torch does not change places with plate
        }
        CHECK(p.canAddAt(IT_RATIONS, 2, 0) == (p.at(0) < 0) && !p.canAddAt(IT_TORCH, 1, 7) && !p.canAddAt(IT_RATIONS, 4, 9));
        // when the gaps are too small for what the slots allow, everything is laid out afresh
        Pack g; g.arrange(10);
        g.addAt(IT_TORCH, 1, 1); g.addAt(IT_TORCH, 1, 3); g.addAt(IT_TORCH, 1, 6); g.addAt(IT_TORCH, 1, 8);
        CHECK(g.freeCell(IT_PLATE) < 0 && g.fits(IT_PLATE, 1, 0, 10));
        g.add(IT_PLATE, 1); CHECK(g.items.back().cell < 0);
        g.arrange(10); sound(g); CHECK(g.used(0) == 7);
        // more Strength, more squares; the purse fills the last free ones
        g.arrange(12); sound(g); CHECK(g.cap == 12 && g.canPlace(IT_MAIL, 10));
        CHECK(g.coinCells(100).empty() && g.coinCells(250) == std::vector<int>({ 11, 10 }) && g.coinCells(900).size() == 5);
    }
    // the save file keeps the purse and the pack
    {
        Party a; a.create(rng);
        a.sheet[2].silver = 7; a.sheet[2].pack.addValuable("EMERALD RING", 40); a.sheet[2].pack.remove(IT_TORCH, 1);
        { Pack& pk = a.sheet[0].pack; int free = -1; for (int c = pk.cap - 1; c >= 0 && free < 0; --c) if (pk.at(c) < 0) free = c; if (free >= 0) pk.move(0, free); }    // not where it would be laid by itself
        CHECK(a.save("gear_test.sav"));
        Party b; CHECK(b.load("gear_test.sav"));
        for (int c = 0; c < CLASS_COUNT; ++c) {
            CHECK(a.sheet[c].gold == b.sheet[c].gold && a.sheet[c].silver == b.sheet[c].silver && a.sheet[c].pack.items.size() == b.sheet[c].pack.items.size());
            for (size_t i = 0; i < a.sheet[c].pack.items.size() && i < b.sheet[c].pack.items.size(); ++i) {
                const Stack& x = a.sheet[c].pack.items[i]; const Stack& y = b.sheet[c].pack.items[i];
                CHECK(x.item == y.item && x.count == y.count && x.gp == y.gp && x.name == y.name && x.cell == y.cell && x.cell >= 0);
            }
        }
        remove("gear_test.sav");
    }
    // the bestiary: every creature is usable, and deeper places hold higher levels
    {
        int perLevel[4] = {}, own = 0;
        for (int i = 0; i < creatureCount(); ++i) {
            const Creature& c = creature(i);
            // the rulebook's creatures are of levels 1 to 3 and live somewhere; those a mega dungeon brought (no habitat) may be of any level
            if (c.habitat != 0) CHECK(c.foe.level >= 1 && c.foe.level <= 3);
            CHECK(c.foe.level >= 0 && c.foe.level <= 10 && c.foe.hp > 0 && c.foe.armor >= 7 && c.group >= 1);
            CHECK(creatureByName(c.name) == i && creatureOf(actorKind(i)) == &c);
            CHECK(&foe(actorKind(i)) == &c.foe || c.legacyKind >= 0);
            if (c.habitat != 0) ++perLevel[c.foe.level]; else ++own;
        }
        CHECK(perLevel[1] == 19 && perLevel[2] == 34 && perLevel[3] == 33 && own == 8);
        double mean[6] = {};
        for (int tier = 1; tier <= 5; ++tier) for (int site = 1; site <= 4; ++site) {
            int seen = 0; double sum = 0;
            for (uint32_t h = 0; h < 2000; ++h) {
                int count = 0, id = pickEncounter(tier, site, (h & 1) ? 4 : 0, 0.f, h * 7919u + tier, count);
                CHECK(id >= 0 && count >= 1 && count <= 7);
                if (id < 0) continue;
                int lv = creature(id).foe.level;
                if (tier == 1) CHECK(lv == 1);
                if (tier == 2) CHECK(lv <= 2);
                if (tier >= 3) CHECK(lv >= 2);
                sum += lv; ++seen;
            }
            mean[tier] += sum / seen / 4;
        }
        CHECK(mean[1] < mean[2] && mean[2] < mean[3] && mean[3] <= mean[4] + 0.05);
        int c0 = 0, same = pickEncounter(3, 1, 0, 0.f, 4242u, c0), c1 = 0;
        CHECK(pickEncounter(3, 1, 0, 0.f, 4242u, c1) == same && c0 == c1);          // a place always holds the same thing
        int sw = 0, swimmer = pickEncounter(0, 0, 1 | 16, 200.f, 99u, sw);
        CHECK(swimmer >= 0 && (creature(swimmer).traits & TR_AQUATIC));
        Rng r2; int hits = 0;
        for (int i = 0; i < 2000; ++i) { Roll a = foeAttack(actorKind(creatureByName("WIGHT")), 12, r2, 0); if (!a.miss) { ++hits; CHECK(a.damage >= 10 && a.damage <= 200); } }
        CHECK(hits > 1000 && hits < 1500);
    }
    // travel: every line of the encounter tables names creatures the game has and keeps to its range of the d100
    {
        for (int t = 0; t < TE_COUNT + SI_COUNT; ++t) {                          // the lands, then the four kinds of site
            int prev = 0;
            CHECK(tableLines(t) >= 10);
            for (int i = 0; i < tableLines(t); ++i) {
                int lo, hi; const char* a; const char* b;
                CHECK(tableLine(t, i, lo, hi, a, b));
                CHECK(lo > prev && hi >= lo && hi <= 97);
                prev = hi;
                CHECK(creatureByName(a) >= 0);
                if (b) CHECK(creatureByName(b) >= 0);
            }
        }
        CHECK(checkHours(DG_SAFE) == 0 && checkHours(DG_UNSAFE) == 3 && checkHours(DG_RISKY) == 2 && checkHours(DG_DEADLY) == 1);
        Rng tr; int ones = 0, dist[3] = { 0, 0, 0 }, hostile = 0, noTreasure = 0, met = 0, undeadCalm = 0;
        for (int i = 0; i < 6000; ++i) if (encounterCheck(tr)) ++ones;
        CHECK(ones > 850 && ones < 1150);                                         // one check in six
        for (int i = 0; i < 6000; ++i) {
            Encounter e;
            if (!rollEncounter(i % TE_COUNT, tr, 0, e)) continue;
            ++met; ++dist[e.distance];
            CHECK(e.bands >= 1 && e.bands <= 4);
            for (int k = 0; k < e.bands; ++k) { CHECK(e.band[k].creature >= 0 && e.band[k].count >= 1 && e.band[k].count <= 40); if (creature(e.band[k].creature).foe.undead && e.band[k].disposition != DS_AGGRESSIVE) ++undeadCalm; }
            CHECK(e.reaction >= 2 && e.reaction <= 12);
            for (int k = 0; k < e.bands; ++k) { CHECK(e.band[k].disposition == dispositionOf(creature(e.band[k].creature), e.reaction)); if (k == 0 && e.band[k].disposition >= DS_HOSTILE) ++hostile; }
            if (!e.treasure) ++noTreasure;
        }
        CHECK(met > 5900 && undeadCalm == 0);
        CHECK(dist[DI_CLOSE] > met / 6 - 150 && dist[DI_CLOSE] < met / 6 + 150 && dist[DI_NEAR] > met / 2 - 200 && dist[DI_NEAR] < met / 2 + 200);
        CHECK(hostile > met * 60 / 100 && hostile < met * 95 / 100);              // most of what the wilds hold attacks on sight, not all of it
        {   // dispositions: alignment and nature against the roll
            auto share = [](const char* name, int from) { const Creature& c = creature(creatureByName(name)); int n = 0; for (int a = 1; a <= 6; ++a) for (int b = 1; b <= 6; ++b) if (dispositionOf(c, a + b) >= from) ++n; return n; };    // of 36
            CHECK(share("ORC", DS_HOSTILE) >= 32 && share("GOBLIN", DS_AGGRESSIVE) >= 18);                      // chaotic folk attack on sight, nearly always
            CHECK(share("WOLF", DS_HOSTILE) >= 28 && share("WOLF", DS_HOSTILE) < 36);                           // hunting beasts mostly
            CHECK(share("APPRENTICE", DS_HOSTILE) > 8 && share("APPRENTICE", DS_HOSTILE) < 28);                 // neutral folk may go either way
            CHECK(share("GUARD", DS_HOSTILE) <= 4 && share("GUARD", DS_FRIENDLY) == 36);                        // lawful folk seldom
            CHECK(share("HORSE", DS_HOSTILE) == 0 && share("HORSE", DS_TERRITORIAL) > 0);                       // grazers never do more than stand their ground
            CHECK(share("ZOMBIE", DS_AGGRESSIVE) == 36 && share("IMP", DS_AGGRESSIVE) == 36 && share("GRAY OOZE", DS_HOSTILE) == 36 && share("ANIMATED ARMOR", DS_HOSTILE) == 36);
            for (int i = 0; i < creatureCount(); ++i) {
                CHECK(creature(i).alignment <= CHAOTIC && creature(i).nature < N_COUNT);
                CHECK(!creature(i).foe.undead || creature(i).nature == N_UNDEAD);
                for (int r = 2; r < 16; ++r) CHECK(dispositionOf(creature(i), r + 1) <= dispositionOf(creature(i), r));      // a better roll never makes it worse
            }
            for (int d = 1; d < DS_COUNT; ++d) CHECK(attackReach(d) >= attackReach(d - 1));
            CHECK(attackReach(DS_NEUTRAL) == 0.f && attackReach(DS_TERRITORIAL) < kWarnReach && kWarnReach < attackReach(DS_AGGRESSIVE));
            printf("dispositions, hostile or worse of 36: orc %d, wolf %d, apprentice %d, guard %d; first bands met in the wilds %d%%\n", share("ORC", DS_HOSTILE), share("WOLF", DS_HOSTILE), share("APPRENTICE", DS_HOSTILE), share("GUARD", DS_HOSTILE), hostile * 100 / met);
        }
        CHECK(noTreasure > met * 45 / 100 && noTreasure < met * 55 / 100);
    }
    // save and load
    Party p; p.create(rng);
    for (auto& s : p.sheet) { s.addXp(47, rng); s.collect(rollTreasure(2, rng), rng); }
    const char* path = "stats_test.sav";
    CHECK(p.save(path));
    Party q; CHECK(q.load(path));
    for (int c = 0; c < CLASS_COUNT; ++c) {
        const Sheet& a = p.sheet[c]; const Sheet& b = q.sheet[c];
        CHECK(a.level == b.level && a.xp == b.xp && a.maxHp == b.maxHp && a.talents == b.talents && a.gold == b.gold && a.finds == b.finds && a.pending.size() == b.pending.size() && a.known == b.known && a.sure == b.sure);
        for (int i = 0; i < ABILITY_COUNT; ++i) CHECK(a.score[i] == b.score[i]);
        CHECK(a.armorClass() == b.armorClass() && a.attackMod(ACT_MELEE) == b.attackMod(ACT_MELEE) && a.attackMod(ACT_BLAST) == b.attackMod(ACT_BLAST));
        for (size_t i = 0; i < a.pending.size(); ++i) CHECK(a.pending[i].options.size() == b.pending[i].options.size());
    }
    remove(path);
    Party none; CHECK(!none.load("no_such_file.sav"));

    // a hero may set out at any of the first five levels: what the level brings is what play would have brought
    for (int trial = 0; trial < 400; ++trial)
        for (int c = 0; c < CLASS_COUNT; ++c)
            for (int lv = 1; lv <= kMaxStart; ++lv) {
                Sheet s; s.create(c, rng, lv);
                CHECK(s.level == lv && s.startLevel == lv && s.xp == 0 && s.untouched());
                // hit points: the first level's, and one hit die for each level after it
                int first = s.hitDie() + kStartHp + modifier(s.rolled[CON]);
                if (first < 1) first = 1;
                Sheet t = s; t.chooseForMe();
                int con = t.mod(CON) - modifier(s.rolled[CON]);
                CHECK(t.maxHp >= std::max(1, first + con) + (lv - 1) && t.maxHp <= std::max(1, first + con) + (lv - 1) * t.hitDie() + (first + con < 1 ? 1 - first - con : 0));
                CHECK((int)(t.talents.size()) >= (lv + 1) / 2);            // levels 1, 3, 5
                for (int tier = 1; tier <= kSpellTiers; ++tier) {
                    int most = 0;
                    for (int i = 0; i < SPELL_COUNT; ++i) if (i != SP_TURN_UNDEAD && spell(i).tier == tier && (spell(i).classes >> c & 1)) ++most;
                    int have = t.knownInTier(tier) - t.extraSpells[tier - 1];
                    CHECK(t.caster() ? have == std::min(spellsKnownAt(c, lv, tier), most - t.extraSpells[tier - 1]) : have == 0);
                }
                CHECK(s.attackMod(ACT_MELEE) >= modifier(s.score[STR]) + (c == FIGHTER ? 1 + lv / 2 : 0));
                // the same rolls begun again at another level
                Sheet u = s; u.restart(1 + (lv % kMaxStart), rng);
                CHECK(u.level == 1 + (lv % kMaxStart) && u.cls == c && u.untouched());
                for (int a = 0; a < ABILITY_COUNT; ++a) CHECK(u.rolled[a] == s.rolled[a]);
                // experience ends the choice
                s.addXp(1, rng); CHECK(!s.untouched());
            }
    {   // the starting level and the rolls come back from the save file; an old file without them is a level 1 start
        Party a; a.sheet[0].create(0, rng, 4); a.sheet[1].create(1, rng, 5); a.sheet[2].create(2, rng, 1); a.sheet[3].create(3, rng, 3);
        a.sheet[2].fasting = 50.5f;
        CHECK(a.save(path));
        Party b; CHECK(b.load(path));
        for (int c = 0; c < CLASS_COUNT; ++c) {
            CHECK(b.sheet[c].startLevel == a.sheet[c].startLevel && b.sheet[c].level == a.sheet[c].level && b.sheet[c].untouched());
            for (int i = 0; i < ABILITY_COUNT; ++i) CHECK(b.sheet[c].rolled[i] == a.sheet[c].rolled[i]);
        }
        CHECK(b.sheet[2].fasting > 50.f && b.sheet[2].fasting < 51.f);
        remove(path);
    }
    {   // hunger: three days do no harm, then a point of Constitution a day, and a rest gives them back
        Sheet s; s.create(FIGHTER, rng); s.chooseForMe();
        const int con = s.score[CON], hp = s.maxHp;
        CHECK(s.hunger(95.f) == 0 && s.score[CON] == con);
        CHECK(s.hunger(1.f) == 1 && s.score[CON] == con - 1 && s.starved == 1);
        CHECK(s.hunger(48.f) == 2 && s.score[CON] == con - 3);
        CHECK(s.maxHp == std::max(1, hp + modifier(con - 3) - modifier(con)));
        s.eat(); CHECK(s.fasting == 0 && s.hunger(71.f) == 0);
        s.recover(); CHECK(s.score[CON] == con && s.starved == 0 && (s.maxHp == hp || hp + modifier(con - 3) - modifier(con) < 1));
        int total = 0; for (int d = 0; d < 40 && !s.starvedToDeath(); ++d) total += s.hunger(24.f);
        CHECK(s.starvedToDeath() && total == con);
    }
    {   // a rest: eight hours, checked every 3, 2 or 1 hours by the danger of the place; safe ground is never checked
        int broken[4] = { 0, 0, 0, 0 };
        const int N = 20000;
        for (int danger = 0; danger < 4; ++danger)
            for (int i = 0; i < N; ++i) {
                Rest r; r.begin(8.f);
                float total = 0; bool met = false;
                for (int step = 0; step < 2000 && r.under() && !met; ++step) { float slept; met = r.sleep(0.03f, checkHours(danger), rng, slept); total += slept; }
                if (met) { ++broken[danger]; CHECK(r.under() && total >= checkHours(danger) - 0.01f && total < 7.99f); }
                else CHECK(!r.under() && total > 7.99f && total < 8.01f);
                if (met && i < 50) {     // the hours that are left can be slept afterwards
                    float more = 0; for (int step = 0; step < 4000 && r.under(); ++step) { float slept; r.sleep(0.03f, 0, rng, slept); more += slept; }
                    CHECK(total + more > 7.99f && total + more < 8.01f);
                }
            }
        // checks at hours 3 and 6; 2, 4 and 6; 1 to 7: one chance in six each
        CHECK(broken[DG_SAFE] == 0);
        CHECK(std::abs(broken[DG_UNSAFE] / (double)N - (1 - 25.0 / 36)) < 0.02);
        CHECK(std::abs(broken[DG_RISKY] / (double)N - (1 - 125.0 / 216)) < 0.02);
        CHECK(std::abs(broken[DG_DEADLY] / (double)N - 0.7209) < 0.02);
    }
    {   // the town: carousing, lessons, armor
        Rng d; d.s = 777;
        for (int ev = 0; ev < kCarouseEvents; ++ev) {
            const CarouseEvent& e = carouseEvent(ev);
            CHECK(e.bonus == ev && e.costGp >= 30 && e.days >= 1);
            int seen[15] = {};
            for (int i = 0; i < 4000; ++i) {
                CarouseOutcome o = carouse(ev, d);
                CHECK(o.d8 >= 1 && o.d8 <= 8 && o.total == o.d8 + e.bonus);
                CHECK(o.xp >= 2 && o.xp <= 6 && o.lossPct >= 0 && o.lossPct <= 20);
                CHECK((o.stocksDays > 0) == (o.total == 2) && o.stocksDays <= 4);
                CHECK((o.luck > 0) == (o.total == 8 || o.total == 10));
                CHECK(o.treasureFrom == (o.total == 13 ? 80 : (o.total >= 14 ? 90 : 0)) && o.mustEscape == (o.total >= 14));
                ++seen[o.total];
            }
            for (int k = 1 + ev; k <= 8 + ev; ++k) CHECK(seen[k] > 300);
        }
        CHECK(carouseEvent(0).costGp == 30 && carouseEvent(6).costGp == 1800);
        CHECK(lessonDC(0) == 18 && lessonDC(1) == 15 && lessonDC(2) == 12 && lessonDC(3) == 9 && lessonDC(7) == 9);
        for (int i = 0; i < 2000; ++i) { Treasure t = rollTreasure(5, d, 80); CHECK(t.gp > 0 && !t.name.empty()); }
        // armor class comes from what is in the pack: the outfits give what the classes always had
        for (int c = 0; c < CLASS_COUNT; ++c) {
            Sheet s; s.create(c, d);
            const int dex = s.mod(DEX);
            const int want = c == FIGHTER ? 15 : c == PRIEST ? 15 + dex : c == THIEF ? 11 + dex : 10 + dex;
            CHECK(s.armorClass() == want + s.armorBonus);
        }
        Sheet f; f.create(FIGHTER, d); const int ac = f.armorClass();
        f.pack.add(IT_SHIELD, 1); CHECK(f.armorClass() == ac + 2);
        Sheet th; th.create(THIEF, d); const int tac = th.armorClass();
        th.pack.add(IT_PLATE, 1); CHECK(th.armorClass() == tac);                 // a thief cannot wear plate
        th.pack.add(IT_MITHRAL_MAIL, 1); CHECK(th.armorClass() == tac + 2);
        th.pack.add(IT_SHIELD, 1); CHECK(th.armorClass() == tac + 2);            // nor carry a shield
        Sheet w; w.create(WIZARD, d); const int wac = w.armorClass();
        w.pack.add(IT_PLATE, 1); CHECK(w.armorClass() == wac);
        CHECK(bodyArmor(f.pack, FIGHTER) == IT_PLATE && bodyArmor(w.pack, WIZARD) == -1);
        // lessons are kept with the hero
        Party p; p.create(d); p.sheet[THIEF].lessons = 5; p.sheet[THIEF].lessonFails[1] = 2; p.sheet[FIGHTER].pack.add(IT_MITHRAL_PLATE, 1);
        CHECK(p.save("town_test_heroes.txt"));
        Party q; CHECK(q.load("town_test_heroes.txt"));
        CHECK(q.sheet[THIEF].learned(LS_WOODCRAFT) && !q.sheet[THIEF].learned(LS_SURGERY) && q.sheet[THIEF].learned(LS_CAMPCRAFT) && q.sheet[THIEF].lessonFails[1] == 2);
        CHECK(q.sheet[FIGHTER].pack.count(IT_MITHRAL_PLATE) == 1);
        remove("town_test_heroes.txt");
    }
    printf(fails ? "%d checks FAILED\n" : "all stats checks passed\n", fails);
    // sites: the dice of the site rules (world/SitePlan.h)
    {
        using namespace worldgen;
        CHECK(roomsOf(SZ_SMALL) == 5 && roomsOf(SZ_MEDIUM) == 8 && roomsOf(SZ_LARGE) == 12);
        static const RoomType want[10] = { RT_EMPTY, RT_EMPTY, RT_TRAP, RT_MINOR, RT_SOLO, RT_NPC, RT_MOB, RT_MAJOR, RT_TREASURE, RT_BOSS };
        for (int d = 1; d <= 10; ++d) CHECK(roomTypeOf(d) == want[d - 1]);
        CHECK(crawlRounds(DG_UNSAFE) == 3 && crawlRounds(DG_RISKY) == 2 && crawlRounds(DG_DEADLY) == 1);
        CHECK(trapRule(DG_UNSAFE, false).sides == 6 && trapRule(DG_RISKY, false).dice == 2 && trapRule(DG_DEADLY, false).sides == 10 && trapRule(DG_UNSAFE, true).sides == 8);
        SiteSpec dungeon;                                        // the sheet under the abbey
        dungeon.kind = SK_DUNGEON; dungeon.lo = glm::vec2(-26, -16); dungeon.hi = glm::vec2(48, 23);
        dungeon.lo1 = glm::vec2(-26, -7); dungeon.hi1 = glm::vec2(17, 20); dungeon.entry = glm::vec2(-3.5f, 0); dungeon.entryHalf = glm::vec2(4.5f, 4);
        dungeon.nameMask = nameMaskFor(SK_DUNGEON);
        SiteSpec cave;                                           // the sheet under the cave hill
        cave.kind = SK_CAVE; cave.cave = true; cave.type = ST_CAVE; cave.lo = glm::vec2(-40, -28); cave.hi = glm::vec2(16, 14);
        cave.entry = glm::vec2(-12, 1); cave.entryHalf = glm::vec2(7, 6); cave.drop = 8.f; cave.nameMask = nameMaskFor(SK_CAVE);
        SiteSpec tower;                                          // a tower of four floors and the ground under it
        tower.kind = SK_TOWER; tower.type = ST_RUINS; tower.towerFloors = 4; tower.lo = glm::vec2(-26); tower.hi = glm::vec2(26);
        tower.entry = glm::vec2(-9.5f, 1); tower.entryHalf = glm::vec2(4, 3.5f); tower.topHeight = 2.8f; tower.nameMask = nameMaskFor(SK_TOWER);
        tower.keepOut.push_back({ glm::vec2(-5.5f, -0.4f), glm::vec2(3, 2.4f) });
        const SiteSpec* specs[3] = { &dungeon, &cave, &tower };
        int sizes[3] = { 0, 0, 0 }, dangers[4] = { 0, 0, 0, 0 }, types[10] = {}, rooms = 0, none = 0;
        for (int k = 0; k < 3; ++k) for (uint32_t seed = 1; seed <= 150; ++seed) {
            SiteLayout L = rollSite(seed, (uint32_t)k, *specs[k]);
            if (L.rooms.empty()) { ++none; continue; }
            SiteLayout again = rollSite(seed, (uint32_t)k, *specs[k]);          // the same seed gives the same site
            CHECK(again.name == L.name && again.rooms.size() == L.rooms.size() && again.danger == L.danger && again.boss == L.boss);
            for (size_t i = 0; i < L.rooms.size() && i < again.rooms.size(); ++i) CHECK(again.rooms[i].c == L.rooms[i].c && again.rooms[i].roll == L.rooms[i].roll && again.rooms[i].a == L.rooms[i].a);
            CHECK((int)L.rooms.size() == roomsOf(L.size));
            CHECK(L.danger >= SD_UNSAFE && L.danger <= SD_DEADLY);
            CHECK(L.name.size() > 8 && L.name.find(" OF THE ") != std::string::npos);
            ++sizes[L.size]; ++dangers[L.danger];
            int high = 0, objectives = 0;
            for (const SiteRoom& r : L.rooms) { high = std::max(high, r.roll); objectives += r.objective; CHECK(r.roll >= 1 && r.roll <= 10 && r.type == roomTypeOf(r.roll)); ++types[r.roll - 1]; ++rooms; }
            CHECK(objectives == 1 && L.boss >= 0 && L.boss < (int)L.rooms.size());
            if (L.boss >= 0 && L.boss < (int)L.rooms.size()) CHECK(L.rooms[(size_t)L.boss].roll == high && L.rooms[(size_t)L.boss].objective);
            for (size_t i = 0; i < L.rooms.size(); ++i) CHECK(!L.path(0, (int)i).empty());                      // every room can be walked to
            if (k == 0) for (size_t i = 0; i < L.rooms.size(); ++i) for (size_t j = i + 1; j < L.rooms.size(); ++j) {    // rooms of one level keep apart
                const SiteRoom& a = L.rooms[i]; const SiteRoom& b = L.rooms[j];
                if (a.level != b.level) continue;
                CHECK(std::max(std::fabs(a.c.x - b.c.x) - a.half.x - b.half.x, std::fabs(a.c.y - b.c.y) - a.half.y - b.half.y) > 1.f);
            }
        }
        CHECK(none == 0);
        const int n = sizes[0] + sizes[1] + sizes[2];
        CHECK(sizes[0] > n / 5 && sizes[1] > n / 3 && sizes[2] > n / 12 && sizes[2] < n / 3);                    // d6: 1-2, 3-5, 6
        CHECK(dangers[1] > dangers[2] && dangers[2] > dangers[3] && dangers[3] > n / 12);                         // d6: 1-3, 4-5, 6
        for (int d = 0; d < 10; ++d) CHECK(types[d] > rooms / 16 && types[d] < rooms / 6);                        // a fair d10
        // every line of the detail tables has a name
        for (int t = RT_TRAP; t < RT_COUNT; ++t) for (int d = 1; d <= 6; ++d) CHECK(detailName(t, 0, d)[0] != 0);
        for (int e = 0; e < 300; ++e) { Rng r; r.s = 77u + (uint32_t)e * 2654435761u; Encounter enc; if (rollSiteEncounter(e % SI_COUNT, r, 0, enc)) { CHECK(enc.bands >= 1 && enc.band[0].count >= 1); } }
    }
    {   // initiative: the highest check goes first, then round the table; the foes roll once, with their best modifier
        using namespace rpg;
        const int dex[4] = { 0, 1, 3, -1 };
        const bool all[4] = { true, true, true, true }, noAdv[4] = { false, false, false, false };
        int firsts[kSeats] = {};
        for (int e = 0; e < 4000; ++e) {
            Rng r; r.s = 991u + (uint32_t)e * 2654435761u;
            Initiative in = rollInitiative(dex, all, noAdv, 2, r);
            CHECK(in.order.size() == 5 && in.order[0] == in.first);
            for (int k = 0; k < kSeats; ++k) {
                CHECK(in.d20[k] >= 1 && in.d20[k] <= 20 && in.total[k] == in.d20[k] + (k < 4 ? dex[k] : 2));
                CHECK(in.total[k] <= in.total[in.first]);
                if (k < in.first) CHECK(in.total[k] < in.total[in.first]);          // a tie goes to the lower seat
            }
            for (size_t k = 1; k < in.order.size(); ++k) CHECK(in.order[k] == (in.order[k - 1] + 1) % kSeats);     // round the table
            ++firsts[in.first];
        }
        CHECK(firsts[2] > firsts[0] && firsts[0] > firsts[3] && firsts[kFoeSeat] > firsts[3]);        // Dexterity tells
        // a hero who is out of the fight has no turn; the best of two dice wins more often
        const bool three[4] = { true, false, true, true }, adv[4] = { true, false, false, false };
        const int flat[4] = { 0, 0, 0, 0 };
        int plain = 0, lucky = 0;
        for (int e = 0; e < 4000; ++e) {
            Rng r; r.s = 5u + (uint32_t)e * 2654435761u;
            Initiative in = rollInitiative(flat, three, noAdv, 0, r);
            CHECK(in.order.size() == 4 && in.first != 1);
            for (int seat : in.order) CHECK(seat != 1);
            plain += in.first == 0;
            Rng r2; r2.s = 5u + (uint32_t)e * 2654435761u;
            lucky += rollInitiative(flat, three, adv, 0, r2).first == 0;
        }
        CHECK(lucky > plain + 200);
    }
    // biomes and encounter areas: names by the name table, residents by the encounter tables
    {
        using namespace worldgen;
        static const char* first[NF_COUNT][3] = { { "ABBEY", "CRYPT", "TOMB" }, { "CAVES", "WARRENS", nullptr }, { "TOWER", "RUIN", nullptr }, { "KEEP", "FORTRESS", nullptr },
                                                  { "TOWER", "CITADEL", nullptr }, { "CASTLE", nullptr, nullptr }, { "MINES", "TUNNELS", nullptr } };
        for (int nf = 0; nf < NF_COUNT; ++nf) {
            const uint32_t mask = nameMaskOf(nf);
            for (const char* w : first[nf]) { if (!w) continue; bool on = false; for (int d = 1; d <= 20; ++d) if ((mask >> (d - 1) & 1u) && std::string(nameWord(0, d)) == w) on = true; CHECK(on); }
            for (uint32_t id = 0; id < 200; ++id) {
                const std::string n = rollName(7, id, mask), again = rollName(7, id, mask), other = rollName(7, id, mask, 1);
                CHECK(n == again && n.find(" OF THE ") != std::string::npos && n.size() < 48);
                bool fits = false;
                for (int d = 1; d <= 20; ++d) if ((mask >> (d - 1) & 1u) && n.rfind(std::string(nameWord(0, d)) + " ", 0) == 0) fits = true;
                CHECK(fits);
                (void)other;
            }
        }
        CHECK(rollName(7, 3, nameMaskOf(NF_CASTLE)).rfind("CASTLE OF THE ", 0) == 0);
        // the table of each biome (1 plains, 2 forest, 3 mountains, 4 swamp)
        CHECK(biomeTerrain(1) == TE_GRASSLAND && biomeTerrain(2) == TE_FOREST && biomeTerrain(3) == TE_MOUNTAIN && biomeTerrain(4) == TE_SWAMP);
        Rng r; r.s = 99;
        int river = 0;
        for (int i = 0; i < 2000; ++i) { CHECK(biomeTable(2, false, r) == TE_FOREST); river += biomeTable(2, true, r) == TE_RIVER; }
        CHECK(river > 800 && river < 1200);
        // residents: every table gives someone, always a creature that stands on that table, in numbers the dice allow
        for (int t = 0; t < TE_COUNT + SI_COUNT; ++t) {
            int got = 0;
            for (int i = 0; i < 500; ++i) {
                Band b[2]; int n = 0, roll = 0;
                if (!rollResidents(t, r, b, n, roll)) continue;
                ++got;
                CHECK(n >= 1 && n <= 2 && roll >= 1 && roll <= 100 && roll != 98 && roll != 99);
                for (int k = 0; k < n; ++k) CHECK(onTable(t, b[k].creature) && b[k].count >= 1 && b[k].count <= 40);
            }
            CHECK(got == 500);
        }
        CHECK(onTable(TE_FOREST, creatureByName("WOLF")) && !onTable(TE_FOREST, creatureByName("ZOMBIE")) && onTable(TE_SWAMP, creatureByName("ZOMBIE")));
        CHECK(onTable(TE_COUNT + SI_TUNNELS, creatureByName("DUERGAR")) && onTable(TE_COUNT + SI_RUINS, creatureByName("ANIMATED ARMOR")));
        printf(fails ? "%d checks FAILED\n" : "biome and area checks passed\n", fails);
    }
    // ---- dungeons from hand-drawn maps ----
    {
        using namespace worldgen;
        SiteSpec spec;
        spec.lo = glm::vec2(-26, -16); spec.hi = glm::vec2(48, 23); spec.lo1 = glm::vec2(-26, -7); spec.hi1 = glm::vec2(17, 20);
        spec.entry = glm::vec2(-3.5f, 0); spec.entryHalf = glm::vec2(4.5f, 4.f);
        spec.keepOut.push_back({ glm::vec2(0.6f, -1.8f), glm::vec2(8.4f, 1.8f) });
        const char* good =
            "name: test vault\ndanger: deadly\nC = boss\n"
            "level 1\n"
            "#BBB#AAAA#\n"
            "#BBB.AAAA#\n"
            "#BBB#AAAA#\n"
            "##.##AAAA#\n"
            "##.#######\n"
            "##.#######\n"
            "##>#######\n"
            "level 2\n"
            "##########\n##########\n##########\n##########\n##########\n##########\n"
            "##<#######\n"
            "##.#######\n"
            "#CCC######\n"
            "#CCC######\n";
        SiteLayout L; std::string err; UserMapInfo info;
        CHECK(parseSiteMap(good, spec, 7, L, err, &info));
        if (!err.empty()) printf("map: %s\n", err.c_str());
        CHECK(L.rooms.size() == 3 && L.links.size() == 2 && L.levels == 2 && L.name == "TEST VAULT" && L.danger == SD_DEADLY);
        if (L.rooms.size() == 3 && L.links.size() == 2) {
            CHECK(std::fabs(L.rooms[0].c.x + L.rooms[0].half.x - 1.f) < 0.01f && std::fabs(L.rooms[0].c.y) < 0.01f);     // the entrance's east wall is where the abbey stair lands
            CHECK(L.rooms[(size_t)L.boss].type == RT_BOSS && L.rooms[(size_t)L.boss].level == 2 && L.rooms[(size_t)L.boss].objective);
            int stairs = 0;
            for (const SiteLink& l : L.links) {
                for (size_t i = 0; i + 1 < l.line.size(); ++i) CHECK(std::fabs(l.line[i].x - l.line[i + 1].x) < 0.01f || std::fabs(l.line[i].y - l.line[i + 1].y) < 0.01f);
                if (l.stairSeg >= 0) { ++stairs; CHECK(L.rooms[(size_t)l.a].level == 1 && L.rooms[(size_t)l.b].level == 2 && std::fabs(l.stair1 - l.stair0 - 5.1f) < 0.01f); }
            }
            CHECK(stairs == 1);
            CHECK(L.rooms[(size_t)L.boss].reach > L.rooms[1].reach && L.rooms[1].reach > 0);
        }
        std::string bad = good; bad.replace(bad.find("##>#"), 4, "##.#");
        CHECK(!parseSiteMap(bad, spec, 7, L, err) && !err.empty());                 // the lower level is cut off
        bad = good; bad.replace(bad.find("#BBB#AAAA#"), 10, "#BBB#AAAAD");
        CHECK(!parseSiteMap(bad, spec, 7, L, err) && err.find("room D") != std::string::npos);
        printf(fails ? "%d checks FAILED\n" : "dungeon map checks passed\n", fails);
    }
    {   // ---- maps on squared paper: text, pictures, and The Lost Citadel ----
        using namespace worldgen;
        // a hall, a passage east with steps down, a walled-off nook, a door, a cave beyond
        const std::string text =
            "name: Test Vault\nsquares: 12 6\nfeet: 5\nmap\n"
            "\n"
            " # # # # # # # # # # # #\n"
            "\n"
            " # E . . . # # # ~ ~ ~ #\n"
            "\n"
            " # . o . . . > .D~ ~ ~ #\n"
            "         -\n"
            " # . . .|. # # # ~ ~ ~ #\n"
            "\n"
            " # . . . * # # # # # # #\n"
            "\n"
            " # # # # # # # # # # # #\n";
        GridMap g; GridPlan P; std::string err;
        CHECK(isGridText(text) && parseGridText(text, g, err));
        CHECK(g.W == 12 && g.H == 6 && g.name == "Test Vault" && g.entX == 1 && g.entY == 1);
        CHECK(g.floors() == 4 * 4 + 3 + 9 && g.featAt(2, 2) == GF_PILLAR && g.featAt(6, 2) == GF_DOWN_E && g.featAt(4, 4) == GF_MARK);
        CHECK(g.edge(7, 2, 0) == GE_DOOR && g.edge(3, 3, 0) == GE_WALL && g.edge(4, 2, 2) == GE_WALL && g.at(9, 2) == GC_CAVE);
        { GridMap g2; CHECK(parseGridText(writeGridText(g), g2, err) && g2.cell == g.cell && g2.feat == g.feat && g2.ev == g.ev && g2.eh == g.eh && g2.entX == 1); }
        const bool planned = planGrid(g, P, err);
        if (!planned) printf("  %s\n", err.c_str());
        CHECK(planned);
        if (planned) {
            CHECK(P.reached == g.floors() && P.hMin == -1 && P.hMax == 0);
            CHECK(P.h[(size_t)(2 * 12 + 5)] == 0 && P.h[(size_t)(2 * 12 + 7)] == -1 && P.h[(size_t)(2 * 12 + 9)] == -1);      // one flight down toward the east
            CHECK(P.rooms.size() == 2 && P.rooms[0].x1 - P.rooms[0].x0 >= 3 && P.rooms[1].h == -1);                       // the hall, then the cave
            CHECK(P.ways[1].size() >= 8 && P.ways[1].front() == glm::ivec2(1, 1));
        }
        {   // what a map is for: a line of its head
            GridMap t; std::string t2 = text; t2.replace(t2.find("squares: 12 6"), 13, "squares: 12 6\narea: tower\nnumber: 2");
            CHECK(parseGridText(t2, t, err) && t.kind == MK_TOWER && t.dungeon == 2);
            GridMap t3; CHECK(parseGridText(writeGridText(t), t3, err) && t3.kind == MK_TOWER && t3.dungeon == 2);
            CHECK(mapKindOf("caves") == MK_CAVE && mapKindOf("castle") == MK_CASTLE && mapKindOf("mines") == MK_MINE && mapKindOf("dungeons") == MK_DUNGEON && mapKindOf("examples") < 0);
            std::string t4 = text; t4.replace(t4.find("squares: 12 6"), 13, "squares: 12 6\narea: swamp");
            GridMap bad; CHECK(!parseGridText(t4, bad, err));
        }
        { GridMap b; std::string t2 = text; t2.replace(t2.find("squares: 12 6"), 13, "squares: 2 6"); CHECK(!parseGridText(t2, b, err) && !err.empty()); }
        // a picture drawn here: 10 by 6 squares of 60 pixels, a room with a pillar and steps down a passage
        {
            const int S = 60, W = 10, H = 6; std::vector<uint8_t> px((size_t)(W * S * H * S), 255);
            auto rect = [&](int x0, int y0, int x1, int y1) { for (int y = std::max(0, y0); y < std::min(H * S, y1); ++y) for (int x = std::max(0, x0); x < std::min(W * S, x1); ++x) px[(size_t)(y * W * S + x)] = 0; };
            auto fl = [&](int x, int y) { return (x >= 1 && x <= 4 && y >= 1 && y <= 4) || (y == 2 && x >= 5 && x <= 8); };
            for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                if (!fl(x, y)) { for (int k = 0; k < 40; ++k) { const int a = x * S + (k * 37) % (S - 6), b = y * S + (k * 53) % (S - 6); rect(a + 2, b + 2, a + 5, b + 5); } continue; }      // hatching: dots
                for (int d = 0; d < 4; ++d) {
                    const bool wall = !fl(x + (d == 0) - (d == 1), y + (d == 2) - (d == 3)); const int t = wall ? 4 : 1;
                    if (d == 0) rect((x + 1) * S - t, y * S, (x + 1) * S + t, (y + 1) * S); if (d == 1) rect(x * S - t, y * S, x * S + t, (y + 1) * S);
                    if (d == 2) rect(x * S, (y + 1) * S - t, (x + 1) * S, (y + 1) * S + t); if (d == 3) rect(x * S, y * S - t, (x + 1) * S, y * S + t);
                }
            }
            for (int k = 0; k < 4; ++k) rect(6 * S + 10 + k * 11, 2 * S + 8 + k * 6, 6 * S + 14 + k * 11, 3 * S - 8 - k * 6);       // steps in square (6, 2): shorter toward the east
            for (int t = 0; t < 360; ++t) { const float a = (float)t * 0.01745f; const int cx = 3 * S + S / 2 + (int)(13.f * std::cos(a)), cy = 3 * S + S / 2 + (int)(13.f * std::sin(a)); rect(cx - 1, cy - 1, cx + 2, cy + 2); }   // a pillar in (3, 3)
            GridMap pg; GridPlan pp;
            CHECK(readGridPixels(px.data(), W * S, H * S, W, H, pg, err));
            int wrong = 0; for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) wrong += pg.floor(x, y) != fl(x, y);
            CHECK(wrong == 0);
            CHECK(pg.featAt(6, 2) == GF_DOWN_E && pg.featAt(3, 3) == GF_PILLAR);
            CHECK(planGrid(pg, pp, err) && pp.entX == 8 && pp.entY == 2 && pp.hMax == 1);       // in by the dead end of the passage, up the steps to the room
        }
        // the map Josh gave: The Lost Citadel, 68 by 44 squares
        {
            GridMap c; GridPlan cp;
            const std::string file = std::string(VX_SOURCE_DIR) + "/maps/examples/The Lost Citadel 68 wide x 44 high.jpg";
            CHECK(readGridImage(file, c, err));
            if (c.W) {
                int stairs = 0, pillars = 0, doors = 0, caves = 0;
                for (uint8_t f : c.feat) { stairs += gridStairDir(f) >= 0; pillars += f == GF_PILLAR; }
                for (uint8_t k : c.corner) pillars += k != 0;
                for (uint8_t e : c.ev) doors += e == GE_DOOR;
                for (uint8_t e : c.eh) doors += e == GE_DOOR;
                for (uint8_t k : c.cell) caves += k == GC_CAVE;
                CHECK(c.name == "The Lost Citadel" && c.W == 68 && c.H == 44);
                CHECK(c.floors() > 1100 && c.floors() < 1300 && caves > 100 && caves < 220);
                CHECK(stairs == 8 && pillars >= 34 && pillars <= 44 && doors >= 18 && doors <= 30);
                CHECK(c.featAt(50, 3) == GF_DOWN_S && c.featAt(38, 7) == GF_DOWN_N && c.featAt(12, 13) == GF_DOWN_W);
                CHECK(c.floor(20, 6) && c.floor(31, 20) && !c.floor(0, 0) && !c.floor(26, 10) && c.at(5, 10) == GC_CAVE && c.at(55, 37) == GC_CAVE);
                CHECK(planGrid(c, cp, err) && cp.entX == 50 && cp.entY == 2 && cp.entDir == 2);
                CHECK(cp.reached > 950 && cp.rooms.size() >= 10 && cp.hMin == -2 && cp.hMax == 0);
                GridMap again; CHECK(parseGridText(writeGridText(c), again, err) && again.cell == c.cell && again.ev == c.ev);
            }
        }
        // doors: one in four is locked, and each class has its own way through
        { int locked = 0; for (int i = 0; i < 4000; ++i) locked += gridDoorLocked(7u + (uint32_t)(i / 40), i % 40); CHECK(locked > 880 && locked < 1120); }
        CHECK(rpg::doorWay(rpg::FIGHTER) == rpg::DOOR_FORCE && rpg::doorWay(rpg::PRIEST) == rpg::DOOR_FORCE && rpg::doorWay(rpg::THIEF) == rpg::DOOR_PICK && rpg::doorWay(rpg::WIZARD) == rpg::DOOR_KNOCK);
        CHECK(rpg::doorAbility(rpg::FIGHTER) == rpg::STR && rpg::doorAbility(rpg::PRIEST) == rpg::STR && rpg::doorAbility(rpg::THIEF) == rpg::DEX && rpg::doorAbility(rpg::WIZARD) == rpg::INT);
        printf(fails ? "%d checks FAILED\n" : "squared paper map checks passed\n", fails);
    }
    // ---- mega dungeons (MegaDungeon.h) ----
    {
        using namespace worldgen;
        // a level as rows of squares (# stone, . floor, E the way in, X the stair down), written as the drawing mega.txt holds
        auto drawing = [](const std::vector<std::string>& rows) {
            const int H = (int)rows.size(), W = (int)rows[0].size(); std::string o;
            for (int r = 0; r <= 2 * H; ++r) { std::string line; for (int c = 0; c <= 2 * W; ++c) line += (r & 1) && (c & 1) ? rows[(size_t)(r / 2)][(size_t)(c / 2)] : ' '; o += line + "\n"; }
            return o;
        };
        const std::vector<std::string> one = { "##########", "#....#####", "E....#####", "#.......X#", "#....#####", "##########" };
        const std::vector<std::string> two = { "##########", "####.....#", "E...ooo..#", "####.....#", "##########", "##########" };
        const std::string head = "megadungeon: Test Deeps\ntheme: ruin\ndanger: deadly\nrest: empty\nstory: A test.\nreference: reference/a.jpg\n";
        const std::string l1 = "level: Upper\nsquares: 10 6\nfeet: 5\nmap\n" + drawing(one) + "area 3: Guard room\n  at: 1 1 4 4\n  creatures: 4 goblin, 1 hobgoblin\n  gold: 40\n  text: First line.\n  text: Second line.\n";
        const std::string l2 = "level: Lower\nsquares: 10 6\nmap\n" + drawing(two) + "area 1: Hall\n  at: 4 1 8 3\n  kind: boss\n  creatures: 1 bugbear\n  items: silver chalice 50, iron key\n";
        MegaDungeon m; std::string err;
        CHECK(parseMega(head + l1 + l2, m, err)); if (!err.empty()) printf("%s\n", err.c_str());
        CHECK(m.name == "Test Deeps" && m.kind == MK_DUNGEON && m.danger == SD_DEADLY && !m.restRolled && m.levels.size() == 2 && m.refs.size() == 1);
        if (m.levels.size() == 2) {
            const MegaLevel& a = m.levels[0]; const MegaLevel& b = m.levels[1];
            CHECK(a.grid.entX == 0 && a.grid.entY == 2 && a.grid.exitX == 8 && a.grid.exitY == 3 && a.plan.exitDir == 0 && a.plan.exitWay.size() >= 9);
            CHECK(a.plan.rooms.size() == 1 && a.plan.rooms[0].key == 3 && a.plan.rooms[0].x1 == 5);
            CHECK(b.grid.exitX < 0 && b.plan.rooms.size() == 1 && b.plan.rooms[0].key == 1);
            const MegaArea* g = m.area(1, 3); const MegaArea* h = m.area(2, 1);
            CHECK(g && g->creatures.size() == 2 && g->creatures[0].count == 4 && g->creatures[0].creature == "GOBLIN" && g->gold == 40 && g->text == "First line. Second line." && g->type == -1);
            CHECK(h && h->type == RT_BOSS && h->items.size() == 2 && h->items[0] == "silver chalice 50" && !m.area(2, 3) && !m.area(3, 1));
            for (const MegaLevel& L : m.levels) for (const MegaArea& ar : L.areas) for (const MegaGroup& mg : ar.creatures) CHECK(rpg::creatureByName(mg.creature.c_str()) >= 0);
        }
        // what an area holds is not part of the world's shape; where it lies and what kind it is are
        { MegaDungeon o; std::string t = head + l1 + l2; t.replace(t.find("4 goblin, 1 hobgoblin"), 21, "2 orc"); t.replace(t.find("First line."), 11, "Other words"); CHECK(parseMega(t, o, err) && o.shape == m.shape); }
        { MegaDungeon o; std::string t = head + l1 + l2; t.replace(t.find("at: 1 1 4 4"), 11, "at: 1 1 4 3"); CHECK(parseMega(t, o, err) && o.shape != m.shape); }
        { MegaDungeon o; std::string t = head + l1 + l2; t.replace(t.find("kind: boss"), 10, "kind: trap"); CHECK(parseMega(t, o, err) && o.shape != m.shape); }
        // what is refused, each with its reason
        { MegaDungeon o; std::string t = head + l1 + l2; t.replace(t.find("X"), 1, "."); CHECK(!parseMega(t, o, err) && err.find("stair down") != std::string::npos); }
        { MegaDungeon o; CHECK(!parseMega(head, o, err) && err.find("no levels") != std::string::npos); }
        { MegaDungeon o; std::string t = head + l1 + l2; t.replace(t.find("at: 4 1 8 3"), 11, "at: 0 4 3 5"); CHECK(!parseMega(t, o, err) && err.find("area 1") != std::string::npos); }
        { MegaDungeon o; std::string t = head + l1 + l2; t.replace(t.find("theme: ruin"), 11, "theme: moon"); CHECK(!parseMega(t, o, err) && err.find("line 2") != std::string::npos); }
        { MegaDungeon o; std::string two2 = l2; two2.replace(two2.find("E"), 1, "."); CHECK(!parseMega(head + l1 + two2, o, err) && err.find("way in") != std::string::npos); }
        {   // looks, a creature's own square, the wandering table, creatures played by others, notes
            MegaDungeon o; std::string t = "art: Grey stone.\nwandering: 1d4 giant rat\nwandering: 2 ghoul; from the crypt\ncreature: Metallic Sister = ghoul\n" + head + l1 + l2;
            t.replace(t.find("creatures: 4 goblin, 1 hobgoblin"), 32, "look: Torture Chamber\n  creatures: 4 goblin at 2 3, 1 metallic sister\n  notes: The floor tilts.\n  art: Rust and soot.");
            const bool ok = parseMega(t, o, err); CHECK(ok); if (!ok) printf("%s\n", err.c_str());
            const MegaArea* g = o.area(1, 3);
            CHECK(g && g->look == RL_TORTURE && g->creatures.size() == 2 && g->creatures[0].creature == "GOBLIN" && g->creatures[0].x == 2 && g->creatures[0].y == 3 && g->creatures[1].x < 0);
            CHECK(g && g->notes == "The floor tilts." && g->art == "Rust and soot." && o.art == "Grey stone.");
            CHECK(o.wander.size() == 2 && o.wander[0].dice == 1 && o.wander[0].sides == 4 && o.wander[0].creature == "GIANT RAT" && o.wander[1].add == 2 && o.wander[1].creature == "GHOUL" && o.wander[1].note == "from the crypt");
            CHECK(o.creatureFor("METALLIC SISTER") == "ghoul" && o.creatureFor("goblin") == "goblin" && rpg::creatureByName(o.creatureFor(g ? g->creatures[1].creature : "").c_str()) >= 0);
            CHECK(o.shape != m.shape);                  // the look and the square are built
            std::string u = t; u.replace(u.find("look: Torture Chamber"), 21, "look: ballroom"); CHECK(!parseMega(u, o, err) && err.find("look:") != std::string::npos);
            CHECK(std::string(megaLookName(RL_LAB)) == "wizard's lab" && std::string(megaLookName(0)).empty());
        }
        CHECK(megaThemeKind("mine") == MK_MINE && megaThemeKind("Castle") == MK_CASTLE && megaThemeKind("tower") == MK_TOWER && megaThemeKind("sea") < 0);
        {   // the stand-in the repository ships
            std::ifstream in(std::string(VX_SOURCE_DIR) + "/megadungeons/examples/hollow-deeps/mega.txt", std::ios::binary); std::stringstream ss; ss << in.rdbuf();
            MegaDungeon e; err.clear(); const bool read = parseMega(ss.str(), e, err); CHECK(read && e.levels.size() == 3); if (!read) printf("%s\n", err.c_str());
            int areas = 0; for (const MegaLevel& L : e.levels) { areas += (int)L.areas.size(); CHECK(L.plan.reached == L.grid.floors()); for (const MegaArea& ar : L.areas) for (const MegaGroup& mg : ar.creatures) CHECK(rpg::creatureByName(mg.creature.c_str()) >= 0); }
            CHECK(areas == 60 && e.refs.size() == 3 && e.wander.size() == 4 && !e.art.empty());
            { int looks = 0; for (const MegaLevel& L : e.levels) for (const MegaArea& ar : L.areas) if (ar.look) ++looks; CHECK(looks >= 10); }
        }
        {   // the Crypt of Death: four levels, a pool to wade, traps, secret doors, creatures of its own
            std::ifstream in(std::string(VX_SOURCE_DIR) + "/megadungeons/crypt-of-death/mega.txt", std::ios::binary); std::stringstream ss; ss << in.rdbuf();
            MegaDungeon e; err.clear(); const bool read = parseMega(ss.str(), e, err); CHECK(read && e.levels.size() == 4 && !e.fixed); if (!read) printf("%s\n", err.c_str());
            if (read && e.levels.size() == 4) {
                int areas = 0, water = 0, secret = 0;
                for (const MegaLevel& L : e.levels) {
                    CHECK(L.plan.reached == L.grid.floors());
                    areas += (int)L.areas.size();
                    for (uint8_t ed : L.grid.ev) secret += ed == GE_SECRET; for (uint8_t ed : L.grid.eh) secret += ed == GE_SECRET;
                    for (const MegaArea& ar : L.areas) for (const MegaGroup& mg : ar.creatures) CHECK(rpg::creatureByName(e.creatureFor(mg.creature).c_str()) >= 0);
                }
                for (const MegaWander& w : e.wander) CHECK(rpg::creatureByName(e.creatureFor(w.creature).c_str()) >= 0);
                // its eight creatures are in the bestiary under their own names, with the numbers of its key, and are met nowhere else
                {
                    static const struct { const char* n; int lv, hp, ac; } own[] = { { "FLYING SKULL", 1, 3, 12 }, { "SKULL CLOUD", 2, 10, 12 }, { "CRYSTAL OOZE", 2, 9, 11 },
                        { "GUARDIAN STATUE", 2, 11, 15 }, { "SHADOW GIBBERER", 3, 11, 12 }, { "SPIDER", 0, 1, 11 }, { "BEAR", 5, 25, 13 }, { "HEADLESS SKELETON", 2, 11, 13 } };
                    for (auto& o : own) {
                        const int id = rpg::creatureByName(o.n); CHECK(id >= 0);
                        if (id < 0) continue;
                        const rpg::Creature& c = rpg::creature(id);
                        CHECK(c.foe.level == o.lv && c.foe.hp == o.hp && c.foe.armor == o.ac && c.habitat == 0);
                        std::string low = o.n; for (char& ch : low) ch = (char)std::tolower((unsigned char)ch);
                        CHECK(rpg::creatureByName(e.creatureFor(low).c_str()) == id);
                    }
                    CHECK(rpg::creatureByName("spider") != rpg::creatureByName("spider swarm"));
                    for (uint32_t hsh = 1; hsh < 4000; ++hsh) { int n = 0; int id = rpg::pickEncounter((int)(hsh % 6), (int)(hsh % 6), (int)(hsh % 32), (float)(hsh % 300), hsh * 2654435761u, n); CHECK(id < 0 || rpg::creature(id).habitat != 0); }
                }
                const GridMap& g = e.levels[0].grid;
                for (size_t i = 0; i < g.feat.size(); ++i) if (g.feat[i] == GF_WATER) { ++water; CHECK(g.cell[i] == GC_CAVE); }
                CHECK(areas == 22 && water == 53 && secret == 6);
                for (int l = 0; l < 3; ++l) CHECK(e.levels[(size_t)l].grid.exitX >= 0);
                const MegaArea* a3 = e.area(1, 3); const MegaArea* a12 = e.area(3, 12); const MegaArea* a15 = e.area(3, 15); const MegaArea* a80 = e.area(2, 80);
                CHECK(a3 && a3->events.size() == 1 && a3->events[0].kind == ME_TRAP && !a3->events[0].repeats && a3->events[0].stat == 1 && a3->events[0].dc == 15 && a3->events[0].dice == 1 && a3->events[0].sides == 6);
                CHECK(a12 && a12->events.size() == 1 && a12->events[0].kind == ME_TRAP && a12->events[0].dice == 2);
                CHECK(a15 && a15->events.size() == 1 && a15->events[0].kind == ME_LOCK && a15->events[0].dc == 18);
                CHECK(a80 && a80->creatures.size() == 1 && a80->creatures[0].mood == 1);
                MegaEvent ev; std::string why;
                CHECK(parseMegaEvent("trap; every 3 rounds; CON 12 or 1d4; gas hisses from the walls", ev, why) && ev.kind == ME_TRAP && ev.repeats && ev.every == 3 && ev.stat == 2);
            }
        }
        {   // the Forge of the Metallic Sisters: one level, lava, eight keyed rooms, creatures of its own
            std::ifstream in(std::string(VX_SOURCE_DIR) + "/megadungeons/forge-of-the-metallic-sisters/mega.txt", std::ios::binary); std::stringstream ss; ss << in.rdbuf();
            MegaDungeon e; err.clear(); const bool read = parseMega(ss.str(), e, err); CHECK(read && e.levels.size() == 1); if (!read) printf("%s\n", err.c_str());
            if (read && e.levels.size() == 1) {
                const MegaLevel& L = e.levels[0];
                CHECK(L.areas.size() == 8 && L.plan.reached == L.grid.floors() && e.wander.size() == 4);
                int lava = 0; for (uint8_t f : L.grid.feat) if (f == GF_LAVA) ++lava;
                CHECK(lava == 74);
                for (const MegaArea& ar : L.areas) for (const MegaGroup& mg : ar.creatures) CHECK(rpg::creatureByName(e.creatureFor(mg.creature).c_str()) >= 0);
                // the way to the forge's island comes from the north, not across the lava
                for (size_t i = 0; i < L.plan.rooms.size(); ++i) if (L.plan.rooms[i].key == 7) for (const glm::ivec2& c : L.plan.ways[i]) CHECK(L.grid.featAt(c.x, c.y) != GF_LAVA);
                CHECK(megaLookName(RL_FORGE) == std::string("forge"));
                {   // its secret door behind the library, and who is friendly
                    int secret = 0; for (uint8_t ed : L.grid.ev) secret += ed == GE_SECRET; for (uint8_t ed : L.grid.eh) secret += ed == GE_SECRET;
                    CHECK(secret == 1);
                    const MegaArea* a2 = e.area(1, 2); const MegaArea* a4 = e.area(1, 4); const MegaArea* a6 = e.area(1, 6);
                    CHECK(a2 && a2->creatures.size() == 2 && a2->creatures[0].mood == 1 && a2->creatures[0].creature == "BRONZE SCHOLAR");
                    CHECK(a4 && a4->creatures.size() == 4 && a4->creatures[3].mood == 2 && a4->creatures[3].x >= 0);
                    CHECK(a6 && !a6->creatures.empty() && a6->creatures[0].mood == 0);
                }
                {   // its room events
                    const MegaArea* a1 = e.area(1, 1); const MegaArea* a3 = e.area(1, 3); const MegaArea* a5 = e.area(1, 5); const MegaArea* a7 = e.area(1, 7); const MegaArea* a8 = e.area(1, 8);
                    CHECK(a1 && a1->events.size() == 1 && a1->events[0].kind == ME_GRAVITY && a1->events[0].every == 2 && a1->events[0].stat == 1 && a1->events[0].dc == 15 && a1->events[0].dice == 3 && a1->events[0].sides == 6 && !a1->events[0].xp);
                    CHECK(a3 && a3->events.size() == 1 && a3->events[0].kind == ME_CURSE && a3->events[0].stat == 5 && a3->events[0].dc == 15 && a3->events[0].xp && a3->events[0].dice == 1 && a3->items.size() == 15);
                    CHECK(a5 && a5->events.size() == 1 && a5->events[0].kind == ME_LIGHTNING && a5->events[0].every == 1 && a5->events[0].untilLoot && a5->events[0].dc == 12);
                    CHECK(a7 && a7->events.size() == 1 && a7->events[0].kind == ME_DIM && a7->events[0].factor == 4.f);
                    CHECK(a8 && a8->events.size() == 1 && a8->events[0].kind == ME_LOCK && a8->events[0].dc == 21);
                    MegaEvent ev; std::string why;
                    CHECK(!parseMegaEvent("earthquake; every round", ev, why) && !why.empty());
                    MegaDungeon pm;                             // the creator's pens are kept, and nothing else in the head slips by
                    CHECK(parseMega("megadungeon: Pens\npen: hatch\ncave pen: jagged\nlevel: One\nsquares: 3 3\nmap\n+ + + +\n #.#\n+ + + +\n #E#\n+ + + +\n #.#\n+ + + +\n", pm, why) ? pm.pen == "hatch" && pm.cavePen == "jagged" : why.find("pen") == std::string::npos);
                    CHECK(parseMegaEvent("gravity; every 3 rounds; STR 9 or 2d4; The floor heaves", ev, why) && ev.every == 3 && ev.stat == 0 && ev.dc == 9 && ev.dice == 2 && ev.sides == 4 && ev.text == "The floor heaves");
                }
            }
        }
        printf(fails ? "%d checks FAILED\n" : "mega dungeon checks passed\n", fails);
    }
    // ---- the hand-drawn world map (WorldMap.h) ----
    {
        using namespace worldgen;
        std::string text = "; a test\nworld: Test Isle\nsize: 800\ndungeon 1: name = The Pit; map = pit.txt\ntower 1: kind = keep\ncaves 1: at = 4, 9\nmap\n";
        const char* rows[12] = {
            "~~~~~~~~~~~~~~~~",
            "~~....^^^^....~~",
            "~....^^=^^^....~",
            "~..ff.^^^^..l..~",
            "~..ffT.....ll..~",
            "~..ff..C...lr..~",
            "~......D....r..~",
            "~..hh..W..ssr..~",
            "~..hh.....ssr..~",
            "~....mm.....r..~",
            "~~...mm....~r.~~",
            "~~~~~~~~~~~~~~~~" };
        for (const char* r : rows) text += std::string(r) + "\n";
        std::string err; WorldMap w;
        CHECK(isWorldText(text) && !isWorldText("name: x\nsquares: 3 3\nmap\n"));
        CHECK(parseWorldText(text, "", w, err));
        CHECK(w.name == "Test Isle" && w.W == 16 && w.H == 12 && w.size == 800.f);
        CHECK(w.count(WS_TOWN) == 1 && w.count(WS_CASTLE) == 1 && w.count(WS_DUNGEON) == 1 && w.count(WS_TOWER) == 1 && w.count(WS_CAVES) == 1);
        CHECK(w.site(WS_DUNGEON, 1) && w.site(WS_DUNGEON, 1)->name == "The Pit" && w.site(WS_DUNGEON, 1)->map == "pit.txt" && w.site(WS_TOWER, 1)->towerKind == 1);
        CHECK(w.site(WS_CAVES, 1) && (int)w.site(WS_CAVES, 1)->x == 4 && (int)w.site(WS_CAVES, 1)->y == 9);
        CHECK(w.at(7, 2) == WT_PASS && w.at(3, 3) == WT_FOREST && w.at(12, 3) == WT_LAKE && w.at(10, 7) == WT_SWAMP && w.at(5, 9) == WT_MOOR && w.at(3, 7) == WT_HILLS);
        CHECK(w.riverAt(12, 6) && w.at(12, 6) != WT_SEA && w.at(12, 6) != WT_LAKE && w.at(5, 4) != WT_SEA);       // land under the river and under the town
        { WorldMap w2; CHECK(parseWorldText(writeWorldText(w), "", w2, err) && w2.cell == w.cell && w2.river == w.river && w2.sites.size() == w.sites.size() && w2.site(WS_DUNGEON, 1)->map == "pit.txt"); }
        { WorldMap b; std::string t2 = text; t2.replace(t2.find("~..hh..W"), 8, "~..hh..Q"); CHECK(!parseWorldText(t2, "", b, err) && !err.empty()); }
        { WorldMap b; std::string t2 = text; t2.replace(t2.find("dungeon 1:"), 10, "dungeon 4:"); CHECK(!parseWorldText(t2, "", b, err)); }
        // the fields the planner reads
        noise::init(7);
        std::shared_ptr<const UserLand> L = buildUserLand(w, 832.f, 832.f);
        CHECK(L->cell > 45.f && L->cell < 47.f && L->landKm2 > 0.2f && L->landKm2 < 0.45f);
        auto mid = [&](int x, int y) { return L->origin + glm::vec2(x + 0.5f, y + 0.5f) * L->cell; };
        { glm::vec2 q = mid(8, 6); CHECK(L->at(L->coast, q.x, q.y) > 40.f); q = mid(0, 0); CHECK(L->at(L->coast, q.x, q.y) < -10.f); }
        { glm::vec2 q = mid(7, 2); CHECK(L->at(L->mount, q.x, q.y) > 10.f && L->mounts.size() == 1 && L->passes.size() == 1 && glm::length(L->passes[0] - q) < 60.f); }
        { glm::vec2 q = mid(3, 4); CHECK(L->at(L->forest, q.x, q.y) > 5.f); q = mid(8, 8); CHECK(L->at(L->forest, q.x, q.y) < -20.f); }
        CHECK(L->lakes.size() == 1 && L->swamps.size() == 1 && L->rivers.size() == 1 && L->rivers[0].size() > 6);
        CHECK(L->count(WS_TOWER) == 1 && L->sites.size() == 5 && L->sites[0].kind == WS_TOWN && glm::length(L->sites[0].p - mid(5, 4)) < 1.f);
        // the example world
        {
            const std::string dir = std::string(VX_SOURCE_DIR) + "/maps/examples/worlds";
            std::ifstream in(dir + "/isle_of_the_grey_pass.txt", std::ios::binary); std::stringstream ss; ss << in.rdbuf();
            WorldMap e; CHECK(parseWorldText(ss.str(), dir, e, err));
            CHECK(e.W == 56 && e.H == 56 && e.count(WS_DUNGEON) == 2 && e.count(WS_CAVES) == 2 && e.count(WS_MINES) == 1 && e.count(WS_TOWER) == 5 && e.site(WS_DUNGEON, 1)->map == "sunken_vault.txt");
        }
        printf(fails ? "%d checks FAILED\n" : "world map checks passed\n", fails);
    }
    // ---- overland hexes, settlements and the dice of an encounter area (rulebook pages 130 to 135) ----
    {
        using namespace worldgen;
        const int before = fails;
        // hex danger d6: 1 safe, 2-3 unsafe, 4-5 risky, 6 deadly
        { const int want[7] = { 0, 0, 1, 1, 2, 2, 3 }; for (int d = 1; d <= 6; ++d) CHECK(hexDangerOf(d) == want[d]); }
        // the location d20
        CHECK(poiLocationOf(1) == PL_TOWER && poiLocationOf(2) == PL_KEEP && poiLocationOf(3) == PL_LANDMARK && poiLocationOf(4) == PL_LANDMARK);
        CHECK(poiLocationOf(5) == PL_TEMPLE && poiLocationOf(6) == PL_BARROWS && poiLocationOf(7) == PL_VILLAGE && poiLocationOf(8) == PL_VILLAGE);
        CHECK(poiLocationOf(9) == PL_TOWN && poiLocationOf(10) == PL_TOWN && poiLocationOf(11) == PL_CITY && poiLocationOf(12) == PL_RAVINE);
        CHECK(poiLocationOf(13) == PL_NEST && poiLocationOf(14) == PL_NEST && poiLocationOf(15) == PL_HERMIT && poiLocationOf(16) == PL_CAVES && poiLocationOf(17) == PL_CAVES);
        CHECK(poiLocationOf(18) == PL_DOLMENS && poiLocationOf(19) == PL_CAMP && poiLocationOf(20) == PL_SHRINE);
        for (int d = 1; d <= 20; ++d) CHECK(poiDevelopmentName(poiDevelopmentOf(d))[0] != 0 && poiLocationName(poiLocationOf(d))[0] != 0);
        for (int d = 1; d <= 8; ++d) CHECK(cataclysmName(d)[0] != 0);
        // the dice of the hexes: the same every time, one hex in six holds a point of interest, the danger die is fair
        int poi = 0, dropped = 0, n = 0, danger[4] = { 0 }, loc[20] = { 0 };
        for (int r = 0; r < 120; ++r) for (int c = 0; c < 120; ++c) {
            const HexRoll h = rollHex(7, c, r), again = rollHex(7, c, r), all = rollHex(7, c, r, true);
            CHECK(h.dangerD6 == again.dangerD6 && h.poiD6 == again.poiD6 && h.location == again.location && h.development == again.development);
            CHECK(h.danger == hexDangerOf(h.dangerD6) && h.dangerD6 >= 1 && h.dangerD6 <= 6);
            ++n; ++danger[h.danger];
            if (all.poi()) { ++poi; ++loc[all.locationD20 - 1]; CHECK(all.location == poiLocationOf(all.locationD20) && all.developmentD20 >= 1 && all.developmentD20 <= 20); }
            if (all.poi() && !h.poi()) { ++dropped; CHECK(all.location == PL_VILLAGE || all.location == PL_TOWN || all.location == PL_CITY); }
            if (h.poi()) CHECK(h.location != PL_VILLAGE && h.location != PL_TOWN && h.location != PL_CITY && h.location != PL_NONE);
            if (h.poi() && h.cataclysm) CHECK(h.cataclysm >= 1 && h.cataclysm <= 8);
        }
        CHECK(std::abs(poi - n / 6) < n / 60 && std::abs(dropped - poi / 4) < poi / 20);
        CHECK(std::abs(danger[0] - n / 6) < n / 60 && std::abs(danger[1] - n / 3) < n / 60 && std::abs(danger[2] - n / 3) < n / 60 && std::abs(danger[3] - n / 6) < n / 60);
        for (int d = 0; d < 20; ++d) CHECK(loc[d] > poi / 40);
        // settlements: the kind by the d6, so many dice, the seat of government on the highest, 1d4 points of interest to a district
        { const int dice[4] = { 3, 4, 6, 8 }, sides[4] = { 4, 4, 6, 8 }; for (int t = 0; t < 4; ++t) CHECK(settleDice(t) == dice[t] && settleSides(t) == sides[t]); }
        int kinds[4] = { 0 }, align[3] = { 0 };
        for (uint32_t id = 0; id < 600; ++id) {
            const SettlePlan p = rollSettlement(99, id), q = rollSettlement(99, id);
            CHECK(p.name == q.name && p.type == q.type && p.districts.size() == q.districts.size() && !p.name.empty());
            CHECK(p.type == (p.typeD6 == 1 ? SE_VILLAGE : p.typeD6 <= 3 ? SE_TOWN : p.typeD6 <= 5 ? SE_CITY : SE_METROPOLIS));
            CHECK((int)p.districts.size() == settleDice(p.type) && p.cols * p.rows >= (int)p.districts.size() && p.walled() == (p.type != SE_VILLAGE));
            ++kinds[p.type]; ++align[p.alignment];
            int top = 0, seats = 0; std::vector<int> cells;
            for (const SettleDistrict& d : p.districts) {
                CHECK(d.roll >= 1 && d.roll <= settleSides(p.type) && d.pois >= 1 && d.pois <= 4 && d.cell >= 0 && d.cell < p.cols * p.rows);
                for (int k = 0; k < d.pois; ++k) CHECK(d.poi[k] >= 1 && d.poi[k] <= 6 && buildingName(districtBuilding(d.roll, d.poi[k]))[0] != 0);
                top = std::max(top, d.roll); seats += d.seat ? 1 : 0; cells.push_back(d.cell);
            }
            std::sort(cells.begin(), cells.end());
            CHECK(std::adjacent_find(cells.begin(), cells.end()) == cells.end());            // a block to a district
            CHECK(seats == 1 && p.seat >= 0 && p.seat < (int)p.districts.size() && p.districts[(size_t)p.seat].seat && p.districts[(size_t)p.seat].roll == top);
        }
        CHECK(std::abs(kinds[0] - 100) < 40 && std::abs(kinds[1] - 200) < 50 && std::abs(kinds[2] - 200) < 50 && std::abs(kinds[3] - 100) < 40);
        CHECK(std::abs(align[0] - 300) < 60 && std::abs(align[1] - 200) < 50 && std::abs(align[2] - 100) < 40);
        CHECK(rollSettlement(5, 1, SE_VILLAGE).type == SE_VILLAGE && rollSettlement(5, 1, SE_METROPOLIS).districts.size() == 8);
        CHECK(std::string(districtName(DS_SLUMS)) != districtName(DS_CASTLE) && std::string(settlementNameOf(SE_TOWN, 1)) != settlementNameOf(SE_TOWN, 8));
        // an encounter area's dice: the size die says how many d10, the highest is the master and never lies at the way in
        for (uint32_t id = 0; id < 300; ++id) {
            const AreaDice a = rollAreaDice(11, id), b = rollAreaDice(11, id);
            CHECK((int)a.dice.size() == roomsOf(a.size) && a.size == b.size && a.boss == b.boss && a.boss > 0 && a.boss < (int)a.dice.size());
            int top = 0, masters = 0;
            for (const SiteRoom& r : a.dice) { CHECK(r.roll >= 1 && r.roll <= 10 && r.a >= 1 && r.a <= 6 && r.b >= 1 && r.b <= 6 && r.type == roomTypeOf(r.roll)); top = std::max(top, r.roll); masters += r.objective ? 1 : 0; }
            CHECK(masters == 1 && a.dice[(size_t)a.boss].objective && a.dice[(size_t)a.boss].roll == top);
        }
        CHECK(roomsOf(SZ_SMALL) == 5 && roomsOf(SZ_MEDIUM) == 8 && roomsOf(SZ_LARGE) == 12);
        // a world map with settlements
        {
            std::string text = "world: Two Towns\nsettlement 2: name = Low Ford; kind = village\nmap\n~~~~~~~~\n~..S...~\n~.T....~\n~......~\n~......~\n~......~\n~....S.~\n~~~~~~~~\n", err;
            WorldMap w; CHECK(parseWorldText(text, "", w, err)); if (!err.empty()) printf("%s\n", err.c_str());
            CHECK(w.count(WS_SETTLEMENT) == 2 && w.site(WS_SETTLEMENT, 2) && w.site(WS_SETTLEMENT, 2)->name == "Low Ford" && w.site(WS_SETTLEMENT, 2)->towerKind == SE_VILLAGE && w.site(WS_SETTLEMENT, 1)->towerKind < 0);
            WorldMap w2; CHECK(parseWorldText(writeWorldText(w), "", w2, err) && w2.count(WS_SETTLEMENT) == 2 && w2.site(WS_SETTLEMENT, 2)->towerKind == SE_VILLAGE && w2.site(WS_SETTLEMENT, 2)->name == "Low Ford");
        }
        printf(fails > before ? "%d checks FAILED\n" : "overland checks passed\n", fails - before);
    }
    return fails ? 1 : 0;
}
