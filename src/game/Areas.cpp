// Biomes and encounter areas, game side. The land is divided into biomes by its terrain (plains, forest,
// mountains, swamp) and holds encounter areas: the dungeon, the castle, the towers, the caves and the mines.
// Who lives where is rolled on the rule book's encounter tables: a lair in the open country on the table of its
// biome, a room or a guard post on the table of its area (and, above ground, now and then on that of the country
// around it). Every area has a name by the rules' name table, shown across the screen as the hero enters.
#include "game/Game.h"
#include "game/GameUtil.h"
#include "game/Travel.h"
#include "world/SitePlan.h"
#include "core/Noise.h"
#include <cstdio>
#include <cstring>

using namespace glm;
using namespace gameutil;

namespace {
bool wetAt(const VoxelWorld& w, vec3 p) { ivec3 v = ivec3(floor(p * VOXELS_PER_METER)); return matWater(w.get(v.x, v.y, v.z)); }
bool logAreas(const Options& opt) { static const bool e = getenv("VX_AREAS") != nullptr; return e || opt.bot; }
}

void Game::initAreas() {
    areasReady = true;
    spotArea.assign(info->encounters.size(), -1);
    std::vector<int> siteArea(info->sites.size(), -1);
    castleArea = minesArea = -1;
    for (size_t i = 0; i < info->areas.size(); ++i) {
        const AreaInfo& a = info->areas[i];
        if (a.site >= 0 && a.site < (int)siteArea.size()) siteArea[(size_t)a.site] = (int)i;
        if (a.kind == AR_CASTLE) castleArea = (int)i;
        if (a.kind == AR_MINES) minesArea = (int)i;
    }
    for (const RoomInfo& r : info->rooms) for (int sp : { r.spot, r.spot2 })
        if (sp >= 0 && sp < (int)spotArea.size() && r.site < siteArea.size()) spotArea[(size_t)sp] = siteArea[r.site];
    for (size_t i = 0; i < spotArea.size(); ++i) {
        if (spotArea[i] >= 0) continue;
        const EncounterSpot& es = info->encounters[i];
        if (es.site == ES_CASTLE) { spotArea[i] = castleArea; continue; }
        if (es.site == ES_CITY) { spotArea[i] = minesAt(es.pos); continue; }
        if (es.site != ES_DUNGEON && es.site != ES_CAVE && es.site != ES_TOWER) continue;
        const int kind = es.site == ES_DUNGEON ? AR_DUNGEON : (es.site == ES_CAVE ? AR_CAVES : AR_TOWER);
        float best = 1e30f;                                       // a place outside the rolled rooms: the nearest area of its kind
        for (size_t k = 0; k < info->areas.size(); ++k) {
            if (info->areas[k].kind != kind) continue;
            float d = distance(vec2(es.pos.x, es.pos.z), vec2(info->areas[k].pos.x, info->areas[k].pos.z));
            if (d < best) { best = d; spotArea[i] = (int)k; }
        }
    }
}

// The mines a place under the ground belongs to: those whose gate is nearest (the land may hold more than one).
int Game::minesAt(vec3 p) const {
    int best = minesArea; float bd = 1e30f;
    for (size_t k = 0; k < info->areas.size(); ++k) {
        if (info->areas[k].kind != AR_MINES) continue;
        float d = distance(vec2(p.x, p.z), vec2(info->areas[k].pos.x, info->areas[k].pos.z));
        if (d < bd) { bd = d; best = (int)k; }
    }
    return best;
}

int Game::biomeAt(vec3 p) const { int b = info->biomeCellAt(p.x, p.z); return b < 0 ? -1 : (b & 7); }

// The tables a place draws on: its own, and (or -1) that of the country around it.
void Game::spotTables(int spot, int& own, int& around) const {
    own = around = -1;
    if (spot < 0 || spot >= (int)info->encounters.size()) return;
    const EncounterSpot& es = info->encounters[(size_t)spot];
    if (es.site == ES_LAND) {
        const int b = info->biomeCellAt(es.pos.x, es.pos.z);
        if (b <= 0 || (b & 7) == BI_NONE) return;
        own = rpg::biomeTerrain(b & 7);
        if (b & BI_WATERSIDE) around = rpg::TE_RIVER;
        return;
    }
    const int ai = spot < (int)spotArea.size() ? spotArea[(size_t)spot] : -1;
    if (ai < 0) return;
    const AreaInfo& a = info->areas[(size_t)ai];
    own = rpg::TE_COUNT + std::min<int>(a.table, rpg::SI_COUNT - 1);
    // above ground the country around a castle or a tower has its say: a tower in a swamp draws swamp things
    const bool above = a.kind == AR_CASTLE || (a.kind == AR_TOWER && es.pos.y > a.pos.y - 1.5f) || (a.kind == AR_DUNGEON && !(es.flags & ES_ROOM));
    if (above && a.biome != BI_NONE) around = rpg::biomeTerrain(a.biome);
}

