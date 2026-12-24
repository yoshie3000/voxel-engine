#include "render/SkinnedModel.h"
#include "audio/Audio.h"
#include "game/Game.h"
#include "game/Input.h"
#include "game/GameUtil.h"
#include "game/Bestiary.h"
#include "world/Materials.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <future>
#include <thread>
#include <glm/gtc/matrix_transform.hpp>

using namespace glm;

using namespace gameutil;

// ---------------------------------------------------------------------------
void Game::init(GLFWwindow* win, VoxelWorld* w, WorldInfo* inf, LightVolume* lv, Renderer* ren, const Options& o, WorldStream* st, LightStore* ls) {
    window = win; world = w; info = inf; light = lv; r = ren; opt = o; stream = st; lightStore = ls;
    shadowMode = o.shadowMode; aoMode = o.aoMode; debugMode = o.debug; variant = o.variant;
    flyMode = o.fly;
    destruction.init(world, r);
    fire.init(world, &destruction);
    defs.resize(AK_COUNT + rpg::creatureCount());
    buildActorModels(*r, defs.data(), heroDefs, arrowMesh, fireballMesh, boltMesh);
    initCreatures();
    initStats();
    initGear();
    initCamp();
    initProps();
    initServices();
    setHero(o.hero >= 0 ? o.hero : HERO_KNIGHT);
    initParty();
    choosing = o.choose || (o.hero < 0 && !o.benchmark && o.screenshot.empty() && !o.bot && !o.chop && !o.gallery && !o.fly && !o.hasCam);
    input::init(window);
    if (input::load("controls.cfg")) printf("controls read from controls.cfg\n");
    // The title screen stands before the game whenever a person is to play; told to (--title), before anything.
    const bool wantTitle = o.title >= 0 ? o.title == 1 : (choosing && !o.choose);
    if (wantTitle) { choosing = true; menu.title = menu.open = true; menu.wasCaptured = true; readSlots(); menu.row = 1; for (auto& sl : menu.slots) if (sl.there && sl.fits) menu.row = 0; }
    {
        double t0 = glfwGetTime();
        vec3 start = o.hasCam ? o.cam.pos : info->spawn;
        // Unattended pictures and measurements keep the noon sun of the earlier versions unless told otherwise.
        const bool still = o.benchmark || !o.screenshot.empty() || o.chop || o.gallery || o.hasCam;
        dayHours = o.startHour >= 0 ? std::fmod(o.startHour, 24.f) : (still ? 12.f : 8.f);
        const float minutes = o.dayMinutes >= 0 ? o.dayMinutes : (still ? 0.f : 24.f);
        dayRate = minutes > 0 ? 24.f / (minutes * 60.f) : 0.f;
        // The weather runs by itself in play; pictures and measurements keep the fair sky of the earlier versions.
        const int fixedWx = o.weather.empty() ? (still ? (int)weather::Fair : -1) : weather::byName(o.weather.c_str());
        wx.start(o.seed, fixedWx);
        updateSky(0);
        resetSunMaps(start);
        if (dayRate > 0) r->setSunMap(sunFront ^ 1, sunMaps[sunFront]);     // the second map's texture, made now and not in the middle of play
        printf("[world] sun shadow map %dx%d around the start in %.1fs\n", sunMaps[sunFront].size, sunMaps[sunFront].size, glfwGetTime() - t0);
    }
    spawnAll();
    {
        auto pr = [](const char* n, const std::vector<vec3>& v) { if (!v.empty()) printf(" %s (%.1f %.1f %.1f)", n, v[0].x, v[0].y, v[0].z); };
        printf("[game] spawn (%.1f %.1f %.1f)", info->spawn.x, info->spawn.y, info->spawn.z);
        if (getenv("VX_ROUTE")) {
            const std::vector<vec3>& rt = opt.botRoute == 3 ? info->botTowerRoute : opt.botRoute == 1 ? info->botDungeonRoute : info->botCaveRoute;
            for (size_t i = 0; i < rt.size(); ++i) printf("[route] %zu (%.1f %.1f %.1f)\n", i, rt[i].x, rt[i].y, rt[i].z);
            for (size_t i = 0; i < info->rooms.size(); ++i) { const RoomInfo& q = info->rooms[i]; printf("[room] %zu spot %d/%d tier %d site %d type %d pos (%.1f %.1f %.1f) half (%.1f %.1f) h %.1f\n", i, q.spot, q.spot2, q.tier, q.site, q.type, q.pos.x, q.pos.y, q.pos.z, q.half.x, q.half.y, q.height); }
        }
        pr("goblin", info->goblinSpawns); pr("archer", info->archerSpawns); pr("troll", info->trollSpawns); pr("bat", info->batSpawns);
        printf(" (%zu goblins, %zu archers, %zu bats)", info->goblinSpawns.size(), info->archerSpawns.size(), info->batSpawns.size());
        printf("\n");
    }
    flyCam = o.hasCam ? o.cam : CamPose{ info->spawn - yawDir(info->spawnYaw) * 5.8f + vec3(0, 4, 0), info->spawnYaw, -0.3f };
    if (o.hasCam) { camYaw = o.cam.yaw; camPitch = o.cam.pitch; }
    firstPerson = o.firstPerson; fpBlend = firstPerson ? 1.f : 0.f;
    if (o.oldSchool) { setView(2); old.k = 1.f; }
    if (!o.benchmark && o.screenshot.empty()) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        if (glfwRawMouseMotionSupported()) glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
        mouseCaptured = true;
    }
    if (menu.open && mouseCaptured) { glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL); mouseCaptured = false; }
    lightEditVersion = world->editVersion;
}

void Game::spawnAll() {
    enemies.clear(); projectiles.clear(); particles.clear();
    respawnPlayer();
    if (opt.gallery) {       // one of each creature in a row, standing still, for looking at the models (on the open ground outside the town)
        const vec3 spawn0 = info->spawn;
        struct Back { WorldInfo* i; vec3 s; ~Back() { i->spawn = s; } } back{ info, spawn0 };
        if (info->townHalf > 0) info->spawn = info->camp;
        if (const char* at = getenv("VX_GALLERY_AT")) {      // VX_GALLERY_AT=x,z: the row stands on the open ground there instead
            float x = 0, z = 0, g = 0;
            if (sscanf(at, "%f,%f", &x, &z) == 2)
                for (float y = 200.f; y > 20.f; y -= 2.f) if (groundHeight(*world, vec3(x, y, z), 0.2f, 0.f, 2.f, g)) { info->spawn = vec3(x, g, z); break; }
        }
        float gx = info->spawn.x - 2.6f;
        printf("[gallery] row starts at (%.1f %.1f %.1f) and runs toward +x\n", gx, info->spawn.y, info->spawn.z + 2.f);
        for (int k = 0; k < AK_COUNT; ++k) {
            Actor a; a.kind = (ActorKind)k; a.hp = defs[k].maxHp; a.yaw = 3.14159f;
            a.pos = vec3(gx, info->spawn.y, info->spawn.z + 2.f);
            float g;
            if (groundHeight(*world, a.pos + vec3(0, 1, 0), 0.2f, 1.f, 3.f, g)) a.pos.y = g;
            if (defs[k].flying) { a.pos.y += 1.2f; a.walkPhase = 0.9f; }
            gx += defs[k].radius * 2 + (k == AK_TROLL || k + 1 == AK_TROLL ? 1.3f : 0.75f);
            a.visualY = a.pos.y; a.home = a.pos; a.walkPhase += 0.6f; a.moveAmount = 0.4f;
            if (k == AK_PLAYER) { player = a; player.pos = a.pos; } else enemies.push_back(a);
        }
        // the bestiary behind them, a row for each level (VX_GALLERY=name shows one kind alone, up close)
        const char* only = getenv("VX_GALLERY");
        float rowX[4] = { 0, 0, 0, 0 };
        for (int i = 0; i < rpg::creatureCount(); ++i) {
            const rpg::Creature& c = rpg::creature(i);
            if (c.legacyKind >= 0 || (only && rpg::creatureByName(only) != i)) continue;
            int k = rpg::actorKind(i), row = only ? 0 : std::min(c.foe.level, 3);
            float wide = std::max(defs[k].radius * 2.4f, 0.7f) + (c.body == rpg::B_QUAD || c.body == rpg::B_CRAWLER || c.body == rpg::B_FISH ? 0.9f : 0.35f);
            Actor a; a.kind = (ActorKind)k; a.hp = defs[k].maxHp; a.yaw = 3.14159f + (c.body == rpg::B_BIPED ? 0.f : 0.7f);
            a.pos = vec3(info->spawn.x - 6.f + rowX[row] + wide * 0.5f, info->spawn.y, info->spawn.z + (only ? 1.2f : 2.f + row * 7.f));
            rowX[row] += wide;
            float g;
            if (groundHeight(*world, a.pos + vec3(0, 2, 0), 0.2f, 1.f, 6.f, g)) a.pos.y = g;
            if (defs[k].flying || defs[k].swims) a.pos.y += 1.0f;
            a.visualY = a.pos.y; a.home = a.pos; a.walkPhase = 0.6f; a.moveAmount = 0.4f;
            if (only) printf("[gallery] %s stands at (%.1f %.1f %.1f)\n", c.name, a.pos.x, a.pos.y, a.pos.z);
            enemies.push_back(a);
        }
        return;
    }
    if (const char* duel = getenv("VX_DUEL")) {     // test hook: one foe and nothing else, VX_DUEL=name[,meters[,seconds between the hero's blows]]
        char name[64] = "ORC"; float away = 1.5f;
        sscanf(duel, "%63[^,],%f", name, &away);
        const int i = rpg::creatureByName(name);
        const bool troll = std::string(name) == "TROLL";       // the cave troll is not in the bestiary
        if (i < 0 && !troll) fprintf(stderr, "VX_DUEL: no creature is called %s; a goblin stands in\n", name);
        Actor a; a.kind = troll ? AK_TROLL : i >= 0 ? (ActorKind)rpg::actorKind(i) : AK_GOBLIN;
        a.pos = player.pos + yawDir(player.yaw) * away; a.hp = defs[a.kind].maxHp; a.yaw = player.yaw + 3.14159f;
        float g;
        if (groundHeight(*world, a.pos + vec3(0, 1, 0), 0.2f, 1.f, 4.f, g)) a.pos.y = g;
        if (defs[a.kind].flying || defs[a.kind].swims) a.pos.y += 1.f;
        a.visualY = a.pos.y; a.home = a.lastPos = a.pos; a.aware = a.provoked = true; a.wanderYaw = a.yaw;
        camYaw = player.yaw;
        enemies.push_back(a);
        spots.assign(info->encounters.size(), SpotState()); ail = Ailments();
        return;
    }
    if (!opt.enemies) return;
    auto add = [&](ActorKind k, vec3 p) {
        Actor a; a.kind = k; a.pos = p; a.home = p; a.hp = defs[k].maxHp; a.yaw = frand(0, 6.28f); a.wanderYaw = a.yaw;
        a.visualY = p.y; a.lastPos = p;
        const rpg::Creature* c = rpg::creatureOf(k);
        a.mood = c ? (uint8_t)std::max(rpg::dispositionOf(*c, 7), (int)rpg::DS_HOSTILE) : (uint8_t)rpg::DS_AGGRESSIVE;     // the troll is no friend of anyone
        enemies.push_back(a);
    };
    for (auto& p : info->trollSpawns) add(AK_TROLL, p);
    travelHours = 8.f; sinceCheck = 0; hexNow = -1; travelChecks = travelMet = 0; wasInTown = false;
    // Everything else is met at the land's encounter spots, as the hero comes near them (updateEncounters).
    spots.assign(info->encounters.size(), SpotState());
    ail = Ailments();
    if (!info->encounters.empty() && !getenv("VX_OLD_SPAWNS")) return;
    for (auto& p : info->goblinSpawns) add(AK_GOBLIN, p);
    for (auto& p : info->archerSpawns) add(AK_SKELETON, p);
    for (auto& p : info->batSpawns) { add(AK_BAT, p); enemies.back().strafeDir = (enemies.size() & 1) ? 1.f : -1.f; }
}

// Swap the player's hero: model, speed, health and attacks all come from the hero's definition.
void Game::setHero(int h) {
    float frac = defs[AK_PLAYER].maxHp > 0 && player.hp > 0 ? player.hp / defs[AK_PLAYER].maxHp : 1.f;
    hero = clamp(h, 0, HERO_COUNT - 1);
    applySheet();
    player.hp = defs[AK_PLAYER].maxHp * frac;
    player.attackT = -1; player.draw = 0; player.block = 0;
    fireCooldown = std::min(fireCooldown, fireCooldownMax);
    endFocus();
    { Magic fresh; fresh.lightT = magic.lightPlaced ? magic.lightT : 0; fresh.lightPlaced = magic.lightPlaced; fresh.lightPos = magic.lightPos; fresh.lightRange = magic.lightRange; magic = fresh; }     // spells end with the change; a light left on a wall stays
    lights = rpg::Lights(); inDark = false; packOpen = false;
    camp = Camp();
    buildBar();
}

void Game::respawnPlayer() {
    endFocus(); magic = Magic();
    lights.torchLit = lights.lanternLit = false; inDark = false; darkRoundT = 0;
    player = Actor();
    player.kind = AK_PLAYER;
    player.pos = info->spawn;
    player.hp = defs[AK_PLAYER].maxHp;
    player.yaw = info->spawnYaw;
    player.visualY = player.pos.y;
    camYaw = info->spawnYaw + 0.15f; camPitch = -0.12f;
    if (opt.bot && opt.botRoute == 1) {          // the dungeon run starts at the abbey door
        player.pos = info->abbeyDoor;
        float g;
        if (groundHeight(*world, player.pos, 0.2f, 1.f, 4.f, g)) player.pos.y = g;
        player.visualY = player.pos.y; player.yaw = camYaw = 1.57f;
    }
    if (opt.bot && opt.botRoute == 3 && info->botTowerRoute.size() > 1) {     // the tower run starts on the ground floor, by the stair down
        player.pos = info->botTowerRoute[0];
        float g;
        if (groundHeight(*world, player.pos + vec3(0, 0.5f, 0), 0.2f, 0.5f, 2.f, g)) player.pos.y = g;
        vec3 d = info->botTowerRoute[1] - info->botTowerRoute[0];
        player.visualY = player.pos.y; player.yaw = camYaw = std::atan2(d.x, d.z);
    }
    if (opt.bot && opt.botRoute == 2 && info->botCityRoute.size() > 1) {      // the city run starts in front of the dwarven gate
        player.pos = info->botCityRoute[0];
        float g;
        if (groundHeight(*world, player.pos, 0.2f, 1.f, 4.f, g)) player.pos.y = g;
        vec3 d = info->botCityRoute[1] - info->botCityRoute[0];
        player.visualY = player.pos.y; player.yaw = camYaw = std::atan2(d.x, d.z);
    }
    if (getenv("VX_SPOTS")) for (auto& es : info->encounters) printf("[spot] site %d tier %d at %.1f,%.1f,%.1f\n", es.site, es.tier, es.pos.x, es.pos.y, es.pos.z);
    if (const char* at = getenv("VX_START")) {    // test hook: the hero starts at "x,y,z" or "x,y,z,yaw" (meters, degrees), dropped onto the floor below
        vec3 q(0); float g, yawDeg = 0;
        const int got = sscanf(at, "%f,%f,%f,%f", &q.x, &q.y, &q.z, &yawDeg);       // a fourth number: the way the hero looks, in degrees
        if (got >= 3) {
            if (got == 4) player.yaw = camYaw = glm::radians(yawDeg);
            jumpTo(q);
            if (groundHeight(*world, q, 0.2f, 1.f, 12.f, g)) q.y = g;
            player.pos = q; player.visualY = q.y;
            vec4 L = light->sample(q + vec3(0, 1, 0));
            printf("[start] hero at (%.1f %.1f %.1f): sky %.2f, baked light %.2f %.2f %.2f\n", q.x, q.y, q.z, L.a, L.r, L.g, L.b);
        }
    }
    if (partyOn) placeParty();
}

