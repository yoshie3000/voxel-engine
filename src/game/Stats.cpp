#include "game/Stats.h"
#include "game/TownRules.h"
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
    case FX_SURE_CAST:
    case FX_ADV_ANY:    snprintf(b, sizeof(b), "BEST OF 2 ROLLS FOR ONE SPELL"); break;
    case FX_SPELL_DICE:
    case FX_EXTRA_SPELL: snprintf(b, sizeof(b), "LEARN ONE MORE SPELL"); break;
    case FX_LEARN_SPELL: snprintf(b, sizeof(b), "%s (TIER %d)", spell(e.ability).name, spell(e.ability).tier); break;
    case FX_ADV_SPELL:  snprintf(b, sizeof(b), "%s: BEST OF 2 ROLLS", spell(e.ability).name); break;
    case FX_QUICK_CAST: snprintf(b, sizeof(b), "SPELLS READY %d%% SOONER", e.amount); break;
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
void Sheet::create(int heroClass, Rng& rng, int atLevel) {
    *this = Sheet();
    cls = std::clamp(heroClass, 0, CLASS_COUNT - 1);
    int best = 0;
    for (int a = 0; a < ABILITY_COUNT; ++a) { score[a] = rng.dice(3, 6); if (score[a] > score[best]) best = a; }
    std::swap(score[best], score[kPrime[cls]]);
    for (int a = 0; a < ABILITY_COUNT; ++a) rolled[a] = score[a];
    begin(atLevel, rng);
}

void Sheet::restart(int atLevel, Rng& rng) {
    if (rolled[0] <= 0) { create(cls, rng, atLevel); return; }
    Sheet fresh;
    fresh.cls = cls;
    for (int a = 0; a < ABILITY_COUNT; ++a) fresh.score[a] = fresh.rolled[a] = rolled[a];
    *this = fresh;
    begin(atLevel, rng);
}

void Sheet::begin(int atLevel, Rng& rng) {
    // A full hit die at level 1 plus kStartHp: a real-time fight lands far more blows than a
    // tabletop round does, and a 3 hit point wizard would not live to see the cave.
    maxHp = std::max(1, hitDie() + kStartHp + mod(CON));
    learnDue();
    rollTalent(rng);
    startLevel = std::clamp(atLevel, 1, kMaxStart);
    while (level < startLevel) addXp(xpToNext() - xp, rng);
    outfit(rng, true);
}

// Three days without a ration do no harm; every day after that takes a point of Constitution.
int Sheet::hunger(float hours) {
    if (hours <= 0) return 0;
    fasting += hours;
    int lost = 0;
    while (score[CON] > 0 && fasting >= kFastHours + 24.f * (starved + 1)) {
        int before = mod(CON);
        --score[CON]; ++starved; ++lost;
        maxHp = std::max(1, maxHp + mod(CON) - before);
    }
    return lost;
}

void Sheet::recover() {
    if (starved <= 0) return;
    int before = mod(CON);
    score[CON] = std::min(18, score[CON] + starved); starved = 0;
    maxHp = std::max(1, maxHp + mod(CON) - before);
}

// A new hero has 2d6 x 5 gold pieces; the delver's kit takes 7 of them. The arms and armor of the calling come free.
void Sheet::outfit(Rng& rng, bool purse) {
    if (purse) { gold = std::max(3, rng.dice(2, 6) * 5 - 7); silver = 0; }
    startingGear(pack, cls, score[STR], coins());
    geared = true;
}

bool Sheet::pay(int sp) {
    if (sp > purseSp()) return false;
    int left = purseSp() - sp;
    gold = left / 10; silver = left % 10;
    return true;
}
void Sheet::earn(int sp) { int total = purseSp() + sp; gold = total / 10; silver = total % 10; }

namespace { const int kPocketGp = 5; }      // finds worth less than this are loose coins: they go into the purse
bool Sheet::canCarry(const Treasure& t) const { return t.gp < kPocketGp || pack.fits(IT_VALUABLE, 1, coins(), score[STR]); }

