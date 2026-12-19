// The town's services: an innkeeper, a priest, a smith, a master-at-arms and a merchant stand at their work
// inside the walls. A click on one of them (or E) talks to them instead of striking a blow, and opens the
// screen of what they offer; the merchant opens the backpack with the market beside it. The rules are in
// TownRules.h, and docs/TOWN.md tells them to the player.
#include "audio/Audio.h"
#include "game/Game.h"
#include "game/GameUtil.h"
#include "game/TownRules.h"
#include "render/SkinnedModel.h"
#include "render/VoxelModel.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace glm;
using namespace gameutil;

namespace {
enum Act { A_NONE = 0, A_BED, A_CAROUSE, A_HEAL, A_CLEANSE, A_ARMOR, A_ARROWS, A_LESSON };
const vec3 kGold(1.0f, 0.85f, 0.4f), kGood(0.6f, 1.0f, 0.6f), kBad(1.0f, 0.5f, 0.42f), kPlain(0.85f, 0.88f, 0.92f), kLuck(0.75f, 0.7f, 1.0f);
struct KeeperInfo { const char* file; const char* who; const char* place; const char* greeting; float tall; };
const KeeperInfo kKeepers[] = {
    { "", "", "", "", 1.7f },
    { "innkeeper",  "THE INNKEEPER",      "THE INN",             "A BED, A MEAL, OR A NIGHT TO REMEMBER?",                1.72f },
    { "priest",     "THE PRIEST",         "THE TEMPLE",          "THE LIGHT MENDS WHAT THE DARK HAS TORN.",               1.76f },
    { "blacksmith", "THE SMITH",          "THE SMITHY",          "GOOD STEEL BETWEEN YOU AND WHAT IS DOWN THERE.",        1.86f },
    { "trainer",    "THE MASTER-AT-ARMS", "THE FIGHTING SCHOOL", "WHAT YOU DO NOT KNOW IS WHAT KILLS YOU.",               1.82f },
    { "merchant",   "THE MERCHANT",       "THE MARKET",          "",                                                      1.64f },
};
bool townLog(const Options& o) { return o.bot || getenv("VX_TOWN") || getenv("VX_SERVICE"); }
std::string coin(int sp) {
    char b[32];
    if (sp % 10 == 0) snprintf(b, sizeof(b), "%d GP", sp / 10);
    else if (sp < 10) snprintf(b, sizeof(b), "%d SP", sp);
    else snprintf(b, sizeof(b), "%d GP %d SP", sp / 10, sp % 10);
    return b;
}
// Where the screen's parts are, in framebuffer pixels (u: one text pixel), as the backpack lays itself out.
struct Lay { float u, x0, y0, W, H; float rowY(int i) const { return y0 + (74 + i * 24) * u; } };
Lay layout(int fbW, int fbH) {
    Lay L;
    const float s = std::max(1.f, std::floor(fbH / 540.f));
    L.u = std::min(s * 1.5f, fbH / 380.f);
    L.W = 500 * L.u; L.H = 340 * L.u;
    L.x0 = std::floor((fbW - L.W) / 2); L.y0 = std::floor((fbH - L.H) / 2);
    return L;
}
}  // namespace

void Game::initServices() {
    // The keepers' own models (assets/characters/townsfolk). Where one is missing the keeper looks like the townsfolk.
    for (int k = 1; k < KP_COUNT; ++k) {
        keeperSkin[k] = -1;
        if (!VoxelModel::meshFigures || g_assetDir.empty()) continue;
        SkinnedData sd;
        const std::string file = g_assetDir + "/characters/townsfolk/" + kKeepers[k].file + ".glb";
        if (FILE* f = fopen(file.c_str(), "rb")) {
            fclose(f);
            if (loadSkinned(file, sd) && !sd.rigid) keeperSkin[k] = r->addSkinned(sd);
            else fprintf(stderr, "[town] could not load %s\n", file.c_str());
        }
    }
}

