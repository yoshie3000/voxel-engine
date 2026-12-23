// Camping: the hero spreads a bedroll, eats a ration and sleeps eight hours while the sky turns overhead.
// Out in the open, and below ground, the night is checked for random encounters as travel is; whatever
// comes breaks the rest, and a Constitution check says whether the hero can lie down again afterwards.
// Also here: the campfire that dies when nobody stays by it, hunger, and foraging for food.
// The rules are in Travel.h (Rest) and Stats.h (hunger); docs/CAMPING.md tells them to the player.
#include "audio/Audio.h"
#include "game/Game.h"
#include "game/Input.h"
#include "game/GameUtil.h"
#include "game/TownRules.h"
#include "render/VoxelModel.h"
#include "world/Materials.h"
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace glm;
using namespace gameutil;
using namespace Mat;

namespace {
const vec3 kWarn(1.0f, 0.62f, 0.3f), kGood(0.6f, 1.0f, 0.6f);
const float kSleepSeconds = 16.f;        // how long the eight hours take to watch
const float kCampReach = 30.f;           // meters from the bedroll before a rest that was broken off is given up
const float kFireAlone = 30.f;           // seconds a campfire burns on with nobody near it
const int kForageDC = 12;
bool campLog(const Options& o) { return o.bot || getenv("VX_TRAVEL") || getenv("VX_CAMP"); }
}

void Game::initCamp() {
    {   // a bedroll: a blanket over a fleece, a rolled cloak for a pillow at the head end
        VoxelModel m(28, 5, 78, vec3(14.f, 0.f, 39.f));
        m.box(0, 0, 0, 27, 0, 77, LeatherDark);
        m.box(1, 1, 1, 26, 1, 76, Linen);
        m.box(1, 2, 18, 26, 2, 76, ClothGreen);
        m.box(1, 2, 18, 26, 2, 20, ClothGreenDark); m.box(1, 2, 46, 26, 2, 47, ClothGreenDark); m.box(1, 2, 75, 26, 2, 76, ClothGreenDark);
        m.box(4, 2, 3, 23, 4, 11, LinenDark); m.box(5, 4, 4, 22, 4, 10, Linen);
        bedMesh = r->addMesh(m.mesh());
    }
    {   // the campfire: a ring of stones, three brands laid across each other, embers between them
        VoxelModel m(23, 8, 23, vec3(11.5f, 0.f, 11.5f));
        for (int k = 0; k < 10; ++k) {
            float a = k * 0.6283f;
            int x = (int)std::round(11 + std::cos(a) * 9.f), z = (int)std::round(11 + std::sin(a) * 9.f);
            m.box(x - 1, 0, z - 1, x + 1, 1 + (k & 1), z + 1, (k % 3) ? Stone : StoneDark);
        }
        m.box(7, 0, 7, 15, 0, 15, Charcoal); m.box(9, 1, 9, 13, 1, 13, Ember);
        m.box(4, 1, 10, 18, 2, 11, TorchWood); m.box(10, 2, 4, 11, 3, 18, TorchWood);
        for (int i = 0; i < 12; ++i) m.box(5 + i, 2 + i / 3, 5 + i, 6 + i, 3 + i / 3, 6 + i, TorchWood);
        m.box(10, 3, 10, 12, 5, 12, Flame); m.set(11, 6, 11, FlameCore); m.set(11, 4, 11, FlameCore);
        logsMesh = r->addMesh(m.mesh());
    }
}

