// The hot bar: what each calling can do at the press of a number key, and the spells of the wizard and the priest.
// The rules behind the rolls are in Stats.cpp; this file is where they meet the world: who is in reach, what a
// spell looks like, what it does to a creature. A spell or a blow still has to reach its target in the world;
// the dice then say whether it takes effect and how hard.
#include "audio/Audio.h"
#include "game/Game.h"
#include "game/Input.h"
#include "game/Bestiary.h"
#include "game/GameUtil.h"
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace glm;
using namespace gameutil;

namespace {
const vec3 kHit(1.0f, 0.9f, 0.6f), kMiss(0.62f, 0.64f, 0.7f), kHurt(1.0f, 0.5f, 0.42f), kSafe(0.6f, 0.8f, 1.0f), kMagic(0.75f, 0.7f, 1.0f), kBad(1.0f, 0.4f, 0.9f);
const char* kSkillName[] = { "OIL FLASK", "VOLLEY", "HIDE" };
const char* kSkillTile[][2] = { { "OIL", "FLASK" }, { "VOLLEY", "" }, { "HIDE", "" } };
const float kSkillRecast[] = { 6.f, 4.f, 6.f };
bool harms(int sp) { return sp == rpg::SP_MAGIC_MISSILE || sp == rpg::SP_BURNING_HANDS || sp == rpg::SP_ACID_ARROW || sp == rpg::SP_FIREBALL || sp == rpg::SP_LIGHTNING_BOLT || sp == rpg::SP_SMITE; }
}  // namespace

void Game::rollNote(const std::string& text, vec3 color) {
    rollLog.push_back({ text, color, time });
    while (rollLog.size() > 6) rollLog.pop_front();
    if (getenv("VX_DICE")) printf("[dice] %s\n", text.c_str());
}

// Number keys in order: the calling's own trick first, then the spells known, lowest tier first.
void Game::buildBar() {
    bar.clear();
    const rpg::Sheet& c = sheet();
    if (hero == HERO_KNIGHT) bar.push_back({ -1, SK_FLASK });
    if (hero == HERO_THIEF) { bar.push_back({ -1, SK_VOLLEY }); bar.push_back({ -1, SK_HIDE }); }
    static const int order[] = { rpg::SP_MAGIC_MISSILE, rpg::SP_BURNING_HANDS, rpg::SP_TURN_UNDEAD, rpg::SP_CURE_WOUNDS, rpg::SP_LIGHT, rpg::SP_MAGE_ARMOR, rpg::SP_SLEEP,
                                 rpg::SP_HOLY_WEAPON, rpg::SP_SHIELD_OF_FAITH, rpg::SP_ACID_ARROW, rpg::SP_MIRROR_IMAGE, rpg::SP_MISTY_STEP, rpg::SP_HOLD_PERSON, rpg::SP_SMITE,
                                 rpg::SP_CLEANSING_WEAPON, rpg::SP_BLESS, rpg::SP_FIREBALL, rpg::SP_LIGHTNING_BOLT, rpg::SP_MASS_CURE };
    if (c.caster()) for (int sp : order) if (c.knows(sp) && bar.size() < 10) bar.push_back({ sp, -1 });
}

int Game::heroArmor() {
    int ac = sheet().armorClass();
    if (magic.armorT > 0) ac = std::max(ac, magic.armorAC + sheet().armorBonus);
    if (magic.shieldT > 0) ac += magic.shieldBonus;
    if (ail.corrodeT > 0) ac -= 1;                      // armour pitted by a crystal ooze
    return ac;
}

// The foe under the crosshair, no further from the hero than range.
Actor* Game::aimedFoe(float range, bool needSight) {
    if (combat.on) {             // in a fight in turns the marked foe is the one aimed at
        Actor* t = combatTarget();
        if (!t || distance(t->pos, player.pos) > range + defs[t->kind].radius) return nullptr;
        if (needSight) {
            const vec3 eye = player.pos + vec3(0, 1.45f, 0), c = t->pos + vec3(0, defs[t->kind].height * 0.6f, 0);
            if (world->raycast(eye, normalize(c - eye), std::max(0.1f, distance(c, eye) - 0.5f), true).hit) return nullptr;
        }
        return t;
    }
    RayHit h = world->raycast(aimPos + aimFwd * 1.5f, aimFwd, 70.f, true);
    Actor* best = nullptr; float bestAlong = 1e9f;
    for (auto& e : enemies) {
        if (!e.alive) continue;
        const ActorDef& d = defs[e.kind];
        vec3 c = e.pos + vec3(0, d.height * 0.6f, 0);
        float along = dot(c - aimPos, aimFwd);
        if (along < 1 || (needSight && h.hit && along > h.t + 3.f) || along >= bestAlong) continue;
        if (length(c - (aimPos + aimFwd * along)) > d.radius + std::max(0.45f, d.height * 0.35f)) continue;
        if (distance(e.pos, player.pos) > range + d.radius) continue;
        best = &e; bestAlong = along;
    }
    return best;
}

vec3 Game::aimPoint(float range) {
    if (Actor* e = aimedFoe(range)) return e->pos + vec3(0, defs[e->kind].height * 0.6f, 0);
    RayHit h = world->raycast(aimPos + aimFwd * 1.5f, aimFwd, range, true);
    return h.hit ? h.pos : aimPos + aimFwd * (range + 1.5f);
}

