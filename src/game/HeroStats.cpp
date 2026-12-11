// The game's side of the character statistics: which sheet the player wears, how its numbers
// reach the Actor, the rolls behind every blow, experience for kills, and the character sheet.
// The rules themselves are in Stats.cpp.
#include "game/Game.h"
#include "game/Bestiary.h"
#include "render/VoxelModel.h"
#include "world/Materials.h"
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace glm;
using namespace Mat;

static const char* kSaveFile = "heroes.sav";

void Game::initStats() {
    // Unattended runs (benchmark, bot, screenshots, tests) use the same four characters every time
    // and leave the saved ones alone.
    bool scripted = opt.benchmark || opt.bot || opt.chop || opt.gallery || !opt.screenshot.empty() || opt.level > 0;
    keepHeroes = !scripted;
    dice.s = opt.seed * 2654435761u + 77u;
    if (keepHeroes) dice.s ^= (uint32_t)std::chrono::steady_clock::now().time_since_epoch().count();
    if (dice.s == 0) dice.s = 1;
    bool loaded = keepHeroes && !opt.newHeroes && party.load(kSaveFile);
    if (!loaded) party.create(dice);
    if (opt.level > 1)
        for (auto& s : party.sheet) {
            s.create(s.cls, dice, std::min(opt.level, rpg::kMaxStart));
            while (s.level < std::min(opt.level, rpg::kMaxLevel)) s.addXp(s.xpToNext() - s.xp, dice);
            if (opt.bot || opt.benchmark) s.chooseForMe();
        }
    if (opt.bot || opt.benchmark) for (auto& s : party.sheet) s.chooseForMe();
    for (auto& s : party.sheet)
        printf("[hero] %-7s level %d  STR %d DEX %d CON %d INT %d WIS %d CHA %d  HP %d AC %d%s\n", rpg::className(s.cls), s.level,
               s.score[0], s.score[1], s.score[2], s.score[3], s.score[4], s.score[5], s.maxHp, s.armorClass(), loaded ? "  (saved)" : "");
    sheetOpen = opt.sheet;
    if (getenv("VX_LOOT"))       // test hook: a pouch on the path in front of the spawn point
        loot.push_back({ info->spawn + vec3(std::sin(0.6f), 0, std::cos(0.6f)) * 2.2f, rpg::rollTreasure(1, dice), 0.f });
    // Creatures take their hit points from the rules too.
    for (int k = AK_GOBLIN; k < (int)defs.size(); ++k) defs[k].maxHp = rpg::foe(k).hp * rpg::kHpScale;
    {   // what a slain creature leaves behind: a tied leather pouch spilling coins
        VoxelModel m(9, 9, 9, vec3(4.5f, 0, 4.5f));
        m.ellipsoid(vec3(4.5f, 3.2f, 4.5f), vec3(4.2f, 3.4f, 4.2f), Leather);
        m.box(3, 6, 3, 5, 6, 5, LeatherDark); m.box(3, 7, 3, 5, 8, 5, Gold); m.set(4, 8, 4, 0);
        m.set(0, 0, 4, Gold); m.set(8, 0, 2, Gold); m.set(6, 0, 8, Gold); m.set(1, 0, 7, GoldDark);
        lootMesh = r->addMesh(m.mesh());
    }
    if (!loaded) saveHeroes();
}

void Game::saveHeroes() {
    if (keepHeroes && !party.save(kSaveFile)) printf("[hero] could not write %s\n", kSaveFile);
}

void Game::applySheet() {
    static const float cd[HERO_COUNT] = { 2.5f, 1.6f, 4.f, 8.f };
    defs[AK_PLAYER] = heroDefs[hero];
    defs[AK_PLAYER].maxHp = sheet().maxHp * rpg::kHpScale;
    defs[AK_PLAYER].speed = heroDefs[hero].speed * sheet().speedScale();
    fireCooldownMax = cd[hero] * sheet().cooldownScale();
    buildBar();
}

