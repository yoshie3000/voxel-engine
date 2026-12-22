// Full party mode: all four heroes are in the land at once. The player leads one of them and the others follow.
// When a fight begins the action stops and is played in turns, in the order of an initiative roll, seen from
// above. The rules behind it are in Stats.cpp (rollInitiative) and docs/PARTY.md says what was adapted.
//
// How it sits on the rest of the game: everything else knows one hero, `player`. The other three wait in their
// seats (Game::seats), each with its own body, spells and ailments. Whoever is to act, or to be struck, is sat
// in (sitIn): its seat is swapped into `player`. So the blows, spells, dice and creature tricks written for one
// hero serve all four unchanged.
#include "audio/Audio.h"
#include "game/Game.h"
#include "game/Input.h"
#include "game/TownRules.h"
#include "game/GameUtil.h"
#include "game/Bestiary.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace glm;
using namespace gameutil;

namespace {
const vec3 kGold(1.0f, 0.85f, 0.4f), kGrey(0.62f, 0.64f, 0.7f), kRed(1.0f, 0.5f, 0.42f), kBlue(0.6f, 0.8f, 1.0f);
const float kTurnPitch = -0.96f;          // the fight camera looks down at about 55 degrees
bool partyLog(const Options& o) { static const bool env = getenv("VX_PARTY") != nullptr; return env || o.bot; }
float flatDist(vec3 a, vec3 b) { return length(vec2(a.x - b.x, a.z - b.z)); }
}

// ---------------------------------------------------------------------------
// seats
// ---------------------------------------------------------------------------
void Game::calcSeatDef(int h) {
    seatDef[h] = heroDefs[h];
    seatDef[h].maxHp = party.sheet[h].maxHp * rpg::kHpScale;
    seatDef[h].speed = heroDefs[h].speed * party.sheet[h].speedScale();
}

void Game::initParty() {
    partyOn = opt.party && !opt.gallery && !opt.chop;
    for (int h = 0; h < HERO_COUNT; ++h) calcSeatDef(h);
}

void Game::stow(int h) {
    Seat& s = seats[h];
    s.a = player; s.magic = magic; s.ail = ail;
    std::memcpy(s.lostT, lostT, sizeof(lostT)); std::memcpy(s.readyT, readyT, sizeof(readyT));
    std::memcpy(s.skillT, skillT, sizeof(skillT)); std::memcpy(s.penance, penance, sizeof(penance));
    s.castT = castT; s.fireCooldown = fireCooldown; s.sinceDamage = sinceDamage;
}

void Game::unstow(int h) {
    const Seat& s = seats[h];
    player = s.a; magic = s.magic; ail = s.ail;
    std::memcpy(lostT, s.lostT, sizeof(lostT)); std::memcpy(readyT, s.readyT, sizeof(readyT));
    std::memcpy(skillT, s.skillT, sizeof(skillT)); std::memcpy(penance, s.penance, sizeof(penance));
    castT = s.castT; fireCooldown = s.fireCooldown; sinceDamage = s.sinceDamage;
}

// Another hero becomes the one that is played. `full` also rebuilds the hot bar; without it the swap is only
// good for being struck (a foe's turn changes its victim many times a frame).
void Game::sitIn(int h, bool full) {
    if (h == hero) { if (full) applySheet(); return; }
    stow(hero);
    hero = h;
    unstow(h);
    if (full) applySheet(); else defs[AK_PLAYER] = seatDef[h];
}

// The others take their places behind the leader: at the start, and when the party rises again.
void Game::placeParty() {
    const float zoom = combat.zoom;
    combat = Combat(); combat.zoom = zoom;
    for (auto& e : enemies) e.engaged = false;
    trail.clear();
    lightBearer = hero;
    const vec3 back = -yawDir(player.yaw), side = cross(back, UP);
    static const vec2 slot[3] = { { -0.75f, 1.0f }, { 0.75f, 1.0f }, { 0.f, 1.9f } };
    int k = 0;
    for (int h = 0; h < HERO_COUNT; ++h) {
        down[h] = Down();
        calcSeatDef(h);
        if (h == hero) continue;
        Seat& s = seats[h];
        s = Seat();
        Actor& a = s.a;
        a.kind = AK_PLAYER; a.yaw = player.yaw; a.hp = seatDef[h].maxHp;
        vec3 q = player.pos + side * slot[k].x + back * slot[k].y;
        float g;
        if (groundHeight(*world, q + vec3(0, 1, 0), 0.2f, 0.6f, 3.f, g) && !bodyBlocked(*world, vec3(q.x, g, q.z), 0.3f, 1.8f)) q.y = g; else q = player.pos;
        a.pos = q; a.visualY = q.y; a.lastPos = q; a.onGround = true;
        s.lastPos = q;
        ++k;
    }
}

// What time does to a hero who is not being played: spells run out, lost spells come back, ailments pass.
// Poison is left alone; it bites on the hero's own turns.
void Game::tickSeat(Seat& s, float dt) {
    auto down1 = [&](float& t) { t = std::max(0.f, t - dt); };
    for (float& t : s.readyT) down1(t);
    for (float& t : s.skillT) down1(t);
    for (float& t : s.lostT) down1(t);
    down1(s.castT); down1(s.fireCooldown);
    Magic& m = s.magic;
    down1(m.armorT); down1(m.shieldT); down1(m.holyT); down1(m.cleanseT); down1(m.lightT); down1(m.glowT); down1(m.conduitT); down1(m.hiddenT);
    if (m.imagesT > 0) { m.imagesT -= dt; if (m.imagesT <= 0) m.images = 0; }
    Ailments& a = s.ail;
    down1(a.stunGuardT); down1(a.slowT); down1(a.weakT); down1(a.corrodeT); down1(a.darkT); down1(a.pullT);
    s.sinceDamage += dt;
}

void Game::nextLeader() {
    if (combat.on || !player.alive || camp.asleep || camp.lie > 0.1f) return;
    for (int i = 1; i < HERO_COUNT; ++i) {
        int h = (hero + i) % HERO_COUNT;
        if (!heroUp(h)) continue;
        packOpen = false; sheetOpen = false;
        sitIn(h, true);
        trail.clear();
        message = std::string(defs[AK_PLAYER].name) + " LEADS"; messageT = 1.5f;
        return;
    }
}

// Treasure is found by the party: the others earn its experience too.
void Game::shareXp(int xp) {
    if (xp <= 0) return;
    for (int h = 0; h < HERO_COUNT; ++h) {
        if (h == hero) continue;
        rpg::Sheet& c = party.sheet[h];
        const int was = c.maxHp;
        if (c.addXp(xp, dice) <= 0) continue;
        if (opt.bot || opt.benchmark) c.chooseForMe();
        calcSeatDef(h);
        seats[h].a.hp = std::min(seatDef[h].maxHp, seats[h].a.hp + (c.maxHp - was) * rpg::kHpScale);
        audio::play(audio::A_LEVEL_UP);
        char b[96]; snprintf(b, sizeof(b), "%s REACHES LEVEL %d", heroDefs[h].name, c.level);
        rollNote(b, kGold);
        printf("[hero] %s reaches level %d (HP %d, AC %d)\n", rpg::className(c.cls), c.level, c.maxHp, c.armorClass());
    }
}

