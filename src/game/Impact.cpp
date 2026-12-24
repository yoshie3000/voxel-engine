// How a blow feels. All of this is only seen: where bodies stand, who is hit and for how much is settled elsewhere
// (updatePlayer, updateEnemy, heroStrikes, damageActor), and nothing here is read back by those rules.
//   - the picture of a blow that lands stands still for a moment, for the striker and for the struck (Feel::hold),
//     and then catches up with the game's own clock, which never stopped;
//   - the struck body flashes, is thrown over the way the blow went and swings back (Feel::tilt);
//   - the slain topple away from the blow, faster and faster, and bounce as they land (fallOf);
//   - blades leave a streak along the arc they really travelled (drawTrails);
//   - the view is jolted (Game::jolt). The hero still aims along the unjolted view. A switch in the graphics menu.
#include "game/Game.h"
#include "game/GameUtil.h"
#include "render/Renderer.h"
#include <algorithm>
#include <cmath>

using namespace glm;
using namespace gameutil;

namespace {
float frand(float a, float b) { static uint32_t s = 91173u; s = s * 1664525u + 1013904223u; return a + (b - a) * (float)(s >> 8) / 16777216.f; }
vec3 flatDir(vec3 d, vec3 other) { d.y = 0; const float l = length(d); return l > 1e-3f ? d / l : other; }
// A spring that comes back past its rest once and settles: about a third of a second in all.
void spring(float& x, float& v, float dt, float stiff, float damp) {
    for (float left = dt; left > 1e-5f; left -= 1.f / 240.f) { const float h = std::min(left, 1.f / 240.f); v += (-stiff * x - damp * v) * h; x += v * h; }
}
bool bodyBlow(const ActorDef& d) { return !d.ranged && d.meleeRange > 0; }
}

// Seconds into its blow that a figure is shown at (below 0: none).
float Game::blowTime(const Actor& a) const { return a.feel.on ? a.feel.blowT : a.attackT; }

// How far over the slain have gone: 0 standing, 1 lying. The body tips slowly, then falls, and bounces once.
float Game::fallOf(const Actor& a) const {
    if (a.alive) return 0;
    const float t = (a.feel.on ? a.feel.fallT : a.deathT) / kFallTime;
    if (t < 1.f) return std::pow(std::max(t, 0.f), 2.2f);
    const float b = (t - 1.f) / 0.45f;
    return b < 1.f ? 1.f - 0.09f * std::sin(3.14159f * b) * (1.f - 0.5f * b) : 1.f;
}

// The turn of a falling body in its own frame, away from the blow that felled it (backward if it is not known).
mat4 Game::fallTurn(const Actor& a, float angle) const {
    vec3 p = a.feel.push;
    if (!a.feel.on || dot(p, p) < 0.5f) return rotX(-angle);
    const float c = std::cos(a.yaw), s = std::sin(a.yaw);
    p = vec3(p.x * c - p.z * s, 0, p.x * s + p.z * c);
    return rotate(mat4(1), angle, normalize(vec3(p.z, 0, -p.x)));
}

vec4 Game::hurtTint(const Actor& a) const {
    if (a.feel.on && a.feel.flash > 0) return vec4(1.1f, 0.92f, 0.70f, (fpView() ? 0.22f : 0.4f) * a.feel.flash);
    return vec4(0.5f, 0.05f, 0.03f, clamp(a.hurtT * 1.8f, 0.f, 0.4f));
}

// What being struck does to a two-legged pose: bent the way the blow went, turned, the head left behind, arms flung out.
Game::Flinch Game::flinchOf(const Actor& a) const {
    Flinch f;
    if (!a.feel.on) { f.lean = -a.hurtT * 1.2f; return f; }
    const float along = dot(a.feel.push, yawDir(a.yaw));                      // 1: struck from behind, -1 from the front
    f.lean = a.feel.tilt * along * 1.15f;
    f.twist = a.feel.turn;
    f.head = -f.lean * 0.7f;
    f.arms = clamp(std::fabs(a.feel.tilt) * 1.7f, 0.f, 0.9f);
    return f;
}