// How one of the townsfolk is drawn: as their kind, but with empty hands; a keeper as their own model.
const ActorDef& Game::townLook(const Actor& a) {
    const int k = std::clamp(a.keeper, 0, (int)KP_COUNT - 1);
    ActorDef& d = townDefs[k];
    d = defs[a.kind];
    d.weapon = d.offhand = d.offItem = -1; d.shield = false;
    if (k > 0) {
        d.name = kKeepers[k].who;
        if (keeperSkin[k] >= 0) { d.skin = keeperSkin[k]; d.skinScale = kKeepers[k].tall * 1.05f; d.skinHang = 0.2f; }
    }
    return d;
}

// A test hook: VX_SERVICE="inn:2,1;temple:1;smith" talks to each keeper named and chooses the rows listed (counted
// from 1); the screen of the last one stays open. VX_GOLD=n fills the purse first.
void Game::serviceScript(const char* script) {
    if (const char* g = getenv("VX_GOLD")) sheet().gold = atoi(g);
    std::string s = script;
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find(';', i); if (e == std::string::npos) e = s.size();
        std::string part = s.substr(i, e - i); i = e + 1;
        const size_t colon = part.find(':');
        const std::string who = part.substr(0, colon);
        int k = 0;
        for (int j = 1; j < KP_COUNT; ++j) if (who == kKeepers[j].file || (who == "smith" && j == KP_SMITH) || (who == "temple" && j == KP_TEMPLE) || (who == "inn" && j == KP_INN) || (who == "market" && j == KP_MARKET)) k = j;
        if (!k) continue;
        openService(k);
        if (colon == std::string::npos || k == KP_MARKET) continue;
        const char* q = part.c_str() + colon + 1;
        while (*q) {
            const int row = atoi(q);
            const std::vector<SvcRow> rows = serviceRows();
            if (!svc.keeper) openService(k);
            if (row >= 1 && row <= (int)rows.size()) { printf("[town] chooses %s (%s)%s\n", rows[(size_t)row - 1].label.c_str(), rows[(size_t)row - 1].price.c_str(), rows[(size_t)row - 1].can ? "" : ": not on offer"); serviceAct(rows[(size_t)row - 1]); }
            while (*q && *q != ',') ++q;
            if (*q == ',') ++q;
        }
    }
}

// The keeper the hero is looking at from close by, if any.
Actor* Game::keeperAimed() {
    if ((!inTown(player.pos, 2.f) && settlementAt(player.pos, 2.f) < 0) || !player.alive || choosing) return nullptr;
    Actor* best = nullptr; float bestDot = 0.72f;
    for (auto& e : enemies) {
        if (!e.keeper || !e.alive || e.removed) continue;
        vec3 d = e.pos - player.pos;
        const float flat = length(vec2(d.x, d.z));
        if (flat > 3.4f || std::fabs(d.y) > 1.8f) continue;
        vec3 c = e.pos + vec3(0, 1.2f, 0) - aimPos;
        const float along = dot(normalize(vec3(c.x, 0, c.z) + vec3(1e-4f, 0, 0)), normalize(vec3(aimFwd.x, 0, aimFwd.z) + vec3(0, 0, 1e-4f)));
        if (along > bestDot) { bestDot = along; best = &e; }
    }
    return best;
}

void Game::drawKeeperHint(int fbW, int fbH, float s) {
    if (packOpen || sheetOpen || choosing || time - keeperHintT > 0.15f || keeperHint <= 0 || keeperHint >= KP_COUNT) return;
    const std::string t = std::string("CLICK: TALK TO ") + kKeepers[keeperHint].who;
    const float k = s * 1.5f;
    r->hudText(fbW * 0.5f - Renderer::textWidth(t, k) / 2, fbH * 0.62f, k, t, vec4(1, 0.9f, 0.55f, 1));
}

void Game::openService(int keeper) {
    if (keeper <= 0 || keeper >= KP_COUNT || !player.alive) return;
    if (sheetOpen) sheetOpen = false;
    if (packOpen) setPack(false);
    setPack(true);                               // frees the mouse and stops the game, as the backpack does
    audio::play(audio::A_KEEPER_GREET);
    if (keeper == KP_MARKET) { packNote = "THE MARKET: DRAG A WARE INTO YOUR PACK TO BUY, A TREASURE ONTO THE MARKET TO SELL"; packNoteT = time; return; }
    svc = Service();
    svc.keeper = keeper;
    if (townLog(opt)) printf("[town] talks to %s\n", kKeepers[keeper].who);
}