// The camera has moved a long way at once (a respawn, a benchmark route, --cam): bring in the land around the
// new place before the next frame instead of letting it fade in, and rebuild the light and the shadow map there.
void Game::jumpTo(vec3 pos) {
    for (auto& t : sunTiles) t.done.get();
    sunTiles.clear();
    sunBack = false; sunFade = 0;
    WorldStream::Config keep = stream->cfg;
    stream->cfg.uploadBytes = 96u << 20; stream->cfg.flipPages = 1 << 20;
    double t0 = glfwGetTime();
    while (glfwGetTime() - t0 < 20.0) {
        stream->update(pos);
        r->syncWorldEdits(*world);
        if (stream->settled(pos)) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    stream->cfg = keep;
    stream->changed.clear(); stream->sketchedLate.clear();
    light->recenter(pos, true);
    {
        std::vector<std::pair<ivec3, ivec3>> boxes;
        loadLightBlocks(*light, *lightStore, 1 << 30, boxes);
    }
    r->uploadLightVolume(*light);
    resetSunMaps(pos);
    if (getenv("VX_STREAM")) printf("[stream] jump to (%.0f %.0f %.0f) took %.2fs: %s\n", pos.x, pos.y, pos.z, glfwGetTime() - t0, stream->status().c_str());
}

bool Game::keyPressed(int key) {
    bool down = keyDown(key);
    bool pressed = down && !prevKeys[key];
    prevKeys[key] = down;
    return pressed;
}

void Game::burst(vec3 pos, int n, vec3 color, float speed, float emissive, float size, float life) {
    for (int i = 0; i < n && particles.size() < 4000; ++i) {
        vec3 d = normalize(vec3(frand(-1, 1), frand(-0.3f, 1), frand(-1, 1)) + vec3(1e-4f));
        particles.push_back({ pos + d * 0.05f, d * speed * frand(0.3f, 1.f), color * frand(0.7f, 1.2f), life * frand(0.5f, 1.f), life, size * frand(0.6f, 1.4f), emissive, 9.f });
    }
}

void Game::damageActor(Actor& a, float dmg, vec3 from, float knock, int foeKind) {
    if (!a.alive) return;
    if (&a == &player && (player.rollT >= 0 || overrideCam || choosing)) return;
    // the peace of the town holds both ways: its people cannot be harmed
    if (&a != &player && a.spot >= 0 && a.spot < (int)info->encounters.size() && info->encounters[a.spot].site == ES_TOWN) return;
    if (&a == &player) {
        if (foeKind != kNoRoll) { dmg = defendRoll(foeKind); if (dmg <= 0) return; }
        knock *= sheet().knockScale();
        if (dmg > 0) heroHurt();
    }
    if (&a == &player && hero == HERO_PRIEST && player.block > 0.5f) {       // a raised shield stops most of a blow from the front
        vec3 to = from - a.pos; to.y = 0;
        if (dot(to, to) > 1e-4f && dot(normalize(to), yawDir(player.yaw)) > 0.1f) {
            dmg *= 0.15f; knock *= 0.3f;
            audio::playAt(audio::A_SHIELD_BLOCK, a.pos + vec3(0, 1.2f, 0));
            burst(a.pos + vec3(0, 1.2f, 0) + yawDir(player.yaw) * 0.45f, 10, vec3(1.0f, 0.85f, 0.5f), 3.f, 4.f, 0.02f, 0.3f);
        }
    }
    const rpg::Creature* being = &a == &player ? nullptr : rpg::creatureOf(a.kind);
    if (partyOn && dmg > 0 && (&a != &player || foeKind != kNoRoll)) {       // blows are what a fight in turns is made of
        combat.quiet = false;
        if (!combat.on) { combat.provokedT = time; if (&a != &player && !a.aware) combat.partyStruckT = time; }
    }
    a.hp -= dmg;
    a.hurtT = 0.25f;
    if (dmg > 0) {       // heard: the wound, or the fall
        const bool heroic = a.kind == AK_PLAYER; const vec3 mouth = a.pos + vec3(0, defs[a.kind].height * 0.8f, 0);
        if (a.hp > 0) audio::playAt(heroic ? audio::A_HERO_HURT : audio::A_FOE_HURT, mouth); else audio::playAt(heroic ? audio::A_HERO_DOWN : audio::A_FOE_DIES, mouth);
    }
    a.aware = true;
    if (&a != &player) {             // struck: it fights back, and so do its fellows
        a.sleepT = 0;
        if (dmg > 0) rouse(a); else a.provoked = true;
        if (a.hp <= 0 && being && (being->traits & rpg::TR_RELENTLESS) && dice.die(20) + being->foe.mod[rpg::CON] >= 15) {
            a.hp = rpg::kHpScale;        // the dead thing will not lie down
            burst(a.pos + vec3(0, defs[a.kind].height * 0.6f, 0), 12, vec3(0.3f, 0.5f, 0.2f), 2.f, 1.f, 0.03f, 0.6f);
        }
    } else if (ail.stunT > 0.3f && dmg > 0) ail.stunT = std::min(ail.stunT, 0.3f);      // pain breaks sleep and stupor
    vec3 d = a.pos - from; d.y = 0;
    if (dot(d, d) > 1e-4f) { d = normalize(d); a.vel += d * knock; a.vel.y += knock * 0.25f; }
    struck(a, dmg, from, knock, foeKind);        // what is seen of it
    const ActorDef& def = defs[a.kind];
    vec3 c = a.pos + vec3(0, def.height * 0.6f, 0);
    vec3 col = a.kind >= AK_COUNT && !def.debrisMats.empty() ? materials()[def.debrisMats[(size_t)(frand() * (def.debrisMats.size() - 1))]].albedo * 0.8f : a.kind == AK_SKELETON ? vec3(0.8f, 0.78f, 0.65f) : (a.kind == AK_PLAYER ? vec3(0.5f, 0.02f, 0.02f) : (a.kind == AK_BAT ? vec3(0.12f, 0.08f, 0.08f) : vec3(0.15f, 0.3f, 0.05f)));
    for (int i = 0; i < 16 && particles.size() < 4000; ++i) {      // chips of it, most of them the way the blow went
        const vec3 v = normalize(vec3(frand(-1, 1), frand(-0.3f, 1), frand(-1, 1)) + vec3(1e-4f)) * frand(0.8f, 2.6f) + (knock > 0.1f ? a.feel.push * frand(0.5f, 4.5f) : vec3(0));
        particles.push_back({ c + v * 0.03f, v, col * frand(0.7f, 1.2f), frand(0.4f, 0.8f), 0.8f, frand(0.016f, 0.042f), 0, 11.f });
    }
    if (&a == &player) sinceDamage = 0;
    if (a.hp <= 0) {
        a.alive = false; a.deathT = 0; a.attackT = -1;
        if (&a != &player) {
            ++kills;
            dropTreasure(a);
            if (a.spot >= 0 && a.spot < (int)spots.size() && --spots[a.spot].alive <= 0) spots[a.spot].cleared = true;
            if (a.kind == AK_TROLL) { trollSlain = true; message = "THE CAVE TROLL IS SLAIN!"; messageT = 6; }
        } else if (partyOn) heroFalls();
        else { message = "YOU DIED - PRESS R TO RISE AGAIN"; messageT = 1e9f; }
    }
}

void Game::fireArrow(vec3 origin, vec3 dir, float speed, float damage, bool fromPlayer) {
    projectiles.push_back({ origin, normalize(dir) * speed, 0, fromPlayer, false, 10.f, damage });
    audio::playAt(audio::A_BOW_SHOT, origin);
}

void Game::explode(vec3 pos, float damage, int rule) {
    if (rule != 2) pendingCarves.push_back(pos);
    audio::playAt(audio::A_EXPLOSION, pos, rule == 2 ? 0.6f : 1.f);
    pendingIgnites.push_back(vec4(pos, rule == 2 ? 1.2f : 1.5f));
    burst(pos, rule == 2 ? 40 : 70, vec3(1.0f, 0.45f, 0.1f), rule == 2 ? 4.f : 7.f, 6.f, 0.045f, 0.9f);
    flashes.push_back({ pos, rule == 2 ? 9.f : 14.f, vec3(14, 6, 1.5f) });
    // The fireball spell burns all within its blast alike (the rules' near-sized cube, brought down to this game's
    // rooms); burning oil covers a close area and keeps burning three more rounds.
    const float reach = rule == 1 ? 3.6f : (rule == 2 ? rpg::kClose + 0.3f : 3.0f);
    int n = 0;
    auto hurt = [&](Actor& a) {
        if (!a.alive) return;
        float d = distance(a.pos + vec3(0, defs[a.kind].height * 0.5f, 0), pos) - (rule ? defs[a.kind].radius : 0.f);
        const rpg::Creature* c = &a == &player ? nullptr : rpg::creatureOf(a.kind);
        if (c && (c->traits & rpg::TR_FIREPROOF)) return;
        if (d >= reach) return;
        a.burnT = rpg::kRound; ++n;
        if (rule == 2 && &a != &player) { a.dotSides = 4; a.dotDice = 1; a.dotT = 3 * rpg::kRound + 0.5f; a.dotTick = rpg::kRound; }
        damageActor(a, rule && &a != &player ? damage : damage * (1.f - d / (reach + 0.2f)), pos, rule == 2 ? 1.f : 7.f);
    };
    for (auto& e : enemies) hurt(e);
    if (rule) {
        char b[96];
        snprintf(b, sizeof(b), rule == 1 ? "FIREBALL = %d TO %d IN THE BLAST" : "BURNING OIL  1D4 = %d TO %d, AND EACH ROUND FOR THREE MORE", (int)(damage / rpg::kHpScale), n);
        rollNote(b, vec3(1.0f, 0.9f, 0.6f));
    }
    if (distance(player.pos, pos) < 1.6f) hurt(player);
}

// The one creature a swing lands on: of those within reach in front of the hero, the one the blow is aimed at
// most directly, nearness deciding between two in the same line. One that means no harm is struck only when nobody
// else is in reach. In a fight in turns the marked foe goes before all others.
Actor* Game::swingTarget(float range) {
    const vec3 fw = yawDir(player.yaw);
    Actor* best = nullptr; float bestScore = 1e9f;
    for (auto& e : enemies) {
        if (!e.alive || e.removed) continue;
        const vec3 d = e.pos - player.pos;
        const float dist = length(vec2(d.x, d.z));
        if (dist > range + defs[e.kind].radius || std::fabs(d.y) > (defs[e.kind].flying ? 2.8f : 2.2f)) continue;
        const float facing = dist > 0.3f ? dot(vec3(d.x, 0, d.z) / dist, fw) : 1.f;
        if (facing < 0.35f) continue;
        float score = (1.f - facing) * 4.f + std::max(0.f, dist - defs[e.kind].radius) * 0.5f;
        if (foeCalm(e)) score += 100.f;
        if (combat.on && combat.hasTarget && distance(e.pos, combat.targetPos) <= 0.05f) score -= 1000.f;
        if (score < bestScore) { bestScore = score; best = &e; }
    }
    return best;
}

// The hammer breaks whatever it lands on: stone and masonry chip away in a fist-sized bite, wood splinters,
// earth is dented. Loose boulders come apart blow by blow, and walls can be tunnelled through.
void Game::smash(vec3 origin, vec3 dir) {
    RayHit h = world->raycast(origin, dir, 1.9f, false);
    if (!h.hit) return;
    if (opt.hasSmash) printf("[smash] bodies=%zu ", destruction.bodies.size());
    if (opt.hasSmash) printf("[smash] hit (%.2f %.2f %.2f) material %d class %d\n", h.pos.x, h.pos.y, h.pos.z, (int)h.mat, (int)cutClass(h.mat));
    CutClass cc = cutClass(h.mat);
    vec3 at = h.pos + dir * 0.07f;
    audio::playAt(cc == CC_STONE ? audio::A_BREAK_STONE : cc == CC_WOOD ? audio::A_CHOP_WOOD : cc == CC_SOIL ? audio::A_DIG_EARTH : audio::A_CUT_GRASS, h.pos);
    if (cc == CC_STONE) {
        destruction.cut(at, 6.5f, CUT_ALL, true);
        burst(h.pos, 14, materials()[h.mat].albedo, 3.5f, 0, 0.035f, 0.9f);
        burst(h.pos, 6, vec3(1.0f, 0.8f, 0.4f), 4.f, 5.f, 0.015f, 0.25f);
        burst(h.pos, 8, vec3(0.5f, 0.5f, 0.48f), 0.8f, 0, 0.07f, 1.1f);
    } else if (cc == CC_WOOD) destruction.cut(at, 7.5f, CUT_PLANT | CUT_LEAF | CUT_WOOD, true);
    else if (cc == CC_SOIL) destruction.cut(at, 7.f, CUT_PLANT | CUT_SOIL | CUT_STONE);
    else destruction.cut(h.pos, 6.f, CUT_PLANT | CUT_LEAF);
}

// Remove a rough sphere of voxels (the world is fully destructible).
void Game::carve(vec3 pos) {
    const float R = 0.75f;
    ivec3 c = ivec3(floor(pos * VOXELS_PER_METER));
    int rv = (int)(R * VOXELS_PER_METER);
    int debris = 0;
    for (int z = -rv; z <= rv; ++z) for (int y = -rv; y <= rv; ++y) for (int x = -rv; x <= rv; ++x) {
        float d2 = (float)(x * x + y * y + z * z);
        uint32_t hsh = ((uint32_t)x * 73856093u) ^ ((uint32_t)y * 19349663u) ^ ((uint32_t)z * 83492791u);
        float rr = rv * (0.8f + 0.2f * ((float)((hsh >> 8) & 255u) / 255.f));
        if (d2 > rr * rr) continue;
        ivec3 p = c + ivec3(x, y, z);
        if (p.y < 40) continue;
        uint8_t m = world->get(p.x, p.y, p.z);
        if (!m || matWater(m)) continue;
        world->set(p.x, p.y, p.z, 0);
        if (((x + y * 3 + z * 7) & 127) == 0 && debris < 160 && particles.size() < 4000) {
            vec3 wp = (vec3(p) + 0.5f) * VOXEL_SIZE;
            vec3 dir = normalize(wp - pos + vec3(0, 0.3f, 0) + vec3(1e-4f));
            particles.push_back({ wp, dir * frand(2, 8), materials()[m].albedo, frand(1.0f, 2.2f), 2.2f, frand(0.03f, 0.07f), 0, 14.f });
            ++debris;
        }
    }
    destruction.checkAround(pos, (float)rv);
}

// Nobody on foot can cross deep water: the sea and the middle of the great lakes. A ford, a moat or a river
// can be waded (up to about chest height). `p` is where the feet would be; the bed may lie lower still.
static bool tooDeep(const VoxelWorld& w, vec3 p) {
    const int kDeep = 56;        // 1.4 m
    ivec3 v = ivec3(floor(p * VOXELS_PER_METER));
    if (!matWater(w.get(v.x, v.y + 12, v.z))) return false;          // not even knee-deep here
    if (matWater(w.get(v.x, v.y + kDeep, v.z))) return true;
    for (int d = 1; d <= kDeep; ++d) {                               // the bed drops away: how far below the surface is it?
        uint8_t m = w.get(v.x, v.y - d, v.z);
        if (m && !matWater(m)) return false;
        if (matWater(w.get(v.x, v.y - d + kDeep, v.z))) return true;
    }
    return true;
}

// ---------------------------------------------------------------------------
void Game::moveActor(Actor& a, float dt) {
    const ActorDef& def = defs[a.kind];
    vec3 delta = vec3(a.vel.x, 0, a.vel.z) * dt;
    int steps = std::max(1, (int)std::ceil(length(delta) / 0.06f));
    vec3 stepv = delta / (float)steps;
    // Fallen debris can come to rest against a body (a chopped beam, say). Never leave an actor wedged:
    // while it overlaps something it may still move wherever it overlaps no more than it does now,
    // so it can always work its way out but never deeper in.
    int overlap = def.flying ? 0 : bodyOverlap(*world, a.pos, def.radius, def.height);
    bool wedged = overlap > 0;
    for (int i = 0; i < steps; ++i) {
        for (int axis = 0; axis < 2; ++axis) {
            vec3 np = a.pos;
            if (axis == 0) np.x += stepv.x; else np.z += stepv.z;
            np.x = clamp(np.x, 1.0f, world->dim.x * VOXEL_SIZE - 1.0f);
            np.z = clamp(np.z, 1.0f, world->dim.z * VOXEL_SIZE - 1.0f);
            float g;
            if (a.onGround && groundHeight(*world, np, def.radius, STEP_HEIGHT, 0.1f, g) && g > np.y) np.y = g;
            if (wedged) {
                int o2 = bodyOverlap(*world, np, def.radius, def.height);
                if (o2 > overlap) { if (axis == 0) a.vel.x *= 0.5f; else a.vel.z *= 0.5f; continue; }
                overlap = o2; wedged = o2 > 0;
            } else if (bodyBlocked(*world, np, def.radius, def.height)) { if (axis == 0) a.vel.x *= 0.5f; else a.vel.z *= 0.5f; continue; }
            if (!def.flying && !def.swims && tooDeep(*world, np) && !tooDeep(*world, a.pos)) { if (axis == 0) a.vel.x = 0; else a.vel.z = 0; continue; }
            a.pos = np;
        }
    }
    a.vel.y -= GRAVITY * dt;
    a.pos.y += a.vel.y * dt;
    float g;
    bool found = groundHeight(*world, a.pos, def.radius, a.onGround ? 0.3f : 0.12f, 0.6f, g);
    if (found && a.pos.y <= g + (a.onGround && a.vel.y <= 0 ? 0.3f : 0.0f)) {
        a.pos.y = g; a.vel.y = 0; a.onGround = true;
    } else a.onGround = false;
    if (a.vel.y > 0) {
        int hx = (int)std::floor(a.pos.x * VOXELS_PER_METER), hy = (int)std::floor((a.pos.y + def.height) * VOXELS_PER_METER), hz = (int)std::floor(a.pos.z * VOXELS_PER_METER);
        if (world->solid(hx, hy, hz)) a.vel.y = 0;
    }
    if (a.pos.y < 0.5f) { a.pos.y = 0.5f; a.vel.y = 0; a.onGround = true; }
    {   // wading: water drags at the legs and splashes
        ivec3 wv = ivec3(floor((a.pos + vec3(0, 0.3f, 0)) * VOXELS_PER_METER));
        if (matWater(world->get(wv.x, wv.y, wv.z))) {
            float k = std::max(0.f, 1.f - dt * 4.5f);
            float hs0 = length(vec2(a.vel.x, a.vel.z));
            a.vel.x *= k; a.vel.z *= k;
            if (hs0 > 1.0f && frand() < dt * 14.f && particles.size() < 4000) {
                float top = (std::floor(a.pos.y * VOXELS_PER_METER) + 1.f) * VOXEL_SIZE;
                for (int y = wv.y; y < wv.y + 80 && matWater(world->get(wv.x, y, wv.z)); ++y) top = (y + 1) * VOXEL_SIZE;
                vec3 sp(a.pos.x + frand(-0.25f, 0.25f), top + 0.02f, a.pos.z + frand(-0.25f, 0.25f));
                particles.push_back({ sp, vec3(frand(-1, 1), frand(1.2f, 2.6f), frand(-1, 1)), vec3(0.62f, 0.78f, 0.84f), frand(0.3f, 0.6f), 0.6f, frand(0.02f, 0.035f), 0, 9.f });
            }
        }
    }
    a.visualY += (a.pos.y - a.visualY) * std::min(1.f, dt * 18.f);
    if (std::fabs(a.pos.y - a.visualY) > 0.6f) a.visualY = a.pos.y;
    float hs = length(vec2(a.vel.x, a.vel.z));
    a.moveAmount = approach(a.moveAmount, clamp(hs / std::max(def.speed, 0.1f), 0.f, 1.4f), dt * 6.f);
    if (!defs[a.kind].flying) a.walkPhase += hs * dt * (def.creature >= 0 ? def.stride : (a.kind == AK_TROLL ? 2.2f : (a.kind == AK_GOBLIN ? 5.5f : 3.6f)));
}

void Game::updatePlayer(float dt) {
    const ActorDef& def = defs[AK_PLAYER];
    Actor& p = player;
    // What the hero aims along: the camera's view, or in a fight in turns the line to the marked foe.
    const bool turn = combat.on;
    aimPos = camPos; aimFwd = camFwd; aimYaw = camYaw;
    if (turn) {
        const vec3 eye = p.pos + vec3(0, 1.45f, 0);
        aimYaw = p.yaw; aimFwd = yawDir(p.yaw);
        if (Actor* t = combatTarget()) {
            vec3 d = t->pos + vec3(0, defs[t->kind].height * 0.6f, 0) - eye;
            if (length(d) > 0.05f) { aimFwd = normalize(d); aimYaw = std::atan2(d.x, d.z); }
        }
        aimPos = eye - aimFwd * 1.5f;
    } else if (old.on && !flyMode && !overrideCam) {
        // The old-school view: the hero aims at what the pointer is on; when the mouse turns the view instead, the way
        // the view looks (up the screen); with a gamepad the way the hero faces.
        const vec3 eye = p.pos + vec3(0, 1.45f, 0);
        aimYaw = opt.bot || (old.look && !old.pad) ? camYaw : p.yaw; aimFwd = yawDir(aimYaw);     // the mouse turning the view: up the screen
        if (old.pointer && old.aimOk && !opt.bot) {
            vec3 d = old.aimAt - eye;
            if (length(vec2(d.x, d.z)) > 0.3f) { aimFwd = normalize(d); aimYaw = std::atan2(d.x, d.z); }
        } else {                                 // no pointer: the nearest foe within 30 m and 30 degrees of that way
            float best = 30.f; const float yaw0 = aimYaw;
            for (auto& e : enemies) {
                if (!e.alive || e.removed || foeCalm(e) || e.keeper || (!e.aware && !old.look)) continue;
                const vec3 d = e.pos + vec3(0, defs[e.kind].height * 0.6f, 0) - eye;
                const float len = length(d);
                if (len < 0.3f || len > best || std::fabs(wrapAngle(std::atan2(d.x, d.z) - yaw0)) > (e.aware ? 0.52f : 0.21f)) continue;
                if (!e.aware && world->raycast(eye, d / len, std::max(0.1f, len - defs[e.kind].radius - 0.3f), true).hit) continue;     // one that has not noticed the hero: nearly straight ahead and in sight
                best = len; aimFwd = d / len; aimYaw = std::atan2(d.x, d.z);
            }
            old.mark = eye + aimFwd * (best < 30.f ? best : 4.f);
        }
        aimPos = eye - aimFwd * 1.5f;
    }
    bool lmb = actDown(input::ATTACK);
    bool rmb = actDown(input::AIM);
    if (oldPointer() && (old.overWin || old.dragging)) lmb = rmb = false;      // a click on the status window is not a blow
    if (!p.alive) {
        p.deathT += dt;
        p.vel.x *= 0.9f; p.vel.z *= 0.9f;
        moveActor(p, dt);
        bool wiped = !combat.on;                 // in a party the others carry on; R is for when all four are down
        if (partyOn) for (int h = 0; h < HERO_COUNT; ++h) wiped = wiped && !heroUp(h);
        if (!wiped) { prevLmb = lmb; prevRmb = rmb; return; }
        if (keyPressed(GLFW_KEY_R) || actPressed(input::INTERACT) || (opt.bot && p.deathT > 3.f)) { vec3 at = p.pos; respawnPlayer(); if (opt.bot) { player.pos = at; player.visualY = at.y; ++botDeaths; } message.clear(); messageT = 0; }
        prevLmb = lmb; prevRmb = rmb;
        return;
    }
    if (camp.asleep || camp.lie > 0.5f) {              // asleep, or getting up
        p.vel.x = 0; p.vel.z = 0; p.attackT = -1; p.draw = 0;
        moveActor(p, dt);
        prevLmb = lmb; prevRmb = rmb;
        return;
    }
    // In town a click on one of the keepers talks to them: it opens their service, and no blow is struck.
    if (Actor* k = (mouseCaptured || opt.bot || oldPointer()) && !flyMode && !overrideCam && !combat.on ? keeperAimed() : nullptr) {
        keeperHint = k->keeper; keeperHintT = time;
        if ((lmb && !prevLmb) || (rmb && !prevRmb) || actPressed(input::INTERACT)) { p.draw = 0; p.vel.x = p.vel.z = 0; openService(k->keeper); prevLmb = prevRmb = true; return; }
        lmb = rmb = false;
    }
    vec3 f = yawDir(camYaw), right = cross(f, UP);
    vec3 wish(0);
    if (!flyMode && !overrideCam) {
        if (actDown(input::MOVE_FWD)) wish += f;
        if (actDown(input::MOVE_BACK)) wish -= f;
        if (actDown(input::MOVE_RIGHT)) wish += right;
        if (actDown(input::MOVE_LEFT)) wish -= right;
        const vec2 stick = input::moveStick();            // a gamepad's left stick walks
        wish += f * stick.y + right * stick.x;
    }
    bool jumpKey = actPressed(input::JUMP), fireKey = actPressed(input::QUICK);
    if (opt.bot && !flyMode && !overrideCam) botInput(wish, lmb, rmb, jumpKey, fireKey);
    static const float duelEvery = [] { const char* d = getenv("VX_DUEL"); float m = 0, e = 0; return d && sscanf(d, "%*[^,],%f,%f", &m, &e) == 2 ? e : 0.f; }();
    if (duelEvery > 0) lmb = lmb || std::fmod(time, duelEvery) < 0.1f;      // test hook, see spawnAll
    if (ail.pullT > 0) { vec3 to = ail.pullTo - p.pos; to.y = 0; if (length(to) > 0.8f) wish = normalize(to); jumpKey = false; }     // drawn by a song
    if (ail.stunT > 0) { wish = vec3(0); lmb = rmb = jumpKey = fireKey = false; }                                               // cannot move a limb
    if (turn) {          // a turn: one action and a move of "near", or two moves and no action
        if (combat.moved >= (combat.acted ? rpg::kNear : 2 * rpg::kNear)) wish = vec3(0);
        if (combat.acted || combat.moved > rpg::kNear) { lmb = rmb = fireKey = false; prevRmb = false; if (p.attackT < 0) p.draw = 0; }
    }
    if (opt.chop) {      // destruction test: stand in front of the nearest trunk and keep swinging
        if (!chopFound) {
            float best = 1e9f;
            for (int i = 0; i < 96; ++i) {
                float a = i / 96.f * 6.2832f;
                RayHit h = world->raycast(p.pos + vec3(0, 1.0f, 0), yawDir(a), 14.f, true);
                if (h.hit && cutClass(h.mat) == CC_WOOD && h.t < best) { best = h.t; chopYaw = a; chopStand = h.pos - yawDir(a) * 1.15f; }
            }
            chopFound = best < 1e8f;
            if (chopFound) { p.pos = vec3(chopStand.x, p.pos.y + 0.5f, chopStand.z); p.visualY = p.pos.y; printf("[chop] tree at %.1f m, standing at (%.1f %.1f %.1f)\n", best, p.pos.x, p.pos.y, p.pos.z); }
        }
        p.yaw = chopYaw;
        if (!flyMode) { camYaw = chopYaw; camPitch = -0.12f; }
        shotT -= dt;
        bool big = false;
        for (auto& b : destruction.bodies) big = big || b.vox.size() > 50000;
        if ((big || shotRequest > 0) && shotT <= 0) { ++shotRequest; shotT = 0.45f; }
        wish = vec3(0);
        lmb = std::fmod(time, 0.12f) < 0.06f;
        chopLogT -= dt;
        if (chopLogT <= 0) {
            chopLogT = 1.f;
            printf("[chop] t=%.1f bodies=%zu", time, destruction.bodies.size());
            for (auto& b : destruction.bodies) printf(" [%zu vox pos=(%.1f %.1f %.1f) hinge=%d theta=%.2f |v|=%.2f |w|=%.2f %s]", b.vox.size(), b.pos.x, b.pos.y, b.pos.z, (int)b.hinge, b.theta, length(b.vel), length(b.angVel), b.stamping ? "stamping" : "");
            printf(" hp=%.0f bricks=%zu\n", p.hp, world->brickCount());
        }
    }
    bool moving = dot(wish, wish) > 0.01f;
    if (moving) wish = normalize(wish);
    const bool hasBow = hero == HERO_KNIGHT || hero == HERO_THIEF;
    bool aiming = rmb && hasBow && !flyMode && !overrideCam && p.rollT < 0;
    bool blocking = rmb && hero == HERO_PRIEST && !flyMode && !overrideCam && p.rollT < 0 && p.attackT < 0;
    p.block = approach(p.block, blocking ? 1.f : 0.f, dt * 9.f);
    if (hero == HERO_WIZARD && rmb && !prevRmb) fireKey = true;                  // the wizard's right hand casts the second spell on the bar
    bool sprint = actDown(input::SPRINT) && !aiming && !turn;
    float speed = def.speed * (aiming || blocking ? 0.5f : (sprint ? 1.5f : 1.f)) * (p.attackT >= 0 ? (hero == HERO_THIEF ? 0.8f : 0.45f) : 1.f) * (ail.slowT > 0 ? 0.45f : 1.f);

    // lava burns whoever stands on it
    if (p.alive && p.onGround && !flyMode) {
        ivec3 lv = ivec3(floor((p.pos - vec3(0, 0.03f, 0)) * VOXELS_PER_METER));
        uint8_t lm = world->get(lv.x, lv.y, lv.z);
        lavaT = (lm == Mat::Lava || lm == Mat::LavaCrust) ? lavaT + dt : 0.f;
        if (lavaT > 0.35f) { lavaT = 0; damageActor(p, 3.f, p.pos - vec3(0, 1, 0), 0.f); }
    }
    // whoever falls into the Deep of a dwarven city is lost
    if (p.alive && !flyMode && !overrideCam) for (size_t i = 0; i + 2 < info->voids.size(); i += 3) {
        const vec3 a = info->voids[i], b = info->voids[i + 1];
        if (p.pos.x > a.x && p.pos.x < b.x && p.pos.z > a.z && p.pos.z < b.z && p.pos.y < info->voids[i + 2].y + 0.4f) damageActor(p, 1000.f, p.pos + vec3(0, 1, 0), 0.f);
    }
    if (p.rollT >= 0) {
        p.rollT += dt;
        p.vel.x = p.rollDir.x * 8.5f * kFigurePace; p.vel.z = p.rollDir.z * 8.5f * kFigurePace;
        if (p.rollT > kRollTime) p.rollT = -1;
    } else {
        vec3 target = wish * speed;
        float acc = p.onGround ? 14.f : 4.f;
        p.vel.x += (target.x - p.vel.x) * std::min(1.f, acc * dt);
        p.vel.z += (target.z - p.vel.z) * std::min(1.f, acc * dt);
        if (!flyMode && !overrideCam) {
            if (jumpKey && p.onGround) { p.vel.y = 6.2f; p.onGround = false; }
            if (actPressed(input::DODGE) && p.onGround && p.cooldown <= 0 && !turn) {
                p.rollT = 0; p.rollDir = moving ? wish : yawDir(p.yaw); p.attackT = -1; p.cooldown = 0.5f;
                audio::playAt(audio::A_DODGE, p.pos);
            }
        }
    }
    // facing
    if (fpView() && !opt.chop) p.yaw = turnToward(p.yaw, camYaw, dt * 20.f);       // in first person the body faces where you look
    else if (aiming || blocking || p.attackT >= 0) p.yaw = turnToward(p.yaw, aimYaw, dt * 14.f);
    else if (moving) p.yaw = turnToward(p.yaw, std::atan2(wish.x, wish.z), dt * 12.f);

    p.cooldown = std::max(0.f, p.cooldown - dt);
    fireCooldown = std::max(0.f, fireCooldown - dt);
    bool canAct = (!flyMode && !overrideCam && p.rollT < 0 && (mouseCaptured || opt.bot || oldPointer())) || opt.chop;

    // ---- melee ----
    if (canAct && lmb && (!prevLmb || hero == HERO_WIZARD || hero == HERO_THIEF) && !aiming && !blocking && p.attackT < 0 && p.cooldown <= 0) {
        p.attackT = 0; p.attackHitDone = false; p.attackSide = -p.attackSide;
        if (turn) combat.acted = true;
        audio::playAt(audio::A_SWING, p.pos + vec3(0, 1.2f, 0));
    }
    if (p.attackT >= 0) {
        p.attackT += dt;
        if (!p.attackHitDone && p.attackT >= def.attackHit) {
            p.attackHitDone = true;
            bool any = false;
            const bool missile = hero == HERO_WIZARD && sheet().knows(rpg::SP_MAGIC_MISSILE) && lostT[rpg::SP_MAGIC_MISSILE] <= 0;
            if (missile) {                   // the staff hand casts magic missile, each one a casting roll; with the spell lost the staff is only a stick
                readyT[rpg::SP_MAGIC_MISSILE] = 0;
                castSpell(rpg::SP_MAGIC_MISSILE);
                any = true;
            } else
            // One swing is one attack on one creature, however many stand in its reach.
            if (Actor* e = swingTarget(def.meleeRange)) {
                const bool backstab = hero == HERO_THIEF && !e->aware;          // an unseen blade strikes deep
                any = true;
                if (heroStrikes(*e, rpg::ACT_MELEE, backstab, p.pos, e->kind == AK_TROLL ? 1.f : (hero == HERO_PRIEST ? 8.f : (hero == HERO_THIEF ? 2.f : 4.5f)))) {
                    if (backstab) { message = "BACKSTAB!"; messageT = 1.2f; }
                    burst(e->pos + vec3(0, defs[e->kind].height * 0.65f, 0), 8, vec3(1.0f, 0.8f, 0.4f), 4.f, 4.f, 0.02f, 0.3f);
                }
            }
            if (opt.chop && ++chopMiss >= 2) { chopFound = false; chopMiss = 0; }   // nothing left in reach: find the trunk again
            // The blade sweeps an arc and cuts what it meets: grass and leaves fall, wood is notched,
            // soil is scraped. Stone only throws sparks. Looking up or down aims the stroke.
            if (worldWritable && hero == HERO_PRIEST) {
                float dy = clamp(aimFwd.y, -0.85f, 0.45f), ch = std::sqrt(1.f - dy * dy);
                smash(p.pos + vec3(0, 1.15f, 0), vec3(std::sin(p.yaw) * ch, dy, std::cos(p.yaw) * ch));
            } else if (worldWritable && hero != HERO_WIZARD) {
                float dy = opt.chop ? -0.12f : clamp(aimFwd.y, -0.85f, 0.45f), ch = std::sqrt(1.f - dy * dy);
                vec3 origin = p.pos + vec3(0, 1.15f, 0);
                bool sparks = false;
                int cutWhat = CC_AIR;          // the hardest thing the stroke met decides what is heard
                for (int k = -3; k <= 3; ++k) {
                    float a = p.yaw + 0.17f * k;
                    vec3 dir(std::sin(a) * ch, dy, std::cos(a) * ch);
                    CutClass cc = destruction.slash(origin, dir, 1.75f, k == 0 ? 3.6f : 3.1f);
                    if (cc == CC_WOOD) chopMiss = -1;
                    if (cc == CC_WOOD || (cc == CC_STONE && cutWhat != CC_WOOD) || (cc == CC_SOIL && cutWhat != CC_WOOD && cutWhat != CC_STONE) || cutWhat == CC_AIR) cutWhat = cc;
                    if (cc == CC_STONE && !sparks && !any) {
                        RayHit h = world->raycast(origin, dir, 1.9f, true);
                        if (h.hit) burst(h.pos, 10, vec3(1.0f, 0.75f, 0.35f), 3.f, 5.f, 0.02f, 0.35f);
                        sparks = true;
                    }
                }
                if (cutWhat != CC_AIR && !(cutWhat == CC_STONE && any)) {
                    if (cutWhat == CC_WOOD || cutWhat == CC_STONE) { holdBlow(p, 0.05f); jolt(-yawDir(p.yaw), 0.6f); }      // it bites, or rings off
                    const vec3 at = origin + vec3(std::sin(p.yaw) * ch, dy, std::cos(p.yaw) * ch) * 1.2f;
                    audio::playAt(cutWhat == CC_WOOD ? audio::A_CHOP_WOOD : cutWhat == CC_STONE ? audio::A_STONE_SPARK : cutWhat == CC_SOIL ? audio::A_DIG_EARTH : audio::A_CUT_GRASS, at);
                }
            }
        }
        if (p.attackT >= def.attackTime) { p.attackT = -1; p.cooldown = def.attackCooldown; }
    }
    // ---- bow ----
    if (aiming) p.draw = std::min(1.f, p.draw + dt / (hero == HERO_THIEF ? 0.36f : 0.55f));
    else {
        if (prevRmb && p.draw > 0.3f && canAct) {
            vec3 aimDir = aimFwd;
            RayHit h = world->raycast(aimPos + aimFwd * 1.5f, aimFwd, 90.f, true);
            vec3 target = h.hit ? h.pos : aimPos + aimFwd * 90.f;
            for (auto& e : enemies) {   // prefer an enemy under the crosshair
                if (!e.alive) continue;
                vec3 c = e.pos + vec3(0, defs[e.kind].height * 0.6f, 0);
                float along = dot(c - aimPos, aimFwd);
                if (along < 1 || along > (h.hit ? h.t + 1.5f : 90.f)) continue;
                if (length(c - (aimPos + aimFwd * along)) < defs[e.kind].radius + 0.35f) { target = aimPos + aimFwd * along; break; }
            }
            vec3 origin = p.pos + vec3(0, 1.45f, 0) + yawDir(p.yaw) * 0.5f;
            float sp = 26.f + 20.f * p.draw;
            vec3 d = target - origin;
            float tt = length(d) / sp;
            d.y += 0.5f * 9.8f * tt * tt;      // compensate for drop
            if (takeArrows(1)) { fireArrow(origin, d, sp, 0.f, true); if (turn) combat.acted = true; }       // the dice are rolled when it arrives
        }
        p.draw = 0;
    }
    // ---- the hot bar: class abilities and spells ----
    updateAbilities(dt, canAct && !(turn && (combat.acted || combat.moved > rpg::kNear)), fireKey);
    moveActor(p, dt);
    p.hurtT = std::max(0.f, p.hurtT - dt);
    sinceDamage += dt;
    if (sinceDamage > 6.f && !turn) p.hp = std::min(def.maxHp, p.hp + dt * 4.f);
    prevLmb = lmb; prevRmb = rmb;
}

// Automated player used by --bot: walks the path into the cave and fights whatever it meets
// with all three attacks. It exists to exercise the gameplay systems without a human.
void Game::botInput(vec3& wish, bool& lmb, bool& rmb, bool& jump, bool& fire) {
    // The routes follow the land the seed produced: the path into the caves and down to the troll's lair, or with
    // --bot dungeon in at the abbey door, down the stair in the chancel and through all three levels to the deep hall.
    const std::vector<vec3>& routeV = opt.botRoute == 3 ? info->botTowerRoute : opt.botRoute == 2 ? info->botCityRoute : opt.botRoute == 1 ? info->botDungeonRoute : info->botCaveRoute;
    static const std::vector<vec3> given = [] {         // test hook: VX_BOT_ROUTE="x,y,z;x,y,z;..." (meters) is walked instead
        std::vector<vec3> r; vec3 q; int n = 0;
        for (const char* c = getenv("VX_BOT_ROUTE"); c && sscanf(c, "%f,%f,%f%n", &q.x, &q.y, &q.z, &n) == 3; c += n + (c[n] == ';')) r.push_back(q);
        return r;
    }();
    const vec3* route = given.empty() ? routeV.data() : given.data();
    const int nRoute = given.empty() ? (int)routeV.size() : (int)given.size();
    if (combat.on) { botCombat(wish, lmb, rmb, jump, fire); prevLmb = prevLmb && lmb; return; }
    Actor& p = player;
    Actor* tgt = nullptr; float best = 16.f;
    for (auto& e : enemies) {
        if (!e.alive || heroSafe) continue;
        // leave alone what leaves the hero alone: townsfolk, gentle creatures and bands that did not turn hostile
        if (e.spot >= 0 && e.spot < (int)info->encounters.size() && info->encounters[e.spot].site == ES_TOWN) continue;
        if (!e.aware && foeCalm(e)) continue;
        if (botSkipFliersT > 0 && defs[e.kind].flying && e.pos.y - p.pos.y > 2.0f) continue;      // shot at it long enough: walk on
        float d = distance(e.pos, p.pos);
        if (d < best && (e.aware || d < 9.f)) {
            if (d > 3.f) {      // only chase what can be seen: rock in the way means there is no straight path either
                vec3 from = p.pos + vec3(0, 1.4f, 0), to = e.pos + vec3(0, defs[e.kind].height * 0.6f, 0);
                RayHit h = world->raycast(from, normalize(to - from), length(to - from), true);
                if (h.hit && h.t < length(to - from) - 0.4f) continue;
            }
            best = d; tgt = &e;
        }
    }
    lmb = rmb = fire = false;
    botSkipFliersT = std::max(0.f, botSkipFliersT - 1.f / 90.f);
    vec3 goal;
    if (tgt) {
        goal = tgt->pos;
        vec3 aim = tgt->pos + vec3(0, defs[tgt->kind].height * 0.6f, 0) - camPos;
        camYaw = turnToward(camYaw, std::atan2(aim.x, aim.z), 0.2f);
        camPitch = std::asin(clamp(normalize(aim).y, -0.9f, 0.9f));
        float reach = defs[AK_PLAYER].meleeRange + defs[tgt->kind].radius - 0.5f;
        bool overhead = defs[tgt->kind].flying && tgt->pos.y - p.pos.y > 2.0f;      // out of the sword's reach: shoot it
        if (overhead && (botOverT += 1.f / 90.f) > 6.f) { botOverT = 0; botSkipFliersT = 15.f; }
        if (overhead || (botBlockedT > 1.5f && best > 2.5f)) { rmb = std::fmod(time, 1.2f) < 0.9f; goal = p.pos; }   // cannot get there: shoot
        else if (best < reach) { lmb = std::fmod(time, 0.5f) < 0.25f; goal = p.pos; }
        else if (best > 7.f && fireCooldown <= 0) fire = true;
        else if (best > 4.5f && fireCooldown > 0.3f) { rmb = std::fmod(time, 1.2f) < 0.9f; }
    } else {
        if (botWaypoint < nRoute) {
            goal = route[botWaypoint];
            auto flat = [&](int i) { return length(vec2(route[i].x - p.pos.x, route[i].z - p.pos.z)); };
            // a fight can carry the player past a waypoint (down a ledge, say): carry on from the nearer one
            if (flat(botWaypoint) < (opt.botRoute == 1 || opt.botRoute == 3 ? 0.9f : 1.6f) || (opt.botRoute == 0 && botWaypoint + 1 < nRoute && flat(botWaypoint + 1) < flat(botWaypoint) && (route[botWaypoint + 1].y == route[0].y || std::fabs(route[botWaypoint + 1].y - p.pos.y) < 1.0f))) ++botWaypoint;   // not a point on the level below
            if (botWaypoint < nRoute) goal = route[botWaypoint];
        } else goal = p.pos;
        vec3 d = goal - p.pos;
        if (length(vec2(d.x, d.z)) > 0.1f) camYaw = turnToward(camYaw, std::atan2(d.x, d.z), 0.08f);
        camPitch = approach(camPitch, -0.15f, 0.02f);
    }
    vec3 d = goal - p.pos; d.y = 0;
    if (length(d) > 0.3f && !rmb) wish = normalize(d);
    // hop when stuck
    botStuckT += 1.f / 90.f;
    if (botStuckT > 0.5f) {
        bool still = length(vec2(p.pos.x - botLastPos.x, p.pos.z - botLastPos.z)) < 0.3f;
        botHop = still && length(d) > 0.5f;
        botBlockedT = (still && length(d) > 0.5f && botBlockedT < 6.f) ? botBlockedT + 0.5f : 0.f;   // blocked on the way to something; after a volley, try walking again
        botRouteT = (!tgt && still && length(d) > 0.5f) ? botRouteT + 0.5f : 0.f;
        if (botRouteT > 4.f && (opt.botRoute == 1 || opt.botRoute == 3) && botWaypoint > 0) {
            // A fight can pull the bot off a route that runs under itself. It is a test harness: put it back on the route.
            vec3 at = route[botWaypoint - 1];
            for (float y = p.pos.y + 3.f; y > p.pos.y - 3.f; y -= 0.5f) {      // (the land has been lifted since this was written for heights under 15 m)
                float g;
                vec3 q(at.x, y, at.z);
                if (groundHeight(*world, q, 0.2f, 0.3f, 0.6f, g) && std::fabs(g - p.pos.y) < 1.6f && !bodyBlocked(*world, vec3(at.x, g, at.z), 0.3f, 1.8f)) { p.pos = vec3(at.x, g, at.z); p.visualY = g; break; }
            }
            printf("[bot] rejoined the route at waypoint %d\n", botWaypoint - 1);
            botRouteT = 0;
        } else if (botRouteT > 4.f && botWaypoint + 1 < nRoute) { ++botWaypoint; botRouteT = 0; }   // this waypoint cannot be reached from here
        if (getenv("VX_ROUTE") && !tgt && botRouteT > 1.4f && botRouteT < 2.1f) {
            printf("[probe] at (%.2f %.2f %.2f) wp %d goal (%.1f %.1f %.1f)\n", p.pos.x, p.pos.y, p.pos.z, botWaypoint, goal.x, goal.y, goal.z);
            vec3 dir = length(d) > 0.01f ? normalize(d) : vec3(1, 0, 0);
            for (float t = 0.25f; t <= 3.01f; t += 0.25f) {
                vec3 q = p.pos + dir * t; float g = -1; bool ok = groundHeight(*world, q + vec3(0, 1.0f, 0), 0.2f, 0.5f, 4.f, g);
                ivec3 v = ivec3(floor((vec3(q.x, g + 0.2f, q.z)) * VOXELS_PER_METER));
                printf("[probe]   %.2f m: ground %s %.2f blocked %d mat %d\n", t, ok ? "y" : "n", g, ok ? (int)bodyBlocked(*world, vec3(q.x, g, q.z), 0.3f, 1.8f) : -1, ok ? (int)world->get(v.x, v.y, v.z) : -1);
            }
        }
        botLastPos = p.pos; botStuckT = 0;
    }
    if (botHop && p.onGround) { jump = true; botHop = false; }
    prevLmb = prevLmb && lmb;
}

void Game::updateEnemy(Actor& a, float dt) {
    const ActorDef& def = defs[a.kind];
    a.hurtT = std::max(0.f, a.hurtT - dt);
    a.cooldown = std::max(0.f, a.cooldown - dt);
    foeUpkeep(a, dt);
    if (!a.alive) {
        a.deathT += dt;
        a.vel.x *= 0.9f; a.vel.z *= 0.9f;
        moveActor(a, dt);
        if (a.deathT > 1.6f && !a.removed) {
            a.removed = true;
            int n = a.kind == AK_TROLL ? 220 : (a.kind == AK_BAT ? 26 : (a.kind >= AK_COUNT ? clamp((int)(def.height * def.radius * 220.f), 16, 160) : 70));
            for (int i = 0; i < n && particles.size() < 4000; ++i) {
                uint8_t m = def.debrisMats.empty() ? (uint8_t)Mat::Bone : def.debrisMats[(size_t)(frand() * (def.debrisMats.size() - 1))];
                vec3 pp = a.pos + vec3(frand(-1, 1) * def.height * 0.4f, frand(0.05f, 0.4f), frand(-1, 1) * def.height * 0.4f);
                particles.push_back({ pp, vec3(frand(-1.5f, 1.5f), frand(1, 4), frand(-1.5f, 1.5f)), materials()[m].albedo, frand(1.5f, 3.f), 3.f, frand(0.03f, 0.06f), 0, 12.f });
            }
        }
        return;
    }
    if (a.keeper) {                        // a keeper stands at their work and looks at whoever comes in
        vec3 to = player.pos - a.pos;
        const float want = length(vec2(to.x, to.z)) < 9.f && std::fabs(to.y) < 2.5f && player.alive ? std::atan2(to.x, to.z) : a.wanderYaw;
        a.yaw = turnToward(a.yaw, want, dt * 4.f);
        a.pos.x = a.home.x; a.pos.z = a.home.z; a.vel.x = a.vel.z = 0; a.aware = false; a.moveAmount = 0;
        moveActor(a, dt);
        return;
    }
    if (foeHelpless(a, dt)) return;
    a.trickT = std::max(0.f, a.trickT - dt); a.hideT = std::max(0.f, a.hideT - dt);
    const rpg::Creature* being = def.creature >= 0 ? &rpg::creature(def.creature) : nullptr;
    a.watchT = std::max(0.f, a.watchT - dt);
    if (heroSafe) a.aware = false;
    const bool lurks = being && (being->traits & (rpg::TR_STATUE | rpg::TR_AMBUSH | rpg::TR_ROOTED));
    if (def.swims) { updateSwimmer(a, dt); return; }
    if (def.flying) { updateBat(a, dt); return; }
    vec3 eye = a.pos + vec3(0, def.height * 0.85f, 0);
    vec3 target = player.pos + vec3(0, 1.2f, 0);
    vec3 to = player.pos - a.pos;
    float dist = length(to);
    float flat = length(vec2(to.x, to.z));
    bool playerOk = player.alive && !overrideCam && !flyMode && magic.hiddenT <= 0;
    a.aiTimer -= dt;
    bool los = false;
    if (playerOk && dist < 26.f) {
        if (a.aiTimer <= 0 || a.aware) {
            RayHit h = world->raycast(eye, target - eye, distance(eye, target), true);
            los = !h.hit;
        }
        if (a.aiTimer <= 0) {
            a.aiTimer = 0.25f;
            if (los) takeStock(a, dist, a.notice * std::min(rpg::attackReach(a.provoked ? std::max<int>(a.mood, rpg::DS_HOSTILE) : a.mood), lurks ? (being->traits & rpg::TR_STATUE ? 4.5f : 8.f) : 99.f));
            if (a.aware && dist > 30.f) a.aware = false;
        }
    } else if (!playerOk) a.aware = false;

    vec3 wish(0);
    float speed = def.speed;
    if (a.aware && playerOk) {
        float want = std::atan2(to.x, to.z);
        vec3 dir = flat > 1e-3f ? vec3(to.x, 0, to.z) / flat : vec3(0);
        if (being && creatureThinks(a, dt, los, flat, to, wish, speed)) {
        } else if (def.ranged) {
            a.yaw = turnToward(a.yaw, want, dt * 6.f);
            if (flat < 5.5f) wish = -dir;
            else if (flat > 15.f || !los) wish = dir;
            if (a.attackT < 0 && a.cooldown <= 0 && los && flat < 24.f && dot(wish, wish) < 0.01f) { a.attackT = 0; a.attackHitDone = false; audio::playAt(audio::A_FOE_ATTACK, a.pos + vec3(0, 1.f, 0)); }
            if (a.attackT >= 0) {
                wish = vec3(0);
                a.attackT += dt;
                a.draw = clamp(a.attackT / def.attackHit, 0.f, 1.f);
                if (!a.attackHitDone && a.attackT >= def.attackHit) {
                    a.attackHitDone = true;
                    vec3 origin = a.pos + vec3(0, def.shoulderY, 0) + yawDir(a.yaw) * 0.5f;
                    vec3 tp = player.pos + vec3(0, 1.1f, 0) + vec3(player.vel.x, 0, player.vel.z) * (flat / 26.f) * 0.7f;
                    vec3 d = tp - origin;
                    float L = length(vec2(d.x, d.z)), v = 26.f, gg = 9.8f;
                    float disc = v * v * v * v - gg * (gg * L * L + 2 * d.y * v * v);
                    float ang = disc > 0 ? std::atan((v * v - std::sqrt(disc)) / (gg * std::max(L, 0.1f))) : 0.6f;
                    vec3 fdir = normalize(vec3(d.x, 0, d.z) + vec3(1e-5f, 0, 0));
                    vec3 shot = fdir * std::cos(ang) + UP * std::sin(ang);
                    shot += vec3(frand(-1, 1), frand(-1, 1), frand(-1, 1)) * 0.025f;
                    fireArrow(origin, shot, v, def.meleeDamage, false);
                }
                if (a.attackT >= def.attackTime) { a.attackT = -1; a.cooldown = def.attackCooldown; a.draw = 0; }
            }
        } else {
            if (a.attackT < 0) {
                a.yaw = turnToward(a.yaw, want, dt * 7.f);
                if (flat > def.meleeRange * 0.75f) wish = dir;
                else if (a.cooldown <= 0 && std::fabs(to.y) < 2.0f) { a.attackT = 0; a.attackHitDone = false; a.attackSide = -a.attackSide; audio::playAt(audio::A_FOE_ATTACK, a.pos + vec3(0, 1.f, 0)); }
            } else {
                a.attackT += dt;
                if (!a.attackHitDone && a.attackT >= def.attackHit) {
                    a.attackHitDone = true;
                    vec3 fw = yawDir(a.yaw);
                    if (flat < def.meleeRange * 1.15f + 0.3f && std::fabs(to.y) < 2.2f && (flat < 0.4f || dot(vec3(to.x, 0, to.z) / flat, fw) > 0.3f)) {
                        float before = player.hp;
                        damageActor(player, def.meleeDamage, a.pos, a.kind == AK_TROLL ? 9.f : 3.f, a.kind);
                        if (being) creatureTouch(a, before);
                    }
                    if (a.kind == AK_TROLL) {
                        vec3 hitp = a.pos + fw * 2.0f;
                        burst(hitp + vec3(0, 0.1f, 0), 40, vec3(0.3f, 0.28f, 0.25f), 4.f, 0, 0.05f, 1.0f);
                    }
                }
                if (a.attackT >= def.attackTime) { a.attackT = -1; a.cooldown = def.attackCooldown * frand(0.8f, 1.3f) * (a.raged ? 0.6f : 1.f); }
            }
        }
        if (a.fleeT > 0) { wish = -dir; a.yaw = turnToward(a.yaw, want + 3.14159f, dt * 7.f); }      // turned: it runs
        // getting around obstacles
        if (dot(wish, wish) > 0.01f) {
            a.stuckT += dt;
            if (a.stuckT > 0.5f) {
                if (distance(a.pos, a.lastPos) < 0.2f) { a.strafeT = 0.9f; a.strafeDir = frand() < 0.5f ? -1.f : 1.f; if (a.onGround) a.vel.y = 5.5f; }
                a.lastPos = a.pos; a.stuckT = 0;
            }
            if (a.strafeT > 0) { a.strafeT -= dt; wish = normalize(wish + cross(wish, UP) * a.strafeDir * 1.6f); }
        }
    } else {
        // idle wander near home
        if (frand() < dt * 0.35f) a.wanderYaw = frand(0, 6.28f);
        vec3 hd = a.home - a.pos; hd.y = 0;
        if (length(hd) > 4.f) a.wanderYaw = std::atan2(hd.x, hd.z);
        if (a.watchT > 0 && playerOk) {                 // it leaves the hero alone, but not out of its sight
            a.yaw = turnToward(a.yaw, std::atan2(to.x, to.z), dt * 5.f);
            if (a.mood == rpg::DS_NEUTRAL && flat < 4.5f && flat > 0.1f && length(hd) < 9.f && !lurks) { wish = -vec3(to.x, 0, to.z) / flat; speed *= 0.45f; }     // and gives way
        } else if (std::fmod(time + a.home.x, 7.f) < 2.5f && !lurks) { wish = yawDir(a.wanderYaw); speed *= 0.3f; a.yaw = turnToward(a.yaw, a.wanderYaw, dt * 3.f); }
        a.attackT = -1; a.draw = 0;
    }
    vec3 tv = wish * speed;
    float acc = a.onGround ? 10.f : 2.f;
    a.vel.x += (tv.x - a.vel.x) * std::min(1.f, acc * dt);
    a.vel.z += (tv.z - a.vel.z) * std::min(1.f, acc * dt);
    moveActor(a, dt);
}

// Bats circle their roost until they notice the player, then harry them: hover out of reach,
// swoop at the head to bite, and climb away again. They fly, so only walls stop them.
void Game::updateBat(Actor& a, float dt) {
    const ActorDef& def = defs[a.kind];
    a.walkPhase += dt * kFigurePace * (a.mode == 2 ? 27.f : 19.f);              // wing beat
    vec3 head = player.pos + vec3(0, 1.5f, 0);
    vec3 to = head - a.pos;
    float dist = length(to);
    bool playerOk = player.alive && !overrideCam && !flyMode && magic.hiddenT <= 0;
    a.aiTimer -= dt;
    if (a.aiTimer <= 0) {
        a.aiTimer = 0.3f;
        bool los = false;
        if (playerOk && dist < 16.f) { RayHit h = world->raycast(a.pos, to, dist, true); los = !h.hit; }
        const rpg::Creature* being = def.creature >= 0 ? &rpg::creature(def.creature) : nullptr;
        if (los) takeStock(a, dist, a.notice * std::min(16.f, rpg::attackReach(a.provoked ? std::max<int>(a.mood, rpg::DS_HOSTILE) : a.mood)));
        if (heroSafe) { a.aware = false; a.mode = 0; }
        if (being && a.aware && los) { vec3 w(0); float sp = 0; creatureThinks(a, 0.3f, los, length(vec2(to.x, to.z)), to, w, sp); }
        if (a.aware && (!playerOk || dist > 26.f || distance(a.pos, a.home) > 34.f)) { a.aware = false; a.mode = 0; }
    }
    float t = time + a.home.x * 1.7f + a.home.z * 0.9f;
    float speed = def.speed;
    vec3 goal;
    if (!a.aware) {
        float rad = 2.2f + 0.8f * std::sin(t * 0.37f), ang = t * 0.9f * a.strafeDir;
        goal = a.home + vec3(std::cos(ang) * rad, 0.5f * std::sin(t * 1.3f), std::sin(ang) * rad);
        speed *= 0.6f; a.mode = 0;
    } else {
        a.modeT -= dt;
        if (a.mode == 0) { a.mode = 1; a.modeT = frand(0.8f, 2.4f); }
        if (a.mode == 1) {
            float ang = t * 1.4f * a.strafeDir;
            goal = player.pos + vec3(std::cos(ang) * 2.6f, 2.5f + 0.4f * std::sin(t * 2.1f), std::sin(ang) * 2.6f);
            if (a.modeT <= 0 && a.cooldown <= 0) { a.mode = 2; a.modeT = 1.8f; }
        } else if (a.mode == 2) {
            goal = head; speed *= 1.7f;
            if (dist < 0.7f + (def.creature >= 0 ? def.radius : 0.f)) {
                float before = player.hp;
                damageActor(player, def.meleeDamage, a.pos, 1.2f, a.kind);
                if (def.creature >= 0) creatureTouch(a, before);
                a.mode = 3; a.modeT = frand(1.2f, 2.2f); a.cooldown = def.attackCooldown;
            } else if (a.modeT <= 0) { a.mode = 3; a.modeT = 1.0f; }
        } else {
            vec3 away = normalize(vec3(a.pos.x - player.pos.x, 0, a.pos.z - player.pos.z) + vec3(1e-3f, 0, 0));
            goal = player.pos + away * 4.f + vec3(0, 3.3f, 0);
            if (a.modeT <= 0) { a.mode = 1; a.modeT = frand(0.8f, 2.f); }
        }
    }
    if (a.mode != 2) goal += vec3(std::sin(t * 7.3f), 0.6f * std::sin(t * 9.1f), std::cos(t * 6.7f)) * 0.25f;   // flutter
    vec3 want = goal - a.pos;
    float wl = length(want);
    vec3 tv = wl > 1e-3f ? want / wl * std::min(speed, wl * 4.f) : vec3(0);
    a.vel += (tv - a.vel) * std::min(1.f, dt * 5.f);
    auto blocked = [&](vec3 p) {
        static const vec3 o[7] = { {0, 0, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1} };
        for (const vec3& d : o) {
            ivec3 v = ivec3(floor((p + d * def.radius) * VOXELS_PER_METER));
            if (world->solid(v.x, v.y, v.z) || matWater(world->get(v.x, v.y, v.z))) return true;
        }
        return false;
    };
    vec3 step = a.vel * dt, np = a.pos + step;
    if (!blocked(np)) a.pos = np;
    else {
        bool moved = false;
        for (int ax = 0; ax < 3; ++ax) {                          // slide along whatever is in the way
            vec3 p = a.pos; p[ax] += step[ax];
            if (!blocked(p)) { a.pos = p; moved = true; } else a.vel[ax] *= -0.3f;
        }
        if (!moved) { vec3 up = a.pos + vec3(0, dt * 1.5f, 0); if (!blocked(up)) a.pos = up; }
    }
    a.pos = clamp(a.pos, vec3(1.f), vec3(world->dim) * VOXEL_SIZE - vec3(1.f));
    if (length(vec2(a.vel.x, a.vel.z)) > 0.3f) a.yaw = turnToward(a.yaw, std::atan2(a.vel.x, a.vel.z), dt * 10.f);
    a.visualY = a.pos.y; a.onGround = false;
    a.moveAmount = length(a.vel) / def.speed;
}

static vec3 boltColor(const Projectile& p) { return p.look == 5 ? vec3(0.45f, 0.95f, 0.15f) : (p.look == 4 ? vec3(0.45f, 0.6f, 1.0f) : vec3(1.0f, 0.45f, 0.1f)); }
static int blastRule(const Projectile& p) { return p.spell == rpg::SP_FIREBALL ? 1 : (p.spell == kOilFlask ? 2 : 0); }

void Game::updateProjectiles(float dt) {
    const int keepSeat = hero;
    for (auto& p : projectiles) {
        p.life -= dt;
        if (p.stuck) continue;
        if (combat.on) sitIn(!p.fromPlayer && p.seat >= 0 && heroUp(p.seat) ? p.seat : keepSeat, false);     // a foe's missile flies at the hero it was sent at
        if (p.type == 0) p.vel.y -= 9.8f * dt;
        if (p.type == 3) {                 // a creature's spittle, web or dark bolt: flies straight, harms only the hero
            vec3 st = p.vel * dt; float ln = length(st); vec3 dr = st / std::max(ln, 1e-6f);
            RayHit hh = world->raycast(p.pos, dr, ln, true);
            vec3 c = player.pos + vec3(0, 1.0f, 0);
            float al = clamp(dot(c - p.pos, dr), 0.f, hh.hit ? hh.t : ln);
            vec3 col = p.look == 1 ? vec3(0.4f, 0.8f, 0.1f) : (p.look == 2 ? vec3(0.9f, 0.9f, 0.9f) : vec3(0.5f, 0.1f, 0.8f));
            if (player.alive && length(c - (p.pos + dr * al)) < 0.55f) {
                if (p.look == 2) { if (!heroSaves(rpg::STR, 12)) { ail.slowT = std::max(ail.slowT, 4.f); message = "CAUGHT IN A WEB!"; messageT = 1.5f; } }
                else { foeWhich = 1; damageActor(player, p.damage, p.pos - dr, 2.f, p.kind); foeWhich = -1; }
                audio::playAt(audio::A_ARROW_HIT, p.pos + dr * al);
                burst(p.pos + dr * al, 14, col, 3.f, p.look == 3 ? 4.f : 0.f, 0.03f, 0.5f);
                p.life = 0;
            } else if (hh.hit) { burst(hh.pos, 10, col, 2.f, p.look == 3 ? 4.f : 0.f, 0.03f, 0.5f); p.life = 0; }
            else { p.pos += st; if (particles.size() < 4000 && frand() < 0.5f) particles.push_back({ p.pos, vec3(0), col, 0.3f, 0.3f, 0.025f, p.look == 3 ? 4.f : 0.f, 2.f }); }
            continue;
        }
        vec3 step = p.vel * dt;
        float len = length(step);
        if (len < 1e-6f) continue;
        vec3 dir = step / len;
        RayHit h = world->raycast(p.pos, dir, len, true);
        float tHit = h.hit ? h.t : len;
        // actors
        Actor* victim = nullptr;
        auto test = [&](Actor& a) {
            if (!a.alive) return;
            const ActorDef& d = defs[a.kind];
            for (int k = 0; k < 3; ++k) {
                vec3 c = a.pos + vec3(0, d.height * (0.25f + 0.3f * k), 0);
                float rad = d.radius + (p.type == 1 ? 0.25f : (p.type == 2 ? 0.2f : 0.12f));
                float al = clamp(dot(c - p.pos, dir), 0.f, tHit);
                if (length(c - (p.pos + dir * al)) < rad) { tHit = al; victim = &a; return; }
            }
        };
        if (p.fromPlayer) for (auto& e : enemies) test(e);
        else test(player);
        if (victim) {
            vec3 hp = p.pos + dir * tHit;
            if (p.type == 1) explode(hp, p.damage, blastRule(p));
            else {
                if (p.fromPlayer && p.spell >= 0) spellStrikes(*victim, p);
                else if (p.fromPlayer) heroStrikes(*victim, rpg::ACT_BOW, hero == HERO_THIEF && !victim->aware, p.pos - dir, 2.5f);
                else { foeWhich = p.kind >= AK_COUNT ? 1 : -1; damageActor(*victim, p.damage, p.pos - dir, 2.5f, p.kind); foeWhich = -1; audio::playAt(audio::A_ARROW_HIT, hp); }
                if (p.type == 2) { burst(hp, 22, boltColor(p), 4.f, 6.f, 0.03f, 0.5f); flashes.push_back({ hp, 6.f, boltColor(p) * 6.f }); }
            }
            p.life = 0;
        } else if (h.hit) {
            if (p.type == 1) { explode(h.pos - dir * 0.05f, p.damage, blastRule(p)); p.life = 0; }
            else if (p.type == 2) {            // a missile of force or acid that found no one: it marks what it struck
                burst(h.pos, 22, boltColor(p), 4.f, 6.f, 0.03f, 0.5f);
                flashes.push_back({ h.pos, 6.f, boltColor(p) * 6.f });
                audio::playAt(audio::A_SPELL_HIT, h.pos);
                if (worldWritable) destruction.cut(h.pos, 3.0f, CUT_WOOD | CUT_PLANT | CUT_LEAF | CUT_SOIL, true);
                p.life = 0;
            } else {
                CutClass cc = cutClass(h.mat);     // arrows splinter wood and dig into soil, stone stops them
                if (worldWritable && cc == CC_WOOD) destruction.cut(h.pos + dir * 0.04f, 2.6f, CUT_WOOD | CUT_PLANT | CUT_LEAF, true);
                else if (worldWritable && cc == CC_SOIL) destruction.cut(h.pos, 3.2f, CUT_SOIL | CUT_PLANT);
                audio::playAt(audio::A_ARROW_STICK, h.pos);
                p.pos = h.pos - dir * 0.15f; p.stuck = true; p.life = std::min(p.life, 8.f); burst(h.pos, 4, vec3(0.5f, 0.45f, 0.35f), 1.5f, 0, 0.02f, 0.4f);
            }
        } else {
            p.pos += step;
            if (p.type == 0 && worldWritable) {       // arrows clip the leaves and grass they fly through
                ivec3 v = ivec3(floor(p.pos * VOXELS_PER_METER));
                CutClass cc = cutClass(world->get(v.x, v.y, v.z));
                if (cc == CC_PLANT || cc == CC_LEAF) destruction.cut(p.pos, 1.8f, CUT_PLANT | CUT_LEAF);
            }
            if (p.type >= 1 && particles.size() < 4000)
                particles.push_back({ p.pos + vec3(frand(-0.1f, 0.1f), frand(-0.1f, 0.1f), frand(-0.1f, 0.1f)) * (p.type == 2 ? 0.5f : 1.f), vec3(0, 0.5f, 0), p.type == 2 ? boltColor(p) : vec3(1.0f, 0.4f, 0.08f), 0.35f, 0.35f, p.type == 2 ? 0.03f : 0.05f, 5.f, -1.f });
        }
        if (p.type == 1 && p.life <= 0 && !victim && !h.hit) explode(p.pos, p.damage, blastRule(p));
    }
    if (partyOn) sitIn(keepSeat, false);
    projectiles.erase(std::remove_if(projectiles.begin(), projectiles.end(), [](const Projectile& p) { return p.life <= 0; }), projectiles.end());
}

void Game::updateParticles(float dt) {
    for (auto& p : particles) {
        p.life -= dt;
        p.vel.y -= p.gravity * dt;
        vec3 np = p.pos + p.vel * dt;
        ivec3 v = ivec3(floor(np * VOXELS_PER_METER));
        if (world->solid(v.x, v.y, v.z)) { p.vel = vec3(p.vel.x * 0.4f, -p.vel.y * 0.25f, p.vel.z * 0.4f); if (std::fabs(p.vel.y) < 0.5f) p.vel = vec3(0), p.gravity = 0; }
        else p.pos = np;
    }
    particles.erase(std::remove_if(particles.begin(), particles.end(), [](const Particle& p) { return p.life <= 0; }), particles.end());
    for (auto& f : flashes) { f.color *= std::exp(-dt * 9.f); f.radius *= std::exp(-dt * 2.f); }
    flashes.erase(std::remove_if(flashes.begin(), flashes.end(), [](const DynLight& l) { return l.color.r < 0.05f; }), flashes.end());
}

void Game::updateCamera(float dt) {
    double mx, my;
    glfwGetCursorPos(window, &mx, &my);
    if (haveMouse && mouseCaptured) {
        float sens = 0.0022f * (player.draw > 0 ? 0.6f : 1.f) * input::settings().mouseSens;
        float dx = (float)(mx - lastMx) * sens, dy = (float)(my - lastMy) * sens * (input::settings().mouseInvertY ? -1.f : 1.f);
        if (flyMode) { flyCam.yaw -= dx; flyCam.pitch = clamp(flyCam.pitch - dy, -1.5f, 1.5f); }
        else if (oldView()) {                    // the old-school view: the mouse turns the land and tilts the view; with the middle button held it slides the view over the land
            if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS) oldSlide(vec2((float)(mx - lastMx), (float)(my - lastMy)) * input::settings().mouseSens);
            else { camYaw -= dx; oldTilt(-dy); }
        }
        else { camYaw -= dx; camPitch = clamp(camPitch - dy, -1.2f, 1.1f); }
    }
    if (haveMouse && old.on && !mouseCaptured && !screenUp() && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS) {
        // the old-school view with the mouse as a pointer: the middle button held turns the land and tilts the view
        camYaw -= (float)(mx - lastMx) * 0.005f * input::settings().mouseSens;
        oldTilt(-(float)(my - lastMy) * 0.004f * input::settings().mouseSens * (input::settings().mouseInvertY ? -1.f : 1.f));
    }
    {   // VX_OLD_LOOK="yaw,tilt" (degrees): a test moves the mouse by so much between frames 30 and 60 of the view
        static const char* test = getenv("VX_OLD_LOOK");
        if (test && oldView() && old.look && old.frame >= 30 && old.frame < 60) {
            float yawDeg = 0, tiltDeg = 0; sscanf(test, "%f,%f", &yawDeg, &tiltDeg);
            camYaw += glm::radians(yawDeg) / 30.f; oldTilt(glm::radians(tiltDeg) / 30.f);
        }
        static const char* slide = getenv("VX_OLD_SLIDE");      // VX_OLD_SLIDE="x,y" (pixels): the same with the middle button held
        if (slide && oldView() && old.look && old.frame >= 30 && old.frame < 60) { vec2 d(0); sscanf(slide, "%f,%f", &d.x, &d.y); oldSlide(d / 30.f); }
    }
    if (old.on && !screenUp() && !flyMode) camYaw += ((actDown(input::TURN_LEFT) ? 1.f : 0.f) - (actDown(input::TURN_RIGHT) ? 1.f : 0.f)) * 1.9f * dt;
    lastMx = mx; lastMy = my; haveMouse = true;
    if (!screenUp()) {                                     // a gamepad's right stick looks around
        const vec2 look = input::lookStick() * (2.6f * dt * input::settings().padSens * (player.draw > 0 ? 0.6f : 1.f));
        const float dy = look.y * 0.7f * (input::settings().padInvertY ? -1.f : 1.f);
        if (flyMode) { flyCam.yaw -= look.x; flyCam.pitch = clamp(flyCam.pitch + dy, -1.5f, 1.5f); }
        else if (oldView()) { camYaw -= look.x; oldTilt(dy); }
        else { camYaw -= look.x; camPitch = clamp(camPitch + dy, -1.2f, 1.1f); }
    }

    auto dirFrom = [](float yaw, float pitch) { return vec3(std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)); };
    if (choosing && !overrideCam) {            // the heroes stand in a row before the camera
        vec3 f = yawDir(info->spawnYaw);
        static const int portrait = getenv("VX_PORTRAIT") ? atoi(getenv("VX_PORTRAIT")) : -1;     // tools/portraits.sh: a close view of one hero's head
        if (portrait >= 0 && portrait < HERO_COUNT) {
            vec3 at = info->spawn + normalize(cross(f, UP)) * ((portrait - 1.5f) * 1.25f) - f * (portrait == hero ? 0.55f : 0.f);
            float g;
            if (groundHeight(*world, at + vec3(0, 1, 0), 0.2f, 1.f, 3.f, g)) at.y = g;
            const vec3 head = at + vec3(0, heroDefs[portrait].neckY + 0.13f, 0);
            camPos = head - f * 1.25f + normalize(cross(f, UP)) * 0.3f + vec3(0, 0.05f, 0);
            camFwd = normalize(head - camPos); fov = 24.f;
            return;
        }
        vec3 look = info->spawn + vec3(0, 1.05f, 0);
        camPos = info->spawn - f * 4.7f + vec3(0, 1.45f, 0) + normalize(cross(f, UP)) * (0.25f * std::sin(chooseT * 0.4f));
        camFwd = normalize(look - camPos); fov = 50.f;
        return;
    }
    if (overrideCam) {
        camPos = camOverride.pos; camFwd = dirFrom(camOverride.yaw, camOverride.pitch); fov = 62.f;
        return;
    }
    if (flyMode) {
        vec3 f = dirFrom(flyCam.yaw, flyCam.pitch), rt = normalize(cross(f, UP));
        float sp = (actDown(input::SPRINT) ? 25.f : 7.f) * dt;
        if (actDown(input::MOVE_FWD)) flyCam.pos += f * sp;
        if (actDown(input::MOVE_BACK)) flyCam.pos -= f * sp;
        if (actDown(input::MOVE_RIGHT)) flyCam.pos += rt * sp;
        if (actDown(input::MOVE_LEFT)) flyCam.pos -= rt * sp;
        { const vec2 stick = input::moveStick(); flyCam.pos += (f * stick.y + rt * stick.x) * sp; }
        if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) flyCam.pos += UP * sp;
        if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) flyCam.pos -= UP * sp;
        camPos = flyCam.pos; camFwd = f; fov = 62.f;
        return;
    }
    // over-the-shoulder follow camera
    bool aiming = player.draw > 0;
    const float lieK = ease(camp.lie);        // over a sleeper the camera draws back and looks down at the camp
    // first person (V): the view moves into the hero's eyes. Asleep, dead or in a party's fight it is the camera above again.
    fpBlend = approach(fpBlend, firstPerson && !old.on && player.alive && !(partyOn && combat.on) ? 1.f : 0.f, dt * 5.f);
    const float fpK = ease(fpBlend) * (1.f - lieK);
    float wantDist = (aiming ? 1.6f : 2.9f) + 1.8f * lieK, wantFov = mix(aiming ? 46.f : 62.f, aiming ? 50.f : 68.f, fpK);
    fov += (wantFov - fov) * std::min(1.f, dt * 9.f);
    static const float orbit = getenv("VX_CAM_ORBIT") ? (float)atof(getenv("VX_CAM_ORBIT")) : 0.f;   // test: look at the hero from the side
    vec3 f = dirFrom(camYaw + orbit, mix(camPitch, std::min(camPitch, -0.55f), lieK));
    vec3 rt = normalize(cross(f, UP));
    vec3 pivot = vec3(player.pos.x, player.visualY, player.pos.z) + vec3(0, mix(1.55f, 0.8f, lieK), 0) - yawDir(player.yaw) * (0.8f * lieK);
    vec3 shoulder = pivot + rt * ((aiming ? 0.62f : 0.5f) * (1.f - lieK));
    // keep the shoulder offset out of walls
    RayHit hs = world->raycast(pivot, shoulder - pivot, distance(pivot, shoulder) + 0.2f, true);
    if (hs.hit) shoulder = pivot + normalize(shoulder - pivot) * std::max(0.f, hs.t - 0.2f);
    RayHit h = world->raycast(shoulder, -f, wantDist + 0.3f, true);
    float d = h.hit ? std::max(0.25f, h.t - 0.3f) : wantDist;
    camDist = d < camDist ? d : camDist + (d - camDist) * std::min(1.f, dt * 6.f);
    vec3 follow = shoulder - f * camDist;
    if (fpK > 0) {
        float eyeY = defs[player.kind].neckY + 0.1f + std::fabs(std::cos(player.walkPhase)) * 0.035f * std::min(player.moveAmount, 1.2f);
        if (player.rollT >= 0) eyeY *= 1.f - 0.45f * std::sin(clamp(player.rollT / kRollTime, 0.f, 1.f) * 3.14159f);     // the roll ducks the view
        vec3 eye = vec3(player.pos.x, player.visualY + eyeY, player.pos.z) + yawDir(camYaw) * 0.16f;
        follow = mix(follow, eye, fpK);
    }
    // the old-school view: high above the hero, looking down at an angle
    if (old.on || old.k > 0.001f) oldSchoolCamera(dt, follow, f);
    // a party's fight is seen from above whatever the view was; the fight camera rises from, and sinks back to, this one
    if (partyOn && (combat.on || combat.camK > 0.001f)) combatCamera(dt, follow, f);
    else { camPos = follow; camFwd = f; }
}