// Lie down: a new rest costs a ration; a rest that was broken off is taken up again by its bedroll.
void Game::rest(bool bed) {
    rpg::Sheet& c = sheet();
    auto say = [&](const char* t) { message = t; messageT = 3.f; };
    if (!player.alive || camp.asleep) return;
    if (combat.on) { say("NO REST IN A FIGHT"); return; }
    for (auto& e : enemies) if (e.alive && e.aware && distance(e.pos, player.pos) < 32.f) { say("NO REST WITH ENEMIES NEAR"); return; }
    const bool safe = inTown(player.pos, 0.f);
    const bool again = camp.rest.under() && distance(player.pos, camp.bed) <= rpg::kNear;
    if (!again && !bed && c.pack.count(rpg::IT_RATIONS) == 0) { say("A REST TAKES A RATION, AND YOU HAVE NONE  (G: FORAGE FOR FOOD)"); return; }
    if (!safe && !litAt(player.pos)) { say("TOO DARK TO REST: MAKE A CAMPFIRE FIRST (THREE TORCHES)"); return; }
    if (!player.onGround) { say("NO PLACE TO LIE DOWN HERE"); return; }
    char b[96];
    if (again) {
        player.pos = camp.bed; player.yaw = camp.bedYaw;
        snprintf(b, sizeof(b), "YOU LIE DOWN AGAIN: %d HOURS OF REST LEFT", (int)std::ceil(camp.rest.left));
    } else {
        if (!bed) c.pack.remove(rpg::IT_RATIONS, 1);
        c.eat();
        camp.rest.begin((float)rpg::kRestHours);
        camp.bed = player.pos; camp.bedYaw = player.yaw; camp.bedOut = true;
        if (!safe && worldWritable) {          // the grass is trodden flat where the bedroll goes
            const vec3 f = yawDir(camp.bedYaw);
            for (int k = 0; k < 6; ++k) destruction.cut(camp.bed - f * (0.82f + (k - 2.5f) * 0.36f) + vec3(0, 0.3f, 0), 19.f, CUT_PLANT);
        }
        snprintf(b, sizeof(b), bed ? "A HOT MEAL, AND A BED AT THE INN" : (safe ? "YOU EAT, AND SLEEP SAFE WITHIN THE WALLS" : "YOU EAT, SPREAD YOUR BEDROLL AND LIE DOWN"));
    }
    message = b; messageT = 3.f;
    camp.asleep = true; camp.safe = safe; camp.forced = false; camp.hpWas = player.hp;
    setPack(false);
    player.vel = vec3(0); player.attackT = -1; player.draw = 0; player.block = 0;
    endFocus();
    if (campLog(opt)) printf("[camp] %s (%s, day %d %02d:%02d, %.1f hours to sleep)\n", again ? "lies down again" : "lies down", safe ? "in town" : rpg::dangerName(hudDanger), dayNumber, (int)dayHours, (int)(std::fmod(dayHours, 1.f) * 60), camp.rest.left);
    saveHeroes();
}

// stressed: something broke the rest, and the rules ask a Constitution check for it to count for anything.
void Game::wake(bool stressed) {
    if (!camp.asleep) return;
    camp.asleep = false;
    char b[128];
    if (stressed) {
        rollNote("SOMETHING BREAKS YOUR REST", kWarn);
        if (heroSaves(rpg::CON, rpg::kRestDC, sheet().learned(rpg::LS_CAMPCRAFT))) snprintf(b, sizeof(b), "YOUR REST IS BROKEN. WHEN IT IS OVER YOU CAN LIE DOWN AGAIN: %d HOURS LEFT", (int)std::ceil(camp.rest.left));
        else { camp.rest.spoil(); camp.bedOut = false; snprintf(b, sizeof(b), "YOUR REST IS BROKEN: THE RATION IS GONE AND NOTHING IS HEALED"); }
    } else snprintf(b, sizeof(b), "YOU GET UP: %d HOURS OF REST LEFT  (Z LIES DOWN AGAIN)", (int)std::ceil(camp.rest.left));
    message = b; messageT = 4.f;
    if (campLog(opt)) printf("[camp] %s day %d %02d:%02d: %s\n", stressed ? "woken" : "gets up", dayNumber, (int)dayHours, (int)(std::fmod(dayHours, 1.f) * 60), b);
    updateSky(0);
    resetSunMaps(camPos);
    saveHeroes();
}