// Who lives at a place, rolled on its tables: a few rolls are made and the creature that suits the place and its
// depth best is kept. The same hash gives the same answer. -1: the tables hold nobody who fits.
int Game::rollResident(int own, int around, int tier, uint32_t h, int& count, const std::function<bool(const rpg::Creature&)>& fits) const {
    count = 0;
    if (own < 0) return -1;
    rpg::Rng r; r.s = (h * 0x9E3779B1u) | 1u; r.next(); r.next();
    const int want = tier > 0 ? rpg::tierLevel(tier) : 0;
    int best = -1, bestScore = 1 << 20;
    for (int k = 0; k < 14; ++k) {
        const int table = around >= 0 && r.die(6) <= 2 ? around : own;
        rpg::Band b[2]; int n = 0, roll = 0;
        if (!rpg::rollResidents(table, r, b, n, roll)) continue;
        for (int i = 0; i < n; ++i) {
            const rpg::Creature& c = rpg::creature(b[i].creature);
            if (tier > 0 && (c.traits & rpg::TR_PEACEFUL)) continue;                       // harvesters and horses of the country tables do not garrison a stronghold
            if (fits && !fits(c)) continue;
            const int score = want > 0 ? std::abs((int)c.foe.level - want) * 4 + k / 4 : k;       // tier 0: the first roll that fits stands
            if (score < bestScore) { bestScore = score; best = b[i].creature; count = b[i].count; }
        }
        if (want == 0 && best >= 0) break;
    }
    return best;
}

// A lair of the open country as it is found: what its band is doing and how it takes to the hero, by the rules.
void Game::dressLairActor(Actor& a, int spot) {
    rpg::Rng r; r.s = noise::hash3i(spot, (int)opt.seed, 31, 0x1A17u) | 1u; r.next();
    const rpg::Creature* c = rpg::creatureOf(a.kind);
    const int activity = rpg::rollActivity(r);
    const int attitude = rpg::rollAttitude(r, sheet().mod(rpg::CHA), c && c->foe.undead);
    static const float notice[6] = { 1.3f, 0.6f, 0.8f, 0.7f, 1.4f, 0.25f };
    a.friendly = attitude != rpg::AT_HOSTILE;
    a.provoked = !a.friendly;
    a.wary = attitude == rpg::AT_SUSPICIOUS;
    a.notice = notice[activity];
    a.noTreasure = r.die(2) == 2;
}

void Game::showTitle(const std::string& title, const std::string& sub) {
    titleText = title; titleSub = sub; titleT = 5.5f;
    if (messageT < 100.f) { message.clear(); messageT = 0; }      // the name stands alone on the screen
    if (logAreas(opt)) printf("[area] %s  -  %s\n", title.c_str(), sub.c_str());
}