void Game::serviceSay(const std::string& text, vec3 color) {
    svc.log.push_back({ text, color });
    if (svc.log.size() > 5) svc.log.erase(svc.log.begin());
    if (townLog(opt)) printf("[town] %s\n", text.c_str());
}

// Experience that does not come from a treasure taken up (carousing): the same level-up as HeroStats gives.
void Game::gainXp(int xp) {
    rpg::Sheet& c = sheet();
    const int was = c.maxHp;
    const int gained = c.addXp(xp, dice);
    if (partyOn) shareXp(xp);
    if (gained <= 0) return;
    if (opt.bot || opt.benchmark || getenv("VX_SERVICE")) c.chooseForMe();
    applySheet();
    player.hp = std::min(defs[AK_PLAYER].maxHp, player.hp + (c.maxHp - was) * rpg::kHpScale);
    char b[96]; snprintf(b, sizeof(b), c.pending.empty() ? "LEVEL %d!" : "LEVEL %d!  PRESS P TO CHOOSE A TALENT", c.level);
    serviceSay(b, kGold);
    audio::play(audio::A_LEVEL_UP);
    printf("[hero] %s reaches level %d (HP %d, AC %d)\n", rpg::className(c.cls), c.level, c.maxHp, c.armorClass());
}

std::vector<Game::SvcRow> Game::serviceRows() {
    std::vector<SvcRow> rows;
    const rpg::Sheet& c = sheet();
    char b[160], n[200];
    auto add = [&](const std::string& label, const std::string& price, const std::string& note, bool can, int act, int arg) { rows.push_back({ label, price, note, can, act, arg }); };
    switch (svc.keeper) {
    case KP_INN: {
        add("A MEAL AND A BED FOR THE NIGHT", coin(rpg::kBedSp), "EIGHT HOURS OF SAFE SLEEP. EVERY WOUND IS HEALED, AND IT TAKES NO RATION", c.purseSp() >= rpg::kBedSp, A_BED, 0);
        for (int i = 0; i < rpg::kCarouseEvents; ++i) {
            const rpg::CarouseEvent& e = rpg::carouseEvent(i);
            snprintf(b, sizeof(b), "CAROUSE: %s", e.name);
            snprintf(n, sizeof(n), "D8%s FOR WHAT COMES OF IT: 2 TO 6 EXPERIENCE. %d DAY%s", i ? (std::string("+") + std::to_string(e.bonus)).c_str() : "", e.days, e.days == 1 ? "" : "S");
            add(b, coin(e.costGp * 10), n, c.gold >= e.costGp, A_CAROUSE, i);
        }
        break; }
    case KP_TEMPLE: {
        const bool hurt = player.hp < defs[AK_PLAYER].maxHp - 0.5f;
        const bool sick = ail.poisonT > 0 || ail.slowT > 0 || ail.weakT > 0 || ail.darkT > 0 || ail.stunT > 0 || c.starved > 0;
        add("HEALING", coin(rpg::kHealGp * 10), hurt ? "EVERY WOUND IS CLOSED AT ONCE" : "YOU HAVE NO WOUND TO HEAL", hurt && c.gold >= rpg::kHealGp, A_HEAL, 0);
        add("CLEANSING", coin(rpg::kCleanseGp * 10), sick ? "POISON, SICKNESS AND THE WASTING OF HUNGER ARE LIFTED" : "NOTHING AILS YOU", sick && c.gold >= rpg::kCleanseGp, A_CLEANSE, 0);
        break; }
    case KP_SMITH: {
        const int body = rpg::bodyArmor(c.pack, c.cls);
        auto rank = [](int it) { return it == rpg::IT_LEATHER ? 1 : it == rpg::IT_MAIL ? 2 : it == rpg::IT_MITHRAL_MAIL ? 3 : it == rpg::IT_PLATE ? 4 : it == rpg::IT_MITHRAL_PLATE ? 5 : 0; };
        for (int i = 0; i < rpg::kArmorOffers; ++i) {
            const rpg::ArmorOffer& o = rpg::armorOffer(i);
            if (!rpg::canWear(c.cls, o.item)) continue;
            const rpg::ItemInfo& in = rpg::item(o.item);
            if (o.item == rpg::IT_SHIELD) {
                if (c.cls == rpg::THIEF) continue;
                const bool has = c.pack.count(rpg::IT_SHIELD) > 0;
                add(in.name, coin(o.costGp * 10), has ? "YOU CARRY ONE" : in.text, !has && c.gold >= o.costGp, A_ARMOR, i);
                continue;
            }
            if (rank(o.item) <= rank(body) && !(o.item == rpg::IT_MITHRAL_MAIL && body == rpg::IT_MAIL)) { if (o.item == body) add(in.name, "", "YOU WEAR IT", false, A_NONE, 0); continue; }
            int trade = 0;
            for (int j = 0; j < rpg::kArmorOffers; ++j) if (rpg::armorOffer(j).item == body) trade = rpg::armorOffer(j).costGp * rpg::kTradePct / 100;
            const int cost = std::max(o.costGp - trade, 0);
            if (trade) snprintf(n, sizeof(n), "%s  (%d GP LESS %d FOR YOUR %s)", in.text, o.costGp, trade, rpg::item(body).name);
            else snprintf(n, sizeof(n), "%s", in.text);
            add(in.name, coin(cost * 10), n, c.gold >= cost, A_ARMOR, i);
        }
        if (c.cls == rpg::WIZARD) add("NOTHING HERE FOR A WIZARD", "", "A WIZARD WEARS NO ARMOR AND CARRIES NO SHIELD", false, A_NONE, 0);
        if (c.cls == rpg::FIGHTER || c.cls == rpg::THIEF) add("ARROWS (20)", coin(10), "TWENTY TO A SLOT", c.purseSp() >= 10 && c.pack.fits(rpg::IT_ARROWS, 20, c.coins(), c.score[rpg::STR]), A_ARROWS, 0);
        break; }
    case KP_TRAINER: {
        for (int i = 0; i < rpg::LESSON_COUNT; ++i) {
            const rpg::LessonInfo& l = rpg::lesson(i);
            if (c.learned(i)) { add(l.name, "LEARNED", l.text, false, A_NONE, 0); continue; }
            snprintf(n, sizeof(n), "%s.  INT CHECK %d, A DAY", l.text, rpg::lessonDC(c.lessonFails[i]));
            add(std::string("LEARN ") + l.name, coin(rpg::kLessonGp * 10), n, c.gold >= rpg::kLessonGp, A_LESSON, i);
        }
        break; }
    default: break;
    }
    return rows;
}

