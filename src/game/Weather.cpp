#include "game/Weather.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace weather {

namespace {
struct Spell { const char* name; float cover, rain, wind, minSec, maxSec; };
const Spell kSpell[KindCount] = {
    { "clear",    0.06f, 0.f,   0.12f, 150, 300 },
    { "fair",     0.37f, 0.f,   0.25f, 150, 330 },
    { "overcast", 0.90f, 0.f,   0.42f, 120, 270 },
    { "rain",     0.96f, 0.55f, 0.58f, 120, 270 },
    { "storm",    1.00f, 1.f,   1.00f,  90, 200 },
};
// What follows what (rows: the spell that ends; weights, no spell follows itself).
const float kNext[KindCount][KindCount] = {
    { 0,     1,     0,     0,     0     },
    { 0.35f, 0,     0.65f, 0,     0     },
    { 0,     0.40f, 0,     0.45f, 0.15f },
    { 0,     0.20f, 0.45f, 0,     0.35f },
    { 0,     0,     0.40f, 0.60f, 0     },
};
}

const char* name(int kind) { return kind >= 0 && kind < KindCount ? kSpell[kind].name : "auto"; }
int byName(const char* s) {
    for (int k = 0; k < KindCount; ++k) if (!strcmp(s, kSpell[k].name)) return k;
    return -1;
}
float Sim::coverOf(int kind) { return kSpell[std::clamp(kind, 0, KindCount - 1)].cover; }

float Sim::rnd() {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (float)(rng & 0xFFFFFFu) / 16777216.f;
}

void Sim::start(uint32_t seed, int heldKind) {
    rng = seed * 2654435761u + 0x9E3779B9u;
    if (!rng) rng = 1;
    for (int i = 0; i < 8; ++i) rnd();
    windBase = rnd() * 6.2831853f;
    t = 0; strikes = 0; strikeT = 100; toStrike = 4.f + rnd() * 6.f;
    kind = next = heldKind >= 0 ? heldKind : Fair;
    held = heldKind >= 0;
    left = 120.f + rnd() * 120.f;                    // every journey sets out in fair weather
    const Spell& k = kSpell[kind];
    s = State();
    s.cover = k.cover; s.rain = k.rain; s.wind = s.gust = k.wind; s.wet = k.rain > 0 ? 1.f : 0.f;
    s.windDir = glm::vec2(std::cos(windBase), std::sin(windBase));
}

void Sim::hold(int k) {
    if (k < 0) { held = false; left = 0; return; }
    kind = next = std::clamp(k, 0, KindCount - 1);
    held = true;
}

void Sim::choose() {
    float r = rnd(), acc = 0;
    int pick = Fair;
    for (int k = 0; k < KindCount; ++k) { acc += kNext[kind][k]; if (r < acc) { pick = k; break; } }
    kind = pick;
    left = kSpell[kind].minSec + rnd() * (kSpell[kind].maxSec - kSpell[kind].minSec);
}

// How fast the gust waves cross grass and trees. Josh, 2026-12-20: the first speed did not look natural, half of it.
const float kSwayPace = 0.5f;

void Sim::update(float dt) {
    struck = false;
    if (dt <= 0) return;
    t += dt;
    if (!held && (left -= dt) <= 0) choose();
    const Spell& k = kSpell[kind];
    auto ease = [&](float& v, float to, float seconds) { v += (to - v) * (1.f - std::exp(-dt / seconds)); };
    ease(s.cover, k.cover, 28.f);
    // rain waits for the clouds to close, and stops before they part
    ease(s.rain, s.cover > 0.8f ? k.rain : 0.f, k.rain > s.rain ? 14.f : 9.f);
    if (s.rain < 0.004f && k.rain == 0) s.rain = 0;
    ease(s.wind, k.wind, 20.f);
    s.gust = std::clamp(s.wind * (0.8f + 0.3f * std::sin(t * 0.37f) * std::sin(t * 0.11f + 1.3f) + 0.18f * std::sin(t * 1.3f + 0.7f)), 0.f, 1.2f);
    const float a = windBase + 0.45f * std::sin(t * 0.011f) + 0.12f * std::sin(t * 0.07f);
    s.windDir = glm::vec2(std::cos(a), std::sin(a));
    s.cloudDrift += s.windDir * (0.006f + 0.05f * s.wind) * dt;
    s.cloudDrift -= glm::floor(s.cloudDrift / 8.f) * 8.f;          // the cloud noise repeats every 8
    s.swayPhase = std::fmod(s.swayPhase + dt * kSwayPace * (1.1f + 2.6f * s.gust), 6283.1853f);
    if (s.rain > 0.02f) s.wet = std::min(1.f, s.wet + dt * s.rain / 25.f);
    else s.wet = std::max(0.f, s.wet - dt / 150.f);

    // Lightning: only a storm at its height has it. A strike is two or three flashes within a third of a second.
    strikeT += dt;
    if (kind == Storm && s.rain > 0.8f && (toStrike -= dt) <= 0) {
        toStrike = 4.f + rnd() * 11.f;
        strikeT = 0; ++strikes; struck = true;
        const float b = rnd() * 6.2831853f;
        s.boltDir = glm::vec2(std::cos(b), std::sin(b));
        s.boltShape = rnd() * 40.f;
        pulse[0] = 0; pulse[1] = 0.07f + rnd() * 0.06f; pulse[2] = rnd() < 0.6f ? pulse[1] + 0.08f + rnd() * 0.1f : 100.f;
    }
    float f = 0;
    for (int i = 0; i < 3; ++i) if (strikeT >= pulse[i]) f = std::max(f, (i == 0 ? 1.f : 0.75f) * std::exp(-(strikeT - pulse[i]) * 16.f));
    s.flash = strikeT < 2.f ? f : 0.f;
    s.bolt = strikeT < 2.f ? std::clamp(f * 1.6f - 0.25f, 0.f, 1.f) : 0.f;
}

}