// The night's rest heals everyone who lay down with the leader.
void Game::restParty() {
    for (int h = 0; h < HERO_COUNT; ++h) {
        down[h] = Down();
        if (h == hero) continue;
        Seat& s = seats[h];
        party.sheet[h].recover();
        calcSeatDef(h);
        s.a.alive = true; s.a.deathT = 0; s.a.hp = seatDef[h].maxHp;
        s.ail = Ailments();
        for (int sp = 0; sp < rpg::SPELL_COUNT; ++sp) if (!s.penance[sp]) s.lostT[sp] = 0;
    }
}

// A healing prayer in a party: the touch goes to whoever within reach needs it most (the priest too), the
// greater prayer to everyone near. A hero who lies dying wakes when healed.
bool Game::healParty(const char* what, int hp, const std::string& diceText, bool all) {
    int pick = -1; float worst = 2.f;
    for (int h = 0; h < HERO_COUNT; ++h) {
        const Actor& a = heroActor(h);
        if (down[h].dead || distance(a.pos, player.pos) > (all ? rpg::kNear : rpg::kClose + 0.8f)) continue;
        float frac = a.alive ? a.hp / std::max(1.f, seatDef[h].maxHp) : -1.f;
        if (frac < worst) { worst = frac; pick = h; }
    }
    if (pick < 0) pick = hero;
    char b[160];
    for (int h = 0; h < HERO_COUNT; ++h) {
        if (all ? (down[h].dead || distance(heroActor(h).pos, player.pos) > rpg::kNear) : h != pick) continue;
        Actor& a = heroActor(h);
        if (!a.alive) { a.alive = true; a.deathT = 0; a.hp = 0; down[h] = Down(); }
        a.hp = std::min(seatDef[h].maxHp, a.hp + hp * rpg::kHpScale);
        snprintf(b, sizeof(b), "%s ON %s  %s = %d HEALED", what, heroDefs[h].name, diceText.c_str(), hp);
        rollNote(b, kBlue);
        burst(a.pos + vec3(0, 1.0f, 0), 50, vec3(1.0f, 0.9f, 0.5f), 2.5f, 6.f, 0.03f, 1.1f);
        if (partyLog(opt)) printf("[party] %s\n", b);
    }
    flashes.push_back({ player.pos + vec3(0, 1.4f, 0), 12.f, vec3(9, 7.5f, 4) });
    audio::play(audio::A_HEAL);
    return true;
}

// The hero being played has gone to 0 hit points: unconscious and dying.
void Game::heroFalls() {
    down[hero] = Down(); down[hero].dying = true;
    message = std::string(defs[AK_PLAYER].name) + " FALLS!"; messageT = 2.5f;
    rollNote(message, kRed);
    if (partyLog(opt)) printf("[party] %s falls\n", defs[AK_PLAYER].name);
}

bool Game::foeCalm(const Actor& a) const {
    if (heroSafe) return true;
    if (a.spot >= 0 && a.spot < (int)info->encounters.size() && info->encounters[a.spot].site == ES_TOWN) return true;
    const rpg::Creature* c = rpg::creatureOf(a.kind);
    return ((c && (c->traits & rpg::TR_PEACEFUL)) || a.friendly) && !a.provoked;
}

