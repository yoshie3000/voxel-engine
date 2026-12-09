#include "game/Stats.h"
#include "game/Bestiary.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace rpg {

// ---------------------------------------------------------------------------
// tables
// ---------------------------------------------------------------------------
// Indexed like ActorKind: player, goblin, skeleton archer, cave troll, giant bat.
//   LV  HP  AC   attack      second attack   S   D   C   I   W  Ch   undead regen treasure%
static const Foe kFoes[] = {
    { 1,  1, 10,   0, 1, 4,    0, 0, 0,    { 0,  0,  0,  0,  0,  0 }, false, 0,   0 },
    { 1,  5, 11,   0, 1, 4,    0, 0, 0,    { 0,  1,  1, -1, -1, -2 }, false, 0,  50 },     // club
    { 2, 11, 13,   0, 1, 4,    0, 0, 0,    { 1,  0,  2, -2,  0, -1 }, true,  0,  50 },     // shortbow
    { 5, 24, 12,   4, 1, 6,    4, 1, 10,   { 3,  2,  2, -1,  0, -1 }, false, 2, 100 },     // claw, or now and then the bite; guards a lair
    { 2,  9, 12,   2, 1, 6,    0, 0, 0,    { -1, 2,  0, -3,  1, -3 }, false, 0,  50 },     // bite
};
const Foe& foe(int k) {
    if (k >= kFirstCreatureKind) { const Creature* c = creatureOf(k); if (c) return c->foe; }
    return kFoes[k >= 0 && k < (int)(sizeof(kFoes) / sizeof(kFoes[0])) ? k : 0];
}

int modifier(int s) {
    if (s <= 3) return -4;
    if (s >= 18) return 4;
    return (s - 10) / 2 - ((s < 10 && (s & 1)) ? 1 : 0);      // 4-5 -3, 6-7 -2, 8-9 -1, 10-11 0, 12-13 +1 ...
}

static const char* kAbility[] = { "STR", "DEX", "CON", "INT", "WIS", "CHA" };
static const char* kAbilityLong[] = { "STRENGTH", "DEXTERITY", "CONSTITUTION", "INTELLIGENCE", "WISDOM", "CHARISMA" };
static const char* kClass[] = { "FIGHTER", "WIZARD", "THIEF", "PRIEST" };
const char* abilityName(int a) { return kAbility[std::clamp(a, 0, 5)]; }
const char* abilityLongName(int a) { return kAbilityLong[std::clamp(a, 0, 5)]; }
const char* className(int c) { return kClass[std::clamp(c, 0, 3)]; }

static const int kHitDie[CLASS_COUNT] = { 8, 4, 4, 6 };
static const int kPrime[CLASS_COUNT] = { STR, INT, DEX, WIS };
int Sheet::hitDie() const { return kHitDie[cls]; }

std::string effectText(const Effect& e) {
    char b[96];
    switch (e.type) {
    case FX_ABILITY:    snprintf(b, sizeof(b), "+%d %s", e.amount, abilityLongName(e.ability)); break;
    case FX_ATTACK:     snprintf(b, sizeof(b), "+%d TO ATTACK ROLLS", e.amount); break;
    case FX_SPELL:      snprintf(b, sizeof(b), "+%d TO CASTING ROLLS", e.amount); break;
    case FX_ARMOR:      snprintf(b, sizeof(b), "+%d ARMOR CLASS", e.amount); break;
    case FX_MASTERY:    snprintf(b, sizeof(b), "SWORD MASTERY +%d", e.amount); break;
    case FX_BACKSTAB:   snprintf(b, sizeof(b), "BACKSTAB +%d DIE", e.amount); break;
    case FX_SURE_CAST:  snprintf(b, sizeof(b), "CAST WITH BEST OF 2 ROLLS"); break;
    case FX_SPELL_DICE: snprintf(b, sizeof(b), "+%d DIE ON YOUR GREAT SPELL", e.amount); break;
    case FX_QUICK_CAST: snprintf(b, sizeof(b), "Q READY %d%% SOONER", e.amount); break;
    case FX_FLEET:      snprintf(b, sizeof(b), "%d%% FASTER ON FOOT", e.amount); break;
    case FX_ABILITY_OF: {
        int n = snprintf(b, sizeof(b), "+%d ", e.amount), left = 0;
        for (int a = 0; a < ABILITY_COUNT; ++a) if (e.ability >> a & 1) ++left;
        for (int a = 0; a < ABILITY_COUNT; ++a) if (e.ability >> a & 1) { --left; n += snprintf(b + n, sizeof(b) - n, "%s%s", abilityName(a), left > 1 ? ", " : (left == 1 ? " OR " : "")); }
        break;
    }
    default:            snprintf(b, sizeof(b), "%d POINTS FOR ANY ABILITIES", e.amount); break;
    }
    return b;
}