// Where a figure is drawn from where it stands: still held at the spot it was struck on, tipped by the blow, or
// carried forward by the weight of its own.
mat4 Game::placeOf(const Actor& a, const ActorDef& d) const {
    const Feel& f = a.feel;
    if (!f.on || (&a == &player && fpView())) return mat4(1);
    vec3 off = f.slide;
    if (f.held > 0) off += cross(UP, f.push) * (0.016f * f.power * std::sin(f.shiver * 95.f));
    const float t = blowTime(a);
    if (t >= 0 && a.alive && bodyBlow(d) && !a.shooting) {
        const Strike s = strikeAt(t / d.attackTime, d.attackHit / d.attackTime);
        const float reach = d.hero == HERO_WIZARD ? 0.06f : (d.body >= 0 && d.body != rpg::B_BIPED ? 0.32f : 0.19f);
        off += yawDir(a.yaw) * (reach * clamp(d.height / 1.8f, 0.4f, 1.5f) * (s.hit * (0.75f + 0.25f * s.through) - 0.35f * s.draw));
    }
    const bool biped = d.body < 0 || d.body == rpg::B_BIPED;
    const float lean = f.tilt * (biped && !d.flying && a.alive ? 0.4f : 0.8f) * (1.f - fallOf(a));
    if (dot(off, off) < 1e-9f && std::fabs(lean) < 1e-4f) return mat4(1);
    const vec3 at(a.pos.x, d.flying || d.swims ? a.pos.y : a.visualY, a.pos.z);
    mat4 m = translate(mat4(1), at + off);
    if (std::fabs(lean) > 1e-4f) m = m * rotate(mat4(1), lean, normalize(vec3(f.push.z, 0, -f.push.x) + vec3(1e-6f, 0, 0)));
    return m * translate(mat4(1), -at);
}

// A push to the view: `along` is where the blow goes, `size` about 1 for an ordinary hit.
void Game::jolt(vec3 along, float size) {
    if (!gfx.hitKick || overrideCam || flyMode) return;
    const vec3 f = camFwd, rt = normalize(cross(f, UP) + vec3(1e-6f, 0, 0));
    const float side = dot(along, rt), up = along.y;
    kick.yawV += -side * size * 0.32f + frand(-0.04f, 0.04f) * size;
    kick.pitchV += (up * 0.5f - 0.10f) * size + frand(-0.03f, 0.03f) * size;
    kick.zoomV += size * 38.f;
    kick.shake = std::min(1.6f, std::max(kick.shake, size * 0.5f));
}

// The shown blow is stopped at the moment it lands.
void Game::holdBlow(Actor& a, float seconds) {
    if (a.attackT < 0) return;
    a.feel.blowT = defs[a.kind].attackHit;
    a.feel.blowWas = a.attackT;
    a.feel.hold = std::max(a.feel.hold, seconds);
}

// The hero's own blow has reached a foe.
void Game::blowLanded(const Actor& e, bool crit) {
    const float weight = hero == HERO_PRIEST ? 1.45f : hero == HERO_THIEF ? 0.6f : 1.f;
    const bool slain = !e.alive;
    holdBlow(player, (slain ? 0.115f : crit ? 0.125f : 0.07f) * std::min(weight, 1.3f));
    const float s = player.attackSide > 0 ? 0.35f : -1.f;      // the way the weapon goes across the view (meleeBlow)
    const vec3 rt = cross(yawDir(player.yaw), UP);
    jolt(hero == HERO_THIEF ? yawDir(player.yaw) * 0.6f + rt * (player.attackSide > 0 ? -0.5f : 0.5f)
       : hero == HERO_PRIEST ? vec3(0, -1.f, 0) : rt * -s + vec3(0, player.attackSide > 0 ? -0.8f : 0.f, 0),
         weight * (crit ? 1.9f : slain ? 1.6f : 1.f));
}