// A fight is with what can get at the party: a creature on the floor below, behind rock, is not in it.
bool Game::foeReaches(const Actor& e) {
    const vec3 eye = e.pos + vec3(0, defs[e.kind].height * 0.85f, 0);
    for (int h = 0; h < HERO_COUNT; ++h) {
        if (!heroUp(h)) continue;
        const Actor& a = heroActor(h);
        if (distance(a.pos, e.pos) < 4.f && std::fabs(a.pos.y - e.pos.y) < 2.2f) return true;
        const vec3 to = a.pos + vec3(0, 1.2f, 0) - eye;
        const float len = length(to);
        if (len < 34.f && !world->raycast(eye, to / std::max(len, 1e-3f), len, true).hit) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// following the leader
// ---------------------------------------------------------------------------
void Game::updateFollowers(float dt) {
    if (trail.empty() || (player.onGround && flatDist(trail.back(), player.pos) > 0.4f)) {
        trail.push_back(player.pos);
        if (trail.size() > 90) trail.pop_front();
    }
    int k = 0;
    for (int h = 0; h < HERO_COUNT; ++h) {
        if (h == hero) continue;
        Seat& s = seats[h];
        Actor& a = s.a;
        ++k;
        if (!a.alive) { a.deathT += dt; a.vel.x *= 0.9f; a.vel.z *= 0.9f; moveActor(a, dt); continue; }
        // each walks where the leader walked, a few steps behind
        // (to the left of the trail, then the right: the camera looks over the leader's right shoulder)
        const float behind = 0.5f + 1.1f * k, aside = k == 1 ? -0.7f : (k == 2 ? 0.55f : -0.25f);
        const int idx = (int)trail.size() - 1 - (int)(behind / 0.4f + 0.5f);
        vec3 goal = idx >= 0 ? trail[(size_t)idx] : player.pos - yawDir(player.yaw) * behind;
        {
            vec3 along = idx >= 0 && idx + 1 < (int)trail.size() ? trail[(size_t)idx + 1] - trail[(size_t)idx] : yawDir(player.yaw);
            along.y = 0;
            if (length(along) > 1e-3f) {
                vec3 q = goal + cross(normalize(along), UP) * aside;
                float g;
                if (groundHeight(*world, q + vec3(0, 0.6f, 0), 0.2f, 0.4f, 1.4f, g) && !bodyBlocked(*world, vec3(q.x, g, q.z), 0.3f, 1.8f)) goal = q;
            }
        }
        vec3 d = goal - a.pos; d.y = 0;
        const float len = length(d), lead = flatDist(player.pos, a.pos);
        vec3 wish(0); float speed = seatDef[h].speed;
        if (len > 0.3f && lead > 0.95f && !camp.asleep && camp.lie < 0.5f) { wish = d / len; speed *= clamp(len / 1.2f, 0.45f, 1.75f); }
        const bool moving = dot(wish, wish) > 0.01f;
        vec3 tv = wish * speed;
        const float acc = a.onGround ? 12.f : 3.f;
        a.vel.x += (tv.x - a.vel.x) * std::min(1.f, acc * dt);
        a.vel.z += (tv.z - a.vel.z) * std::min(1.f, acc * dt);
        if (moving) a.yaw = turnToward(a.yaw, std::atan2(wish.x, wish.z), dt * 10.f);
        else a.yaw = turnToward(a.yaw, player.yaw, dt * 2.f);
        a.attackT = -1; a.draw = 0; a.block = 0; a.rollT = -1;
        moveActor(a, dt);
        a.hurtT = std::max(0.f, a.hurtT - dt);
        if (s.sinceDamage > 6.f) a.hp = std::min(seatDef[h].maxHp, a.hp + dt * 4.f);
        // keep off the others
        for (int o = 0; o < HERO_COUNT; ++o) {
            if (o == h) continue;
            const Actor& b = heroActor(o);
            vec3 away = a.pos - b.pos; away.y = 0;
            const float al = length(away);
            if (al < 0.62f && al > 1e-3f && std::fabs(a.pos.y - b.pos.y) < 1.5f) {
                vec3 q = a.pos + away / al * (0.62f - al) * (o == hero ? 1.f : 0.5f);
                if (!bodyBlocked(*world, q, 0.3f, 1.8f)) a.pos = q;
            }
        }
        // stuck or left far behind: come back to the trail
        s.checkT += dt;
        if (s.checkT > 0.6f) {
            const bool still = moving && distance(a.pos, s.lastPos) < 0.2f;
            if (still) { s.stuckT += 0.6f; if (a.onGround) a.vel.y = 5.6f; } else s.stuckT = 0;
            s.lastPos = a.pos; s.checkT = 0;
        }
        if (s.stuckT > 3.f || lead > 24.f || std::fabs(a.pos.y - player.pos.y) > 12.f) {
            vec3 q = player.pos;
            for (int i = (int)trail.size() - 1; i >= 0; --i)
                if (flatDist(trail[(size_t)i], player.pos) > 0.9f * k && !bodyBlocked(*world, trail[(size_t)i], 0.3f, 1.8f)) { q = trail[(size_t)i]; break; }
            burst(a.pos + vec3(0, 1, 0), 10, vec3(0.6f, 0.6f, 0.65f), 1.5f, 0, 0.03f, 0.5f);
            a.pos = q; a.visualY = q.y; a.vel = vec3(0); s.stuckT = 0; s.lastPos = q;
            if (partyLog(opt)) printf("[party] %s rejoins the leader at (%.1f %.1f %.1f)\n", heroDefs[h].name, q.x, q.y, q.z);
        }
    }
}

// ---------------------------------------------------------------------------
// once a frame
// ---------------------------------------------------------------------------
void Game::updateParty(float dt) {
    combat.bannerT -= dt; combat.graceT -= dt;
    if (getenv("VX_SHOTS") && time >= 5.f && time - dt < 5.f) ++shotRequest;      // test hook: the party on the road
    if (actPressed(input::ZOOM_OUT)) combat.zoom = std::min(20.f, combat.zoom + 2.f);
    if (actPressed(input::ZOOM_IN)) combat.zoom = std::max(6.f, combat.zoom - 2.f);
    const bool endKey = actPressed(input::END_TURN);
    const bool nextKey = actPressed(input::NEXT_TARGET), aidKey = actPressed(input::FIRST_AID);
    if (combat.on) {
        if (combat.phase == 1 && combat.order[(size_t)combat.turn] != TURN_FOES) {
            if (endKey) combat.wantEnd = true;
            if (nextKey) nextTarget(1);
            if (aidKey) firstAid();
        }
        return;
    }
    for (int h = 0; h < HERO_COUNT; ++h) if (h != hero) tickSeat(seats[h], dt);
    // Out of a fight, a hero who has fallen is tended by the others and stands up again after a while.
    int up = 0;
    for (int h = 0; h < HERO_COUNT; ++h) up += heroUp(h);
    for (int h = 0; h < HERO_COUNT; ++h) {
        Actor& a = heroActor(h);
        if (a.alive) { down[h].riseT = 0; continue; }
        down[h].riseT += dt;
        if (up > 0 && down[h].riseT > rpg::kRound) {
            a.alive = true; a.deathT = 0; a.hp = rpg::kHpScale; down[h] = Down();
            char b[96]; snprintf(b, sizeof(b), "%s STANDS UP AGAIN WITH 1 HIT POINT", heroDefs[h].name);
            rollNote(b, kBlue);
        }
    }
    if (!player.alive) {
        int next = -1;
        for (int i = 1; i < HERO_COUNT && next < 0; ++i) if (heroUp((hero + i) % HERO_COUNT)) next = (hero + i) % HERO_COUNT;
        if (next >= 0) { sitIn(next, true); trail.clear(); message = std::string(defs[AK_PLAYER].name) + " LEADS ON"; messageT = 2.f; }
        else if (messageT < 1e8f) { message = "THE PARTY HAS FALLEN - PRESS R TO RISE AGAIN"; messageT = 1e9f; }
        return;
    }
    // Does a fight begin? When a foe has seen the party, or the party has struck one.
    if (!opt.enemies || overrideCam || flyMode || camp.asleep || camp.lie > 0.5f) return;
    const bool hot = time - combat.provokedT < 1.0f;
    for (auto& e : enemies) {
        if (!e.alive || e.removed || !e.aware || foeCalm(e) || defs[e.kind].swims || e.sleepT > 0) continue;
        const float d = distance(e.pos, player.pos);
        if (((d < 24.f && combat.graceT <= 0) || (hot && d < 30.f)) && foeReaches(e)) { startCombat(); return; }
    }
}

// ---------------------------------------------------------------------------
// the fight in turns
// ---------------------------------------------------------------------------
void Game::startCombat() {
    const float zoom = combat.zoom, camK = combat.camK, struck = combat.partyStruckT, dist0 = combat.camK > 0.01f ? combat.dist : combat.zoom;
    const vec3 focus = combat.camK > 0.01f ? combat.focus : vec3(player.pos.x, player.visualY, player.pos.z);
    combat = Combat(); combat.zoom = zoom; combat.dist = dist0; combat.camK = camK; combat.focus = focus; combat.cutY = focus.y + 2.6f;
    combat.on = true; combat.leaderWas = hero;
    audio::play(audio::A_FIGHT_START);
    bool lurker = false;
    for (auto& e : enemies) {
        e.engaged = false;
        if (!e.alive || e.removed || foeCalm(e) || defs[e.kind].swims || e.sleepT > 0) continue;
        const float d = distance(e.pos, player.pos);
        if (d > 30.f || !(e.aware || d < 12.f) || !foeReaches(e)) continue;
        e.engaged = true; e.aware = true; e.turnDone = false; e.lostRounds = 0;
        const rpg::Creature* c = rpg::creatureOf(e.kind);
        lurker = lurker || (c && (c->traits & (rpg::TR_AMBUSH | rpg::TR_STATUE)) && d < 9.f);
        ++combat.foesAtStart;
    }
    // Surprise: whoever was not seen takes one turn before initiative is rolled. The hero whose blow opened the
    // fight has had that turn already.
    const bool partyFirst = time - struck < 1.5f;
    if (partyFirst) { for (int h = 0; h < HERO_COUNT; ++h) if (h != hero && heroUp(h)) combat.order.push_back(h); }
    else if (lurker) combat.order.push_back(TURN_FOES);
    combat.surprise = !combat.order.empty();
    if (combat.surprise) { combat.banner = partyFirst ? "SURPRISE! THE PARTY ACTS FIRST" : "AMBUSH! THE ENEMY ACTS FIRST"; combat.bannerT = 2.2f; rollNote(combat.banner, kGold); }
    else rollInitiative();
    player.vel.x = player.vel.z = 0;
    if (messageT < 1e8f) messageT = 0;
    if (partyLog(opt)) printf("[party] fight begins at (%.1f %.1f %.1f): %d foes%s\n", player.pos.x, player.pos.y, player.pos.z, combat.foesAtStart, combat.surprise ? (partyFirst ? ", the party has surprise" : ", the foes have surprise") : "");
}

void Game::rollInitiative() {
    int dex[4]; bool present[4], adv[4];
    for (int h = 0; h < HERO_COUNT; ++h) {
        const rpg::Sheet& c = party.sheet[h];
        dex[h] = c.mod(rpg::DEX); present[h] = !down[h].dead;
        adv[h] = c.cls == rpg::THIEF && c.fleet > 0;        // the thief's talent
    }
    int foeDex = -5;
    for (auto& e : enemies) if (e.engaged && e.alive) foeDex = std::max(foeDex, rpg::foe(e.kind).mod[rpg::DEX]);
    const rpg::Initiative in = rpg::rollInitiative(dex, present, adv, foeDex, dice);
    combat.order = in.order; combat.surprise = false; combat.turn = 0; combat.round = 1;
    char b[200]; int n = snprintf(b, sizeof(b), "INITIATIVE ");
    for (int seat : in.order) {
        combat.rolls[seat] = in.total[seat]; combat.d20[seat] = in.d20[seat];
        n += snprintf(b + n, sizeof(b) - (size_t)n, "  %s %d", seat == TURN_FOES ? "FOES" : heroDefs[seat].name, in.total[seat]);
    }
    rollNote(b, kGold);
    combat.banner = std::string(in.first == TURN_FOES ? "THE ENEMY" : heroDefs[in.first].name) + " WINS THE INITIATIVE";
    combat.bannerT = 2.4f;
    if (partyLog(opt)) printf("[party] %s\n", b);
}

Actor* Game::combatTarget() {
    Actor* best = nullptr; float bd = 1e9f;
    const vec3 from = combat.hasTarget ? combat.targetPos : player.pos;
    for (auto& e : enemies) {
        if (!e.alive || e.removed || !e.engaged) continue;
        const float d = distance(e.pos, from);
        if (d < bd) { bd = d; best = &e; }
    }
    combat.hasTarget = best != nullptr;
    if (best) combat.targetPos = best->pos;
    return best;
}

void Game::nextTarget(int dir) {
    Actor* cur = combatTarget();
    if (!cur) return;
    // the foes in the order of their distance from the hero; the next one after the present target
    std::vector<std::pair<float, Actor*>> all;
    for (auto& e : enemies) if (e.alive && !e.removed && e.engaged) all.push_back({ distance(e.pos, player.pos), &e });
    std::sort(all.begin(), all.end());
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].second == cur) { Actor* n = all[(i + all.size() + (size_t)dir) % all.size()].second; combat.targetPos = n->pos; combat.hasTarget = true; return; }
}