void Game::serviceAct(const SvcRow& row) {
    rpg::Sheet& c = sheet();
    char b[200];
    if (!row.can || row.act == A_NONE) { if (row.act != A_NONE) { serviceSay("YOU CANNOT PAY FOR THAT, OR HAVE NO NEED OF IT", kBad); audio::play(audio::A_REFUSED); } return; }
    // days go by in town: the clock, the sky, and whatever was burning
    auto days = [&](int n) {
        lights.torchLit = lights.lanternLit = false;
        passHours(24.f * n);
        c.eat();
        updateSky(0); resetSunMaps(camPos);
    };
    switch (row.act) {
    case A_BED: {
        if (camp.asleep) return;
        for (auto& e : enemies) if (e.alive && e.aware && distance(e.pos, player.pos) < 32.f) { serviceSay("NO REST WITH ENEMIES NEAR", kBad); audio::play(audio::A_REFUSED); return; }
        c.pay(rpg::kBedSp);
        audio::play(audio::A_INN_REST);
        if (townLog(opt)) printf("[town] a meal and a bed for %s\n", coin(rpg::kBedSp).c_str());
        camp.rest.spoil();                       // a new night's rest, whatever was left of an older one
        rest(true);                              // closes this screen
        return; }
    case A_CAROUSE: {
        const rpg::CarouseEvent& e = rpg::carouseEvent(row.arg);
        c.gold -= e.costGp;
        audio::play(audio::A_CAROUSE);
        const rpg::CarouseOutcome o = rpg::carouse(row.arg, dice);
        snprintf(b, sizeof(b), "%s (%d GP):  D8 %d%+d = %d", e.name, e.costGp, o.d8, e.bonus, o.total);
        serviceSay(b, kPlain);
        serviceSay(o.text, kGold);
        if (o.lossPct > 0) {
            const int lost = c.purseSp() * o.lossPct / 100;
            c.pay(lost);
            snprintf(b, sizeof(b), "%d%% OF YOUR WEALTH IS GONE: %s", o.lossPct, coin(lost).c_str());
            serviceSay(b, kBad);
        }
        int more = 0;
        if (o.stocksDays > 0) { more = o.stocksDays; snprintf(b, sizeof(b), "%d DAY%s IN THE STOCKS", more, more == 1 ? "" : "S"); serviceSay(b, kBad); }
        if (o.luck > 0) { magic.luck = std::min(3, magic.luck + o.luck); }
        if (o.treasureFrom > 0) {
            bool got = true;
            if (o.mustEscape) got = heroSaves(rpg::DEX, rpg::kEscapeDC);
            if (got) {
                rpg::Treasure t = rpg::rollTreasure(std::max(c.level, 4), dice, o.treasureFrom);
                t.xp = 0;                        // the night's experience is counted below
                if (c.canCarry(t)) c.collect(t, dice); else c.gold += t.gp;
                snprintf(b, sizeof(b), o.mustEscape ? "YOU GET AWAY WITH IT: %s (%d GP)" : "YOU COME AWAY WITH %s (%d GP)", t.name.c_str(), t.gp);
                serviceSay(b, kGood);
            } else serviceSay("YOU ARE CAUGHT, AND THE HEIRLOOM GOES BACK WHERE IT CAME FROM", kBad);
        }
        if (o.gain[0] && !o.treasureFrom) { snprintf(b, sizeof(b), "GAINED: %s, AND %d EXPERIENCE", o.gain, o.xp); serviceSay(b, o.luck ? kLuck : kGood); }
        else { snprintf(b, sizeof(b), "GAINED: %d EXPERIENCE", o.xp); serviceSay(b, kGood); }
        days(e.days + more);
        player.hp = defs[AK_PLAYER].maxHp;       // days under a roof
        gainXp(o.xp);
        c.pack.arrange(c.slotsMax());
        break; }
    case A_HEAL: {
        c.gold -= rpg::kHealGp;
        audio::play(audio::A_TEMPLE);
        player.hp = defs[AK_PLAYER].maxHp;
        if (partyOn) healParty("THE PRIEST'S BLESSING", 999, "", true);
        burst(player.pos + vec3(0, 1.0f, 0), 40, vec3(1.0f, 0.95f, 0.6f), 2.f, 5.f, 0.03f, 1.f);
        serviceSay("THE PRIEST LAYS ON HANDS: EVERY WOUND IS CLOSED", kGood);
        break; }
    case A_CLEANSE: {
        c.gold -= rpg::kCleanseGp;
        audio::play(audio::A_TEMPLE);
        ail = Ailments();
        c.recover();
        applySheet();
        serviceSay("YOU ARE CLEANSED: NOTHING AILS YOU NOW", kGood);
        break; }
    case A_ARMOR: {
        const rpg::ArmorOffer& o = rpg::armorOffer(row.arg);
        const int body = rpg::bodyArmor(c.pack, c.cls);
        int cost = o.costGp;
        if (o.item != rpg::IT_SHIELD && body >= 0) {
            for (int j = 0; j < rpg::kArmorOffers; ++j) if (rpg::armorOffer(j).item == body) cost -= rpg::armorOffer(j).costGp * rpg::kTradePct / 100;
            cost = std::max(cost, 0);
            c.pack.remove(body, 1);              // the smith takes the old armor in part payment
        }
        if (!c.pack.fits(o.item, 1, c.coins(), c.score[rpg::STR])) {
            if (o.item != rpg::IT_SHIELD && body >= 0) c.pack.add(body, 1);
            c.pack.arrange(c.slotsMax());
            serviceSay("NO GEAR SLOT FREE FOR IT", kBad); audio::play(audio::A_REFUSED); return;
        }
        c.gold -= cost;
        audio::play(audio::A_SMITH);
        c.pack.add(o.item, 1);
        c.pack.arrange(c.slotsMax());
        snprintf(b, sizeof(b), "BOUGHT: %s FOR %d GP.  ARMOR CLASS %d", rpg::item(o.item).name, cost, c.armorClass());
        serviceSay(b, kGood);
        break; }
    case A_ARROWS: {
        c.pay(10); c.pack.add(rpg::IT_ARROWS, 20); c.pack.arrange(c.slotsMax());
        audio::play(audio::A_SMITH);
        serviceSay("BOUGHT: ARROWS (20) FOR 1 GP", kGood);
        break; }
    case A_LESSON: {
        const int i = std::clamp(row.arg, 0, (int)rpg::LESSON_COUNT - 1);
        c.gold -= rpg::kLessonGp;
        audio::play(audio::A_LESSON);
        const int dc = rpg::lessonDC(c.lessonFails[i]), mod = c.mod(rpg::INT);
        int d = dice.die(20);
        if (d + mod < dc && magic.luck > 0) { --magic.luck; d = dice.die(20); serviceSay("LUCK: THE ROLL IS MADE AGAIN", kLuck); }
        const bool ok = d + mod >= dc;
        snprintf(b, sizeof(b), "A DAY OF %s:  INT CHECK  D20 %d%+d = %d VS %d", rpg::lesson(i).name, d, mod, d + mod, dc);
        serviceSay(b, kPlain);
        if (ok) { c.lessons |= 1u << i; snprintf(b, sizeof(b), "LEARNED: %s", rpg::lesson(i).text); serviceSay(b, kGood); }
        else {
            c.lessonFails[i] = std::min(c.lessonFails[i] + 1, 3);
            snprintf(b, sizeof(b), "IT WILL NOT STICK YET. THE NEXT TRY IS EASIER: INT CHECK %d", rpg::lessonDC(c.lessonFails[i]));
            serviceSay(b, kBad);
        }
        days(1);
        break; }
    default: break;
    }
    saveHeroes();
}