// A blow or a missile has reached a body. from: where it came from; knock: how hard it pushes.
void Game::struck(Actor& a, float dmg, vec3 from, float knock, int foeKind) {
    const ActorDef& d = defs[a.kind];
    Feel& f = a.feel;
    const bool blow = knock > 0.1f && dot(vec2(a.pos.x - from.x, a.pos.z - from.z), vec2(a.pos.x - from.x, a.pos.z - from.z)) > 1e-4f;
    const bool slain = a.hp <= 0;
    f.push = blow ? flatDir(a.pos - from, -yawDir(a.yaw)) : -yawDir(a.yaw);
    const float size = clamp(1.9f / std::max(d.height, 0.3f), 0.35f, 1.35f);       // a troll hardly gives way
    f.power = !blow ? 0.3f : clamp(0.6f + 1.2f * dmg / std::max(d.maxHp, 1.f), 0.6f, 1.5f);
    const float swing = f.power * size;
    if (dmg > 0) {
        // the first frame already shows the body knocked over; the rest of the way it swings
        f.tilt = std::max(f.tilt, 0.17f * swing); f.tiltV = 3.4f * swing;
        const float s = frand(0.f, 1.f) < 0.5f ? -1.f : 1.f;
        f.turn = 0.16f * s * swing; f.turnV = 3.f * s * swing;
        f.flash = blow ? 1.f : 0.f;
    }
    if (slain) { f.fallT = 0; f.landed = false; f.blowT = -1; f.hold = 0; }
    if (!blow || dmg <= 0) return;
    f.held = std::max(f.held, slain ? 0.10f : 0.045f + 0.035f * f.power); f.shiver = 0; f.at = a.pos;

    // chips of the body fly on the way the blow went; a few sparks mark the spot for an instant
    const vec3 at = a.pos + vec3(0, d.height * (d.flying ? 0.5f : 0.62f), 0) - f.push * (d.radius * 0.75f);
    for (int i = 0; i < 7 && particles.size() < 3900; ++i) {
        const vec3 v = normalize(vec3(frand(-1, 1), frand(-0.6f, 1), frand(-1, 1)) + vec3(1e-4f)) * frand(3.f, 7.5f) + f.push * 2.f;
        particles.push_back({ at, v, vec3(1.0f, 0.86f, 0.6f), frand(0.05f, 0.11f), 0.11f, frand(0.014f, 0.03f), 6.f, 0.f });
    }
    if (&a == &player) {
        const float hard = clamp(2.4f * dmg / std::max(d.maxHp, 1.f), 0.5f, 1.8f);
        jolt(f.push, 1.1f + hard);
        if (foeKind != kNoRoll) for (auto& e : enemies)        // whoever struck it: its blow stops on the hero
            if (e.alive && e.kind == foeKind && e.attackT >= 0 && distance(e.pos, from) < 0.01f) { holdBlow(e, defs[e.kind].height > 2.3f ? 0.11f : 0.06f); break; }
    }
}

// A blow that found only the air or the armor: whoever it was meant for sways out of its way.
void Game::swayed(Actor& a, vec3 from) {
    Feel& f = a.feel;
    f.push = flatDir(a.pos - from, -yawDir(a.yaw)); f.power = 0.4f;
    const float size = clamp(1.9f / std::max(defs[a.kind].height, 0.3f), 0.35f, 1.f);
    f.tiltV = std::max(f.tiltV, 2.1f * size); f.turnV += (a.attackSide > 0 ? 1.4f : -1.4f) * size;
}