// First aid to a dying comrade within reach: an Intelligence check against 15, and it is the turn's action.
void Game::firstAid() {
    if (combat.acted || !player.alive) return;
    int pick = -1; float bd = rpg::kClose + 0.8f;
    for (int h = 0; h < HERO_COUNT; ++h) {
        if (h == hero || heroActor(h).alive || down[h].dead || down[h].stable) continue;
        const float d = distance(heroActor(h).pos, player.pos);
        if (d < bd) { bd = d; pick = h; }
    }
    if (pick < 0) { message = "NO DYING COMRADE WITHIN REACH"; messageT = 1.2f; return; }
    int d = dice.die(20); const int mod = sheet().mod(rpg::INT);
    if (sheet().learned(rpg::LS_SURGERY)) d = std::max(d, dice.die(20));          // field surgery, learned in town
    const bool ok = d + mod >= 15;
    char b[160]; snprintf(b, sizeof(b), "FIRST AID FOR %s  D20 %d%+d = %d VS 15  %s", heroDefs[pick].name, d, mod, d + mod, ok ? "STABLE" : "NO USE");
    rollNote(b, ok ? kBlue : kGrey);
    if (ok) down[pick].stable = true;
    combat.acted = true; combat.quiet = false;
    if (partyLog(opt)) printf("[party] %s\n", b);
}

// Acid and burning oil bite once a round.
void Game::dotBite(Actor& e) {
    int hp = dice.dice(std::max(1, e.dotDice), e.dotSides);
    bool acid = e.dotSides == 6;
    char b[96]; snprintf(b, sizeof(b), "%s %s  %dD%d = %d", acid ? "ACID EATS AT" : "OIL BURNS", defs[e.kind].name, std::max(1, e.dotDice), e.dotSides, hp);
    rollNote(b, vec3(1.0f, 0.9f, 0.6f));
    if (!acid) e.burnT = rpg::kRound;
    burst(e.pos + vec3(0, defs[e.kind].height * 0.6f, 0), 12, acid ? vec3(0.45f, 0.9f, 0.15f) : vec3(1.0f, 0.5f, 0.1f), 2.f, acid ? 2.f : 5.f, 0.03f, 0.6f);
    damageActor(e, hp * rpg::kHpScale, e.pos, 0.f);
}

// Everyone has had a turn.
void Game::roundEnds() {
    if (combat.surprise) { rollInitiative(); return; }
    for (auto& e : enemies) {
        if (!e.alive || !e.engaged || e.dotT <= 0) continue;
        e.dotT -= rpg::kRound; e.dotTick = rpg::kRound;
        dotBite(e);
    }
    const int keep = hero;
    for (int h = 0; h < HERO_COUNT; ++h) if (heroUp(h) && magicOf(h).focus >= 0) { sitIn(h, false); focusCheck(); }
    sitIn(keep, false);
    // who has left the fight, and who has walked into it
    for (auto& e : enemies) {
        if (!e.alive || e.removed) continue;
        float dmin = 1e9f;
        for (int h = 0; h < HERO_COUNT; ++h) if (heroUp(h)) dmin = std::min(dmin, distance(e.pos, heroActor(h).pos));
        const bool reach = dmin < 34.f && foeReaches(e);
        if (e.engaged) {
            e.lostRounds = reach ? 0 : e.lostRounds + 1;         // out of sight for two rounds: it is out of the fight
            if (dmin > 34.f || (e.fleeT > 0 && dmin > 14.f) || e.lostRounds >= 2) { e.engaged = false; e.aware = false; }
        } else if (!foeCalm(e) && !defs[e.kind].swims && e.sleepT <= 0 && dmin < 10.f && reach) { e.engaged = true; e.aware = true; e.lostRounds = 0; }
    }
    combat.quietRounds = combat.quiet ? combat.quietRounds + 1 : 0;
    combat.quiet = true;
    if (combat.quietRounds >= 3) { endCombat("THE FIGHT BREAKS OFF", false); combat.graceT = 8.f; return; }
    ++combat.round; combat.turn = 0;
}