// The hero's blow or arrow has reached a foe: d20 + bonuses against its armor class, then the weapon's damage dice.
// False on a miss. Every roll goes to the dice log.
bool Game::heroStrikes(Actor& e, rpg::Action act, bool backstab, vec3 from, float knock) {
    if (!e.alive) return false;
    static const char* weaponName[HERO_COUNT] = { "SWORD", "STAFF", "DAGGER", "HAMMER" };
    const rpg::Foe& f = rpg::foe(e.kind);
    const rpg::Creature* c = rpg::creatureOf(e.kind);
    rpg::Boon boon;
    const bool blessed = act == rpg::ACT_MELEE && magic.holyT > 0;
    if (blessed) { boon.attack += magic.holyBonus; boon.damage += magic.holyBonus; }
    if (act == rpg::ACT_MELEE && magic.cleanseT > 0) boon.dieSides = f.undead ? 6 : 4;
    if (inDark) boon.edge -= 1;                         // a blow struck blind: the worse of two dice
    rpg::Roll roll = sheet().strike(act, backstab, f.armor, dice, boon);
    if (roll.miss && magic.luck > 0) { --magic.luck; roll = sheet().strike(act, backstab, f.armor, dice, boon); rollNote("LUCK: THE ROLL IS MADE AGAIN", vec3(0.75f, 0.7f, 1.0f)); }
    if (magic.hiddenT > 0) magic.hiddenT = 0.01f;       // the blow gives the thief away
    char b[160];
    const char* name = act == rpg::ACT_BOW ? "ARROW" : weaponName[hero];
    if (roll.miss) snprintf(b, sizeof(b), "%s  D20 %d%+d = %d VS AC %d  MISS", name, roll.d20, roll.total - roll.d20, roll.total, roll.need);
    else snprintf(b, sizeof(b), "%s  D20 %d%+d = %d VS AC %d  %s  %s = %d", name, roll.d20, roll.total - roll.d20, roll.total, roll.need,
                  roll.crit ? "CRITICAL" : (backstab ? "BACKSTAB" : "HIT"), roll.dice, roll.hp);
    rollNote(b, roll.miss ? vec3(0.62f, 0.64f, 0.7f) : vec3(1.0f, 0.9f, 0.6f));
    if (ail.weakT > 0) roll.damage *= 0.5f;             // a drained arm strikes feebly
    if (c) {
        if ((c->traits & rpg::TR_HALF_MUNDANE) && !blessed) roll.damage *= 0.5f;     // plain steel bites it poorly; a blessed weapon counts as magic
        if (c->touch == rpg::T_BARB && act == rpg::ACT_MELEE && !roll.miss && !heroSaves(rpg::DEX, c->touchDC)) damageActor(player, dice.die(4) * rpg::kHpScale, e.pos, 1.f);   // its barbs tear the hand that strikes it
    }
    vec3 at = e.pos + vec3(0, defs[e.kind].height * 0.65f, 0);
    if (roll.miss) {                                   // it saw the blow coming all the same
        e.aware = true;
        burst(at, 6, vec3(0.7f, 0.7f, 0.75f), 2.5f, 1.5f, 0.02f, 0.3f);
        return false;
    }
    if (roll.crit) {
        message = "CRITICAL HIT!"; messageT = 1.0f;
        burst(at, 22, vec3(1.0f, 0.9f, 0.5f), 5.f, 6.f, 0.03f, 0.45f);
    }
    if (boon.dieSides) e.burnT = rpg::kRound;
    damageActor(e, roll.damage, from, knock);
    return true;
}

// A creature's attack has reached the hero: its d20 against the hero's armor class, then its damage dice. 0 = a miss.
float Game::defendRoll(int foeKind) {
    const char* name = defs[foeKind].name;
    char b[160];
    vec3 at = player.pos + vec3(0, 1.2f, 0);
    if (magic.images > 0) {                             // the blow lands on a double, which bursts
        if (--magic.images == 0) magic.imagesT = 0;
        snprintf(b, sizeof(b), "%s STRIKES A MIRROR IMAGE (%d LEFT)", name, magic.images);
        rollNote(b, vec3(0.6f, 0.8f, 1.0f));
        burst(at, 24, vec3(0.7f, 0.8f, 1.0f), 3.f, 4.f, 0.025f, 0.5f);
        return 0;
    }
    rpg::Roll roll = rpg::foeAttack(foeKind, heroArmor(), dice, foeWhich, foeExtra, magic.glowT > 0 ? 1 : 0);
    if (roll.miss) {
        snprintf(b, sizeof(b), "%s  D20 %d%+d = %d VS AC %d  MISS", name, roll.d20, roll.total - roll.d20, roll.total, roll.need);
        burst(at, 8, vec3(0.8f, 0.8f, 0.85f), 3.f, 3.f, 0.018f, 0.25f);      // turned by the armor, or dodged
    } else snprintf(b, sizeof(b), "%s  D20 %d%+d = %d VS AC %d  %s  %s = %d", name, roll.d20, roll.total - roll.d20, roll.total, roll.need, roll.crit ? "CRITICAL" : "HIT", roll.dice, roll.hp);
    rollNote(b, roll.miss ? vec3(0.6f, 0.8f, 1.0f) : vec3(1.0f, 0.5f, 0.42f));
    return roll.damage;
}

