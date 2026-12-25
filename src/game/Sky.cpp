// Day and night: the clock, where the sun and the moon stand, the colours of the sky by the hour, and the
// sun shadow maps that follow the light across the sky.
//
// The shadow map is baked on the CPU for one light direction and cannot be re-baked every frame. So the light
// the world is drawn with moves in steps: while one map is in use, worker threads bake a second one for where
// the light will stand a little later; when it is complete the picture dissolves from one to the other over a
// few seconds (a fixed dither pattern, so no pixel ever reads both maps), and the next one is begun.
// With the clock standing still (benchmarks, screenshots) nothing of this runs.
#include "game/Game.h"
#include "game/Input.h"
#include "game/GameUtil.h"
#include <GLFW/glfw3.h>
#include <atomic>
#include <cstdio>
#include <thread>

using namespace glm;
using namespace gameutil;

namespace {
const float kNoonAz = -2.45f, kNoonEl = 0.95f;     // where the sun stands at twelve (the fixed sun of the earlier versions)
const float kMinLight = 0.2f;                      // the light never comes in flatter than this (sine of its height)
const int kSunFirstTiles = 5;                     // tiles (6.4 m) around the camera whose shadows are waited for after a jump
const float kStepCos = 0.99905f;                   // a new map is begun once the light has moved 2.5 degrees
const float kFadeSeconds = 2.5f;

vec3 sunAt(float hours) {
    float H = (hours - 12.f) / 24.f * 6.2831853f;
    vec3 noon(std::sin(kNoonAz) * std::cos(kNoonEl), std::sin(kNoonEl), std::cos(kNoonAz) * std::cos(kNoonEl));
    vec3 west(std::cos(kNoonAz), 0, -std::sin(kNoonAz));
    return noon * std::cos(H) + west * std::sin(H);
}
}

// The sun by day, the moon (always full, always opposite the sun) by night.
vec3 Game::orbDirection(float hours) const {
    vec3 d = sunAt(hours);
    return d.y >= 0 ? d : -d;
}

// The direction the world is lit from: the orb's, but never flatter than kMinLight, so that the shadow map
// stays usable at dawn and dusk (the light has faded to nothing by then).
vec3 Game::lightDirection(float hours) const {
    vec3 d = orbDirection(hours);
    if (d.y >= kMinLight) return d;
    vec2 h(d.x, d.z);
    float len = length(h);
    h = len > 1e-4f ? h / len : vec2(std::cos(kNoonAz), -std::sin(kNoonAz));
    float k = std::sqrt(1.f - kMinLight * kMinLight);
    return vec3(h.x * k, kMinLight, h.y * k);
}

void Game::updateSky(float dt) {
    if (actDown(input::CLOCK_BACK)) dayHours -= dt * 2.f;
    if (actDown(input::CLOCK_FWD)) dayHours += dt * 2.f;
    if (!choosing && !sheetOpen && !packOpen && !opt.gallery) dayHours += dt * dayRate;
    updateWeather(choosing || sheetOpen || packOpen ? 0.f : dt);
    while (dayHours >= 24.f) { dayHours -= 24.f; ++dayNumber; }
    while (dayHours < 0.f) { dayHours += 24.f; dayNumber = std::max(1, dayNumber - 1); }

    const float h = sunAt(dayHours).y;                       // sine of the sun's height, negative at night
    const float day = smoothstep(-0.08f, 0.22f, h);
    const float dusk = 1.f - smoothstep(0.f, 0.3f, std::fabs(h));
    const float direct = smoothstep(0.f, 0.2f, std::fabs(h));
    const vec3 sunHigh(2.8f, 2.5f, 2.1f), sunLow(2.7f, 1.3f, 0.5f), moon(0.13f, 0.17f, 0.27f);
    const vec3 sun = mix(sunLow, sunHigh, smoothstep(0.05f, 0.45f, h));
    skyNow.daylight = day;
    skyNow.night = 1.f - smoothstep(-0.2f, 0.f, h);
    skyNow.sunColor = (h >= 0 ? sun : moon) * direct;
    skyNow.orbColor = h >= 0 ? sun : vec3(0.5f, 0.56f, 0.66f);
    skyNow.sky = mix(vec3(0.008f, 0.014f, 0.04f), vec3(0.30f, 0.50f, 0.95f), day);
    skyNow.horizon = mix(vec3(0.010f, 0.015f, 0.032f), vec3(0.50f, 0.60f, 0.70f), day) + vec3(0.5f, 0.2f, 0.04f) * dusk * (0.25f + 0.75f * day);
    skyNow.cloud = mix(vec3(0.03f, 0.04f, 0.07f), vec3(1.f), day) * mix(vec3(1.f), vec3(1.25f, 0.8f, 0.6f), dusk);
    skyNow.orbDir = orbDirection(dayHours);

    // The weather's hand in it. Cloud that closes the sky turns it grey and, with rain in it, dark; the sun
    // itself is not dimmed here: the land lies in the shadow of the very clouds the sky shows (cloudShade in
    // the shaders), so under a closed sky no sun is left and under scattered clouds their shadows travel.
    const weather::State& w = wx.s;
    const float lid = smoothstep(0.45f, 0.95f, w.cover), heavy = lid * w.rain;
    const vec3 lidSky = mix(vec3(0.006f, 0.008f, 0.012f), mix(vec3(0.40f, 0.44f, 0.50f), vec3(0.13f, 0.15f, 0.19f), w.rain), day);
    const vec3 lidLow = mix(vec3(0.008f, 0.010f, 0.014f), mix(vec3(0.50f, 0.53f, 0.57f), vec3(0.19f, 0.21f, 0.25f), w.rain), day);
    skyNow.sky = mix(skyNow.sky, lidSky, lid);
    skyNow.horizon = mix(skyNow.horizon, lidLow, lid);
    skyNow.cloud *= mix(1.f, 0.8f, lid) * mix(1.f, 0.4f, heavy);
    skyNow.sunColor *= 1.f - 0.5f * heavy;
    skyNow.stars = skyNow.night * (1.f - lid);
    if (w.flash > 0) {                        // lightning lights the whole sky, and through it the land
        skyNow.sky += vec3(0.8f, 0.9f, 1.2f) * w.flash;
        skyNow.horizon += vec3(0.7f, 0.78f, 1.0f) * w.flash;
        skyNow.cloud += vec3(2.f) * w.flash;
    }
}