void Game::beginTurn() {
    for (int guard = 0; guard < 16 && combat.on; ++guard) {
        if (combat.turn >= (int)combat.order.size()) { roundEnds(); if (!combat.on) return; }
        const int who = combat.order[(size_t)combat.turn];
        combat.turnT = 0; combat.moved = 0; combat.acted = false; combat.wantEnd = false; combat.idleT = 0; combat.foesT = 0;
        combat.botStuck = 0; combat.botT = 0;
        if (who == TURN_FOES) {
            bool any = false;
            for (auto& e : enemies) {
                if (!e.alive || !e.engaged) continue;
                e.turnDone = false; e.turnMoved = 0; e.turnBlows = 0; e.turnTarget = -1;
                e.cooldown = 0; e.aiTimer = 0; e.aware = true; e.attackT = -1;
                any = true;
            }
            if (!any) { ++combat.turn; continue; }
            combat.banner = combat.surprise ? "AMBUSH! THE ENEMY ACTS FIRST" : "THE ENEMY'S TURN"; combat.bannerT = 1.6f;
            return;
        }
        const char* nm = heroDefs[who].name;
        char b[160];
        if (down[who].dead) { ++combat.turn; continue; }
        if (!heroActor(who).alive) {            // unconscious and dying: the death timer
            Down& d = down[who];
            if (d.stable) { ++combat.turn; continue; }
            if (!d.rolled) {
                const int r = dice.die(4), con = party.sheet[who].mod(rpg::CON);
                d.rolled = true; d.rounds = std::max(1, r + con);
                snprintf(b, sizeof(b), "%s IS DYING  D4 %d%+d: %d ROUND%s LEFT", nm, r, con, d.rounds, d.rounds == 1 ? "" : "S");
                rollNote(b, kRed);
            } else {
                const int r = dice.die(20);
                if (r == 20) {
                    Actor& a = heroActor(who);
                    a.alive = true; a.deathT = 0; a.hp = rpg::kHpScale; d = Down();
                    snprintf(b, sizeof(b), "%s ROLLS A 20 AND RISES WITH 1 HIT POINT", nm);
                    rollNote(b, kBlue);
                } else if (--d.rounds <= 0) {
                    d.dead = true; d.dying = false;
                    snprintf(b, sizeof(b), "%s  D20 %d: DEAD", nm, r);
                    rollNote(b, kRed); message = std::string(nm) + " IS DEAD"; messageT = 2.5f;
                } else { snprintf(b, sizeof(b), "%s  D20 %d: STILL DYING, %d ROUND%s LEFT", nm, r, d.rounds, d.rounds == 1 ? "" : "S"); rollNote(b, kRed); }
            }
            if (partyLog(opt)) printf("[party] %s\n", b);
            if (!heroActor(who).alive) { ++combat.turn; continue; }
        }
        sitIn(who, true);
        for (float& t : readyT) t = 0;           // in turns a spell needs no time to come back: one action a turn is the limit
        castT = 0; player.attackT = -1; player.draw = 0; player.cooldown = 0; player.rollT = -1;
        if (ail.stunT > 0) {                     // held, asleep or struck with dread: the turn is lost
            ail.stunT = 0;
            snprintf(b, sizeof(b), "%s CANNOT ACT: THE TURN IS LOST", nm); rollNote(b, kRed);
            ++combat.turn; continue;
        }
        combat.lastPos = player.pos; combat.hasTarget = false;
        if (opt.bot) prevLmb = prevRmb = false;
        combat.banner = std::string(nm) + "'S TURN"; combat.bannerT = 1.4f;
        if (partyLog(opt)) printf("[party] round %d: %s's turn (hp %.0f)\n", combat.round, nm, player.hp);
        return;
    }
    if (combat.on && combat.turn >= (int)combat.order.size()) combat.turn = 0;      // nobody could act: the next step sees who is left
}

void Game::endTurn() {
    if (!combat.on) return;
    const int who = combat.order[(size_t)combat.turn];
    const float rest = std::max(0.f, rpg::kRound - (who == TURN_FOES ? combat.foesT : combat.turnT));     // a round is six seconds to whatever counts time
    if (who == TURN_FOES) {
        for (auto& e : enemies) {
            if (!e.alive || !e.engaged) continue;
            foeUpkeep(e, rest);
            e.trickT = std::max(0.f, e.trickT - rest); e.hideT = std::max(0.f, e.hideT - rest);
            if (e.sleepT > 0) e.sleepT = std::max(0.01f, e.sleepT - rest);
            e.vel.x = e.vel.z = 0; e.attackT = -1; e.draw = 0;
        }
    } else {
        player.vel.x = player.vel.z = 0; player.draw = 0;
        stow(hero); tickSeat(seats[hero], rest); unstow(hero);
    }
    ++combat.turn;
    beginTurn();
}

void Game::endCombat(const char* why, bool wiped) {
    const int keep = hero;
    for (int h = 0; h < HERO_COUNT; ++h) if (magicOf(h).focus >= 0) { sitIn(h, false); endFocus(); }
    sitIn(keep, false);
    for (auto& e : enemies) { e.engaged = false; e.turnDone = false; }
    if (!wiped) {
        audio::play(audio::A_FIGHT_WON);
        // The fight is won or broken off: the fallen are tended and stand up with 1 hit point (docs/PARTY.md).
        for (int h = 0; h < HERO_COUNT; ++h) {
            Actor& a = heroActor(h);
            if (!a.alive) { a.alive = true; a.deathT = 0; a.hp = rpg::kHpScale; }
            down[h] = Down();
        }
    }
    int lead = combat.leaderWas;
    if (!heroUp(lead)) for (int h = 0; h < HERO_COUNT; ++h) if (heroUp(h)) { lead = h; break; }
    sitIn(lead, true);
    player.attackT = -1; player.draw = 0;
    combat.on = false; combat.phase = 0; combat.graceT = 1.5f; combat.order.clear();
    trail.clear();
    if (wiped) { message = "THE PARTY HAS FALLEN - PRESS R TO RISE AGAIN"; messageT = 1e9f; }
    else { message = why; messageT = 2.5f; }
    rollNote(why, kGold);
    if (partyLog(opt)) printf("[party] fight over after %d round%s: %s\n", combat.round, combat.round == 1 ? "" : "s", why);
    saveHeroes();
}

// One step of the fight. Only whoever has the turn acts; everyone else stands.
void Game::combatStep(float dt) {
    // is it over?
    int foes = 0, up = 0;
    for (auto& e : enemies) foes += e.alive && e.engaged && !e.removed;
    for (int h = 0; h < HERO_COUNT; ++h) up += heroUp(h);
    if (up == 0) { endCombat("THE PARTY HAS FALLEN", true); return; }
    if (foes == 0) { endCombat(combat.foesAtStart > 1 ? "VICTORY! THE ENEMIES ARE SLAIN" : "VICTORY!", false); return; }
    combat.t += dt;

    auto stand = [&](Actor& a, bool body) {
        a.hurtT = std::max(0.f, a.hurtT - dt);
        if (!a.alive) a.deathT += dt;
        a.vel.x *= 0.85f; a.vel.z *= 0.85f;
        if (body) moveActor(a, dt);
    };
    auto apart = [&](Actor& mover, const Actor& other, float rm, float ro) {       // the mover gives way
        if (!mover.alive || !other.alive) return;
        vec3 d = mover.pos - other.pos; d.y = 0;
        const float len = length(d), need = rm + ro;
        if (len < need && len > 1e-4f && std::fabs(mover.pos.y - other.pos.y) < 1.5f) {
            vec3 q = mover.pos + d / len * (need - len);
            if (!bodyBlocked(*world, q, rm, 1.6f)) mover.pos = q;
        }
    };
    if (combat.phase == 0) {                     // the call to arms: a breath before the first turn
        for (auto& e : enemies) if (!e.removed) { if (!e.alive) updateEnemy(e, dt); else stand(e, !defs[e.kind].flying && !defs[e.kind].swims); }
        for (int h = 0; h < HERO_COUNT; ++h) stand(heroActor(h), true);
        if (combat.t > (combat.surprise ? 1.3f : 2.0f)) { combat.phase = 1; beginTurn(); }
        return;
    }
    const int who = combat.order[(size_t)combat.turn];
    if (getenv("VX_SHOTS") && shotRequest < 14) {            // test hook: a picture early in each turn
        const float tt = who == TURN_FOES ? combat.foesT : combat.turnT, at = who == TURN_FOES ? 1.2f : 0.9f;
        if (tt < at && tt + dt >= at) ++shotRequest;
    }
    if (who == TURN_FOES) { foesTurn(dt); return; }

    // ---- a hero's turn ----
    combat.turnT += dt;
    const vec3 was = player.pos;
    updatePlayer(dt);
    if (!combat.on) return;
    combat.moved += flatDist(player.pos, was);
    for (auto& e : enemies) {
        if (e.removed) continue;
        if (!e.alive) { updateEnemy(e, dt); continue; }
        stand(e, !defs[e.kind].flying && !defs[e.kind].swims);
        e.attackT = -1; e.draw = 0;
        apart(player, e, defs[AK_PLAYER].radius, defs[e.kind].radius);
    }
    for (int h = 0; h < HERO_COUNT; ++h) if (h != hero) { stand(seats[h].a, true); apart(player, seats[h].a, 0.3f, 0.3f); }
    if (!player.alive) { endTurn(); return; }
    bool busy = player.attackT >= 0 || castT > 0;
    for (auto& p : projectiles) busy = busy || (p.fromPlayer && !p.stuck && p.life > 0);
    const bool walking = length(vec2(player.vel.x, player.vel.z)) > 0.4f && combat.moved < rpg::kNear;
    if (combat.acted && !busy && !walking) combat.idleT += dt; else combat.idleT = 0;
    if (opt.bot && combat.turnT > 10.f) combat.wantEnd = true;
    if (!busy && (combat.wantEnd || (combat.acted && (combat.idleT > 1.0f || combat.moved >= rpg::kNear)))) endTurn();
}

