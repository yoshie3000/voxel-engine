// Gear, light and darkness, game side: the backpack screen and the town's market, the torch or lantern in
// the hero's hand and the light it throws on the world, resting and campfires, and what total darkness does
// to a hero caught in it. The rules themselves (gear slots, what an item is, how long a light burns) are in
// Gear.cpp.
#include "game/Game.h"
#include "game/GameUtil.h"
#include "game/Bestiary.h"
#include "game/Travel.h"
#include "core/Noise.h"
#include "render/VoxelModel.h"
#include "world/Materials.h"
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstdio>

using namespace glm;
using namespace gameutil;
using namespace Mat;

namespace {
const vec3 kWarn(1.0f, 0.62f, 0.3f), kGood(0.6f, 1.0f, 0.6f), kPlain(0.85f, 0.87f, 0.92f);
std::string minutes(float seconds) {
    char b[32];
    int m = (int)std::ceil(seconds / 60.f);
    snprintf(b, sizeof(b), "%d MIN", std::max(m, 1));
    return b;
}
}

void Game::initGear() {
    {   // a torch: a stick, a wrapped head, a flame
        VoxelModel m(3, 17, 3, vec3(1.5f, 4.f, 1.5f));
        m.box(1, 0, 1, 1, 10, 1, TorchWood);
        m.box(0, 10, 0, 2, 12, 2, TorchWood);
        m.box(0, 13, 0, 2, 14, 2, Flame);
        m.set(1, 13, 1, FlameCore); m.set(1, 14, 1, FlameCore); m.set(1, 15, 1, Flame); m.set(1, 16, 1, Flame);
        torchMesh = r->addMesh(m.mesh());
    }
    {   // a lantern: an iron cage around a flame, with a ring to hold it by
        VoxelModel m(5, 9, 5, vec3(2.5f, 8.f, 2.5f));
        m.box(0, 0, 0, 4, 0, 4, Iron); m.box(0, 6, 0, 4, 6, 4, Iron);
        for (int k = 0; k < 4; ++k) m.box((k & 1) * 4, 1, (k >> 1) * 4, (k & 1) * 4, 5, (k >> 1) * 4, Iron);
        m.box(1, 1, 1, 3, 4, 3, Flame); m.box(2, 1, 2, 2, 4, 2, FlameCore);
        m.box(2, 7, 2, 2, 8, 2, Iron);
        lanternMesh = r->addMesh(m.mesh());
    }
}

vec3 Game::handPos() const {
    vec3 f = yawDir(player.yaw);
    return player.pos + vec3(0, 1.42f, 0) + f * 0.32f - cross(f, UP) * 0.36f;
}

// Is there light to see by at a place? Under the open sky there always is, even at night; below ground
// only what burns or glows nearby counts.
bool Game::litAt(vec3 p) const {
    vec4 L = light->sample(p + vec3(0, 1.f, 0));
    if (L.a > 0.05f) return true;
    if (std::max(L.r, std::max(L.g, L.b)) > 0.03f) return true;          // torches on the walls, crystals, the glow of lava
    if (ail.darkT <= 0) {
        if (lights.any() && distance(p, player.pos) <= rpg::lightReach(lights)) return true;
        if (magic.lightT > 0 && distance(p, magic.lightPlaced ? magic.lightPos : player.pos) <= rpg::kNear + 1.f) return true;
    }
    if (campfire.left > 0 && distance(p, campfire.pos) <= rpg::kNear) return true;
    vec3 fp; float fs;
    if (fire.lightNear(p, fp, fs) && distance(fp, p) < 7.f) return true;
    return false;
}

