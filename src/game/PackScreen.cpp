// The backpack screen: a grid of squares, one to a gear slot (Gear.h), with a picture for every thing carried.
// Things are dragged with the mouse: from square to square, into the hand that holds the light, out onto the
// ground and back, and inside the town walls to and from the market.
#include "audio/Audio.h"
#include "game/Game.h"
#include "game/GameUtil.h"
#include "render/VoxelModel.h"
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

using namespace glm;
using namespace gameutil;

namespace {
#include "game/PackIcons.inl"

// what the market sells, in the order it is laid out
const int kWares[] = { rpg::IT_TORCH, rpg::IT_OIL, rpg::IT_LANTERN, rpg::IT_RATIONS, rpg::IT_ARROWS, rpg::IT_FLINT, rpg::IT_ROPE, rpg::IT_SPIKES, rpg::IT_HOOK };
const int kWareCount = (int)(sizeof(kWares) / sizeof(int));
const int kGroundCells = 6;
const float kReach = 3.0f;                 // how far the hero reaches for what lies on the ground, meters

enum Zone { Z_OUT = 0, Z_PANEL, Z_GRID, Z_HAND, Z_GROUND, Z_MARKET };
struct Hit { int zone = Z_OUT, index = -1; };

std::string price(int sp) {
    char b[32];
    if (sp % 10 == 0) snprintf(b, sizeof(b), "%d GP", sp / 10);
    else if (sp < 10) snprintf(b, sizeof(b), "%d SP", sp);
    else snprintf(b, sizeof(b), "%d GP %d SP", sp / 10, sp % 10);
    return b;
}
std::string minutes(float seconds) {
    char b[32];
    snprintf(b, sizeof(b), "%d MIN", std::max((int)std::ceil(seconds / 60.f), 1));
    return b;
}

// Where everything on the screen is, in framebuffer pixels. u is one text pixel.
struct Lay {
    float u = 1, x0 = 0, y0 = 0, W = 0, H = 0, cs = 0, pitch = 0;
    vec2 grid{0}, hand{0}, ground{0}, market{0}, marketMin{0}, marketMax{0};
    int cap = 10; bool town = false;
    vec2 cell(int i) const { return grid + vec2(i % rpg::kGridCols, i / rpg::kGridCols) * pitch; }
    vec2 groundCell(int i) const { return ground + vec2(i * pitch, 0); }
    vec2 ware(int i) const { return market + vec2((i % 5) * pitch, (i / 5) * (pitch + 12 * u)); }
    static bool in(vec2 m, vec2 at, float size) { return m.x >= at.x && m.y >= at.y && m.x < at.x + size && m.y < at.y + size; }
    Hit hit(vec2 m) const {
        Hit h;
        vec2 g = (m - grid) / pitch;
        if (g.x >= 0 && g.y >= 0 && g.x < rpg::kGridCols) {
            int i = (int)g.y * rpg::kGridCols + (int)g.x;
            if (i < cap) { h.zone = Z_GRID; h.index = i; return h; }
        }
        if (in(m, hand, cs)) { h.zone = Z_HAND; return h; }
        for (int i = 0; i < kGroundCells; ++i) if (in(m, groundCell(i), pitch)) { h.zone = Z_GROUND; h.index = i; return h; }
        if (town) {
            for (int i = 0; i < kWareCount; ++i) if (in(m, ware(i), cs)) { h.zone = Z_MARKET; h.index = i; return h; }
            if (m.x >= marketMin.x && m.y >= marketMin.y && m.x < marketMax.x && m.y < marketMax.y) { h.zone = Z_MARKET; return h; }
        }
        if (m.x >= x0 && m.y >= y0 && m.x < x0 + W && m.y < y0 + H) h.zone = Z_PANEL;
        return h;
    }
};
Lay layout(int fbW, int fbH, int cap, bool town) {
    Lay L;
    const float s = std::max(1.f, std::floor(fbH / 540.f));
    L.u = std::min(s * 1.5f, fbH / 380.f);
    const float u = L.u;
    L.W = 500 * u; L.H = 340 * u;
    L.x0 = std::floor((fbW - L.W) / 2); L.y0 = std::floor((fbH - L.H) / 2);
    L.cs = 30 * u; L.pitch = 32 * u;
    L.cap = cap; L.town = town;
    const vec2 o(L.x0, L.y0);
    L.grid = o + vec2(14, 50) * u;
    L.ground = o + vec2(14, 212) * u;
    L.hand = o + vec2(262, 50) * u;
    L.market = o + vec2(262, 108) * u;
    L.marketMin = o + vec2(256, 92) * u; L.marketMax = o + vec2(492, 226) * u;
    return L;
}

bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }
// The picture of a thing. A treasure's is chosen by what its name says it is.
int iconOf(int it, const std::string& name) {
    if (it == rpg::IT_MITHRAL_MAIL) return ICON_MAIL;
    if (it == rpg::IT_MITHRAL_PLATE) return ICON_PLATE;
    if (it != rpg::IT_VALUABLE) return std::clamp(it, 0, (int)ICON_SHIELD);
    if (has(name, "RING") || has(name, "CIRCLET") || has(name, "NECKLACE")) return ICON_RING;
    if (has(name, "PEARL") || has(name, "SAPPHIRE") || has(name, "EMERALD") || has(name, "MIRROR")) return ICON_GEM;
    if (has(name, "BLADE") || has(name, "SWORD")) return ICON_LONGSWORD;
    if (has(name, "DAGGER")) return ICON_DAGGER;
    if (has(name, "MACE")) return ICON_MACE;
    if (has(name, "PLATE") || has(name, "ARMOR")) return ICON_PLATE;
    if (has(name, "MAIL")) return ICON_MAIL;
    if (has(name, "CLOAK")) return ICON_LEATHER;
    if (has(name, "SCROLL") || has(name, "WAND") || has(name, "DICE") || has(name, "TUSK")) return ICON_SCROLL;
    if (has(name, "POTION") || has(name, "FLASK") || has(name, "SPICES")) return ICON_POTION;
    if (has(name, "COIN") || has(name, "PURSE") || has(name, "POUCH") || has(name, "BOOT") || has(name, "COPPERS")) return ICON_COINS;
    return ICON_CUP;
}