void Game::feelActor(Actor& a, const ActorDef& d, float dt) {
    Feel& f = a.feel;
    f.on = true;
    // ---- the blow it is dealing: shown on a clock of its own that stops when the blow lands and then makes up for it ----
    if (!a.alive || a.rollT >= 0 || a.shooting || d.ranged) { f.blowT = a.shooting || d.ranged ? a.attackT : -1.f; f.hold = 0; }
    else if (a.attackT >= 0) {
        if (f.blowWas < 0 || a.attackT < f.blowWas) {
            f.blowT = a.attackT; f.hold = f.stood = 0;
            // how tall is what it strikes at
            float tall = &a == &player || a.kind == AK_PLAYER ? d.height : defs[AK_PLAYER].height, best = 3.5f;
            if (a.kind == AK_PLAYER) for (auto& e : enemies) {
                const vec3 to = e.pos - a.pos;
                if (e.alive && !e.removed && length(to) < best && dot(flatDir(to, UP), yawDir(a.yaw)) > 0.35f) { best = length(to); tall = defs[e.kind].flying ? 1.8f : defs[e.kind].height; }
            }
            f.low = clamp((d.height - tall) / d.height * 1.7f, -0.5f, 1.f);
        }
        else if (f.hold > 0) { f.hold -= dt; f.stood += dt; }
        else f.blowT = std::min(a.attackT, f.blowT + dt + (a.attackT - f.blowT) * std::min(1.f, dt * 9.f));
        // the ground shakes where a giant's blow comes down
        if (d.height > 2.3f && f.blowWas >= 0 && f.blowWas < d.attackHit && a.attackT >= d.attackHit) {
            const float far = distance(a.pos, player.pos);
            if (far < 10.f && &a != &player) jolt(vec3(0, -1, 0), 1.7f * (1.f - far / 10.f));
        }
    } else if (f.blowT >= 0) {
        if (f.blowT < d.attackHit) f.blowT = -1;              // called off before it landed
        else if (f.hold > 0) { f.hold -= dt; f.stood += dt; }
        else if ((f.blowT += dt * 1.3f) >= d.attackTime) f.blowT = -1;
    }
    f.blowWas = a.attackT;
    // ---- what it has taken ----
    f.flash = std::max(0.f, f.flash - dt * 15.f);
    if (f.held > 0) {
        f.held -= dt; f.shiver += dt;
        f.slide = f.at - a.pos; f.slide.y = 0;
        const float l = length(f.slide);
        if (l > 0.6f) f.slide *= 0.6f / l;
    } else {
        f.slide *= std::exp(-dt * 15.f);
        spring(f.tilt, f.tiltV, dt, 170.f, 14.f);
        spring(f.turn, f.turnV, dt, 170.f, 15.f);
        if (!a.alive) f.fallT += dt;
    }
    if (a.alive) { f.fallT = 0; f.landed = false; }
    else if (!f.landed && f.fallT >= kFallTime) {             // it hits the ground
        f.landed = true;
        if (!d.swims && distance(a.pos, camPos) < 40.f) {
            const vec3 g = a.pos + (d.flying ? vec3(0) : f.push * (d.height * 0.45f)) + vec3(0, 0.08f, 0);
            const ivec3 v = ivec3(floor((a.pos - vec3(0, 0.04f, 0)) * VOXELS_PER_METER));
            const uint8_t m = world->get(v.x, v.y, v.z);
            const vec3 dust = m ? mix(materials()[m].albedo, vec3(0.3f, 0.27f, 0.22f), 0.5f) : vec3(0.3f, 0.27f, 0.22f);
            burst(g, clamp((int)(d.height * 12.f), 6, 44), dust, 1.6f + 0.6f * d.height, 0, 0.022f + 0.008f * d.height, 0.6f);
            const float near = 1.f - distance(a.pos, player.pos) / 12.f;
            if (near > 0 && d.height > 1.2f) jolt(vec3(0, -1, 0), near * clamp(d.height * 0.3f, 0.3f, 2.f));
        }
    }
}

// Once a frame, after the game has moved everything.
void Game::updateImpact(float dt) {
    if (opt.gallery || choosing) return;
    feelActor(player, defs[AK_PLAYER], dt);
    if (partyOn) for (int h = 0; h < HERO_COUNT; ++h) if (h != hero) feelActor(heroActor(h), seatDef[h], dt);
    for (auto& e : enemies) feelActor(e, defs[e.kind], dt);
    spring(kick.yaw, kick.yawV, dt, 420.f, 26.f);
    spring(kick.pitch, kick.pitchV, dt, 420.f, 26.f);
    spring(kick.zoom, kick.zoomV, dt, 420.f, 30.f);
    kick.shake *= std::exp(-dt * 11.f);
    if (!gfx.hitKick) kick = Kick();
}

