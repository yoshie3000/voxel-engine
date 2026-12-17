#pragma once
// Character statistics for the four heroes: six ability scores with modifiers, hit points from a
// class hit die, armor class from worn armor, levels bought with experience, and class talents
// rolled on 2d6 at every odd level. It is an old-school tabletop rule set of the lean, deadly kind,
// written here from scratch and bent to suit a real-time game (see docs/STATS.md).
//
// This module knows nothing about rendering or the world: Game asks it for numbers and tells it
// about kills. One sheet hit point is kHpScale hit points on an Actor.
#include <cstdint>
#include <string>
#include <vector>
#include "game/Gear.h"

namespace rpg {

enum Ability { STR = 0, DEX, CON, INT, WIS, CHA, ABILITY_COUNT };
enum Class { FIGHTER = 0, WIZARD, THIEF, PRIEST, CLASS_COUNT };    // same order as the Hero enum in Game.h
enum Action {
    ACT_MELEE = 0,    // sword, daggers, hammer or staff
    ACT_BOW,          // a drawn shot (and each arrow of the thief's volley)
    ACT_BOLT,         // (casting modifier, for the sheet)
    ACT_BLAST,
    ACT_HEAL,
    ACT_FLASK,        // the fighter's thrown flask of burning oil
    ACTION_COUNT
};

// The spells the game knows: those of the first three tiers that fight, guard, heal or give light.
enum Spell {
    SP_MAGIC_MISSILE = 0, SP_BURNING_HANDS, SP_LIGHT, SP_MAGE_ARMOR, SP_SLEEP,      // wizard, tier 1 (light is the priest's too)
    SP_ACID_ARROW, SP_MIRROR_IMAGE, SP_MISTY_STEP, SP_HOLD_PERSON,                 // wizard, tier 2
    SP_FIREBALL, SP_LIGHTNING_BOLT,                                                // wizard, tier 3
    SP_TURN_UNDEAD, SP_CURE_WOUNDS, SP_HOLY_WEAPON, SP_SHIELD_OF_FAITH,            // priest, tier 1
    SP_SMITE, SP_CLEANSING_WEAPON, SP_BLESS,                                       // priest, tier 2
    SP_MASS_CURE,                                                                  // priest, tier 3
    SPELL_COUNT
};
constexpr int kFocus = 255;          // SpellInfo::rounds of a spell that lasts while the caster holds focus
constexpr int kSpellTiers = 3;
struct SpellInfo {
    const char* name;
    const char* tile[2];             // two short lines for its button
    int tier;
    int classes;                     // bit per Class
    int dice, sides;                 // damage or healing; dice 0: one die and one more per two levels
    int rounds;                      // how long it lasts: 0 at once, kFocus while focus holds
    float recast;                    // seconds before the same spell can be tried again (the game's stand-in for one action a round)
    bool advantage;                  // always cast with the better of two dice
    const char* text;                // one line for the sheet
};
const SpellInfo& spell(int id);
int spellsKnownAt(int cls, int level, int tier);     // how many spells of a tier a caster of that level knows

constexpr float kHpScale = 10.f;
constexpr int kMaxLevel = 10;
constexpr int kMaxStart = 5;         // the highest level a new hero may set out at
constexpr float kFastHours = 72.f;   // a hero can go three days without a ration; each day after that costs a point of Constitution
constexpr int kStartHp = 4;          // sheet hit points every hero starts with on top of the hit die
constexpr float kRound = 6.f;        // seconds one round of the rules lasts for effects counted in rounds
constexpr float kRest = 20.f;        // seconds until a spell lost to a failed casting roll comes back (the game has no camp to rest in)
constexpr float kNear = 9.f;         // meters: the rules' "near" (30 feet)
constexpr float kClose = 2.2f;       // meters: "close", an arm's reach and a step

struct Rng {
    uint32_t s = 0x9E3779B9u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    int die(int sides) { return 1 + (int)((next() >> 8) % (uint32_t)sides); }
    int dice(int n, int sides) { int t = 0; for (int i = 0; i < n; ++i) t += die(sides); return t; }
};

enum EffectType {
    FX_ABILITY = 0,   // +amount to one ability score
    FX_ATTACK,        // +amount to weapon attack rolls
    FX_SPELL,         // +amount to casting rolls
    FX_ARMOR,         // +amount to armor class
    FX_MASTERY,       // fighter: +amount to attack and damage with the sword
    FX_BACKSTAB,      // thief: +amount dice on a blow from the shadows
    FX_SURE_CAST,     // casting rolls take the better of two dice
    FX_SPELL_DICE,    // +amount dice on the fireball, or on the healing prayer
    FX_QUICK_CAST,    // the Q ability comes back amount percent sooner
    FX_FLEET,         // amount percent faster on foot
    FX_FREE_POINT,    // amount points to spread over any ability scores, chosen one at a time
    FX_ABILITY_OF,    // +amount to one of several abilities (ability is a bit mask), chosen next
    FX_LEARN_SPELL,   // learn the spell whose id is in ability
    FX_ADV_SPELL,     // cast the spell whose id is in ability with the better of two dice from now on
    FX_EXTRA_SPELL,   // wizard: one more spell of any tier already known, chosen next
    FX_ADV_ANY,       // advantage on casting one known spell, chosen next
};
struct Effect { int type = FX_ATTACK, ability = 0, amount = 1; };
struct Choice { int level = 1; std::vector<Effect> options; };

struct Roll {
    float damage = 0;       // in Actor hit points, after the roll
    int d20 = 0, total = 0, need = 0;
    bool crit = false, miss = false;
    int hp = 0;             // the damage as the dice gave it, in sheet hit points
    char dice[24] = "";     // what was rolled for it, such as 2D8+1
};
// What a blessing, a spell or a creature's state adds to one attack.
struct Boon {
    int attack = 0, damage = 0;     // flat
    int dieSides = 0;               // one more damage die of this size
    int edge = 0;                   // +1 the better of two d20, -1 the worse
};
// A casting roll: d20 + the casting ability against 10 + the spell's tier.
struct Cast {
    int d20 = 0, total = 0, need = 0;
    bool ok = false, crit = false, fumble = false;
};

// A creature as the rules describe it.
struct Foe {
    int level, hp, armor;
    int attack, dice, sides;            // its usual attack: bonus to hit and damage dice
    int attack2, dice2, sides2;         // a second kind of attack it sometimes makes (sides2 = 0: none)
    int mod[ABILITY_COUNT];
    bool undead;
    int regenDice;                      // d6s of hit points regained every round unless burned
    int treasureChance;                 // percent
    int attacks = 1;                    // blows per round
    int bonus = 0, bonus2 = 0;          // flat damage added to the first and the second attack
};
const Foe& foe(int actorKind);          // indexed like ActorKind in Game.h
// One attack by a creature against armorClass: damage in Actor hit points, doubled on a 20.
// which: 0 the usual attack, 1 the second, -1 the second now and then (when it has one).
// edge: +1 rolls two d20 and keeps the better, -1 the worse. A 20 doubles the damage dice, not what is added to them.
Roll foeAttack(int actorKind, int armorClass, Rng& rng, int which = -1, int extra = 0, int edge = 0);

// Treasure is what experience comes from: nothing for poor finds, 1 for a normal one, 3 for a fabulous one.
struct Treasure { std::string name; int gp = 0, xp = 0; };
Treasure rollTreasure(int foeLevel, Rng& rng, int lowest = 1);     // lowest: the least the d100 may show (carousing's 80-100)
int modifier(int score);
const char* abilityName(int a);         // "STR"
const char* abilityLongName(int a);     // "STRENGTH"
const char* className(int c);
std::string effectText(const Effect& e);

struct Sheet {
    int cls = FIGHTER, level = 1, xp = 0, maxHp = 8;
    int score[ABILITY_COUNT] = { 10, 10, 10, 10, 10, 10 };
    int attackBonus = 0, spellBonus = 0, armorBonus = 0, mastery = 1, backstabDice = 0, spellDice = 0;
    int quickCast = 0, fleet = 0;       // percent
    uint32_t known = 0, sure = 0;       // bit per Spell: known, and cast with the better of two dice
    int extraSpells[kSpellTiers] = { 0, 0, 0 };    // spells learned beyond the table (a wizard's talent), per tier
    bool knows(int sp) const { return sp >= 0 && sp < SPELL_COUNT && (known >> sp & 1); }
    bool caster() const { return cls == WIZARD || cls == PRIEST; }
    int knownInTier(int tier) const;
    int topTier() const;                // the highest tier this level may know spells of (0: none)
    // Brings the spells known up to what the level allows: the first ones are given, later ones wait on the sheet.
    void learnDue();
    // Old save files: turns what earlier versions kept differently into today's choices, then learnDue().
    void migrate();
    int gold = 0, silver = 0;           // the purse: gold pieces, and silver (ten to a gold piece)
    Pack pack;                          // everything else that is carried (Gear.h)
    bool geared = false;                // false for a sheet from before there was gear: it is given the starting gear
    int coins() const { return gold + silver; }
    int purseSp() const { return gold * 10 + silver; }
    bool pay(int sp);                   // false (and nothing taken) if the purse does not hold it
    void earn(int sp);
    int slotsUsed() const { return pack.used(coins()); }
    int slotsMax() const { return Pack::capacity(score[STR]); }
    void outfit(Rng& rng, bool purse);  // the starting gear of the calling; purse: also the coins a new hero sets out with
    std::vector<std::string> finds;     // the latest treasures, newest last
    // A treasure worth carrying fills a gear slot until it is sold; a hero with no slot free cannot take it.
    bool canCarry(const Treasure& t) const;
    int collect(const Treasure& t, Rng& rng);      // adds it and its experience; returns levels gained
    bool sureCast = false;
    // What the master-at-arms has taught (TownRules.h): a bit per Lesson, and how often each was tried in vain.
    uint32_t lessons = 0; int lessonFails[3] = { 0, 0, 0 };
    bool learned(int l) const { return (lessons >> l & 1) != 0; }
    std::vector<std::string> talents;   // what was gained, in order, for the sheet
    std::vector<Choice> pending;        // talents waiting for the player to pick