void Sheet::apply(const Effect& in, int atLevel) {
    Effect e = in;
    if (e.type == FX_SURE_CAST || e.type == FX_ADV_ANY) { offerAdvantage(atLevel); return; }
    if (e.type == FX_SPELL_DICE || e.type == FX_EXTRA_SPELL) { offerSpell(0, atLevel); return; }
    if (e.type == FX_LEARN_SPELL) {
        int sp = std::clamp(e.ability, 0, SPELL_COUNT - 1);
        if (knows(sp) || !(spell(sp).classes >> cls & 1)) {       // chosen twice, or not this calling's: the first that is still open
            int tier = spell(sp).tier; sp = -1;
            for (int i = 0; i < SPELL_COUNT && sp < 0; ++i) if (!knows(i) && (spell(i).classes >> cls & 1) && spell(i).tier == tier) sp = i;
            if (sp < 0) return;
        }
        known |= 1u << sp;
        if (e.amount == 2) ++extraSpells[spell(sp).tier - 1];       // beyond the table
        char b[128];
        snprintf(b, sizeof(b), "L%d  LEARNED %s", atLevel, spell(sp).name);
        talents.push_back(b);
        return;
    }
    if (e.type == FX_ADV_SPELL) {
        int sp = std::clamp(e.ability, 0, SPELL_COUNT - 1);
        if (!knows(sp) || (sure >> sp & 1) || spell(sp).advantage) e = { FX_SPELL, 0, 1 };
        else {
            sure |= 1u << sp;
            char b[128];
            snprintf(b, sizeof(b), "L%d  %s", atLevel, effectText(e).c_str());
            talents.push_back(b);
            return;
        }
    }
    switch (e.type) {
    case FX_ABILITY:    score[e.ability] = std::min(18, score[e.ability] + e.amount); break;
    case FX_ATTACK:     attackBonus += e.amount; break;
    case FX_SPELL:      spellBonus += e.amount; break;
    case FX_ARMOR:      armorBonus += e.amount; break;
    case FX_MASTERY:    mastery += e.amount; break;
    case FX_BACKSTAB:   backstabDice += e.amount; break;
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
        else if (r <= 9) offerAdvantage(level);
        else offerSpell(0, level);
        break;
    case THIEF:
        if (r == 2) now(FX_FLEET, 6);
        else if (r <= 5) now(FX_BACKSTAB);
        else if (r <= 9) pick({ { FX_ABILITY, STR, 2 }, { FX_ABILITY, DEX, 2 }, { FX_ABILITY, CHA, 2 } });
        else now(FX_ATTACK);
        break;
    default:   // PRIEST
        if (r == 2) offerAdvantage(level);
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
    case WIZARD:  return { { FX_QUICK_CAST, 0, 15 }, { FX_ABILITY, INT, 2 }, { FX_SPELL, 0, 1 }, { FX_ADV_ANY, 0, 1 }, { FX_EXTRA_SPELL, 0, 1 }, points };
    case THIEF:   return { { FX_FLEET, 0, 6 }, { FX_BACKSTAB, 0, 1 }, { FX_ABILITY_OF, 1 << STR | 1 << DEX | 1 << CHA, 2 }, { FX_ATTACK, 0, 1 }, points };
    default:      return { { FX_ADV_ANY, 0, 1 }, { FX_ATTACK, 0, 1 }, { FX_SPELL, 0, 1 }, { FX_ABILITY_OF, 1 << STR | 1 << WIS, 2 }, points };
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
        learnDue();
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
// Armor class comes from what is worn, and what is worn is the best armor in the pack that the calling allows:
// the fighter sets out in plate, the priest in mail with a shield, the thief in leather, the wizard in a robe.
int Sheet::armorClass() const {
    const int body = bodyArmor(pack, cls);
    int ac = 10 + mod(DEX);
    if (body == IT_LEATHER) ac = 11 + mod(DEX);
    else if (body == IT_MAIL || body == IT_MITHRAL_MAIL) ac = 13 + mod(DEX);
    else if (body == IT_PLATE || body == IT_MITHRAL_PLATE) ac = 15;
    if (cls != WIZARD && cls != THIEF && pack.count(IT_SHIELD) > 0) ac += 2;
    return ac + armorBonus;
}
const char* Sheet::armorText() const {
    const bool shield = cls != WIZARD && cls != THIEF && pack.count(IT_SHIELD) > 0;
    switch (bodyArmor(pack, cls)) {
    case IT_LEATHER:       return "LEATHER + DEX";
    case IT_MAIL:          return shield ? "MAIL AND SHIELD + DEX" : "MAIL + DEX";
    case IT_MITHRAL_MAIL:  return shield ? "MITHRAL MAIL AND SHIELD + DEX" : "MITHRAL MAIL + DEX";
    case IT_PLATE:         return shield ? "PLATE AND SHIELD" : "PLATE";
    case IT_MITHRAL_PLATE: return shield ? "MITHRAL PLATE AND SHIELD" : "MITHRAL PLATE";
    default:               return cls == WIZARD ? "ROBE + DEX" : "NO ARMOR + DEX";
    }
}

int Sheet::attackMod(Action a) const {
    switch (a) {
    case ACT_MELEE:
        if (cls == THIEF) return std::max(mod(STR), mod(DEX)) + attackBonus;       // daggers go with the quicker hand
        return mod(STR) + attackBonus + (cls == FIGHTER ? mastery + level / 2 : 0);
    case ACT_BOW:
    case ACT_FLASK: return mod(DEX) + attackBonus;
    default:        return mod(castingAbility()) + spellBonus;
    }
}

// Weapons as the rules list them: the fighter's sword and longbow d8, the priest's one-handed hammer d6 (a shield
// arm cannot swing a great one), daggers, shortbow and staff d4, burning oil d4.
void Sheet::damageDice(Action a, bool backstab, int& n, int& sides, int& flat) const {
    n = 1; sides = 4; flat = 0;
    switch (a) {
    case ACT_MELEE:
        if (cls == FIGHTER) { sides = 8; flat = mastery + level / 2; }
        else if (cls == PRIEST) sides = 6;
        break;
    case ACT_BOW:   sides = cls == FIGHTER ? 8 : 4; break;
    default: break;
    }
    if (cls == THIEF && backstab && (a == ACT_MELEE || a == ACT_BOW)) n += 1 + level / 2 + backstabDice;     // dagger or arrow, as long as it comes unseen
}

std::string Sheet::damageText(Action a, bool backstab) const {
    int n, sides, flat;
    damageDice(a, backstab, n, sides, flat);
    char b[32];
    if (flat) snprintf(b, sizeof(b), "%dD%d+%d", n, sides, flat);
    else snprintf(b, sizeof(b), "%dD%d", n, sides);
    return b;
}

static int d20With(Rng& rng, int edge) {
    int a = rng.die(20);
    if (edge == 0) return a;
    int b = rng.die(20);
    return edge > 0 ? std::max(a, b) : std::min(a, b);
}

Roll Sheet::strike(Action a, bool backstab, int targetArmor, Rng& rng, const Boon& boon) const {
    Roll r;
    r.d20 = d20With(rng, boon.edge);
    r.total = r.d20 + attackMod(a) + boon.attack;
    r.need = targetArmor;
    r.crit = r.d20 == 20;
    r.miss = r.d20 == 1 || (!r.crit && r.total < targetArmor);
    if (r.miss) return r;
    int n, sides, flat;
    damageDice(a, backstab, n, sides, flat);
    if (r.crit) n *= 2;                              // a 20 doubles the weapon's dice, not what is added to them
    flat += boon.damage;
    r.hp = rng.dice(n, sides) + flat + (boon.dieSides > 0 ? rng.die(boon.dieSides) : 0);
    int k = snprintf(r.dice, sizeof(r.dice), "%dD%d", n, sides);
    if (boon.dieSides > 0) k += snprintf(r.dice + k, sizeof(r.dice) - k, "+D%d", boon.dieSides);
    if (flat) snprintf(r.dice + k, sizeof(r.dice) - k, "%+d", flat);
    r.hp = std::max(1, r.hp);
    r.damage = r.hp * kHpScale;
    return r;
}

Cast Sheet::castRoll(int sp, Rng& rng, int edge) const {
    Cast c;
    const SpellInfo& in = spell(sp);
    if (in.advantage || (sure >> sp & 1)) ++edge;
    c.d20 = d20With(rng, std::clamp(edge, -1, 1));
    c.total = c.d20 + mod(castingAbility()) + spellBonus;
    c.need = 10 + in.tier;
    c.crit = c.d20 == 20;
    c.fumble = c.d20 == 1;
    c.ok = c.crit || (!c.fumble && c.total >= c.need);
    return c;
}

int Sheet::spellRoll(int sp, Rng& rng, bool critical) const {
    const SpellInfo& in = spell(sp);
    if (in.sides <= 0) return 0;
    int n = in.dice > 0 ? in.dice : 1 + level / 2;
    return rng.dice(critical ? n * 2 : n, in.sides);
}

std::string Sheet::spellDiceText(int sp) const {
    const SpellInfo& in = spell(sp);
    if (in.sides <= 0) return "";
    char b[40];
    snprintf(b, sizeof(b), "%dD%d", in.dice > 0 ? in.dice : 1 + level / 2, in.sides);
    return b;
}

int Sheet::sacrifice(int sp) const {
    static const int gp[] = { 5, 20, 40, 90, 150 };
    return gp[std::clamp(spell(sp).tier, 1, 5) - 1];
}

Roll foeAttack(int kind, int armorClass, Rng& rng, int which, int extra, int edge) {
    const Foe& f = foe(kind);
    bool second = which == 1 || (which < 0 && f.sides2 > 0 && rng.die(3) == 1);
    Roll r;
    r.d20 = d20With(rng, edge);
    r.total = r.d20 + (second ? f.attack2 : f.attack);
    r.need = armorClass;
    r.crit = r.d20 == 20;
    r.miss = r.d20 == 1 || (!r.crit && r.total < armorClass);
    if (r.miss) return r;
    int n = second ? f.dice2 : f.dice, sides = second ? f.sides2 : f.sides, flat = (second ? f.bonus2 : f.bonus) + extra;
    if (r.crit) n *= 2;
    r.hp = std::max(1, rng.dice(n, sides) + flat);
    if (n > 0 && sides > 0) { int k = snprintf(r.dice, sizeof(r.dice), "%dD%d", n, sides); if (flat) snprintf(r.dice + k, sizeof(r.dice) - k, "%+d", flat); }
    else snprintf(r.dice, sizeof(r.dice), "%d", flat);
    r.damage = r.hp * kHpScale;
    return r;
}

// ---------------------------------------------------------------------------
// spells
// ---------------------------------------------------------------------------
namespace {
const int W = 1 << WIZARD, P = 1 << PRIEST;
//   name                 button                   tier who  dice     lasts   recast adv   on the sheet
const SpellInfo kSpells[SPELL_COUNT] = {
    { "MAGIC MISSILE",    { "MAGIC", "MISSILE" },   1, W,     1, 4,  0,      0.55f, true,  "A BOLT OF FORCE AT ONE FOE. ALWAYS BEST OF 2 ROLLS" },
    { "BURNING HANDS",    { "BURNING", "HANDS" },   1, W,     1, 6,  0,      2.5f,  false, "FLAME ALL AROUND YOU. SETS WHAT BURNS ALIGHT" },
    { "LIGHT",            { "LIGHT", "" },          1, W | P, 0, 0,  0,      2.f,   false, "BRIGHT LIGHT FOR AN HOUR, ON YOU OR ON WHAT YOU TOUCH" },
    { "MAGE ARMOR",       { "MAGE", "ARMOR" },      1, W,     0, 0,  10,     3.f,   false, "ARMOR CLASS 14 FOR TEN ROUNDS (18 ON A 20)" },
    { "SLEEP",            { "SLEEP", "" },          1, W,     0, 0,  0,      6.f,   false, "THE LIVING OF LEVEL 2 OR LESS NEAR YOU SLEEP UNTIL HURT" },
    { "ACID ARROW",       { "ACID", "ARROW" },      2, W,     1, 6,  kFocus, 2.5f,  false, "BURNS ONE FOE EVERY ROUND WHILE YOU HOLD FOCUS" },
    { "MIRROR IMAGE",     { "MIRROR", "IMAGE" },    2, W,     0, 0,  5,      6.f,   false, "DOUBLES THAT EACH TAKE ONE ATTACK MEANT FOR YOU" },
    { "MISTY STEP",       { "MISTY", "STEP" },      2, W,     0, 0,  0,      3.f,   false, "STEP THROUGH SMOKE TO A PLACE YOU SEE NEARBY" },
    { "HOLD PERSON",      { "HOLD", "PERSON" },     2, W,     0, 0,  kFocus, 4.f,   false, "FREEZES ONE WALKER OF LEVEL 4 OR LESS WHILE YOU FOCUS" },
    { "FIREBALL",         { "FIRE", "BALL" },       3, W,     4, 6,  0,      6.f,   false, "A BLAST THAT BURNS ALL NEAR WHERE IT LANDS" },
    { "LIGHTNING BOLT",   { "LIGHTNING", "BOLT" },  3, W,     3, 6,  0,      5.f,   false, "STRIKES EVERYTHING IN A STRAIGHT LINE" },
    { "TURN UNDEAD",      { "TURN", "UNDEAD" },     1, P,     0, 0,  0,      3.f,   false, "THE UNDEAD NEAR YOU FLEE FIVE ROUNDS, OR CRUMBLE" },
    { "CURE WOUNDS",      { "CURE", "WOUNDS" },     1, P,     0, 6,  0,      3.f,   false, "YOUR TOUCH CLOSES WOUNDS" },
    { "HOLY WEAPON",      { "HOLY", "WEAPON" },     1, P,     0, 0,  5,      3.f,   false, "FIVE ROUNDS: +1 TO HIT AND DAMAGE, BITES LIKE MAGIC" },
    { "SHIELD OF FAITH",  { "SHIELD", "OF FAITH" }, 1, P,     0, 0,  5,      3.f,   false, "+2 ARMOR CLASS FOR FIVE ROUNDS" },
    { "SMITE",            { "SMITE", "" },          2, P,     1, 6,  0,      2.f,   false, "FLAMES FALL ON ONE FOE YOU SEE NEARBY" },
    { "CLEANSING WEAPON", { "CLEANSE", "WEAPON" },  2, P,     0, 0,  5,      3.f,   false, "FIVE ROUNDS: +1D4 FIRE ON EVERY BLOW, 1D6 ON UNDEAD" },
    { "BLESS",            { "BLESS", "" },          2, P,     0, 0,  0,      6.f,   false, "A LUCK TOKEN: YOUR NEXT FAILED ROLL IS ROLLED AGAIN" },
    { "MASS CURE",        { "MASS", "CURE" },       3, P,     2, 6,  0,      6.f,   false, "HEALING FOR ALL OF YOURS NEARBY" },
};
// Spells known by level (rows) for tiers 1 to 3; turn undead comes on top for a priest.
const char* kKnownWizard[kMaxLevel] = { "300", "400", "410", "420", "421", "432", "432", "442", "443", "444" };
const char* kKnownPriest[kMaxLevel] = { "200", "300", "310", "320", "321", "322", "332", "332", "332", "333" };
// The order spells are offered in, and the first ones given: what fights and what lights the way come first.
const int kOrder[] = { SP_MAGIC_MISSILE, SP_BURNING_HANDS, SP_LIGHT, SP_MAGE_ARMOR, SP_SLEEP, SP_ACID_ARROW, SP_MIRROR_IMAGE, SP_MISTY_STEP, SP_HOLD_PERSON,
                       SP_FIREBALL, SP_LIGHTNING_BOLT, SP_CURE_WOUNDS, SP_HOLY_WEAPON, SP_SHIELD_OF_FAITH, SP_SMITE, SP_CLEANSING_WEAPON, SP_BLESS, SP_MASS_CURE };
}  // namespace

const SpellInfo& spell(int id) { return kSpells[std::clamp(id, 0, SPELL_COUNT - 1)]; }

int spellsKnownAt(int cls, int level, int tier) {
    if ((cls != WIZARD && cls != PRIEST) || tier < 1 || tier > kSpellTiers) return 0;
    const int row = level < 1 ? 0 : (level > kMaxLevel ? kMaxLevel - 1 : level - 1);
    return (cls == WIZARD ? kKnownWizard : kKnownPriest)[row][tier - 1] - '0';
}

int Sheet::knownInTier(int tier) const {
    int n = 0;
    for (int i = 0; i < SPELL_COUNT; ++i) if (knows(i) && spell(i).tier == tier && i != SP_TURN_UNDEAD) ++n;
    return n;
}

int Sheet::topTier() const {
    int t = 0;
    for (int tier = 1; tier <= kSpellTiers; ++tier) if (spellsKnownAt(cls, level, tier) > 0) t = tier;
    return t;
}

// A choice among the spells of a tier not yet known (tier 0: of any tier the level allows, a wizard's talent).
void Sheet::offerSpell(int tier, int atLevel) {
    Choice c; c.level = atLevel;
    for (int sp : kOrder) {
        const SpellInfo& in = spell(sp);
        if (knows(sp) || !(in.classes >> cls & 1) || (tier ? in.tier != tier : in.tier > topTier())) continue;
        if (c.options.size() < 8) c.options.push_back({ FX_LEARN_SPELL, sp, tier ? 1 : 2 });
    }
    if (c.options.empty()) { if (!tier && caster()) apply({ FX_SPELL, 0, 1 }, atLevel); return; }     // nothing left to learn: the casting itself improves
    pending.push_back(c);
}

void Sheet::offerAdvantage(int atLevel) {
    Choice c; c.level = atLevel;
    for (int sp = 0; sp < SPELL_COUNT; ++sp)
        if (knows(sp) && !(sure >> sp & 1) && !spell(sp).advantage && c.options.size() < 8) c.options.push_back({ FX_ADV_SPELL, sp, 1 });
    if (c.options.empty()) { apply({ FX_SPELL, 0, 1 }, atLevel); return; }
    pending.push_back(c);
}

void Sheet::learnDue() {
    if (!caster()) return;
    if (cls == PRIEST) known |= 1u << SP_TURN_UNDEAD;                 // every priest has it, on top of the table
    if (knownInTier(1) == 0) known |= cls == WIZARD ? (1u << SP_MAGIC_MISSILE | 1u << SP_BURNING_HANDS | 1u << SP_LIGHT) : (1u << SP_CURE_WOUNDS | 1u << SP_LIGHT);
    for (int tier = 1; tier <= kSpellTiers; ++tier) {
        int waiting = 0;
        for (auto& ch : pending) if (!ch.options.empty() && ch.options[0].type == FX_LEARN_SPELL && ch.options[0].amount == 1 && spell(ch.options[0].ability).tier == tier) ++waiting;
        int due = spellsKnownAt(cls, level, tier) - (knownInTier(tier) - extraSpells[tier - 1]) - waiting;
        for (int k = 0; k < due; ++k) offerSpell(tier, level);
    }
}

void Sheet::migrate() {
    if (sureCast) { sureCast = false; if (caster()) offerAdvantage(level); }
    for (; spellDice > 0; --spellDice) if (cls == WIZARD) offerSpell(0, level);
    spellDice = 0;
    learnDue();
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

Treasure rollTreasure(int foeLevel, Rng& rng, int lowest) {
    bool high = foeLevel >= 4;
    const Find* table = high ? kHigh : kLow;
    int n = high ? (int)(sizeof(kHigh) / sizeof(Find)) : (int)(sizeof(kLow) / sizeof(Find));
    lowest = std::clamp(lowest, 1, 100);
    int roll = lowest - 1 + rng.die(101 - lowest), expected = high ? 50 : 20;
    Treasure t;
    for (int i = 0; i < n; ++i) if (roll <= table[i].upTo) { t.name = table[i].name; t.gp = table[i].gp; break; }
    t.xp = roll >= 92 ? 3 : (t.gp * 2 >= expected ? 1 : 0);      // fabulous, normal, poor
    return t;
}

int Sheet::collect(const Treasure& t, Rng& rng) {
    if (t.gp < kPocketGp) gold += t.gp;
    else pack.addValuable(t.name, t.gp);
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
        fprintf(f, "spells %d %u %u %d %d %d\n", c, s.known, s.sure, s.extraSpells[0], s.extraSpells[1], s.extraSpells[2]);
        fprintf(f, "start %d %d  %d %d %d %d %d %d\n", c, s.startLevel, s.rolled[0], s.rolled[1], s.rolled[2], s.rolled[3], s.rolled[4], s.rolled[5]);
        fprintf(f, "food %d %.2f %d\n", c, s.fasting, s.starved);
        if (s.lessons || s.lessonFails[0] || s.lessonFails[1] || s.lessonFails[2]) fprintf(f, "learn %d %u %d %d %d\n", c, s.lessons, s.lessonFails[0], s.lessonFails[1], s.lessonFails[2]);
        if (s.geared) {
            fprintf(f, "purse %d %d\n", c, s.silver);
            for (auto& st : s.pack.items) fprintf(f, "gear %d %d %d %d %s\n", c, st.item, st.count, st.gp, st.name.c_str());
            // where each of them lies in the backpack's grid, in the same order (versions before the grid skip this line)
            fprintf(f, "cells %d %d", c, (int)s.pack.items.size());
            for (auto& st : s.pack.items) fprintf(f, " %d", st.cell);
            fprintf(f, "\n");
        }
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
            for (int& v : s.score) v = std::clamp(v, 1, 18);
            s.quickCast = std::clamp(s.quickCast, 0, 60); s.fleet = std::clamp(s.fleet, 0, 30);
            p.sheet[c] = s; have[c] = true;
        } else if (!strncmp(line, "spells ", 7)) {
            unsigned k = 0, a = 0; int x[3] = { 0, 0, 0 };
            if (sscanf(line, "spells %d %u %u %d %d %d", &c, &k, &a, &x[0], &x[1], &x[2]) != 6 || c < 0 || c >= CLASS_COUNT) continue;
            Sheet& s = p.sheet[c];
            s.known = 0;
            for (int i = 0; i < SPELL_COUNT; ++i) if ((k >> i & 1) && (spell(i).classes >> c & 1)) s.known |= 1u << i;
            s.sure = a & s.known;
            for (int i = 0; i < kSpellTiers; ++i) s.extraSpells[i] = std::clamp(x[i], 0, 8);
        } else if (!strncmp(line, "start ", 6)) {
            int lv = 1, x[6] = { 0, 0, 0, 0, 0, 0 };
            if (sscanf(line, "start %d %d %d %d %d %d %d %d", &c, &lv, &x[0], &x[1], &x[2], &x[3], &x[4], &x[5]) != 8 || c < 0 || c >= CLASS_COUNT) continue;
            Sheet& s = p.sheet[c];
            s.startLevel = std::clamp(lv, 1, std::min(kMaxStart, s.level));
            bool ok = true;
            for (int v : x) if (v < 3 || v > 18) ok = false;
            for (int a = 0; a < ABILITY_COUNT; ++a) s.rolled[a] = ok ? x[a] : 0;
        } else if (!strncmp(line, "food ", 5)) {
            float h = 0; int lost = 0;
            if (sscanf(line, "food %d %f %d", &c, &h, &lost) != 3 || c < 0 || c >= CLASS_COUNT) continue;
            Sheet& s = p.sheet[c];
            s.fasting = std::clamp(h, 0.f, 10000.f); s.starved = std::clamp(lost, 0, 18);
        } else if (!strncmp(line, "learn ", 6)) {
            unsigned m = 0; int x[3] = { 0, 0, 0 };
            if (sscanf(line, "learn %d %u %d %d %d", &c, &m, &x[0], &x[1], &x[2]) != 5 || c < 0 || c >= CLASS_COUNT) continue;
            p.sheet[c].lessons = m & 7u;
            for (int i = 0; i < 3; ++i) p.sheet[c].lessonFails[i] = std::clamp(x[i], 0, 3);
        } else if (!strncmp(line, "purse ", 6)) {
            int sp = 0;
            if (sscanf(line, "purse %d %d", &c, &sp) != 2 || c < 0 || c >= CLASS_COUNT) continue;
            p.sheet[c].silver = std::clamp(sp, 0, 9); p.sheet[c].geared = true;
        } else if (!strncmp(line, "gear ", 5)) {
            int it = 0, n = 0, gp = 0;
            if (sscanf(line, "gear %d %d %d %d %n", &c, &it, &n, &gp, &used) != 4 || c < 0 || c >= CLASS_COUNT || it < 0 || it >= ITEM_COUNT || n < 1) continue;
            Pack& pk = p.sheet[c].pack;
            if (pk.items.size() >= 64) continue;
            if (it == IT_VALUABLE) {
                std::string t = line + used;
                while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back();
                pk.addValuable(t.empty() ? "TREASURE" : t, std::clamp(gp, 0, 100000));
            } else if (n <= item(it).perSlot) { Stack st; st.item = it; st.count = n; pk.items.push_back(st); }      // a stack as it was saved
            else pk.add(it, std::min(n, 999));
        } else if (!strncmp(line, "cells ", 6)) {
            int n = 0;
            if (sscanf(line, "cells %d %d%n", &c, &n, &used) != 2 || c < 0 || c >= CLASS_COUNT) continue;
            Pack& pk = p.sheet[c].pack;
            if (n != (int)pk.items.size()) continue;
            const char* q = line + used;
            for (int i = 0; i < n; ++i) { int cell = -1, u2 = 0; if (sscanf(q, " %d%n", &cell, &u2) != 1) break; q += u2; pk.items[i].cell = std::clamp(cell, -1, 63); }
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
                e.ability = std::clamp(e.ability, 0, e.type == FX_ABILITY_OF ? 63 : (e.type == FX_LEARN_SPELL || e.type == FX_ADV_SPELL ? SPELL_COUNT - 1 : 5)); e.amount = std::clamp(e.amount, 1, 20);
                q += u2; ch.options.push_back(e);
            }
            if ((int)ch.options.size() == n && p.sheet[c].pending.size() < 16) p.sheet[c].pending.push_back(ch);
        }
    }
    fclose(f);
    for (bool h : have) if (!h) return false;
    for (auto& sh : p.sheet) { sh.migrate(); if (!sh.geared) { Rng none; sh.outfit(none, false); } sh.pack.arrange(sh.slotsMax()); }      // a save from before there was gear, or before the grid
    *this = p;
    return true;
}

Initiative rollInitiative(const int dexMod[4], const bool present[4], const bool advantage[4], int foeDexMod, Rng& rng) {
    Initiative in;
    int best = -1000;
    for (int seat = 0; seat < kSeats; ++seat) {
        if (seat < kFoeSeat && !present[seat]) continue;
        int d = rng.die(20);
        if (seat < kFoeSeat && advantage[seat]) d = std::max(d, rng.die(20));
        in.d20[seat] = d;
        in.total[seat] = d + (seat < kFoeSeat ? dexMod[seat] : foeDexMod);
        if (in.total[seat] > best) { best = in.total[seat]; in.first = seat; }
    }
    for (int i = 0; i < kSeats; ++i) {
        int seat = (in.first + i) % kSeats;
        if (seat == kFoeSeat || present[seat]) in.order.push_back(seat);
    }
    return in;
}

}  // namespace rpg