void Game::updateService() {
    const std::vector<SvcRow> rows = serviceRows();
    int fbW = 1, fbH = 1, winW = 1, winH = 1;
    glfwGetFramebufferSize(window, &fbW, &fbH);
    glfwGetWindowSize(window, &winW, &winH);
    const Lay L = layout(fbW, fbH);
    double mx = 0, my = 0;
    glfwGetCursorPos(window, &mx, &my);
    const vec2 m((float)mx * fbW / std::max(winW, 1), (float)my * fbH / std::max(winH, 1));
    const bool down = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS, rdown = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    svc.mouse = m;
    ++svc.frame;
    const int n = (int)rows.size();
    int over = -1;
    for (int i = 0; i < n; ++i) if (m.x >= L.x0 + 10 * L.u && m.x < L.x0 + L.W - 10 * L.u && m.y >= L.rowY(i) && m.y < L.rowY(i) + 22 * L.u) over = i;
    if (over >= 0 && m != svc.mouseWas) svc.row = over;
    svc.mouseWas = m;
    if (n > 0) {
        if (keyPressed(GLFW_KEY_UP) || keyPressed(GLFW_KEY_W)) svc.row = (svc.row + n - 1) % n;
        if (keyPressed(GLFW_KEY_DOWN) || keyPressed(GLFW_KEY_S)) svc.row = (svc.row + 1) % n;
        svc.row = std::clamp(svc.row, 0, n - 1);
        int pick = -1;
        for (int k = 0; k < n && k < 9; ++k) if (keyPressed(GLFW_KEY_1 + k)) pick = k;
        if (keyPressed(GLFW_KEY_ENTER) || keyPressed(GLFW_KEY_KP_ENTER) || keyPressed(GLFW_KEY_E)) pick = svc.row;
        if (svc.frame > 4 && ((down && !prevLmb) || (rdown && !prevRmb)) && over >= 0) pick = over;
        if (pick >= 0) { svc.row = pick; serviceAct(rows[(size_t)pick]); }
    }
    prevLmb = down; prevRmb = rdown;
}

