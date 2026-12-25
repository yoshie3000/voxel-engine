// Travel over the open land, game side: the clock that runs while the hero is abroad, the checks for random
// encounters hex by hex, putting what was rolled into the world, and the peace of the walled town.
// The rules themselves (how often, the tables, distance, activity, reaction) are in Travel.cpp.
#include "audio/Audio.h"
#include "game/Game.h"
#include <cstring>
#include "game/GameUtil.h"
#include "game/Travel.h"
#include "world/SitePlan.h"
#include "world/Overland.h"
#include <cstdio>

using namespace glm;
using namespace gameutil;

namespace {
bool wet(const VoxelWorld& w, vec3 p) { ivec3 v = ivec3(floor(p * VOXELS_PER_METER)); return matWater(w.get(v.x, v.y, v.z)); }
}

// Safe ground: the town the hero starts in, and every lawful or neutral settlement that still stands. A chaotic
// settlement is no refuge: the rules treat it as risky country for random encounters.
bool Game::inTown(vec3 p, float margin) const {
    if (info->townHalf > 0 && std::max(std::fabs(p.x - info->town.x), std::fabs(p.z - info->town.z)) < info->townHalf + margin) return true;
    const int s = settlementAt(p, margin);
    return s >= 0 && info->settlements[(size_t)s].alignment != worldgen::AL_CHAOTIC;
}
int Game::settlementAt(vec3 p, float margin) const {
    const int s = info->settlementAt(p.x, p.z, margin);
    return s >= 0 && !info->settlements[(size_t)s].ruined ? s : -1;
}

// Names on arriving: a settlement's name with its kind and alignment, a point of interest with what has become
// of it. A development that hides a treasure gives it up to whoever walks to the spot.
void Game::updateOverland(float dt) {
    if (overrideCam || flyMode || !player.alive) return;
    if ((overlandT -= dt) > 0) return;
    overlandT = 0.25f;
    const vec3 p = player.pos;
    const bool log = opt.bot || getenv("VX_TRAVEL");
    const int s = info->settlementAt(p.x, p.z, 1.f);
    if (s != settleNow) {
        settleNow = s;
        if (s >= 0 && time > 2.f) {
            const SettlementInfo& st = info->settlements[(size_t)s];
            char sub[96];
            if (st.ruined) snprintf(sub, sizeof(sub), "AN ABANDONED %s", worldgen::settleTypeName(st.type));
            else snprintf(sub, sizeof(sub), "%s %s  -  %s", worldgen::alignmentName(st.alignment), worldgen::settleTypeName(st.type), st.alignment == worldgen::AL_CHAOTIC ? "WATCH YOUR BACK" : "SAFE WITHIN");
            showTitle(st.name, sub);
            if (!st.ruined && st.alignment != worldgen::AL_CHAOTIC) audio::play(audio::A_TOWN_ENTER);
            if (log) printf("[settlement] entered %s (%s)\n", st.name, sub);
        }
    }
    if (poiLooted.size() != info->pois.size()) poiLooted.assign(info->pois.size(), 0);
    int near = -1;
    for (size_t i = 0; i < info->pois.size(); ++i) {
        const PoiInfo& q = info->pois[i];
        if (q.settlement != -1 || q.location == worldgen::PL_TOWER || q.location == worldgen::PL_KEEP) continue;     // those have names of their own
        if (distance(vec2(p.x, p.z), vec2(q.pos.x, q.pos.z)) < q.radius + 3.f && std::fabs(p.y - q.pos.y) < 14.f) { near = (int)i; break; }
    }
    if (near != poiNow) {
        poiNow = near;
        if (near >= 0 && siteNow < 0 && areaNow < 0) {
            const PoiInfo& q = info->pois[(size_t)near];
            char sub[96];
            if (q.cataclysm) snprintf(sub, sizeof(sub), "%s: %s", worldgen::poiDevelopmentName(q.development), worldgen::cataclysmName(q.cataclysm));
            else snprintf(sub, sizeof(sub), "%s", worldgen::poiDevelopmentName(q.development));
            showTitle(worldgen::poiLocationName(q.location), sub);
            if (log) printf("[poi] at %s: %s\n", worldgen::poiLocationName(q.location), sub);
        }
    }
    if (near >= 0 && (info->pois[(size_t)near].flags & PF_TREASURE) && !poiLooted[(size_t)near]) {
        const PoiInfo& q = info->pois[(size_t)near];
        if (distance(p, q.cache) < 2.2f) {
            poiLooted[(size_t)near] = 1;
            const int hx = info->hexAt(q.pos.x, q.pos.z);
            const int level = std::min(2 + (hx >= 0 ? hexDanger(info->hexes[(size_t)hx]) : 0), 6);
            loot.push_back({ q.cache + vec3(0, 0.1f, 0), rpg::rollTreasure(level, dice), time });
            message = "A HIDDEN TREASURE"; messageT = 2.5f;
            if (log) printf("[poi] treasure found\n");
        }
    }
}