void drawIcon(Renderer* r, int icon, vec2 at, float size, float alpha = 1.f) {
    static int8_t lut[128]; static bool made = false;
    if (!made) { made = true; memset(lut, -1, sizeof(lut)); for (int i = 0; kIconPalette[i]; ++i) lut[(int)kIconPalette[i]] = (int8_t)i; }
    const float px = size / 16.f;
    for (int y = 0; y < 16; ++y) {
        const char* row = kIconArt[icon][y];
        for (int x = 0; x < 16;) {
            const int k = lut[(int)row[x] & 127];
            int e = x + 1;
            if (k < 0) { x = e; continue; }
            while (e < 16 && row[e] == row[x]) ++e;
            const unsigned char* c = kIconColors[k];
            r->hudRect(at.x + x * px, at.y + y * px, (e - x) * px, px, vec4(c[0] / 255.f, c[1] / 255.f, c[2] / 255.f, alpha));
            x = e;
        }
    }
}

// A square (or a run of them) with its frame.
void drawCell(Renderer* r, vec2 at, float w, float h, float u, vec4 edge, vec4 fill) {
    r->hudRect(at.x, at.y, w, h, edge);
    r->hudRect(at.x + u, at.y + u, w - 2 * u, h - 2 * u, fill);
}

const vec4 kEdge(0.42f, 0.34f, 0.18f, 0.95f), kEdgeLit(1.0f, 0.85f, 0.4f, 1), kFill(0.115f, 0.10f, 0.08f, 1), kFillHeld(0.17f, 0.145f, 0.105f, 1);
const vec4 kYes(0.35f, 0.85f, 0.4f, 1), kNo(0.9f, 0.3f, 0.25f, 1), kWorn(0.45f, 0.55f, 0.7f, 1);

bool worn(int it) { const int use = rpg::item(it).use; return use == rpg::USE_WEAPON || use == rpg::USE_ARMOR; }

// A scripted mouse for unattended tests: VX_PACK_SCRIPT="g3>g7;g0>h;rg2;g5>x;w0>g9;m2>g8!"
//   g N a square of the grid, h the hand, w N a square of the ground, m N a ware of the market, x outside the screen,
//   p an empty part of the screen; a>b drags, r before a place right-clicks it, ! at the end holds the last drag in the air.
struct ScriptStep { char a = 0, b = 0; int ai = 0, bi = 0; bool right = false, hold = false; };
std::vector<ScriptStep> gScript;
bool gScriptOn = false;
void parseScript() {
    static bool done = false;
    if (done) return;
    done = true;
    const char* e = getenv("VX_PACK_SCRIPT");
    if (!e) return;
    gScriptOn = true;
    std::string s = e;
    size_t i = 0;
    auto place = [&](char& z, int& n) { if (i < s.size()) z = s[i++]; n = 0; while (i < s.size() && isdigit((unsigned char)s[i])) n = n * 10 + (s[i++] - '0'); };
    while (i < s.size()) {
        ScriptStep st;
        if (s[i] == 'r') { st.right = true; ++i; }
        place(st.a, st.ai);
        if (i < s.size() && s[i] == '>') { ++i; place(st.b, st.bi); }
        if (i < s.size() && s[i] == '!') { st.hold = true; ++i; }
        if (i < s.size() && s[i] == ';') ++i;
        if (st.a) gScript.push_back(st);
    }
}
vec2 scriptPlace(const Lay& L, char z, int n) {
    switch (z) {
    case 'g': return L.cell(n) + vec2(L.cs * 0.5f);
    case 'h': return L.hand + vec2(L.cs * 0.5f);
    case 'w': return L.groundCell(n) + vec2(L.cs * 0.5f);
    case 'm': return L.ware(n) + vec2(L.cs * 0.5f);
    case 'x': return vec2(L.x0 - 40 * L.u, L.y0 + 120 * L.u);
    default:  return vec2(L.x0 + 232 * L.u, L.y0 + 24 * L.u);
    }
}
void scriptMouse(const Lay& L, int frame, vec2& m, bool& down, bool& rdown) {
    if (!gScriptOn) return;
    down = rdown = false;
    m = vec2(L.x0 + 232 * L.u, L.y0 + 24 * L.u);
    int f = frame;
    for (auto& st : gScript) {
        const int len = st.right ? 6 : 14;
        const vec2 a = scriptPlace(L, st.a, st.ai), b = st.b ? scriptPlace(L, st.b, st.bi) : a;
        if (f >= len && !st.hold) { f -= len; m = b; continue; }
        if (st.right) { m = a; rdown = f >= 2 && f < 4; return; }
        if (f < 4) { m = a; down = f >= 2; }
        else if (f < 10) { m = mix(a, b, (f - 3) / 6.f); down = true; }
        else if (st.hold) { m = mix(a, b, 0.82f); down = true; }
        else { m = b; down = f < 12; }
        return;
    }
}
}  // namespace

void Game::setPack(bool open) {
    if (open == packOpen) return;
    packOpen = open;
    audio::play(audio::A_PACK);
    if (!open) svc.keeper = 0;                      // a keeper's screen stands in the backpack's place and closes the same way
    drag = PackDrag();
    prevLmb = prevRmb = true;                       // the click that is still down is not a blow
    packFrame = 0;
    if (open) {
        sheet().pack.arrange(sheet().slotsMax());
        packWasCaptured = mouseCaptured;
        if (mouseCaptured) { glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL); mouseCaptured = false; }
        packCursor = std::clamp(packCursor, 0, sheet().slotsMax() - 1);
    } else if (packWasCaptured) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED); mouseCaptured = true; haveMouse = false;
    }
}

