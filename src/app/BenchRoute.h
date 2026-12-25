#pragma once
// A camera route of the benchmark. The generator names places in the order they are passed; on the big island two of them
// can lie a kilometer apart. Flying that in a second or two would measure nothing but the paging (a single frame moves the
// camera further than Game::update takes for a jump), so a route is cut where the way is long: the camera flies slowly past
// each place and jumps to the next, and the frames of a jump do not count.
#include <algorithm>
#include <vector>
#include <glm/glm.hpp>

class BenchRoute {
public:
    static constexpr float LONGEST = 80.f;      // meters between two points that are still flown
    static constexpr float PASS = 12.f;         // a place with no other within that reach is flown past from this far before to this far behind it

    void set(const std::vector<glm::vec3>& pts) {
        legs.clear(); starts.clear(); share.assign(pts.size(), 0.f); total = 0; count = pts.size();
        for (size_t a = 0; a < pts.size();) {
            size_t b = a;
            while (b + 1 < pts.size() && glm::length(pts[b + 1] - pts[b]) <= LONGEST) ++b;
            std::vector<glm::vec3> leg(pts.begin() + a, pts.begin() + b + 1);
            for (size_t i = a; i <= b; ++i) share[i] = total + (float)(i - a);
            if (a == b) {
                glm::vec3 d = b + 1 < pts.size() ? pts[b + 1] - pts[b] : (a > 0 ? pts[a] - pts[a - 1] : glm::vec3(1, 0, 0));
                d.y = 0; d *= PASS / std::max(glm::length(d), 1e-3f);
                leg = { pts[a] - d, pts[a], pts[a] + d };
            }
            starts.push_back(total);
            total += (float)(leg.size() - 1);
            legs.push_back(std::move(leg));
            a = b + 1;
        }
    }
    size_t size() const { return count; }
    // How much of the route's time has gone by when the camera reaches a point (the first of a leg: when the leg begins).
    float shareAt(int point) const { return share.empty() || total <= 0 ? 0.f : share[std::clamp(point, 0, (int)share.size() - 1)] / total; }

    // The camera at u (0..1): where it is and the way it looks. Returns the leg; the camera jumps between two legs.
    int at(float u, glm::vec3& pos, glm::vec3& dir) const {
        pos = glm::vec3(0); dir = glm::vec3(0, 0, 1);
        if (legs.empty()) return 0;
        const float f = glm::clamp(u, 0.f, 1.f) * total;
        size_t k = 0;
        while (k + 1 < legs.size() && f >= starts[k + 1]) ++k;
        const float s = f - starts[k], end = (float)(legs[k].size() - 1), ahead = std::min(0.035f * total, 1.f);
        pos = spline(legs[k], s);
        glm::vec3 d = spline(legs[k], std::min(s + ahead, end)) - pos;
        if (glm::length(d) < 0.05f) d = pos - spline(legs[k], std::max(s - 0.1f, 0.f));     // at the end: on the way it came
        if (glm::length(d) > 1e-4f) dir = glm::normalize(d);
        return (int)k;
    }

private:
    static glm::vec3 spline(const std::vector<glm::vec3>& pts, float f) {
        const int n = (int)pts.size(), i = std::clamp((int)f, 0, std::max(n - 2, 0));
        const float s = f - i;
        auto P = [&](int k) { return pts[std::clamp(k, 0, n - 1)]; };
        const glm::vec3 p0 = P(i - 1), p1 = P(i), p2 = P(i + 1), p3 = P(i + 2);
        return 0.5f * ((2.f * p1) + (-p0 + p2) * s + (2.f * p0 - 5.f * p1 + 4.f * p2 - p3) * s * s + (-p0 + 3.f * p1 - 3.f * p2 + p3) * s * s * s);
    }
    std::vector<std::vector<glm::vec3>> legs;
    std::vector<float> starts, share;           // in steps between points, as `total`
    float total = 0;
    size_t count = 0;
};