// ---------------------------------------------------------------------------
// every frame
// ---------------------------------------------------------------------------
void Game::updateAbilities(float dt, bool canAct, bool quickKey) {
    Actor& p = player;
    rpg::Sheet& c = sheet();
    auto down = [&](float& t) { t = std::max(0.f, t - dt); };
    for (float& t : readyT) down(t);
    for (float& t : skillT) down(t);
    down(castT);
    for (int sp = 0; sp < rpg::SPELL_COUNT; ++sp) {
        if (lostT[sp] <= 0) continue;
        lostT[sp] -= dt;
        if (lostT[sp] <= 0 && !penance[sp] && c.knows(sp)) rollNote(std::string(rpg::spell(sp).name) + " RETURNS TO YOU", kMagic);
    }
    for (int sp = 0; sp < rpg::SPELL_COUNT; ++sp)        // an offended god takes gold before the prayer is heard again
        if (penance[sp] && lostT[sp] <= 0 && hero == HERO_PRIEST && c.gold >= c.sacrifice(sp)) {
            c.gold -= c.sacrifice(sp); penance[sp] = false;
            char b[96]; snprintf(b, sizeof(b), "PENANCE PAID: %d GP FOR %s", c.sacrifice(sp), rpg::spell(sp).name);
            rollNote(b, kMagic); message = b; messageT = 2.5f;
            saveHeroes();
        }
    down(magic.armorT); down(magic.shieldT); down(magic.holyT); down(magic.cleanseT); down(magic.lightT); down(magic.glowT); down(magic.conduitT);
    if (magic.imagesT > 0) { magic.imagesT -= dt; if (magic.imagesT <= 0) magic.images = 0; }
    if (magic.hiddenT > 0) {
        magic.hiddenT -= dt;
        if (magic.hiddenT <= 0) rollNote("YOU STEP OUT OF HIDING", kMiss);
        else if (particles.size() < 3500 && frand() < dt * 14.f) particles.push_back({ p.pos + vec3(frand(-0.3f, 0.3f), frand(0.1f, 1.6f), frand(-0.3f, 0.3f)), vec3(0, 0.15f, 0), vec3(0.03f, 0.03f, 0.05f), 0.7f, 0.7f, 0.05f, 0.f, 0.f });
    }
    if (magic.glowT > 0 && particles.size() < 3500 && frand() < dt * 30.f) particles.push_back({ p.pos + vec3(frand(-0.35f, 0.35f), frand(0.2f, 1.8f), frand(-0.35f, 0.35f)), vec3(0, 0.4f, 0), vec3(0.7f, 0.2f, 1.0f), 0.5f, 0.5f, 0.03f, 6.f, 0.f });
    if (magic.holyT > 0 || magic.cleanseT > 0) {
        vec3 at = p.pos + vec3(0, 1.25f, 0) + yawDir(p.yaw) * 0.55f + cross(yawDir(p.yaw), UP) * 0.3f;
        if (particles.size() < 3500 && frand() < dt * 22.f) particles.push_back({ at + vec3(frand(-0.12f, 0.12f), frand(-0.2f, 0.3f), frand(-0.12f, 0.12f)), vec3(0, 0.5f, 0), magic.cleanseT > 0 ? vec3(1.0f, 0.5f, 0.12f) : vec3(1.0f, 0.92f, 0.55f), 0.4f, 0.4f, 0.025f, 6.f, -0.5f });
    }
    // a spell held by focus is tested every round, and falls with its target
    if (magic.focus >= 0) {
        bool any = false;
        for (auto& e : enemies) any = any || (e.alive && (e.heldT > 0 || (e.dotT > 1e6f)));
        if (!any || !p.alive) endFocus();
        else if (!combat.on && (magic.focusT -= dt) <= 0) { magic.focusT = rpg::kRound; focusCheck(); }
    }
    // acid and burning oil bite once a round (in a fight in turns: when the round ends, see roundEnds)
    for (auto& e : enemies) {
        if (combat.on || !e.alive || e.dotT <= 0) continue;
        e.dotT -= dt; e.dotTick -= dt;
        if (e.dotTick > 0) continue;
        e.dotTick = rpg::kRound;
        dotBite(e);
    }
    if (!p.alive || !canAct || ail.stunT > 0 || sheetOpen || packOpen || choosing || camp.asleep) return;

    int want = -1;
    if (!opt.bot) {
        for (int k = 0; k < (int)bar.size(); ++k) if (k < 10 && actPressed(input::SLOT1 + k)) want = k;
        if (quickKey && want < 0) {        // Q: the fighter's flask, the thief's volley, the wizard's second spell, the priest's healing
            want = 0;
            if (hero == HERO_WIZARD && bar.size() > 1) want = 1;
            if (hero == HERO_PRIEST) for (int k = 0; k < (int)bar.size(); ++k) if (bar[k].spell == rpg::SP_CURE_WOUNDS) want = k;
        }
        if (want >= 0) useSlot(want);
        return;
    }
    // The unattended player: uses what a sensible one would, to exercise it all.
    if (quickKey) fireCooldown = fireCooldownMax;
    if (castT > 0) return;
    int near2 = 0, near9 = 0; bool undead = false;
    for (auto& e : enemies) {
        if (!e.alive || !e.aware) continue;
        float d = distance(e.pos, p.pos);
        if (d < 2.6f) ++near2;
        if (d < rpg::kNear) { ++near9; undead = undead || rpg::foe(e.kind).undead; }
    }
    auto tryCast = [&](int sp) { return c.knows(sp) && lostT[sp] <= 0 && !penance[sp] && readyT[sp] <= 0 && castSpell(sp); };
    if (hero == HERO_PRIEST) {
        bool hurt = p.hp < defs[AK_PLAYER].maxHp * 0.55f;
        if (partyOn) for (int h = 0; h < HERO_COUNT; ++h) hurt = hurt || (!this->down[h].dead && heroActor(h).hp < seatDef[h].maxHp * 0.5f && distance(heroActor(h).pos, p.pos) < rpg::kClose + 0.8f);
        if (hurt && (tryCast(rpg::SP_CURE_WOUNDS) || tryCast(rpg::SP_MASS_CURE))) return;
        if (undead && tryCast(rpg::SP_TURN_UNDEAD)) return;
        if (near9 > 0 && magic.shieldT <= 0 && tryCast(rpg::SP_SHIELD_OF_FAITH)) return;
        if (near9 > 0 && magic.holyT <= 0 && tryCast(rpg::SP_HOLY_WEAPON)) return;
        if (near9 > 0 && magic.cleanseT <= 0 && tryCast(rpg::SP_CLEANSING_WEAPON)) return;
        if (near9 > 0 && magic.luck == 0 && tryCast(rpg::SP_BLESS)) return;
        if (quickKey && aimedFoe(rpg::kNear) && tryCast(rpg::SP_SMITE)) return;
        if (magic.lightT <= 0 && light->sample(p.pos + vec3(0, 1, 0)).a < 0.2f) tryCast(rpg::SP_LIGHT);
    } else if (hero == HERO_WIZARD) {
        if (near9 > 0 && magic.armorT <= 0 && tryCast(rpg::SP_MAGE_ARMOR)) return;
        if (near9 > 1 && magic.images == 0 && tryCast(rpg::SP_MIRROR_IMAGE)) return;
        if (near2 > 0 && tryCast(rpg::SP_BURNING_HANDS)) return;
        if (near9 > 2 && tryCast(rpg::SP_SLEEP)) return;
        if (quickKey && (tryCast(rpg::SP_FIREBALL) || tryCast(rpg::SP_LIGHTNING_BOLT) || (magic.focus < 0 && tryCast(rpg::SP_ACID_ARROW)) || tryCast(rpg::SP_MAGIC_MISSILE))) return;
        if (magic.lightT <= 0 && light->sample(p.pos + vec3(0, 1, 0)).a < 0.2f) tryCast(rpg::SP_LIGHT);
    } else if (quickKey) useSlot(0);
}