// What the rules give a creature between blows.
void Game::foeUpkeep(Actor& a, float dt) {
    if (!a.alive) return;
    a.burnT = std::max(0.f, a.burnT - dt);
    if (a.fleeT > 0) { a.fleeT -= dt; a.attackT = -1; a.draw = 0; a.cooldown = std::max(a.cooldown, 0.3f); }
    const rpg::Foe& f = rpg::foe(a.kind);
    if (f.regenDice > 0 && a.hp < defs[a.kind].maxHp) {        // wounds close every round unless fire has seared them
        a.regenT += dt;
        if (a.regenT >= rpg::kRound) {
            a.regenT = 0;
            if (a.burnT <= 0) {
                a.hp = std::min(defs[a.kind].maxHp, a.hp + dice.dice(f.regenDice, 6) * rpg::kHpScale);
                burst(a.pos + vec3(0, defs[a.kind].height * 0.6f, 0), 10, vec3(0.3f, 0.8f, 0.3f), 1.5f, 1.5f, 0.025f, 0.7f);
            }
        }
    } else a.regenT = 0;
}

// The prayer rebukes the undead nearby: each rolls d20 + Charisma against the prayer's own roll.
// One that fails by 10 or more and is no higher in level than the priest crumbles; one that just
// fails runs for five rounds.
void Game::turnUndead(int prayerTotal) {
    char b[128];
    int seen = 0;
    for (auto& e : enemies) {
        const rpg::Foe& f = rpg::foe(e.kind);
        if (!e.alive || !f.undead || distance(e.pos, player.pos) > rpg::kNear) continue;
        ++seen;
        int d = dice.die(20), check = d + f.mod[rpg::CHA];
        bool destroyed = prayerTotal - check >= 10 && f.level <= sheet().level;
        snprintf(b, sizeof(b), "%s  D20 %d%+d = %d VS %d  %s", defs[e.kind].name, d, f.mod[rpg::CHA], check, prayerTotal, check >= prayerTotal ? "STANDS" : (destroyed ? "CRUMBLES" : "FLEES"));
        rollNote(b, check >= prayerTotal ? vec3(0.62f, 0.64f, 0.7f) : vec3(1.0f, 0.9f, 0.6f));
        if (check >= prayerTotal) continue;
        vec3 at = e.pos + vec3(0, defs[e.kind].height * 0.6f, 0);
        burst(at, 16, vec3(1.0f, 0.95f, 0.7f), 3.f, 6.f, 0.025f, 0.6f);
        if (destroyed) damageActor(e, e.hp + 1.f, player.pos, 6.f);
        else { e.fleeT = 5 * rpg::kRound; e.aware = true; }
    }
    if (!seen) rollNote("NO UNDEAD NEAR YOU", vec3(0.62f, 0.64f, 0.7f));
}

void Game::dropTreasure(const Actor& a) {
    const rpg::Foe& f = rpg::foe(a.kind);
    if (a.noTreasure) return;                    // half of all random encounters carry nothing
    if (dice.die(100) > f.treasureChance) return;
    vec3 at = a.pos;
    RayHit h = world->raycast(at + vec3(0, 0.6f, 0), vec3(0, -1, 0), 30.f, true);
    if (h.hit) at = h.pos;
    loot.push_back({ at, rpg::rollTreasure(f.level, dice), time });
}

void Game::drawLoot() {
    for (auto& l : loot) {
        float age = time - l.born;
        mat4 m = translate(mat4(1), l.pos + vec3(0, 0.03f + 0.05f * std::sin(age * 3.f) + 0.05f, 0)) * rotate(mat4(1), age * 1.5f, vec3(0, 1, 0)) * scale(mat4(1), vec3(1.6f));
        r->drawMesh(lootMesh, m);
    }
}

