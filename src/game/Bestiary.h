#pragma once
// The creatures of the first three levels of the rules, and after them those a mega dungeon brought with it: what each is in numbers, how it fights and where it
// lives. Like Stats.h this knows nothing about rendering or the world. Game gives every creature here an
// ActorKind of its own (see actorKind) and asks pickEncounter what to put at a place of a given depth.
#include "game/Stats.h"

namespace rpg {

// How a creature is put together and moves; Models.cpp builds one model per plan and Creatures.cpp animates it.
enum Body : uint8_t {
    B_BIPED = 0,   // walks upright: torso, head, two arms, two legs, maybe wings or a tail
    B_QUAD,        // four legs under a long body, head on a neck, tail
    B_BIRD,        // long body balanced over two legs, neck and tail (raptor, cockatrice)
    B_WINGED,      // body and head between two beating wings
    B_CRAWLER,     // low body on many legs (spiders, beetles, scorpions)
    B_SERPENT,     // a chain of segments that winds along the ground
    B_BLOB,        // one soft mass
    B_PLANT,       // rooted stalk with a head
    B_SWARM,       // many small bodies
    B_FISH,        // swims: body and beating tail
    B_ORB,         // a floating light
};

// What a blow may do besides the damage. The hero resists with a check against the creature's difficulty.
enum Touch : uint8_t {
    T_NONE = 0,
    T_VENOM,       // strong poison: the wound keeps bleeding strength away
    T_PARALYZE,    // limbs lock for a moment
    T_SLEEP,       // drowsy: slowed until hurt again
    T_DISEASE,     // fever: wounds do not close for a while
    T_WEAKEN,      // strength drained: weaker blows for a while
    T_DRAIN,       // life drain: the creature heals what it takes
    T_LATCH,       // holds on and keeps biting until shaken off
    T_KNOCK,       // thrown back
    T_GRAB,        // held fast
    T_PETRIFY,     // stiffening to stone: a long paralysis
    T_IGNITE,      // sets what burns alight
    T_BARB,        // spines stay in the wound
    T_CORRODE,     // eats metal: three times in six the hero's armour is pitted and turns blows worse for a while
};

// What it does instead of a blow now and then, usually from a distance.
enum Trick : uint8_t {
    K_NONE = 0,
    K_BOW,         // looses arrows (second attack)
    K_THROW,       // throws a weapon or rock (second attack)
    K_BOLT,        // a bolt of magic (second attack)
    K_SPIT,        // sprays acid or spit at short range (second attack)
    K_FIREBLAST,   // hurls fire (second attack)
    K_DARKNESS,    // puts out the lights
    K_GAS,         // blinding gas
    K_SONG,        // draws the hero in
    K_SCREAM,      // freezes those who hear it
    K_MEND,        // heals a wounded friend
    K_TONGUE,      // pulls the hero close
    K_WEB,         // sticks the hero to the spot
    K_VANISH,      // turns unseen for a while
    K_RAGE,        // fights harder when wounded
    K_ENLARGE,     // grows and hits harder, and can vanish (the grey dwarves)
    K_DEATHTOUCH,  // a withering touch
};

enum Trait : uint32_t {
    TR_FLY = 1, TR_SWIM = 2, TR_CLIMB = 4,
    TR_PEACEFUL = 8,        // lawful or gentle folk: rarer in strongholds (whether it attacks is its disposition)
    TR_HALF_MUNDANE = 16,   // only silver and magic bite fully: plain weapons do half
    TR_FIREPROOF = 32,
    TR_PACK = 64,           // harder blows with a packmate close
    TR_STATUE = 128,        // stands like an ornament until the hero is close
    TR_RELENTLESS = 256,    // may rise again from a killing blow
    TR_AMBUSH = 512,        // double damage on a hero who has not noticed it
    TR_ROOTED = 1024,       // cannot move
    TR_AQUATIC = 2048,      // lives in the water and stays there
    TR_PHALANX = 4096,      // better armed and armoured beside its own kind
    TR_DODGE = 8192,        // slips the first blow that would land
    TR_SMALL = 16384,       // knee high or less
    TR_CRUSH = 32768,       // a second blow landing right after the first crushes: one more damage die
};

enum Habitat : uint8_t { H_WILD = 1, H_CAVE = 2, H_DUNGEON = 4, H_TOWER = 8, H_CITY = 16, H_WATER = 32 };

enum Alignment : uint8_t { LAWFUL = 0, NEUTRAL, CHAOTIC };      // as the rules give it for each creature

// What kind of being it is, as far as it matters for how it takes to strangers.
enum Nature : uint8_t {
    N_PEOPLE = 0,  // thinks and speaks: its alignment decides
    N_BEAST,       // hunts, or guards its ground
    N_GENTLE,      // grazers and shy folk: at worst they stand their ground
    N_VERMIN,      // crawling things that bite what comes near
    N_UNDEAD,      // hates the living
    N_FIEND,       // demons, devils and wicked spirits
    N_MINDLESS,    // oozes and plants: everything is food
    N_GUARDIAN,    // made to keep others out
    N_COUNT
};

// How a creature takes to the hero, from friendly to aggressive. Each has a distance within which it attacks.
enum Disposition : uint8_t {
    DS_FRIENDLY = 0,   // never attacks unless struck
    DS_NEUTRAL,        // the same, and backs away from a hero who comes close
    DS_TERRITORIAL,    // gives warning, then attacks a hero who comes nearer still
    DS_HOSTILE,        // attacks on sight
    DS_AGGRESSIVE,     // attacks on sight from farther away
    DS_COUNT
};

struct Creature {
    const char* name;
    Foe foe;
    uint8_t body, touch, touchDC, trick, trickDC;
    uint8_t pace;          // 0 rooted, 1 creeping, 2 the usual, 4 twice as fast
    uint32_t traits;
    uint8_t habitat;
    uint8_t group;         // how many are usually met together, at most
    int8_t legacyKind;     // ActorKind of a creature the game already had (goblin, skeleton, giant bat), else -1
    uint8_t alignment, nature;
};

int creatureCount();
const Creature& creature(int id);
int creatureByName(const char* name);        // -1 if unknown; case is ignored
constexpr int kFirstCreatureKind = 5;        // == AK_COUNT in Game.h
inline int actorKind(int id) { int l = creature(id).legacyKind; return l >= 0 ? l : kFirstCreatureKind + id; }
// The bestiary entry behind an ActorKind, or nullptr for the hero and the cave troll.
const Creature* creatureOf(int actorKind);

// The disposition of a creature whose band rolled this reaction (2d6 + the hero's Charisma modifier; high is
// good). Alignment and nature shift the roll; the undead, fiends, the mindless and guardians do not roll at all.
int dispositionOf(const Creature& c, int reaction);
int reactionShift(const Creature& c);
float attackReach(int disposition);          // meters within which it attacks a hero it sees; 0: only when struck
constexpr float kWarnReach = 13.f;           // a territorial creature gives warning from here
const char* dispositionName(int disposition);

// What is met at a place: tier 0 is open land (far = meters from where the hero set out), 1 and up are the
// levels of a dungeon, tower or underground city. site and flags are those of EncounterSpot in WorldGen.h.
// Returns a creature id and how many of them; id -1 means nothing lives here. The same hash gives the same answer.
int pickEncounter(int tier, int site, int flags, float far, uint32_t hash, int& count);
// The creature level a tier calls for most of the time (1 to 3).
int tierLevel(int tier);

}  // namespace rpg