// ---------------------------------------------------------------------------
// the weather
// ---------------------------------------------------------------------------
void Game::updateWeather(float dt) {
    static const bool log = getenv("VX_WEATHER") != nullptr;
    if (actPressed(input::WEATHER)) {             // K: hold the next kind of weather; after the storm, let it run again
        const int k = !wx.held ? weather::Clear : (wx.kind + 1 < weather::KindCount ? wx.kind + 1 : -1);
        wx.hold(k);
        static const char* nm[] = { "CLEAR", "FAIR", "OVERCAST", "RAIN", "STORM" };
        message = k < 0 ? "WEATHER: AS IT COMES" : std::string("WEATHER: ") + nm[k];
        messageT = 2.5f;
    }
    const int before = wx.kind;
    wx.update(dt);
    if (log && wx.kind != before) printf("[weather] day %d %02d:%02d %s -> %s for %.0f s\n", dayNumber, (int)dayHours, (int)(std::fmod(dayHours, 1.f) * 60.f), weather::name(before), weather::name(wx.kind), wx.left);
    if (log && wx.struck) printf("[weather] lightning strike %d\n", wx.strikes);
    if (log && std::fmod(time, 10.f) < dt) printf("[weather] t=%.0f %s cover %.2f rain %.2f wind %.2f gust %.2f wet %.2f\n", time, weather::name(wx.kind), wx.s.cover, wx.s.rain, wx.s.wind, wx.s.gust, wx.s.wet);
    static const bool boltHook = getenv("VX_BOLT") != nullptr;      // test hook: a bolt that stays, for pictures
    if (boltHook) { wx.s.bolt = 1.f; wx.s.flash = 0.35f; wx.s.boltDir = normalize(vec2(camFwd.x, camFwd.z) + vec2(1e-4f)); wx.s.boltShape = 7.f; }
    rainSplashes(dt);
}

// Where rain meets the ground near the hero, a few drops leap up again.
void Game::rainSplashes(float dt) {
    if (wx.s.rain < 0.05f || dt <= 0 || !world) return;
    const vec3 c = (overrideCam || flyMode) ? camPos + camFwd * 4.f : player.pos;
    int n = (int)(wx.s.rain * 260.f * dt + frand());
    for (int i = 0; i < n && particles.size() < 3000; ++i) {
        const float a = frand(0.f, 6.2831853f), d = 9.f * std::sqrt(frand());
        RayHit h = world->raycast(c + vec3(std::cos(a) * d, 14.f, std::sin(a) * d), vec3(0, -1, 0), 26.f, false);
        if (!h.hit || matWater(h.mat)) continue;
        particles.push_back({ h.pos + vec3(0, 0.03f, 0), vec3(frand(-0.5f, 0.5f), frand(0.7f, 1.4f), frand(-0.5f, 0.5f)), vec3(0.55f, 0.62f, 0.70f), frand(0.14f, 0.26f), 0.26f, frand(0.011f, 0.018f), 0, 9.f });
    }
}