// Seconds one hour of travel lasts. The hours are those of the sun in the sky (a day of 24 minutes makes an hour a
// minute), so the checks of the rule book fall due as seldom as its hours say and the country between the
// encounter areas is empty for long stretches. Earlier the hours were counted by the ground covered, four to a
// hex of 64 m, about 3.6 s each: a check every few steps. VX_TRAVEL_CLOCK=hex brings that back, and the test
// switch VX_TRAVEL_TEST keeps it so a test need not wait.
float Game::hourSeconds() const {
    static const bool byHex = (getenv("VX_TRAVEL_CLOCK") && !strcmp(getenv("VX_TRAVEL_CLOCK"), "hex")) || getenv("VX_TRAVEL_TEST");
    if (byHex) return info->hexAcross / rpg::kHoursPerHex / 4.4f;
    return dayRate > 0 ? 1.f / dayRate : 60.f;
}

void Game::updateTravel(float dt) {
    updateOverland(dt);
    if (!opt.enemies || info->hexes.empty() || getenv("VX_OLD_SPAWNS")) return;
    const bool cam = overrideCam || flyMode;
    const vec3 focus = cam ? camPos : player.pos;
    heroSafe = !cam && inTown(player.pos, 0.f);
    const bool log = opt.bot || getenv("VX_TRAVEL");
    // bands left far behind are put away
    travelTickT -= dt;
    if (travelTickT <= 0) {
        travelTickT = 0.25f;
        for (auto& e : enemies) {
            if (e.spot > kWildSpot || !e.alive || e.removed) continue;
            float d = distance(e.pos, focus);
            if (d > 95.f || (d > 72.f && !e.aware)) { e.removed = true; continue; }
        }
    }
    if (!cam && !player.alive) return;
    int hx = info->hexAt(focus.x, focus.z);
    if (hx < 0) return;
    // the kind of country is the biome the hero stands in (the hex keeps the danger level); lands without a biome
    // grid fall back on the hex's own terrain
    const int biomeCell = info->biomeCellAt(focus.x, focus.z);
    const int terrain = biomeCell > 0 && (biomeCell & 7) != BI_NONE ? rpg::biomeTerrain(biomeCell & 7) : (info->hexes[hx] & 15);
    int danger = hexDanger(info->hexes[hx]);
    const bool town = inTown(focus, 6.f);
    { const int st = settlementAt(focus, 0.f); if (st >= 0 && info->settlements[(size_t)st].alignment == worldgen::AL_CHAOTIC) danger = std::max(danger, (int)rpg::DG_RISKY); }   // a chaotic settlement counts as risky
    const bool abroad = !town && (heroTier & 7) == 0 && siteNow < 0 && areaNow < 0;
    if (!cam) {
        if (town != wasInTown) {
            wasInTown = town;
            if (town && time > 2.f) { audio::play(audio::A_TOWN_ENTER); if (settlementAt(focus, 6.f) < 0) { message = info->townName[0] ? std::string("WITHIN THE WALLS OF ") + info->townName + "  -  NOTHING WILL HARM YOU HERE" : std::string("WITHIN THE TOWN WALLS  -  NOTHING WILL HARM YOU HERE"); messageT = 3.f; } }
            hexNow = -1;
        }
        if (abroad && hx != hexNow) {
            hexNow = hx;
            if (messageT <= 0 && titleT <= 0 && biomeShown >= 0) { char b[64]; snprintf(b, sizeof(b), "%s  -  %s COUNTRY", rpg::terrainName(terrain), rpg::dangerName(danger)); message = b; messageT = 2.5f; }
            if (log) printf("[travel] day %d hour %d: into %s hex %d (%s)\n", 1 + (int)(travelHours / 24.f), (int)std::fmod(travelHours, 24.f), rpg::terrainName(terrain), hx, rpg::dangerName(danger));
        }
    }
    hudTerrain = terrain; hudDanger = town ? (int)rpg::DG_SAFE : danger; hudAbroad = abroad; hudTown = town;
    if (!abroad) { sinceCheck = 0; return; }
    if (camp.asleep) { sinceCheck = 0; return; }           // a sleeper is checked by the hours slept (Camp.cpp)
    // the clock stands still while a fight is on
    for (auto& e : enemies) if (e.alive && e.aware && distance(e.pos, focus) < 32.f) return;
    const float hours = dt / hourSeconds();
    travelHours += hours;
    static const bool force = getenv("VX_TRAVEL_TEST") != nullptr;   // testing: every hex deadly, every check a 1
    const int every = force ? 1 : rpg::checkHours(danger);
    if (every == 0) { sinceCheck = 0; travelForce = false; return; }
    sinceCheck += hours;
    const bool forced = travelForce;                       // a rest in the open that was broken (Backpack.cpp)
    if (sinceCheck < (float)every && !forced) return;
    sinceCheck = 0; travelForce = false;
    // under a roof (a cave between two of its chambers, a tower's stair) the hero is not travelling
    if (world->raycast(focus + vec3(0, 1.6f, 0), UP, 70.f, true).hit) return;
    ++travelChecks;
    const bool met = forced || rpg::encounterCheck(dice) || force;
    if (log) printf("[travel] day %d hour %d: encounter check in %s %s country: %s\n", 1 + (int)(travelHours / 24.f), (int)std::fmod(travelHours, 24.f), rpg::dangerName(danger), rpg::terrainName(terrain), met ? "a 1" : "nothing");
    if (!met) return;
    size_t live = 0;
    for (auto& e : enemies) if (e.alive && e.spot <= kWildSpot) ++live;    // wandering bands have a count of their own
    if (live >= 16) { if (log) printf("[travel] too many creatures about already (%zu)\n", live); return; }
    rpg::Encounter enc;
    // by a river, a lake or the sea the river and coast table is used half the time
    const int table = biomeCell > 0 && (biomeCell & BI_WATERSIDE) && dice.die(6) <= 3 ? (int)rpg::TE_RIVER : terrain;
    if (!rpg::rollEncounter(table, dice, sheet().mod(rpg::CHA), enc)) return;

    // ---- where: close, near or far, by preference out of sight ----
    static const float dMin[3] = { 4.5f, 9.f, 20.f }, dMax[3] = { 6.f, 12.f, 27.f };
    const float back = (cam ? std::atan2(camFwd.x, camFwd.z) : camYaw) + 3.14159f;
    vec3 centre(0); bool found = false;
    for (int k = 0; k < 20 && !found; ++k) {
        float ang = enc.distance == rpg::DI_FAR ? frand(0.f, 6.2832f) : back + ((k & 1) ? 1.f : -1.f) * (float)((k + 1) / 2) * 0.33f;
        float rad = frand(dMin[enc.distance], dMax[enc.distance]);
        vec3 p = focus + vec3(std::sin(ang), 0, std::cos(ang)) * rad;
        float g;
        if (inTown(p, 8.f)) continue;
        if (!groundHeight(*world, vec3(p.x, focus.y + (cam ? 2.f : 5.f), p.z), 0.4f, 0.f, cam ? 50.f : 11.f, g)) continue;
        p.y = g;
        if (wet(*world, p + vec3(0, 0.3f, 0)) || bodyBlocked(*world, p, 0.4f, 1.8f)) continue;
        if (world->raycast(p + vec3(0, 1.6f, 0), UP, 70.f, true).hit) continue;      // not on a roofed floor
        centre = p; found = true;
    }
    if (!found) { if (log) printf("[travel] no room for the encounter here\n"); return; }

    // ---- who ----
    const int band = kWildSpot - (wildSerial++ % 100000);
    static const float notice[6] = { 1.3f, 0.6f, 0.8f, 0.7f, 1.4f, 0.25f };
    std::string what;
    int made = 0, n = 0;
    for (int b = 0; b < enc.bands; ++b) {
        const int kind = rpg::actorKind(enc.band[b].creature);
        const ActorDef& d0 = defs[kind];
        if (d0.swims) continue;
        int count = std::min(enc.band[b].count, 8), here = 0;         // no more of one kind than the game keeps alive at once
        for (int i = 0; i < count && live < 24; ++i, ++n) {
            for (int tries = 0; tries < 6; ++tries) {
                float ang = (n + tries * 0.37f) * 2.4f + centre.x, rad = n == 0 && tries == 0 ? 0.f : (0.6f + d0.radius * 2.f) * std::sqrt((float)(n + tries));
                vec3 p = centre + vec3(std::cos(ang) * rad, 0, std::sin(ang) * rad);
                float g;
                if (inTown(p, 4.f) || !groundHeight(*world, p + vec3(0, 1.5f, 0), d0.radius, 0.f, 5.f, g)) continue;
                p.y = g;
                if (wet(*world, p + vec3(0, 0.4f, 0)) || bodyBlocked(*world, p, d0.radius, d0.height)) continue;
                if (d0.flying) p.y += 1.8f;
                Actor& a = spawnCreature(kind, p, band);
                a.mood = (uint8_t)enc.band[b].disposition;
                a.notice = notice[enc.activity];
                a.noTreasure = !enc.treasure;
                a.aware = !cam && !foeCalm(a) && enc.activity == rpg::AC_HUNTING;
                a.yaw = std::atan2(focus.x - p.x, focus.z - p.z) + (enc.activity == rpg::AC_HUNTING ? 0.f : frand(-2.f, 2.f));
                ++here; ++made; ++live;
                break;
            }
        }
        if (here > 0) {
            char b2[64]; snprintf(b2, sizeof(b2), "%s%d %s %s", what.empty() ? "" : " AND ", here, rpg::dispositionName(enc.band[b].disposition), rpg::creature(enc.band[b].creature).name);
            what += b2;
        }
    }
    if (!made) { if (log) printf("[travel] d100 %d: nothing could be placed (%d bands, first %s)\n", enc.roll, enc.bands, rpg::creature(enc.band[0].creature).name); return; }
    ++travelMet;
    static const char* far[3] = { "CLOSE BY", "NEAR", "FAR OFF" };
    char buf[200];
    snprintf(buf, sizeof(buf), "%s %s: %s", what.c_str(), far[enc.distance], rpg::activityName(enc.activity));
    if (!cam) { message = buf; messageT = 3.5f; }
    if (log || getenv("VX_CREATURES")) printf("[travel] random encounter (d100 %d): %s%s\n", enc.roll, buf, enc.treasure ? "" : ", no treasure");
}

