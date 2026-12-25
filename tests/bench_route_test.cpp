// The benchmark's camera must never move so far in one frame that the game takes it for a jump (30 m), except where the
// route says it jumps. The points are those of the river, lake and moor route of the seed 7 island.
#include "app/BenchRoute.h"
#include <cstdio>

int main() {
    const std::vector<glm::vec3> south = {
        { 1505, 85, 1928 }, { 1520, 82, 1929 }, { 1531, 80, 1933 }, { 1545, 79, 1937 }, { 1083, 84, 1780 }, { 628, 100, 1619 }, { 1731, 85, 1965 }, { 2635, 82, 2250 },
        { 1995, 80, 3015 }, { 1996, 79, 3022 }, { 2000, 78, 3026 }, { 2009, 78, 3029 }, { 2018, 78, 3029 }, { 2021, 78, 3027 }, { 2019, 77, 3026 }, { 2016, 75, 3026 } };
    BenchRoute r; r.set(south);
    const float seconds = 10.f, frame = 0.1f;        // the longest step the game takes
    glm::vec3 last(0), pos, dir; int leg = -1, jumps = 0, bad = 0; float furthest = 0;
    for (float t = 0; t <= seconds; t += frame) {
        const int k = r.at(t / seconds, pos, dir);
        if (k == leg) furthest = std::max(furthest, glm::length(pos - last)); else if (leg >= 0) ++jumps;
        if (std::fabs(glm::length(dir) - 1.f) > 1e-3f) { printf("no direction at %.1f\n", t); ++bad; }
        leg = k; last = pos;
    }
    if (jumps != 5) { printf("%d jumps, not 5\n", jumps); ++bad; }
    if (furthest > 10.f) { printf("the camera moves %.1f m in a frame\n", furthest); ++bad; }
    // a point keeps its place in time, also behind the cuts
    r.at(r.shareAt(14) + 1e-5f, pos, dir);
    if (glm::length(pos - south[14]) > 0.1f) { printf("point 14 is not where its share says\n"); ++bad; }
    // a route without long ways stays as it was: one leg, evenly timed
    BenchRoute s; s.set({ south.begin() + 8, south.end() });
    if (std::fabs(s.shareAt(3) - 3.f / 7.f) > 1e-5f || s.at(1.f, pos, dir) != 0) { printf("a short route was cut\n"); ++bad; }
    printf(bad ? "bench route: FAILED\n" : "bench route: ok (longest step %.1f m)\n", furthest);
    return bad ? 1 : 0;
}