    // A new character: 3d6 six times, the best roll goes to the calling's main ability. One that sets out above
    // level 1 is brought there as play would have: a hit die for every level, a talent at every odd one, the spells
    // of the level (the first are given, the rest wait on the sheet), and no experience toward the next.
    void create(int heroClass, Rng& rng, int atLevel = 1);
    // The same abilities as they were rolled, begun again at another level.
    void restart(int atLevel, Rng& rng);
    int startLevel = 1;                 // the level this hero set out at
    int rolled[ABILITY_COUNT] = { 0, 0, 0, 0, 0, 0 };    // the abilities as the dice gave them (all 0: not known, an old save)
    // Food: hours since the last ration, and the Constitution lost to hunger (which a rest gives back).
    float fasting = 0; int starved = 0;
    int hunger(float hours);            // the hours pass without food; returns the points of Constitution lost now
    void eat() { fasting = 0; }
    void recover();                     // a rest that did its work: stat damage is healed
    bool starvedToDeath() const { return score[CON] <= 0; }
    int mod(int a) const { return modifier(score[a]); }
    int hitDie() const;
    int armorClass() const;
    const char* armorText() const;
    int xpToNext() const { return level * 10; }
    bool untouched() const { return level == startLevel && xp == 0; }
    // Returns how many levels were gained.
    int addXp(int amount, Rng& rng);
    void choose(int option);            // settles pending.front()
    void chooseForMe();                 // settles everything pending (unattended runs)
    float speedScale() const { return 1.f + fleet * 0.01f; }
    float cooldownScale() const { return 1.f - quickCast * 0.01f; }
    float knockScale() const { return cls == FIGHTER ? 0.6f : 1.f; }      // a fighter stands their ground