void Game::updateAreas(float dt) {
    titleT = std::max(0.f, titleT - dt);
    if (!areasReady) initAreas();
    if (overrideCam || flyMode || info->areas.empty()) return;
    const vec3 p = player.pos;
    areaTickT -= dt;
    const bool tick = areaTickT <= 0;
    if (tick) areaTickT = 0.25f;

    // ---- the castle and the mines: when the hero enters, and when they leave ----
    if (tick) {
        int in = areaNow;
        const int nearSite = heroTier & 7;
        if (castleArea >= 0) {
            const AreaInfo& a = info->areas[(size_t)castleArea];
            const float d = std::max(std::fabs(p.x - a.pos.x), std::fabs(p.z - a.pos.z));
            if ((d < a.radius - 17.5f && p.y > a.pos.y - 3.f) || (nearSite == ES_CASTLE && d < a.radius - 5.f)) in = castleArea;       // on the castle's platform, or at its bridge among its guards
            else if (in == castleArea && d > a.radius - 4.f) in = -1;
        }
        if (minesArea >= 0) {
            if (nearSite == ES_CITY) { in = minesAt(p); areaOutT = 0; }
            else if (in >= 0 && info->areas[(size_t)in].kind == AR_MINES && (areaOutT += 0.25f) > 2.f && !world->raycast(p + vec3(0, 1.6f, 0), UP, 90.f, true).hit) in = -1;
        }
        if (in != areaNow) {
            if (areaNow >= 0 && logAreas(opt)) printf("[area] left %s\n", info->areas[(size_t)areaNow].name);
            areaNow = in; areaCrawlT = 0; areaRound = 0;
            if (in >= 0) {
                const AreaInfo& a = info->areas[(size_t)in];
                char b[96];
                if (a.pad > 0) snprintf(b, sizeof(b), "%s  -  %s, %s", a.kind == AR_MINES ? "DWARVEN MINES" : worldgen::areaKindName(a.kind), worldgen::sizeName(a.pad - 1), rpg::dangerName(a.danger));     // its size die (the castle and the mines)
                else snprintf(b, sizeof(b), "%s  -  %s", a.kind == AR_MINES ? "DWARVEN MINES" : worldgen::areaKindName(a.kind), rpg::dangerName(a.danger));
                showTitle(a.name, b);
            }
            biomeShown = -1;
        }
    }

    // ---- the biome the hero walks into ----
    const bool abroad = areaNow < 0 && siteNow < 0 && (heroTier & 7) == 0 && !inTown(p, 6.f);
    if (!abroad) { biomeShown = -1; biomeSeen = -1; }
    else if (tick && player.alive) {
        const int b = biomeAt(p);
        if (b > BI_NONE && b != biomeShown) {
            if (b != biomeSeen) { biomeSeen = b; biomeT = 0; }
            else if ((biomeT += 0.25f) >= 1.5f && !world->raycast(p + vec3(0, 1.6f, 0), UP, 70.f, true).hit) {      // not while under a roof on the way out of a site
                const bool first = biomeShown < 0 && time < 3.f && !opt.hasSpawn;       // not for the land the game opens on
                biomeShown = b;
                static const char* kThe[BI_COUNT] = { "", "THE PLAINS", "THE FOREST", "THE MOUNTAINS", "THE SWAMP" };
                const int hx = info->hexAt(p.x, p.z);
                char sub[64]; snprintf(sub, sizeof(sub), "%s COUNTRY", rpg::dangerName(hx >= 0 ? hexDanger(info->hexes[(size_t)hx]) : 0));
                if (!first) showTitle(kThe[b], sub);
            }
        }
    }

    // ---- wandering monsters in the castle and the mines: counted in crawling rounds, as in a rolled site ----
    if (areaNow < 0 || siteNow >= 0 || !player.alive || !opt.enemies) return;
    for (auto& e : enemies) if (e.alive && e.aware && !e.friendly && distance(e.pos, p) < 32.f) return;
    static const bool force = getenv("VX_SITE_TEST") != nullptr;
    const bool log = logAreas(opt) || getenv("VX_SITES");
    areaCrawlT += dt;
    if (areaCrawlT < (force ? 6.f : rpg::kCrawlRound)) return;
    areaCrawlT = 0;
    const AreaInfo& ar = info->areas[(size_t)areaNow];
    if (++areaRound < (force ? 1 : rpg::crawlRounds(ar.danger))) return;
    areaRound = 0;
    ++crawlChecks;
    const bool met = force || rpg::encounterCheck(dice);
    if (log) printf("[area] round check in %s (%s): %s\n", ar.name, rpg::dangerName(ar.danger), met ? "a 1" : "nothing");
    if (!met) return;
    size_t live = 0;
    for (auto& e : enemies) if (e.alive && e.spot <= kWildSpot) ++live;
    if (live >= 10) return;
    rpg::Encounter enc;
    const bool country = ar.kind == AR_CASTLE && ar.biome != BI_NONE && dice.die(6) <= 2;       // in at the gate from the land outside
    if (!(country ? rpg::rollEncounter(rpg::biomeTerrain(ar.biome), dice, sheet().mod(rpg::CHA), enc) : rpg::rollSiteEncounter(ar.table, dice, sheet().mod(rpg::CHA), enc))) return;
    // they come from another place of the area, by preference one out of sight
    int from = -1; float best = 1e9f;
    for (size_t i = 0; i < info->encounters.size(); ++i) {
        if (spotArea[i] != areaNow) continue;
        const EncounterSpot& es = info->encounters[i];
        if (es.flags & ES_AIR) continue;
        float d = distance(p, es.pos) + std::fabs(p.y - es.pos.y) * 2.f;
        if (d < 9.f || d > 60.f) continue;
        const vec3 eye = p + vec3(0, 1.5f, 0);
        if (!world->raycast(eye, normalize(es.pos + vec3(0, 1.f, 0) - eye), distance(p, es.pos), true).hit) d += 25.f;
        if (d < best) { best = d; from = (int)i; }
    }
    if (from < 0) { if (log) printf("[area] no place for them to come from\n"); return; }
    const vec3 at = info->encounters[(size_t)from].pos;
    const int band = kWildSpot - (wildSerial++ % 100000);
    std::string what; int made = 0, n = 0;
    for (int bi = 0; bi < enc.bands; ++bi) {
        const int kind = rpg::actorKind(enc.band[bi].creature);
        const ActorDef& d0 = defs[kind];
        if (d0.swims) continue;
        const int count = std::min(enc.band[bi].count, 5); int here = 0;
        for (int i = 0; i < count && live < 12; ++i, ++n) {
            for (int tries = 0; tries < 6; ++tries) {
                float ang = (n + tries * 0.37f) * 2.4f + at.x, rad = n == 0 && tries == 0 ? 0.f : (0.6f + d0.radius * 2.f) * std::sqrt((float)(n + tries));
                vec3 q = at + vec3(std::cos(ang) * rad, 0, std::sin(ang) * rad);
                float g;
                if (!groundHeight(*world, q + vec3(0, 0.8f, 0), d0.radius, 0.6f, 3.f, g)) continue;
                q.y = g;
                if (bodyBlocked(*world, q, d0.radius, d0.height) || wetAt(*world, q + vec3(0, 0.4f, 0))) continue;
                if (d0.flying) q.y += 1.6f;
                Actor& a = spawnCreature(kind, q, band);
                a.friendly = enc.attitude != rpg::AT_HOSTILE; a.provoked = !a.friendly; a.wary = enc.attitude == rpg::AT_SUSPICIOUS;
                a.noTreasure = !enc.treasure;
                a.aware = !a.friendly;
                a.notice = 1.5f;
                ++here; ++made; ++live;
                break;
            }
        }
        if (here > 0) { char b2[64]; snprintf(b2, sizeof(b2), "%s%d %s", what.empty() ? "" : " AND ", here, rpg::creature(enc.band[bi].creature).name); what += b2; }
    }
    if (!made) return;
    ++crawlMet;
    char buf[200];
    snprintf(buf, sizeof(buf), "WANDERING: %s, %s", what.c_str(), rpg::attitudeName(enc.attitude));
    message = buf; messageT = 3.f;
    if (log || getenv("VX_CREATURES")) printf("[area] wandering monsters (d100 %d, %s table) in %s: %s%s\n", enc.roll, country ? "country" : "area", ar.name, buf, enc.treasure ? "" : ", no treasure");
}