// ---------------------------------------------------------------------------
// the shadow maps
// ---------------------------------------------------------------------------
// Blocking, on all cores (the start, after a jump across the land, after hours that went by at once): the tiles within
// `around` of the camera's, or the whole window. updateSunMaps bakes the others, nearest first; until they are in,
// the land out there has the sky's light but casts no shadows, as it always has beyond the window.
void Game::bakeSunWindow(int which, int around) {
    SunShadowMap& m = sunMaps[which];
    r->setSunMap(which, m);
    std::vector<ivec2> list;
    m.wanted(list);
    const ivec2 mid = m.center >> 8;
    list.erase(std::remove_if(list.begin(), list.end(), [&](ivec2 t) { return std::max(std::abs(t.x - mid.x), std::abs(t.y - mid.y)) > around; }), list.end());
    const size_t chunk = 96;
    const int threads = std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::vector<float>> out(chunk);
    for (size_t base = 0; base < list.size(); base += chunk) {
        const size_t n = std::min(chunk, list.size() - base);
        std::atomic<size_t> next{0};
        auto work = [&]() { for (size_t i; (i = next.fetch_add(1)) < n;) m.bakeTile(*world, list[base + i], out[i]); };
        std::vector<std::thread> th;
        for (int i = 0; i < threads; ++i) th.emplace_back(work);
        for (auto& t : th) t.join();
        for (size_t i = 0; i < n; ++i) {
            ivec2 t = list[base + i];
            m.markBaked(t);
            r->updateSunMap(which, ivec4(t * SunShadowMap::TILE, (t + 1) * SunShadowMap::TILE), out[i].data());
        }
    }
    ivec2 t0, t1;
    m.window(t0, t1);
    m.complete = true;
    for (int y = t0.y; y <= t1.y; ++y) for (int x = t0.x; x <= t1.x; ++x) if (m.missing(ivec2(x, y))) m.complete = false;
}

// A fresh map for the light as it stands now, around a place; whatever was being baked is dropped.
void Game::resetSunMaps(vec3 around) {
    for (auto& t : sunTiles) t.done.get();
    sunTiles.clear();
    sunQueue.clear();
    if (sunBack && getenv("VX_SUN")) printf("[sun] far jump: the next shadow map is dropped\n");
    sunBack = false; sunFade = 0;
    SunShadowMap& m = sunMaps[sunFront];
    m.init(*world, lightDirection(dayHours));
    m.center = m.texelOf(around * VOXELS_PER_METER);
    bakeSunWindow(sunFront, stream->cfg.waitSketches ? m.tiles() : kSunFirstTiles);      // pictures and measurements want all of it
}