// The carried light, the campfire: what they add to the frame's lights.
void Game::heroLights(FrameParams& p, float daySky) {
    const float k = mix(1.0f, 0.25f, daySky);              // a flame does little under the sun
    const bool own = !overrideCam && !flyMode;
    if (lights.any() && ail.darkT <= 0 && (own || distance(player.pos, camPos) < 60.f)) {
        float flick = 0.9f + 0.07f * std::sin(time * 11.f) + 0.05f * std::sin(time * 23.7f + 1.3f);
        if (lights.lanternLit) p.lights.push_back({ handPos() + vec3(0, -0.15f, 0), 30.f, vec3(2.6f, 2.0f, 1.15f) * k * (0.97f + 0.03f * std::sin(time * 9.f)), 40.f });
        else p.lights.push_back({ handPos() + vec3(0, 0.35f, 0), 16.f, vec3(2.5f, 1.55f, 0.7f) * k * flick, 12.f });
    }
    if (campfire.left > 0 && distance(campfire.pos, camPos) < 70.f)
        p.lights.push_back({ campfire.pos + vec3(0, 0.5f, 0), 16.f, vec3(3.0f, 1.7f, 0.6f) * k * (0.86f + 0.14f * std::sin(time * 13.f) * std::sin(time * 5.1f)), 12.f });
}

void Game::drawGear() {
    if (choosing || opt.gallery || !player.alive) return;
    if (lights.any() && ail.darkT <= 0) {
        mat4 m = translate(mat4(1), handPos()) * rotate(mat4(1), player.yaw, vec3(0, 1, 0));
        if (lights.lanternLit) r->drawMesh(lanternMesh, m);
        else r->drawMesh(torchMesh, m * rotate(mat4(1), 0.25f, vec3(1, 0, 0)));
    }
}

// The light key.
void Game::pressLight(bool quiet) { lightEvent(rpg::toggleLight(sheet().pack, lights), quiet); }

// What came of lighting something or putting it out: the words, the sparks.
void Game::lightEvent(int ev, bool quiet) {
    rpg::Sheet& c = sheet();
    const char* say = nullptr;
    switch (ev) {
    case rpg::LE_TORCH_LIT:   say = lights.torchT >= rpg::kLightSeconds - 1.f ? "YOU LIGHT A TORCH: AN HOUR OF LIGHT" : "YOU LIGHT THE TORCH AGAIN"; break;
    case rpg::LE_LANTERN_LIT: say = "THE LANTERN IS LIT"; break;
    case rpg::LE_PUT_OUT:     say = "YOU PUT OUT YOUR LIGHT"; break;
    case rpg::LE_NOTHING:     say = "NO TORCH AND NO LANTERN IN YOUR PACK"; break;
    case rpg::LE_NO_OIL:      say = "THE LANTERN HAS NO OIL"; break;
    case rpg::LE_NO_FLINT:    say = "NO FLINT AND STEEL TO LIGHT IT WITH"; break;
    default: break;
    }
    if (ev == rpg::LE_TORCH_LIT || ev == rpg::LE_LANTERN_LIT) {
        burst(handPos() + vec3(0, 0.3f, 0), 14, vec3(1.0f, 0.6f, 0.15f), 1.5f, 6.f, 0.02f, 0.5f);
        lightWarned = 0;
        saveHeroes();
    }
    if (say && !quiet) { message = say; messageT = 2.2f; }
    if (say && opt.bot) printf("[gear] %s (torches %d, oil %d)\n", say, c.pack.count(rpg::IT_TORCH), c.pack.count(rpg::IT_OIL));
}

bool Game::takeArrows(int n) {
    if (opt.bot || !keepHeroes) return true;
    if (sheet().pack.remove(rpg::IT_ARROWS, n)) return true;
    message = sheet().pack.count(rpg::IT_ARROWS) > 0 ? "NOT ENOUGH ARROWS" : "NO ARROWS LEFT"; messageT = 1.5f;
    return false;
}

bool Game::takeOil() {
    if (opt.bot || !keepHeroes) return true;             // unattended runs throw as many as the test asks for
    if (sheet().pack.remove(rpg::IT_OIL, 1)) return true;
    message = "NO OIL FLASKS LEFT"; messageT = 1.5f;
    return false;
}