// Country, danger and the hour, top right.
void Game::drawTravelHud(int fbW, int fbH, float s) {
    if (info->hexes.empty() || !opt.enemies) return;
    char b[128];
    static const char* wxName[] = { "CLEAR", "FAIR", "OVERCAST", "RAIN", "STORM" };
    auto sky = [&]() { size_t n = strlen(b); snprintf(b + n, sizeof(b) - n, "   %s", wx.s.rain > 0.3f ? (wx.kind == weather::Storm ? "STORM" : "RAIN") : wxName[wx.kind == weather::Rain || wx.kind == weather::Storm ? (int)weather::Overcast : wx.kind]); };
    const int day = dayNumber, hour = (int)dayHours, minute = (int)(std::fmod(dayHours, 1.f) * 6.f) * 10;
    if (siteNow >= 0 && !overrideCam && !flyMode) {                       // inside a site: its name and its danger
        const SiteInfo& si = info->sites[(size_t)siteNow];
        snprintf(b, sizeof(b), "%s  %s   DAY %d  %02d:%02d", si.name, worldgen::dangerName(si.danger), day, hour, minute);
        static const vec4 dcol[4] = { vec4(0.55f, 1, 0.55f, 0.9f), vec4(1, 0.95f, 0.45f, 0.9f), vec4(1, 0.65f, 0.3f, 0.9f), vec4(1, 0.4f, 0.35f, 0.95f) };
        r->hudText(fbW - Renderer::textWidth(b, s * 1.2f) - 10 * s, 8 * s, s * 1.2f, b, dcol[si.danger & 3]);
        return;
    }
    if (areaNow >= 0 && !overrideCam && !flyMode) {                       // inside the castle or the mines: the area's name and its danger
        const AreaInfo& ar = info->areas[(size_t)areaNow];
        snprintf(b, sizeof(b), "%s  %s   DAY %d  %02d:%02d", ar.name, rpg::dangerName(ar.danger), day, hour, minute);
        static const vec4 dcol[4] = { vec4(0.55f, 1, 0.55f, 0.9f), vec4(1, 0.95f, 0.45f, 0.9f), vec4(1, 0.65f, 0.3f, 0.9f), vec4(1, 0.4f, 0.35f, 0.95f) };
        r->hudText(fbW - Renderer::textWidth(b, s * 1.2f) - 10 * s, 8 * s, s * 1.2f, b, dcol[ar.danger & 3]);
        return;
    }
    if (hudTown) snprintf(b, sizeof(b), "THE TOWN  SAFE   DAY %d  %02d:%02d", day, hour, minute);
    else if (!hudAbroad) snprintf(b, sizeof(b), "DAY %d  %02d:%02d", day, hour, minute);
    else snprintf(b, sizeof(b), "%s  %s   DAY %d  %02d:%02d", rpg::terrainName(hudTerrain), rpg::dangerName(hudDanger), day, hour, minute);
    static const vec4 col[4] = { vec4(0.55f, 1, 0.55f, 0.9f), vec4(1, 0.95f, 0.45f, 0.9f), vec4(1, 0.65f, 0.3f, 0.9f), vec4(1, 0.4f, 0.35f, 0.95f) };
    sky();
    r->hudText(fbW - Renderer::textWidth(b, s * 1.2f) - 10 * s, 8 * s, s * 1.2f, b, hudAbroad || hudTown ? col[hudDanger & 3] : vec4(0.85f, 0.85f, 0.85f, 0.8f));
}