std::vector<int> Game::groundNear() const {
    std::vector<int> out;
    for (int i = 0; i < (int)loot.size() && (int)out.size() < kGroundCells; ++i) {
        vec3 d = loot[i].pos - player.pos;
        if (length(vec2(d.x, d.z)) < kReach && std::fabs(d.y) < 2.2f) out.push_back(i);
    }
    return out;
}

// From the ground into the pack. A treasure taken for the first time is worth its experience.
bool Game::takeLoot(size_t index, int cell) {
    if (index >= loot.size()) return false;
    Loot& l = loot[index];
    rpg::Sheet& c = sheet();
    rpg::Pack& pk = c.pack;
    const size_t before = pk.items.size();
    char b[160];
    if (l.item >= 0) {
        if (!pk.fits(l.item, l.count, c.coins(), c.score[rpg::STR])) { message = "NO GEAR SLOT FREE FOR IT"; messageT = 2.f; return false; }
        pk.add(l.item, l.count);
        if (l.count > 1) snprintf(b, sizeof(b), "TAKEN: %s  X%d", rpg::item(l.item).name, l.count); else snprintf(b, sizeof(b), "TAKEN: %s", rpg::item(l.item).name);
        messageT = 2.f;
    } else {
        if (!c.canCarry(l.what)) { message = "NO GEAR SLOT FREE FOR THE " + l.what.name; messageT = 2.f; return false; }
        int was = c.maxHp;
        int gained = c.collect(l.what, dice);
        if (partyOn) shareXp(l.what.xp);
        if (gained > 0) {
            if (opt.bot || opt.benchmark) c.chooseForMe();
            applySheet();
            player.hp = std::min(defs[AK_PLAYER].maxHp, player.hp + (c.maxHp - was) * rpg::kHpScale);
            snprintf(b, sizeof(b), c.pending.empty() ? "LEVEL %d!" : "LEVEL %d!  PRESS P TO CHOOSE A TALENT", c.level);
            messageT = 4;
            burst(player.pos + vec3(0, 1.0f, 0), 70, vec3(1.0f, 0.85f, 0.35f), 3.f, 7.f, 0.03f, 1.3f);
            flashes.push_back({ player.pos + vec3(0, 1.4f, 0), 10.f, vec3(8, 6.5f, 3) });
            audio::play(audio::A_LEVEL_UP);
            printf("[hero] %s reaches level %d (HP %d, AC %d)\n", rpg::className(c.cls), c.level, c.maxHp, c.armorClass());
        } else {
            if (l.what.xp > 0) snprintf(b, sizeof(b), "%s  (%d GP)  +%d XP", l.what.name.c_str(), l.what.gp, l.what.xp);
            else snprintf(b, sizeof(b), "%s  (%d GP)", l.what.name.c_str(), l.what.gp);
            messageT = 2.5f;
        }
        if (opt.bot) printf("[hero] found %s (%d gp, %d xp)\n", l.what.name.c_str(), l.what.gp, l.what.xp);
    }
    audio::play(audio::A_PICKUP);
    // a new stack goes to the square it was dropped on, if that is free
    if (cell >= 0 && pk.items.size() == before + 1 && pk.canPlace(pk.items.back().item, cell, (int)before)) pk.items.back().cell = cell;
    pk.arrange(c.slotsMax());
    message = b;
    burst(l.pos + vec3(0, 0.2f, 0), 16, vec3(1.0f, 0.8f, 0.25f), 2.5f, 5.f, 0.02f, 0.5f);
    saveHeroes();
    loot.erase(loot.begin() + index);
    return true;
}

// Out of the pack and onto the ground in front of the hero, where it lies until it is taken up again.
void Game::dropStack(int index) {
    rpg::Sheet& c = sheet();
    if (index < 0 || index >= (int)c.pack.items.size()) return;
    const rpg::Stack st = c.pack.items[index];
    if (worn(st.item)) { message = "YOU WILL NOT LEAVE YOUR ARMS AND ARMOR BEHIND"; messageT = 2.f; return; }
    Loot l;
    const float ang = player.yaw + ((int)(groundNear().size() % 5) - 2) * 0.42f;
    l.pos = player.pos + vec3(std::sin(ang), 0, std::cos(ang)) * 1.5f;
    RayHit h = world->raycast(l.pos + vec3(0, 1.0f, 0), vec3(0, -1, 0), 6.f, true);
    if (h.hit) l.pos = h.pos;
    l.born = time; l.dropped = true;
    if (st.item == rpg::IT_VALUABLE) { l.what.name = st.name; l.what.gp = st.gp; l.what.xp = 0; }
    else { l.item = st.item; l.count = st.count; l.what.name = rpg::item(st.item).name; }
    loot.push_back(l);
    c.pack.removeAt(index);
    message = "LEFT ON THE GROUND: " + l.what.name; messageT = 2.f;
    saveHeroes();
}