    // Numbers for the sheet.
    int attackMod(Action a) const;      // total added to the d20
    int castingAbility() const { return cls == PRIEST ? WIS : INT; }
    void damageDice(Action a, bool backstab, int& count, int& sides, int& flat) const;
    std::string damageText(Action a, bool backstab = false) const;

    // One blow or shot that has reached its target: d20 + bonuses against the armor, then the weapon's damage dice.
    // A 1 always misses; a 20 always hits and doubles the damage dice.
    Roll strike(Action a, bool backstab, int targetArmor, Rng& rng, const Boon& boon = Boon()) const;
    // The casting roll for a spell. edge adds to the spell's own advantage: -1 cancels it or makes the roll the worse of two.
    Cast castRoll(int sp, Rng& rng, int edge = 0) const;
    // What a spell's dice give for this caster, in sheet hit points (0 for a spell without dice). critical doubles the dice.
    int spellRoll(int sp, Rng& rng, bool critical = false) const;
    std::string spellDiceText(int sp) const;
    int sacrifice(int sp) const;        // gold a priest owes for a spell lost to a roll of 1

private:
    void rollTalent(Rng& rng);
    void begin(int atLevel, Rng& rng);
    void offerSpell(int tier, int atLevel);       // tier 0: any tier already known
    void offerAdvantage(int atLevel);
    std::vector<Effect> talentMenu() const;      // every entry of the class's table, for the double six
    void apply(const Effect& e, int atLevel);
};

// All four characters, one per hero, kept between runs in a small text file.
// The order of turns in a fight. Everyone at the table makes a Dexterity check, the foes one check together
// with the best Dexterity modifier among them. The highest result takes the first turn and the turns then go
// round the table: the heroes sit in seats 0 to 3, the foes in seat 4 (kFoeSeat). A tie goes to the lower seat.
constexpr int kSeats = 5, kFoeSeat = 4;
struct Initiative {
    int d20[kSeats] = {}, total[kSeats] = {};
    int first = 0;
    std::vector<int> order;             // the seats in the order they act, absent ones left out
};
Initiative rollInitiative(const int dexMod[4], const bool present[4], const bool advantage[4], int foeDexMod, Rng& rng);

struct Party {
    Sheet sheet[CLASS_COUNT];
    void create(Rng& rng) { for (int c = 0; c < CLASS_COUNT; ++c) sheet[c].create(c, rng); }
    bool load(const std::string& path);
    bool save(const std::string& path) const;
};

}  // namespace rpg