// The foes' turn: all of them move at once, each against the hero it has picked. A foe is done when it has
// struck its blows, or has gone as far as a turn allows.
void Game::foesTurn(float dt) {
    combat.foesT += dt;
    const int keep = hero;
    bool anyBusy = false, midBlow = false;
    auto nearestHero = [&](const Actor& e) {
        int best = -1; float bd = 1e9f;
        for (int h = 0; h < HERO_COUNT; ++h) {
            if (!heroUp(h) || magicOf(h).hiddenT > 0) continue;
            const float d = distance(e.pos, heroActor(h).pos);
            if (d < bd) { bd = d; best = h; }
        }
        return best;
    };
    for (auto& e : enemies) {
        if (e.removed) continue;
        if (!e.alive) { updateEnemy(e, dt); continue; }
        const ActorDef& def = defs[e.kind];
        if (!e.engaged || e.turnDone) {
            e.hurtT = std::max(0.f, e.hurtT - dt);
            e.vel.x *= 0.8f; e.vel.z *= 0.8f;
            if (!def.flying && !def.swims) moveActor(e, dt);
            continue;
        }
        if (e.turnTarget < 0 || !heroUp(e.turnTarget)) e.turnTarget = nearestHero(e);
        if (e.turnTarget < 0) { e.turnDone = true; continue; }
        sitIn(e.turnTarget, false);
        const vec3 was = e.pos; const float atkWas = e.attackT; const int modeWas = e.mode;
        const size_t shots = projectiles.size();
        updateEnemy(e, dt);
        for (size_t i = shots; i < projectiles.size(); ++i) if (!projectiles[i].fromPlayer) projectiles[i].seat = e.turnTarget;
        e.turnMoved += flatDist(e.pos, was);
        const bool struck = (atkWas >= 0 && e.attackT < 0) || (modeWas == 2 && e.mode != 2);
        if (struck) { ++e.turnBlows; e.cooldown = 0; }
        if (e.turnBlows >= std::max(1, rpg::foe(e.kind).attacks)) e.turnDone = true;
        else if (e.attackT < 0 && e.turnMoved >= rpg::kNear * (def.flying ? 2.f : 1.f)) e.turnDone = true;
        if (e.turnDone) { e.vel.x = e.vel.z = 0; e.attackT = -1; e.draw = 0; }
        else { anyBusy = true; midBlow = midBlow || e.attackT >= 0; }
    }
    sitIn(keep, false);
    for (int h = 0; h < HERO_COUNT; ++h) {
        Actor& a = heroActor(h);
        a.hurtT = std::max(0.f, a.hurtT - dt);
        if (!a.alive) a.deathT += dt;
        a.vel.x *= 0.85f; a.vel.z *= 0.85f;
        a.attackT = -1; a.draw = 0;
        moveActor(a, dt);
    }
    // bodies do not stand in one another
    for (size_t i = 0; i < enemies.size(); ++i) {
        Actor& a = enemies[i];
        if (!a.alive || !a.engaged) continue;
        for (size_t j = i + 1; j < enemies.size(); ++j) {
            Actor& b = enemies[j];
            if (!b.alive) continue;
            vec3 d = b.pos - a.pos; d.y = 0;
            const float need = defs[a.kind].radius + defs[b.kind].radius, len = length(d);
            if (len < need && len > 1e-4f && std::fabs(a.pos.y - b.pos.y) < 1.5f) {
                vec3 push = d / len * (need - len) * 0.5f;
                if (!bodyBlocked(*world, a.pos - push, defs[a.kind].radius, defs[a.kind].height)) a.pos -= push;
                if (!bodyBlocked(*world, b.pos + push, defs[b.kind].radius, defs[b.kind].height)) b.pos += push;
            }
        }
        for (int h = 0; h < HERO_COUNT; ++h) {
            const Actor& b = heroActor(h);
            if (!b.alive) continue;
            vec3 d = a.pos - b.pos; d.y = 0;
            const float need = defs[a.kind].radius + 0.3f, len = length(d);
            if (len < need && len > 1e-4f && std::fabs(a.pos.y - b.pos.y) < 1.5f) {
                vec3 q = a.pos + d / len * (need - len);
                if (!bodyBlocked(*world, q, defs[a.kind].radius, defs[a.kind].height)) a.pos = q;
            }
        }
    }
    bool inFlight = false;
    for (auto& p : projectiles) inFlight = inFlight || (!p.fromPlayer && !p.stuck && p.life > 0);
    if ((!anyBusy && !inFlight && combat.foesT > 0.5f) || (combat.foesT > 3.6f && !midBlow && !inFlight) || combat.foesT > 6.f) endTurn();
}

// The unattended party (--bot): each hero walks at the target and strikes, shoots or casts when it can.
void Game::botCombat(vec3& wish, bool& lmb, bool& rmb, bool& jump, bool& fire) {
    lmb = rmb = fire = jump = false;
    wish = vec3(0);
    Actor& p = player;
    Actor* t = combatTarget();
    if (!t) { combat.wantEnd = true; return; }
    if (combat.acted) return;
    vec3 d = t->pos - p.pos;
    const float flat = length(vec2(d.x, d.z));
    const vec3 dir = flat > 1e-3f ? vec3(d.x, 0, d.z) / flat : vec3(0);
    camYaw = turnToward(camYaw, std::atan2(d.x, d.z), 0.05f);
    const float reach = defs[AK_PLAYER].meleeRange + defs[t->kind].radius - 0.45f;
    const bool over = defs[t->kind].flying && t->pos.y - p.pos.y > 2.0f;
    const bool hasBow = hero == HERO_KNIGHT || hero == HERO_THIEF;
    const vec3 eye = p.pos + vec3(0, 1.45f, 0), c = t->pos + vec3(0, defs[t->kind].height * 0.6f, 0);
    const bool sight = !world->raycast(eye, normalize(c - eye), std::max(0.1f, distance(c, eye) - 0.4f), true).hit;
    // has the walk stalled?
    combat.botT += 1.f / 90.f;
    if (combat.botT > 0.7f) {
        if (distance(p.pos, combat.botLast) < 0.15f) ++combat.botStuck; else combat.botStuck = 0;
        combat.botLast = p.pos; combat.botT = 0;
        if (combat.botStuck == 1 && p.onGround) jump = true;
    }
    const bool stalled = combat.botStuck >= 3;
    const float left = rpg::kNear - combat.moved - 0.2f;
    const bool action = combat.moved <= rpg::kNear;
    if (hero == HERO_WIZARD && sight && action) lmb = true;
    else if (hero == HERO_PRIEST && action && p.hp < defs[AK_PLAYER].maxHp * 0.5f && sheet().knows(rpg::SP_CURE_WOUNDS) && lostT[rpg::SP_CURE_WOUNDS] <= 0 && !penance[rpg::SP_CURE_WOUNDS]) fire = true;         // Q heals
    else if (flat < reach && !over && std::fabs(d.y) < 2.f && action) lmb = true;
    else if (!over && !stalled && flat - reach < left) wish = dir;
    else if (hasBow && sight && action) rmb = p.draw < 0.75f;               // draw, then loose
    else if (!stalled && combat.moved < 2 * rpg::kNear - 0.3f) wish = dir;  // nothing to do from here: close in for the next round
    else combat.wantEnd = true;
}