void Game::updatePack() {
    parseScript();
    rpg::Sheet& c = sheet();
    rpg::Pack& pk = c.pack;
    pk.arrange(c.slotsMax());
    int fbW = 1, fbH = 1, winW = 1, winH = 1;
    glfwGetFramebufferSize(window, &fbW, &fbH);
    glfwGetWindowSize(window, &winW, &winH);
    const bool town = inTown(player.pos, 0.f);
    const Lay L = layout(fbW, fbH, pk.cap, town);
    double mx = 0, my = 0;
    glfwGetCursorPos(window, &mx, &my);
    vec2 m((float)mx * fbW / std::max(winW, 1), (float)my * fbH / std::max(winH, 1));
    bool down = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS, rdown = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    scriptMouse(L, packFrame++, m, down, rdown);
    packMouse = m;
    const Hit h = L.hit(m);
    const std::vector<int> near = groundNear();

    // what the screen says about the last thing done; the big line in the middle of the view stays out of the way
    auto say = [&](const std::string& t) { packNote = t; packNoteT = time; messageT = 0; if (gScriptOn) printf("[pack] %s\n", t.c_str()); };
    auto told = [&]() { if (messageT > 0 && !message.empty()) say(message); };
    const bool handTorch = !lights.lanternLit && (lights.torchLit || lights.torchT > 0), handLantern = lights.lanternLit;

    auto light = [&](int it) {
        if (it == rpg::IT_LANTERN && lights.lanternLit) { lights.lanternLit = false; say("YOU PUT OUT THE LANTERN"); return; }
        lightEvent(rpg::lightItem(pk, lights, it), false); told();
    };
    auto fill = [&]() {
        if (pk.count(rpg::IT_LANTERN) == 0) { say("NO LANTERN TO FILL"); return; }
        if (lights.lanternT > 0) { say("THE LANTERN STILL HAS OIL FOR " + minutes(lights.lanternT)); return; }
        if (!pk.remove(rpg::IT_OIL, 1)) return;
        lights.lanternT = rpg::kLightSeconds;
        say("THE LANTERN IS FILLED: AN HOUR OF OIL"); saveHeroes();
    };
    auto sell = [&](int si) {
        const rpg::Stack st = pk.items[si];
        if (st.item != rpg::IT_VALUABLE) { say("THE MERCHANT BUYS ONLY TREASURE"); audio::play(audio::A_REFUSED); return; }
        if (!town) { say("A MERCHANT IN TOWN WILL BUY IT"); return; }
        audio::play(audio::A_SELL);
        char b[96]; snprintf(b, sizeof(b), "SOLD: %s FOR %d GP", st.name.c_str(), st.gp);
        c.earn(st.gp * 10);
        pk.removeAt(si);
        say(b); saveHeroes();
    };
    auto buy = [&](int w, int cell) {
        if (!town || w < 0 || w >= kWareCount) return;
        const int it = kWares[w];
        const rpg::ItemInfo& in = rpg::item(it);
        if (c.purseSp() < in.costSp) { say("YOU CANNOT PAY FOR THAT"); audio::play(audio::A_REFUSED); return; }
        if (!pk.fits(it, in.sold, c.coins(), c.score[rpg::STR])) { say("NO GEAR SLOT FREE FOR IT"); audio::play(audio::A_REFUSED); return; }
        c.pay(in.costSp);
        audio::play(audio::A_BUY);
        const size_t before = pk.items.size();
        pk.add(it, in.sold);
        if (cell >= 0 && pk.items.size() == before + 1 && pk.canPlace(it, cell, (int)before)) pk.items.back().cell = cell;
        pk.arrange(c.slotsMax());
        say(std::string("BOUGHT: ") + in.name + " FOR " + price(in.costSp)); saveHeroes();
    };
    auto use = [&](int si) {
        const rpg::Stack st = pk.items[si];
        const rpg::ItemInfo& in = rpg::item(st.item);
        if (st.item == rpg::IT_VALUABLE) sell(si);
        else if (st.item == rpg::IT_TORCH || st.item == rpg::IT_LANTERN) light(st.item);
        else if (st.item == rpg::IT_OIL) { if (pk.count(rpg::IT_LANTERN) > 0) fill(); else say(in.text); }
        else if (in.use == rpg::USE_FOOD) say("R: REST. A REST TAKES ONE RATION AND EIGHT HOURS");
        else if (worn(st.item)) say("WORN OR IN HAND: THE ARMS AND ARMOR OF YOUR CALLING");
        else say(in.text);
    };
    auto drop = [&](int si) { dropStack(si); told(); };
    auto putOut = [&]() { if (lights.any()) { lights.torchLit = lights.lanternLit = false; say("YOU PUT OUT YOUR LIGHT"); saveHeroes(); } };

    // keys
    if (keyPressed(GLFW_KEY_R)) { rest(); return; }
    if (keyPressed(GLFW_KEY_F)) { makeCampfire(); if (campfire.left > 0) setPack(false); else told(); return; }
    if (keyPressed(GLFW_KEY_G)) { forage(); told(); return; }
    if (keyPressed(GLFW_KEY_L)) { pressLight(false); told(); return; }
    {
        int cur = std::clamp(packCursor, 0, pk.cap - 1);
        if ((keyPressed(GLFW_KEY_LEFT) || keyPressed(GLFW_KEY_A)) && cur % rpg::kGridCols > 0) --cur;
        if ((keyPressed(GLFW_KEY_RIGHT) || keyPressed(GLFW_KEY_D)) && cur % rpg::kGridCols < rpg::kGridCols - 1 && cur + 1 < pk.cap) ++cur;
        if ((keyPressed(GLFW_KEY_UP) || keyPressed(GLFW_KEY_W)) && cur >= rpg::kGridCols) cur -= rpg::kGridCols;
        if ((keyPressed(GLFW_KEY_DOWN) || keyPressed(GLFW_KEY_S)) && cur + rpg::kGridCols < pk.cap) cur += rpg::kGridCols;
        if (h.zone == Z_GRID && m != packMouseWas && drag.zone == 0) cur = h.index;      // the mouse moves it too
        packCursor = cur;
        packMouseWas = m;
    }
    if (drag.zone == 0) {
        const int si = pk.at(packCursor);
        if (keyPressed(GLFW_KEY_ENTER) || keyPressed(GLFW_KEY_E) || keyPressed(GLFW_KEY_KP_ENTER)) { if (si >= 0) use(si); return; }
        if (keyPressed(GLFW_KEY_X)) { if (si >= 0) drop(si); return; }
        if (town) for (int k = 0; k < kWareCount; ++k) if (keyPressed(GLFW_KEY_1 + k)) { buy(k, -1); return; }
    }

    // the right button: the quick way to use, buy, sell or take
    if (rdown && !prevRmb && drag.zone == 0) {
        if (h.zone == Z_GRID) { int si = pk.at(h.index); if (si >= 0) use(si); }
        else if (h.zone == Z_HAND) { pressLight(false); told(); }
        else if (h.zone == Z_MARKET && h.index >= 0) buy(h.index, -1);
        else if (h.zone == Z_GROUND && h.index < (int)near.size()) { takeLoot(near[h.index], -1); told(); }
    }

    // the left button: pick up, carry, put down
    if (drag.zone == 0 && down && !prevLmb) {
        PackDrag d; d.start = m;
        if (h.zone == Z_GRID) { int si = pk.at(h.index); if (si >= 0) { d.zone = Z_GRID; d.index = si; d.part = h.index - pk.items[si].cell; } }
        else if (h.zone == Z_HAND && (handTorch || handLantern)) d.zone = Z_HAND;
        else if (h.zone == Z_GROUND && h.index < (int)near.size()) { d.zone = Z_GROUND; d.index = near[h.index]; }
        else if (h.zone == Z_MARKET && h.index >= 0) { d.zone = Z_MARKET; d.index = h.index; }
        drag = d;
    } else if (drag.zone != 0) {
        if (distance(m, drag.start) > 5 * L.u) drag.moved = true;
        const bool gone = (drag.zone == Z_GRID && drag.index >= (int)pk.items.size()) || (drag.zone == Z_GROUND && drag.index >= (int)loot.size());
        if (gone) drag = PackDrag();
        else if (!down) {
            const PackDrag d = drag;
            drag = PackDrag();
            if (!d.moved) {                                    // a click
                if (d.zone == Z_HAND) { pressLight(false); told(); }
            } else if (d.zone == Z_GRID) {
                const rpg::Stack st = pk.items[d.index];
                if (h.zone == Z_GRID) {
                    const int cell = h.index - d.part, over = pk.at(h.index);
                    if (st.item == rpg::IT_OIL && over >= 0 && pk.items[over].item == rpg::IT_LANTERN) fill();
                    else if (pk.move(d.index, cell) != rpg::Pack::MV_NONE) saveHeroes();
                    else if (cell != st.cell) say("NO ROOM THERE");
                } else if (h.zone == Z_HAND) {
                    if (st.item == rpg::IT_TORCH || st.item == rpg::IT_LANTERN) { if (!(st.item == rpg::IT_LANTERN && lights.lanternLit)) light(st.item); }
                    else if (st.item == rpg::IT_OIL) fill();
                    else say("THAT GIVES NO LIGHT");
                } else if (h.zone == Z_GROUND || h.zone == Z_OUT) drop(d.index);
                else if (h.zone == Z_MARKET) sell(d.index);
            } else if (d.zone == Z_HAND) {
                if (h.zone == Z_GROUND || h.zone == Z_OUT) {
                    if (handTorch) { lights.torchLit = false; lights.torchT = 0; say("YOU THROW THE TORCH AWAY"); saveHeroes(); }
                    else putOut();
                } else if (h.zone != Z_HAND) putOut();
            } else if (d.zone == Z_GROUND) {
                if (h.zone == Z_GRID || h.zone == Z_PANEL || h.zone == Z_HAND) { takeLoot(d.index, h.zone == Z_GRID ? h.index : -1); told(); }
            } else if (d.zone == Z_MARKET) {
                if (h.zone == Z_GRID || h.zone == Z_PANEL || h.zone == Z_HAND) buy(d.index, h.zone == Z_GRID ? h.index : -1);
            }
        }
    }
    prevLmb = down; prevRmb = rdown;
}