// The name of the place the hero has just entered, large across the upper part of the screen.
void Game::drawTitle(int fbW, int fbH, float s) {
    if (titleT <= 0 || titleText.empty()) return;
    const float age = 5.5f - titleT;
    const float a = clamp(std::min(age / 0.5f, titleT / 1.2f), 0.f, 1.f);
    float ts = s * 5.f;
    const float w1 = Renderer::textWidth(titleText, 1.f);
    if (w1 * ts > fbW * 0.86f) ts = fbW * 0.86f / w1;
    const float cx = fbW * 0.5f, y = fbH * 0.15f;
    const float w = Renderer::textWidth(titleText, ts);
    for (vec2 o : { vec2(0.09f, 0.09f), vec2(-0.05f, 0.09f) }) r->hudText(cx - w / 2 + o.x * ts, y + o.y * ts, ts, titleText, vec4(0, 0, 0, 0.75f * a));
    r->hudText(cx - w / 2, y, ts, titleText, vec4(1.f, 0.9f, 0.62f, a));
    if (!titleSub.empty()) {
        const float ss = std::max(s * 1.8f, ts * 0.44f);
        const float sw = Renderer::textWidth(titleSub, ss);
        r->hudText(cx - sw / 2 + 0.08f * ss, y + ts * 9.6f + 0.08f * ss, ss, titleSub, vec4(0, 0, 0, 0.7f * a));
        r->hudText(cx - sw / 2, y + ts * 9.6f, ss, titleSub, vec4(0.92f, 0.86f, 0.74f, 0.95f * a));
    }
}