void Game::updateSheet() {
    if (choosing || opt.gallery) { sheetOpen = false; return; }
    // Treasure is claimed by walking up to it, and treasure is what experience comes from.
    for (size_t i = 0; i < loot.size();) {
        Loot& l = loot[i];
        float age = time - l.born;
        vec3 d = l.pos - player.pos;
        if (player.alive && age > 0.6f && length(vec2(d.x, d.z)) < 1.3f && std::fabs(d.y) < 2.2f && !sheet().canCarry(l.what)) {
            if (messageT <= 0) { message = "NO GEAR SLOT FREE FOR THE " + l.what.name + "  (B: BACKPACK)"; messageT = 2.f; }
            ++i; continue;
        }
        if (player.alive && age > 0.6f && length(vec2(d.x, d.z)) < 1.3f && std::fabs(d.y) < 2.2f) {
            int was = sheet().maxHp;
            int gained = sheet().collect(l.what, dice);
            char b[160];
            if (gained > 0) {
                if (opt.bot || opt.benchmark) sheet().chooseForMe();
                applySheet();
                player.hp = std::min(defs[AK_PLAYER].maxHp, player.hp + (sheet().maxHp - was) * rpg::kHpScale);
                snprintf(b, sizeof(b), sheet().pending.empty() ? "LEVEL %d!" : "LEVEL %d!  PRESS P TO CHOOSE A TALENT", sheet().level);
                messageT = 4;
                burst(player.pos + vec3(0, 1.0f, 0), 70, vec3(1.0f, 0.85f, 0.35f), 3.f, 7.f, 0.03f, 1.3f);
                flashes.push_back({ player.pos + vec3(0, 1.4f, 0), 10.f, vec3(8, 6.5f, 3) });
                printf("[hero] %s reaches level %d (HP %d, AC %d)\n", rpg::className(sheet().cls), sheet().level, sheet().maxHp, sheet().armorClass());
            } else {
                if (l.what.xp > 0) snprintf(b, sizeof(b), "%s  (%d GP)  +%d XP", l.what.name.c_str(), l.what.gp, l.what.xp);
                else snprintf(b, sizeof(b), "%s  (%d GP)", l.what.name.c_str(), l.what.gp);
                messageT = 2.5f;
            }
            message = b;
            burst(l.pos + vec3(0, 0.2f, 0), 16, vec3(1.0f, 0.8f, 0.25f), 2.5f, 5.f, 0.02f, 0.5f);
            if (opt.bot) printf("[hero] found %s (%d gp, %d xp)\n", l.what.name.c_str(), l.what.gp, l.what.xp);
            saveHeroes();
            loot.erase(loot.begin() + i);
            continue;
        }
        if (age > 600.f) { loot.erase(loot.begin() + i); continue; }
        if (!sheetOpen && frand() < 0.06f && particles.size() < 3500)      // a glint, so it can be found in the grass
            particles.push_back({ l.pos + vec3(frand(-0.12f, 0.12f), 0.15f, frand(-0.12f, 0.12f)), vec3(0, frand(0.5f, 1.1f), 0), vec3(1.0f, 0.8f, 0.3f), 0.7f, 0.7f, 0.02f, 5.f, 0.f });
        ++i;
    }
    if (!packOpen && keyPressed(GLFW_KEY_P)) { sheetOpen = !sheetOpen; prevLmb = true; }
    if (!sheetOpen || sheet().pending.empty()) return;
    int n = (int)sheet().pending.front().options.size();
    for (int k = 0; k < n && k < 9; ++k)
        if (keyPressed(GLFW_KEY_1 + k)) {
            int was = sheet().maxHp;
            sheet().choose(k);
            sheet().learnDue();
            applySheet();
            player.hp = clamp(player.hp + (sheet().maxHp - was) * rpg::kHpScale, 1.f, defs[AK_PLAYER].maxHp);
            saveHeroes();
            break;
        }
}

static std::string signedNum(int v) { char b[16]; snprintf(b, sizeof(b), "%+d", v); return b; }

