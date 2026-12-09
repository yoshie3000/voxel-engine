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

namespace rpg {

enum Ability { STR = 0, DEX, CON, INT, WIS, CHA, ABILITY_COUNT };
enum Class { FIGHTER = 0, WIZARD, THIEF, PRIEST, CLASS_COUNT };    // same order as the Hero enum in Game.h
enum Action {
    ACT_MELEE = 0,    // sword, daggers or hammer
    ACT_BOW,          // a drawn shot (and each arrow of the thief's volley)
    ACT_BOLT,         // the wizard's staff bolt
    ACT_BLAST,        // the fireball
    ACT_HEAL,         // the priest's prayer, on the priest
    ACTION_COUNT
};

constexpr float kHpScale = 10.f;
constexpr int kMaxLevel = 10;
constexpr int kStartHp = 4;          // sheet hit points every hero starts with on top of the hit die
constexpr float kRound = 6.f;        // seconds one round of the rules lasts for effects counted in rounds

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
};
struct Effect { int type = FX_ATTACK, ability = 0, amount = 1; };
struct Choice { int level = 1; std::vector<Effect> options; };

struct Roll {
    float damage = 0;       // in Actor hit points, after the roll
    int d20 = 0, total = 0, need = 0;
    bool crit = false, miss = false;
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
Roll foeAttack(int actorKind, int armorClass, Rng& rng, int which = -1, int extra = 0);

// Treasure is what experience comes from: nothing for poor finds, 1 for a normal one, 3 for a fabulous one.
struct Treasure { std::string name; int gp = 0, xp = 0; };
Treasure rollTreasure(int foeLevel, Rng& rng);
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
    int gold = 0;                       // value of everything found so far, in gold pieces
    std::vector<std::string> finds;     // the latest treasures, newest last
    int collect(const Treasure& t, Rng& rng);      // adds it and its experience; returns levels gained
    bool sureCast = false;
    std::vector<std::string> talents;   // what was gained, in order, for the sheet
    std::vector<Choice> pending;        // talents waiting for the player to pick

    // A new level 1 character: 3d6 six times, the best roll goes to the calling's main ability.
    void create(int heroClass, Rng& rng);
    int mod(int a) const { return modifier(score[a]); }
    int hitDie() const;
    int armorClass() const;
    const char* armorText() const;
    int xpToNext() const { return level * 10; }
    bool untouched() const { return level == 1 && xp == 0; }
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

    // Damage of one use, before the attack roll, in Actor hit points.
    float rollDamage(Action a, bool backstab, Rng& rng) const;
    // d20 + bonuses against a foe's armor. 1 always misses, 20 doubles the damage.
    Roll attack(Action a, float damage, int targetArmor, Rng& rng) const;
    // A casting roll against 10 + the spell's tier, for magic that has no single target.
    Roll cast(float amount, int tier, Rng& rng) const;

private:
    void rollTalent(Rng& rng);
    std::vector<Effect> talentMenu() const;      // every entry of the class's table, for the double six
    void apply(const Effect& e, int atLevel);
};

// All four characters, one per hero, kept between runs in a small text file.
struct Party {
    Sheet sheet[CLASS_COUNT];
    void create(Rng& rng) { for (int c = 0; c < CLASS_COUNT; ++c) sheet[c].create(c, rng); }
    bool load(const std::string& path);
    bool save(const std::string& path) const;
};

}  // namespace rpg
