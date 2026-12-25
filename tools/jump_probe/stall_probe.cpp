// Headless timing of WorldStream::loadAround on a finished world (no window, no GPU, reads only). Needs VX_STREAM=1.
#include "world/WorldStream.h"
#include "world/WorldGen.h"
#include "world/Lighting.h"
#include "app/BenchRoute.h"
#include <chrono>
#include <cstdio>
using namespace glm;
static double now() { using C = std::chrono::steady_clock; static auto t0 = C::now(); return std::chrono::duration<double>(C::now() - t0).count(); }
static VoxelWorld w; static WorldStream st; static WorldInfo info;
static int faults = 0;
static void check(vec3 p) {     // the books must balance, and the near land that fits must be in
    size_t n = 0, f = 0, near = 0, missing = 0, noPages = 0, sk = 0;
    for (auto& R : st.regions) {
        if (!WorldStream::resting(R.state)) { ++faults; printf("  FAULT: a region is not at rest\n"); }
        if (R.state == WorldStream::Loaded) { n += R.nNormal; f += R.nFine; }
        if (st.distanceTo(R, p) < st.cfg.loadRadius) { ++near; missing += R.state != WorldStream::Loaded; }
        if (R.state == WorldStream::Distant && st.farDistanceTo(R, p) < st.cfg.farRadius) ++noPages;
        for (auto& run : R.skRuns) sk += run.second;
    }
    size_t usedN = (w.fineStart - 1) - w.brickFree.freeCount, fineCap = w.brickCap - w.fineStart;
    printf("    near regions %zu, without room %zu; within the far radius without pages %zu; bricks loaded %zu + %zu fine, pool says %zu used, fine free %zu of %zu; sketches %zu, pool %zu\n", near, missing, noPages, n, f, usedN, (size_t)w.fineFree.freeCount, fineCap, sk, st.sketchCount());
    if (n > usedN + 2 || usedN > n + 2 || sk != st.sketchCount()) { ++faults; printf("  FAULT: the pool does not match\n"); }
}
static void jump(vec3 p, const char* name) { printf("%s\n  ", name); double t = now(); st.loadAround(p); double d = now() - t; w.clearDirty(); printf("  total %.2fs %s\n", d, st.status().c_str()); check(p); }
static void play(vec3 p, float speed, float maxS) {      // frames of 11 ms until the sketches are in
    double t0 = now(), worst = 0; int n = 0;
    while (now() - t0 < maxS) {
        double a = now(); st.lastFrameMs = 11; st.update(p); double d = now() - a; worst = std::max(worst, d); w.clearDirty(); st.changed.clear(); st.sketchedLate.clear(); ++n; p.x += speed * 0.011f;
        bool left = false; for (auto& R : st.regions) if (!WorldStream::resting(R.state) || (R.state == WorldStream::Unloaded && !R.sketched && !R.noSketch && R.nNormal + R.nFine > 0 && st.farDistanceTo(R, p) < st.cfg.farRadius)) { left = true; break; }
        if (!left && speed == 0) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    printf("  play on for %.1fs (%d frames, slowest paging %.1f ms): %s\n", now() - t0, n, worst * 1e3, st.status().c_str());
}
int main(int, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    std::vector<uint8_t> extra;
    if (!st.open(argv[1], w, extra, 3400000, 520000, 420000) || !worldgen::deserializeInfo(extra, info)) { printf("cannot open\n"); return 1; }
    struct Rt { const char* n; std::vector<vec3>* p; float s; };
    for (Rt r : { Rt{ "forest and caves", &info.benchForest, 40 }, { "castle", &info.benchCastle, 20 }, { "south", &info.benchSouth, 26 }, { "city", &info.benchCity, 22 }, { "deep forest", &info.benchDeep, 8.75f }, { "swamp", &info.benchSwamp, 7.5f }, { "pass", &info.benchPass, 8.75f } }) {
        BenchRoute b; b.set(*r.p); if (!b.size()) continue;
        vec3 a, d, l; int k = -1, legs = 0; float v = 0;
        for (float t = 0; t < r.s; t += 0.01f) { int q = b.at(t / r.s, a, d); if (q == k) v = std::max(v, length(a - l) / 0.01f); else ++legs; k = q; l = a; }
        printf("route %-17s %2zu points, %d legs, fastest %.0f m/s, 0.1 s = %.1f m\n", r.n, b.size(), legs, v, v * 0.1f);
    }
    vec3 spawn = info.spawn + vec3(0, 1.4f, 0), deep = info.benchDeep.empty() ? info.castle : info.benchDeep[0];
    jump(spawn, "start at the town");
    jump(info.castle, "to the castle"); play(info.castle, 0, 60);
    jump(spawn, "back to the town, straight from sketched land"); play(spawn, 0, 2);
    jump(deep, "to the deep forest, with work in flight"); play(deep, 6, 8);
    jump(spawn, "back to the town, with work in flight");
    st.cfg.waitSketches = true; jump(info.castle, "to the castle, sketches too (benchmark, pictures)"); jump(deep, "to the deep forest, sketches too");
    printf(faults ? "%d FAULTS\n" : "no faults\n", faults);
    return faults != 0;
}
