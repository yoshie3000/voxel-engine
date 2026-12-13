// The weather on its own: six hours of it for a few seeds, checked for the rules it promises.
#include "game/Weather.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

int main() {
    using namespace weather;
    float secs[KindCount] = {0};
    int strikes = 0;
    for (uint32_t seed : { 7u, 1337u, 42u, 2026u }) {
        Sim w; w.start(seed);
        CHECK(w.kind == Fair && w.s.rain == 0);
        Sim twin; twin.start(seed);
        const float dt = 1.f / 30.f;
        int last = w.kind;
        for (int i = 0; i < 6 * 3600 * 30; ++i) {
            w.update(dt); twin.update(dt);
            const State& s = w.s;
            secs[w.kind] += dt;
            CHECK(s.cover >= 0 && s.cover <= 1 && s.rain >= 0 && s.rain <= 1 && s.wet >= 0 && s.wet <= 1);
            CHECK(s.gust >= 0 && s.gust <= 1.2f && s.flash >= 0 && s.flash <= 1 && s.bolt >= 0 && s.bolt <= 1);
            CHECK(std::fabs(glm::length(s.windDir) - 1.f) < 1e-3f);
            if (s.rain > 0.05f) CHECK(s.cover > 0.6f);              // no rain from an open sky
            if (w.struck) { CHECK(w.kind == Storm && s.rain > 0.8f); ++strikes; }
            if (s.flash > 0.01f) CHECK(s.cover > 0.8f);
            if (w.kind != last) { CHECK(std::abs(w.kind - last) <= 2); last = w.kind; }     // no leap from clear sky to storm
            if (fails > 20) return 1;
        }
        CHECK(twin.s.cover == w.s.cover && twin.kind == w.kind && twin.strikes == w.strikes);   // same seed, same weather
    }
    for (int k = 0; k < KindCount; ++k) { printf("%-9s %5.1f%%\n", name(k), secs[k] / (4 * 6 * 36.f)); CHECK(secs[k] > 600); }
    printf("lightning strikes in 24 hours: %d\n", strikes);
    CHECK(strikes > 50);
    // a held kind stays and is reached at once
    Sim h; h.start(7, Storm);
    CHECK(h.s.rain == 1 && h.s.cover == 1);
    for (int i = 0; i < 3600 * 30; ++i) h.update(1.f / 30.f);
    CHECK(h.kind == Storm && h.strikes > 100);
    h.hold(Clear);
    for (int i = 0; i < 300 * 30; ++i) h.update(1.f / 30.f);
    CHECK(h.s.rain == 0 && h.s.cover < 0.1f && h.s.flash == 0);
    CHECK(byName("rain") == Rain && byName("auto") == -1);
    printf(fails ? "%d checks FAILED\n" : "weather: all checks passed\n", fails);
    return fails ? 1 : 0;
}