// Three torches laid together and lit: a fire that stays where it is.
void Game::makeCampfire() {
    rpg::Sheet& c = sheet();
    if (c.pack.count(rpg::IT_TORCH) < rpg::kCampfireTorches) { message = "A CAMPFIRE TAKES THREE TORCHES"; messageT = 2.5f; return; }
    if (c.pack.count(rpg::IT_FLINT) == 0) { message = "NO FLINT AND STEEL TO LIGHT IT WITH"; messageT = 2.5f; return; }
    vec3 at = player.pos + yawDir(player.yaw) * 0.9f;
    float g;
    if (!groundHeight(*world, at + vec3(0, 0.6f, 0), 0.2f, 0.8f, 3.f, g)) { message = "NO PLACE FOR A FIRE HERE"; messageT = 2.f; return; }
    c.pack.remove(rpg::IT_TORCH, rpg::kCampfireTorches);
    campfire.pos = vec3(at.x, g, at.z); campfire.left = rpg::kCampfireHours;
    message = "THE CAMPFIRE BURNS: EIGHT HOURS OF LIGHT"; messageT = 3.f;
    saveHeroes();
}

// A rest: a ration, eight hours of sleep, and every wound healed, unless something comes in the night.
void Game::rest() {
    rpg::Sheet& c = sheet();
    auto say = [&](const char* t) { message = t; messageT = 3.f; };
    if (!player.alive) return;
    for (auto& e : enemies) if (e.alive && e.aware && distance(e.pos, player.pos) < 32.f) { say("NO REST WITH ENEMIES NEAR"); return; }
    if (c.pack.count(rpg::IT_RATIONS) == 0) { say("A REST TAKES A RATION, AND YOU HAVE NONE"); return; }
    const bool safe = inTown(player.pos, 0.f);
    if (!safe && !litAt(player.pos)) { say("TOO DARK TO REST: MAKE A CAMPFIRE FIRST (THREE TORCHES)"); return; }
    c.pack.remove(rpg::IT_RATIONS, 1);
    setPack(false);
    // Outside the walls the night is checked as travel is: every three, two or one hours by the danger of the place.
    bool disturbed = false, benefit = true;
    const vec4 L = light->sample(player.pos + vec3(0, 1.f, 0));
    const bool under = L.a < 0.05f;
    if (!safe && opt.enemies) {
        int every = under ? 2 : rpg::checkHours(hudDanger);
        if (under && !litAt(player.pos)) every = 1;
        for (int h = every; every > 0 && h <= rpg::kRestHours && !disturbed; h += every) disturbed = rpg::encounterCheck(dice);
        if (disturbed) {
            rollNote("SOMETHING BREAKS YOUR REST", kWarn);
            benefit = heroSaves(rpg::CON, 12);
            if (under) darkEncounter(); else travelForce = true;
        }
    }
    // the hours pass
    dayHours += rpg::kRestHours;
    lights.torchLit = lights.lanternLit = false; lights.torchT = 0; lights.lanternT = 0;      // whatever burned has burned out
    magic.lightT = 0;
    campfire.left = std::max(0.f, campfire.left - rpg::kRestHours);
    updateSky(0);
    resetSunMaps(camPos);
    if (benefit) {
        player.hp = defs[AK_PLAYER].maxHp;
        ail = Ailments();
        for (int sp = 0; sp < rpg::SPELL_COUNT; ++sp) if (!penance[sp]) lostT[sp] = 0;
        say(disturbed ? "YOUR REST WAS BROKEN, BUT YOU ARE WHOLE AGAIN" : (safe ? "YOU SLEEP SAFE WITHIN THE WALLS. EVERY WOUND IS HEALED" : "YOU WAKE RESTED. EVERY WOUND IS HEALED"));
        burst(player.pos + vec3(0, 1.0f, 0), 40, vec3(0.7f, 0.9f, 1.0f), 2.f, 4.f, 0.03f, 1.f);
    } else say("YOUR REST WAS BROKEN: THE RATION IS GONE AND NOTHING IS HEALED");
    if (opt.bot || getenv("VX_TRAVEL")) printf("[gear] rest: %s, day %d %02d:00\n", benefit ? (disturbed ? "disturbed but healed" : "healed") : "broken", dayNumber, (int)dayHours);
    saveHeroes();
}