// ---------------------------------------------------------------------------
// One frame of play: everything that stands still while the menu is open.
void Game::playFrame(float dt) {
    time += dt;
    {   // test hook: VX_FILM=t0,t1 asks for a picture of every frame between two moments (VX_SHOTS=prefix writes them)
        static const vec2 film = [] { vec2 f(1, 0); if (const char* e = getenv("VX_FILM")) sscanf(e, "%f,%f", &f.x, &f.y); return f; }();
        if (time >= film.x && time <= film.y) ++shotRequest;
    }
    // Where a restart goes back to: the moment the hero set out, or the saved game that was loaded.
    if (!choosing && !startSaved && (keepHeroes || getenv("VX_KEYS")) && canSave()) { startSaved = true; saveGame("start"); }
    if (keyPressed(GLFW_KEY_ESCAPE)) {         // out of the backpack; otherwise the menu
        if (packOpen) setPack(false);
        else if (sheetOpen) sheetOpen = false;
        else { openMenu(PG_GAME); return; }
    }
    updateOldSchool(dt);
    if (!mouseCaptured && !oldPointer() && !packOpen && !overrideCam && opt.screenshot.empty() && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED); mouseCaptured = true; haveMouse = false; prevLmb = true;
    }
    if (actPressed(input::FREE_CAM)) { flyMode = !flyMode; if (flyMode) { flyCam.pos = camPos; flyCam.yaw = camYaw; flyCam.pitch = camPitch; } }
    if (actPressed(input::VIEW) && !choosing && !packOpen) {
        setView((viewNow() + 1) % 3);                  // over the shoulder, first person, old-school
        const bool fight = partyOn && combat.on;       // the fight is seen from above: the choice holds from its end
        static const char* names[3][2] = { { "OVER THE SHOULDER VIEW", "OVER THE SHOULDER VIEW AFTER THE FIGHT" }, { "FIRST PERSON VIEW", "FIRST PERSON VIEW AFTER THE FIGHT" }, { "OLD-SCHOOL VIEW", "OLD-SCHOOL VIEW" } };
        message = names[viewNow()][fight ? 1 : 0]; messageT = 1.5f;
    }
    if (actPressed(input::HELP)) setKeyHelp(!input::settings().keyHelp);
    if (keyPressed(GLFW_KEY_F3)) showDebug = !showDebug;
    if (keyPressed(GLFW_KEY_F4)) debugMode = (debugMode + 1) % 4;
    if (keyPressed(GLFW_KEY_F5)) shadowMode = (shadowMode + 1) % 4;
    if (keyPressed(GLFW_KEY_F6)) aoMode = (aoMode + 1) % 3;
    if (choosing) {
        chooseT += dt;
        int sel = hero;
        if (keyPressed(GLFW_KEY_LEFT) || keyPressed(GLFW_KEY_A)) sel = (sel + HERO_COUNT - 1) % HERO_COUNT;
        if (keyPressed(GLFW_KEY_RIGHT) || keyPressed(GLFW_KEY_D)) sel = (sel + 1) % HERO_COUNT;
        for (int k = 0; k < HERO_COUNT; ++k) if (keyPressed(GLFW_KEY_1 + k)) sel = k;
        if (sel != hero) { setHero(sel); chooseT = 0; }
        if (keyPressed(GLFW_KEY_T)) partyOn = !partyOn;          // set out alone, or all four together
        // The level the hero sets out at: a hero who has not yet earned anything can be begun at any of the first five.
        if (sheet().untouched()) startPick = sheet().startLevel;
        int lv = startPick;
        if (keyPressed(GLFW_KEY_UP) || keyPressed(GLFW_KEY_W)) lv = std::min(rpg::kMaxStart, lv + 1);
        if (keyPressed(GLFW_KEY_DOWN) || keyPressed(GLFW_KEY_S)) lv = std::max(1, lv - 1);
        if (lv != startPick) {
            startPick = lv;
            if (sheet().untouched()) { sheet().restart(startPick, dice); setHero(hero); saveHeroes(); }
        }
        if (keyPressed(GLFW_KEY_R) && sheet().untouched()) { sheet().create(hero, dice, startPick); setHero(hero); saveHeroes(); }   // roll the abilities again
        if (sel != hero || sheet().untouched()) newAskT = 0;
        newAskT = std::max(0.f, newAskT - dt);
        if (keyPressed(GLFW_KEY_N) && !sheet().untouched()) {        // a hero with a past makes way for a new one: asked twice
            if (newAskT > 0) { sheet().create(hero, dice, startPick); setHero(hero); saveHeroes(); newAskT = 0; }
            else newAskT = 4.f;
        }
        bool click = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        if (keyPressed(GLFW_KEY_ENTER) || keyPressed(GLFW_KEY_SPACE) || keyPressed(GLFW_KEY_KP_ENTER) || (click && !prevLmb && mouseCaptured && chooseT > 0.3f)) {
            choosing = false; respawnPlayer(); prevLmb = true;
            message = std::string("THE ") + defs[AK_PLAYER].name + (partyOn ? " LEADS THE PARTY OUT" : " SETS OUT"); messageT = 3;
            if (!sheet().pending.empty()) { message += "  -  P: CHOOSE YOUR TALENTS AND SPELLS"; messageT = 6; }
        } else prevLmb = click;
    } else if (actPressed(input::HERO) && !opt.gallery) {       // change hero where you stand; in a party, the next one leads
        if (partyOn) nextLeader();
        else { setHero((hero + 1) % HERO_COUNT); message = defs[AK_PLAYER].name; messageT = 1.5f; }
    }
    {
        static const float scales[] = { 0.5f, 0.6f, 0.667f, 0.75f, 0.85f, 1.0f };
        int cur = 5;
        for (int i = 0; i < 6; ++i) if (std::fabs(scales[i] - renderScale) < 0.01f) cur = i;
        if (keyPressed(GLFW_KEY_F7) && cur > 0) renderScale = scales[cur - 1];
        if (keyPressed(GLFW_KEY_F8) && cur < 5) renderScale = scales[cur + 1];
    }
    updateSheet();
    updateGear(dt);
    updateCamp(dt);
    updateDoors(dt);
    if (keyPressed(GLFW_KEY_F9)) { spawnAll(); message = "ENEMIES RESPAWNED"; messageT = 2; trollSlain = false; }
    updateSky(dt);
    messageT -= dt;
    storyT = std::max(0.f, storyT - dt);
    if (storyShotT > 0 && (storyShotT -= dt) <= 0) ++shotRequest;
    if (opt.bot) {
        botLogT -= dt;
        if (botLogT <= 0) {
            botLogT = getenv("VX_BOTLOG") ? 0.5f : 5.f;
            if (getenv("VX_BOTLOG")) {
                const Actor* near = nullptr; float nd = 1e9f;
                for (auto& e : enemies) if (e.alive && distance(e.pos, player.pos) < nd) { nd = distance(e.pos, player.pos); near = &e; }
                if (near) printf("[bot] nearest: %s at %.1f m (%.1f %.1f %.1f)%s%s\n", defs[near->kind].name, nd, near->pos.x, near->pos.y, near->pos.z, near->aware ? " aware" : "", near->provoked ? " provoked" : "");
            }
            printf("[bot] t=%.0fs pos=(%.1f %.1f %.1f) hp=%.0f kills=%d deaths=%d waypoint=%d enemies=%zu bricks=%zu\n", time, player.pos.x, player.pos.y, player.pos.z,
                   player.hp, kills, botDeaths, botWaypoint, enemies.size(), world->brickCount());
            for (auto& e : enemies) if (e.alive && distance(e.pos, player.pos) < 8.f)
                printf("      near: %s at (%.1f %.1f %.1f) hp=%.0f aware=%d mode=%d\n", defs[e.kind].name, e.pos.x, e.pos.y, e.pos.z, e.hp, (int)e.aware, e.mode);
            fflush(stdout);
        }
    }

    if (!opt.gallery && !choosing && !sheetOpen && !packOpen) {
        // A fight in turns stops the land's clock: nothing new wanders in, and an ailment gnaws on its hero's own turns.
        if (!combat.on) { updateEncounters(dt); updateTravel(dt); updateSites(dt); }
        updateAreas(dt);
        if (!combat.on || (combat.phase == 1 && combat.order[(size_t)combat.turn] != TURN_FOES)) updateAilments(dt);
        if (partyOn) updateParty(dt);
    }
    // fixed-size simulation steps
    float remaining = dt;
    while (remaining > 1e-5f) {
        float h = std::min(remaining, 1.f / 90.f);
        remaining -= h;
        if (opt.gallery || choosing || sheetOpen || packOpen) break;
        if (combat.on) { combatStep(h); updateProjectiles(h); continue; }
        updatePlayer(h);
        for (auto& e : enemies) if (!e.removed) updateEnemy(e, h);
        // keep characters from overlapping
        auto separate = [&](Actor& a, Actor& b) {
            if (!a.alive || !b.alive) return;
            vec3 d = b.pos - a.pos; d.y = 0;
            float need = defs[a.kind].radius + defs[b.kind].radius, len = length(d);
            if (len < need && len > 1e-4f && std::fabs(a.pos.y - b.pos.y) < 1.5f) {
                vec3 push = d / len * (need - len) * 0.5f;
                vec3 pa = a.pos - push, pb = b.pos + push;
                if (!bodyBlocked(*world, pa, defs[a.kind].radius, defs[a.kind].height)) a.pos = pa;
                if (!bodyBlocked(*world, pb, defs[b.kind].radius, defs[b.kind].height)) b.pos = pb;
            }
        };
        for (size_t i = 0; i < enemies.size(); ++i) {
            separate(player, enemies[i]);
            for (size_t j = i + 1; j < enemies.size(); ++j) separate(enemies[i], enemies[j]);
        }
        if (partyOn) updateFollowers(h);
        updateProjectiles(h);
    }
}