// ---------------------------------------------------------------------------
// creation and growth
// ---------------------------------------------------------------------------
void Sheet::create(int heroClass, Rng& rng) {
    *this = Sheet();
    cls = std::clamp(heroClass, 0, CLASS_COUNT - 1);
    int best = 0;
    for (int a = 0; a < ABILITY_COUNT; ++a) { score[a] = rng.dice(3, 6); if (score[a] > score[best]) best = a; }
    std::swap(score[best], score[kPrime[cls]]);
    // A full hit die at level 1 plus kStartHp: a real-time fight lands far more blows than a
    // tabletop round does, and a 3 hit point wizard would not live to see the cave.
    maxHp = std::max(1, hitDie() + kStartHp + mod(CON));
    rollTalent(rng);
}

void Sheet::apply(const Effect& in, int atLevel) {
    Effect e = in;
    if (e.type == FX_SURE_CAST && sureCast) e = { FX_SPELL, 0, 1 };      // already has it: the roll itself improves
    switch (e.type) {
    case FX_ABILITY:    score[e.ability] = std::min(18, score[e.ability] + e.amount); break;
    case FX_ATTACK:     attackBonus += e.amount; break;
    case FX_SPELL:      spellBonus += e.amount; break;
    case FX_ARMOR:      armorBonus += e.amount; break;
    case FX_MASTERY:    mastery += e.amount; break;
    case FX_BACKSTAB:   backstabDice += e.amount; break;
    case FX_SURE_CAST:  sureCast = true; break;
    case FX_SPELL_DICE: spellDice += e.amount; break;
    case FX_QUICK_CAST: quickCast = std::min(60, quickCast + e.amount); break;
    case FX_FLEET:      fleet = std::min(30, fleet + e.amount); break;
    default: return;
    }
    char b[128];
    snprintf(b, sizeof(b), "L%d  %s", atLevel, effectText(e).c_str());
    talents.push_back(b);
}

// One talent, rolled on 2d6 against the class's table. A result that names several abilities,
// and the double six, is left for the player to settle on the sheet.
void Sheet::rollTalent(Rng& rng) {
    int r = rng.dice(2, 6);
    auto now = [&](int type, int amount = 1) { apply({ type, 0, amount }, level); };
    auto pick = [&](std::initializer_list<Effect> opts) { pending.push_back({ level, opts }); };
    if (r == 12) { pending.push_back({ level, talentMenu() }); return; }      // any talent of the table, or two ability points
    switch (cls) {
    case FIGHTER:
        if (r == 2) now(FX_MASTERY);
        else if (r <= 6) now(FX_ATTACK);
        else if (r <= 9) pick({ { FX_ABILITY, STR, 2 }, { FX_ABILITY, DEX, 2 }, { FX_ABILITY, CON, 2 } });
        else now(FX_ARMOR);
        break;
    case WIZARD:
        if (r == 2) now(FX_QUICK_CAST, 15);
        else if (r <= 7) pick({ { FX_ABILITY, INT, 2 }, { FX_SPELL, 0, 1 } });
        else if (r <= 9) now(FX_SURE_CAST);
        else now(FX_SPELL_DICE);
        break;
    case THIEF:
        if (r == 2) now(FX_FLEET, 6);
        else if (r <= 5) now(FX_BACKSTAB);
        else if (r <= 9) pick({ { FX_ABILITY, STR, 2 }, { FX_ABILITY, DEX, 2 }, { FX_ABILITY, CHA, 2 } });
        else now(FX_ATTACK);
        break;
    default:   // PRIEST
        if (r == 2) now(FX_SURE_CAST);
        else if (r <= 6) now(FX_ATTACK);
        else if (r <= 9) now(FX_SPELL);
        else pick({ { FX_ABILITY, STR, 2 }, { FX_ABILITY, WIS, 2 } });
        break;
    }
}