bool Game::useSlot(int i) {
    if (i < 0 || i >= (int)bar.size() || castT > 0) return false;
    const bool done = bar[i].spell >= 0 ? castSpell(bar[i].spell) : useSkill(bar[i].skill);
    if (done && combat.on) combat.acted = true;
    return done;
}

// ---------------------------------------------------------------------------
// what the fighter and the thief can do
// ---------------------------------------------------------------------------
bool Game::useSkill(int sk) {
    if (sk < 0 || sk >= SKILL_COUNT || skillT[sk] > 0) return false;
    Actor& p = player;
    vec3 origin = p.pos + vec3(0, 1.4f, 0) + yawDir(aimYaw) * 0.6f;
    vec3 target = aimPoint(60.f);
    char b[128];
    if (sk == SK_FLASK) {            // a flask of oil, lit and thrown: it covers the ground where it breaks and burns four rounds
        if (!takeOil()) return false;
        Projectile pr{ origin, normalize(target - origin) * 20.f, 1, true, false, 4.f, dice.die(4) * rpg::kHpScale };
        pr.spell = kOilFlask;
        projectiles.push_back(pr);
        p.yaw = aimYaw;
    } else if (sk == SK_VOLLEY) {    // three arrows loosed as one; each rolls to hit when it arrives
        if (!takeArrows(3)) return false;
        vec3 d = normalize(target - origin), side = normalize(cross(d, UP));
        for (int k = -1; k <= 1; ++k) fireArrow(origin, d + side * (0.07f * k) + vec3(0, 0.02f, 0), 42.f, 0.f, true);
        p.yaw = aimYaw;
    } else {                         // the thief melts into the shadows: a Dexterity check, with the better of two dice unless watched
        bool watched = false;
        for (auto& e : enemies) watched = watched || (e.alive && e.aware && distance(e.pos, p.pos) < 14.f);
        int need = watched ? 15 : 12, a = dice.die(20), d2 = dice.die(20), roll = watched ? a : std::max(a, d2), total = roll + sheet().mod(rpg::DEX);
        bool ok = roll != 1 && (roll == 20 || total >= need);
        if (!ok && magic.luck > 0) { --magic.luck; roll = dice.die(20); total = roll + sheet().mod(rpg::DEX); ok = roll != 1 && (roll == 20 || total >= need); rollNote("LUCK: THE ROLL IS MADE AGAIN", kMagic); }
        snprintf(b, sizeof(b), "HIDE  D20 %d%+d = %d VS %d  %s", roll, total - roll, total, need, ok ? "UNSEEN" : "SPOTTED");
        rollNote(b, ok ? kHit : kMiss);
        if (ok) {
            magic.hiddenT = 5 * rpg::kRound;
            for (auto& e : enemies) if (e.alive) { e.aware = false; e.attackT = -1; e.draw = 0; }
            burst(p.pos + vec3(0, 1.0f, 0), 30, vec3(0.04f, 0.04f, 0.06f), 1.6f, 0.f, 0.06f, 0.9f);
            message = "HIDDEN"; messageT = 1.2f;
        }
    }
    skillT[sk] = kSkillRecast[sk] * (sk == SK_HIDE ? 1.f : sheet().cooldownScale());
    castT = 0.3f;
    return true;
}