void Game::drawService(int fbW, int fbH, float) {
    if (!packOpen || choosing || !svc.keeper) return;
    const rpg::Sheet& c = sheet();
    const KeeperInfo& K = kKeepers[svc.keeper];
    const Lay L = layout(fbW, fbH);
    const float u = L.u, x0 = L.x0, y0 = L.y0, W = L.W, H = L.H;
    const vec4 gold(1, 0.85f, 0.4f, 1), white(1, 1, 1, 0.95f), dim(0.72f, 0.78f, 0.85f, 0.95f), grey(0.5f, 0.52f, 0.55f, 0.95f);
    char buf[200];
    r->hudRect(x0 - 2 * u, y0 - 2 * u, W + 4 * u, H + 4 * u, vec4(0.75f, 0.6f, 0.3f, 0.9f));
    r->hudRect(x0, y0, W, H, vec4(0.05f, 0.045f, 0.04f, 0.93f));
    auto text = [&](float x, float y, const std::string& t, vec4 col, float k = 1.f) { r->hudText(x0 + x * u, y0 + y * u, u * k, t, col); };
    text(14, 12, K.place, gold, 2.f);
    text(W / u - 14 - 10 * 6, 14, "ESC CLOSES", dim);
    text(14, 34, std::string(K.who) + ":  " + K.greeting, dim);
    if (c.silver) snprintf(buf, sizeof(buf), "PURSE  %d GP %d SP", c.gold, c.silver); else snprintf(buf, sizeof(buf), "PURSE  %d GP", c.gold);
    text(14, 52, buf, gold, 1.2f);
    snprintf(buf, sizeof(buf), "LEVEL %d   XP %d/%d   ARMOR CLASS %d%s", c.level, c.xp, c.xpToNext(), heroArmor(), magic.luck > 0 ? (std::string("   LUCK ") + std::to_string(magic.luck)).c_str() : "");
    text(W / u - 14 - (float)strlen(buf) * 6, 54, buf, dim);
    const std::vector<SvcRow> rows = serviceRows();
    for (int i = 0; i < (int)rows.size(); ++i) {
        const SvcRow& row = rows[(size_t)i];
        const float y = L.rowY(i);
        const bool sel = i == svc.row;
        r->hudRect(x0 + 10 * u, y, W - 20 * u, 22 * u, sel ? vec4(1.0f, 0.85f, 0.4f, 1) : vec4(0.42f, 0.34f, 0.18f, 0.95f));
        r->hudRect(x0 + 11 * u, y + u, W - 22 * u, 20 * u, sel ? vec4(0.17f, 0.145f, 0.105f, 1) : vec4(0.115f, 0.10f, 0.08f, 1));
        snprintf(buf, sizeof(buf), "%d", i + 1);
        r->hudText(x0 + 16 * u, y + 4 * u, u, buf, row.can ? gold : grey);
        r->hudText(x0 + 30 * u, y + 3 * u, u, row.label, row.can ? white : grey);
        r->hudText(x0 + 30 * u, y + 13 * u, u * 0.8f, row.note, row.can ? dim : grey);
        r->hudText(x0 + W - 16 * u - Renderer::textWidth(row.price, u), y + 3 * u, u, row.price, row.can ? gold : grey);
    }
    float ly = y0 + H - 16 * u - (float)svc.log.size() * 11 * u;
    for (auto& l : svc.log) { r->hudText(x0 + 14 * u, ly, u * 0.9f, l.text, vec4(l.color, 1)); ly += 11 * u; }
    text(14, H / u - 12, "CLICK OR THE NUMBER TO CHOOSE.  UP / DOWN AND ENTER WORK TOO.", grey, 0.8f);
}