void Game::updateSunMaps(float dt) {
    const int back = sunFront ^ 1;
    // tiles the workers have finished
    for (size_t i = 0; i < sunTiles.size();) {
        SunTile& t = sunTiles[i];
        if (t.done.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++i; continue; }
        std::vector<float> texels = t.done.get();
        SunShadowMap& m = sunMaps[t.which];
        if (t.gen == m.gen && (t.which == sunFront || sunBack)) {
            m.markBaked(t.tile);
            if (t.epoch != sunEpoch) m.slotState[m.slot(t.tile)] = 2;       // the land changed while it was baking
            r->updateSunMap(t.which, ivec4(t.tile * SunShadowMap::TILE, (t.tile + 1) * SunShadowMap::TILE), texels.data());
        }
        sunTiles.erase(sunTiles.begin() + i);
    }
    SunShadowMap& F = sunMaps[sunFront];
    SunShadowMap& B = sunMaps[back];
    // begin the next map once the light has moved on
    if (!sunBack && F.complete && dot(lightDirection(dayHours), F.s) < kStepCos) {
        bool flying = false;
        for (auto& j : sunTiles) flying |= j.which == back;
        if (!flying) {
            // aim at where the light will stand when this map has been in use for a little while
            float lead = dayRate * (sunBakeSeconds + kFadeSeconds + 3.f);
            if (actDown(input::CLOCK_BACK) || actDown(input::CLOCK_FWD)) lead = 0;
            B.init(*world, lightDirection(dayHours + lead));
            B.center = B.texelOf(camPos * VOXELS_PER_METER);
            r->setSunMap(back, B);
            sunBack = true; sunBakeStart = time;
            if (getenv("VX_SUN")) printf("[sun] %02d:%02d next shadow map begun\n", (int)dayHours, (int)(std::fmod(dayHours, 1.f) * 60.f));
        }
    }
    bool changed = false;
    for (int k = 0; k < 2; ++k) {
        if (k == 1 && !sunBack) break;
        SunShadowMap& m = k == 0 ? F : B;
        m.center = m.texelOf(camPos * VOXELS_PER_METER);
        for (int reg : stream->changed) {
            const WorldStream::Region& R = stream->regions[reg];
            if (R.state != WorldStream::Loaded) continue;        // land that left keeps its finer shadows until the tile is reused
            m.invalidateBox(vec3(R.c0) * (float)COARSE_VOX, vec3(R.c1) * (float)COARSE_VOX);
            changed = true;
        }
        for (int reg : stream->sketchedLate) {       // far land that was drawn in blocks until now: its shadows follow its sketches
            const WorldStream::Region& R = stream->regions[reg];
            m.invalidateBox(vec3(R.c0) * (float)COARSE_VOX, vec3(R.c1) * (float)COARSE_VOX);
            changed = true;
        }
    }
    if (changed) ++sunEpoch;
    // The map in use is kept fresh first, but it may not take every worker: while new land keeps arriving
    // (a fast flight) the next map would otherwise never be finished and the shadows would fall behind the sun.
    const size_t maxJobs = (size_t)clamp((int)std::thread::hardware_concurrency() / 2, 2, 4);
    for (int k = 0; k < 2; ++k) {
        if (k == 1 && !sunBack) break;
        const int which = k == 0 ? sunFront : back;
        SunShadowMap& m = sunMaps[which];
        std::vector<ivec2> want;
        m.wanted(want);
        bool flyingAny = false;
        for (auto& j : sunTiles) flyingAny |= j.which == which;
        // the map in use is whole once nothing is missing: tiles that are only out of date still serve
        if (k == 0 && !m.complete) { m.complete = true; for (ivec2 t : want) if (m.missing(t)) { m.complete = false; break; } }
        if (want.empty() && !flyingAny) {
            if (k == 1 && !m.complete && sunFade <= 0) {         // the next map is ready: start the dissolve
                sunFade = 1e-4f;
                sunBakeSeconds = mix(sunBakeSeconds, time - sunBakeStart, 0.5f);
                if (getenv("VX_SUN")) printf("[sun] %02d:%02d next shadow map baked in %.1f s, light moved %.2f degrees\n", (int)dayHours, (int)(std::fmod(dayHours, 1.f) * 60.f), time - sunBakeStart, degrees(std::acos(std::min(1.f, dot(F.s, B.s)))));
            }
            m.complete = true;
        }
        const size_t limit = (k == 0 && sunBack) ? maxJobs / 2 : maxJobs;
        while (sunTiles.size() < limit && !want.empty()) {
            ivec2 t = want.back(); want.pop_back();
            bool flying = false;
            for (auto& j : sunTiles) flying |= j.which == which && j.tile == t;
            if (flying) continue;
            const VoxelWorld* w = world;
            SunShadowMap copy = m;                               // a few kilobytes: the job never looks at the live one
            sunTiles.push_back({ which, m.gen, t, sunEpoch, std::async(std::launch::async, [w, copy, t]() { std::vector<float> out; copy.bakeTile(*w, t, out); return out; }) });
        }
    }
    // the dissolve to the next map, and the swap at its end
    if (sunFade > 0) {
        sunFade += dt / kFadeSeconds;
        static const bool hold = getenv("VX_SUN_HOLD") != nullptr;      // test hook: stay half way through the dissolve
        if (hold) sunFade = std::min(sunFade, 0.5f);
        if (sunFade >= 1.f) {
            sunFront = back; sunBack = false; sunFade = 0;
            sunQueue.clear();                  // those rectangles were the old map's; the new one was told of the changes too
        }
    }
}

// Land that was cut, burned or broken: the shadows around it are redone a slice per frame.
void Game::refreshSunRects() {
    SunShadowMap& F = sunMaps[sunFront];
    if (sunBack && !destruction.changed.empty()) {
        for (auto& c : destruction.changed) sunMaps[sunFront ^ 1].invalidateBox(vec3(c) - vec3(c.w), vec3(c) + vec3(c.w));
        ++sunEpoch;
    }
    for (auto& c : destruction.changed) sunQueue.push_back({ F.rectFor(vec3(c), c.w), -1 });
    destruction.changed.clear();
    int texels = 24000;
    std::vector<float> rows;
    while (!sunQueue.empty() && texels > 0) {
        SunJob& j = sunQueue.front();
        if (j.row < 0) j.row = j.rect.y;
        int wdt = std::max(1, j.rect.z - j.rect.x);
        int n = std::max(1, std::min(j.rect.w - j.row, texels / wdt));
        F.rebakeRows(*world, j.rect, j.row, j.row + n, rows);
        r->updateSunMap(sunFront, ivec4(j.rect.x, j.row, j.rect.z, std::min(j.rect.w, j.row + n)), rows.data());
        texels -= n * wdt;
        j.row += n;
        if (j.row >= j.rect.w) sunQueue.erase(sunQueue.begin());
    }
}
