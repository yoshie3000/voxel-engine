#include "game/Gear.h"
#include "game/Stats.h"
#include <algorithm>

namespace rpg {

namespace {
const ItemInfo kItems[ITEM_COUNT] = {
    { "TORCH",           5, 1, 1, 1, USE_LIGHT,  "LIGHTS WHAT IS NEAR. BURNS FOR ONE HOUR." },
    { "LANTERN",        50, 1, 1, 1, USE_LIGHT,  "LIGHTS TWICE AS FAR AS A TORCH. NEEDS OIL." },
    { "OIL FLASK",       5, 1, 1, 1, USE_FUEL,   "FEEDS A LANTERN FOR ONE HOUR. THE FIGHTER THROWS THEM." },
    { "FLINT AND STEEL", 5, 1, 1, 1, USE_NONE,   "WITH IT, LIGHTING A FIRE NEVER FAILS." },
    { "RATIONS",         5, 3, 1, 3, USE_FOOD,   "A DAY'S FOOD EACH. A REST TAKES ONE. THREE TO A SLOT." },
    { "ROPE",           10, 1, 1, 1, USE_NONE,   "SIXTY FEET OF HEMP." },
    { "IRON SPIKES",    10, 10, 1, 10, USE_NONE, "TEN TO A SLOT." },
    { "GRAPPLING HOOK", 10, 1, 1, 1, USE_NONE,   "A ROPE ANCHOR WITH THREE TINES." },
    { "ARROWS",         10, 20, 1, 20, USE_AMMO, "TWENTY TO A SLOT. EVERY SHOT TAKES ONE." },
    { "LONGSWORD",       0, 1, 1, 1, USE_WEAPON, "1D8." },
    { "LONGBOW",         0, 1, 1, 1, USE_WEAPON, "1D8, BOTH HANDS." },
    { "STAFF",           0, 1, 1, 1, USE_WEAPON, "1D4, BOTH HANDS." },
    { "DAGGER",          0, 1, 1, 1, USE_WEAPON, "1D4, QUICK IN THE HAND." },
    { "SHORTBOW",        0, 1, 1, 1, USE_WEAPON, "1D4, BOTH HANDS." },
    { "MACE",            0, 1, 1, 1, USE_WEAPON, "1D6." },
    { "LEATHER ARMOR",   0, 1, 1, 1, USE_ARMOR,  "ARMOR CLASS 11 + DEX." },
    { "CHAINMAIL",       0, 1, 2, 1, USE_ARMOR,  "ARMOR CLASS 13 + DEX. TWO SLOTS." },
    { "PLATE MAIL",      0, 1, 3, 1, USE_ARMOR,  "ARMOR CLASS 15. THREE SLOTS." },
    { "SHIELD",          0, 1, 1, 1, USE_ARMOR,  "+2 ARMOR CLASS. ONE HAND." },
    { "TREASURE",        0, 1, 1, 1, USE_TREASURE, "A MERCHANT IN TOWN PAYS ITS WORTH." },
    { "MITHRAL CHAINMAIL", 0, 1, 1, 1, USE_ARMOR, "ARMOR CLASS 13 + DEX. LIGHT AND SILENT: ONE SLOT." },
    { "MITHRAL PLATE",   0, 1, 2, 1, USE_ARMOR,  "ARMOR CLASS 15. LIGHT: TWO SLOTS." },
};
}

const ItemInfo& item(int id) { return kItems[std::clamp(id, 0, ITEM_COUNT - 1)]; }

int Pack::slotsOf(const Stack& s) {
    const ItemInfo& in = item(s.item);
    return in.slots * ((s.count + in.perSlot - 1) / in.perSlot);
}

int Pack::used(int coins) const {
    int n = coinSlots(coins);
    for (auto& s : items) n += slotsOf(s);
    return n;
}

int Pack::count(int it) const {
    int n = 0;
    for (auto& s : items) if (s.item == it) n += s.count;
    return n;
}

int Pack::extraSlots(int it, int n) const {
    if (it == IT_VALUABLE) return n * item(it).slots;
    Stack now; now.item = it; now.count = count(it);
    Stack then = now; then.count += n;
    return slotsOf(then) - (now.count > 0 ? slotsOf(now) : 0);
}

void Pack::add(int it, int n) {
    if (n <= 0 || it < 0 || it >= ITEM_COUNT || it == IT_VALUABLE) return;
    const int per = item(it).perSlot;
    for (auto& s : items) if (s.item == it && s.count < per && n > 0) { int k = std::min(n, per - s.count); s.count += k; n -= k; }
    while (n > 0) {
        Stack s; s.item = it; s.count = std::min(n, per); n -= s.count;
        s.cell = freeCell(it);
        items.push_back(s);
    }
}

void Pack::addValuable(const std::string& name, int gp) {
    Stack s; s.item = IT_VALUABLE; s.count = 1; s.name = name; s.gp = gp;
    s.cell = freeCell(IT_VALUABLE);
    items.push_back(s);
}

bool Pack::remove(int it, int n) {
    if (it == IT_VALUABLE || n <= 0 || count(it) < n) return false;
    while (n > 0) {                                   // the stack already begun first
        int best = -1;
        for (int i = 0; i < (int)items.size(); ++i) if (items[i].item == it && (best < 0 || items[i].count < items[best].count)) best = i;
        if (best < 0) return false;
        int k = std::min(n, items[best].count);
        items[best].count -= k; n -= k;
        if (items[best].count == 0) items.erase(items.begin() + best);
    }
    return true;
}

void Pack::removeAt(int index) {
    if (index >= 0 && index < (int)items.size()) items.erase(items.begin() + index);
}

// ---------------------------------------------------------------------------
// the grid
// ---------------------------------------------------------------------------
int Pack::width(int it) { return std::max(1, item(it).slots); }

int Pack::at(int cell) const {
    if (cell < 0) return -1;
    for (int i = 0; i < (int)items.size(); ++i) {
        const Stack& s = items[i];
        if (s.cell >= 0 && cell >= s.cell && cell < s.cell + width(s.item)) return i;
    }
    return -1;
}

bool Pack::canPlace(int it, int cell, int skip) const {
    const int w = width(it);
    if (cell < 0 || cell + w > cap) return false;
    if (cell / kGridCols != (cell + w - 1) / kGridCols) return false;      // all of it in one row
    for (int c = cell; c < cell + w; ++c) { int o = at(c); if (o >= 0 && o != skip) return false; }
    return true;
}

int Pack::freeCell(int it) const {
    for (int c = 0; c < cap; ++c) if (canPlace(it, c)) return c;
    return -1;
}

void Pack::arrange(int capacity) {
    cap = std::max(1, capacity);
    // one stack of a thing may be short of full; the others are topped up from it
    for (size_t i = 0; i < items.size(); ++i) {
        Stack& a = items[i];
        const int per = item(a.item).perSlot;
        if (a.item == IT_VALUABLE) continue;
        if (a.count > per) { Stack rest = a; rest.count = a.count - per; rest.cell = -1; a.count = per; items.insert(items.begin() + i + 1, rest); continue; }
        for (size_t j = i + 1; j < items.size() && items[i].count < per; ++j) {
            Stack& b = items[j];
            if (b.item != items[i].item || b.count >= per) continue;
            int k = std::min(per - items[i].count, b.count);
            items[i].count += k; b.count -= k;
            if (b.count == 0) { items.erase(items.begin() + j); --j; }
        }
    }
    // stacks that lie well stay
    for (int i = 0; i < (int)items.size(); ++i) {
        Stack& s = items[i];
        if (s.cell < 0) continue;
        const int c = s.cell; s.cell = -1;
        bool ok = canPlace(s.item, c);
        for (int j = 0; j < i && ok; ++j) if (items[j].cell >= 0 && c < items[j].cell + width(items[j].item) && items[j].cell < c + width(s.item)) ok = false;
        if (ok) s.cell = c;
    }
    bool all = true;
    for (int pass = 0; pass < 2; ++pass)              // the wide ones first: they are the hard ones to find room for
        for (auto& s : items) if (s.cell < 0 && (width(s.item) > 1) == (pass == 0)) { s.cell = freeCell(s.item); all = all && s.cell >= 0; }
    if (all) return;
    for (auto& s : items) s.cell = -1;                // the gaps were too small: lay everything out afresh
    for (int w = 3; w >= 1; --w)
        for (auto& s : items) if (std::min(width(s.item), 3) == w) s.cell = freeCell(s.item);
}

Pack::Move Pack::canMove(int index, int cell) const {
    if (index < 0 || index >= (int)items.size()) return MV_NONE;
    const Stack& s = items[index];
    if (cell == s.cell) return MV_NONE;
    if (canPlace(s.item, cell, index)) return MV_MOVE;
    const int o = at(cell);
    if (o < 0 || o == index) return MV_NONE;
    const Stack& t = items[o];
    if (t.item == s.item && s.item != IT_VALUABLE && t.count < item(t.item).perSlot) return MV_MERGE;
    if (width(t.item) == width(s.item) && s.cell >= 0) return MV_SWAP;
    return MV_NONE;
}

Pack::Move Pack::move(int index, int cell) {
    const Move m = canMove(index, cell);
    if (m == MV_MOVE) items[index].cell = cell;
    else if (m == MV_MERGE) {
        Stack& t = items[at(cell)];
        int k = std::min(item(t.item).perSlot - t.count, items[index].count);
        t.count += k; items[index].count -= k;
        if (items[index].count == 0) items.erase(items.begin() + index);
    } else if (m == MV_SWAP) std::swap(items[index].cell, items[at(cell)].cell);
    return m;
}

bool Pack::canAddAt(int it, int n, int cell) const {
    if (it < 0 || it >= ITEM_COUNT || n <= 0) return false;
    if (it != IT_VALUABLE && n <= item(it).perSlot) {
        const int o = at(cell);
        if (o >= 0 && items[o].item == it && items[o].count + n <= item(it).perSlot) return true;
    }
    return (it == IT_VALUABLE || n <= item(it).perSlot) && canPlace(it, cell);
}

bool Pack::addAt(int it, int n, int cell) {
    if (it == IT_VALUABLE || !canAddAt(it, n, cell)) return false;
    const int o = at(cell);
    if (o >= 0) { items[o].count += n; return true; }
    Stack s; s.item = it; s.count = n; s.cell = cell;
    items.push_back(s);
    return true;
}

bool Pack::addValuableAt(const std::string& name, int gp, int cell) {
    if (!canPlace(IT_VALUABLE, cell)) return false;
    Stack s; s.item = IT_VALUABLE; s.count = 1; s.name = name; s.gp = gp; s.cell = cell;
    items.push_back(s);
    return true;
}

std::vector<int> Pack::coinCells(int coins) const {
    std::vector<int> out;
    int n = coinSlots(coins);
    for (int c = cap - 1; c >= 0 && n > 0; --c) if (at(c) < 0) { out.push_back(c); --n; }
    return out;
}

int Pack::valuablesGp() const {
    int n = 0;
    for (auto& s : items) if (s.item == IT_VALUABLE) n += s.gp;
    return n;
}

void startingGear(Pack& p, int heroClass, int strength, int coins) {
    p.items.clear();
    p.cap = Pack::capacity(strength);
    auto give = [&](int it, int n) { if (p.fits(it, n, coins, strength)) p.add(it, n); };
    switch (heroClass) {
    case FIGHTER: give(IT_PLATE, 1); give(IT_LONGSWORD, 1); give(IT_LONGBOW, 1); give(IT_ARROWS, 20); break;
    case THIEF:   give(IT_LEATHER, 1); give(IT_DAGGER, 2); give(IT_SHORTBOW, 1); give(IT_ARROWS, 20); break;
    case PRIEST:  give(IT_MAIL, 1); give(IT_SHIELD, 1); give(IT_MACE, 1); break;
    default:      give(IT_STAFF, 1); break;
    }
    // the kit, what matters most first
    give(IT_FLINT, 1); give(IT_TORCH, 2); give(IT_RATIONS, 3);
    if (heroClass == FIGHTER) give(IT_OIL, 2);
    give(IT_ROPE, 1); give(IT_SPIKES, 10); give(IT_HOOK, 1);
    p.arrange(Pack::capacity(strength));
}

LightEvent toggleLight(Pack& p, Lights& l) {
    if (l.any()) { l.torchLit = l.lanternLit = false; return LE_PUT_OUT; }
    const bool lantern = p.count(IT_LANTERN) > 0, torch = l.torchT > 0 || p.count(IT_TORCH) > 0;
    const bool oil = l.lanternT > 0 || p.count(IT_OIL) > 0;
    if (!(lantern && oil) && !torch) return lantern ? LE_NO_OIL : LE_NOTHING;
    if (p.count(IT_FLINT) == 0) return LE_NO_FLINT;
    if (lantern && oil) {
        if (l.lanternT <= 0) { p.remove(IT_OIL); l.lanternT = kLightSeconds; }
        l.lanternLit = true;
        return LE_LANTERN_LIT;
    }
    if (l.torchT <= 0) { p.remove(IT_TORCH); l.torchT = kLightSeconds; }
    l.torchLit = true;
    return LE_TORCH_LIT;
}

LightEvent lightItem(Pack& p, Lights& l, int it) {
    if (it == IT_LANTERN) {
        if (p.count(IT_LANTERN) == 0) return LE_NOTHING;
        if (l.lanternT <= 0 && p.count(IT_OIL) == 0) return LE_NO_OIL;
        if (p.count(IT_FLINT) == 0) return LE_NO_FLINT;
        if (l.lanternT <= 0) { p.remove(IT_OIL); l.lanternT = kLightSeconds; }
        l.torchLit = false; l.lanternLit = true;
        return LE_LANTERN_LIT;
    }
    if (l.torchT <= 0 && p.count(IT_TORCH) == 0) return LE_NOTHING;
    if (p.count(IT_FLINT) == 0) return LE_NO_FLINT;
    if (l.torchT <= 0) { p.remove(IT_TORCH); l.torchT = kLightSeconds; }
    l.lanternLit = false; l.torchLit = true;
    return LE_TORCH_LIT;
}

LightEvent burnLights(Pack& p, Lights& l, float seconds) {
    LightEvent ev = LE_NONE;
    if (l.torchLit) {
        l.torchT -= seconds;
        if (l.torchT <= 0) { l.torchT = 0; l.torchLit = false; ev = LE_TORCH_SPENT; }
    }
    if (l.lanternLit) {
        l.lanternT -= seconds;
        if (l.lanternT <= 0) {
            if (p.remove(IT_OIL)) { l.lanternT = kLightSeconds; ev = LE_REFILLED; }
            else { l.lanternT = 0; l.lanternLit = false; ev = LE_OIL_SPENT; }
        }
    }
    return ev;
}

float lightReach(const Lights& l) { return l.lanternLit ? 2.f * kNear : (l.torchLit ? kNear : 0.f); }

}  // namespace rpg