// What comes for a hero who stands in total darkness: creatures of the place and its depth, already hunting.
void Game::darkEncounter() {
    const bool log = opt.bot || getenv("VX_TRAVEL");
    size_t live = 0;
    for (auto& e : enemies) if (e.alive && e.spot <= kWildSpot) ++live;
    if (live >= 12) return;
    // the nearest place the land knows says what lives here and how deep this is
    int site = ES_CAVE, tier = 1; float best = 70.f;
    for (auto& es : info->encounters) {
        if (es.site == ES_TOWN || es.site == ES_LAND) continue;
        float d = distance(es.pos, player.pos);
        if (d < best) { best = d; site = es.site; tier = std::max<int>(1, es.tier); }
    }
    int count = 0;
    int id = -1;
    for (int tries = 0; tries < 8 && id < 0; ++tries) {
        id = rpg::pickEncounter(tier, site, 0, distance(player.pos, info->spawn), dice.next(), count);
        if (id >= 0) { const ActorDef& d0 = defs[rpg::actorKind(id)]; const rpg::Creature& c = rpg::creature(id); if (d0.swims || (c.traits & (rpg::TR_ROOTED | rpg::TR_PEACEFUL | rpg::TR_STATUE))) id = -1; }
    }
    if (id < 0) return;
    const int kind = rpg::actorKind(id);
    const ActorDef& d0 = defs[kind];
    count = clamp(count, 1, 4);
    const int band = kWildSpot - (wildSerial++ % 100000);
    const float back = camYaw + 3.14159f;
    int made = 0;
    for (int i = 0; i < count; ++i) {
        for (int tries = 0; tries < 14; ++tries) {
            float ang = back + ((tries & 1) ? 1.f : -1.f) * (float)((tries + 1) / 2) * 0.45f + i * 0.3f, rad = frand(6.f, 11.f) - tries * 0.25f;
            vec3 p = player.pos + vec3(std::sin(ang), 0, std::cos(ang)) * rad;
            float g;
            if (inTown(p, 4.f) || !groundHeight(*world, p + vec3(0, 1.2f, 0), d0.radius, 0.8f, 4.f, g)) continue;
            p.y = g;
            if (bodyBlocked(*world, p, d0.radius, d0.height)) continue;
            // it must be able to come: no wall between it and the hero
            vec3 from = p + vec3(0, std::min(1.2f, d0.height * 0.7f), 0), to = player.pos + vec3(0, 1.2f, 0);
            if (world->raycast(from, normalize(to - from), distance(from, to), true).hit) continue;
            if (d0.flying) p.y += 1.4f;
            Actor& a = spawnCreature(kind, p, band);
            a.provoked = true; a.aware = true; a.noTreasure = dice.die(2) == 1;
            a.yaw = std::atan2(player.pos.x - p.x, player.pos.z - p.z);
            ++made;
            break;
        }
    }
    if (!made) return;
    char b[96];
    snprintf(b, sizeof(b), "SOMETHING HAS FOUND YOU IN THE DARK: %d %s", made, rpg::creature(id).name);
    message = b; messageT = 3.f;
    rollNote(b, kWarn);
    if (log) printf("[dark] %s\n", b);
}