// The eight hours are slept: every wound and ailment is healed, lost spells come back, stat damage is mended.
void Game::finishRest() {
    rpg::Sheet& c = sheet();
    camp.asleep = false; camp.bedOut = false; camp.rest.spoil();
    c.recover();
    applySheet();
    player.hp = defs[AK_PLAYER].maxHp;
    ail = Ailments();
    if (partyOn) restParty();
    for (int sp = 0; sp < rpg::SPELL_COUNT; ++sp) if (!penance[sp]) lostT[sp] = 0;
    message = camp.safe ? "YOU WAKE WITHIN THE WALLS. EVERY WOUND IS HEALED" : "YOU WAKE RESTED. EVERY WOUND IS HEALED"; messageT = 3.5f;
    burst(player.pos + vec3(0, 1.0f, 0), 40, vec3(0.7f, 0.9f, 1.0f), 2.f, 4.f, 0.03f, 1.f);
    if (campLog(opt)) printf("[camp] rested: healed, day %d %02d:%02d, hp %.0f\n", dayNumber, (int)dayHours, (int)(std::fmod(dayHours, 1.f) * 60), player.hp);
    updateSky(0);
    resetSunMaps(camPos);
    saveHeroes();
}

// A day's food from the land: one try a day, an Intelligence check.
void Game::forage() {
    rpg::Sheet& c = sheet();
    auto say = [&](const char* t) { message = t; messageT = 3.f; };
    if (!player.alive || camp.asleep) return;
    if (inTown(player.pos, 0.f)) { say("NOTHING TO FORAGE WITHIN THE WALLS: THE MARKET SELLS RATIONS"); return; }
    if (light->sample(player.pos + vec3(0, 1.f, 0)).a < 0.05f) { say("NOTHING TO EAT GROWS DOWN HERE"); return; }
    for (auto& e : enemies) if (e.alive && e.aware && distance(e.pos, player.pos) < 32.f) { say("NO FORAGING WITH ENEMIES NEAR"); return; }
    if (foragedDay[hero] == dayNumber) { say("YOU HAVE FORAGED TODAY ALREADY"); return; }
    if (!c.pack.fits(rpg::IT_RATIONS, 1, c.coins(), c.score[rpg::STR])) { say("NO GEAR SLOT FREE FOR WHAT YOU MIGHT FIND"); return; }
    foragedDay[hero] = dayNumber;
    audio::play(audio::A_FORAGE);
    const bool found = heroSaves(rpg::INT, kForageDC, c.learned(rpg::LS_WOODCRAFT));
    if (found) { c.pack.add(rpg::IT_RATIONS, 1); say("YOU FORAGE A DAY'S FOOD: ROOTS, NUTS AND BERRIES"); }
    else say("YOU FIND NOTHING FIT TO EAT TODAY");
    if (campLog(opt)) printf("[camp] forage day %d: %s (rations %d)\n", dayNumber, found ? "found a ration" : "nothing", c.pack.count(rpg::IT_RATIONS));
    saveHeroes();
}

void Game::passHours(float hours) {
    if (hours <= 0) return;
    rpg::Sheet& c = sheet();
    dayHours += hours;
    campfire.left = std::max(0.f, campfire.left - hours);
    const float seconds = hours * (dayRate > 0 ? 1.f / dayRate : 60.f);      // what burns by real time burns for as long as the clock moved
    const rpg::LightEvent ev = rpg::burnLights(c.pack, lights, seconds);
    if (ev == rpg::LE_TORCH_SPENT || ev == rpg::LE_OIL_SPENT) lightWarned = 0;
    magic.lightT = std::max(0.f, magic.lightT - seconds);
}

