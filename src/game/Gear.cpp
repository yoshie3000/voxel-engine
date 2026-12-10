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
    for (auto& s : items) if (s.item == it) { s.count += n; return; }
    Stack s; s.item = it; s.count = n;
    items.push_back(s);
}

void Pack::addValuable(const std::string& name, int gp) {
    Stack s; s.item = IT_VALUABLE; s.count = 1; s.name = name; s.gp = gp;
    items.push_back(s);
}

bool Pack::remove(int it, int n) {
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].item != it || it == IT_VALUABLE) continue;
        if (items[i].count < n) return false;
        items[i].count -= n;
        if (items[i].count == 0) items.erase(items.begin() + i);
        return true;
    }
    return false;
}

void Pack::removeAt(int index) {
    if (index >= 0 && index < (int)items.size()) items.erase(items.begin() + index);
}

int Pack::valuablesGp() const {
    int n = 0;
    for (auto& s : items) if (s.item == IT_VALUABLE) n += s.gp;
    return n;
}

void startingGear(Pack& p, int heroClass, int strength, int coins) {
    p.items.clear();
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