std::vector<Effect> Sheet::talentMenu() const {
    const Effect points{ FX_FREE_POINT, 0, 2 };
    switch (cls) {
    case FIGHTER: return { { FX_MASTERY, 0, 1 }, { FX_ATTACK, 0, 1 }, { FX_ABILITY_OF, 1 << STR | 1 << DEX | 1 << CON, 2 }, { FX_ARMOR, 0, 1 }, points };
    case WIZARD:  return { { FX_QUICK_CAST, 0, 15 }, { FX_ABILITY, INT, 2 }, { FX_SPELL, 0, 1 }, { FX_SURE_CAST, 0, 1 }, { FX_SPELL_DICE, 0, 1 }, points };
    case THIEF:   return { { FX_FLEET, 0, 6 }, { FX_BACKSTAB, 0, 1 }, { FX_ABILITY_OF, 1 << STR | 1 << DEX | 1 << CHA, 2 }, { FX_ATTACK, 0, 1 }, points };
    default:      return { { FX_SURE_CAST, 0, 1 }, { FX_ATTACK, 0, 1 }, { FX_SPELL, 0, 1 }, { FX_ABILITY_OF, 1 << STR | 1 << WIS, 2 }, points };
    }
}

int Sheet::addXp(int amount, Rng& rng) {
    if (level >= kMaxLevel || amount <= 0) return 0;
    xp += amount;
    int gained = 0;
    while (level < kMaxLevel && xp >= xpToNext()) {
        xp -= xpToNext();
        ++level; ++gained;
        maxHp += rng.die(hitDie());
        if (level & 1) rollTalent(rng);
    }
    if (level >= kMaxLevel) xp = 0;
    return gained;
}

void Sheet::choose(int option) {
    if (pending.empty()) return;
    Choice c = pending.front();
    if (option < 0 || option >= (int)c.options.size()) return;
    int conBefore = mod(CON);
    Effect e = c.options[option];
    pending.erase(pending.begin());
    if (e.type == FX_FREE_POINT) {                 // one further pick for every point
        Choice any; any.level = c.level;
        for (int a = 0; a < ABILITY_COUNT; ++a) any.options.push_back({ FX_ABILITY, a, 1 });
        pending.insert(pending.begin(), (size_t)std::clamp(e.amount, 1, 4), any);
    } else if (e.type == FX_ABILITY_OF) {
        Choice which; which.level = c.level;
        for (int a = 0; a < ABILITY_COUNT; ++a) if (e.ability >> a & 1) which.options.push_back({ FX_ABILITY, a, e.amount });
        if (!which.options.empty()) pending.insert(pending.begin(), which);
    } else apply(e, c.level);
    // Hardier from now on: the hit points owed at level 1 follow the new modifier.
    if (mod(CON) != conBefore) maxHp = std::max(1, maxHp + mod(CON) - conBefore);
}

void Sheet::chooseForMe() {
    while (!pending.empty()) {
        const Choice& c = pending.front();
        int best = 0;
        for (int i = 0; i < (int)c.options.size(); ++i) {
            const Effect& o = c.options[i];
            if ((o.type == FX_ABILITY && o.ability == kPrime[cls]) || (o.type == FX_ABILITY_OF && (o.ability >> kPrime[cls] & 1))) best = i;
        }
        choose(best);
    }
}