void Game::updateCamp(float dt) {
    if (choosing || opt.gallery) return;
    rpg::Sheet& c = sheet();
    const bool log = campLog(opt);
    static bool hooks = false;
    static float meetAt = -1;
    if (!hooks) {                 // test hooks: a hero who has not eaten for so many hours; an encounter after so many hours of sleep
        hooks = true;
        if (const char* h = getenv("VX_HUNGER")) c.fasting = (float)atof(h);
        if (const char* h = getenv("VX_CAMP_MEET")) meetAt = (float)atof(h);
    }
    if (!player.alive) {
        if (camp.asleep || camp.rest.under()) { camp.asleep = false; camp.rest.spoil(); camp.bedOut = false; }
        if (c.starved > 0) { c.recover(); c.fasting = 0; applySheet(); saveHeroes(); }        // whoever is carried back to town is fed there
        camp.lie = 0;
        return;
    }
    const bool paused = packOpen || sheetOpen;
    const bool own = !flyMode && !overrideCam;

    if (!paused && (own || getenv("VX_CAMP"))) {
        bool key = actPressed(input::CAMP);
        static float autoT = 1.5f;         // VX_CAMP: the hero lies down by itself, and again after whatever woke it
        if (getenv("VX_CAMP") && !camp.asleep && (camp.rest.under() || autoT > 0)) {
            bool fight = false;
            for (auto& e : enemies) if (e.alive && e.aware && distance(e.pos, player.pos) < 32.f) fight = true;
            if (autoT > 0) { autoT -= dt; if (autoT <= 0) { if (getenv("VX_CAMP")[0] == '2') { c.pack.remove(rpg::IT_ROPE, 1); c.pack.add(rpg::IT_TORCH, 3); makeCampfire(); } key = true; } }
            else if (!fight && player.onGround && camp.lie <= 0) key = true;
        }
        if (key) { if (camp.asleep) wake(false); else rest(); }
        if (actPressed(input::FORAGE)) forage();
        if (camp.asleep && camp.lie > 0.95f && own)
            for (int k : { input::MOVE_FWD, input::MOVE_LEFT, input::MOVE_BACK, input::MOVE_RIGHT, input::JUMP })
                if (actDown(k)) { wake(false); break; }
    }

    // A campfire burns only while someone stays near it.
    if (campfire.left > 0 && !paused) {
        if (distance(player.pos, campfire.pos) <= rpg::kNear) camp.fireAwayT = 0;
        else {
            const float was = camp.fireAwayT;
            camp.fireAwayT += dt;
            if (was == 0 && distance(player.pos, campfire.pos) < 40.f) { message = "YOUR CAMPFIRE DIES IF NOBODY STAYS NEAR IT"; messageT = 2.5f; }
            if (camp.fireAwayT >= kFireAlone) {
                campfire.left = 0;
                if (distance(player.pos, campfire.pos) < 60.f) { message = "LEFT ALONE, THE CAMPFIRE HAS GONE OUT"; messageT = 3.f; }
                if (log) printf("[camp] the campfire went out with nobody near\n");
            }
        }
    }

    float hours = paused ? 0.f : dt * dayRate;       // the clock's own pace (Sky.cpp moves it)
    if (camp.asleep && !paused) {
        int every = 0;
        const bool under = light->sample(player.pos + vec3(0, 1.f, 0)).a < 0.05f;
        if (!camp.safe && opt.enemies) every = under ? 2 : rpg::checkHours(hudDanger);
        float slept = 0;
        bool met = camp.rest.sleep(dt * rpg::kRestHours / kSleepSeconds, every, dice, slept);
        if (meetAt >= 0 && rpg::kRestHours - camp.rest.left >= meetAt && camp.rest.under()) { met = true; meetAt = -1; }
        passHours(slept);
        hours += slept;
        bool found = false, hurt = player.hp < camp.hpWas - 0.5f;
        for (auto& e : enemies) if (e.alive && e.aware && !foeCalm(e) && distance(e.pos, player.pos) < 32.f) { found = true; break; }
        camp.hpWas = player.hp;
        if (met) {
            if (log) printf("[camp] day %d %02d:00: the check brings an encounter (%s)\n", dayNumber, (int)dayHours, under ? "below ground" : rpg::dangerName(hudDanger));
            wake(true);
            // On the open land the table of the country says what comes; below ground, and in the places that have
            // their own creatures (where travel is not checked), it is one of them.
            if (under || !hudAbroad) { const std::string said = message; darkEncounter(); if (!under && message != said) { message = "SOMETHING HAS FOUND YOUR CAMP"; messageT = 3.f; } }
            else travelForce = true;
        } else if (found || hurt) wake(true);
        else if (!camp.rest.under()) finishRest();
    } else if (camp.rest.under() && distance(player.pos, camp.bed) > kCampReach) {
        camp.rest.spoil(); camp.bedOut = false;
        message = "YOU HAVE LEFT YOUR CAMP: THE REST IS LOST"; messageT = 3.f;
        if (log) printf("[camp] camp left behind, the rest is lost\n");
    }
    camp.lie = approach(camp.lie, camp.asleep ? 1.f : 0.f, dt * 2.2f);

    // Hunger: three days without a ration, then a point of Constitution a day.
    if ((keepHeroes || getenv("VX_HUNGER")) && hours > 0) {
        const float before = c.fasting;
        const int lost = c.hunger(hours);
        if (before < 48.f && c.fasting >= 48.f) { message = "YOU ARE HUNGRY: TWO DAYS WITHOUT A RATION"; messageT = 3.f; }
        if (before < rpg::kFastHours && c.fasting >= rpg::kFastHours) { message = "YOU ARE STARVING: REST AND EAT, OR YOUR CONSTITUTION FAILS"; messageT = 4.f; }
        if (lost > 0) {
            applySheet();
            player.hp = std::min(player.hp, defs[AK_PLAYER].maxHp);
            char b[96];
            snprintf(b, sizeof(b), "HUNGER: CONSTITUTION FALLS TO %d", c.score[rpg::CON]);
            message = b; messageT = 4.f; rollNote(b, kWarn);
            if (log) printf("[camp] %s (%.0f hours without food)\n", b, c.fasting);
            if (c.starvedToDeath()) { wake(false); damageActor(player, player.hp + 1.f, player.pos, 0.f); message = "YOU HAVE STARVED"; messageT = 4.f; }
            saveHeroes();
        }
    }
}

