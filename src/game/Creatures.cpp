// The bestiary in the game: building its models, drawing each body plan, what the creatures do beyond
// walking up and hitting, the ailments their blows leave on the hero, and which of them are met where.
// The numbers and the choice of creature for a depth are rules (Bestiary.cpp); this file is their game side.
#include "render/SkinnedModel.h"
#include "render/VoxelModel.h"
#include <cctype>
#include "audio/Audio.h"
#include "game/Game.h"
#include "game/GameUtil.h"
#include "game/Bestiary.h"
#include "core/Noise.h"
#include "render/VoxelModel.h"
#include "world/Materials.h"
#include <GLFW/glfw3.h>
#include <atomic>
#include <cstdio>
#include <thread>

using namespace glm;
using namespace gameutil;
using rpg::Creature;

namespace {
mat4 T(vec3 v) { return translate(mat4(1), v); }
mat4 T(float x, float y, float z) { return translate(mat4(1), vec3(x, y, z)); }
mat4 S(float s) { return scale(mat4(1), vec3(s)); }
bool shoots(const Creature& c) {
    return c.trick == rpg::K_BOW || c.trick == rpg::K_THROW || c.trick == rpg::K_BOLT || c.trick == rpg::K_SPIT || c.trick == rpg::K_FIREBLAST || c.trick == rpg::K_DEATHTOUCH || c.trick == rpg::K_WEB;
}
bool inWater(const VoxelWorld& w, vec3 p) { ivec3 v = ivec3(floor(p * VOXELS_PER_METER)); return matWater(w.get(v.x, v.y, v.z)); }
const char* kSiteName[6] = { "", "DUNGEON LEVEL", "CAVE DEPTH", "TOWER FLOOR", "DWARVEN CITY LEVEL", "CASTLE WARD" };
}  // namespace

// ---------------------------------------------------------------------------
// models and numbers
// ---------------------------------------------------------------------------
void Game::initCreatures() {
    double t0 = glfwGetTime();
    const int n = rpg::creatureCount();
    buildCreatureWeapons(*r);
    std::vector<MeshSink> sinks(n);
    std::atomic<int> next{0};
    auto work = [&]() {
        for (;;) {
            int i = next++;
            if (i >= n) break;
            if (rpg::creature(i).legacyKind < 0) buildCreatureModel(i, defs[AK_COUNT + i], sinks[i]);
        }
    };
    std::vector<std::thread> pool;
    int threads = std::max(1, std::min(8, (int)std::thread::hardware_concurrency() - 1));
    for (int t = 0; t < threads; ++t) pool.emplace_back(work);
    work();
    for (auto& th : pool) th.join();
    int skinned = 0;
    size_t tris = 0, trisLo = 0, worst = 0; const char* worstName = "";
    for (int i = 0; i < n; ++i) {
        const Creature& c = rpg::creature(i);
        if (c.legacyKind >= 0) continue;
        ActorDef& d = defs[AK_COUNT + i];
        size_t t = 0;
        for (auto& m : sinks[i].hi) t += m.indices.size() / 3;
        for (auto& m : sinks[i].lo) trisLo += m.indices.size() / 3;
        tris += t;
        if (t > worst) { worst = t; worstName = c.name; }
        if (getenv("VX_CREATURES")) printf("[creatures] %-18s %6zu triangles close up\n", c.name, t);
        uploadCreatureModel(*r, d, sinks[i]);
        // a skinned textured model, where one has been made: assets/characters/creatures/<name>.glb
        if (VoxelModel::meshFigures && !g_assetDir.empty() && c.body != rpg::B_ORB) {
            std::string file;
            for (const char* q = c.name; *q; ++q) file += *q == ' ' || *q == '-' || *q == '\'' ? '_' : (char)std::tolower((unsigned char)*q);
            file = g_assetDir + "/characters/creatures/" + file + ".glb";
            if (FILE* f = fopen(file.c_str(), "rb")) {
                fclose(f);
                // Only noted here: the model itself is read when a creature of this kind first comes near (streamSkins).
                d.skinFile = file; ++skinned;
                d.skinScale = d.height * (c.body == rpg::B_BIRD ? 1.45f : 1.05f);
                // Models of the other body plans (tools/characters/rig_parts.py) are 1 unit in their largest extent:
                // that extent in metres, wing tip to wing tip or nose to tail.
                static const struct { const char* name; float size; } kSize[] = {
                    { "DARKMANTLE", 0.9f }, { "STINGBAT", 0.85f }, { "VULTURE", 2.2f }, { "GIANT WASP", 1.5f },
                    { "GIANT DUNG BEETLE", 1.25f }, { "ANKHEG", 2.6f }, { "GIANT SCORPION", 2.3f }, { "GIANT SPIDER", 2.2f },
                    { "COBRA", 1.3f }, { "GIANT CENTIPEDE", 1.4f }, { "GIANT LEECH", 0.8f }, { "GRAY OOZE", 1.35f },
                    { "ROT FLOWER", 1.6f }, { "VIOLET FUNGUS", 1.3f }, { "SPIDER SWARM", 0.2f }, { "PIRANHA SWARM", 0.24f },
                    { "SCARAB SWARM", 0.18f }, { "SHARK", 2.3f }, { "MERFOLK", 2.0f },
                    { "FLYING SKULL", 0.3f }, { "SKULL CLOUD", 0.26f }, { "CRYSTAL OOZE", 1.2f }, { "SHADOW GIBBERER", 1.0f }, { "SPIDER", 0.42f } };
                for (auto& e : kSize) if (std::strcmp(c.name, e.name) == 0) d.skinScale = e.size;
            }
        }
        // what the rules say, in the game's measures
        static const float pace[5] = { 0.f, 1.3f, 3.0f, 3.0f, 4.4f };
        d.speed = pace[std::min<int>(c.pace, 4)] * ((c.traits & rpg::TR_SMALL) ? 0.9f : 1.f);
        d.flying = (c.traits & rpg::TR_FLY) != 0;
        d.swims = (c.traits & rpg::TR_AQUATIC) != 0;
        if (d.flying) d.speed = std::max(d.speed, 3.4f) * 1.25f;
        d.ranged = false;
        d.meleeRange = d.radius + (c.body == rpg::B_PLANT ? 1.3f : (d.height > 1.9f ? 1.25f : 1.0f));
        d.meleeDamage = (c.foe.dice * (c.foe.sides + 1) * 0.5f + c.foe.bonus) * rpg::kHpScale;
        d.attackTime = 0.62f; d.attackHit = 0.3f;
        d.takePace();
        d.attackCooldown = c.foe.attacks >= 2 ? 0.7f : 1.35f;          // two blows a round come twice as often
        d.hero = -1;
    }
    {   // what creatures spit and spin
        VoxelModel a(5, 5, 7, vec3(2.5f, 2.5f, 3.5f)); a.ellipsoid(vec3(2.5f, 2.5f, 3.5f), vec3(2.2f, 2.2f, 3.2f), Mat::Slime); a.ellipsoid(vec3(2.5f, 2.5f, 4.5f), vec3(1.2f), Mat::WaspYellow);
        spitMesh = r->addMesh(a.mesh());
        VoxelModel b(9, 9, 5, vec3(4.5f, 4.5f, 2.5f));
        for (int i = 0; i < 9; ++i) { b.set(i, 4, 2, Mat::Cobweb); b.set(4, i, 2, Mat::Cobweb); b.set(i, i, 2, Mat::Cobweb); b.set(i, 8 - i, 2, Mat::Cobweb); }
        b.ellipsoid(vec3(4.5f, 4.5f, 2.5f), vec3(1.6f), Mat::White);
        webMesh = r->addMesh(b.mesh());
    }
    printf("[creatures] %d models in %.1fs on %d threads: %.2fM triangles close up, %.2fM far (largest %s, %zu)\n", n, glfwGetTime() - t0, threads + 1, tris / 1e6, trisLo / 1e6, worstName, worst);
    if (skinned) printf("[creatures] %d kinds have a smooth textured model, read when one first comes near\n", skinned);
}

Actor& Game::spawnCreature(int kind, vec3 p, int spot) {
    Actor a; a.kind = (ActorKind)kind; a.pos = p; a.home = p; a.hp = defs[kind].maxHp; a.yaw = frand(0, 6.28f); a.wanderYaw = a.yaw;
    a.visualY = p.y; a.lastPos = p; a.spot = spot; a.strafeDir = (enemies.size() & 1) ? 1.f : -1.f;
    a.trickT = frand(0.5f, 2.5f); a.walkPhase = frand(0, 6.f);
    if (const rpg::Creature* c = rpg::creatureOf(kind)) {        // how it takes to the hero: one roll for the whole band, the same on every return
        rpg::Rng r; r.s = noise::hash3i(spot, (int)opt.seed, 53, 0x0D15u) | 1u; r.next();
        a.mood = (uint8_t)rpg::dispositionOf(*c, rpg::rollReaction(r, sheet().mod(rpg::CHA)));
        if (spot >= 0 && spot < (int)info->encounters.size() && info->encounters[(size_t)spot].site == ES_TOWN) a.mood = rpg::DS_FRIENDLY;
    }
    enemies.push_back(a);
    return enemies.back();
}

// ---------------------------------------------------------------------------
// how they take to the hero
// ---------------------------------------------------------------------------
// Struck, or crowded on its own ground: from now on it fights, whatever its disposition was, and so does its band.
void Game::rouse(Actor& a) {
    a.provoked = a.aware = true;
    if (a.spot < 0 && a.spot > kWildSpot) return;                // it belongs to no band
    for (auto& e : enemies) if (e.spot == a.spot && e.alive) { e.provoked = true; if (distance(e.pos, a.pos) < 14.f) e.aware = true; }
}

