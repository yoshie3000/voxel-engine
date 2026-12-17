#include "game/TownRules.h"
#include <algorithm>

namespace rpg {

namespace {
const CarouseEvent kEvents[kCarouseEvents] = {
    {   30, 0,  1, "A NIGHT OF DRINKING",   "A WORTHY NIGHT OF DRINKING AND FESTIVITY" },
    {  100, 1,  1, "A DAY AND A NIGHT",     "A FULL DAY AND NIGHT OF REVELRY, GAMBLING AND TALES OF YOUR EXPLOITS" },
    {  300, 2,  2, "TWO DAYS OF TAVERNS",   "TWO DAYS OF CRAWLING TAVERNS TO SING, BUY ROUNDS AND CELEBRATE" },
    {  600, 3,  3, "A THREE-DAY VOYAGE",    "THREE DAYS OF THE FINEST FOOD, DRINK AND GAMBLING TO BE FOUND" },
    {  900, 4,  7, "A WEEKLONG BENDER",     "A HAZY WEEK THAT RUNS THE TAVERNS DRY" },
    { 1200, 5, 10, "A TEN-DAY FETE",        "A SPIRITED FETE THAT TAKES OVER THE WHOLE TOWN" },
    { 1800, 6, 14, "TWO LEGENDARY WEEKS",   "TWO WEEKS OF REVELRY: THE STREETS RUN RED WITH WINE" },
};
struct Out { int xp, loss; const char* text; const char* gain; };
const Out kOut[14] = {
    { 2,  0, "YOU WAKE UP BLEARILY IN YOUR BED", "" },
    { 2, 20, "YOU SET A BUILDING ON FIRE: THE STOCKS, AND A FINE OF A FIFTH OF YOUR WEALTH", "" },
    { 3, 15, "YOU WAKE UP IN A GUTTER WITH 15% OF YOUR WEALTH SPENT", "" },
    { 3, 10, "YOU HAZILY REMEMBER GIVING A TENTH OF YOUR WEALTH TO A GLIB PRIEST", "A PRIEST IS YOUR ALLY" },
    { 3, 10, "YOU STARTED A BRAWL THAT FILLED THE TAVERN: FINED A TENTH OF YOUR WEALTH", "ONE TAVERN BARS ITS DOOR TO YOU" },
    { 4,  5, "THE THIEVES' GUILD BILKED YOU OF 5% OF YOUR WEALTH", "" },
    { 4,  0, "YOU LED THE WHOLE TAVERN IN AN INSULTING SONG ABOUT A DISLIKED NOBLE", "A FAMOUS BARD IS YOUR ALLY" },
    { 4,  0, "YOU CAME THROUGH A BLINDFOLDED KNIFE-THROWING SHOW UNSCATHED", "A LUCK TOKEN" },
    { 5,  0, "YOU BEAT A RIVAL CRAWLER IN A TEST OF SKILL", "A NEW ALLY, OR AN ENEMY" },
    { 5,  0, "AN ANGRY WIZARD CAST A DEADLY SPELL AT YOU, AND YOU TURNED IT WITH YOUR CUP", "A LUCK TOKEN" },
    { 5,  0, "YOU PLAYED A HUMILIATING PRANK ON A DESPISED AND CORRUPT MERCHANT", "AN ALLY IN THE WATCH" },
    { 5,  0, "YOU BEAT A NOBLE IN A HIGHLY WAGERED DRINKING CONTEST", "A NOBLE OWES YOU A DEBT" },
    { 6,  0, "YOU PULLED OFF AN ILL-ADVISED HEIST IN A FEARED SORCERER'S TOWER", "A TREASURE" },
    { 6,  0, "YOU WAKE DEEP INSIDE THE RULER'S STRONGHOLD HOLDING A PRICELESS HEIRLOOM. FOOTSTEPS APPROACH", "A GREAT TREASURE, IF YOU ESCAPE" },
};
const LessonInfo kLessons[LESSON_COUNT] = {
    { "WOODCRAFT",     "FORAGING FOR FOOD: THE BETTER OF TWO DICE" },
    { "FIELD SURGERY", "FIRST AID FOR THE DYING: THE BETTER OF TWO DICE" },
    { "CAMPCRAFT",     "A BROKEN REST: THE BETTER OF TWO DICE TO LIE DOWN AGAIN" },
};
const ArmorOffer kArmor[kArmorOffers] = {
    { IT_SHIELD, 10 }, { IT_LEATHER, 10 }, { IT_MAIL, 60 }, { IT_PLATE, 130 }, { IT_MITHRAL_MAIL, 240 }, { IT_MITHRAL_PLATE, 520 },
};
int armorRank(int it) {       // which of two is the better to wear
    switch (it) {
    case IT_LEATHER: return 1; case IT_MAIL: return 2; case IT_MITHRAL_MAIL: return 3; case IT_PLATE: return 4; case IT_MITHRAL_PLATE: return 5;
    default: return 0;
    }
}
}

const CarouseEvent& carouseEvent(int i) { return kEvents[std::clamp(i, 0, kCarouseEvents - 1)]; }

CarouseOutcome carouse(int event, Rng& rng) {
    CarouseOutcome o;
    o.d8 = rng.die(8);
    o.total = o.d8 + carouseEvent(event).bonus;
    const int k = std::clamp(o.total, 1, 14);
    const Out& r = kOut[k - 1];
    o.xp = r.xp; o.lossPct = r.loss; o.text = r.text; o.gain = r.gain;
    if (k == 2) o.stocksDays = rng.die(4);
    if (k == 8 || k == 10) o.luck = 1;
    if (k == 13) o.treasureFrom = 80;
    if (k == 14) { o.treasureFrom = 90; o.mustEscape = true; }
    return o;
}

const LessonInfo& lesson(int i) { return kLessons[std::clamp(i, 0, (int)LESSON_COUNT - 1)]; }
const ArmorOffer& armorOffer(int i) { return kArmor[std::clamp(i, 0, kArmorOffers - 1)]; }

bool canWear(int cls, int it) {
    switch (cls) {
    case FIGHTER: case PRIEST: return true;
    case THIEF: return it == IT_LEATHER || it == IT_MITHRAL_MAIL;
    default: return false;
    }
}

int bodyArmor(const Pack& p, int cls) {
    int best = -1;
    for (auto& s : p.items) if (armorRank(s.item) > armorRank(best) && canWear(cls, s.item)) best = s.item;
    return best;
}

}  // namespace rpg