// ---------------------------------------------------------------------------
// spells
// ---------------------------------------------------------------------------
bool Game::castSpell(int sp) {
    rpg::Sheet& c = sheet();
    if (!c.knows(sp)) return false;
    const rpg::SpellInfo& in = rpg::spell(sp);
    Actor& p = player;
    char b[160];
    if (penance[sp]) { snprintf(b, sizeof(b), "%s: YOUR GOD ASKS %d GP IN PENANCE", in.name, c.sacrifice(sp)); message = b; messageT = 1.5f; return false; }
    if (lostT[sp] > 0) { snprintf(b, sizeof(b), "%s IS LOST UNTIL YOU HAVE RESTED (%d S)", in.name, (int)std::ceil(lostT[sp])); message = b; messageT = 1.2f; return false; }
    if (readyT[sp] > 0) return false;
    if (antimagic()) { message = "NO MAGIC ANSWERS IN THIS PLACE"; messageT = 1.2f; return false; }
    // what the spell needs before the words are spoken
    Actor* foe = nullptr; vec3 place = p.pos;
    if (sp == rpg::SP_SMITE || sp == rpg::SP_HOLD_PERSON) {
        foe = aimedFoe(rpg::kNear);
        if (!foe) { message = "NO FOE NEAR ENOUGH IN YOUR SIGHT"; messageT = 1.f; return false; }
        if (sp == rpg::SP_HOLD_PERSON && (defs[foe->kind].body > rpg::B_BIPED || defs[foe->kind].flying || rpg::foe(foe->kind).level > 4)) { message = "IT CANNOT BE HELD"; messageT = 1.f; return false; }
    }
    if (sp == rpg::SP_MISTY_STEP) {
        RayHit h = world->raycast(aimPos + aimFwd * 1.5f, aimFwd, rpg::kNear + 3.f, true);
        vec3 q = h.hit ? h.pos - aimFwd * 0.45f : aimPos + aimFwd * (rpg::kNear + 3.f);
        vec3 d = q - p.pos; d.y = 0;
        if (length(d) > rpg::kNear) q = vec3(p.pos.x, q.y, p.pos.z) + normalize(d) * rpg::kNear;
        float g; bool ok = false;
        for (float lift : { 0.6f, 1.6f, 0.1f }) if (!ok && groundHeight(*world, q + vec3(0, lift, 0), 0.3f, 0.8f, 7.f, g) && !bodyBlocked(*world, vec3(q.x, g, q.z), 0.3f, 1.8f)) { place = vec3(q.x, g, q.z); ok = true; }
        if (!ok) { message = "NO FOOTING THERE"; messageT = 1.f; return false; }
    }

    int edge = magic.conduitT > 0 && magic.conduitTier == in.tier ? -1 : 0;
    if (inDark) edge = -1;                               // a spell cast blind: the worse of two dice
    rpg::Cast roll = c.castRoll(sp, dice, edge);
    if (!roll.ok && magic.luck > 0) { --magic.luck; roll = c.castRoll(sp, dice, edge); rollNote("LUCK: THE ROLL IS MADE AGAIN", kMagic); }
    readyT[sp] = in.recast * c.cooldownScale();
    castT = 0.35f;
    if (combat.on) combat.acted = true;
    magic.lastTotal = roll.total;
    if (sp != rpg::SP_MAGIC_MISSILE) p.yaw = aimYaw;
    snprintf(b, sizeof(b), "%s  D20 %d%+d = %d VS %d  %s", in.name, roll.d20, roll.total - roll.d20, roll.total, roll.need,
             roll.crit ? "A 20: DOUBLED" : (roll.ok ? "CAST" : (roll.fumble ? "A 1!" : "FAILS, LOST")));
    rollNote(b, roll.ok ? kMagic : kMiss);
    if (opt.bot) printf("[cast] %s\n", b);
    audio::playAt(roll.ok ? audio::A_SPELL_CAST : audio::A_SPELL_FAIL, p.pos + vec3(0, 1.4f, 0));
    if (!roll.ok) {                      // the spell is gone until the caster has rested
        lostT[sp] = rpg::kRest;
        if (magic.focus == sp) endFocus();
        burst(p.pos + vec3(0, 1.4f, 0) + yawDir(aimYaw) * 0.6f, 14, vec3(0.45f, 0.45f, 0.5f), 1.5f, 0, 0.025f, 0.6f);
        if (roll.fumble && hero == HERO_WIZARD) mishap(sp);
        else if (roll.fumble) {
            penance[sp] = true;
            snprintf(b, sizeof(b), "YOUR GOD TURNS AWAY: %d GP PENANCE FOR %s", c.sacrifice(sp), in.name);
            message = b; messageT = 2.5f; rollNote(b, kBad);
        } else { message = hero == HERO_PRIEST ? "THE PRAYER GOES UNANSWERED" : "THE SPELL FAILS"; messageT = 1.2f; }
        return true;
    }
    if (in.rounds == rpg::kFocus) endFocus();        // one focus at a time
    spellEffect(sp, roll.crit, foe, place);
    return true;
}