// Called a few times a second for a creature that sees the hero, dist meters away. Reach is the distance within
// which its disposition has it attack. Those that attack on sight take their band along; the territorial give
// warning first; the rest only watch.
void Game::takeStock(Actor& a, float dist, float reach) {
    if (heroSafe) return;
    static const bool log = getenv("VX_CREATURES") != nullptr;
    if (a.provoked || a.mood >= rpg::DS_HOSTILE) {
        if (dist >= reach || a.aware) return;
        if (log) printf("[disposition] %s, %s, attacks at %.1f m\n", defs[a.kind].name, rpg::dispositionName(a.mood), dist);
        a.aware = true;
        if (a.spot >= 0 || a.spot <= kWildSpot)                 // one sees, all know
            for (auto& e : enemies) if (e.spot == a.spot && e.alive && !foeCalm(e) && distance(e.pos, a.pos) < 12.f) e.aware = true;
        return;
    }
    if (a.spot >= 0 && a.spot < (int)info->encounters.size() && info->encounters[(size_t)a.spot].site == ES_TOWN) return;     // townsfolk have work to do
    if (a.mood == rpg::DS_TERRITORIAL) {
        const float warn = reach * rpg::kWarnReach / rpg::attackReach(rpg::DS_TERRITORIAL);
        if (dist < reach) {
            if (log) printf("[disposition] %s, crowded at %.1f m, attacks\n", defs[a.kind].name, dist);
            rollNote(std::string("YOU CAME TOO CLOSE: ") + defs[a.kind].name + " ATTACKS", vec3(1.0f, 0.5f, 0.42f));
            rouse(a);
        } else if (dist < warn) {
            a.watchT = 0.6f;
            if (time - a.warnedT > 15.f) {                      // one of the band speaks for all
                for (auto& e : enemies) if (&e == &a || (e.spot == a.spot && (a.spot >= 0 || a.spot <= kWildSpot))) e.warnedT = time;
                if (log) printf("[disposition] %s gives warning at %.1f m\n", defs[a.kind].name, dist);
                rollNote(std::string(defs[a.kind].name) + " WARNS YOU: STAY BACK", vec3(1.0f, 0.75f, 0.35f));
                audio::playAt(audio::A_FOE_ATTACK, a.pos + vec3(0, 1.f, 0));
            }
        }
    } else if (dist < (a.mood == rpg::DS_NEUTRAL ? 10.f : 7.f)) a.watchT = 0.6f;
}

// ---------------------------------------------------------------------------
// who is met where
// ---------------------------------------------------------------------------
// The land lists places where creatures may be met, each with a depth (WorldInfo::encounters). A place is
// filled when the hero comes near and emptied again when they are far away, so the number of live creatures
// stays small however large the land is. What a place holds depends only on the seed and the place, so it
// is the same every time the hero returns, until it has been cleared.
void Game::updateEncounters(float dt) {
    if (!opt.enemies || info->encounters.empty() || getenv("VX_OLD_SPAWNS")) return;
    if (spots.size() != info->encounters.size()) spots.assign(info->encounters.size(), SpotState());
    encounterT -= dt;
    if (encounterT > 0) return;
    encounterT = 0.4f;
    // test hook: VX_BAND="WOLF,4,18,2" puts four wolves 18 m in front of the hero, once; the last number is their
    // disposition (0 friendly to 4 aggressive), left out: rolled as usual
    static bool bandDone = false;
    if (const char* e = getenv("VX_BAND"); e && !bandDone && time > 2.f) {
        bandDone = true;
        char name[40] = ""; int n = 1, mood = -1; float off = 12.f;
        sscanf(e, "%39[^,],%d,%f,%d", name, &n, &off, &mood);
        if (const int id = rpg::creatureByName(name); id >= 0) for (int k = 0; k < n; ++k) {
            const float yaw = player.yaw + (k - (n - 1) * 0.5f) * 0.9f / std::max(off, 1.f); float g;
            vec3 p = player.pos + vec3(std::sin(yaw), 0, std::cos(yaw)) * off;
            if (groundHeight(*world, p + vec3(0, 3.f, 0), 0.3f, 0.f, 12.f, g)) p.y = g;
            Actor& a = spawnCreature(rpg::actorKind(id), p, kWildSpot - 100000);
            if (mood >= 0) a.mood = (uint8_t)std::min(mood, (int)rpg::DS_COUNT - 1);
            printf("[band] %s at %.1f %.1f %.1f, %s\n", defs[a.kind].name, p.x, p.y, p.z, rpg::dispositionName(a.mood));
        }
    }
    const float kNear = 46.f, kFar = 72.f;
    size_t live = 0;
    for (auto& e : enemies) if (e.alive) ++live;
    const vec3 focus = overrideCam || flyMode ? camPos : player.pos;      // a flying camera (the benchmark) wakes the land it looks at
    int nearest = -1, filled = 0; float nearD = 1e9f;
    for (size_t i = 0; i < spots.size(); ++i) {
        const EncounterSpot& es = info->encounters[i];
        SpotState& st = spots[i];
        vec3 dv = es.pos - focus;
        float d = length(vec3(dv.x, dv.y * 2.f, dv.z));                 // floors above and below count as farther away
        float flat = length(vec2(dv.x, dv.z));
        if (flat < 16.f && std::fabs(dv.y) < 2.6f && flat < nearD) { nearD = flat; nearest = (int)i; }
        if (st.live && d > kFar) {                                       // out of reach: put them away unless they are hunting
            bool busy = false;
            for (auto& e : enemies) if (e.spot == (int)i && e.alive && e.aware) busy = true;
            if (!busy) { for (auto& e : enemies) if (e.spot == (int)i) e.removed = true; st.live = false; }
            continue;
        }
        const bool town = es.site == ES_TOWN;
        if (st.live || st.cleared || d > kNear || live >= (town ? 80u : 72u) || filled >= 2) continue;      // two places a tick: a jump of the camera fills the land over a second, not in one frame
        bool open = es.site == ES_LAND;
        if (!town && d < (open ? 20.f : 9.f)) continue;                 // never appear under the hero's nose
        if (st.creature < 0) {
            int count = 0;
            const uint32_t h = noise::hash3i((int)i, (int)opt.seed, es.tier, 9157u);
            if (es.flags & ES_ROOM) {                                    // a rolled room of a site: its die decides (Sites.cpp)
                if (spotRoom.size() != spots.size()) initSites();
                st.creature = roomCreature((int)i, h, count);
            } else if (town) {                                           // townsfolk, and the watch at the gate
                st.creature = rpg::creatureByName(es.tier == 2 ? "GUARD" : "PEASANT");       // tier 3 and up: a keeper (Services.cpp)
                count = es.tier >= 2 ? 1 : 1 + (int)(h & 1u);
            } else {
                // Who lives here is rolled on the encounter table of the place: a lair on that of its biome, a post in
                // the castle, the mines or a site on that of its area (Areas.cpp). Roosts in the air keep the bestiary's
                // own choice of flyers, and so does any place whose table holds nobody who could stand there.
                const bool big = (es.flags & ES_LARGE) || es.site == ES_CITY;
                if (!areasReady) initAreas();
                int own, around; spotTables((int)i, own, around);
                if (own >= 0 && !(es.flags & ES_AIR)) {
                    const bool lair = (es.flags & ES_LAIR) != 0;
                    st.creature = rollResident(own, around, es.tier, h, count, [&](const rpg::Creature& c) {
                        if ((c.traits & rpg::TR_AQUATIC) || c.body == rpg::B_FISH) return false;
                        if (!lair && (c.traits & rpg::TR_FLY) && !(es.flags & ES_HIGH)) return false;
                        return true;
                    });
                    if (st.creature >= 0) count = std::max(1, std::min(count, lair ? 6 : (big ? 6 : 4)));
                }
                if (st.creature < 0 && (es.flags & ES_LAIR)) { st.cleared = true; continue; }
                if (st.creature < 0) st.creature = rpg::pickEncounter(es.tier, es.site, es.flags & ~ES_LAIR, distance(es.pos, info->spawn), h, count);
                if (!big && count > 3 && !(es.flags & ES_LAIR)) count = 3;
                // The castle, the towers, the dungeon, the caves and the city are crowded: every place holds more.
                if (!open && st.creature >= 0 && !(es.flags & ES_AIR)) {
                    const rpg::Creature& pc = rpg::creature(st.creature);
                    count += pc.group > 1 ? 1 : (int)((h >> 9) & 1u);
                    count = std::min(count, big ? 7 : 5);
                }
            }
            st.count = count;
            if (st.creature < 0) { st.cleared = true; continue; }
        }
        const Creature& c = rpg::creature(st.creature);
        const int kind = rpg::actorKind(st.creature);
        const ActorDef& d0 = defs[kind];
        int made = 0;
        if (town && es.tier >= 3) {                                      // a keeper stands exactly where their work is
            vec3 p = es.pos; float g;
            if (groundHeight(*world, p + vec3(0, 0.6f, 0), 0.15f, 0.8f, 3.5f, g)) p.y = g;
            Actor& fresh = spawnCreature(kind, p, (int)i);
            fresh.keeper = std::min(es.tier - 2, (int)KP_COUNT - 1); fresh.unarmed = true;
            { const int st = info->settlementAt(p.x, p.z, 2.f); const vec3 mid = st >= 0 ? info->settlements[(size_t)st].pos : info->town;
              fresh.yaw = fresh.wanderYaw = std::atan2(mid.x - p.x, mid.z - p.z); }                  // facing the square
            if (getenv("VX_TOWN")) printf("[town] keeper %d stands at %.1f %.1f %.1f (town %.1f %.1f)\n", fresh.keeper, p.x, p.y, p.z, info->town.x, info->town.z);
            made = 1; ++live;
        } else
        for (int k = 0; k < st.count; ++k) {
            for (int tries = 0; tries < 6; ++tries) {
                float ang = (k + tries * 0.37f) * 2.4f + (float)i, rad = k == 0 && tries == 0 ? 0.f : (0.5f + d0.radius * 2.f) * std::sqrt((float)(k + tries));
                vec3 p = es.pos + vec3(std::cos(ang) * rad, 0, std::sin(ang) * rad);
                if (d0.swims) {
                    bool wet = false;
                    for (float dy = 0; dy <= 1.2f && !wet; dy += 0.2f) for (int sg = -1; sg <= 1 && !wet; sg += 2) if (inWater(*world, p + vec3(0, dy * sg, 0))) { p.y += dy * sg; wet = true; }
                    if (!wet) continue;
                } else if (d0.flying) {
                    ivec3 v = ivec3(floor(p * VOXELS_PER_METER));
                    if (world->solid(v.x, v.y, v.z)) continue;
                    if (!(es.flags & ES_AIR)) p.y += 1.6f;
                    v = ivec3(floor(p * VOXELS_PER_METER));
                    if (world->solid(v.x, v.y, v.z)) p.y -= 1.0f;
                } else {
                    float g;
                    if (!groundHeight(*world, p + vec3(0, 0.6f, 0), d0.radius, 0.8f, 3.5f, g)) continue;
                    p.y = g;
                    if (bodyBlocked(*world, p, d0.radius, d0.height) || inWater(*world, p + vec3(0, 0.5f, 0))) continue;
                }
                Actor& fresh = spawnCreature(kind, p, (int)i);
                if (town && es.tier == 1) fresh.unarmed = true;              // townsfolk go about without a weapon
                if (es.flags & ES_ROOM) dressRoomActor(fresh, (int)i, k);
                else if (es.flags & ES_LAIR) dressLairActor(fresh, (int)i);
                ++made; ++live;
                break;
            }
        }
        if (made > 0) { ++filled; st.live = true; st.alive = made; if (getenv("VX_BOTLOG") || getenv("VX_CREATURES")) printf("[encounter] spot %zu tier %d site %d: %d x %s (level %d), %s\n", i, es.tier, es.site, made, c.name, c.foe.level, rpg::dispositionName(enemies.back().mood)); }
    }
    // How deep the hero is, for the banner.
    int tierNow = 0, siteNow = 0;
    if (nearest >= 0) { tierNow = info->encounters[nearest].tier; siteNow = info->encounters[nearest].site; }
    int key = tierNow * 8 + siteNow;
    if (key != heroTier) { heroTier = key; tierT = 0; }
    else if (key != shownTier && (tierT += 0.4f) > 1.5f) {
        shownTier = key;
        if (tierNow > 0 && siteNow >= 1 && siteNow <= 5 && messageT <= 0 && titleT <= 1.5f) { char buf[48]; snprintf(buf, sizeof(buf), "%s %d", kSiteName[siteNow], tierNow); message = buf; messageT = 2.5f; }
    }
}