void Game::update(float dt) {
    const double hT0 = glfwGetTime();
    input::poll();
    scriptKeys();
    // The game stands still while the menu is open. Behind the title screen the land is still drawn and paged in.
    const bool held = maps.open ? false : updateMenu(dt);
    if (held && !menu.title) return;
    if (!held && updateMap()) return;      // ... and while the map is looked at
    if (held) chooseT += dt; else playFrame(dt);
    enemies.erase(std::remove_if(enemies.begin(), enemies.end(), [](const Actor& a) { return a.removed; }), enemies.end());
    updateImpact(dt);
    updateParticles(dt);
    updateCamera(dt);

    // Background workers (relighting, shadow map, support analysis) read the voxel pools while the game
    // edits them; the pools never move, edits only need free slots.
    worldWritable = world->editHeadroom();

    // ---- paging: the regions, the light window and the shadow map follow the camera ----
    if (!streamPosValid) streamPos = opt.hasCam ? opt.cam.pos : info->spawn;       // where the land was loaded at the start
    const double hT1 = glfwGetTime();
    if (length(camPos - streamPos) > 30.f) jumpTo(camPos);
    streamPos = camPos; streamPosValid = true;
    const double hT2 = glfwGetTime();
    stream->lastFrameMs = dt * 1000.f;
    stream->update(camPos);
    const double hT3 = glfwGetTime();
    light->recenter(camPos);
    {
        // the disk is read in the background; one block (1 MB) a frame goes into the window and to the GPU
        std::vector<std::pair<ivec3, ivec3>> boxes;
        if (lightReads.valid() && lightReads.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            for (auto& lr : lightReads.get()) lightReady.push_back(std::move(lr));
        if (!lightReads.valid() && lightReady.size() < 4 && !light->pending.empty()) {
            LightStore* ls = lightStore;
            std::vector<ivec3> blocks = takeLightBlocks(*light, 4);
            lightReads = std::async(std::launch::async, [ls, blocks]() { return readLightBlocks(*ls, blocks); });
        }
        while (!lightReady.empty()) {
            bool placed = placeLightBlock(*light, lightReady.front(), boxes);
            lightReady.pop_front();
            if (placed) break;
        }
        for (auto& b : boxes) r->updateLightBox(*light, b.first, b.second);
    }
    const double hT4 = glfwGetTime();
    relightTimer -= dt;
    if (pendingLight.valid() && pendingLight.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        LightPatch lp = pendingLight.get();
        applyLightPatch(*light, *lightStore, lp);
        r->updateLightBox(*light, lp.c0, lp.c1 - lp.c0);
    }
    updateSunMaps(dt);
    stream->changed.clear(); stream->sketchedLate.clear();
    const double hT5 = glfwGetTime();
    if (worldWritable) {
        for (auto& c : pendingCarves) carve(c);
        pendingCarves.clear();
    }
    // Fire: a fireball lights what is left around its crater; flames, smoke and sparks rise from what burns.
    if (opt.hasIgnite && time >= 0.5f && time - dt < 0.5f) explode(opt.ignite);
    if (opt.hasSmash && worldWritable && time > 0.5f && std::fmod(time, 0.4f) < dt) { vec3 dv = normalize(opt.smash - camPos); RayHit hh = world->raycast(camPos, dv, 200.f, false); if (hh.hit) smash(hh.pos - dv * 1.0f, dv); }
    for (auto& ig : pendingIgnites) { const size_t was = fire.burning(); fire.ignite(vec3(ig), ig.w); if (fire.burning() > was) audio::playAt(audio::A_FIRE_CATCH, vec3(ig)); }
    pendingIgnites.clear();
    fire.update(dt, worldWritable);
    if (opt.hasIgnite && std::fmod(time, 1.f) < dt) printf("[fire] t=%.1f burning=%zu particles=%zu writable=%d\n", time, fire.burning(), particles.size(), (int)worldWritable);
    for (auto& pf : fire.puffs) {
        if (particles.size() >= 4000) break;
        vec3 pp(pf);
        if (pf.w < 0.5f) particles.push_back({ pp, vec3(frand(-0.15f, 0.15f), frand(0.7f, 1.6f), frand(-0.15f, 0.15f)), vec3(1.0f, frand(0.22f, 0.42f), 0.04f), frand(0.35f, 0.7f), 0.7f, frand(0.06f, 0.12f), 2.2f, -1.2f });
        else if (pf.w < 1.5f) particles.push_back({ pp + vec3(0, 0.15f, 0), vec3(frand(-0.2f, 0.2f), frand(0.8f, 1.5f), frand(-0.2f, 0.2f)), vec3(0.008f, 0.008f, 0.008f), frand(1.2f, 2.4f), 2.4f, frand(0.06f, 0.11f), 0, -0.5f });
        else particles.push_back({ pp, vec3(frand(-0.8f, 0.8f), frand(1.0f, 2.6f), frand(-0.8f, 0.8f)), vec3(1.0f, 0.45f, 0.08f), frand(0.6f, 1.4f), 1.4f, 0.02f, 3.f, 2.5f });
    }
    fire.puffs.clear();
    fireHurtT -= dt;
    if (fireHurtT <= 0 && fire.burning()) {
        fireHurtT = 0.5f;
        if (player.alive && fire.burningAt(player.pos + vec3(0, 0.3f, 0), 0.25f)) damageActor(player, 5.f, player.pos, 0.f);
        for (auto& e : enemies) if (e.alive && !defs[e.kind].flying) { const rpg::Creature* c = rpg::creatureOf(e.kind); if (!(c && (c->traits & rpg::TR_FIREPROOF)) && fire.burningAt(e.pos + vec3(0, 0.3f, 0), 0.25f)) damageActor(e, 9.f, e.pos, 0.f); }
    }

    // Falling pieces, and what they do when they land.
    destruction.update(dt, worldWritable);
    for (auto& c : destruction.chips) {
        if (particles.size() >= 4000) break;
        vec3 d = normalize(vec3(frand(-1, 1), frand(0.1f, 1.2f), frand(-1, 1)) + vec3(1e-4f));
        particles.push_back({ c.pos, d * frand(0.6f, 2.6f), materials()[c.mat].albedo, frand(0.7f, 1.6f), 1.6f, frand(0.022f, 0.04f), 0, 11.f });
    }
    destruction.chips.clear();
    for (auto& im : destruction.impacts) {
        burst(im.pos, 16, vec3(0.42f, 0.36f, 0.26f), 2.6f, 0, 0.05f, 1.0f);
        audio::playAt(audio::A_DEBRIS_LAND, im.pos, clamp(im.speed / 8.f, 0.3f, 1.2f));
        auto crush = [&](Actor& a) {
            if (!a.alive) return;
            vec3 c = a.pos + vec3(0, defs[a.kind].height * 0.5f, 0);
            if (destruction.bodyNear(im.body, c, defs[a.kind].radius + 0.55f)) damageActor(a, std::min(90.f, im.speed * 9.f), im.pos, 3.f);
        };
        crush(player);
        for (auto& e : enemies) crush(e);
    }
    destruction.impacts.clear();
    if (destruction.felled) { message = "TIMBER!"; messageT = 2.5f; destruction.felled = 0; audio::playAt(audio::A_TREE_FALL, player.pos + yawDir(player.yaw) * 2.f + vec3(0, 2.f, 0)); }
    refreshSunRects();

    if (!pendingLight.valid() && world->editVersion != lightEditVersion && relightTimer <= 0) {
        lightEditVersion = world->editVersion;
        relightTimer = 0.5f;
        ivec3 mn = world->editMin, mx = world->editMax;
        world->resetEditBox();
        if (mn.x <= mx.x) {
            const VoxelWorld* w = world; const LightVolume* lv = light;
            std::vector<LightSource> ls;                      // the lights that can reach the edited box
            vec3 lo = vec3(mn) * VOXEL_SIZE - vec3(24.f), hi = vec3(mx) * VOXEL_SIZE + vec3(24.f);
            for (auto& L : info->lights) if (all(greaterThan(L.pos, lo)) && all(lessThan(L.pos, hi))) ls.push_back(L);
            pendingLight = std::async(std::launch::async, [w, ls, lv, mn, mx]() { return relightBox(*w, ls, *lv, mn, mx); });
        }
    }

    // eye adaptation from the sky light at the camera
    vec4 L = light->sample(lightProbe());
    float target = mix(2.6f, 1.0f, smoothstep(0.0f, 0.45f, L.a) * skyNow.daylight);
    exposure += (target - exposure) * std::min(1.f, dt * 1.6f);
    // VX_HITCH=ms prints where a slow update spent its time
    static const double hitch = getenv("VX_HITCH") ? atof(getenv("VX_HITCH")) * 1e-3 : 0.0;
    const double hT6 = glfwGetTime();
    if (hitch > 0 && hT6 - hT0 - (hT2 - hT1) > hitch)
        printf("[hitch] t=%.1f at (%.0f %.0f %.0f): actors %.1f, paging %.1f, light window %.1f, shadow map %.1f, rest %.1f ms\n", time, camPos.x, camPos.y, camPos.z,
               (hT1 - hT0) * 1e3, (hT3 - hT2) * 1e3, (hT4 - hT3) * 1e3, (hT5 - hT4) * 1e3, (hT6 - hT5) * 1e3);
}

FrameParams Game::frameParams(float aspect) {
    FrameParams p;
    vec3 fwd = camFwd; float fovNow = fov;
    joltedView(fwd, fovNow);
    p.proj = perspective(radians(fovNow), aspect, 0.05f, 400.f);
    p.view = lookAt(camPos, camPos + fwd, UP);
    p.camPos = camPos;
    if (!overrideCam && !flyMode) p.focus = vec4(player.pos + vec3(0, 1.f, 0), 1.f);
    p.seaY = info ? info->seaY : 0.f;
    p.viewDist = opt.viewDist;
    lastViewProj = p.proj * p.view;
    {
        const SunShadowMap& F = sunMaps[sunFront];
        const SunShadowMap& B = sunMaps[sunFront ^ 1];
        p.sunDir = F.s; p.sunWhich = sunFront;
        p.sunMapValid = F.complete;
        p.sunCenter = F.center; p.sunReach = (float)F.reach();
        if (sunBack && sunFade > 0) { p.sunFade = smoothstep(0.f, 1.f, sunFade); p.sunDirB = B.s; p.sunCenterB = B.center; }
        p.sunColor = skyNow.sunColor; p.skyColor = skyNow.sky; p.horizonColor = skyNow.horizon;
        p.orbDir = skyNow.orbDir; p.orbColor = skyNow.orbColor; p.cloudColor = skyNow.cloud; p.stars = skyNow.stars;
    }
    const bool gothic = materialLook() == 1;
    if (gothic) {                                    // the gothic mood: a paler sun under a greyer, heavier sky
        auto grey = [](vec3 c, float keep, float gain) { return mix(vec3(dot(c, vec3(0.2126f, 0.7152f, 0.0722f))), c, keep) * gain; };
        const vec3 cold(0.90f, 0.97f, 1.06f);
        const float d = skyNow.daylight;             // the night is dark enough as it is: it keeps its moon
        p.skyColor = mix(p.skyColor, grey(p.skyColor, 0.42f, 0.62f) * cold, d);
        p.horizonColor = mix(p.horizonColor, grey(p.horizonColor, 0.25f, 0.58f) * cold, d);
        p.sunColor = mix(p.sunColor, grey(p.sunColor, 0.8f, 0.82f), d);
        p.cloudColor = mix(p.cloudColor, grey(p.cloudColor, 0.7f, 0.62f), d);
        p.mood = 1.f;
    }
    p.lightMin = light->validMin; p.lightMax = light->validMax; p.lightDeep = light->deep;
    p.variant = variant; p.time = time; p.shadowMode = shadowMode; p.aoMode = aoMode; p.debugMode = debugMode;
    p.exposure = exposure;
    vec4 L = light->sample(lightProbe());
    float sky = smoothstep(0.f, 0.4f, L.a);
    const float daySky = sky * skyNow.daylight;      // how much daylight reaches the camera: none in a cave, none at night
    p.fogColor = mix(vec3(0.004f, 0.005f, 0.007f), p.horizonColor * (gothic ? 1.1f : 1.35f), sky);
    {
        const weather::State& w = wx.s;
        p.cloudCover = w.cover; p.cloudDrift = w.cloudDrift; p.cloudShade = 0.92f;
        p.rain = w.rain; p.wet = w.wet; p.flash = w.flash; p.bolt = w.bolt; p.boltDir = w.boltDir; p.boltShape = w.boltShape;
        p.windDir = w.windDir; p.wind = gfx.sway ? w.gust : -1.f; p.windPhase = w.swayPhase;
        p.windSway = opt.sway && gfx.sway ? 0.35f + 2.2f * w.gust : 0.f; p.swayFar = opt.swayRange;
        if (!opt.cloudShadows) p.cloudShade = 0;
    }
    // rain and low cloud thicken the air (gothic: a standing mist to begin with)
    p.fogDensity = mix(0.03f, (gothic ? 0.0040f : 0.0032f) * (1.f + 0.4f * smoothstep(0.45f, 0.95f, wx.s.cover) + 1.4f * wx.s.rain), sky);
    for (size_t i = 0; i + 2 < info->voids.size(); i += 3) {          // in the halls of a dwarven city the air itself is lit
        const vec3 a = info->voids[i], b = info->voids[i + 1], c = info->voids[i + 2];
        if (any(lessThan(camPos, a)) || any(greaterThan(camPos, b))) continue;
        p.vast = true; p.vastA = a; p.vastB = b; p.vastCold = vec2(c.x, c.z); p.vastMistTop = c.y + 22.f; p.vastDensity = 0.0125f; p.vastMist = 2.2f;
        p.fogDensity = 0.012f; p.fogColor = vec3(0.012f, 0.019f, 0.022f);        // for the figures, which take plain fog
    }
    p.damage = player.alive ? clamp(player.hurtT * 4.f + (1.f - player.hp / defs[AK_PLAYER].maxHp) * 0.5f, 0.f, 1.f) : 1.f;
    if (combat.camK > 0.5f) p.damage *= 0.3f;        // seen from above, a wound does not redden the whole field
    // dynamic lights: lantern, fireballs, explosion flashes
    heroLights(p, daySky);
    if (magic.lightT > 0 && ail.darkT <= 0 && (magic.lightPlaced ? distance(magic.lightPos, camPos) < 60.f : (!overrideCam && !flyMode)))      // the light spell: brighter and wider than the lantern
        p.lights.push_back({ magic.lightPlaced ? magic.lightPos : player.pos + vec3(0, 1.9f, 0) + yawDir(player.yaw) * 0.25f, magic.lightRange, vec3(2.6f, 2.7f, 3.0f) * mix(1.0f, 0.3f, daySky) });
    if ((overrideCam || flyMode) && sky < 0.5f) p.lights.push_back({ camPos, 10.f, vec3(1.6f, 1.2f, 0.8f) * (1.f - sky) });
    for (auto& pr : projectiles) if (pr.type >= 1 && p.lights.size() < 8) p.lights.push_back({ pr.pos, pr.type == 2 ? 6.f : 9.f, pr.type == 2 ? vec3(4, 1.7f, 0.5f) : vec3(7, 3, 0.8f) });
    for (auto& f : flashes) if (p.lights.size() < 8) p.lights.push_back(f);
    {
        vec3 fp; float fs;
        if (p.lights.size() < 8 && fire.lightNear(camPos, fp, fs))
            p.lights.push_back({ fp, 7.f + 9.f * fs, vec3(5.5f, 2.3f, 0.6f) * (0.35f + 0.65f * fs) * (0.86f + 0.14f * std::sin(time * 17.f) * std::sin(time * 7.3f)) });
    }
    // character shadow occluders
    auto occ = [&](const Actor& a) {
        if (a.removed || p.occluders.size() >= 16 || distance(a.pos, camPos) > 45.f) return;
        const ActorDef& d = defs[a.kind];
        if (a.alive) {
            p.addCapsule(a.pos + vec3(0, d.height * 0.2f, 0), a.pos + vec3(0, d.height * 0.8f, 0), d.height * 0.15f);     // one upright capsule from shin to head
        } else p.occluders.push_back(vec4(a.pos + vec3(0, 0.2f, 0), d.height * 0.25f));
    };
    if (!overrideCam || true) occ(player);
    for (auto& e : enemies) occ(e);
    if (partyOn && !choosing) partyLights(p, daySky);
    // the old-school view looks through what stands between it and the hero: a tree's crown, or the roof of where the hero is
    if (old.k > 0.5f && old.cutR > 0.3f && p.cut.w <= 0 && opt.cutaway && !opt.painted && !choosing && !flyMode && !overrideCam)
        p.cut = vec4(old.cutAt.x, old.cutY, old.cutAt.z, old.cutR);
    return p;
}

// ---------------------------------------------------------------------------
// One skinned mesh in a pose: where each bone carries its part of the model, from the same numbers that move the voxel
// parts. Gives back where each hand and forearm ends up, for what they hold.
void Game::poseSkin(const ActorDef& d, const mat4& body, const SkinPose& p, const vec4& tint, mat4 handM[2], mat4 foreM[2], float foreLen[2]) {
        const float S = d.skinScale;
        const vec3* J = r->skinJoints(d.skin);
        const mat4 base0 = body * translate(mat4(1), vec3(0, 0.5f * S, 0)) * scale(mat4(1), vec3(S));
        auto T = [](vec3 v) { return translate(mat4(1), v); };
        auto to = [](vec3 u, vec3 v) {              // the turn that takes direction u to direction v
            u = normalize(u); v = normalize(v);
            vec3 ax = cross(u, v); float sn = length(ax), cs = dot(u, v);
            return sn < 1e-5f ? mat4(1) : rotate(mat4(1), std::atan2(sn, cs), ax / sn);
        };
        mat4 G[SJ_COUNT];
        // Bent and striding legs reach less far down: the body sinks until the lower foot stands on the ground.
        float sink = 0;
        if (p.plant) {
            float reach = 0;
            for (int sd = 0; sd < 2; ++sd) {
                const int th = sd ? SJ_THIGH_R : SJ_THIGH_L, sh = sd ? SJ_SHIN_R : SJ_SHIN_L;
                const float l1 = J[th].y - J[sh].y, l2 = J[sh].y + 0.5f, k = -p.knee[sd], A = (sd ? p.legSwing : -p.legSwing) + 0.3f * k;
                reach = std::max(reach, (l1 * std::cos(A) + l2 * std::cos(A - k)) / std::max(l1 + l2, 1e-4f));
                if (sd) sink = (1.f - reach) * (l1 + l2);
            }
        }
        const mat4 base = base0 * T(vec3(0, -sink, 0));
        G[SJ_PELVIS] = mat4(1);
        G[SJ_TORSO] = T(J[SJ_TORSO]) * rotX(p.lean) * rotY(p.twist) * T(-J[SJ_TORSO]);
        G[SJ_HEAD] = G[SJ_TORSO] * T(J[SJ_HEAD]) * rotX(p.headPitch) * (p.hideHead ? scale(mat4(1), vec3(0.001f)) : mat4(1)) * T(-J[SJ_HEAD]);
        for (int sd = 0; sd < 2; ++sd) {
            const int ua = sd ? SJ_UPPERARM_R : SJ_UPPERARM_L, fa = sd ? SJ_FOREARM_R : SJ_FOREARM_L, th = sd ? SJ_THIGH_R : SJ_THIGH_L, sh = sd ? SJ_SHIN_R : SJ_SHIN_L;
            const int hd = sd ? SJ_HAND_R : SJ_HAND_L, fg = sd ? SJ_FINGERS_R : SJ_FINGERS_L;
            const float sg = sd ? -1.f : 1.f, arm = p.arm[sd], spr = p.spread[sd], knee = -p.knee[sd], swing = sd ? p.legSwing : -p.legSwing;
            // the model stands with its arms held out: they are first let hang, then swung as the voxel arm is
            const mat4 C = to(J[fa] - J[ua], vec3(sg * std::sin(d.skinHang), -std::cos(d.skinHang), 0));
            const mat4 up = G[SJ_TORSO] * T(J[ua]) * fwd(arm) * rotZ(spr);
            const mat4 fore = up * T(vec3(C * vec4(J[fa] - J[ua], 0))) * rotX(-p.elbow[sd]);
            G[ua] = up * C * T(-J[ua]);
            G[fa] = fore * C * T(-J[fa]);
            G[hd] = G[fa];
            // The fingers close toward the palm, which faces the body when the arm hangs, around what the hand holds.
            const vec3 along = normalize(J[fg] - J[hd]);
            vec3 palmN = vec3(inverse(C) * vec4(-sg, 0, 0, 0));
            if (d.skinPalmBack) palmN = vec3(inverse(C) * vec4(0, 0, -1, 0));      // a brute that carries its palms turned back
            { const vec3 found = r->skinPalms(d.skin)[sd]; if (dot(found, found) > 0.5f) palmN = dot(found, palmN) < 0 ? -found : found; }
            palmN = normalize(palmN - along * dot(palmN, along));
            G[fg] = p.holds[sd] ? G[fa] * T(J[fg]) * rotate(mat4(1), d.skinCurl, cross(along, palmN)) * T(-J[fg]) : G[fa];
            // what it holds lies across the palm just behind the knuckles, half a hand's thickness toward the body
            const vec3 palm = mix(J[hd], J[fg], 0.72f);
            handM[sd] = base * fore * T(vec3(C * vec4(palm - J[fa] + palmN * d.skinGrip, 0))) * scale(mat4(1), vec3(1.f / S));
            foreM[sd] = base * fore; foreLen[sd] = length(J[hd] - J[fa]);
            G[th] = T(J[th]) * fwd(swing + 0.3f * knee) * T(-J[th]);
            G[sh] = G[th] * T(J[sh]) * rotX(knee) * T(-J[sh]);
        }
        mat4 bones[SJ_COUNT];
        for (int i = 0; i < SJ_COUNT; ++i) bones[i] = base * G[i];
        r->drawSkinned(d.skin, bones, tint);
}

void Game::drawActor(const Actor& a) { if (a.keeper || a.unarmed) drawActor(a, townLook(a)); else drawActor(a, defs[a.kind]); }

void Game::drawActor(const Actor& a, const ActorDef& d) {
    r->place = placeOf(a, d); r->placed = a.feel.on;
    drawFigure(a, d);
    r->placed = false;
}

void Game::drawFigure(const Actor& a, const ActorDef& d) {
    if (d.body >= 0) { drawCreature(a, d); return; }
    if (d.flying) { drawBat(a); return; }
    const int H = d.hero;
    const bool ownEyes = &a == &player && fpView();      // seen from the hero's own eyes: no head in the way, and no body while it rolls
    if (ownEyes && a.rollT >= 0) return;
    float s = std::sin(a.walkPhase), m = std::min(a.moveAmount, 1.2f);
    float bob = std::fabs(std::cos(a.walkPhase)) * 0.035f * m;
    mat4 body = translate(mat4(1), vec3(a.pos.x, a.visualY + bob, a.pos.z)) * rotY(a.yaw);
    if (!a.alive) {
        const float k = fallOf(a);
        body = body * fallTurn(a, 1.5f * k) * translate(mat4(1), vec3(0, d.radius * 0.6f * k, 0));
    } else if (&a == &player && camp.lie > 0) {            // asleep on the bedroll
        float k = ease(camp.lie);
        body = body * rotX(-1.5f * k) * translate(mat4(1), vec3(0, d.radius * 0.6f * k, 0));
    }
    if (a.rollT >= 0) {
        float k = a.rollT / kRollTime;
        mat4 c = translate(mat4(1), vec3(0, d.height * 0.4f, 0));
        float rel = wrapAngle(std::atan2(a.rollDir.x, a.rollDir.z) - a.yaw);
        body = body * rotY(rel) * c * rotX(6.2832f * k) * scale(mat4(1), vec3(1, 0.8f, 1)) * inverse(c) * rotY(-rel);
    }
    // Knees and elbows work through the stride (walkBend), and the arms swing against the legs.
    const bool skinned = d.skin >= 0 && !r->painted;
    const WalkBend wb = walkBend(a.walkPhase, m);
    float legSwing = s * (skinned ? 0.64f : 0.75f) * m;
    float armL = wb.arm[0] + 0.05f, armR = wb.arm[1] + 0.12f;
    float lean = 0.06f * m, twist = wb.twist, spreadR = 0.06f, spreadL = -0.06f, weaponA = 1.15f, headPitch = 0;
    float kneeR = -wb.knee[1], kneeL = -wb.knee[0], elbR = wb.elbow[1], elbL = wb.elbow[0];
    bool bowDrawn = a.draw > 0 && d.offhand >= 0;
    const float blowT = blowTime(a);
    const Strike st = blowT >= 0 ? strikeAt(blowT / d.attackTime, d.attackHit / d.attackTime) : Strike();
    float rollR = 0;                         // how far the edge in the right hand is turned
    if (blowT >= 0 && !d.ranged && H != HERO_WIZARD && H != HERO_THIEF) {
        // the blow: hand drawn back with the elbow folded, then the elbow snaps straight as it lands
        const BlowKind kind = H == HERO_PRIEST || d.height > 2.3f ? BLOW_SMASH : (a.attackSide > 0 ? BLOW_CUT : BLOW_SWEEP);
        const Blow b = meleeBlow(blowT / d.attackTime, d.attackHit / d.attackTime, kind, armR, elbR, weaponA, spreadR, a.feel.low);
        armR = b.arm; elbR = b.elbow; weaponA = b.weapon; twist = b.twist; lean = b.lean; spreadR = b.spread; rollR = b.roll;
        const float off = H == HERO_PRIEST ? 0.4f : 1.f;          // the shield arm stays nearer the body
        armL = mix(armL, b.offArm, b.k * off); elbL = mix(elbL, 0.3f + b.offElbow, b.k * off);
        if (skinned) { kneeR -= b.crouch; kneeL -= b.crouch; legSwing -= 0.36f * b.step; }   // it sinks into the blow, left foot ahead
    }
    float weaponL = 1.3f;
    if (H == HERO_WIZARD) {                      // the staff is carried upright and thrust forward to cast
        armR = 0.32f - s * 0.12f * m; weaponA = armR; elbR = 0.5f;
        if (blowT >= 0) {                    // drawn in to the body, then the arm shoots out straight and the off hand is thrown back
            const float k = st.hit, w = st.draw;
            armR = mix(armR, 1.35f, k) - 0.3f * w; elbR = mix(0.5f, 0.06f, k) + 0.95f * w; weaponA = armR - 0.55f * k + 0.25f * w;
            armL = mix(armL, 1.05f, w) - 0.7f * k; elbL = mix(elbL, 0.75f, std::max(k, w)); lean = 0.24f * k - 0.12f * w; twist = 0.42f * k - 0.38f * w;
            if (skinned) { kneeR -= 0.22f * std::max(k, w); kneeL -= 0.22f * std::max(k, w); legSwing -= 0.2f * k; }
        }
    } else if (H == HERO_THIEF) {                // daggers: quick stabs, right and left in turn
        weaponA = 1.35f;
        if (blowT >= 0) {
            // the elbow is drawn back first, then the arm shoots out straight with the shoulder behind it; the other hand guards
            const float k = st.hit, pull = st.draw, sg = a.attackSide > 0 ? 1.f : -1.f, busy = std::max(k, pull);
            float& arm = sg > 0 ? armR : armL; float& elb = sg > 0 ? elbR : elbL; float& offA = sg > 0 ? armL : armR; float& offE = sg > 0 ? elbL : elbR;
            arm = mix(arm, 1.5f, k) - 0.6f * pull; elb = mix(elb, 0.05f, k) + 1.35f * pull;
            offA = mix(offA, 0.55f, busy); offE = mix(offE, 1.5f, busy);
            (sg > 0 ? weaponA : weaponL) = mix(1.35f, 2.75f, k);        // the point goes in ahead of the hand
            twist = sg * (0.62f * k + 0.12f * st.through - 0.42f * pull);
            lean = 0.32f * k + 0.06f * st.through - 0.06f * pull;
            if (skinned) { kneeR -= 0.4f * k + 0.2f * pull; kneeL -= 0.4f * k + 0.2f * pull; legSwing += sg * 0.34f * k; }
        }
    } else if (H == HERO_PRIEST) {               // the shield comes up across the body
        armL = mix(armL, 1.25f, a.block); spreadL = mix(spreadL, -0.45f, a.block);
        if (blowT < 0) { weaponA = mix(0.85f, 1.15f, a.block); lean += 0.08f * a.block; }
    }
    if (bowDrawn) { armL = 1.5f; armR = 1.25f - 0.35f * a.draw; spreadR = -0.35f; twist = 0.25f; }
    const Flinch fl = flinchOf(a);
    lean += fl.lean; twist += fl.twist; headPitch += fl.head;
    armL += 0.35f * fl.arms; armR += 0.35f * fl.arms * (blowT < 0 ? 1.f : 0.f); spreadL += 0.7f * fl.arms; spreadR -= 0.7f * fl.arms * (blowT < 0 ? 1.f : 0.f);
    if (!a.alive) {                          // the arms go up as it falls, and lie flung out
        const float k = fallOf(a), up = std::sin(3.14159f * std::min(k, 1.f));
        armL = 0.25f + 0.9f * up; armR = 0.1f + 0.7f * up; spreadL = 0.75f * k; spreadR = -0.9f * k; elbL = 0.35f; elbR = 0.5f; lean = -0.12f * up; twist = 0;
    }
    vec4 tint = hurtTint(a);
    if (!a.alive && a.deathT > 0.9f) tint = vec4(0.02f, 0.02f, 0.02f, clamp((a.deathT - 0.9f) / 0.7f, 0.f, 0.85f));

    if (H == HERO_PRIEST) elbL = mix(elbL, 0.9f, a.block);
    if (bowDrawn) { elbL = 0; elbR = 1.3f; }
    // a lit torch or lantern is carried in the left hand of a mesh figure, raised before the body
    const bool lit = d.skin >= 0 && !r->painted && &a == &lightActor() && lights.any() && ail.darkT <= 0 && !bowDrawn && !opt.gallery && !choosing;
    if (lit) elbL = 1.25f;
    if (!a.alive) kneeR = kneeL = 0;
    // under a robe to the ankle the wizard takes short steps, so the cloth is not a tent and no boot comes through it
    if (VoxelModel::sculpted && H == HERO_WIZARD && r->bendLimbs) { legSwing *= 0.42f; kneeR *= 0.35f; kneeL *= 0.35f; }
    if (!r->bendLimbs) kneeR = kneeL = elbR = elbL = 0;
    if (skinned) {
        // One skinned mesh: the same motion, turned into where each bone carries its part of the model.
        SkinPose sp; sp.plant = a.alive && a.rollT < 0 && r->bendLimbs; sp.lean = lean; sp.twist = twist; sp.headPitch = headPitch - lean * 0.5f; sp.hideHead = ownEyes;
        sp.arm[0] = armL; sp.arm[1] = armR; sp.spread[0] = spreadL; sp.spread[1] = spreadR; sp.elbow[0] = elbL; sp.elbow[1] = elbR;
        sp.knee[0] = kneeL; sp.knee[1] = kneeR; sp.legSwing = legSwing;
        sp.holds[0] = lit || d.offItem >= 0 || d.offhand >= 0; sp.holds[1] = d.weapon >= 0;
        mat4 handM[2], foreM[2]; float foreLen[2];
        const float S = d.skinScale;
        poseSkin(d, body, sp, tint, handM, foreM, foreLen);
        const mat4& hR = handM[1]; const mat4& hL = handM[0];
        if (d.weapon >= 0 && !bowDrawn) r->drawMesh(d.weapon, hR * rotX(weaponA + elbR) * rotY(rollR), tint);
        if (lit) {          // the light takes the hand: what it held is slung for the while
            const mat4 upright = hL * rotX(elbL) * rotZ(-spreadL) * fwd(-armL);
            if (lights.lanternLit) r->drawMesh(lanternMesh, upright * translate(mat4(1), vec3(0, -7.f * VOXEL_SIZE, 0)));
            else r->drawMesh(torchMesh, upright * rotX(0.25f));
            lightHand = vec3(hL[3]) + vec3(0, lights.lanternLit ? 0.f : -0.15f, 0); lightHandOn = true;
        }
        if (d.offItem >= 0 && !bowDrawn && (!lit || H == HERO_PRIEST)) {
            if (H == HERO_PRIEST) {                  // strapped to the forearm: at the side when lowered, facing forward when raised
                const float b = a.block;
                const mat4 restore = rotX(elbL) * rotZ(-spreadL) * fwd(-armL);
                r->drawMesh(d.offItem, foreM[0] * translate(mat4(1), vec3(0, -foreLen[0] * 0.6f, 0)) * scale(mat4(1), vec3(1.f / S)) * restore
                    * translate(mat4(1), vec3((1.f - b) * 7.f * VOXEL_SIZE, 0, b * 7.f * VOXEL_SIZE)) * rotY((1.f - b) * 1.5708f), tint);
            } else r->drawMesh(d.offItem, hL * rotX(weaponL + elbL), tint);
        }
        if (d.offhand >= 0 && (H != HERO_THIEF || bowDrawn) && !lit) {
            mat4 upB = rotX(elbL) * (bowDrawn ? rotZ(-spreadL) * fwd(-armL) * rotX(-0.1f) : rotZ(-spreadL) * fwd(-armL) * rotX(0.5f) * rotZ(0.25f));
            r->drawMesh(d.offhand, hL * upB, tint);
        }
        return;
    }
    mat4 torso = body * translate(mat4(1), vec3(0, d.legLen, 0)) * rotX(lean) * rotY(twist);
    // the knight's and priest's cape and the wizard's robe hang from the torso: they swing out over the striding legs
    if (VoxelModel::sculpted && H != HERO_THIEF && a.alive) r->flareNext(-0.03f, std::tan(std::min(std::fabs(legSwing), 1.0f)) * (H == HERO_WIZARD ? 0.95f : 0.68f));
    r->drawMesh(d.torso, torso, tint);
    if (!ownEyes) r->drawMesh(d.head, torso * translate(mat4(1), vec3(0, d.neckY - d.legLen, 0)) * rotX(headPitch - lean * 0.5f), tint);
    mat4 aR = torso * translate(mat4(1), vec3(-d.shoulderX, d.shoulderY - d.legLen, 0)) * fwd(armR) * rotZ(spreadR);
    mat4 aL = torso * translate(mat4(1), vec3(d.shoulderX, d.shoulderY - d.legLen, 0)) * fwd(armL) * rotZ(spreadL);
    // what the hand holds follows the forearm, and keeps the angle it had on a straight arm
    const mat4 foreR = r->bendNext(-d.armLen * 0.5f, elbR);
    r->drawMesh(d.arm, aR, tint);
    const mat4 foreL = r->bendNext(-d.armLen * 0.5f, elbL);
    r->drawMesh(d.arm, aL, tint);
    aR = aR * foreR; aL = aL * foreL;
    if (d.weapon >= 0 && !bowDrawn) r->drawMesh(d.weapon, aR * translate(mat4(1), vec3(0, -d.armLen, 0)) * rotX(weaponA + elbR) * rotY(rollR), tint);
    if (d.offItem >= 0 && !bowDrawn) {
        if (H == HERO_PRIEST) {                  // strapped to the forearm: at the side when lowered, facing forward when raised
            float b = a.block;
            mat4 restore = rotX(elbL) * rotZ(-spreadL) * fwd(-armL);
            mat4 sh = aL * translate(mat4(1), vec3(0, -d.armLen * 0.62f, 0)) * restore
                    * translate(mat4(1), vec3((1.f - b) * 5.f * VOXEL_SIZE, 0, b * 5.f * VOXEL_SIZE)) * rotY((1.f - b) * 1.5708f);
            r->drawMesh(d.offItem, sh, tint);
        } else r->drawMesh(d.offItem, aL * translate(mat4(1), vec3(0, -d.armLen, 0)) * rotX(weaponL + elbL), tint);
    }
    if (d.offhand >= 0 && (H != HERO_THIEF || bowDrawn)) {
        // keep the bow upright in the world regardless of the arm angle
        mat4 hand = aL * translate(mat4(1), vec3(0, -d.armLen, 0));
        mat4 up = rotX(elbL) * (bowDrawn ? rotZ(-spreadL) * fwd(-armL) * rotX(-0.1f) : rotZ(-spreadL) * fwd(-armL) * rotX(0.5f) * rotZ(0.25f));
        r->drawMesh(d.offhand, hand * up, tint);
    }
    r->bendNext(-d.legLen * 0.5f, kneeR);
    r->drawMesh(d.leg, body * translate(mat4(1), vec3(-d.hipX, d.legLen, 0)) * fwd(legSwing + 0.3f * -kneeR), tint);
    r->bendNext(-d.legLen * 0.5f, kneeL);
    r->drawMesh(d.leg, body * translate(mat4(1), vec3(d.hipX, d.legLen, 0)) * fwd(-legSwing + 0.3f * -kneeL), tint);
}

void Game::drawBat(const Actor& a) {
    const ActorDef& d = defs[a.kind];
    const float V = VOXEL_SIZE;
    vec4 tint = hurtTint(a);
    float up = 0.15f + 0.85f * std::sin(a.walkPhase), up2 = 0.7f * std::sin(a.walkPhase - 0.9f);
    mat4 body = translate(mat4(1), a.pos) * rotY(a.yaw);
    if (a.alive) body = body * rotX(clamp(-a.vel.y * 0.12f, -0.7f, 0.7f) + 0.12f) * rotZ(0.12f * std::sin(a.walkPhase * 0.31f));
    else {
        tint = vec4(0.02f, 0.02f, 0.02f, clamp((a.deathT - 0.9f) / 0.7f, 0.f, 0.85f));
        body = body * rotX(a.onGround ? 1.5f : a.deathT * 8.f);
        up = -1.1f; up2 = -0.9f;                                 // wings folded
    }
    if (d.skin >= 0 && !r->painted) {            // one skinned model (tools/characters/rig_parts.py): body and two-part wings
        const vec3* J = r->skinJoints(d.skin);
        auto about = [&](const vec3& j, const mat4& turn) { return translate(mat4(1), j) * turn * translate(mat4(1), -j); };
        mat4 G[SJ_COUNT]; for (auto& g : G) g = mat4(1);
        up = up * 0.7f - 0.05f; up2 *= 0.7f;
        G[SJ_UPPERARM_L] = about(J[SJ_UPPERARM_L], rotZ(up)); G[SJ_FOREARM_L] = G[SJ_UPPERARM_L] * about(J[SJ_FOREARM_L], rotZ(up2));
        G[SJ_UPPERARM_R] = about(J[SJ_UPPERARM_R], rotZ(-up)); G[SJ_FOREARM_R] = G[SJ_UPPERARM_R] * about(J[SJ_FOREARM_R], rotZ(-up2));
        mat4 bones[SJ_COUNT];
        for (int i = 0; i < SJ_COUNT; ++i) bones[i] = body * scale(mat4(1), vec3(d.skinScale)) * G[i];
        r->drawSkinned(d.skin, bones, tint);
        return;
    }
    r->drawMesh(d.torso, body, tint);
    r->drawMesh(d.head, body * translate(mat4(1), vec3(0, 1.5f * V, 6.f * V)) * rotX(-0.15f), tint);
    mat4 wl = body * translate(mat4(1), vec3(3.5f * V, 2.f * V, 0)) * rotZ(up);
    r->drawMesh(d.wing[0], wl, tint);
    r->drawMesh(d.wing[1], wl * translate(mat4(1), vec3(13.f * V, 0, 0)) * rotZ(up2), tint);
    mat4 wr = body * translate(mat4(1), vec3(-3.5f * V, 2.f * V, 0)) * rotZ(-up);
    r->drawMesh(d.wing[2], wr, tint);
    r->drawMesh(d.wing[3], wr * translate(mat4(1), vec3(-13.f * V, 0, 0)) * rotZ(-up2), tint);
}

// Whether a creature needs drawing at all. Each one is thousands of triangles, and most of the time most of them
// are behind the camera, inside the hill or three floors down, so they are tested against the view frustum and
// then with a few sight lines from the camera. One clear line keeps it drawn for a while, which hides the gaps
// between samples; anything close is always drawn.
bool Game::inView(Actor& a) {
    const ActorDef& d = defs[a.kind];
    vec3 c = a.pos + vec3(0, d.height * 0.5f, 0);
    float dist = distance(c, camPos);
    if (dist > 80.f) return false;
    float R = d.height * 0.75f + d.radius + 0.6f;
    if (dist < 5.f + R) { a.seenT = time; return true; }
    vec4 clip = lastViewProj * vec4(c, 1);
    float m = R * 2.2f;
    if (clip.w < -R || std::fabs(clip.x) > clip.w + m || std::fabs(clip.y) > clip.w + m) return false;
    if (time - a.seenT < 0.25f) return true;
    if (combat.camK > 0.35f || (old.k > 0.5f && old.cutR > 0.3f)) { a.seenT = time; return true; }      // the fight camera looks through what is above the heads
    vec3 side = normalize(cross(c - camPos, UP) + vec3(1e-4f, 0, 0)) * (d.radius + 0.25f);
    const vec3 pts[6] = { c, a.pos + vec3(0, d.height + 0.15f, 0), a.pos + vec3(0, 0.25f, 0), c + side, c - side, a.pos + vec3(0, d.height * 0.8f, 0) + side * 0.5f };
    int n = time - a.seenT < 0.9f ? 6 : 3;      // a hidden one gets half the samples each frame
    for (int i = 0; i < n; ++i) {
        vec3 to = pts[a.seenK++ % 6] - camPos;
        float len = length(to);
        if (!world->raycast(camPos, to / len, len - 0.2f, true).hit) { a.seenT = time; return true; }
    }
    return time - a.seenT < 0.9f;
}

void Game::drawEntities() {
    // Some drivers only ready a mesh's buffers at its first draw, which is a hitch when a band of new creatures
    // walks into view. So every mesh is drawn once, collapsed to a point, a few per frame from the start.
    for (int n = 0; n < 12 && warmNext < r->meshCount(); ++n) r->warmMesh(warmNext++);
    static const float swingTest = std::getenv("VX_SWING") ? (float)std::atof(std::getenv("VX_SWING")) : -1.f;
    if (choosing || opt.gallery) {
        // the four heroes side by side: on the selection screen, and in the model gallery
        vec3 f = yawDir(info->spawnYaw), rt = normalize(cross(f, UP));
        for (int k = 0; k < HERO_COUNT; ++k) {
            Actor a; a.kind = AK_PLAYER; a.alive = true;
            if (choosing) {
                a.pos = info->spawn + rt * ((k - 1.5f) * 1.25f) - f * (k == hero ? 0.55f : 0.f);
                a.yaw = info->spawnYaw + 3.14159f;
            } else { a.pos = player.pos + vec3(-1.05f * (k + 1), 0, 0); a.yaw = player.yaw; if (k == hero) continue; }
            float g;
            if (groundHeight(*world, a.pos + vec3(0, 1, 0), 0.2f, 1.f, 3.f, g)) a.pos.y = g;
            a.visualY = a.pos.y;
            if (choosing && k == hero) {         // the chosen one shows what it can do
                float c = std::fmod(chooseT, 2.4f);
                const ActorDef& hd = heroDefs[k];
                if (c > 0.5f && c < 0.5f + hd.attackTime) { a.attackT = c - 0.5f; a.attackSide = 1; }
                else if (c > 1.3f && c < 1.3f + hd.attackTime && k != HERO_PRIEST) { a.attackT = c - 1.3f; a.attackSide = -1; }
                if (k == HERO_PRIEST) a.block = smoothstep(1.3f, 1.5f, c) * (1.f - smoothstep(2.1f, 2.3f, c));
                a.yaw += 0.25f * std::sin(chooseT * 0.9f);
            } else { a.walkPhase = 0.6f; a.moveAmount = opt.gallery ? 0.4f : 0.f; }
            static const char* walkTest = std::getenv("VX_WALK");                   // VX_WALK=phase: freeze a full stride for stills
            if (walkTest && !choosing) { a.walkPhase = (float)std::atof(walkTest); a.moveAmount = 1.f; }
            if (swingTest >= 0 && !choosing) { a.attackT = swingTest * heroDefs[k].attackTime; a.attackSide = 1; a.moveAmount = 0; }   // VX_SWING: freeze a swing for stills
            drawActor(a, heroDefs[k]);
        }
    }
    lightHandOn = false;
    if (!choosing) { if (swingTest >= 0 && opt.gallery) { player.attackT = swingTest * heroDefs[hero].attackTime; player.attackSide = 1; }
        if (opt.gallery && std::getenv("VX_WALK")) { player.walkPhase = (float)std::atof(std::getenv("VX_WALK")); player.moveAmount = 1.f; }
        drawActor(player); if (partyOn) drawParty(); drawGear(); drawCamp(); drawImages(); }
    drawProps();
    streamSkins();
    { double t0 = glfwGetTime(); int nv = 0; std::vector<Actor*> vis; for (auto& e : enemies) if (!e.removed && !(variant & 1024) && inView(e)) vis.push_back(&e);
      static double acc = 0, worst = 0; static int fr = 0; double dtv = (glfwGetTime() - t0) * 1000; acc += dtv; worst = std::max(worst, dtv); (void)nv;
      if (++fr % 120 == 0 && getenv("VX_UPLOADS")) { printf("[inview] %.3f ms avg, %.3f worst, %zu visible\n", acc / 120, worst, vis.size()); acc = worst = 0; }
      for (Actor* e : vis) { r->drawCoarse = distance(e->pos, camPos) > 14.f; drawActor(*e); }
      r->drawCoarse = false; }
    destruction.draw();
    drawLoot();
    for (auto& p : projectiles) {
        vec3 f = normalize(p.vel);
        vec3 rt = normalize(cross(std::fabs(f.y) > 0.99f ? vec3(1, 0, 0) : UP, f));
        vec3 u = cross(f, rt);
        mat4 m(vec4(rt, 0), vec4(u, 0), vec4(f, 0), vec4(p.pos, 1));
        if (p.type >= 1) m = m * rotZ(time * 9.f) * rotX(time * 5.f);
        r->drawMesh(p.type == 0 ? arrowMesh : (p.type == 3 ? (p.look == 2 ? webMesh : (p.look == 1 ? spitMesh : boltMesh)) : (p.type == 2 ? boltMesh : fireballMesh)), m);
    }
    std::vector<ParticleInst> inst;
    inst.reserve(particles.size());
    for (auto& p : particles) {
        float k = clamp(p.life / (p.maxLife * 0.3f), 0.f, 1.f);
        inst.push_back({ vec4(p.pos, p.size * k), vec4(p.color, p.emissive * k) });
    }
    drawTrails();
    r->drawParticles(inst);
    r->drawRain();
}

void Game::drawHud(int fbW, int fbH, float fps, float cpuMs, double gpuMs, const std::string& status) {
    float s = std::max(1.f, std::floor(fbH / 540.f));
    if (menu.open) { drawMenu(fbW, fbH); return; }
    if (maps.open) { drawMap(fbW, fbH, s); return; }
    if (!opt.hud) return;
    char buf[256];
    // performance read-out (always visible: it is how the 60 fps target is verified)
    snprintf(buf, sizeof(buf), "%.0f FPS  %.1f MS  GPU %.1f MS  %dx%d", fps, cpuMs, gpuMs, r->renderW, r->renderH);
    vec4 fc = fps >= 59.5f ? vec4(0.5f, 1, 0.5f, 1) : (fps >= 30 ? vec4(1, 0.9f, 0.3f, 1) : vec4(1, 0.4f, 0.3f, 1));
    r->hudText(8 * s, 8 * s, s * 1.5f, buf, fc);
    if (showDebug) {
        snprintf(buf, sizeof(buf), "POS %.1f %.1f %.1f  YAW %.0f PITCH %.0f", camPos.x, camPos.y, camPos.z, degrees(overrideCam ? camOverride.yaw : (flyMode ? flyCam.yaw : camYaw)), degrees(flyMode ? flyCam.pitch : camPitch));
        r->hudText(8 * s, 24 * s, s, buf, vec4(1));
        snprintf(buf, sizeof(buf), "BRICKS %zu  PAGES %zu  VOXEL DATA %.0f MB  PARTICLES %zu", world->brickCount(), world->pageCount(), world->memoryBytes() / 1048576.0, particles.size());
        r->hudText(8 * s, 34 * s, s, buf, vec4(1));
        snprintf(buf, sizeof(buf), "SHADOWS %s (F5)  AO %s (F6)  DEBUG VIEW %d (F4)  %s", (shadowMode == 0 ? "OFF" : shadowMode == 1 ? "MAP" : shadowMode == 2 ? "MAP+RAYS" : "RAYS"), (aoMode == 0 ? "OFF" : aoMode == 1 ? "FAST" : "FULL"), debugMode, r->gpuName.c_str());
        r->hudText(8 * s, 44 * s, s, buf, vec4(1));
    }
    if (!status.empty()) r->hudText(fbW * 0.5f - Renderer::textWidth(status, s * 2) * 0.5f, 26 * s, s * 2, status, vec4(1, 0.9f, 0.5f, 1));
    if (overrideCam) return;
    if (!choosing && !opt.gallery) drawTravelHud(fbW, fbH, s);
    if (choosing) {
        static const char* blurb[HERO_COUNT][2] = {
            { "SWORD AND BOW, MASTERY AND GRIT, AND A FLASK OF BURNING OIL", "LEFT CLICK SWORD   RIGHT CLICK BOW   1 OR Q OIL FLASK" },
            { "SPELLS: EACH ONE A ROLL OF THE DICE, AND LOST FOR A WHILE IF IT FAILS", "HOLD LEFT CLICK MAGIC MISSILE   NUMBER KEYS CAST THE OTHER SPELLS" },
            { "TWO DAGGERS OR A BOW. FAST, AND DEADLY FROM THE SHADOWS", "HOLD LEFT CLICK DAGGERS   RIGHT CLICK BOW   1 VOLLEY   2 HIDE" },
            { "ARMOR, SHIELD AND HAMMER, AND THE SPELLS OF A GOD", "LEFT CLICK HAMMER   HOLD RIGHT CLICK SHIELD   NUMBER KEYS PRAY" },
        };
        float cx = fbW * 0.5f;
        const char* title = "CHOOSE YOUR HERO";
        r->hudText(cx - Renderer::textWidth(title, s * 4) / 2, fbH * 0.09f, s * 4, title, vec4(1, 0.85f, 0.4f, 1));
        vec3 f = yawDir(info->spawnYaw), rt = normalize(cross(f, UP));
        for (int k = 0; k < HERO_COUNT; ++k) {
            vec3 wp = info->spawn + rt * ((k - 1.5f) * 1.25f) - f * (k == hero ? 0.55f : 0.f) + vec3(0, -0.12f, 0);
            vec4 clip = lastViewProj * vec4(wp, 1);
            if (clip.w < 0.1f) continue;
            float x = (clip.x / clip.w * 0.5f + 0.5f) * fbW, y = (1.f - (clip.y / clip.w * 0.5f + 0.5f)) * fbH;
            snprintf(buf, sizeof(buf), "%d %s", k + 1, heroDefs[k].name);
            float ts = s * (k == hero ? 2.6f : 2.1f);
            r->hudRect(x - Renderer::textWidth(buf, ts) / 2 - 5 * s, y - 4 * s, Renderer::textWidth(buf, ts) + 10 * s, 7 * ts + 8 * s, vec4(0, 0, 0, 0.55f));
            r->hudText(x - Renderer::textWidth(buf, ts) / 2, y, ts, buf, k == hero ? vec4(1, 0.9f, 0.45f, 1) : vec4(1, 1, 1, 1));
        }
        r->hudText(cx - Renderer::textWidth(blurb[hero][0], s * 2) / 2, fbH * 0.865f, s * 2, blurb[hero][0], vec4(1, 1, 1, 0.95f));
        r->hudText(cx - Renderer::textWidth(blurb[hero][1], s * 1.5f) / 2, fbH * 0.865f + 24 * s, s * 1.5f, blurb[hero][1], vec4(0.8f, 0.9f, 1, 0.9f));
        const char* how = "1 TO 4 OR LEFT / RIGHT: HERO   UP / DOWN: STARTING LEVEL   T: ALONE OR FULL PARTY   ENTER OR CLICK TO BEGIN";
        r->hudText(cx - Renderer::textWidth(how, s * 1.6f) / 2, fbH * 0.865f + 44 * s, s * 1.6f, how, vec4(1, 0.85f, 0.4f, 0.9f));
        const char* mode = partyOn ? "FULL PARTY: ALL FOUR SET OUT, THIS ONE LEADS. FIGHTS ARE FOUGHT IN TURNS" : "ALONE: ONE HERO, FIGHTS IN REAL TIME";
        r->hudText(cx - Renderer::textWidth(mode, s * 1.8f) / 2, fbH * 0.15f, s * 1.8f, mode, partyOn ? vec4(0.6f, 1, 0.6f, 1) : vec4(0.8f, 0.9f, 1, 0.9f));
        drawHeroLine(fbW, fbH, s);
        return;
    }

    // crosshair
    float cx = fbW * 0.5f, cy = fbH * 0.5f;
    bool cross = old.k < 0.5f; float hx = cx, hy = cy;
    if (!cross && oldView() && old.look) {       // seen from above it stands on the marked foe, or a few steps before the hero
        const vec4 clip = lastViewProj * vec4(old.mark, 1);
        if (clip.w > 0.5f) { cross = true; hx = (clip.x / clip.w * 0.5f + 0.5f) * fbW; hy = (1.f - (clip.y / clip.w * 0.5f + 0.5f)) * fbH; }
    }
    if (!flyMode && player.alive && combat.camK < 0.5f && cross) {
        float g = (player.draw > 0 ? mix(10.f, 3.f, player.draw) : 5.f) * s, l = 4 * s;
        vec4 cc(1, 1, 1, 0.8f);
        r->hudRect(hx - g - l, hy - s * 0.5f, l, s, cc); r->hudRect(hx + g, hy - s * 0.5f, l, s, cc);
        r->hudRect(hx - s * 0.5f, hy - g - l, s, l, cc); r->hudRect(hx - s * 0.5f, hy + g, s, l, cc);
        r->hudRect(hx - s * 0.5f, hy - s * 0.5f, s, s, cc);
    }
    // enemy health bars; over those that watch the hero without attacking, what they are and how they feel about it
    for (auto& e : enemies) {
        if (e.alive && !e.aware && e.watchT > 0 && foeCalm(e)) {
            const vec4 c = lastViewProj * vec4(e.pos + vec3(0, defs[e.kind].height + 0.25f, 0), 1);
            if (c.w < 0.5f || c.w > 14.f) continue;
            bool speaker = true;                                 // the nearest of a band carries the label for all of it
            for (auto& o : enemies) if (&o != &e && o.alive && o.watchT > 0 && o.spot == e.spot && o.kind == e.kind && distance(o.pos, player.pos) < distance(e.pos, player.pos)) { speaker = false; break; }
            if (!speaker) continue;
            const float x = (c.x / c.w * 0.5f + 0.5f) * fbW, y = (1.f - (c.y / c.w * 0.5f + 0.5f)) * fbH;
            const vec4 col = e.mood == rpg::DS_TERRITORIAL ? vec4(1.0f, 0.65f, 0.25f, 0.95f) : (e.mood == rpg::DS_FRIENDLY ? vec4(0.6f, 0.95f, 0.6f, 0.9f) : vec4(0.9f, 0.9f, 0.75f, 0.9f));
            const char* feel = rpg::dispositionName(e.mood);
            r->hudText(x - Renderer::textWidth(defs[e.kind].name, s) / 2, y - 20 * s, s, defs[e.kind].name, col);
            r->hudText(x - Renderer::textWidth(feel, s) / 2, y - 10 * s, s, feel, col);
            continue;
        }
        if (!e.alive || (e.hp >= defs[e.kind].maxHp && !e.aware)) continue;
        vec4 clip = lastViewProj * vec4(e.pos + vec3(0, defs[e.kind].height + 0.25f, 0), 1);
        if (clip.w < 0.5f || clip.w > 40.f) continue;
        float x = (clip.x / clip.w * 0.5f + 0.5f) * fbW, y = (1.f - (clip.y / clip.w * 0.5f + 0.5f)) * fbH;
        float w = (e.kind == AK_TROLL ? 90.f : 44.f) * s, h = 4 * s;
        r->hudRect(x - w / 2 - s, y - s, w + 2 * s, h + 2 * s, vec4(0, 0, 0, 0.6f));
        r->hudRect(x - w / 2, y, w * clamp(e.hp / defs[e.kind].maxHp, 0.f, 1.f), h, vec4(0.85f, 0.15f, 0.1f, 0.95f));
        if (e.kind == AK_TROLL || (e.kind >= AK_COUNT && clip.w < 12.f)) r->hudText(x - Renderer::textWidth(defs[e.kind].name, s) / 2, y - 10 * s, s, defs[e.kind].name, vec4(1, 0.85f, 0.6f, 1));
    }
    // player bars
    float bw = 150 * s, bh = 9 * s, bx = 12 * s, by = fbH - 26 * s;
    r->hudRect(bx - s, by - s, bw + 2 * s, bh + 2 * s, vec4(0, 0, 0, 0.6f));
    r->hudRect(bx, by, bw * clamp(player.hp / defs[AK_PLAYER].maxHp, 0.f, 1.f), bh, vec4(0.8f, 0.12f, 0.1f, 0.95f));
    snprintf(buf, sizeof(buf), "HP %d/%d", (int)std::max(0.f, std::ceil(player.hp / rpg::kHpScale)), sheet().maxHp);
    r->hudText(bx + 3 * s, by + s, s, buf, vec4(1));
    snprintf(buf, sizeof(buf), "AC %d", heroArmor());
    r->hudText(bx + bw + 5 * s, by + s, s, buf, vec4(0.8f, 0.9f, 1, 0.95f));
    if (!sheetOpen && !packOpen) drawBar(fbW, fbH, s);
    drawLightHud(fbW, fbH, s);
    drawCampHud(fbW, fbH, s);
    if (partyOn && !sheetOpen && !packOpen) drawPartyHud(fbW, fbH, s);
    if (sheet().level >= rpg::kMaxLevel) snprintf(buf, sizeof(buf), "%s  LEVEL %d", defs[AK_PLAYER].name, sheet().level);
    else snprintf(buf, sizeof(buf), "%s  LEVEL %d  XP %d/%d", defs[AK_PLAYER].name, sheet().level, sheet().xp, sheet().xpToNext());
    r->hudText(bx, by - 12 * s, s * 1.2f, buf, vec4(1, 0.85f, 0.4f, 0.9f));
    if (!sheet().pending.empty() && !sheetOpen && std::fmod(time, 1.2f) < 0.9f) r->hudText(bx, by - 24 * s, s * 1.2f, (sheet().pending.front().options[0].type == rpg::FX_LEARN_SPELL ? "A SPELL TO LEARN: PRESS P" : "A TALENT TO CHOOSE: PRESS P"), vec4(0.6f, 1, 0.6f, 1));
    drawSheet(fbW, fbH, s);
    drawPack(fbW, fbH, s);
    drawService(fbW, fbH, s);
    drawKeeperHint(fbW, fbH, s);
    snprintf(buf, sizeof(buf), "KILLS %d   ENEMIES LEFT %d", kills, (int)std::count_if(enemies.begin(), enemies.end(), [](const Actor& a) { return a.alive; }));
    r->hudText(fbW - Renderer::textWidth(buf, s) - 10 * s, fbH - 16 * s, s, buf, vec4(1, 1, 1, 0.9f));

    drawTitle(fbW, fbH, s);
    drawStory(fbW, fbH, s);
    if (oldWindowUp()) drawStatusWindow(fbW, fbH, s);      // over the names that fade in and out
    if (messageT > 0 && !message.empty()) {
        float ms = s * 3;
        r->hudText(cx - Renderer::textWidth(message, ms) / 2, fbH * 0.3f, ms, message, vec4(1, 0.85f, 0.4f, 1));
    }
    if (keyHelpOn() && !packOpen && !sheetOpen && !combat.on) {
        const char* lines[] = {
            "WASD MOVE   MOUSE LOOK   SHIFT SPRINT   SPACE JUMP   CTRL/C DODGE ROLL",
            hero == HERO_WIZARD ? "HOLD LEFT CLICK MAGIC MISSILE   NUMBER KEYS CAST THE SPELLS BELOW (Q OR RIGHT CLICK = 2)   H CHANGE HERO" :
            hero == HERO_THIEF ? "HOLD LEFT CLICK DAGGERS   HOLD RIGHT CLICK DRAW BOW   1 OR Q THREE ARROWS   2 HIDE   H CHANGE HERO" :
            hero == HERO_PRIEST ? "LEFT CLICK HAMMER   HOLD RIGHT CLICK RAISE SHIELD   NUMBER KEYS PRAY (Q HEALS)   H CHANGE HERO" :
            "LEFT CLICK SWORD   HOLD RIGHT CLICK DRAW BOW, RELEASE TO SHOOT   1 OR Q OIL FLASK   H CHANGE HERO",
            "THE SWORD CUTS GRASS, LEAVES AND WOOD: NOTCH A TRUNK AND THE TREE FALLS THAT WAY",
            "L TORCH OR LANTERN   B BACKPACK   M MAP   Z MAKE CAMP   G FORAGE   [ ] TURN THE CLOCK   F3 STATS   F4 DEBUG VIEW   F5 SHADOWS   F6 AO",
            "P CHARACTER SHEET   V VIEW: SHOULDER, FIRST PERSON, OLD-SCHOOL   F1 HIDES THIS HELP (AND SHOWS IT AGAIN)   TAB OR ESC: MENU (CONTROLS, GRAPHICS, SOUND, SAVE, QUIT)",
            "FOLLOW THE PATH TO THE CAVE MOUTH. A TROLL LAIRS IN THE DEEPEST HALL.",
        };
        for (int i = 0; i < 5; ++i)
            r->hudText(cx - Renderer::textWidth(lines[i], s) / 2, fbH - (78 - i * 10) * s, s, lines[i], vec4(1, 1, 1, 0.92f));
    }
    if (flyMode) r->hudText(cx - Renderer::textWidth("FREE CAMERA (THE SAME KEY RETURNS)  WASD + Q/E, SHIFT = FAST", s) / 2, 28 * s, s, "FREE CAMERA (THE SAME KEY RETURNS)  WASD + Q/E, SHIFT = FAST", vec4(0.7f, 0.9f, 1, 1));
}
