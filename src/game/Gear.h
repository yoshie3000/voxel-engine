#pragma once
// What a hero carries, by the rules: every piece of gear fills gear slots, a hero has as many slots as
// their Strength score or ten, whichever is more, and all of it rides in a backpack. Small things share a
// slot (twenty arrows, three rations, a hundred coins); mail and plate fill more than one.
// Also the light a hero can make: a torch burns for an hour of real time and lights what is near, a lantern
// burns a flask of oil an hour and lights twice as far.
//
// Like Stats.h this knows nothing about rendering or the world.
#include <string>
#include <vector>

namespace rpg {

enum Item {
    IT_TORCH = 0, IT_LANTERN, IT_OIL, IT_FLINT, IT_RATIONS, IT_ROPE, IT_SPIKES, IT_HOOK, IT_ARROWS,
    IT_LONGSWORD, IT_LONGBOW, IT_STAFF, IT_DAGGER, IT_SHORTBOW, IT_MACE,
    IT_LEATHER, IT_MAIL, IT_PLATE, IT_SHIELD,
    IT_VALUABLE,          // a treasure found: one slot each, worth its price to a merchant
    IT_MITHRAL_MAIL, IT_MITHRAL_PLATE,     // the smith's best work (added after the treasure so that saved games keep their numbers)
    ITEM_COUNT
};
enum ItemUse { USE_NONE = 0, USE_LIGHT, USE_FUEL, USE_FOOD, USE_AMMO, USE_WEAPON, USE_ARMOR, USE_TREASURE };
struct ItemInfo {
    const char* name;
    int costSp;           // price in silver pieces (10 to a gold piece); 0: not for sale
    int perSlot;          // how many share one gear slot
    int slots;            // gear slots one of them (or one bundle of them) fills
    int sold;             // how many a purchase gives
    int use;
    const char* text;     // one line for the backpack screen
};
const ItemInfo& item(int id);

constexpr int kFreeCoins = 100;          // the first hundred coins weigh nothing; every hundred after fills a slot
constexpr float kLightSeconds = 3600.f;  // a torch, or a flask of oil in a lantern: an hour of real time
constexpr int kCampfireTorches = 3;      // three torches make a campfire
constexpr float kCampfireHours = 8.f;    // which burns for eight hours (of the game's clock) and cannot be moved
constexpr int kRestHours = 8;            // a rest: a ration and eight hours of sleep

// The backpack is shown as a grid of squares, one square to a gear slot, kGridCols to a row. A stack is one
// slot's worth of a thing (one sword, up to twenty arrows) and lies in the squares it fills: mail two in a
// row, plate three. cell is its first (leftmost) square, counted row by row; -1: not laid down yet.
constexpr int kGridCols = 5;
struct Stack {
    int item = IT_TORCH, count = 1;
    std::string name;                    // a treasure's own name
    int gp = 0;                          // and what it is worth
    int cell = -1;
};

struct Pack {
    std::vector<Stack> items;            // never more of a thing in one stack than shares a slot; at most one stack of a thing is not full
    int cap = 10;                        // the squares of the grid, as arrange() was last told
    static int capacity(int strength) { return strength > 10 ? strength : 10; }
    static int coinSlots(int coins) { return coins <= kFreeCoins ? 0 : (coins - kFreeCoins + 99) / 100; }
    static int slotsOf(const Stack& s);
    int used(int coins) const;                        // gear slots filled, the purse included
    int count(int it) const;
    // How many slots adding n of an item would fill beyond what is filled now (0 when they share a slot already begun).
    int extraSlots(int it, int n) const;
    bool fits(int it, int n, int coins, int strength) const { return used(coins) + extraSlots(it, n) <= capacity(strength); }
    void add(int it, int n = 1);
    void addValuable(const std::string& name, int gp);
    bool remove(int it, int n = 1);                   // false (and nothing taken) if there are fewer
    void removeAt(int index);
    int valuablesGp() const;

    // The grid.
    static int width(int it);                         // squares in a row one stack of it fills
    int at(int cell) const;                           // which stack lies on a square, -1: none
    // Can a stack of an item lie with its first square at cell? skip: a stack to look through (the one being moved).
    bool canPlace(int it, int cell, int skip = -1) const;
    int freeCell(int it) const;                       // the first place a new stack of it could lie, -1: none
    // Gives every stack a place in a grid of capacity squares: stacks that lie well stay where they are, the
    // rest go to the first free place, and if the gaps are too small for one, everything is laid out afresh.
    void arrange(int capacity);
    // What putting stack index down at cell would do: MV_MOVE it lies there, MV_MERGE it joins the stack of the
    // same thing lying there (as much of it as that stack has room for), MV_SWAP the two change places.
    enum Move { MV_NONE = 0, MV_MOVE, MV_MERGE, MV_SWAP };
    Move canMove(int index, int cell) const;
    Move move(int index, int cell);
    // Lays n more of an item down at cell (a new stack there, or onto a stack of the same thing with room for all of it).
    bool canAddAt(int it, int n, int cell) const;
    bool addAt(int it, int n, int cell);
    bool addValuableAt(const std::string& name, int gp, int cell);
    // The squares the purse fills (every hundred coins after the first): the last free ones. Those that find no free square are not listed.
    std::vector<int> coinCells(int coins) const;
};

// The gear a new hero of a class sets out with: the arms and armor of the calling, then the delver's kit
// (flint and steel, two torches, rations, iron spikes, a grappling hook, a rope) as far as the slots allow.
// extras: more of the things that get used up, for unattended test runs.
void startingGear(Pack& p, int heroClass, int strength, int coins);

// The light a hero carries. Each source keeps its own time.
struct Lights {
    bool torchLit = false, lanternLit = false;
    float torchT = 0;        // seconds left in the torch in hand: lit, or put out and kept for later
    float lanternT = 0;      // seconds of oil left in the lantern
    bool any() const { return torchLit || lanternLit; }
    float left() const { return lanternLit ? lanternT : (torchLit ? torchT : 0.f); }
};
enum LightEvent { LE_NONE = 0, LE_TORCH_LIT, LE_LANTERN_LIT, LE_PUT_OUT, LE_NOTHING, LE_NO_FLINT, LE_NO_OIL, LE_TORCH_SPENT, LE_OIL_SPENT, LE_REFILLED };
// The light key: puts out what burns; otherwise lights the lantern if there is one with oil for it, else a torch.
// A torch is taken from the pack when it is lit. Fire needs flint and steel (with them it never fails).
LightEvent toggleLight(Pack& p, Lights& l);
// Lights one thing in particular (IT_TORCH or IT_LANTERN), as when it is put into the hand; the other light goes out.
LightEvent lightItem(Pack& p, Lights& l, int it);
// Time passes: a spent torch is gone; a lantern takes the next flask of oil if there is one.
LightEvent burnLights(Pack& p, Lights& l, float seconds);
// How far (in the rules' sense, meters) the carried light reaches: 0 when nothing burns.
float lightReach(const Lights& l);

}  // namespace rpg