// ---------------------------------------------------------------------------
// ailments
// ---------------------------------------------------------------------------
// The hero resists with d20 + the ability's modifier against the difficulty. A difficulty of 0 cannot be resisted.
bool Game::heroSaves(int ability, int dc, bool edge) {
    if (dc <= 0) return false;
    int d = dice.die(20);
    if (edge) d = std::max(d, dice.die(20));                                          // a lesson learned: the better of two dice
    if (hero == HERO_KNIGHT && ability == rpg::STR) d = std::max(d, dice.die(20));      // a fighter's grit: the better of two dice to break free or stand fast
    bool ok = d + sheet().mod(ability) >= dc;
    if (!ok && magic.luck > 0) { --magic.luck; d = dice.die(20); ok = d + sheet().mod(ability) >= dc; }
    char b[96];
    snprintf(b, sizeof(b), "%s CHECK  D20 %d%+d = %d VS %d  %s", rpg::abilityName(ability), d, sheet().mod(ability), d + sheet().mod(ability), dc, ok ? "RESISTED" : "FAILED");
    rollNote(b, ok ? vec3(0.6f, 0.8f, 1.0f) : vec3(1.0f, 0.5f, 0.42f));
    return ok;
}

void Game::updateAilments(float dt) {
    ail.stunT = std::max(0.f, ail.stunT - dt); ail.stunGuardT = std::max(0.f, ail.stunGuardT - dt);
    ail.slowT = std::max(0.f, ail.slowT - dt); ail.weakT = std::max(0.f, ail.weakT - dt); ail.corrodeT = std::max(0.f, ail.corrodeT - dt);
    ail.darkT = std::max(0.f, ail.darkT - dt); ail.pullT = std::max(0.f, ail.pullT - dt);
    if (!player.alive) { ail = Ailments(); return; }
    if (ail.poisonT > 0) {
        ail.poisonT -= dt; ail.poisonTick -= dt;
        if (ail.poisonTick <= 0) {
            ail.poisonTick = 1.f;
            player.hp -= ail.poisonDmg; player.hurtT = 0.15f; sinceDamage = 0;
            burst(player.pos + vec3(0, 1.1f, 0), 5, vec3(0.3f, 0.7f, 0.1f), 1.5f, 0.5f, 0.025f, 0.5f);
            if (player.hp <= 0) { player.hp = 0; damageActor(player, 1.f, player.pos, 0.f); }
        }
    }
    if (ail.stunT > 0 && particles.size() < 4000 && frand() < dt * 20.f) {
        float a = time * 6.f;
        particles.push_back({ player.pos + vec3(std::cos(a) * 0.3f, 1.95f, std::sin(a) * 0.3f), vec3(0), vec3(1.0f, 0.9f, 0.3f), 0.35f, 0.35f, 0.025f, 3.f, 0.f });
    }
}

// What a creature's blow does beyond the wound, if it landed.
void Game::creatureTouch(Actor& a, float hpBefore) {
    if (player.hp >= hpBefore || !player.alive) return;
    const Creature* c = rpg::creatureOf(a.kind);
    if (!c) return;
    auto say = [&](const char* m) { message = m; messageT = 1.6f; };
    auto poison = [&](float seconds, int sheetHp) { ail.poisonT = seconds; ail.poisonDmg = sheetHp * rpg::kHpScale / seconds; ail.poisonTick = 1.f; };
    // The bear's crush: the rules give one more damage die when both claws land in a round. Two blows that land
    // within a round's length of each other count as that.
    if (c->traits & rpg::TR_CRUSH) {
        if (time - a.lastHitT < 2.2f) {
            a.lastHitT = -1e9f;
            const float extra = dice.dice(c->foe.dice, c->foe.sides) * rpg::kHpScale;
            damageActor(player, extra, a.pos, 1.5f);
            say("CRUSHED!");
        } else a.lastHitT = time;
    }
    switch (c->touch) {
    case rpg::T_CORRODE:    // the rules dissolve plain metal for good, three times in six; here the armour is pitted for a minute
        if (dice.die(6) <= 3) { ail.corrodeT = 60.f; say("THE OOZE EATS INTO YOUR ARMOUR"); }
        break;
    case rpg::T_VENOM:      // the rules' venom kills outright; here it eats at the hero for a while
        if (!heroSaves(rpg::CON, c->touchDC)) { poison(6.f, dice.dice(c->touchDC >= 15 ? 2 : 1, 4)); say("POISONED!"); }
        break;
    case rpg::T_DISEASE:
        if (!heroSaves(rpg::CON, c->touchDC)) { poison(10.f, dice.die(4)); say("THE BITE FESTERS"); }
        break;
    case rpg::T_PARALYZE:   // rounds of helplessness become a second or two, and not twice in a row
        if (ail.stunGuardT <= 0 && !heroSaves(rpg::CON, c->touchDC)) { ail.stunT = 1.5f; ail.stunGuardT = 8.f; say("PARALYZED!"); }
        break;
    case rpg::T_SLEEP:
        if (ail.stunGuardT <= 0 && !heroSaves(rpg::WIS, c->touchDC)) { ail.stunT = 2.2f; ail.stunGuardT = 10.f; say("YOU FALL ASLEEP"); }
        break;
    case rpg::T_WEAKEN:
        ail.weakT = 12.f; say("YOUR STRENGTH FADES");
        break;
    case rpg::T_DRAIN:
        ail.weakT = std::max(ail.weakT, 8.f);
        a.hp = std::min(defs[a.kind].maxHp, a.hp + (hpBefore - player.hp) * 0.5f);
        burst(a.pos + vec3(0, defs[a.kind].height * 0.6f, 0), 10, vec3(0.5f, 0.2f, 0.8f), 2.f, 3.f, 0.025f, 0.6f);
        say("IT DRINKS YOUR LIFE");
        break;
    case rpg::T_LATCH:
        if (!heroSaves(rpg::STR, c->touchDC)) { poison(4.f, dice.die(4)); say("IT HOLDS ON!"); }
        break;
    case rpg::T_KNOCK:
        if (!heroSaves(rpg::STR, c->touchDC)) { vec3 d = normalize(vec3(player.pos.x - a.pos.x, 0, player.pos.z - a.pos.z) + vec3(1e-3f, 0, 0)); player.vel += d * 8.f; player.vel.y += 4.f; }
        break;
    case rpg::T_GRAB:
        if (!heroSaves(rpg::STR, c->touchDC)) { ail.slowT = 2.5f; say("HELD FAST!"); }
        break;
    case rpg::T_PETRIFY:    // turning to stone for good would end the game: the limbs stiffen, and a second failure locks them
        if (!heroSaves(rpg::CON, c->touchDC)) {
            if (ail.slowT > 0 && ail.stunGuardT <= 0) { ail.stunT = 2.5f; ail.stunGuardT = 10.f; say("TURNING TO STONE!"); }
            else { ail.slowT = 7.f; say("YOUR LIMBS STIFFEN"); }
        }
        break;
    case rpg::T_IGNITE:
        poison(3.f, dice.die(4));
        burst(player.pos + vec3(0, 1.0f, 0), 16, vec3(1.0f, 0.45f, 0.1f), 2.5f, 5.f, 0.03f, 0.6f);
        break;
    default: break;
    }
}