// A spell that has been cast takes effect. crit: the roll was a 20, and one of its numbers is doubled.
void Game::spellEffect(int sp, bool crit, Actor* foe, vec3 place) {
    rpg::Sheet& c = sheet();
    Actor& p = player;
    const ActorDef& def = defs[AK_PLAYER];
    const float rounds = rpg::kRound;
    vec3 origin = p.pos + vec3(0, 1.45f, 0) + yawDir(aimYaw) * 0.6f;
    char b[160];
    auto amount = [&]() { return c.spellRoll(sp, dice, crit); };
    auto dicePart = [&]() { std::string t = c.spellDiceText(sp); return crit ? "2X " + t : t; };
    auto heal = [&](const char* what) {
        int hp = amount();
        if (partyOn && healParty(what, hp, dicePart(), sp == rpg::SP_MASS_CURE)) return;
        p.hp = std::min(def.maxHp, p.hp + hp * rpg::kHpScale);
        snprintf(b, sizeof(b), "%s  %s = %d HEALED", what, dicePart().c_str(), hp); rollNote(b, kSafe);
        audio::play(audio::A_HEAL);
        burst(p.pos + vec3(0, 1.0f, 0), 60, vec3(1.0f, 0.9f, 0.5f), 2.5f, 6.f, 0.03f, 1.1f);
        flashes.push_back({ p.pos + vec3(0, 1.4f, 0), 12.f, vec3(9, 7.5f, 4) });
    };
    switch (sp) {
    case rpg::SP_MAGIC_MISSILE: case rpg::SP_ACID_ARROW: {
        vec3 target = aimPoint(60.f);
        Projectile pr{ origin, normalize(target - origin) * (sp == rpg::SP_ACID_ARROW ? 26.f : 32.f), 2, true, false, 2.5f, (float)amount() };
        pr.look = sp == rpg::SP_ACID_ARROW ? 5 : 4; pr.spell = sp; pr.kind = crit ? 2 : 1;      // kind: the dice of an acid arrow's later rounds
        projectiles.push_back(pr);
        flashes.push_back({ origin, 5.f, sp == rpg::SP_ACID_ARROW ? vec3(1.5f, 4, 0.6f) : vec3(2.2f, 2.6f, 5) });
        break;
    }
    case rpg::SP_BURNING_HANDS: {
        int hp = amount(), n = 0;
        for (auto& e : enemies) {
            if (!e.alive || distance(e.pos, p.pos) > rpg::kClose + defs[e.kind].radius || std::fabs(e.pos.y - p.pos.y) > 2.2f) continue;
            const rpg::Creature* cr = rpg::creatureOf(e.kind);
            if (cr && (cr->traits & rpg::TR_FIREPROOF)) continue;
            ++n; e.burnT = rounds;
            damageActor(e, hp * rpg::kHpScale, p.pos, 3.f);
        }
        snprintf(b, sizeof(b), "BURNING HANDS  %s = %d TO %d CLOSE BY", dicePart().c_str(), hp, n); rollNote(b, kHit);
        for (int i = 0; i < 90 && particles.size() < 3900; ++i) {
            float a = i / 90.f * 6.2832f, sp2 = frand(3.f, 5.5f);
            particles.push_back({ p.pos + vec3(std::sin(a) * 0.4f, frand(0.5f, 1.4f), std::cos(a) * 0.4f), vec3(std::sin(a) * sp2, frand(-0.3f, 0.8f), std::cos(a) * sp2), vec3(1.0f, frand(0.3f, 0.6f), 0.08f), 0.45f, 0.45f, 0.05f, 7.f, -1.f });
        }
        flashes.push_back({ p.pos + vec3(0, 1.2f, 0), 9.f, vec3(10, 4.5f, 1) });
        for (int k = -1; k <= 1; ++k) pendingIgnites.push_back(vec4(p.pos + yawDir(aimYaw + 0.7f * k) * 1.7f + vec3(0, 0.3f, 0), 0.6f));     // what burns ahead of the caster catches
        break;
    }
    case rpg::SP_LIGHT: {            // on what the caster touches if something is in reach of the hand, else on the caster
        RayHit h = world->raycast(aimPos + aimFwd * 1.5f, aimFwd, 5.5f, false);
        magic.lightPlaced = h.hit && distance(h.pos, p.pos + vec3(0, 1.2f, 0)) < 3.2f;
        if (magic.lightPlaced) magic.lightPos = h.pos + vec3(h.normal) * 0.12f;
        magic.lightT = 3600.f;       // an hour of real time, as the rules have it
        magic.lightRange = crit ? 26.f : 15.f;
        vec3 at = magic.lightPlaced ? magic.lightPos : p.pos + vec3(0, 1.9f, 0);
        burst(at, 26, vec3(0.9f, 0.95f, 1.0f), 2.f, 7.f, 0.025f, 0.7f);
        rollNote(magic.lightPlaced ? "LIGHT: IT GLOWS WHERE YOU TOUCHED, FOR AN HOUR" : "LIGHT: IT GOES WITH YOU FOR AN HOUR", kSafe);
        break;
    }
    case rpg::SP_MAGE_ARMOR:
        magic.armorT = 10 * rounds; magic.armorAC = crit ? 18 : 14;
        snprintf(b, sizeof(b), "MAGE ARMOR: ARMOR CLASS %d FOR TEN ROUNDS", heroArmor()); rollNote(b, kSafe);
        burst(p.pos + vec3(0, 1.0f, 0), 40, vec3(0.5f, 0.7f, 1.0f), 2.f, 5.f, 0.025f, 0.8f);
        break;
    case rpg::SP_SLEEP: {
        int n = 0, top = crit ? 4 : 2;
        for (auto& e : enemies) {
            const rpg::Foe& f = rpg::foe(e.kind);
            if (!e.alive || f.undead || f.level > top || distance(e.pos, p.pos) > rpg::kNear + defs[e.kind].radius) continue;
            e.sleepT = 120.f; e.aware = false; e.attackT = -1; e.draw = 0; ++n;
            burst(e.pos + vec3(0, defs[e.kind].height, 0), 10, vec3(0.6f, 0.6f, 1.0f), 1.f, 3.f, 0.03f, 1.f);
        }
        snprintf(b, sizeof(b), "SLEEP: %d FALL ASLEEP (LEVEL %d OR LESS)", n, top); rollNote(b, kHit);
        burst(p.pos + vec3(0, 1.2f, 0), 50, vec3(0.5f, 0.5f, 1.0f), 5.f, 3.f, 0.03f, 1.f);
        break;
    }
    case rpg::SP_MIRROR_IMAGE:
        magic.images = std::max(1, c.level / 2) * (crit ? 2 : 1); magic.imagesT = 5 * rounds;
        snprintf(b, sizeof(b), "MIRROR IMAGE: %d DOUBLE%s FOR FIVE ROUNDS", magic.images, magic.images > 1 ? "S" : ""); rollNote(b, kSafe);
        burst(p.pos + vec3(0, 1.0f, 0), 40, vec3(0.7f, 0.8f, 1.0f), 2.5f, 4.f, 0.025f, 0.6f);
        break;
    case rpg::SP_MISTY_STEP:
        burst(p.pos + vec3(0, 1.0f, 0), 50, vec3(0.75f, 0.75f, 0.8f), 1.5f, 0.3f, 0.07f, 1.0f);
        p.pos = place; p.visualY = place.y; p.vel = vec3(0);
        burst(p.pos + vec3(0, 1.0f, 0), 50, vec3(0.75f, 0.75f, 0.8f), 1.5f, 0.3f, 0.07f, 1.0f);
        rollNote("MISTY STEP", kSafe);
        break;
    case rpg::SP_HOLD_PERSON:
        if (!foe) break;
        foe->heldT = 1e9f; foe->attackT = -1; foe->draw = 0;
        magic.focus = sp; magic.focusT = rounds;
        snprintf(b, sizeof(b), "%s IS HELD WHILE YOU FOCUS", defs[foe->kind].name); rollNote(b, kHit);
        break;
    case rpg::SP_FIREBALL: {
        vec3 target = aimPoint(60.f);
        Projectile pr{ origin, normalize(target - origin) * 20.f, 1, true, false, 4.f, amount() * rpg::kHpScale };
        pr.spell = sp; pr.kind = crit ? 2 : 1;
        projectiles.push_back(pr);
        if (crit) { message = "THE FIRE ROARS!"; messageT = 1.2f; }
        break;
    }
    case rpg::SP_LIGHTNING_BOLT: {
        vec3 dir = normalize(aimPoint(60.f) - origin);
        RayHit h = world->raycast(origin, dir, 60.f, true);
        float len = h.hit ? h.t : 60.f;
        int hp = amount(), n = 0;
        for (auto& e : enemies) {
            if (!e.alive) continue;
            vec3 cc = e.pos + vec3(0, defs[e.kind].height * 0.55f, 0);
            float al = clamp(dot(cc - origin, dir), 0.f, len);
            if (length(cc - (origin + dir * al)) > defs[e.kind].radius + 0.6f) continue;
            ++n; damageActor(e, hp * rpg::kHpScale, origin, 5.f);
        }
        snprintf(b, sizeof(b), "LIGHTNING BOLT  %s = %d TO %d IN ITS PATH", dicePart().c_str(), hp, n); rollNote(b, kHit);
        for (float t = 0; t < len && particles.size() < 3950; t += 0.3f)
            particles.push_back({ origin + dir * t + vec3(frand(-0.12f, 0.12f), frand(-0.12f, 0.12f), frand(-0.12f, 0.12f)), vec3(frand(-0.5f, 0.5f), frand(-0.5f, 0.5f), frand(-0.5f, 0.5f)), vec3(0.6f, 0.75f, 1.0f), 0.3f, 0.3f, 0.04f, 9.f, 0.f });
        flashes.push_back({ origin + dir * std::min(len, 3.f), 16.f, vec3(6, 8, 16) });
        flashes.push_back({ origin + dir * (len - 0.2f), 12.f, vec3(5, 7, 14) });
        break;
    }
    case rpg::SP_TURN_UNDEAD: {
        int total = magic.lastTotal;       // the undead roll against the casting roll just made
        burst(p.pos + vec3(0, 1.3f, 0), 60, vec3(1.0f, 0.95f, 0.7f), 5.f, 6.f, 0.03f, 0.9f);
        flashes.push_back({ p.pos + vec3(0, 1.4f, 0), 14.f, vec3(10, 9, 6) });
        turnUndead(crit ? total * 2 : total);
        break;
    }
    case rpg::SP_CURE_WOUNDS: heal("CURE WOUNDS"); break;
    case rpg::SP_MASS_CURE:   heal("MASS CURE"); break;
    case rpg::SP_HOLY_WEAPON:
        magic.holyT = 5 * rounds; magic.holyBonus = crit ? 2 : 1;
        snprintf(b, sizeof(b), "HOLY WEAPON: +%d TO HIT AND DAMAGE FOR FIVE ROUNDS", magic.holyBonus); rollNote(b, kSafe);
        flashes.push_back({ p.pos + vec3(0, 1.4f, 0), 8.f, vec3(8, 7, 4) });
        break;
    case rpg::SP_SHIELD_OF_FAITH:
        magic.shieldT = 5 * rounds; magic.shieldBonus = crit ? 4 : 2;
        snprintf(b, sizeof(b), "SHIELD OF FAITH: ARMOR CLASS %d FOR FIVE ROUNDS", heroArmor()); rollNote(b, kSafe);
        burst(p.pos + vec3(0, 1.0f, 0), 40, vec3(1.0f, 0.9f, 0.6f), 2.f, 5.f, 0.025f, 0.8f);
        break;
    case rpg::SP_SMITE: {
        if (!foe) break;
        int hp = amount();
        vec3 at = foe->pos + vec3(0, defs[foe->kind].height * 0.6f, 0);
        snprintf(b, sizeof(b), "SMITE  %s = %d TO %s", dicePart().c_str(), hp, defs[foe->kind].name); rollNote(b, kHit);
        for (int i = 0; i < 50 && particles.size() < 3900; ++i)
            particles.push_back({ at + vec3(frand(-0.25f, 0.25f), frand(0.f, 4.f), frand(-0.25f, 0.25f)), vec3(0, frand(-9.f, -4.f), 0), vec3(1.0f, frand(0.5f, 0.8f), 0.15f), 0.45f, 0.45f, 0.05f, 8.f, 0.f });
        flashes.push_back({ at, 10.f, vec3(12, 7, 2) });
        const rpg::Creature* cr = rpg::creatureOf(foe->kind);
        if (cr && (cr->traits & rpg::TR_FIREPROOF)) { rollNote("THE FLAMES DO NOT HARM IT", kMiss); break; }
        foe->burnT = rounds;
        damageActor(*foe, hp * rpg::kHpScale, p.pos, 3.f);
        break;
    }
    case rpg::SP_CLEANSING_WEAPON:
        magic.cleanseT = (crit ? 10 : 5) * rounds;
        rollNote(crit ? "CLEANSING WEAPON: +1D4 FIRE (1D6 ON UNDEAD) FOR TEN ROUNDS" : "CLEANSING WEAPON: +1D4 FIRE (1D6 ON UNDEAD) FOR FIVE ROUNDS", kSafe);
        flashes.push_back({ p.pos + vec3(0, 1.4f, 0), 8.f, vec3(9, 4, 1) });
        break;
    case rpg::SP_BLESS:
        magic.luck = std::min(3, magic.luck + (crit ? 2 : 1));
        snprintf(b, sizeof(b), "BLESS: %d LUCK TOKEN%s. A FAILED ROLL IS MADE AGAIN", magic.luck, magic.luck > 1 ? "S" : ""); rollNote(b, kSafe);
        burst(p.pos + vec3(0, 1.6f, 0), 30, vec3(1.0f, 0.95f, 0.6f), 1.5f, 6.f, 0.025f, 0.9f);
        break;
    default: break;
    }
}

