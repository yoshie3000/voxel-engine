#pragma once
// Fixed camera fly-through used to measure frame rate at the target resolution.
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "app/Options.h"
#include "render/Renderer.h"
#include "world/WorldGen.h"

inline std::string fbSizeString(GLFWwindow* w) {
    int a, b; glfwGetFramebufferSize(w, &a, &b);
    return std::to_string(a) + "x" + std::to_string(b);
}

class Benchmark {
public:
    void start(float seconds, const VoxelWorld& world) {
        duration = seconds;
        // Forest overview, walk along the path, into the cave mouth, down to the halls.
        pts = {
            {8, 22, 3}, {14, 16.5f, 9}, {19, 14.2f, 15}, {26, 14.0f, 20.5f}, {34, 14.0f, 24.5f}, {42, 13.8f, 29}, {49, 13.9f, 33},
            {53.5f, 13.9f, 37}, {54, 13.4f, 42}, {54, 12.9f, 47}, {52, 11.6f, 53}, {47.5f, 9.3f, 57.5f}, {43, 8.6f, 62},
            {47, 8.3f, 64.3f}, {55, 8.0f, 67}, {60, 7.9f, 66.5f}, {63, 8.0f, 66}
        };
        // keep the camera at eye height above whatever ground the generator produced
        for (size_t i = 2; i < pts.size(); ++i) {
            float from = i < 8 ? 31.f : pts[i].y + 0.8f;
            RayHit h = world.raycast(glm::vec3(pts[i].x, from, pts[i].z), glm::vec3(0, -1, 0), 30.f, true);
            if (h.hit) pts[i].y = h.pos.y + 1.6f;
        }
        caveStart = 8.0f / (float)(pts.size() - 1);
        // Second leg: down the road, over the bridge, through the gate, around the yard, over the wall,
        // along the moat and the river, past the graveyard and back over the towers.
        castlePts = {
            {80, 16.5f, 32}, {90, 14.8f, 37}, {97, 14.0f, 38}, {104, 13.9f, 38}, {109.5f, 13.9f, 38}, {113, 14.0f, 38.5f}, {116, 14.2f, 43},
            {113, 15.0f, 47}, {108, 19.5f, 48.5f}, {100, 20, 52}, {104, 16, 60}, {112, 14.2f, 60.5f}, {124, 14.5f, 60}, {134, 15, 54},
            {139.5f, 14.2f, 48}, {138, 16, 36}, {132, 19.5f, 22}, {120, 25, 13}, {106, 27, 18}
        };
        // Third leg: over the river and the lake, across the moor past the tor and the stone circle, in at the
        // abbey door, down the stair and through all three levels of the dungeon to the deep hall.
        southPts = {
            {92, 21, 82}, {101, 17.5f, 96}, {108, 15.5f, 111}, {103, 14.6f, 124}, {90, 16, 132}, {72, 19.5f, 138}, {56, 18, 130},
            {40, 17, 124}, {27, 16, 104}, {23.5f, 15.2f, 110}, {28.5f, 14.3f, 114}, {37, 14.2f, 116.6f}, {46, 14.2f, 116.9f}, {49.2f, 14.1f, 115},
            {47, 13.3f, 114}, {44, 11.4f, 114}, {41.3f, 9.7f, 114}, {37, 9.6f, 114.3f}, {36, 9.6f, 119}, {36, 9.6f, 124.5f}, {38, 9.6f, 128},
            {47, 9.6f, 128}, {54, 9.6f, 128}, {57.5f, 8.2f, 128}, {60.6f, 6.3f, 128}, {63, 6.2f, 126.5f}, {63, 6.2f, 119}, {62.2f, 6.5f, 113},
            {62, 6.8f, 108}, {66.5f, 6.4f, 109}, {70.4f, 6.2f, 109}, {73, 4.5f, 109}, {75.7f, 2.9f, 109}, {77.5f, 2.8f, 111}, {77.5f, 2.8f, 116.5f},
            {77.9f, 2.9f, 120.3f}, {79.7f, 3.1f, 123}, {78, 3.4f, 127}, {74, 3.6f, 129.5f}
        };
        dungeonStart = 14.0f / (float)(southPts.size() - 1);
        t = 0; slow.clear(); frames.clear(); gpu.clear(); caveFrames.clear(); forestFrames.clear(); castleFrames.clear(); moorFrames.clear(); dungeonFrames.clear();
    }
    // Remembers the slowest moments of the run and what the frame was spent on (timings of the frames just before).
    struct Slow { float t, ms, trace, rest, game, draw, tris; glm::vec3 pos; };
    std::vector<Slow> slow;
    glm::vec3 lastPos{0};
    void note(float dt, const Renderer& r) {
        if (t <= warmup) return;
        Slow s{ t, dt * 1000.f, (float)r.lastTraceMs, (float)r.lastRestMs, (float)r.lastGameMs, (float)r.lastDrawMs, (float)r.lastTris, lastPos };
        for (Slow& o : slow) if (std::fabs(o.t - t) < 1.5f) { if (s.ms > o.ms) o = s; return; }
        slow.push_back(s);
    }
    bool update(float dt, double gpuMs, CamPose& pose) {
        if (t > warmup) {
            frames.push_back(dt * 1000.f);
            if (gpuMs > 0) gpu.push_back((float)gpuMs);
            float um = t / duration, ua = um / split;
            if (um >= split2) ((um - split2) / (1.f - split2) > dungeonStart ? dungeonFrames : moorFrames).push_back(dt * 1000.f);
            else (ua >= 1.f ? castleFrames : (ua > caveStart ? caveFrames : forestFrames)).push_back(dt * 1000.f);
        }
        t += dt;
        float u = std::min(t / duration, 1.f);
        const std::vector<glm::vec3>& route = u < split ? pts : (u < split2 ? castlePts : southPts);
        float ur = u < split ? u / split : (u < split2 ? (u - split) / (split2 - split) : (u - split2) / (1.f - split2));
        glm::vec3 p = spline(route, ur), q = spline(route, std::min(ur + 0.035f, 1.0f) + 1e-4f);
        glm::vec3 d = glm::normalize(q - p + glm::vec3(0, 0, 1e-5f));
        lastPos = p;
        pose.pos = p; pose.yaw = std::atan2(d.x, d.z); pose.pitch = std::asin(glm::clamp(d.y, -1.f, 1.f));
        return t < duration;
    }
    std::string statusLine() const {
        char b[128]; snprintf(b, sizeof(b), "BENCHMARK %.0f / %.0f S", t, duration); return b;
    }
    void report(const Renderer& r, const VoxelWorld& w, const std::string& fb, const std::string& label = "full quality", bool append = false) {
        if (frames.empty()) return;
        auto stats = [](std::vector<float> v, float& avg, float& low1, float& worst) {
            if (v.empty()) { avg = low1 = worst = 0; return; }
            double s = 0; for (float f : v) s += f;
            avg = (float)(s / v.size());
            std::sort(v.begin(), v.end());
            size_t n = std::max<size_t>(1, v.size() / 100);
            double l = 0; for (size_t i = v.size() - n; i < v.size(); ++i) l += v[i];
            low1 = (float)(l / n); worst = v.back();
        };
        float avg, low, worst, favg, flow, fw, cavg, clow, cw, gavg = 0, gl, gw, kavg, klow, kw, mavg, mlow, mw, davg, dlow, dw;
        stats(frames, avg, low, worst); stats(forestFrames, favg, flow, fw); stats(caveFrames, cavg, clow, cw); stats(castleFrames, kavg, klow, kw);
        stats(gpu, gavg, gl, gw); stats(moorFrames, mavg, mlow, mw); stats(dungeonFrames, davg, dlow, dw);
        char buf[2048];
        snprintf(buf, sizeof(buf),
            "==== Voxel engine benchmark: %s ====\n"
            "GPU:                 %s\n"
            "Ray tracing res:     %dx%d (one primary ray per pixel), window framebuffer %s\n"
            "World:               %dx%dx%d voxels at 2.5 cm, %zu bricks\n"
            "Frames measured:     %zu over %.1f s\n"
            "Average:             %.1f fps (%.2f ms)\n"
            "1%% low:              %.1f fps (%.2f ms)\n"
            "Worst frame:         %.2f ms\n"
            "Forest section:      %.1f fps avg, %.1f fps 1%% low\n"
            "Cave section:        %.1f fps avg, %.1f fps 1%% low\n"
            "Castle section:      %.1f fps avg, %.1f fps 1%% low\n"
            "Moor and lake:       %.1f fps avg, %.1f fps 1%% low\n"
            "Dungeon section:     %.1f fps avg, %.1f fps 1%% low\n"
            "GPU time per frame:  %.2f ms avg\n"
            "  world ray tracing: %.2f ms, creatures and effects: %.2f ms (%.0f triangles per frame)\n"
            "CPU per frame:       game update %.2f ms (worst %.2f), creature drawing %.2f ms (worst %.2f)\n"
            "60 fps target:       %s\n",
            label.c_str(), r.gpuName.c_str(), r.renderW, r.renderH, fb.c_str(), w.dim.x, w.dim.y, w.dim.z, w.brickCount(),
            frames.size(), duration - warmup, 1000.f / avg, avg, 1000.f / low, low, worst,
            favg > 0 ? 1000.f / favg : 0, flow > 0 ? 1000.f / flow : 0, cavg > 0 ? 1000.f / cavg : 0, clow > 0 ? 1000.f / clow : 0,
            kavg > 0 ? 1000.f / kavg : 0, klow > 0 ? 1000.f / klow : 0,
            mavg > 0 ? 1000.f / mavg : 0, mlow > 0 ? 1000.f / mlow : 0, davg > 0 ? 1000.f / davg : 0, dlow > 0 ? 1000.f / dlow : 0,
            gavg, r.statTraceMs / std::max(r.statFrames, 1), r.statRestMs / std::max(r.statFrames, 1), r.statTris / std::max(r.statFrames, 1),
            r.statGameMs / std::max(r.statCpuFrames, 1), r.statGameWorst, r.statDrawMs / std::max(r.statCpuFrames, 1), r.statDrawWorst,
            (1000.f / low >= 60.f) ? "MET (1% low is at or above 60 fps)" : (1000.f / avg >= 60.f ? "average met, 1% low below 60 fps" : "NOT met"));
        r.statTraceMs = r.statRestMs = r.statTris = 0; r.statFrames = 0;
        r.statGameMs = r.statDrawMs = r.statGameWorst = r.statDrawWorst = 0; r.statCpuFrames = 0;
        std::sort(slow.begin(), slow.end(), [](const Slow& a, const Slow& b) { return a.ms > b.ms; });
        std::string sl = "Slowest moments (frame ms: world tracing + rasterized on the GPU; game update + creature drawing on the CPU):\n";
        for (size_t i = 0; i < std::min<size_t>(slow.size(), 10); ++i) {
            char l[200]; const Slow& o = slow[i];
            snprintf(l, sizeof(l), "  t=%5.1f s at (%.0f, %.0f, %.0f): %.1f ms: GPU %.1f + %.1f, CPU %.1f + %.1f, %.0f triangles\n", o.t, o.pos.x, o.pos.y, o.pos.z, o.ms, o.trace, o.rest, o.game, o.draw, o.tris);
            sl += l;
        }
        fputs(buf, stdout); fputs(sl.c_str(), stdout);
        if (FILE* f = fopen("benchmark_results.txt", append ? "a" : "w")) { fputs(buf, f); fputs("\n", f); fclose(f); printf("(saved to benchmark_results.txt)\n\n"); }
        fflush(stdout);
    }
private:
    glm::vec3 spline(const std::vector<glm::vec3>& pts, float u) const {
        float f = glm::clamp(u, 0.f, 1.f) * (float)(pts.size() - 1);
        int i = std::min((int)f, (int)pts.size() - 2);
        float s = f - i;
        auto P = [&](int k) { return pts[std::clamp(k, 0, (int)pts.size() - 1)]; };
        glm::vec3 p0 = P(i - 1), p1 = P(i), p2 = P(i + 1), p3 = P(i + 2);
        return 0.5f * ((2.f * p1) + (-p0 + p2) * s + (2.f * p0 - 5.f * p1 + 4.f * p2 - p3) * s * s + (-p0 + 3.f * p1 - 3.f * p2 + p3) * s * s * s);
    }
    std::vector<glm::vec3> pts, castlePts, southPts;
    std::vector<float> frames, gpu, caveFrames, forestFrames, castleFrames, moorFrames, dungeonFrames;
    float duration = 100, t = 0, warmup = 1.0f, caveStart = 0.5f, dungeonStart = 0.4f;
    const float split = 0.40f, split2 = 0.64f;    // forest and caves until split, the castle until split2, then the south and the dungeon
};