// ---------------------------------------------------------------------------
// tricks
// ---------------------------------------------------------------------------
// Called for a creature that knows where the hero is, before the plain walk-up-and-strike. Returns true
// when it has done something else with this moment (a shot, say), so the usual blow is skipped.
bool Game::creatureThinks(Actor& a, float dt, bool los, float flat, vec3 to, vec3& wish, float& speed) {
    const ActorDef& def = defs[a.kind];
    const Creature& c = rpg::creature(def.creature);
    const vec3 mid = a.pos + vec3(0, def.height * 0.7f, 0);
    const vec3 dir = flat > 1e-3f ? vec3(to.x, 0, to.z) / flat : vec3(0, 0, 1);
    foeExtra = 0;
    if (c.traits & rpg::TR_PACK) {                  // a pack is bolder with a packmate at its side
        for (auto& e : enemies) if (&e != &a && e.alive && e.kind == a.kind && distance(e.pos, a.pos) < 3.5f) { foeExtra = 1; break; }
    }
    if (a.size > 1.01f) foeExtra += 2;
    if (a.raged) { speed *= 1.3f; foeExtra += 1; }
    if (c.traits & rpg::TR_ROOTED) speed = 0;

    // a shot in the making
    if (a.shooting) {
        wish = vec3(0);
        a.yaw = turnToward(a.yaw, std::atan2(to.x, to.z), dt * 7.f);
        a.attackT += dt;
        a.draw = clamp(a.attackT / def.attackHit, 0.f, 1.f);
        if (!a.attackHitDone && a.attackT >= def.attackHit) {
            a.attackHitDone = true;
            vec3 origin = mid + yawDir(a.yaw) * (def.radius + 0.35f);
            vec3 tp = player.pos + vec3(0, 1.1f, 0);
            float dmg = (c.foe.dice2 * (c.foe.sides2 + 1) * 0.5f + c.foe.bonus2) * rpg::kHpScale;
            if (c.trick == rpg::K_BOW || c.trick == rpg::K_THROW) {
                tp += vec3(player.vel.x, 0, player.vel.z) * (flat / 24.f) * 0.7f;
                vec3 d = tp - origin;
                float L = length(vec2(d.x, d.z)), v = c.trick == rpg::K_BOW ? 26.f : 19.f, gg = 9.8f;
                float disc = v * v * v * v - gg * (gg * L * L + 2 * d.y * v * v);
                float ang = disc > 0 ? std::atan((v * v - std::sqrt(disc)) / (gg * std::max(L, 0.1f))) : 0.6f;
                vec3 fdir = normalize(vec3(d.x, 0, d.z) + vec3(1e-5f, 0, 0));
                vec3 shot = fdir * std::cos(ang) + vec3(0, 1, 0) * std::sin(ang) + vec3(frand(-1, 1), frand(-1, 1), frand(-1, 1)) * 0.03f;
                fireArrow(origin, shot, v, dmg, false);
                projectiles.back().kind = a.kind;
            } else {
                int look = c.trick == rpg::K_SPIT ? 1 : (c.trick == rpg::K_WEB ? 2 : 3);
                vec3 d = normalize(tp - origin + vec3(frand(-1, 1), frand(-1, 1), frand(-1, 1)) * 0.25f);
                if (c.trick == rpg::K_FIREBLAST) { projectiles.push_back({ origin, d * 15.f, 2, false, false, 3.f, dmg, a.kind, 0 }); }
                else projectiles.push_back({ origin, d * (look == 3 ? 15.f : 12.f), 3, false, false, 2.5f, dmg, a.kind, look });
                if (look == 3 || c.trick == rpg::K_FIREBLAST) flashes.push_back({ origin, 4.f, c.trick == rpg::K_FIREBLAST ? vec3(5, 2, 0.5f) : vec3(2.5f, 0.6f, 4.f) });
            }
        }
        if (a.attackT >= def.attackTime + 0.15f) { a.attackT = -1; a.draw = 0; a.shooting = false; a.trickT = frand(3.2f, 5.f); a.cooldown = std::max(a.cooldown, 0.4f); }
        return true;
    }
    if (def.flying && a.trickT <= 0 && shoots(c) && los && flat > 3.f && flat < 16.f && a.mode == 1) {      // flyers loose their shot while hovering
        vec3 origin = a.pos, tp = player.pos + vec3(0, 1.1f, 0);
        float dmg = (c.foe.dice2 * (c.foe.sides2 + 1) * 0.5f + c.foe.bonus2) * rpg::kHpScale;
        projectiles.push_back({ origin, normalize(tp - origin) * 13.f, 3, false, false, 2.5f, dmg, a.kind, c.trick == rpg::K_WEB ? 2 : 3 });
        a.trickT = frand(4.f, 6.f);
        return true;
    }
    if (!def.flying && a.attackT < 0 && a.trickT <= 0 && shoots(c) && los && a.fleeT <= 0
        && flat > (c.trick == rpg::K_SPIT ? 2.5f : 4.5f) && flat < (c.trick == rpg::K_SPIT || c.trick == rpg::K_WEB ? 9.f : 21.f) && std::fabs(to.y) < 6.f) {
        a.shooting = true; a.attackT = 0; a.attackHitDone = false; a.attackSide = 1; audio::playAt(audio::A_FOE_ATTACK, a.pos + vec3(0, 1.f, 0));
        wish = vec3(0);
        return true;
    }

    switch (c.trick) {
    case rpg::K_MEND:
        if (a.trickT <= 0) {
            a.trickT = rpg::kRound;
            for (auto& e : enemies) if (e.alive && e.hp < defs[e.kind].maxHp * 0.7f && distance(e.pos, a.pos) < 8.f) {
                e.hp = std::min(defs[e.kind].maxHp, e.hp + dice.die(6) * rpg::kHpScale);
                burst(e.pos + vec3(0, defs[e.kind].height * 0.7f, 0), 14, vec3(1.0f, 0.9f, 0.5f), 1.5f, 4.f, 0.025f, 0.8f);
                break;
            }
        }
        break;
    case rpg::K_DARKNESS:
        if (a.trickT <= 0 && flat < 7.f && los) {
            a.trickT = 16.f; ail.darkT = 7.f;
            burst(mid, 30, vec3(0.01f, 0.01f, 0.02f), 3.f, 0, 0.06f, 1.2f);
            message = "YOUR LIGHT GUTTERS OUT"; messageT = 2.f;
        }
        break;
    case rpg::K_GAS:
        if (a.trickT <= 0 && flat < 2.6f) {
            a.trickT = rpg::kRound * 1.5f;
            burst(mid, 40, vec3(0.35f, 0.5f, 0.1f), 2.5f, 0, 0.07f, 1.5f);
            if (!heroSaves(rpg::CON, c.trickDC)) { ail.poisonT = 4.f; ail.poisonDmg = dice.die(4) * rpg::kHpScale / 4.f; ail.poisonTick = 1.f; ail.slowT = std::max(ail.slowT, 2.f); message = "CHOKING FUMES!"; messageT = 1.6f; }
        }
        break;
    case rpg::K_SONG:
        if (a.trickT <= 0 && flat < 14.f && flat > 2.5f && los) {
            a.trickT = 10.f;
            burst(mid, 16, vec3(0.9f, 0.6f, 1.0f), 2.f, 3.f, 0.03f, 1.2f);
            if (!heroSaves(rpg::WIS, c.trickDC)) { ail.pullT = 2.5f; ail.pullTo = a.pos; message = "THE SONG DRAWS YOU ON"; messageT = 2.f; }
        }
        break;
    case rpg::K_SCREAM:
        if (a.trickT <= 0 && flat < 5.f && los) {
            a.trickT = 11.f;
            burst(mid, 26, vec3(1.0f, 0.5f, 0.1f), 5.f, 3.f, 0.03f, 0.6f);
            if (ail.stunGuardT <= 0 && !heroSaves(rpg::WIS, c.trickDC)) { ail.stunT = 1.3f; ail.stunGuardT = 8.f; message = "FROZEN WITH DREAD"; messageT = 1.6f; }
        }
        break;
    case rpg::K_TONGUE:
        if (a.trickT <= 0 && flat > 2.2f && flat < 6.5f && los && a.attackT < 0) {
            a.trickT = 5.f;
            for (int i = 0; i < 14; ++i) if (particles.size() < 4000) particles.push_back({ mix(mid, player.pos + vec3(0, 1.0f, 0), i / 13.f), vec3(0), vec3(0.8f, 0.25f, 0.3f), 0.35f, 0.35f, 0.04f, 0, 0.f });
            if (!heroSaves(rpg::STR, c.trickDC)) { player.vel -= dir * 9.f; player.vel.y += 2.5f; message = "ITS TONGUE DRAGS YOU IN"; messageT = 1.5f; }
        }
        break;
    case rpg::K_VANISH:
        if (a.trickT <= 0) {
            a.trickT = 9.f; a.hideT = 2.6f;
            burst(mid, 18, vec3(0.5f, 0.5f, 0.55f), 2.f, 0, 0.04f, 0.8f);
        }
        break;
    case rpg::K_RAGE:
        if (!a.raged && a.hp < def.maxHp * 0.5f) { a.raged = true; burst(mid, 16, vec3(0.9f, 0.1f, 0.05f), 3.f, 2.f, 0.03f, 0.6f); }
        break;
    case rpg::K_ENLARGE:
        if (a.trickT <= 0 && a.size < 1.45f) a.size = std::min(1.45f, a.size + dt * 0.5f);
        break;
    default: break;
    }
    if ((c.traits & rpg::TR_DODGE) && flat < 4.f && a.attackT < 0 && a.trickT > 0.6f) { wish = -dir; a.yaw = turnToward(a.yaw, std::atan2(to.x, to.z), dt * 7.f); return true; }   // keeps out of reach between spells
    return false;
}

// Creatures of the water never leave it: they patrol where they were met and go for a hero who wades in.
void Game::updateSwimmer(Actor& a, float dt) {
    const ActorDef& def = defs[a.kind];
    const Creature& c = rpg::creature(def.creature);
    a.walkPhase += dt * kFigurePace * (3.f + 7.f * std::min(1.f, length(a.vel) / std::max(def.speed, 0.1f)));
    bool playerOk = player.alive && !overrideCam && !flyMode && magic.hiddenT <= 0;
    vec3 chest = player.pos + vec3(0, 0.5f, 0);
    vec3 to = chest - a.pos;
    float dist = length(to);
    bool wading = playerOk && (inWater(*world, player.pos + vec3(0, 0.25f, 0)) || inWater(*world, player.pos + vec3(0, 0.7f, 0)));
    a.aiTimer -= dt;
    if (a.aiTimer <= 0) {
        a.aiTimer = 0.3f;
        if (wading) takeStock(a, dist, std::min(11.f, rpg::attackReach(a.mood)));
        if (a.aware && (!wading || dist > 16.f)) a.aware = false;
    }
    float t = time + a.home.x * 1.3f + a.home.z;
    vec3 goal; float speed = def.speed;
    if (a.aware) {
        goal = chest;
        if (dist < def.meleeRange + 0.2f && a.cooldown <= 0 && a.attackT < 0) { a.attackT = 0; a.attackHitDone = false; audio::playAt(audio::A_FOE_ATTACK, a.pos + vec3(0, 1.f, 0)); }
    } else {
        float rad = 2.5f + 1.0f * std::sin(t * 0.21f), ang = t * 0.45f * a.strafeDir;
        goal = a.home + vec3(std::cos(ang) * rad, 0.15f * std::sin(t * 0.7f), std::sin(ang) * rad);
        speed *= 0.45f;
    }
    if (a.attackT >= 0) {
        a.attackT += dt;
        if (!a.attackHitDone && a.attackT >= def.attackHit) {
            a.attackHitDone = true;
            if (dist < def.meleeRange + 0.5f) { float before = player.hp; foeWhich = 0; damageActor(player, def.meleeDamage, a.pos, 2.5f, a.kind); foeWhich = -1; creatureTouch(a, before); }
        }
        if (a.attackT >= def.attackTime) { a.attackT = -1; a.cooldown = def.attackCooldown; }
    }
    vec3 want = goal - a.pos; float wl = length(want);
    vec3 tv = wl > 1e-3f ? want / wl * std::min(speed, wl * 3.f) : vec3(0);
    a.vel += (tv - a.vel) * std::min(1.f, dt * 3.5f);
    auto wet = [&](vec3 p) { return inWater(*world, p) && inWater(*world, p + vec3(0, std::min(def.radius, 0.2f), 0)); };
    vec3 step = a.vel * dt;
    if (wet(a.pos + step)) a.pos += step;
    else for (int ax = 0; ax < 3; ++ax) { vec3 p = a.pos; p[ax] += step[ax]; if (wet(p)) a.pos = p; else a.vel[ax] *= -0.2f; }
    if (length(vec2(a.vel.x, a.vel.z)) > 0.15f) a.yaw = turnToward(a.yaw, std::atan2(a.vel.x, a.vel.z), dt * 5.f);
    a.visualY = a.pos.y; a.onGround = false;
    a.moveAmount = length(a.vel) / std::max(def.speed, 0.1f);
}