void Game::drawHeroLine(int fbW, int fbH, float s) {
    const rpg::Sheet& c = sheet();
    char buf[200];
    int n = snprintf(buf, sizeof(buf), "LEVEL %d %s   ", c.level, rpg::className(c.cls));
    for (int a = 0; a < rpg::ABILITY_COUNT; ++a) n += snprintf(buf + n, sizeof(buf) - n, "%s %d  ", rpg::abilityName(a), c.score[a]);
    snprintf(buf + n, sizeof(buf) - n, " HP %d  AC %d%s", c.maxHp, c.armorClass(), c.untouched() ? "    R ROLLS AGAIN" : "");
    float ts = s * 1.6f, w = Renderer::textWidth(buf, ts), x = fbW * 0.5f - w / 2, y = fbH * 0.19f;
    r->hudRect(x - 6 * s, y - 4 * s, w + 12 * s, 7 * ts + 8 * s, vec4(0, 0, 0, 0.55f));
    r->hudText(x, y, ts, buf, vec4(0.85f, 0.95f, 1, 1));
    // the level to set out at, and what it brings
    y += 7 * ts + 14 * s;
    if (c.untouched()) {
        snprintf(buf, sizeof(buf), "STARTING LEVEL  %s %d %s   UP / DOWN CHANGES IT", c.startLevel > 1 ? "<" : " ", c.startLevel, c.startLevel < rpg::kMaxStart ? ">" : " ");
        float ts2 = s * 2.f; w = Renderer::textWidth(buf, ts2); x = fbW * 0.5f - w / 2;
        r->hudRect(x - 6 * s, y - 4 * s, w + 12 * s, 7 * ts2 + 8 * s, vec4(0, 0, 0, 0.55f));
        r->hudText(x, y, ts2, buf, vec4(1, 0.85f, 0.4f, 1));
        y += 7 * ts2 + 12 * s;
        int spells = 0;
        const int picks = (int)c.pending.size();
        for (int sp = 0; sp < rpg::SPELL_COUNT; ++sp) if (c.knows(sp)) ++spells;
        n = snprintf(buf, sizeof(buf), "%d TALENT%s", (int)c.talents.size(), c.talents.size() == 1 ? "" : "S");
        if (c.caster()) n += snprintf(buf + n, sizeof(buf) - n, "   %d SPELLS", spells);
        if (picks) n += snprintf(buf + n, sizeof(buf) - n, "   %d CHOICE%s ON THE SHEET (P, ONCE YOU HAVE SET OUT)", picks, picks == 1 ? " WAITS" : "S WAIT");
    } else if (newAskT > 0) snprintf(buf, sizeof(buf), "PRESS N AGAIN TO GIVE UP THIS HERO AND BEGIN A NEW ONE AT LEVEL %d", startPick);
    else snprintf(buf, sizeof(buf), "A HERO WITH A PAST: LEVEL %d, %d EXPERIENCE.   N BEGINS A NEW ONE AT LEVEL %d  (UP / DOWN)", c.level, c.xp, startPick);
    ts = s * 1.4f; w = Renderer::textWidth(buf, ts); x = fbW * 0.5f - w / 2;
    r->hudRect(x - 6 * s, y - 4 * s, w + 12 * s, 7 * ts + 8 * s, vec4(0, 0, 0, 0.55f));
    r->hudText(x, y, ts, buf, vec4(0.85f, 0.95f, 1, 1));
}

