#pragma once
// What the keepers of the town offer, by the rules: carousing at the inn (coin turned into experience, a d8
// and what it brings), lessons from the master-at-arms (an Intelligence check of 18 that gets easier with
// every failure), armor from the smith at the rulebook's prices, and what the temple asks.
// Like Stats.h this knows nothing about rendering or the world. docs/TOWN.md tells it to the player.
#include "game/Stats.h"

namespace rpg {

// ---- the inn ----
constexpr int kCarouseEvents = 7;
struct CarouseEvent { int costGp, bonus, days; const char* name; const char* text; };
const CarouseEvent& carouseEvent(int i);
struct CarouseOutcome {
    int d8 = 0, total = 0;
    int xp = 0;
    int lossPct = 0;            // of all the wealth carried, in coin
    int stocksDays = 0;         // 1d4 days in the stocks (a 2)
    int luck = 0;               // luck tokens
    int treasureFrom = 0;       // an item from the treasure table, rolled from this number up (80 or 90); 0: none
    bool mustEscape = false;    // 14 and up: the heirloom is the hero's only if they get away
    const char* text = "";      // what happened
    const char* gain = "";      // what came of it besides the experience
};
CarouseOutcome carouse(int event, Rng& rng);
constexpr int kBedSp = 5;       // a meal and a bed for the night (the rulebook prices a standard meal at 1d6 sp, lodging not at all)
constexpr int kEscapeDC = 12;   // Dexterity, to get away with the heirloom

// ---- the fighting school ----
enum Lesson { LS_WOODCRAFT = 0, LS_SURGERY, LS_CAMPCRAFT, LESSON_COUNT };
struct LessonInfo { const char* name; const char* text; };
const LessonInfo& lesson(int i);
constexpr int kLessonGp = 10;   // the instructor's fee for a try (the rulebook names none)
inline int lessonDC(int failures) { int dc = 18 - 3 * failures; return dc < 9 ? 9 : dc; }     // extreme, hard, normal, easy

// ---- the smithy ----
// Armor a class may wear (fighter and priest all of it, the thief leather and mithral chainmail, the wizard none),
// at the rulebook's prices; mithral costs four times as much and fills a slot less.
struct ArmorOffer { int item; int costGp; };
constexpr int kArmorOffers = 6;
const ArmorOffer& armorOffer(int i);
bool canWear(int cls, int item);
int bodyArmor(const Pack& p, int cls);          // the best body armor in the pack that the class can wear, -1: none
constexpr int kTradePct = 50;                   // what the smith allows for the armor that is taken off

// ---- the temple ----
constexpr int kHealGp = 5;      // wounds closed at once (the rulebook names no price: the least sacrifice a god accepts)
constexpr int kCleanseGp = 20;  // poison, sickness and curses lifted (the sacrifice of a second tier prayer)

}  // namespace rpg