// ---------------------------------------------------------------------------
// Skinned creature models come and go with the creatures. Eighty kinds with their textures are over a gigabyte, and
// a place holds a handful of kinds, so a kind's model is read when one of them first comes near (on another thread;
// until it is there the creature is drawn from its voxel parts) and let go when none has been near for a while.
// ---------------------------------------------------------------------------
void Game::streamSkins() {
    // Stills and tests read at once. Test hooks: VX_SKIN_ASYNC=1 uses the thread in the gallery too, VX_SKINS=1 logs each
    // model taken up and let go, VX_SKIN_KEEP=seconds, VX_SKIN_DROP=t counts nothing as near after t seconds.
    static const bool now = (opt.gallery && !std::getenv("VX_SKIN_ASYNC")) || std::getenv("VX_SKIN_SYNC");
    static const bool report = std::getenv("VX_SKINS") != nullptr;
    static const float keep = std::getenv("VX_SKIN_KEEP") ? (float)std::atof(std::getenv("VX_SKIN_KEEP")) : 90.f;
    static const float dropT = std::getenv("VX_SKIN_DROP") ? (float)std::atof(std::getenv("VX_SKIN_DROP")) : -1.f;
    const float near = dropT > 0 && time > dropT ? -1.f : 70.f;
    for (auto& e : enemies) {
        if (e.removed) continue;
        ActorDef& d = defs[e.kind];
        if (d.skinFile.empty() || distance(e.pos, camPos) > near) continue;
        d.skinUsedT = time;
        if (d.skin >= 0 || d.skinLoading || d.skinFailed) continue;
        if (now) {
            SkinnedData sd;
            if (loadSkinned(d.skinFile, sd) && !sd.rigid) d.skin = r->addSkinned(sd);
            else { d.skinFailed = true; fprintf(stderr, "[characters] could not load %s\n", d.skinFile.c_str()); }
            continue;
        }
        if (skinLoads.size() >= 2) continue;
        d.skinLoading = true;
        const std::string file = d.skinFile;
        skinLoads.push_back({ e.kind, std::async(std::launch::async, [file]() {
            auto sd = std::make_shared<SkinnedData>();
            if (!loadSkinned(file, *sd) || sd->rigid) sd.reset();
            return sd; }) });
    }
    // one finished model a frame goes to the graphics card
    for (size_t i = 0; i < skinLoads.size(); ++i) {
        if (skinLoads[i].done.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
        ActorDef& d = defs[skinLoads[i].kind];
        std::shared_ptr<SkinnedData> sd = skinLoads[i].done.get();
        skinLoads.erase(skinLoads.begin() + i);
        d.skinLoading = false;
        if (sd) { d.skin = r->addSkinned(*sd); if (report) printf("[skins] + %s (%d held)\n", d.name, r->skinsHeld()); }
        else { d.skinFailed = true; fprintf(stderr, "[characters] could not load %s\n", d.skinFile.c_str()); }
        break;
    }
    if (now && dropT < 0) return;
    for (auto& d : defs) if (d.skin >= 0 && !d.skinFile.empty() && time - d.skinUsedT > keep) {
        r->freeSkinned(d.skin); d.skin = -1;
        if (report) printf("[skins] - %s (%d held)\n", d.name, r->skinsHeld());
    }
}

// ---------------------------------------------------------------------------
// drawing
// ---------------------------------------------------------------------------
void Game::drawCreature(const Actor& a, const ActorDef& d) {
    if (a.hideT > 0 && a.alive) return;
    // VX_WALK=phase freezes every creature in mid-stride at that phase of its walk, for stills of the gait
    static const char* walkTest = std::getenv("VX_WALK");
    const float ph = walkTest ? (float)std::atof(walkTest) : a.walkPhase, s = std::sin(ph), m = walkTest ? 1.f : std::min(a.moveAmount, 1.2f);
    vec4 tint = hurtTint(a);
    float dead = 0;
    if (!a.alive) { dead = fallOf(a); if (a.deathT > 0.9f) tint = vec4(0.02f, 0.02f, 0.02f, clamp((a.deathT - 0.9f) / 0.7f, 0.f, 0.85f)); }
    if (a.raged && a.alive && a.hurtT <= 0) tint = vec4(1.f, 0.1f, 0.05f, 0.18f);
    // progress of a blow: atk drawn back, then strike as it goes home: all the way at the moment the blow lands
    float atk = 0, strike = 0;
    static const char* swingTest = std::getenv("VX_SWING");          // VX_SWING=0..1 freezes the gallery's creatures in a blow too
    const float blowT = swingTest && opt.gallery ? (float)std::atof(swingTest) : (blowTime(a) >= 0 ? blowTime(a) / d.attackTime : -1.f);
    if (blowT >= 0) { const Strike st = strikeAt(blowT, d.attackHit / d.attackTime); atk = st.draw; strike = st.hit * (0.85f + 0.15f * st.through); }
    const float y0 = d.flying || d.swims ? a.pos.y : a.visualY;
    mat4 B = T(a.pos.x, y0, a.pos.z) * rotY(a.yaw);
    if (a.size != 1.f) B = B * S(a.size);
    auto draw = [&](int mesh, const mat4& mm) { if (mesh >= 0) r->drawMesh(mesh, mm, tint); };
    const float idle = std::sin(time * 1.7f + a.home.x * 3.f);

    if (d.skin >= 0 && !r->painted && d.body != rpg::B_BIPED && d.body != rpg::B_QUAD && d.body != rpg::B_BIRD) {
        // One skinned model from tools/characters/rig_parts.py: a chain of bones along the body (or up a plant), each
        // turning about the middle of its stretch, and bones for what sticks out to the sides (wings, legs, tendrils).
        static const int CH[8] = { SJ_HEAD, SJ_TORSO, SJ_PELVIS, SJ_THIGH_L, SJ_SHIN_L, SJ_THIGH_R, SJ_SHIN_R, SJ_HAND_R };
        const float SC = d.skinScale, PI = 3.14159f;
        const vec3* J = r->skinJoints(d.skin);
        const mat4 SCm = glm::scale(mat4(1), vec3(SC));
        auto about = [&](const vec3& j, const mat4& turn) { return T(j) * turn * T(-j); };
        mat4 G[SJ_COUNT]; for (auto& g : G) g = mat4(1);
        mat4 base = B;
        auto send = [&]() { mat4 bones[SJ_COUNT]; for (int i = 0; i < SJ_COUNT; ++i) bones[i] = base * G[i]; r->drawSkinned(d.skin, bones, tint); };
        const float zh = J[SJ_HEAD].z;
        switch (d.body) {
        case rpg::B_WINGED: {
            float beat = a.alive ? ph * d.m[5] / 19.f : 0.f;
            float up = 0.1f + 0.6f * std::sin(beat), up2 = 0.5f * std::sin(beat - 0.9f);
            base = T(a.pos) * rotY(a.yaw) * S(a.size);
            if (a.alive) base = base * rotX(clamp(-a.vel.y * 0.12f, -0.7f, 0.7f) + 0.12f) * rotZ(0.12f * std::sin(ph * 0.31f));
            else { base = base * rotX(a.onGround ? 1.5f : a.deathT * 8.f); up = -0.9f; up2 = -0.7f; }
            base = base * SCm;
            G[SJ_UPPERARM_L] = about(J[SJ_UPPERARM_L], rotZ(up)); G[SJ_FOREARM_L] = G[SJ_UPPERARM_L] * about(J[SJ_FOREARM_L], rotZ(up2));
            G[SJ_UPPERARM_R] = about(J[SJ_UPPERARM_R], rotZ(-up)); G[SJ_FOREARM_R] = G[SJ_UPPERARM_R] * about(J[SJ_FOREARM_R], rotZ(-up2));
            break; }
        case rpg::B_CRAWLER: {
            if (dead > 0) base = base * T(0, 0.35f * SC * dead, 0) * rotZ(3.0f * dead);        // on its back, legs in the air
            base = base * T(0, 0.015f * s * m, 0) * SCm;
            const mat4 trunk = about(vec3(0, J[SJ_HEAD].y, 0), rotX(-0.1f * atk + 0.15f * strike));
            for (auto& g : G) g = trunk;
            // the legs step as two sets: front left with back right, front right with back left
            auto leg = [&](int b, float side, float phase) {
                float sw = 0.3f * std::sin(ph + phase) * m, lift = std::max(0.f, std::cos(ph + phase)) * 0.16f * m + dead * 0.5f;
                G[b] = trunk * about(J[b], rotY(-side * sw) * rotZ(side * lift));
            };
            leg(SJ_UPPERARM_L, 1.f, 0.f); leg(SJ_FOREARM_L, 1.f, PI); leg(SJ_UPPERARM_R, -1.f, PI); leg(SJ_FOREARM_R, -1.f, 0.f);
            break; }
        case rpg::B_SERPENT: {
            base = B * rotZ(dead * 1.6f) * T(0, 0, 0.25f * strike) * SCm * T(0, 0, -0.3f);       // the head leads
            const float amp = d.m[2] * (0.6f + 0.6f * m) / SC, wave = ph + time * 1.2f, k = 7.f;
            for (int i = 0; i < 8; ++i) {
                const int b = CH[i];
                const float t = zh - J[b].z, grow = std::min(1.f, 0.2f + t * 2.5f);
                const float lat = amp * grow * std::sin(wave - t * k), dl = amp * grow * k * std::cos(wave - t * k);
                G[b] = T(lat, 0, 0) * about(J[b], rotY(std::atan(dl)));
            }
            break; }
        case rpg::B_FISH: {
            const float pitch = d.m[2] > 0.5f ? -0.45f + 0.2f * strike : clamp(-a.vel.y * 0.2f, -0.5f, 0.5f);
            base = T(a.pos) * rotY(a.yaw) * rotZ(dead * 1.5f) * rotX(pitch) * SCm;
            const float A = 0.16f * (0.35f + 0.65f * std::min(m, 1.f));
            for (int i = 0; i < 8; ++i) {
                const int b = CH[i];
                const float t = zh - J[b].z, lat = A * t * t * std::sin(ph - 3.f * t);
                const float dl = -A * (2.f * t * std::sin(ph - 3.f * t) - 3.f * t * t * std::cos(ph - 3.f * t));
                G[b] = T(lat, 0, 0) * about(J[b], rotY(std::atan(dl)));
            }
            break; }
        case rpg::B_PLANT: {
            base = B * glm::scale(mat4(1), vec3(1, 1.f - 0.7f * dead, 1)) * SCm;
            const float lean = 0.07f * idle + 0.55f * strike - 0.2f * atk, lean2 = 0.05f * std::sin(time * 1.3f + a.home.z);
            for (int i = 0; i < 8; ++i) { const int b = CH[i]; G[b] = about(vec3(0), rotX(lean * J[b].y) * rotZ(lean2 * J[b].y)); }
            // tendrils at the sides writhe
            const float w = 0.22f * std::sin(time * 1.9f), w2 = 0.25f * std::sin(time * 1.1f + 1.f);
            G[SJ_UPPERARM_L] = about(J[SJ_UPPERARM_L], rotZ(w + 0.3f * strike) * rotY(w2)); G[SJ_FOREARM_L] = about(J[SJ_FOREARM_L], rotZ(-w) * rotY(-w2));
            G[SJ_UPPERARM_R] = about(J[SJ_UPPERARM_R], rotZ(w - 0.3f * strike) * rotY(w2)); G[SJ_FOREARM_R] = about(J[SJ_FOREARM_R], rotZ(-w) * rotY(-w2));
            break; }
        case rpg::B_BLOB: {
            float q = 0.07f * std::sin(time * 2.2f + a.home.x) + 0.1f * m * s + 0.12f * strike, flat = 1.f - 0.6f * dead;
            base = B * glm::scale(mat4(1), vec3(1.f + q, (1.f - q) * flat, 1.f - q * 0.5f)) * SCm;
            break; }
        case rpg::B_SWARM: {
            int n = std::max(3, (int)(d.m[0] * clamp(a.hp / std::max(d.maxHp, 1.f), 0.f, 1.f) + 0.5f));
            if (!a.alive) n = 3;
            const bool flies = d.m[2] > 0.1f;
            for (int i = 0; i < n; ++i) {
                float k = i * 0.618f - std::floor(i * 0.618f);
                float rad = d.m[1] * (0.25f + 0.75f * k), ang = i * 2.4f + (time * (0.9f + 0.25f * (i % 4)) + ph * 0.3f) * ((i & 1) ? 1.f : -1.f) / std::max(rad, 0.2f) * 0.5f;
                float y = flies ? d.m[2] * (0.5f + 0.45f * std::sin(time * 1.9f + i * 1.3f)) + 0.3f : 0.f;
                if (d.swims) y -= d.m[2] * 0.5f + 0.3f;
                if (!a.alive) y *= 1.f - dead;
                base = B * T(std::cos(ang) * rad, y, std::sin(ang) * rad) * rotY(-ang + ((i & 1) ? PI : 0.f)) * rotX(flies ? 0.2f * std::sin(time * 7.f + i) : 0.f) * SCm;
                send();
            }
            return; }
        default: break;
        }
        send();
        return;
    }
    switch (d.body) {
    case rpg::B_BIPED: {
        const bool air = d.flying && a.alive;
        float bob = air ? 0.05f * std::sin(time * 3.f + a.home.x) : std::fabs(std::cos(ph)) * 0.035f * m * (d.height / 1.8f);
        mat4 body = B * T(0, bob, 0);
        if (dead > 0) body = body * fallTurn(a, 1.5f * dead) * T(0, d.radius * 0.6f * dead, 0);
        // Knees and elbows work through the stride and the blow as the heroes' do (walkBend, meleeBlow in GameUtil.h).
        const bool skinned = d.skin >= 0 && !r->painted;
        const WalkBend wb = walkBend(ph, air ? 0.f : m);
        float legSwing = air ? 0.25f + 0.1f * idle : s * (skinned ? 0.64f : 0.75f) * m;
        float armL = wb.arm[0] + 0.05f, armR = wb.arm[1] + 0.12f;
        float lean = air ? 0.25f : 0.06f * m, twist = wb.twist, spreadR = 0.06f, spreadL = -0.06f, weaponA = 1.15f;
        float kneeR = air ? -0.5f : -wb.knee[1], kneeL = air ? -0.5f : -wb.knee[0], elbR = wb.elbow[1], elbL = wb.elbow[0];
        const bool bowDrawn = a.draw > 0 && d.offhand >= 0 && a.shooting;
        float rollR = 0;
        if (blowT >= 0 && !bowDrawn) {
            const BlowKind kind = d.height > 2.3f ? BLOW_SMASH : (a.attackSide > 0 || d.weapon < 0 ? BLOW_CUT : BLOW_SWEEP);
            const Blow b = meleeBlow(blowT, d.attackHit / d.attackTime, kind, armR, elbR, weaponA, spreadR, a.feel.low);
            armR = b.arm; elbR = b.elbow; weaponA = b.weapon; twist = b.twist; lean = b.lean; spreadR = b.spread; rollR = b.roll;
            if (d.weapon < 0) { armL = armR * 0.8f; elbL = elbR; spreadL = -spreadR; }    // claws: both arms rake
            else { armL = mix(armL, b.offArm, b.k); elbL = mix(elbL, 0.3f + b.offElbow, b.k); }
            if (skinned && !air) { kneeR -= b.crouch; kneeL -= b.crouch; legSwing -= 0.36f * b.step; }
        }
        if (bowDrawn) { armL = 1.5f; armR = 1.25f - 0.35f * a.draw; spreadR = -0.35f; twist = 0.25f; }
        if (d.shield && !bowDrawn) { armL = 0.75f; spreadL = -0.3f; }
        const Flinch fl = flinchOf(a);
        lean += fl.lean; twist += fl.twist;
        if (blowT < 0) { armR += 0.35f * fl.arms; spreadR -= 0.7f * fl.arms; }
        armL += 0.35f * fl.arms; spreadL += 0.7f * fl.arms;
        if (dead > 0) {                      // the arms go up as it falls, and lie flung out
            const float up = std::sin(3.14159f * std::min(dead, 1.f));
            armL = 0.25f + 0.9f * up; armR = 0.1f + 0.7f * up; spreadL = 0.75f * dead; spreadR = -0.9f * dead; elbL = 0.35f; elbR = 0.5f; lean = -0.12f * up; twist = 0;
        }
        mat4 torso = body * T(0, d.legLen, 0) * rotX(lean) * rotY(twist);
        if (!skinned) {
            draw(d.torso, torso);
            draw(d.head, torso * T(0, d.neckY - d.legLen, 0) * rotX(-lean * 0.5f + 0.04f * idle + fl.head));
        }
        mat4 aR = torso * T(-d.shoulderX, d.shoulderY - d.legLen, 0) * fwd(armR) * rotZ(spreadR);
        mat4 aL = torso * T(d.shoulderX, d.shoulderY - d.legLen, 0) * fwd(armL) * rotZ(spreadL);
        if (bowDrawn) { elbL = 0; elbR = 1.3f; }
        if (d.shield && !bowDrawn) elbL = 0.7f;
        if (dead > 0) kneeR = kneeL = 0;
        if (!r->bendLimbs) kneeR = kneeL = elbR = elbL = 0;
        if (d.skin >= 0 && !r->painted) {            // a skinned textured model in place of the voxel parts
            SkinPose sp; sp.lean = lean; sp.twist = twist; sp.headPitch = -lean * 0.5f + 0.04f * idle + fl.head; sp.plant = !air && dead <= 0 && r->bendLimbs;
            sp.arm[0] = armL; sp.arm[1] = armR; sp.spread[0] = spreadL; sp.spread[1] = spreadR; sp.elbow[0] = elbL; sp.elbow[1] = elbR;
            sp.knee[0] = kneeL; sp.knee[1] = kneeR; sp.legSwing = legSwing;
            sp.holds[0] = d.offItem >= 0 || bowDrawn; sp.holds[1] = d.weapon >= 0 && !bowDrawn;
            mat4 handM[2], foreM[2]; float foreLen[2];
            poseSkin(d, body, sp, tint, handM, foreM, foreLen);
            if (d.weapon >= 0 && !bowDrawn) draw(d.weapon, handM[1] * rotX(weaponA + elbR) * rotY(rollR));
            if (d.offItem >= 0 && !bowDrawn) draw(d.offItem, foreM[0] * T(0, -foreLen[0] * 0.6f, 0) * S(1.f / d.skinScale) * rotX(elbL) * rotZ(-spreadL) * fwd(-armL) * T(0, 0, 7.f * VOXEL_SIZE));
            if (d.offhand >= 0 && bowDrawn) draw(d.offhand, handM[0] * rotX(elbL) * rotZ(-spreadL) * fwd(-armL) * rotX(-0.1f));
            break;
        }
        const mat4 foreR = r->bendNext(-d.armLen * 0.5f, elbR);
        draw(d.arm, aR);
        const mat4 foreL = r->bendNext(-d.armLen * 0.5f, elbL);
        draw(d.arm, aL);
        aR = aR * foreR; aL = aL * foreL;
        if (d.m[1] > 0.5f) {                                          // a second pair of arms, lower down
            float low = (d.shoulderY - d.legLen) * 0.62f;
            draw(d.arm, torso * T(-d.shoulderX * 0.9f, low, 0) * fwd(armL * 0.7f + 0.3f + 0.6f * strike) * rotZ(0.3f));
            draw(d.arm, torso * T(d.shoulderX * 0.9f, low, 0) * fwd(armR * 0.7f + 0.3f + 0.6f * strike) * rotZ(-0.3f));
        }
        if (d.weapon >= 0 && !bowDrawn) draw(d.weapon, aR * T(0, -d.armLen, 0) * rotX(weaponA + elbR) * rotY(rollR));
        if (d.offItem >= 0 && !bowDrawn) draw(d.offItem, aL * T(0, -d.armLen * 0.62f, 0) * rotX(elbL) * rotZ(-spreadL) * fwd(-armL) * T(2.5f * VOXEL_SIZE, 0, 3.f * VOXEL_SIZE) * rotY(0.6f));
        if (d.offhand >= 0 && bowDrawn) draw(d.offhand, aL * T(0, -d.armLen, 0) * rotX(elbL) * rotZ(-spreadL) * fwd(-armL) * rotX(-0.1f));
        r->bendNext(-d.legLen * 0.5f, kneeR);
        draw(d.leg, body * T(-d.hipX, d.legLen, 0) * fwd(legSwing + (air ? 0.f : 0.3f * -kneeR)));
        r->bendNext(-d.legLen * 0.5f, kneeL);
        draw(d.leg, body * T(d.hipX, d.legLen, 0) * fwd(air ? legSwing * 0.6f : -legSwing + 0.3f * -kneeL));
        if (d.part[0] >= 0) {                                         // wings: beating in the air, folded on the ground
            float open = air ? 0.25f + 0.75f * std::sin(time * 14.f + a.home.x) : 1.15f + 0.05f * idle;
            if (d.height < 0.8f && air) open = 0.2f + 0.8f * std::sin(time * 38.f);
            float wy = d.shoulderY - d.legLen - 0.02f;
            draw(d.part[0], torso * T(0.03f, wy, -d.m[0]) * rotY(open));
            draw(d.part[1], torso * T(-0.03f, wy, -d.m[0]) * rotY(-open));
        }
        if (d.part[2] >= 0) draw(d.part[2], body * T(0, d.legLen + 0.03f, -d.m[0] * 0.8f) * rotY(0.35f * std::sin(ph * 0.5f + time * 1.3f)) * rotX(-0.1f * m));
        break; }
    case rpg::B_QUAD: case rpg::B_BIRD: {
        const bool air = d.flying && a.alive;
        const float PI = 3.14159265f;
        const float bodyY = d.m[0], legZ = d.m[1], legX = d.m[2], legLen = d.m[3];
        float bob = air ? 0.06f * std::sin(time * 2.6f) : std::fabs(std::cos(ph)) * 0.03f * m * bodyY;
        mat4 body = B;
        const float over = dot(a.feel.push, vec3(std::cos(a.yaw), 0, -std::sin(a.yaw))) > 0 ? -1.45f : 1.45f;      // onto the side away from the blow
        if (dead > 0) body = body * rotZ(over * dead) * T(0, d.m[9] * dead, 0);
        float pitch = -0.12f * atk + 0.22f * strike + (air ? -0.1f : 0.f);
        if (d.skin >= 0 && !r->painted) {
            // One skinned model (tools/characters/rig_quad.py): trunk, neck, head, tail and two-part legs, moved by the same
            // numbers as the voxel parts. The bone slots are the two-legged ones: arms = front legs, hand.L = tail.
            const float SC = d.skinScale;
            const vec3* J = r->skinJoints(d.skin);
            const mat4 base = body * T(0, 0.5f * SC + bob, 0) * glm::scale(mat4(1), vec3(SC));
            auto about = [&](const vec3& j, const mat4& turn) { return T(j) * turn * T(-j); };
            const vec3 mid = (J[SJ_PELVIS] + J[SJ_TORSO]) * 0.5f;
            mat4 G[SJ_COUNT], L[SJ_COUNT];
            // Each leg in the trunk's own frame first (quadLeg in GameUtil.h): the upper leg swings at the hip or shoulder
            // and the lower leg folds at the knee or hock. How far each foot rises tells how the trunk must sink and tip
            // for the feet that carry it to stay on the ground.
            const bool four = d.m[8] > 2.5f;                       // else a two-legged runner: these are its small arms or wings
            const float gm = air ? 0.f : m, lag = quadFrontLag(gm), crouch = air ? 0.f : atk * (1.f - strike);
            float rise[2] = { 1e9f, 1e9f };                        // front pair, hind pair: the foot that rises least carries
            auto leg = [&](int up, int low, float q, bool front) {
                QuadLeg g = quadLeg(q, gm, front);
                if (air) { g.hip = front ? 0.7f : -0.6f; g.knee = 0.5f; }
                else if (front) { g.hip = (four ? g.hip : g.hip * 0.25f) + (0.55f * strike - 0.12f * crouch) * (four ? 1.f : 0.25f); g.knee = g.knee * (1.f - strike) + 0.3f * crouch; }
                else { g.hip += 0.28f * crouch - 0.3f * strike; g.knee = g.knee * (1.f - 0.6f * strike) + 0.55f * crouch; }
                L[up] = about(J[up], fwd(g.hip));
                L[low] = L[up] * about(J[low], front ? rotX(g.knee) : fwd(g.knee));      // the fore knee folds back, the hock forward
                if (front && !four) return;
                const vec3 foot = vec3(L[low] * vec4(J[low].x, -0.5f, J[low].z, 1.f));
                rise[front ? 0 : 1] = std::min(rise[front ? 0 : 1], foot.y + 0.5f);
            };
            const float qR = ph, qL = ph + PI;                     // the hind legs; each fore leg follows the hind leg of its side
            leg(SJ_UPPERARM_L, SJ_FOREARM_L, qL - lag, true);
            leg(SJ_UPPERARM_R, SJ_FOREARM_R, qR - lag, true);
            leg(SJ_THIGH_L, SJ_SHIN_L, qL, false);
            leg(SJ_THIGH_R, SJ_SHIN_R, qR, false);
            float sink = 0, tip = 0;
            if (!air && dead <= 0 && r->bendLimbs) {
                if (!four) rise[0] = rise[1];
                const float span = std::max(J[SJ_UPPERARM_L].z - J[SJ_THIGH_L].z, 0.1f);
                sink = 0.5f * (rise[0] + rise[1]); tip = four ? clamp((rise[0] - rise[1]) / span, -0.2f, 0.2f) : 0.f;
            }
            // the hips roll and sway a little with the hind legs
            const float sway = air ? 0.f : 0.05f * gm * std::sin(ph), roll = air ? 0.f : 0.04f * gm * std::cos(ph);
            G[SJ_PELVIS] = T(0, -sink, 0) * about(vec3(0, mid.y, mid.z), rotX(pitch + tip) * rotY(sway) * rotZ(roll));
            for (int i = 0; i < SJ_COUNT; ++i) G[i] = G[SJ_PELVIS];
            for (int b : { SJ_UPPERARM_L, SJ_FOREARM_L, SJ_UPPERARM_R, SJ_FOREARM_R, SJ_THIGH_L, SJ_SHIN_L, SJ_THIGH_R, SJ_SHIN_R }) G[b] = G[SJ_PELVIS] * L[b];
            const float nod = -0.35f * atk + 0.55f * strike + 0.05f * idle - 0.08f * s * m;
            G[SJ_TORSO] = G[SJ_PELVIS] * about(J[SJ_TORSO], rotX(nod * 0.6f));
            G[SJ_HEAD] = G[SJ_TORSO] * about(J[SJ_HEAD], rotX(nod * 0.4f));
            G[SJ_HAND_L] = G[SJ_PELVIS] * about(J[SJ_HAND_L], rotY(0.3f * std::sin(time * 2.3f + ph * 0.5f)) * rotX(0.15f * m));
            G[SJ_FINGERS_L] = G[SJ_HAND_L];
            mat4 bones[SJ_COUNT];
            for (int i = 0; i < SJ_COUNT; ++i) bones[i] = base * G[i];
            r->drawSkinned(d.skin, bones, tint);
            break;
        }
        mat4 trunk = body * T(0, bodyY + bob, 0) * rotX(pitch);
        draw(d.part[0], trunk);
        float hipDrop = legLen - (bodyY + bob);                       // legs hang from the trunk
        {   // the legs of voxel parts bend at mid length by the same numbers as the models' (quadLeg)
            const float gm = air ? 0.f : m, lag = quadFrontLag(gm);
            auto vleg = [&](float x, float z, float q, bool front, float airHip, float reach) {
                QuadLeg g = quadLeg(q, gm, front);
                if (air) { g.hip = airHip; g.knee = 0.5f; } else g.hip = g.hip * 1.24f + reach;
                r->bendNext(-legLen * 0.5f, front ? -g.knee : g.knee);
                draw(d.part[2], trunk * T(x, hipDrop, z) * fwd(g.hip));
            };
            if (d.m[8] > 2.5f) {
                vleg(legX, legZ, ph + PI - lag, true, 0.7f, 0.5f * strike); vleg(-legX, legZ, ph - lag, true, 0.7f, 0.5f * strike);
                vleg(legX, -legZ, ph + PI, false, -0.6f, 0); vleg(-legX, -legZ, ph, false, -0.6f, 0);
            } else { vleg(legX, 0, ph, false, 0.5f, 0); vleg(-legX, 0, ph + PI, false, 0.5f, 0); }
        }
        mat4 neck = trunk * T(0, d.m[4], d.m[5]) * rotX(-0.35f * atk + 0.55f * strike + 0.05f * idle - 0.08f * s * m);
        draw(d.part[1], neck);
        draw(d.part[3], trunk * T(0, d.m[7], d.m[6]) * rotY(0.3f * std::sin(time * 2.3f + ph * 0.5f)) * rotX(0.15f * m));
        if (d.part[4] >= 0) {
            float up = air ? 0.1f + 0.75f * std::sin(time * 7.5f + a.home.x) : 0.f;
            mat4 fold = air ? mat4(1) : rotY(1.3f) * rotZ(0.25f);
            mat4 foldR = air ? mat4(1) : rotY(-1.3f) * rotZ(-0.25f);
            draw(d.part[4], trunk * T(d.m[9] * 0.8f, d.m[9] * 1.1f, legZ * 0.4f) * rotZ(up) * fold);
            draw(d.part[5], trunk * T(-d.m[9] * 0.8f, d.m[9] * 1.1f, legZ * 0.4f) * rotZ(-up) * foldR);
        }
        if (d.torso >= 0) {                                           // the centaur's upper half
            const bool bowDrawn = a.draw > 0 && a.shooting;
            mat4 torso = trunk * T(0, d.m[9] * 0.55f, d.m[5] * 0.8f) * rotX(0.25f * strike);
            draw(d.torso, torso);
            draw(d.head, torso * T(0, d.neckY, 0));
            float armR = bowDrawn ? 1.25f - 0.35f * a.draw : 0.2f + 2.2f * atk - 1.3f * strike, armL = bowDrawn ? 1.5f : 0.1f;
            mat4 aR = torso * T(-d.shoulderX, d.shoulderY, 0) * fwd(armR) * rotZ(bowDrawn ? -0.35f : 0.06f);
            mat4 aL = torso * T(d.shoulderX, d.shoulderY, 0) * fwd(armL) * rotZ(-0.06f);
            draw(d.arm, aR); draw(d.arm, aL);
            if (bowDrawn) draw(d.offhand, aL * T(0, -d.armLen, 0) * rotZ(0.06f) * fwd(-armL) * rotX(-0.1f));
            else draw(d.weapon, aR * T(0, -d.armLen, 0) * rotX(1.15f));
        }
        break; }
    case rpg::B_WINGED: {
        float beat = a.alive ? ph * d.m[5] / 19.f : 0.f;
        float up = 0.15f + 0.85f * std::sin(beat), up2 = 0.7f * std::sin(beat - 0.9f);
        mat4 body = T(a.pos) * rotY(a.yaw) * S(a.size);
        if (a.alive) body = body * rotX(clamp(-a.vel.y * 0.12f, -0.7f, 0.7f) + 0.12f) * rotZ(0.12f * std::sin(ph * 0.31f));
        else { body = body * rotX(a.onGround ? 1.5f : a.deathT * 8.f); up = -1.1f; up2 = -0.9f; }
        draw(d.torso, body);
        draw(d.head, body * T(0, d.m[3], d.m[4]) * rotX(-0.15f));
        mat4 wl = body * T(d.m[0], d.m[1], 0) * rotZ(up);
        draw(d.wing[0], wl); draw(d.wing[1], wl * T(d.m[2], 0, 0) * rotZ(up2));
        mat4 wr = body * T(-d.m[0], d.m[1], 0) * rotZ(-up);
        draw(d.wing[2], wr); draw(d.wing[3], wr * T(-d.m[2], 0, 0) * rotZ(-up2));
        break; }
    case rpg::B_CRAWLER: {
        const float high = d.m[0] - d.m[4] / 0.55f * 0.3f;
        mat4 body = B;
        if (dead > 0) body = body * T(0, d.m[4] * 2.f * dead, 0) * rotZ(3.0f * dead);       // on its back, legs in the air
        mat4 trunk = body * T(0, d.m[0] + 0.015f * s * m, 0) * rotX(-0.1f * atk + 0.15f * strike);
        draw(d.part[0], trunk);
        draw(d.part[1], trunk * T(0, -d.m[4] * 0.25f, d.m[5]) * rotX(-0.25f * atk + 0.3f * strike));
        int pairs = (int)d.m[1];
        for (int i = 0; i < pairs; ++i) {
            float z = d.m[3] - i * d.m[2];
            float fan = pairs > 1 ? (0.5f - (float)i / (pairs - 1)) * (d.m[7] > 0.5f ? 1.5f : 0.9f) : 0.f;
            float swing = 0.32f * std::sin(ph + i * 3.14159f) * m, lift = std::max(0.f, std::cos(ph + i * 3.14159f)) * 0.18f * m;
            float curl = dead * 0.9f;
            draw(d.part[2], body * T(d.m[4], high, z) * rotY(-fan - swing) * rotZ(lift + curl));
            draw(d.part[2], body * T(-d.m[4], high, z) * rotY(3.14159f + fan - swing) * rotZ(std::max(0.f, -std::cos(ph + i * 3.14159f)) * 0.18f * m + curl));
        }
        if (d.part[3] >= 0) draw(d.part[3], trunk * T(0, 0, d.m[6]) * rotX(0.12f * idle + 0.9f * strike - 0.3f * atk));
        break; }
    case rpg::B_SERPENT: {
        const int n = (int)d.m[1], raise = a.alive ? (int)d.m[3] : 0;
        const float sp = d.m[0], amp = d.m[2] * (0.6f + 0.6f * m), wave = ph + time * 1.2f;
        const vec3 f = yawDir(a.yaw), side = cross(f, vec3(0, 1, 0));
        float lunge = 0.25f * strike;
        for (int i = 0; i < n; ++i) {
            if (i < raise) {            // the reared neck: a column leaning forward at the top
                float h = (raise - i - 0.5f) * sp * 0.92f, fw = 0.06f * (raise - i) / (float)raise + lunge * (raise - i) / (float)raise;
                draw(d.part[0], B * T(0, h, fw + raise * sp * 0.15f) * rotX(-1.35f));
                continue;
            }
            float back = (i - raise) * sp, lat = amp * std::sin(wave - i * 0.75f), dl = amp * std::cos(wave - i * 0.75f) * 0.75f / sp;
            vec3 p = vec3(a.pos.x, y0, a.pos.z) - f * (back - raise * sp * 0.15f) - side * lat;
            draw(d.part[0], T(p) * rotY(a.yaw + std::atan(dl) * 0.8f) * rotZ(dead * 1.6f) * S(1.f - 0.5f * std::max(0.f, (i - n * 0.6f) / (n * 0.4f))));
        }
        if (raise > 0) draw(d.part[1], B * T(0, raise * sp * 0.92f, raise * sp * 0.15f + 0.06f + lunge) * rotX(0.25f + 0.5f * strike));
        else draw(d.part[1], T(vec3(a.pos.x, y0, a.pos.z) + f * (sp * 0.6f + lunge) - side * amp * std::sin(wave + 0.6f)) * rotY(a.yaw) * rotZ(dead * 1.6f) * rotX(-0.3f * atk));
        break; }
    case rpg::B_BLOB: {
        float q = 0.07f * std::sin(time * 2.2f + a.home.x) + 0.1f * m * s, flat = 1.f - 0.6f * dead;
        draw(d.part[0], B * scale(mat4(1), vec3(1.f + q, (1.f - q) * flat, 1.f - q * 0.5f)));
        if (blowT >= 0) draw(d.part[1], B * T(0, d.m[0] * 0.25f, d.m[0] * 0.55f) * rotX(1.2f * strike + 0.2f) * scale(mat4(1), vec3(1, 0.3f + 0.9f * std::max(atk, strike), 1)));
        break; }
    case rpg::B_PLANT: {
        mat4 body = B * scale(mat4(1), vec3(1, 1.f - 0.7f * dead, 1));
        draw(d.part[0], body);
        if (d.m[0] > 0.6f) draw(d.part[1], body * rotX(0.06f * idle + 0.5f * strike - 0.2f * atk) * T(0, d.m[0], 0) * rotX(0.5f * strike));
        else for (int i = 0; i < 4; ++i) {
            float w = std::sin(time * 1.9f + i * 1.7f);
            draw(d.part[1], body * rotY(i * 1.5708f + 0.4f * std::sin(time * 0.6f + i)) * T(0, d.m[0], 0.12f) * rotX(-0.5f - 0.35f * w - (i == 0 ? 0.9f * strike : 0.f)));
        }
        break; }
    case rpg::B_SWARM: {
        int n = std::max(3, (int)(d.m[0] * clamp(a.hp / std::max(d.maxHp, 1.f), 0.f, 1.f) + 0.5f));
        if (!a.alive) n = 3;
        const bool flies = d.m[2] > 0.1f;
        for (int i = 0; i < n; ++i) {
            float k = i * 0.618f - std::floor(i * 0.618f);
            float rad = d.m[1] * (0.25f + 0.75f * k), ang = i * 2.4f + (time * (0.9f + 0.25f * (i % 4)) + ph * 0.3f) * ((i & 1) ? 1.f : -1.f) / std::max(rad, 0.2f) * 0.5f;
            float y = flies ? d.m[2] * (0.5f + 0.45f * std::sin(time * 1.9f + i * 1.3f)) + 0.3f : 0.f;
            if (d.swims) y -= d.m[2] * 0.5f + 0.3f;
            if (!a.alive) y *= 1.f - dead;
            draw(d.part[0], B * T(std::cos(ang) * rad, y, std::sin(ang) * rad) * rotY(-ang + ((i & 1) ? 3.14159f : 0.f)) * rotX(flies ? 0.2f * std::sin(time * 7.f + i) : 0.f));
        }
        break; }
    case rpg::B_FISH: {
        float wag = 0.4f * std::sin(ph) * (0.35f + 0.65f * std::min(m, 1.f));
        mat4 body = T(a.pos) * rotY(a.yaw) * rotZ(dead * 1.5f);
        if (d.m[2] > 0.5f) {            // merfolk: swims half upright
            mat4 low = body * rotX(-0.95f) * T(0, 0, -d.m[1] * 0.6f);
            draw(d.part[0], low * rotY(wag * 0.4f));
            draw(d.part[1], low * rotY(wag));
            mat4 torso = low * T(0, 0, d.m[1]) * rotX(0.95f - 0.15f + 0.2f * strike) * T(0, -0.06f, 0);
            draw(d.torso, torso);
            draw(d.head, torso * T(0, d.neckY, 0));
            float armR = 0.3f + 2.0f * atk - 1.2f * strike;
            mat4 aR = torso * T(-d.shoulderX, d.shoulderY, 0) * fwd(armR) * rotZ(0.08f);
            draw(d.arm, aR); draw(d.arm, torso * T(d.shoulderX, d.shoulderY, 0) * fwd(0.4f + 0.2f * idle) * rotZ(-0.08f));
            draw(d.weapon, aR * T(0, -d.armLen, 0) * rotX(1.2f));
        } else {
            mat4 bm = body * rotX(clamp(-a.vel.y * 0.2f, -0.5f, 0.5f)) * rotY(-wag * 0.25f) * T(0, 0, -d.m[1] * 0.5f);
            draw(d.part[0], bm);
            draw(d.part[1], bm * rotY(wag));
        }
        break; }
    case rpg::B_ORB: {
        float pulse = 1.f + 0.15f * std::sin(time * 5.f + a.home.x) - 0.8f * dead;
        draw(d.part[0], T(a.pos) * rotY(time * 2.f) * rotX(time * 1.3f) * S(pulse));
        if (a.alive && particles.size() < 3900 && std::fmod(time * 9.f + a.home.z, 1.f) < 0.2f && distance(a.pos, camPos) < 30.f)
            particles.push_back({ a.pos + vec3(std::sin(time * 13.f), std::cos(time * 9.f), std::sin(time * 7.f)) * 0.12f, vec3(0, -0.2f, 0), vec3(0.55f, 0.85f, 1.0f), 0.5f, 0.5f, 0.02f, 4.f, 0.f });
        break; }
    default: break;
    }
}