// ---------------------------------------------------------------------------
// every frame
// ---------------------------------------------------------------------------
void Game::updateGear(float dt) {
    rpg::Sheet& c = sheet();
    if (choosing || opt.gallery) { if (packOpen) setPack(false); return; }
    {   // more than the slots hold (only coins can do that): half pace until some of it is spent or left behind
        const bool over = c.slotsUsed() > c.slotsMax();
        defs[AK_PLAYER].speed = heroDefs[hero].speed * c.speedScale() * (over ? 0.5f : 1.f);
        if (over && !overloaded) { message = "YOU CARRY MORE THAN YOUR GEAR SLOTS HOLD: HALF PACE"; messageT = 3.f; }
        overloaded = over;
    }
    static bool hooks = false;
    if (!hooks) {                 // test hooks: start with a torch or the lantern lit, or with the backpack open
        hooks = true;
        if (const char* t = getenv("VX_TORCH")) { if (atoi(t) == 2) { c.pack.remove(rpg::IT_ROPE, 1); c.pack.remove(rpg::IT_SPIKES, 10); c.pack.add(rpg::IT_LANTERN, 1); c.pack.add(rpg::IT_OIL, 1); } pressLight(true); }
        c.pack.arrange(c.slotsMax());
        if (getenv("VX_PACK") || getenv("VX_PACK_SCRIPT")) setPack(true);
    }
    if (c.pack.cap != c.slotsMax()) c.pack.arrange(c.slotsMax());      // more Strength, more squares
    if (!sheetOpen && (keyPressed(GLFW_KEY_B) || keyPressed(GLFW_KEY_I))) setPack(!packOpen);
    if (packOpen) { updatePack(); return; }
    if (sheetOpen) return;
    if (keyPressed(GLFW_KEY_L) && player.alive) pressLight(false);

    // what burns, burns down
    const bool was = lights.any();
    const rpg::LightEvent ev = rpg::burnLights(c.pack, lights, dt);
    if (ev == rpg::LE_TORCH_SPENT) { message = "YOUR TORCH HAS BURNED OUT"; messageT = 3.f; }
    if (ev == rpg::LE_OIL_SPENT) { message = "THE LANTERN IS OUT OF OIL"; messageT = 3.f; }
    if (ev == rpg::LE_REFILLED) { message = "A FRESH FLASK OF OIL GOES INTO THE LANTERN"; messageT = 2.5f; }
    if (ev != rpg::LE_NONE) { lightWarned = 0; saveHeroes(); if (opt.bot) printf("[gear] %s\n", message.c_str()); }
    if (lights.any()) {
        const float left = lights.left();
        const int stage = left < 60.f ? 2 : (left < 300.f ? 1 : 0);
        if (stage > lightWarned) {
            lightWarned = (float)stage;
            message = stage == 2 ? "YOUR LIGHT IS ALMOST GONE" : (lights.lanternLit ? "THE LANTERN BURNS LOW" : "YOUR TORCH GUTTERS: FIVE MINUTES LEFT");
            messageT = 3.f;
        }
        // flame and smoke at the hand
        if (!lights.lanternLit && ail.darkT <= 0 && particles.size() < 3500 && frand() < dt * 26.f) {
            vec3 at = handPos() + vec3(frand(-0.03f, 0.03f), 0.32f, frand(-0.03f, 0.03f));
            particles.push_back({ at, vec3(frand(-0.08f, 0.08f), frand(0.4f, 0.9f), frand(-0.08f, 0.08f)) + player.vel * 0.3f, vec3(1.0f, frand(0.35f, 0.6f), 0.08f), frand(0.2f, 0.45f), 0.45f, frand(0.02f, 0.035f), 6.f, -0.6f });
        }
    }
    (void)was;
    if (campfire.left > 0) {
        campfire.left -= dt * (dayRate > 0 ? dayRate : 1.f / 60.f);
        if (campfire.left <= 0) { if (distance(campfire.pos, player.pos) < 30.f) { message = "THE CAMPFIRE HAS BURNED DOWN"; messageT = 3.f; } }
        else if (distance(campfire.pos, camPos) < 60.f && particles.size() < 3500) {
            for (int k = 0; k < 2; ++k) if (frand() < dt * 30.f)
                particles.push_back({ campfire.pos + vec3(frand(-0.18f, 0.18f), frand(0.02f, 0.2f), frand(-0.18f, 0.18f)), vec3(frand(-0.12f, 0.12f), frand(0.7f, 1.5f), frand(-0.12f, 0.12f)), vec3(1.0f, frand(0.25f, 0.5f), 0.05f), frand(0.35f, 0.7f), 0.7f, frand(0.05f, 0.1f), 5.f, -1.0f });
            if (frand() < dt * 3.f) particles.push_back({ campfire.pos + vec3(0, 0.4f, 0), vec3(frand(-0.5f, 0.5f), frand(1.0f, 2.2f), frand(-0.5f, 0.5f)), vec3(1.0f, 0.5f, 0.1f), 1.0f, 1.0f, 0.015f, 6.f, 1.5f });
        }
    }

    // the unattended hero lights up when it gets dark (a caster tries the light spell first)
    const bool own = !overrideCam && !flyMode;
    if (opt.bot && player.alive && !lights.any() && magic.lightT <= 0 && light->sample(player.pos + vec3(0, 1, 0)).a < 0.2f
        && (!c.caster() || !c.knows(rpg::SP_LIGHT) || lostT[rpg::SP_LIGHT] > 0) && (c.pack.count(rpg::IT_TORCH) > 0 || lights.torchT > 0)) pressLight(true);

    // total darkness: the worse of two dice for whatever needs eyes, and the dark itself turns deadly
    const bool dark = own && player.alive && !litAt(player.pos);
    if (dark != inDark) {
        inDark = dark; darkRoundT = 0;
        if (dark) { rollNote("TOTAL DARKNESS: YOUR ROLLS TAKE THE WORSE OF TWO DICE", kWarn); if (opt.bot) printf("[dark] total darkness at (%.0f %.0f %.0f)\n", player.pos.x, player.pos.y, player.pos.z); }
        else rollNote("YOU CAN SEE AGAIN", kPlain);
    }
    if (inDark && opt.enemies && !heroSafe) {
        bool fight = false;
        for (auto& e : enemies) if (e.alive && e.aware && distance(e.pos, player.pos) < 32.f) { fight = true; break; }
        if (!fight) darkRoundT += dt;
        if (darkRoundT >= rpg::kRound) {                    // a check every round instead of every few
            darkRoundT = 0;
            const bool met = rpg::encounterCheck(dice);
            if (opt.bot || getenv("VX_TRAVEL")) printf("[dark] encounter check in total darkness: %s\n", met ? "a 1" : "nothing");
            if (met) darkEncounter();
        }
    }
}