void Game::drawPack(int fbW, int fbH, float s) {
    if (!packOpen || choosing || svc.keeper) return;
    const rpg::Sheet& c = sheet();
    const rpg::Pack& pk = c.pack;
    const bool town = inTown(player.pos, 0.f);
    const Lay L = layout(fbW, fbH, pk.cap, town);
    const float u = L.u, x0 = L.x0, y0 = L.y0, W = L.W, H = L.H, cs = L.cs;
    const vec4 gold(1, 0.85f, 0.4f, 1), white(1, 1, 1, 0.95f), dim(0.72f, 0.78f, 0.85f, 0.95f), green(0.6f, 1, 0.6f, 1), red(1, 0.5f, 0.42f, 1);
    char buf[200];
    r->hudRect(x0 - 2 * u, y0 - 2 * u, W + 4 * u, H + 4 * u, vec4(0.75f, 0.6f, 0.3f, 0.9f));
    r->hudRect(x0, y0, W, H, vec4(0.05f, 0.045f, 0.04f, 0.93f));
    auto text = [&](float x, float y, const std::string& t, vec4 col, float k = 1.f) { r->hudText(x0 + x * u, y0 + y * u, u * k, t, col); };
    auto label = [&](vec2 at, const std::string& t, vec4 col, float k = 1.f) {            // bottom right of a square
        r->hudText(at.x + cs - 2 * u - Renderer::textWidth(t, u * k), at.y + cs - 9 * u * k, u * k, t, col);
    };
    text(14, 12, "BACKPACK", gold, 2.f);
    text(W / u - 14 - 8 * 6, 14, "B CLOSES", dim);

    const vec2 m = packMouse;
    const Hit h = L.hit(m);
    const std::vector<int> near = groundNear();
    const bool dragging = drag.zone != 0 && drag.moved;
    const bool handTorch = !lights.lanternLit && (lights.torchLit || lights.torchT > 0), handLantern = lights.lanternLit;
    // what is in the air
    int airItem = -1, airCount = 0, airIcon = -1, airW = 1;
    if (dragging) {
        if (drag.zone == Z_GRID && drag.index < (int)pk.items.size()) { const rpg::Stack& st = pk.items[drag.index]; airItem = st.item; airCount = st.count; airIcon = iconOf(st.item, st.name); airW = rpg::Pack::width(st.item); }
        else if (drag.zone == Z_HAND) { airItem = handLantern ? rpg::IT_LANTERN : rpg::IT_TORCH; airCount = 1; airIcon = airItem; }
        else if (drag.zone == Z_GROUND && drag.index < (int)loot.size()) { const Loot& l = loot[drag.index]; airItem = l.item >= 0 ? l.item : rpg::IT_VALUABLE; airCount = std::max(1, l.count); airIcon = iconOf(airItem, l.what.name); airW = rpg::Pack::width(airItem); }
        else if (drag.zone == Z_MARKET) { airItem = kWares[drag.index]; airCount = rpg::item(airItem).sold; airIcon = airItem; }
    }

    // the grid: a square to a gear slot
    const int used = c.slotsUsed(), cap = c.slotsMax();
    snprintf(buf, sizeof(buf), c.score[rpg::STR] >= 10 ? "GEAR SLOTS %d / %d   STRENGTH %d" : "GEAR SLOTS %d / %d  (STR %d: TEN AT LEAST)", used, cap, c.score[rpg::STR]);
    text(14, 37, buf, used > cap ? red : white);
    for (int i = 0; i < pk.cap; ++i) drawCell(r, L.cell(i), cs, cs, u, i == packCursor && !dragging ? kEdgeLit : kEdge, kFill);
    for (int i = 0; i < (int)pk.items.size(); ++i) {
        const rpg::Stack& st = pk.items[i];
        if (st.cell < 0) continue;
        const int w = rpg::Pack::width(st.item);
        const vec2 at = L.cell(st.cell);
        const float wide = cs + (w - 1) * L.pitch;
        const bool held = dragging && drag.zone == Z_GRID && drag.index == i;
        const bool lit = st.item == rpg::IT_LANTERN && lights.lanternLit;
        const bool sel = !dragging && packCursor >= st.cell && packCursor < st.cell + w;
        drawCell(r, at, wide, cs, u, sel ? kEdgeLit : (lit ? kYes : (worn(st.item) ? kWorn : vec4(0.75f, 0.6f, 0.3f, 0.95f))), kFillHeld);
        drawIcon(r, iconOf(st.item, st.name), at + vec2((wide - 28 * u) * 0.5f, u), 28 * u, held ? 0.3f : 1.f);
        if (held) continue;
        if (st.count > 1 || rpg::item(st.item).perSlot > 1) { snprintf(buf, sizeof(buf), "%d", st.count); label(at + vec2(wide - cs, 0), buf, white); }
        else if (st.item == rpg::IT_VALUABLE) { snprintf(buf, sizeof(buf), "%d", st.gp); label(at, buf, gold, 0.85f); }
        else if (lit) label(at, "LIT", green, 0.85f);
        if (w > 1) { snprintf(buf, sizeof(buf), "%d SLOTS", w); r->hudText(at.x + 3 * u, at.y + 3 * u, u * 0.85f, buf, dim); }
    }
    // the purse: every hundred coins after the first fills a square
    const std::vector<int> coinAt = pk.coinCells(c.coins());
    for (int cell : coinAt) {
        drawCell(r, L.cell(cell), cs, cs, u, vec4(0.75f, 0.6f, 0.3f, 0.95f), kFillHeld);
        drawIcon(r, ICON_COINS, L.cell(cell) + vec2(u), 28 * u);
        label(L.cell(cell), "100", gold, 0.85f);
    }
    // where the thing in the air would land
    if (dragging && h.zone == Z_GRID && airItem >= 0) {
        bool ok = false; int first = h.index, wide = airW;
        if (drag.zone == Z_GRID) {
            first = h.index - drag.part;
            const int over = pk.at(h.index);
            ok = first == pk.items[drag.index].cell || pk.canMove(drag.index, first) != rpg::Pack::MV_NONE || (airItem == rpg::IT_OIL && over >= 0 && pk.items[over].item == rpg::IT_LANTERN);
        } else if (drag.zone == Z_HAND) { ok = true; wide = 0; }
        else {
            const bool fits = drag.zone == Z_MARKET ? (c.purseSp() >= rpg::item(airItem).costSp && pk.fits(airItem, airCount, c.coins(), c.score[rpg::STR]))
                                                    : (loot[drag.index].item >= 0 ? pk.fits(airItem, airCount, c.coins(), c.score[rpg::STR]) : c.canCarry(loot[drag.index].what));
            ok = fits;
            if (ok && !pk.canAddAt(airItem, airCount, first)) { const int free = pk.freeCell(airItem); if (free >= 0) first = free; else wide = 0; }     // it will lie where there is room
        }
        for (int k = 0; k < wide; ++k) {
            const int cell = first + k;
            if (cell < 0 || cell >= pk.cap || cell / rpg::kGridCols != first / rpg::kGridCols) continue;
            const vec2 at = L.cell(cell); const vec4 col = ok ? kYes : kNo;
            r->hudRect(at.x, at.y, cs, cs, vec4(col.r, col.g, col.b, 0.3f));
            r->hudRect(at.x, at.y, cs, 1.5f * u, col); r->hudRect(at.x, at.y + cs - 1.5f * u, cs, 1.5f * u, col);
            r->hudRect(at.x, at.y, 1.5f * u, cs, col); r->hudRect(at.x + cs - 1.5f * u, at.y, 1.5f * u, cs, col);
        }
    }
    const int coinSlots = rpg::Pack::coinSlots(c.coins());
    {
        const float py = 50 + ((pk.cap + rpg::kGridCols - 1) / rpg::kGridCols) * 32 + 4;
        if (c.silver) snprintf(buf, sizeof(buf), "PURSE  %d GP %d SP", c.gold, c.silver); else snprintf(buf, sizeof(buf), "PURSE  %d GP", c.gold);
        text(14, py, buf, gold, 1.2f);
        if ((int)coinAt.size() < coinSlots) { snprintf(buf, sizeof(buf), "%d SLOTS OF COINS TOO MANY: HALF PACE", coinSlots - (int)coinAt.size()); text(14, py + 12, buf, red); }
        else if (coinSlots) { snprintf(buf, sizeof(buf), "%d COINS FILL %d SQUARE%s", c.coins(), coinSlots, coinSlots == 1 ? "" : "S"); text(14, py + 12, buf, dim); }
        else text(14, py + 12, "THE FIRST 100 COINS FILL NO SQUARE", dim);
    }

    // the ground within reach
    {
        const bool target = dragging && (drag.zone == Z_GRID || drag.zone == Z_HAND) && (h.zone == Z_GROUND || h.zone == Z_OUT);
        text(14, 200, "ON THE GROUND", target ? green : gold);
        text(14 + 14 * 6, 201, target ? "LET GO TO LEAVE IT HERE" : "DRAG THINGS OUT TO LEAVE THEM", target ? green : dim, 0.85f);
        for (int i = 0; i < kGroundCells; ++i) {
            const vec2 at = L.groundCell(i);
            const bool on = !dragging && h.zone == Z_GROUND && h.index == i && i < (int)near.size();
            drawCell(r, at, cs, cs, u, target ? kYes : (on ? kEdgeLit : vec4(0.3f, 0.27f, 0.2f, 0.95f)), vec4(0.075f, 0.085f, 0.06f, 1));
            if (i >= (int)near.size()) continue;
            const Loot& l = loot[near[i]];
            const bool held = dragging && drag.zone == Z_GROUND && drag.index == near[i];
            drawIcon(r, iconOf(l.item >= 0 ? l.item : rpg::IT_VALUABLE, l.what.name), at + vec2(u), 28 * u, held ? 0.3f : 1.f);
            if (held) continue;
            if (l.item >= 0 && (l.count > 1 || rpg::item(l.item).perSlot > 1)) { snprintf(buf, sizeof(buf), "%d", l.count); label(at, buf, white); }
            else if (l.item < 0) { snprintf(buf, sizeof(buf), "%d", l.what.gp); label(at, buf, gold, 0.85f); }
        }
    }

    // the hand that holds the light
    const float rx = 262;
    {
        const bool target = dragging && h.zone == Z_HAND && drag.zone == Z_GRID;
        const bool can = airItem == rpg::IT_TORCH || airItem == rpg::IT_LANTERN || airItem == rpg::IT_OIL;
        text(rx, 36, "IN HAND", gold, 1.2f);
        const bool held = dragging && drag.zone == Z_HAND;
        const bool on = !dragging && h.zone == Z_HAND;
        drawCell(r, L.hand, cs, cs, u, target ? (can ? kYes : kNo) : (lights.any() ? kYes : (on ? kEdgeLit : vec4(0.75f, 0.6f, 0.3f, 0.95f))), lights.any() ? vec4(0.2f, 0.15f, 0.07f, 1) : kFill);
        if (handLantern || handTorch) drawIcon(r, handLantern ? ICON_LANTERN : ICON_TORCH, L.hand + vec2(u), 28 * u, held ? 0.3f : (lights.any() ? 1.f : 0.55f));
        float y = 51;
        auto line = [&](const std::string& t, vec4 col) { text(rx + 38, y, t, col); y += 10; };
        if (lights.lanternLit) line("LANTERN LIT: OIL FOR " + minutes(lights.lanternT), green);
        else if (lights.torchLit) line("TORCH LIT: " + minutes(lights.torchT) + " LEFT", green);
        else if (lights.torchT > 0) line("TORCH PUT OUT: " + minutes(lights.torchT) + " LEFT", white);
        else line("NOTHING IS LIT", dim);
        if (magic.lightT > 0) line("LIGHT SPELL: " + minutes(magic.lightT), green);
        if (campfire.left > 0) { snprintf(buf, sizeof(buf), "CAMPFIRE: %.0f HOURS LEFT", std::ceil(campfire.left)); line(buf, green); }
        if (inDark) line("YOU STAND IN TOTAL DARKNESS", red);
        else if (y < 72) line(lights.any() ? "CLICK IT TO PUT IT OUT" : (handTorch ? "CLICK IT TO LIGHT IT AGAIN" : "DRAG A TORCH OR THE LANTERN HERE"), dim);
    }

    // the right side: the market in town, else what light and darkness do
    if (town) {
        const bool target = dragging && drag.zone == Z_GRID && h.zone == Z_MARKET;
        const bool treasure = airItem == rpg::IT_VALUABLE;
        if (target) drawCell(r, L.marketMin, L.marketMax.x - L.marketMin.x, L.marketMax.y - L.marketMin.y, u, treasure ? kYes : kNo, vec4(0.07f, 0.065f, 0.05f, 1));
        text(rx, 94, "THE MARKET", gold, 1.2f);
        text(rx + 76, 95, "DRAG INTO THE PACK TO BUY", dim, 0.85f);
        for (int i = 0; i < kWareCount; ++i) {
            const rpg::ItemInfo& in = rpg::item(kWares[i]);
            const vec2 at = L.ware(i);
            const bool can = c.purseSp() >= in.costSp && pk.fits(kWares[i], in.sold, c.coins(), c.score[rpg::STR]);
            const bool on = !dragging && h.zone == Z_MARKET && h.index == i;
            drawCell(r, at, cs, cs, u, on ? kEdgeLit : kEdge, kFill);
            drawIcon(r, kWares[i], at + vec2(u), 28 * u, can ? 1.f : 0.4f);
            if (in.sold > 1) { snprintf(buf, sizeof(buf), "%d", in.sold); label(at, buf, can ? white : dim); }
            snprintf(buf, sizeof(buf), "%d", i + 1);
            r->hudText(at.x + 2 * u, at.y + 2 * u, u * 0.85f, buf, dim);
            const std::string p = price(in.costSp);
            r->hudText(at.x + (cs - Renderer::textWidth(p, u * 0.85f)) * 0.5f, at.y + cs + 2 * u, u * 0.85f, p, can ? gold : dim);
        }
        text(rx, 198, target && treasure ? "LET GO TO SELL IT" : "DRAG A TREASURE HERE TO SELL IT", target && treasure ? green : dim);
        if (c.pack.valuablesGp() > 0) { snprintf(buf, sizeof(buf), "YOUR TREASURES ARE WORTH %d GP HERE", c.pack.valuablesGp()); text(rx, 209, buf, green); }
    } else {
        float y = 96;
        auto line = [&](const std::string& t, vec4 col) { text(rx, y, t, col, 0.85f); y += 10; };
        line("A TORCH LIGHTS WHAT IS NEAR FOR ONE HOUR.", dim);
        line("A LANTERN: TWICE AS FAR, A FLASK AN HOUR.", dim);
        line("IN TOTAL DARKNESS EVERY ROLL THAT NEEDS EYES", dim);
        line("TAKES THE WORSE OF TWO DICE, AND SOMETHING", dim);
        line("MAY FIND YOU EVERY ROUND.", dim);
        y += 6;
        line("THE TOWN'S MARKET SELLS GEAR, BUYS TREASURE.", dim);
        y += 6;
        line("BLUE FRAME: THE ARMS AND ARMOR YOU WEAR.", vec4(kWorn.r, kWorn.g, kWorn.b, 0.95f));
        line("THEY FILL THEIR SLOTS AND STAY WITH YOU.", dim);
    }

    // what the mouse or the keys point at
    {
        std::string name, about;
        auto ofStack = [&](const rpg::Stack& st) {
            const rpg::ItemInfo& in = rpg::item(st.item);
            if (st.item == rpg::IT_VALUABLE) { snprintf(buf, sizeof(buf), "%s  (%d GP)", st.name.c_str(), st.gp); name = buf; about = in.text; }
            else {
                if (st.count > 1 || in.perSlot > 1) snprintf(buf, sizeof(buf), "%s  X%d", in.name, st.count); else snprintf(buf, sizeof(buf), "%s", in.name);
                name = buf; about = in.text;
                if (worn(st.item)) name += "  (WORN)";
                if (st.item == rpg::IT_LANTERN && lights.lanternT > 0) name += "  OIL " + minutes(lights.lanternT);
            }
        };
        if (h.zone == Z_HAND && (handTorch || handLantern)) { name = handLantern ? "LANTERN IN HAND" : "TORCH IN HAND"; about = "CLICK TO LIGHT IT OR PUT IT OUT. DRAG IT BACK TO PUT IT OUT."; }
        else if (h.zone == Z_GROUND && h.index < (int)near.size()) {
            const Loot& l = loot[near[h.index]];
            if (l.item >= 0) { rpg::Stack st; st.item = l.item; st.count = l.count; ofStack(st); }
            else { snprintf(buf, sizeof(buf), "%s  (%d GP)", l.what.name.c_str(), l.what.gp); name = buf; about = "DRAG IT INTO THE PACK TO TAKE IT."; }
        } else if (h.zone == Z_MARKET && h.index >= 0) {
            const rpg::ItemInfo& in = rpg::item(kWares[h.index]);
            if (in.sold > 1) snprintf(buf, sizeof(buf), "%s (%d)  %s", in.name, in.sold, price(in.costSp).c_str()); else snprintf(buf, sizeof(buf), "%s  %s", in.name, price(in.costSp).c_str());
            name = buf; about = in.text;
        } else { const int si = pk.at(packCursor); if (si >= 0) ofStack(pk.items[si]); }
        if (!name.empty()) { text(14, 252, name, gold, 1.2f); text(14, 265, about, white); }
        if (!packNote.empty() && time - packNoteT < 4.f) text(14, 278, packNote, green, 1.2f);
    }
    text(14, H / u - 43, "LEFT BUTTON: DRAG   RIGHT CLICK OR ENTER: USE" + std::string(town ? ", BUY, SELL" : "") + ", TAKE   X: LEAVE BEHIND", dim);
    text(14, H / u - 32, "L LIGHT   ARROWS MOVE THE FRAME" + std::string(town ? "   1-9 BUY AT THE MARKET" : ""), dim);
    text(14, H / u - 21, "R REST: A RATION AND EIGHT HOURS HEAL EVERY WOUND (SAFE ONLY IN TOWN)   G FORAGE", dim);
    text(14, H / u - 10, "F CAMPFIRE: THREE TORCHES BURN EIGHT HOURS WHERE THEY ARE LAID", dim);

    // the thing in the air follows the mouse
    if (dragging && airIcon >= 0) {
        const vec2 at = m - vec2(14 * u);
        drawIcon(r, airIcon, at + vec2(2 * u), 28 * u, 0.35f);      // its shadow
        drawIcon(r, airIcon, at, 28 * u);
        if (airCount > 1) { snprintf(buf, sizeof(buf), "%d", airCount); r->hudText(at.x + 22 * u, at.y + 22 * u, u, buf, white); }
    }
    if (gScriptOn) {                                               // the scripted mouse has no pointer of its own
        for (int k = 0; k < 9; ++k) r->hudRect(m.x, m.y + k * u, (k < 6 ? k + 1 : 9 - k) * u, u, vec4(0, 0, 0, 1));
        for (int k = 1; k < 7; ++k) r->hudRect(m.x + u, m.y + k * u, std::max(0.f, (k < 6 ? k - 1.f : 1.f)) * u, u, vec4(1, 1, 1, 1));
    }
}