void Game::drawCamp() {
    if (choosing || opt.gallery) return;
    if (campfire.left > 0) r->drawMesh(logsMesh, translate(mat4(1), campfire.pos));
    if (camp.bedOut && !camp.safe) {
        const vec3 f = yawDir(camp.bedYaw);
        r->drawMesh(bedMesh, translate(mat4(1), camp.bed - f * 0.82f + vec3(0, 0.01f, 0)) * rotY(camp.bedYaw));
    }
}

void Game::drawCampHud(int fbW, int fbH, float s) {
    if (choosing || opt.gallery || packOpen || sheetOpen) return;
    const rpg::Sheet& c = sheet();
    char buf[128];
    if (camp.asleep) {
        const int hour = std::min(rpg::kRestHours, 1 + (int)(rpg::kRestHours - camp.rest.left));
        snprintf(buf, sizeof(buf), "ASLEEP   HOUR %d OF %d", hour, rpg::kRestHours);
        float ts = s * 2.6f;
        r->hudRect(fbW * 0.5f - Renderer::textWidth(buf, ts) / 2 - 8 * s, fbH * 0.24f - 6 * s, Renderer::textWidth(buf, ts) + 16 * s, 7 * ts + 30 * s, vec4(0, 0, 0, 0.45f));
        r->hudText(fbW * 0.5f - Renderer::textWidth(buf, ts) / 2, fbH * 0.24f, ts, buf, vec4(0.8f, 0.88f, 1.0f, 0.95f));
        const char* how = camp.safe ? "SAFE WITHIN THE WALLS   Z OR A MOVE KEY GETS UP" : "Z OR A MOVE KEY GETS UP";
        r->hudText(fbW * 0.5f - Renderer::textWidth(how, s * 1.3f) / 2, fbH * 0.24f + 7 * ts + 8 * s, s * 1.3f, how, vec4(0.8f, 0.85f, 0.9f, 0.9f));
    } else if (camp.rest.under()) {
        snprintf(buf, sizeof(buf), "REST BROKEN OFF: %d HOURS LEFT  (Z BY YOUR BEDROLL)", (int)std::ceil(camp.rest.left));
        r->hudText(fbW * 0.5f - Renderer::textWidth(buf, s * 1.3f) / 2, fbH * 0.16f, s * 1.3f, buf, vec4(0.8f, 0.88f, 1.0f, 0.9f));
    }
    if (c.fasting >= 48.f) {
        if (c.starved > 0) snprintf(buf, sizeof(buf), "STARVING: CON -%d", c.starved);
        else snprintf(buf, sizeof(buf), c.fasting >= rpg::kFastHours ? "STARVING" : "HUNGRY");
        r->hudText(12 * s, fbH - 26 * s - 48 * s, s * 1.2f, buf, c.fasting >= rpg::kFastHours ? vec4(1, 0.4f, 0.3f, 1) : vec4(1.0f, 0.75f, 0.35f, 0.95f));
    }
}