// A spell's missile reaches a creature. The casting roll was made when it left the hand; this is the damage.
void Game::spellStrikes(Actor& e, const Projectile& pr) {
    if (!e.alive) return;
    char b[128];
    const int sp = pr.spell, hp = std::max(1, (int)pr.damage), times = std::max(1, pr.kind);
    if (sp == rpg::SP_ACID_ARROW) {
        e.dotSides = 6; e.dotDice = times; e.dotT = 1e9f; e.dotTick = rpg::kRound;
        magic.focus = sp; magic.focusT = rpg::kRound;
        snprintf(b, sizeof(b), "ACID ARROW  %dD6 = %d TO %s, AND EVERY ROUND YOU FOCUS", times, hp, defs[e.kind].name);
    } else snprintf(b, sizeof(b), "%s  %s%s = %d TO %s", rpg::spell(sp).name, times > 1 ? "2X " : "", sheet().spellDiceText(sp).c_str(), hp, defs[e.kind].name);
    rollNote(b, kHit);
    audio::playAt(audio::A_SPELL_HIT, pr.pos);
    damageActor(e, hp * rpg::kHpScale, pr.pos, sp == rpg::SP_MAGIC_MISSILE ? 3.5f : 1.5f);
}

void Game::endFocus() {
    if (magic.focus < 0) return;
    for (auto& e : enemies) { e.heldT = 0; if (e.dotT > 1e6f) e.dotT = 0; }
    magic.focus = -1;
}

// Keeping a spell going asks the casting roll again: every round, and whenever the caster is hurt.
void Game::focusCheck() {
    if (magic.focus < 0) return;
    int sp = magic.focus;
    rpg::Cast roll = sheet().castRoll(sp, dice, magic.conduitT > 0 && magic.conduitTier == rpg::spell(sp).tier ? -1 : 0);
    if (!roll.ok && magic.luck > 0) { --magic.luck; roll = sheet().castRoll(sp, dice); }
    char b[128];
    snprintf(b, sizeof(b), "FOCUS ON %s  D20 %d%+d = %d VS %d  %s", rpg::spell(sp).name, roll.d20, roll.total - roll.d20, roll.total, roll.need, roll.ok ? "HELD" : "BROKEN");
    rollNote(b, roll.ok ? kMagic : kMiss);
    if (roll.ok) return;
    endFocus();
    if (roll.fumble) { lostT[sp] = rpg::kRest; if (hero == HERO_WIZARD) mishap(sp); }
}