// The view as it is drawn, jolted. camPos and camFwd stay as they are: the hero aims along them.
void Game::joltedView(vec3& fwd, float& fovDeg) const {
    const float far = std::max(combat.camK, old.k) > 0.5f ? 0.35f : 1.f;      // seen from above a jolt moves the whole field
    if (std::fabs(kick.yaw) + std::fabs(kick.pitch) + std::fabs(kick.zoom) + kick.shake < 1e-4f) return;
    const float n = kick.shake * 0.0045f;
    const float yaw = clamp(kick.yaw + n * std::sin(time * 71.f) , -0.07f, 0.07f) * far, pitch = clamp(kick.pitch + n * std::sin(time * 83.f + 1.3f), -0.07f, 0.07f) * far;
    const vec3 rt = normalize(cross(fwd, UP) + vec3(1e-6f, 0, 0));
    fwd = normalize(vec3(rotate(mat4(1), yaw, UP) * rotate(mat4(1), pitch, rt) * vec4(fwd, 0)));
    fovDeg -= clamp(kick.zoom, -2.f, 3.f) * far;
}

// The streaks blades leave: the figure is posed again at moments just past, without being drawn, and the places its
// weapon passes through are joined. So the arc is the true one however few frames a second there are.
void Game::drawTrails() {
    auto streak = [&](const Actor& a, const ActorDef& d) {
        const float t = blowTime(a);
        if (t < 0 || !a.alive || a.shooting || !bodyBlow(d) || d.weapon < 0 || a.unarmed || d.hero == HERO_WIZARD || distance(a.pos, camPos) > 26.f) return;
        if (d.body >= 0 && d.body != rpg::B_BIPED) return;
        const float hit = d.attackHit, start = hit * kStrikeFrom, end = hit + (d.attackTime - hit) * kThroughTo;
        const float span = clamp((hit - start) * 0.75f, 0.045f, 0.10f), from = std::max(start, t - span - 0.12f), to = std::min(t, end);
        if (to - from < 0.002f) return;
        const bool left = d.hero == HERO_THIEF && a.attackSide < 0;
        const int mesh = left ? d.offItem : d.weapon;
        const float tip = r->meshTop(mesh);
        if (tip < 0.1f) return;
        // (the oldest stretch has faded out altogether: it is drawn on so that the temporal pass lets go of the streak there)
        const int N = 24;
        std::vector<Renderer::TrailVert> v;
        Actor c = a; c.feel.on = true; c.shooting = false;
        vec3 pi(0), po(0); float pa = 0; bool have = false;
        const float power = d.hero == HERO_THIEF ? 0.32f : 0.44f;
        for (int i = 0; i <= N; ++i) {
            const float q = mix(from, to, (float)i / N);
            c.feel.blowT = q;
            r->watched.clear(); r->watching = true;
            drawActor(c, d);
            r->watching = false;
            const mat4* m = nullptr;
            for (auto& w : r->watched) if (w.first == mesh) { m = &w.second; if (!left) break; }
            if (!m) return;
            const vec3 in = vec3(*m * vec4(0, tip * 0.6f, 0, 1)), out = vec3(*m * vec4(0, tip, 0, 1));
            const float age = clamp((t - q + (q <= hit ? a.feel.stood : 0.f)) / span, 0.f, 1.f), al = power * (1.f - age) * (1.f - age);
            if (have) {
                const Renderer::TrailVert A{ pi, 0.f }, B{ po, pa }, C{ in, 0.f }, D{ out, al };
                v.insert(v.end(), { A, B, C, C, B, D });
            }
            pi = in; po = out; pa = al; have = true;
        }
        const vec4 L = light->sample(a.pos + vec3(0, 1.2f, 0));
        r->drawTrail(v, skyNow.horizon * (1.5f * L.a) + vec3(L) * 1.1f + vec3(0.035f));
    };
    if (!choosing) streak(player, defs[AK_PLAYER]);
    if (partyOn && !choosing) for (int h = 0; h < HERO_COUNT; ++h) if (h != hero) streak(heroActor(h), seatDef[h]);
    for (auto& e : enemies) if (!e.removed && time - e.seenT < 0.3f) streak(e, defs[e.kind]);
}