// ---------------------------------------------------------------------------
// derived numbers
// ---------------------------------------------------------------------------
// The fighter wears plate, the priest mail and a shield, the thief leather, the wizard a robe.
int Sheet::armorClass() const {
    switch (cls) {
    case FIGHTER: return 15 + armorBonus;
    case PRIEST:  return 13 + 2 + mod(DEX) + armorBonus;
    case THIEF:   return 11 + mod(DEX) + armorBonus;
    default:      return 10 + mod(DEX) + armorBonus;
    }
}
const char* Sheet::armorText() const {
    switch (cls) {
    case FIGHTER: return "PLATE";
    case PRIEST:  return "MAIL AND SHIELD + DEX";
    case THIEF:   return "LEATHER + DEX";
    default:      return "ROBE + DEX";
    }
}

int Sheet::attackMod(Action a) const {
    switch (a) {
    case ACT_MELEE:
        if (cls == THIEF) return std::max(mod(STR), mod(DEX)) + attackBonus;       // daggers go with the quicker hand
        return mod(STR) + attackBonus + (cls == FIGHTER ? mastery + level / 2 : 0);
    case ACT_BOW:   return mod(DEX) + attackBonus;
    default:        return mod(castingAbility()) + spellBonus;
    }
}

void Sheet::damageDice(Action a, bool backstab, int& n, int& sides, int& flat) const {
    n = 1; sides = 4; flat = 0;
    switch (a) {
    case ACT_MELEE:
        if (cls == FIGHTER) { sides = 8; flat = mastery + level / 2; }
        else if (cls == PRIEST) sides = 10;
        else if (cls == THIEF && backstab) n += 1 + level / 2 + backstabDice;
        break;
    case ACT_BOW:   sides = cls == FIGHTER ? 8 : 4; break;
    case ACT_BOLT:  break;
    case ACT_BLAST: sides = 6; n = cls == WIZARD ? std::min(4, 2 + (level - 1) / 2) + spellDice : 2; break;      // the full 4d6 from level 5
    case ACT_HEAL:  sides = 6; n = 1 + level / 2 + spellDice; break;
    default: break;
    }
}

std::string Sheet::damageText(Action a, bool backstab) const {
    int n, sides, flat;
    damageDice(a, backstab, n, sides, flat);
    char b[32];
    if (flat) snprintf(b, sizeof(b), "%dD%d+%d", n, sides, flat);
    else snprintf(b, sizeof(b), "%dD%d", n, sides);
    return b;
}

float Sheet::rollDamage(Action a, bool backstab, Rng& rng) const {
    int n, sides, flat;
    damageDice(a, backstab, n, sides, flat);
    return (rng.dice(n, sides) + flat) * kHpScale;
}

Roll Sheet::attack(Action a, float damage, int targetArmor, Rng& rng) const {
    Roll r;
    r.d20 = rng.die(20);
    if (a == ACT_BOLT) targetArmor = 11;           // a tier 1 spell: cast against 10 + tier, and always with the better of two dice
    if (a == ACT_BOLT || (a != ACT_MELEE && a != ACT_BOW && sureCast)) r.d20 = std::max(r.d20, rng.die(20));
    r.total = r.d20 + attackMod(a);
    r.need = targetArmor;
    if (r.d20 == 1) { r.miss = true; r.damage = 0; }
    else if (r.d20 == 20) { r.crit = true; r.damage = damage * 2.f; }
    else if (r.total < targetArmor) { r.miss = true; r.damage = 0; }
    else r.damage = damage;
    return r;
}

Roll Sheet::cast(float amount, int tier, Rng& rng) const {
    if (cls != WIZARD && cls != PRIEST) { Roll r; r.damage = amount; return r; }      // a thrown flask asks no roll
    return attack(ACT_BLAST, amount, 10 + tier, rng);
}

Roll foeAttack(int kind, int armorClass, Rng& rng, int which, int extra) {
    const Foe& f = foe(kind);
    bool second = which == 1 || (which < 0 && f.sides2 > 0 && rng.die(3) == 1);
    Roll r;
    r.d20 = rng.die(20);
    r.total = r.d20 + (second ? f.attack2 : f.attack);
    r.need = armorClass;
    float damage = ((second ? rng.dice(f.dice2, f.sides2) + f.bonus2 : rng.dice(f.dice, f.sides) + f.bonus) + extra) * kHpScale;
    if (r.d20 == 1 || (r.d20 != 20 && r.total < armorClass)) { r.miss = true; r.damage = 0; }
    else if (r.d20 == 20) { r.crit = true; r.damage = damage * 2.f; }
    else r.damage = damage;
    return r;
}