void Game::heroHurt() {
    if (magic.hiddenT > 0) { magic.hiddenT = 0; rollNote("YOU ARE SEEN", kMiss); }
    if (magic.focus >= 0) focusCheck();
}

// A wizard who rolls a 1 loses more than the spell. The rules' table of mishaps, kept to what has a meaning here.
void Game::mishap(int sp) {
    Actor& p = player;
    const rpg::SpellInfo& in = rpg::spell(sp);
    const char* what = "";
    switch (dice.die(8)) {
    case 1: {
        int hp = in.tier >= 3 ? dice.dice(2, 6) : dice.die(8);
        what = "MISHAP! THE SPELL EXPLODES IN YOUR HANDS";
        burst(p.pos + vec3(0, 1.3f, 0), 50, vec3(0.8f, 0.3f, 1.0f), 5.f, 6.f, 0.04f, 0.7f);
        if (in.tier >= 3) for (auto& e : enemies) if (e.alive && distance(e.pos, p.pos) < rpg::kNear) damageActor(e, hp * rpg::kHpScale, p.pos, 4.f);
        damageActor(p, hp * rpg::kHpScale, p.pos, 0.f);
        break;
    }
    case 2:
        what = "MISHAP! THE SPELL TURNS ON YOU";
        if (harms(sp)) damageActor(p, sheet().spellRoll(sp, dice) * rpg::kHpScale, p.pos, 0.f);
        else if (sp == rpg::SP_SLEEP || sp == rpg::SP_HOLD_PERSON) ail.stunT = std::max(ail.stunT, 2.f);
        break;
    case 3: what = "MISHAP! A MIND WOUND: THE SPELL IS LONG LOST"; lostT[sp] = 180.f; break;
    case 4: {
        what = "MISHAP! ANOTHER SPELL SLIPS FROM YOUR MIND";
        std::vector<int> others;
        for (int i = 0; i < rpg::SPELL_COUNT; ++i) if (i != sp && sheet().knows(i) && lostT[i] <= 0) others.push_back(i);
        if (!others.empty()) lostT[others[(size_t)(dice.die((int)others.size()) - 1)]] = rpg::kRest;
        break;
    }
    case 5: what = "MISHAP! EVERY LIGHT NEAR YOU GOES OUT"; ail.darkT = std::max(ail.darkT, 10 * rpg::kRound); break;
    case 6:
        what = "MISHAP! YOU SCREAM, AND EVERYTHING HEARS IT";
        for (auto& e : enemies) if (e.alive && distance(e.pos, p.pos) < 30.f) { e.aware = true; e.provoked = true; e.sleepT = 0; }
        break;
    case 7: what = "MISHAP! YOU GLOW: FOES STRIKE TRUER"; magic.glowT = 10 * rpg::kRound; break;
    default: what = "MISHAP! SPELLS OF THIS TIER FALTER"; magic.conduitT = 10 * rpg::kRound; magic.conduitTier = in.tier; break;
    }
    message = what; messageT = 2.5f;
    rollNote(what, kBad);
    if (opt.bot) printf("[cast] %s\n", what);
}

// A creature that sleeps or is held does nothing. Sleep ends when it is hurt (damageActor) or after two minutes.
bool Game::foeHelpless(Actor& a, float dt) {
    if (a.sleepT <= 0 && a.heldT <= 0) return false;
    const ActorDef& def = defs[a.kind];
    if (a.sleepT > 0) { a.sleepT -= dt; a.aware = false; }
    a.attackT = -1; a.draw = 0; a.moveAmount = 0;
    a.vel.x *= 0.8f; a.vel.z *= 0.8f;
    if (!def.flying && !def.swims) moveActor(a, dt);
    if (particles.size() < 3500 && frand() < dt * 3.f)
        particles.push_back({ a.pos + vec3(frand(-0.15f, 0.15f), def.height + 0.1f, frand(-0.15f, 0.15f)), vec3(0, 0.35f, 0), a.sleepT > 0 ? vec3(0.6f, 0.6f, 1.0f) : vec3(1.0f, 0.9f, 0.4f), 1.f, 1.f, 0.03f, 3.f, 0.f });
    return true;
}

// ---------------------------------------------------------------------------
// drawing
// ---------------------------------------------------------------------------
void Game::drawImages() {
    if (magic.images <= 0 || !player.alive) return;
    const int n = std::min(magic.images, 6);
    for (int i = 0; i < n; ++i) {
        float a = time * 0.9f + i * 6.2832f / n;
        Actor ghost = player;
        ghost.pos += vec3(std::sin(a), 0, std::cos(a)) * 0.85f;
        ghost.visualY = player.visualY;
        drawActor(ghost);
    }
}