// ---------------------------------------------------------------------------
// the camera of a fight: high up behind, looking down at an angle
// ---------------------------------------------------------------------------
void Game::combatCamera(float dt, vec3 followPos, vec3 followFwd) {
    combat.camK = approach(combat.camK, combat.on ? 1.f : 0.f, dt * 1.7f);
    const float k = ease(combat.camK);
    // What the picture must hold: on a hero's turn the hero and the marked foe, on the foes' turn the whole fight.
    const vec3 me(player.pos.x, player.visualY, player.pos.z);
    vec3 want = me; float wantDist = combat.zoom;
    if (combat.on) {
        vec3 lo = me, hi = me;
        auto hold = [&](vec3 q) { lo = min(lo, q); hi = max(hi, q); };
        const bool foes = combat.phase == 1 && combat.order[(size_t)combat.turn] == TURN_FOES;
        if (foes || combat.phase == 0) {
            for (int h = 0; h < HERO_COUNT; ++h) if (heroUp(h)) hold(heroActor(h).pos);
            for (auto& e : enemies) if (e.alive && e.engaged && distance(e.pos, player.pos) < 24.f) hold(e.pos);
        } else if (combat.hasTarget && distance(combat.targetPos, player.pos) < 26.f) hold(combat.targetPos);
        const vec3 mid = (lo + hi) * 0.5f;
        want = foes ? mid : mix(mid, me, 0.35f);
        const float r = length(vec2(hi.x - lo.x, hi.z - lo.z)) * 0.5f;
        wantDist = clamp(r * 2.2f + 7.f, combat.zoom, 36.f);
    }
    if (distance(want, combat.focus) > 30.f) combat.focus = want;
    combat.focus += (want - combat.focus) * std::min(1.f, dt * 3.5f);
    combat.dist += (wantDist - combat.dist) * std::min(1.f, dt * 2.5f);
    // nothing above the heads is drawn (FrameParams::cut): the height of the tallest fighter
    float top = combat.focus.y + 2.5f;
    for (int h = 0; h < HERO_COUNT; ++h) top = std::max(top, heroActor(h).pos.y + 2.4f);
    for (auto& e : enemies) if (e.alive && e.engaged && distance(e.pos, combat.focus) < 22.f) top = std::max(top, e.pos.y + defs[e.kind].height + 0.6f);
    top = std::min(top, combat.focus.y + 8.f);
    if (std::fabs(top - combat.cutY) > 12.f) combat.cutY = top;
    combat.cutY += (top - combat.cutY) * std::min(1.f, dt * 4.f);

    const vec3 dirT(std::sin(camYaw) * std::cos(kTurnPitch), std::sin(kTurnPitch), std::cos(camYaw) * std::cos(kTurnPitch));
    const vec3 look = combat.focus + vec3(0, 1.0f, 0);
    float dist = combat.dist;
    if (!opt.cutaway || opt.painted) {           // no looking through roofs: the camera stays under them
        RayHit h = world->raycast(look, -dirT, dist + 0.3f, true);
        if (h.hit) dist = std::max(1.2f, h.t - 0.3f);
    }
    const vec3 posT = look - dirT * dist;
    camPos = mix(followPos, posT, k);
    camFwd = normalize(mix(followFwd, dirT, k));
    fov = mix(fov, 48.f, k);
}

void Game::partyLights(FrameParams& p, float daySky) {
    if (combat.camK > 0.35f && combat.camK >= old.k * 0.7f && opt.cutaway && !opt.painted) p.cut = vec4(combat.focus.x, combat.cutY, combat.focus.z, combat.dist * 1.5f + 5.f);
    for (int h = 0; h < HERO_COUNT; ++h) {
        if (h == hero) continue;
        const Seat& s = seats[h];
        if (s.magic.lightT > 0 && !s.magic.lightPlaced && s.ail.darkT <= 0 && p.lights.size() < 8)
            p.lights.push_back({ s.a.pos + vec3(0, 1.9f, 0), s.magic.lightRange, vec3(2.6f, 2.7f, 3.0f) * mix(1.0f, 0.3f, daySky) });
        if (p.occluders.size() < 16 && distance(s.a.pos, camPos) < 45.f) {
            if (s.a.alive) p.addCapsule(s.a.pos + vec3(0, 0.36f, 0), s.a.pos + vec3(0, 1.4f, 0), 0.34f);
            else p.occluders.push_back(vec4(s.a.pos + vec3(0, 0.2f, 0), 0.45f));
        }
    }
}

void Game::drawParty() {
    for (int h = 0; h < HERO_COUNT; ++h) {
        if (h == hero) continue;
        // one who stands where the camera is (behind the leader in a narrow place) is left out of the picture
        if (combat.camK < 0.5f && !flyMode && !overrideCam && distance(seats[h].a.pos + vec3(0, 1.2f, 0), camPos) < 1.25f) continue;
        drawActor(seats[h].a, seatDef[h]);
    }
}