// ---------------------------------------------------------------------------
// treasure
// ---------------------------------------------------------------------------
// A creature's level picks its table; d100 picks the find. Values rise the way treasure does in
// the rules (most finds near the worth expected for the level, a few trinkets, rare enchanted
// prizes at the top); the finds themselves are this game's own.
namespace {
struct Find { int upTo; const char* name; int gp; };
const Find kLow[] = {       // creatures of level 0 to 3: a find is worth about 20 gp
    { 5, "BENT SPOON", 0 }, { 9, "POUCH OF COPPERS", 0 }, { 15, "SILVER TOOTH", 1 }, { 21, "BOOT FULL OF SILVER", 6 },
    { 25, "BOX OF GOLD COINS", 10 }, { 33, "WELL-MADE BLADE", 10 }, { 39, "PURSE OF GOLD", 12 }, { 45, "GOLDEN CUP", 15 },
    { 53, "SMALL PEARL", 20 }, { 61, "SILVERED DAGGERS", 20 }, { 67, "SPIDERSILK CLOAK", 25 }, { 73, "SAPPHIRE SHARD", 30 },
    { 79, "GOLD AND SILVER CIRCLET", 40 }, { 85, "FLAWED EMERALD", 60 }, { 87, "PAIR OF PEARLS", 80 }, { 91, "SPELL SCROLL", 80 },
    { 95, "ENCHANTED WAND", 100 }, { 99, "RUNE-MARKED ARMOR", 150 }, { 100, "ENCHANTED BLADE", 200 },
};
const Find kHigh[] = {      // level 4 and up: about 50 gp
    { 3, "LOOSE COPPERS", 0 }, { 5, "IRON KEY", 0 }, { 11, "GOLD NECKLACE", 10 }, { 17, "POUCH OF RARE SPICES", 15 },
    { 23, "CARVED BONE DICE", 25 }, { 29, "ETCHED COPPER FLASK", 30 }, { 37, "EMERALD RING", 40 }, { 45, "GILDED MACE", 50 },
    { 55, "JEWELLED SWORD", 50 }, { 61, "DWARF-MADE MAIL", 60 }, { 69, "GOLD-FRAMED MIRROR", 70 }, { 77, "CARVED IVORY TUSK", 80 },
    { 81, "BLACK STEEL PLATE", 130 }, { 83, "SPELL SCROLL", 140 }, { 91, "RARE POTION", 200 }, { 95, "RING OF POWER", 250 },
    { 99, "ENCHANTED ARMOR", 300 }, { 100, "GREAT ENCHANTED BLADE", 500 },
};
}  // namespace

Treasure rollTreasure(int foeLevel, Rng& rng) {
    bool high = foeLevel >= 4;
    const Find* table = high ? kHigh : kLow;
    int n = high ? (int)(sizeof(kHigh) / sizeof(Find)) : (int)(sizeof(kLow) / sizeof(Find));
    int roll = rng.die(100), expected = high ? 50 : 20;
    Treasure t;
    for (int i = 0; i < n; ++i) if (roll <= table[i].upTo) { t.name = table[i].name; t.gp = table[i].gp; break; }
    t.xp = roll >= 92 ? 3 : (t.gp * 2 >= expected ? 1 : 0);      // fabulous, normal, poor
    return t;
}

int Sheet::collect(const Treasure& t, Rng& rng) {
    gold += t.gp;
    char b[96];
    snprintf(b, sizeof(b), "%s  %d GP  +%d XP", t.name.c_str(), t.gp, t.xp);
    finds.push_back(b);
    if (finds.size() > 6) finds.erase(finds.begin());
    return addXp(t.xp, rng);
}