void Game::drawBar(int fbW, int fbH, float s) {
    const rpg::Sheet& c = sheet();
    char buf[96];
    // the dice log, newest at the bottom
    {
        float y = fbH - 30 * s;
        for (int i = (int)rollLog.size() - 1; i >= 0; --i) {
            float age = time - rollLog[i].born;
            if (age > 9.f) continue;
            float a = clamp((9.f - age) / 2.f, 0.f, 1.f);
            float w = Renderer::textWidth(rollLog[i].text, s);
            r->hudRect(fbW - w - 14 * s, y - 2 * s, w + 8 * s, 11 * s, vec4(0, 0, 0, 0.45f * a));
            r->hudText(fbW - w - 10 * s, y, s, rollLog[i].text, vec4(rollLog[i].color, a));
            y -= 12 * s;
        }
    }
    // passive talents of the calling sit after the keys, without a number
    struct Tile { const char* l0; const char* l1; int key; float cool, coolMax; int state; std::string note; };     // state 0 ready, 1 lost, 2 active, 3 passive
    std::vector<Tile> tiles;
    for (int k = 0; k < (int)bar.size(); ++k) {
        Tile t{ "", "", k + 1, 0, 1, 0, "" };
        if (bar[k].spell >= 0) {
            int sp = bar[k].spell;
            const rpg::SpellInfo& in = rpg::spell(sp);
            t.l0 = in.tile[0]; t.l1 = in.tile[1];
            t.cool = readyT[sp]; t.coolMax = std::max(0.1f, in.recast * c.cooldownScale());
            float left = sp == rpg::SP_MAGE_ARMOR ? magic.armorT : sp == rpg::SP_SHIELD_OF_FAITH ? magic.shieldT : sp == rpg::SP_HOLY_WEAPON ? magic.holyT : sp == rpg::SP_CLEANSING_WEAPON ? magic.cleanseT :
                         sp == rpg::SP_MIRROR_IMAGE ? magic.imagesT : sp == rpg::SP_LIGHT ? magic.lightT : 0.f;
            if (penance[sp]) { t.state = 1; snprintf(buf, sizeof(buf), "%d GP", c.sacrifice(sp)); t.note = buf; }
            else if (lostT[sp] > 0) { t.state = 1; snprintf(buf, sizeof(buf), "LOST %d", (int)std::ceil(lostT[sp])); t.note = buf; }
            else if (magic.focus == sp) { t.state = 2; t.note = "FOCUS"; }
            else if (sp == rpg::SP_BLESS && magic.luck > 0) { t.state = 2; snprintf(buf, sizeof(buf), "LUCK %d", magic.luck); t.note = buf; }
            else if (left > 0) { t.state = 2; if (left >= 100) snprintf(buf, sizeof(buf), "%d MIN", (int)std::ceil(left / 60.f)); else snprintf(buf, sizeof(buf), "%d S", (int)std::ceil(left)); t.note = buf; }
        } else {
            int sk = bar[k].skill;
            t.l0 = kSkillTile[sk][0]; t.l1 = kSkillTile[sk][1];
            t.cool = skillT[sk]; t.coolMax = kSkillRecast[sk];
            if (sk == SK_HIDE && magic.hiddenT > 0) { t.state = 2; snprintf(buf, sizeof(buf), "%d S", (int)std::ceil(magic.hiddenT)); t.note = buf; }
        }
        tiles.push_back(t);
    }
    static char pas[2][16];
    if (hero == HERO_KNIGHT) {
        snprintf(pas[0], sizeof(pas[0]), "SWORD %+d", c.mastery + c.level / 2);
        tiles.push_back({ "MASTERY", pas[0], 0, 0, 1, 3, "" });
        tiles.push_back({ "GRIT", "STR X2", 0, 0, 1, 3, "" });
    } else if (hero == HERO_THIEF) {
        snprintf(pas[0], sizeof(pas[0]), "+%dD4", 1 + c.level / 2 + c.backstabDice);
        bool open = false;
        for (auto& e : enemies) open = open || (e.alive && !e.aware && distance(e.pos, player.pos) < 6.f);
        tiles.push_back({ "BACKSTAB", pas[0], 0, 0, 1, open ? 2 : 3, "" });
    }
    const bool many = tiles.size() > 8;
    const float tw = (many ? 56 : 66) * s, th = 24 * s, gap = 3 * s;
    float x = fbW * 0.5f - (tiles.size() * (tw + gap) - gap) * 0.5f, y = fbH - 29 * s;
    for (auto& t : tiles) {
        vec4 edge = t.state == 1 ? vec4(0.8f, 0.2f, 0.15f, 0.95f) : t.state == 2 ? vec4(0.45f, 0.95f, 0.5f, 0.95f) : t.state == 3 ? vec4(0.45f, 0.4f, 0.3f, 0.9f) : vec4(0.85f, 0.68f, 0.3f, 0.95f);
        r->hudRect(x - s, y - s, tw + 2 * s, th + 2 * s, edge);
        r->hudRect(x, y, tw, th, t.state == 1 ? vec4(0.16f, 0.04f, 0.04f, 0.9f) : vec4(0.05f, 0.045f, 0.04f, 0.88f));
        if (t.cool > 0 && t.state != 1) r->hudRect(x, y, tw * clamp(t.cool / t.coolMax, 0.f, 1.f), th, vec4(0.4f, 0.26f, 0.08f, 0.75f));
        vec4 col = t.state == 1 ? vec4(0.75f, 0.5f, 0.5f, 1) : (t.cool > 0 ? vec4(0.7f, 0.7f, 0.7f, 1) : vec4(1, 1, 1, 1));
        float ts = many ? s * 0.85f : s;
        bool two = t.l1[0] != 0 && t.note.empty();
        if (t.key) { snprintf(buf, sizeof(buf), "%d", t.key % 10); r->hudText(x + 2 * s, y + 2 * s, s, buf, vec4(1, 0.85f, 0.4f, 1)); }
        const char* top = t.l0; std::string low = t.note.empty() ? t.l1 : t.note;
        std::string one = t.l0;
        if (!t.note.empty() && t.l1[0] && one.size() + strlen(t.l1) < 10) one += std::string(" ") + t.l1;     // name on one line when a note takes the other
        if (!t.note.empty()) top = one.c_str();
        float w0 = Renderer::textWidth(top, ts);
        float off = t.key ? 4 * s : 0;
        r->hudText(x + off + (tw - off - w0) * 0.5f, y + (two || !low.empty() ? 4 : 9) * s, ts, top, col);
        if (!low.empty()) r->hudText(x + (tw - Renderer::textWidth(low, ts)) * 0.5f, y + 14 * s, ts, low, t.note.empty() ? col : vec4(edge.r, edge.g, edge.b, 1));
        x += tw + gap;
    }
    // what hangs over the hero
    std::string st;
    if (magic.glowT > 0) st += "GLOWING: FOES STRIKE TRUER   ";
    if (magic.conduitT > 0) { snprintf(buf, sizeof(buf), "TIER %d SPELLS FALTER   ", magic.conduitTier); st += buf; }
    if (magic.luck > 0 && hero != HERO_PRIEST) { snprintf(buf, sizeof(buf), "LUCK %d   ", magic.luck); st += buf; }
    if (heroArmor() != c.armorClass()) { snprintf(buf, sizeof(buf), "ARMOR CLASS %d   ", heroArmor()); st += buf; }
    if (!st.empty()) r->hudText(fbW * 0.5f - Renderer::textWidth(st, s) * 0.5f, y - 12 * s, s, st, vec4(0.8f, 0.9f, 1, 0.95f));
}