// ---------------------------------------------------------------------------
// what the screen says
// ---------------------------------------------------------------------------
void Game::drawPartyHud(int fbW, int fbH, float s) {
    char buf[200];
    auto project = [&](vec3 wp, float& x, float& y) {
        vec4 clip = lastViewProj * vec4(wp, 1);
        if (clip.w < 0.3f) return false;
        x = (clip.x / clip.w * 0.5f + 0.5f) * fbW; y = (1.f - (clip.y / clip.w * 0.5f + 0.5f)) * fbH;
        return true;
    };
    const int turnOf = combat.on && combat.phase == 1 ? combat.order[(size_t)combat.turn] : -1;
    // the party: a line for each hero on the left (the old-school view has its status window instead)
    if (!oldWindowUp()) {
        const float x = 12 * s, w = 118 * s, rowH = 17 * s;
        float y = 62 * s;
        for (int h = 0; h < HERO_COUNT; ++h) {
            const Actor& a = heroActor(h);
            const bool lead = combat.on ? turnOf == h : h == hero;
            r->hudRect(x - 3 * s, y - 2 * s, w + 6 * s, rowH - 2 * s, lead ? vec4(0.35f, 0.27f, 0.08f, 0.75f) : vec4(0, 0, 0, 0.5f));
            const char* state = down[h].dead ? "DEAD" : (!a.alive ? (down[h].stable ? "STABLE" : (down[h].rolled ? "DYING" : "DOWN")) : (combat.on ? (turnOf == h ? "TURN" : "") : (h == hero ? "LEADS" : "")));
            snprintf(buf, sizeof(buf), "%s %d", heroDefs[h].name, party.sheet[h].level);
            r->hudText(x, y, s, buf, lead ? vec4(1, 0.9f, 0.45f, 1) : vec4(1, 1, 1, 0.92f));
            if (!a.alive && down[h].rolled && !down[h].dead && !down[h].stable) snprintf(buf, sizeof(buf), "DYING %d", down[h].rounds); else snprintf(buf, sizeof(buf), "%s", state);
            r->hudText(x + w - Renderer::textWidth(buf, s), y, s, buf, a.alive ? vec4(0.8f, 0.9f, 1, 0.9f) : vec4(1, 0.45f, 0.4f, 1));
            const float frac = a.alive ? clamp(a.hp / std::max(1.f, seatDef[h].maxHp), 0.f, 1.f) : 0.f;
            r->hudRect(x, y + 9 * s, w, 3 * s, vec4(0, 0, 0, 0.7f));
            r->hudRect(x, y + 9 * s, w * frac, 3 * s, vec4(0.8f, 0.12f, 0.1f, 0.95f));
            y += rowH;
        }
        if (!combat.on && keyHelpOn()) r->hudText(x, y + 2 * s, s, "H: THE NEXT HERO LEADS", vec4(1, 1, 1, 0.8f));
    }
    // names over the heads of the others
    for (int h = 0; h < HERO_COUNT; ++h) {
        if (h == hero && !combat.on) continue;
        const Actor& a = heroActor(h);
        float x, y;
        if (distance(a.pos, camPos) > 30.f || !project(a.pos + vec3(0, a.alive ? 2.05f : 0.7f, 0), x, y)) continue;
        const float ts = s * (turnOf == h ? 1.3f : 1.f);
        r->hudText(x - Renderer::textWidth(heroDefs[h].name, ts) / 2, y - 8 * ts, ts, heroDefs[h].name, turnOf == h ? vec4(1, 0.9f, 0.45f, 1) : vec4(0.85f, 0.95f, 1, 0.8f));
    }
    if (!combat.on) return;

    // the order of turns across the top
    const float cx = fbW * 0.5f;
    {
        const float ts = s * 1.4f, pad = 7 * s;
        float total = 0;
        std::vector<std::string> names;
        for (int seat : combat.order) {
            if (combat.surprise) snprintf(buf, sizeof(buf), "%s", seat == TURN_FOES ? "FOES" : heroDefs[seat].name);
            else snprintf(buf, sizeof(buf), "%s %d", seat == TURN_FOES ? "FOES" : heroDefs[seat].name, combat.rolls[seat]);
            names.push_back(buf);
            total += Renderer::textWidth(buf, ts) + 2 * pad + 4 * s;
        }
        snprintf(buf, sizeof(buf), combat.surprise ? "SURPRISE" : "ROUND %d", combat.round);
        const float lw = Renderer::textWidth(buf, ts);
        float x = cx - (total + lw + 10 * s) / 2, y = 46 * s;
        r->hudRect(x - pad, y - 5 * s, total + lw + 10 * s + 2 * pad, 7 * ts + 10 * s, vec4(0, 0, 0, 0.55f));
        r->hudText(x, y, ts, buf, vec4(1, 0.85f, 0.4f, 1));
        x += lw + 10 * s;
        for (size_t i = 0; i < names.size(); ++i) {
            const int seat = combat.order[i];
            const bool now = combat.phase == 1 && (int)i == combat.turn;
            const bool out = seat != TURN_FOES && !heroUp(seat);
            const float w = Renderer::textWidth(names[i], ts) + 2 * pad;
            r->hudRect(x, y - 3 * s, w, 7 * ts + 6 * s, now ? vec4(0.75f, 0.58f, 0.15f, 0.95f) : (seat == TURN_FOES ? vec4(0.35f, 0.08f, 0.06f, 0.85f) : vec4(0.1f, 0.14f, 0.2f, 0.85f)));
            r->hudText(x + pad, y, ts, names[i], out ? vec4(0.6f, 0.6f, 0.6f, 0.8f) : (now ? vec4(0.05f, 0.04f, 0.02f, 1) : vec4(1, 1, 1, 0.95f)));
            x += w + 4 * s;
        }
    }
    if (combat.bannerT > 0 && !combat.banner.empty() && messageT <= 0) {
        const float ms = s * 3;
        r->hudText(cx - Renderer::textWidth(combat.banner, ms) / 2, fbH * 0.2f, ms, combat.banner, vec4(1, 0.85f, 0.4f, clamp(combat.bannerT * 2.f, 0.f, 1.f)));
    }
    if (turnOf < 0 || turnOf == TURN_FOES) return;

    // the target
    for (auto& e : enemies) {
        if (!e.alive || !e.engaged || !combat.hasTarget || distance(e.pos, combat.targetPos) > 0.05f) continue;
        float x, y;
        if (!project(e.pos + vec3(0, defs[e.kind].height * 0.55f, 0), x, y)) break;
        const float g = 16 * s, l = 7 * s, t = 2 * s;
        const vec4 c(1, 0.82f, 0.25f, 0.95f);
        for (int qx = -1; qx <= 1; qx += 2) for (int qy = -1; qy <= 1; qy += 2) {
            r->hudRect(x + qx * g - (qx > 0 ? l : 0), y + qy * g - (qy > 0 ? t : 0), l, t, c);
            r->hudRect(x + qx * g - (qx > 0 ? t : 0), y + qy * g - (qy > 0 ? l : 0), t, l, c);
        }
        snprintf(buf, sizeof(buf), "%s  AC %d  %.0f M", defs[e.kind].name, rpg::foe(e.kind).armor, distance(e.pos, player.pos));
        r->hudText(x - Renderer::textWidth(buf, s) / 2, y + g + 5 * s, s, buf, c);
        break;
    }
    // what the turn still holds
    {
        const float budget = combat.acted ? rpg::kNear : 2 * rpg::kNear;
        const float ts = s * 1.3f, y = fbH - 104 * s;
        const bool canAct = !combat.acted && combat.moved <= rpg::kNear;
        snprintf(buf, sizeof(buf), "MOVE %.0f OF %.0f M   %s", std::min(combat.moved, budget), budget,
                 combat.acted ? "ACTION TAKEN" : (canAct ? "ACTION READY" : "NO ACTION: YOU MOVED TWICE"));
        float w = Renderer::textWidth(buf, ts);
        r->hudRect(cx - w / 2 - 6 * s, y - 4 * s, w + 12 * s, 7 * ts + 20 * s, vec4(0, 0, 0, 0.55f));
        r->hudText(cx - w / 2, y, ts, buf, canAct ? vec4(0.6f, 1, 0.6f, 1) : vec4(1, 0.9f, 0.5f, 1));
        const float bw = w, f1 = clamp(combat.moved / (2 * rpg::kNear), 0.f, 1.f);
        r->hudRect(cx - bw / 2, y + 7 * ts + 3 * s, bw, 3 * s, vec4(0.2f, 0.2f, 0.2f, 0.9f));
        r->hudRect(cx - bw / 2, y + 7 * ts + 3 * s, bw * f1, 3 * s, combat.moved <= rpg::kNear ? vec4(0.5f, 0.9f, 0.5f, 1) : vec4(1, 0.75f, 0.3f, 1));
        r->hudRect(cx - s * 0.5f, y + 7 * ts + 1 * s, s, 7 * s, vec4(1, 1, 1, 0.9f));
        const char* keys = "WASD MOVE   LEFT / RIGHT CLICK AND THE NUMBER KEYS ACT ON THE MARKED FOE   E NEXT FOE   M FIRST AID   F ENDS THE TURN   - = ZOOM";
        if (keyHelpOn()) r->hudText(cx - Renderer::textWidth(keys, s) / 2, y + 7 * ts + 9 * s, s, keys, vec4(1, 1, 1, 0.85f));
    }
}