// The light in hand and the darkness, on the playing screen.
void Game::drawLightHud(int fbW, int fbH, float s) {
    if (choosing || opt.gallery || packOpen || sheetOpen) return;
    const rpg::Sheet& c = sheet();
    char buf[96];
    const float bx = 12 * s, by = fbH - 26 * s;
    std::string t;
    vec4 col(1.0f, 0.75f, 0.35f, 0.95f);
    if (lights.lanternLit) t = "LANTERN  " + minutes(lights.lanternT);
    else if (lights.torchLit) t = "TORCH  " + minutes(lights.torchT);
    else if (magic.lightT > 0) { t = "LIGHT SPELL  " + minutes(magic.lightT); col = vec4(0.8f, 0.9f, 1.0f, 0.95f); }
    if (!t.empty() && lights.any() && lights.left() < 300.f && std::fmod(time, 1.f) < 0.5f) col = vec4(1, 0.4f, 0.3f, 1);
    if (campfire.left > 0 && distance(campfire.pos, player.pos) < rpg::kNear) t += t.empty() ? "CAMPFIRE" : "  +  CAMPFIRE";
    snprintf(buf, sizeof(buf), "GEAR %d/%d", c.slotsUsed(), c.slotsMax());
    r->hudText(fbW - Renderer::textWidth(buf, s * 1.2f) - 10 * s, 20 * s, s * 1.2f, buf, c.slotsUsed() > c.slotsMax() ? vec4(1, 0.4f, 0.3f, 1) : vec4(0.85f, 0.85f, 0.85f, 0.8f));
    if (!t.empty()) r->hudText(bx, by - 36 * s, s * 1.2f, t, col);
    if (inDark) {
        const char* w = "TOTAL DARKNESS";
        const char* w2 = lights.torchT > 0 || c.pack.count(rpg::IT_TORCH) > 0 || c.pack.count(rpg::IT_LANTERN) > 0 ? "L LIGHTS A TORCH OR LANTERN" : "YOU HAVE NO LIGHT";
        float ts = s * 2.2f;
        vec4 wc(1, 0.35f, 0.3f, 0.65f + 0.3f * std::sin(time * 4.f));
        r->hudText(fbW * 0.5f - Renderer::textWidth(w, ts) / 2, fbH * 0.2f, ts, w, wc);
        r->hudText(fbW * 0.5f - Renderer::textWidth(w2, s * 1.3f) / 2, fbH * 0.2f + 20 * s, s * 1.3f, w2, vec4(1, 0.8f, 0.7f, 0.9f));
    }
}