// ---------------------------------------------------------------------------
// the save file
// ---------------------------------------------------------------------------
bool Party::save(const std::string& path) const {
    FILE* f = fopen(path.c_str(), "w");
    if (!f) return false;
    fprintf(f, "heroes 1\n");
    for (int c = 0; c < CLASS_COUNT; ++c) {
        const Sheet& s = sheet[c];
        fprintf(f, "hero %d %d %d %d  %d %d %d %d %d %d  %d %d %d %d %d %d %d %d %d %d\n", c, s.level, s.xp, s.maxHp,
                s.score[0], s.score[1], s.score[2], s.score[3], s.score[4], s.score[5],
                s.attackBonus, s.spellBonus, s.armorBonus, s.mastery, s.backstabDice, s.spellDice, s.quickCast, s.fleet, (int)s.sureCast, s.gold);
        for (auto& t : s.talents) fprintf(f, "talent %d %s\n", c, t.c_str());
        for (auto& t : s.finds) fprintf(f, "find %d %s\n", c, t.c_str());
        for (auto& ch : s.pending) {
            fprintf(f, "choice %d %d %d", c, ch.level, (int)ch.options.size());
            for (auto& e : ch.options) fprintf(f, " %d %d %d", e.type, e.ability, e.amount);
            fprintf(f, "\n");
        }
    }
    fclose(f);
    return true;
}

bool Party::load(const std::string& path) {
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return false;
    Party p;
    bool have[CLASS_COUNT] = {};
    char line[512];
    int version = 0;
    if (!fgets(line, sizeof(line), f) || sscanf(line, "heroes %d", &version) != 1 || version != 1) { fclose(f); return false; }
    while (fgets(line, sizeof(line), f)) {
        int c = -1, used = 0;
        if (!strncmp(line, "hero ", 5)) {
            Sheet s; int sure = 0;
            if (sscanf(line, "hero %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d", &c, &s.level, &s.xp, &s.maxHp,
                       &s.score[0], &s.score[1], &s.score[2], &s.score[3], &s.score[4], &s.score[5],
                       &s.attackBonus, &s.spellBonus, &s.armorBonus, &s.mastery, &s.backstabDice, &s.spellDice, &s.quickCast, &s.fleet, &sure, &s.gold) != 20) continue;
            if (c < 0 || c >= CLASS_COUNT) continue;
            s.cls = c; s.sureCast = sure != 0;
            s.level = std::clamp(s.level, 1, kMaxLevel); s.maxHp = std::clamp(s.maxHp, 1, 999); s.xp = std::clamp(s.xp, 0, s.xpToNext() - 1);
            for (int& v : s.score) v = std::clamp(v, 3, 18);
            s.quickCast = std::clamp(s.quickCast, 0, 60); s.fleet = std::clamp(s.fleet, 0, 30);
            p.sheet[c] = s; have[c] = true;
        } else if (sscanf(line, "talent %d %n", &c, &used) == 1 && used > 0 && c >= 0 && c < CLASS_COUNT) {
            std::string t = line + used;
            while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back();
            if (p.sheet[c].talents.size() < 32) p.sheet[c].talents.push_back(t);
        } else if (sscanf(line, "find %d %n", &c, &used) == 1 && used > 0 && c >= 0 && c < CLASS_COUNT) {
            std::string t = line + used;
            while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back();
            if (p.sheet[c].finds.size() < 6) p.sheet[c].finds.push_back(t);
        } else if (!strncmp(line, "choice ", 7)) {
            int lvl = 1, n = 0;
            if (sscanf(line, "choice %d %d %d%n", &c, &lvl, &n, &used) != 3 || c < 0 || c >= CLASS_COUNT || n < 1 || n > 8) continue;
            Choice ch; ch.level = lvl;
            const char* q = line + used;
            for (int i = 0; i < n; ++i) {
                Effect e; int u2 = 0;
                if (sscanf(q, " %d %d %d%n", &e.type, &e.ability, &e.amount, &u2) != 3) break;
                e.ability = std::clamp(e.ability, 0, e.type == FX_ABILITY_OF ? 63 : 5); e.amount = std::clamp(e.amount, 1, 20);
                q += u2; ch.options.push_back(e);
            }
            if ((int)ch.options.size() == n && p.sheet[c].pending.size() < 16) p.sheet[c].pending.push_back(ch);
        }
    }
    fclose(f);
    for (bool h : have) if (!h) return false;
    *this = p;
    return true;
}

}  // namespace rpg