void Game::drawSheet(int fbW, int fbH, float s) {
    if (!sheetOpen || choosing) return;
    const rpg::Sheet& c = sheet();
    const float u = std::min(s * 1.5f, fbH / 380.f);     // one text pixel
    const float W = 500 * u, H = 356 * u, x0 = std::floor((fbW - W) / 2), y0 = std::floor((fbH - H) / 2);
    const vec4 gold(1, 0.85f, 0.4f, 1), white(1, 1, 1, 0.95f), dim(0.72f, 0.78f, 0.85f, 0.95f), green(0.6f, 1, 0.6f, 1);
    char buf[200];
    r->hudRect(x0 - 2 * u, y0 - 2 * u, W + 4 * u, H + 4 * u, vec4(0.75f, 0.6f, 0.3f, 0.9f));
    r->hudRect(x0, y0, W, H, vec4(0.05f, 0.045f, 0.04f, 0.93f));
    auto text = [&](float x, float y, const std::string& t, vec4 col, float k = 1.f) { r->hudText(x0 + x * u, y0 + y * u, u * k, t, col); };

    if (std::string(defs[AK_PLAYER].name) == rpg::className(c.cls)) snprintf(buf, sizeof(buf), "%s   LEVEL %d", defs[AK_PLAYER].name, c.level);
    else snprintf(buf, sizeof(buf), "%s   LEVEL %d %s", defs[AK_PLAYER].name, c.level, rpg::className(c.cls));
    text(14, 12, buf, gold, 2.f);
    text(W / u - 14 - 8 * 6, 14, "P CLOSES", dim);
    // experience
    float bx = 14, bw = 472, by = 36;
    r->hudRect(x0 + bx * u, y0 + by * u, bw * u, 9 * u, vec4(0, 0, 0, 0.7f));
    if (c.level >= rpg::kMaxLevel) { r->hudRect(x0 + bx * u, y0 + by * u, bw * u, 9 * u, vec4(0.75f, 0.6f, 0.15f, 0.95f)); snprintf(buf, sizeof(buf), "THE HIGHEST LEVEL"); }
    else {
        r->hudRect(x0 + bx * u, y0 + by * u, bw * u * c.xp / (float)c.xpToNext(), 9 * u, vec4(0.75f, 0.6f, 0.15f, 0.95f));
        snprintf(buf, sizeof(buf), "EXPERIENCE %d / %d", c.xp, c.xpToNext());
    }
    text(bx + 3, by + 1, buf, white);

    // abilities
    static const char* use[rpg::ABILITY_COUNT] = { "MELEE ATTACK ROLLS", "BOW ATTACK ROLLS, ARMOR", "HIT POINTS", "WIZARD SPELLS", "PRIEST SPELLS", "NO USE IN A FIGHT YET" };
    float y = 56;
    text(14, y, "ABILITIES", gold);
    for (int a = 0; a < rpg::ABILITY_COUNT; ++a) {
        float ry = y + 13 + a * 12;
        text(14, ry, rpg::abilityName(a), white, 1.2f);
        snprintf(buf, sizeof(buf), "%2d", c.score[a]);
        text(44, ry, buf, white, 1.2f);
        text(66, ry, signedNum(c.mod(a)), c.mod(a) > 0 ? green : (c.mod(a) < 0 ? vec4(1, 0.55f, 0.45f, 1) : dim), 1.2f);
        text(92, ry + 1, use[a], dim);
    }

    // combat
    float cx = 262;
    text(cx, y, "IN A FIGHT", gold);
    float ry = y + 13;
    auto line = [&](const std::string& t, vec4 col = vec4(1, 1, 1, 0.95f)) { text(cx, ry, t, col); ry += 11; };
    snprintf(buf, sizeof(buf), "HIT POINTS %d / %d   (D%d A LEVEL)", (int)std::max(0.f, std::ceil(player.hp / rpg::kHpScale)), c.maxHp, c.hitDie());
    line(buf);
    snprintf(buf, sizeof(buf), "ARMOR CLASS %d   %s", heroArmor(), c.armorText());
    line(buf);
    auto weapon = [&](const char* name, rpg::Action a, bool backstab = false) {
        snprintf(buf, sizeof(buf), "%s  %s TO HIT  %s", name, signedNum(c.attackMod(a)).c_str(), c.damageText(a, backstab).c_str());
        line(buf);
    };
    auto spells = [&]() {          // the spells known with their keys on the hot bar, three to a row
        snprintf(buf, sizeof(buf), "CAST  D20 %s VS 10 + TIER   FAIL: LOST %d S", signedNum(c.attackMod(rpg::ACT_BLAST)).c_str(), (int)rpg::kRest);
        line(buf, dim);
        int n = 0;
        for (int k = 0; k < (int)bar.size(); ++k) {
            if (bar[k].spell < 0) continue;
            const rpg::SpellInfo& in = rpg::spell(bar[k].spell);
            snprintf(buf, sizeof(buf), "%d %s", (k + 1) % 10, in.name);
            text(cx + (n % 3) * 79, ry + (n / 3) * 9, buf, (c.sure >> bar[k].spell & 1) || in.advantage ? green : white, 0.85f);
            ++n;
        }
        ry += ((n + 2) / 3) * 9 + 1;
    };
    switch (c.cls) {
    case rpg::FIGHTER:
        weapon("SWORD", rpg::ACT_MELEE); weapon("BOW", rpg::ACT_BOW);
        line("1 OIL FLASK  1D4 A ROUND FOR 4 ROUNDS, NO ROLL");
        snprintf(buf, sizeof(buf), "WEAPON MASTERY: SWORD %s TO HIT AND DAMAGE", signedNum(c.mastery + c.level / 2).c_str()); line(buf, dim);
        line("GRIT: STRENGTH CHECKS TAKE THE BEST OF 2", dim);
        break;
    case rpg::WIZARD:
        weapon("STAFF", rpg::ACT_MELEE);
        spells();
        break;
    case rpg::THIEF:
        weapon("DAGGERS", rpg::ACT_MELEE); weapon("BACKSTAB", rpg::ACT_MELEE, true); weapon("BOW", rpg::ACT_BOW);
        line("BACKSTAB: A FOE THAT HAS NOT SEEN YOU", dim);
        snprintf(buf, sizeof(buf), "2 HIDE  DEX %s BEST OF 2 VS 12 (15 IF WATCHED)", signedNum(c.mod(rpg::DEX)).c_str()); line(buf, dim);
        break;
    default:
        weapon("HAMMER", rpg::ACT_MELEE);
        spells();
        line("RAISED SHIELD STOPS MOST OF A BLOW", dim);
        break;
    }
    if (c.fleet) { snprintf(buf, sizeof(buf), "%d%% FASTER ON FOOT", c.fleet); line(buf, dim); }
    if (c.quickCast) { snprintf(buf, sizeof(buf), "SPELLS READY %d%% SOONER", c.quickCast); line(buf, dim); }

    // talents
    y = 148;
    text(14, y, "TALENTS  (ONE AT LEVELS 1, 3, 5, 7, 9)", gold);
    int shown = 0, total = (int)c.talents.size(), first = std::max(0, total - 12);
    for (int i = first; i < total; ++i, ++shown) text(14 + (shown / 6) * 248, y + 13 + (shown % 6) * 11, c.talents[i], white);
    if (total == 0) text(14, y + 13, "NONE YET", dim);

    // treasure
    y = 232;
    snprintf(buf, sizeof(buf), "TREASURE  PURSE %d GP, CARRIED TREASURES WORTH %d GP  (B: BACKPACK)", c.gold, c.pack.valuablesGp());
    text(14, y, buf, gold);
    for (int i = 0; i < (int)c.finds.size() && i < 6; ++i) text(14 + (i / 3) * 248, y + 13 + (i % 3) * 11, c.finds[i], white);
    if (c.finds.empty()) text(14, y + 13, "NOTHING YET. SLAIN CREATURES SOMETIMES LEAVE A POUCH: WALK TO IT.", dim);

    // a talent waiting for a decision
    y = 288;
    if (!c.pending.empty()) {
        const rpg::Choice& ch = c.pending.front();
        r->hudRect(x0 + 8 * u, y0 + (y - 5) * u, W - 16 * u, 45 * u, vec4(0.1f, 0.2f, 0.1f, 0.9f));
        const bool isSpell = !ch.options.empty() && ch.options[0].type == rpg::FX_LEARN_SPELL;
        snprintf(buf, sizeof(buf), isSpell ? "LEVEL %d: CHOOSE A SPELL TO LEARN%s" : "CHOOSE YOUR LEVEL %d TALENT%s", ch.level, c.pending.size() > 1 ? "  (MORE TO FOLLOW)" : "");
        text(14, y, buf, green, 1.2f);
        int n = (int)ch.options.size();
        for (int i = 0; i < n; ++i) {
            snprintf(buf, sizeof(buf), "%d  %s", i + 1, rpg::effectText(ch.options[i]).c_str());
            if (n <= 3) text(14 + i * 160, y + 16, buf, white, 1.1f);
            else text(14 + (i / 3) * (n > 6 ? 162 : 240), y + 13 + (i % 3) * 9, buf, white);
        }
    } else text(14, y + 10, "TREASURE EARNS EXPERIENCE. EACH LEVEL ADDS A HIT DIE, EVERY ODD LEVEL A TALENT.", dim);

    text(14, H / u - 21, "TO HIT: D20 + BONUS MUST REACH THE TARGET'S ARMOR CLASS, OR THE BLOW MISSES.", dim);
    text(14, H / u - 11, "A 20 STRIKES DOUBLE, A 1 ALWAYS MISSES. FOES ROLL THE SAME AGAINST YOU.", dim);
}
