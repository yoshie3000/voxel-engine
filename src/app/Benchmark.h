#pragma once
// Fixed camera fly-through used to measure frame rate at the target resolution.
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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
    void start(float seconds, const WorldInfo& info) {
        duration = seconds;
        // The routes follow the land the seed produced (worldgen::fillSpawns):
        // forest overview, along the path, into the cave mouth and down to the halls;
        pts = info.benchForest;
        caveStart = (float)info.benchCaveStart / (float)(pts.size() - 1);
        // down the road, over the bridge, through the gate, around the yard, over the wall and the towers;
        castlePts = info.benchCastle;
        // along the river and over the lake, across the land past a tor and the stone circle, in at the
        // abbey door, down the stair and through all three levels of the dungeon to the deep hall.
        southPts = info.benchSouth;
        dungeonStart = (float)info.benchDungeonStart / (float)(southPts.size() - 1);
        // in at the dwarven gate, down the great stair, through the Hall of Kings and over the bridge to the forges.
        cityPts = info.benchCity;
        split = cityPts.size() > 3 ? 0.32f : 0.40f; split2 = cityPts.size() > 3 ? 0.52f : 0.64f; split3 = cityPts.size() > 3 ? 0.78f : 1.f;
        // then the wild country: under the trees of a deep forest, across a swamp and over a mountain pass. The older
        // sections keep their length: the run is a quarter longer when the land has these.
        wild[0] = info.benchDeep; wild[1] = info.benchSwamp; wild[2] = info.benchPass;
        split4 = 1.f; wildAt[0] = wildAt[1] = wildAt[2] = wildAt[3] = 1.f;
        if (wild[0].size() > 3 && wild[1].size() > 3 && wild[2].size() > 3) {
            split *= 0.8f; split2 *= 0.8f; split3 *= 0.8f; split4 = 0.8f;
            wildAt[0] = 0.8f; wildAt[1] = 0.87f; wildAt[2] = 0.93f;
            duration *= 1.25f;
        }
        if (getenv("VX_BENCH_DEBUG")) printf("[bench] routes %zu %zu %zu %zu wild %zu %zu %zu\n", pts.size(), castlePts.size(), southPts.size(), cityPts.size(), wild[0].size(), wild[1].size(), wild[2].size());
        for (auto& f : wildFrames) f.clear();
        cityFrames.clear(); routeNow = 0; skip = 0;
        t = 0; slow.clear(); frames.clear(); gpu.clear(); caveFrames.clear(); forestFrames.clear(); castleFrames.clear(); moorFrames.clear(); dungeonFrames.clear();
    }
    // Remembers the slowest moments of the run and what the frame was spent on (timings of the frames just before).
    struct Slow { float t, ms, trace, rest, game, draw, tris, upload; glm::vec3 pos; };
    std::vector<Slow> slow;
    glm::vec3 lastPos{0};
    void note(float dt, const Renderer& r) {
        if (t <= warmup || skip > 0) return;
        Slow s{ t, dt * 1000.f, (float)r.lastTraceMs, (float)r.lastRestMs, (float)r.lastGameMs, (float)r.lastDrawMs, (float)r.lastTris, (float)r.lastUploadMs, lastPos };
        for (Slow& o : slow) if (std::fabs(o.t - t) < 1.5f) { if (s.ms > o.ms) o = s; return; }
        slow.push_back(s);
    }
    bool update(float dt, double gpuMs, CamPose& pose) {
        // the camera jumps from one route to the next: the frames in which the land there is brought in do not count
        if (skip > 0) --skip;
        else if (t > warmup) {
            frames.push_back(dt * 1000.f);
            if (gpuMs > 0) gpu.push_back((float)gpuMs);
            float um = t / duration, ua = um / split;
            if (um >= split4) wildFrames[um >= wildAt[2] ? 2 : (um >= wildAt[1] ? 1 : 0)].push_back(dt * 1000.f);
            else if (um >= split3) cityFrames.push_back(dt * 1000.f);
            else if (um >= split2) ((um - split2) / (split3 - split2) > dungeonStart ? dungeonFrames : moorFrames).push_back(dt * 1000.f);
            else (ua >= 1.f ? castleFrames : (ua > caveStart ? caveFrames : forestFrames)).push_back(dt * 1000.f);
        }
        t += skip > 0 ? std::min(dt, 0.05f) : dt;
        float u = std::min(t / duration, 1.f);
        int ri = u < split ? 0 : (u < split2 ? 1 : (u < split3 ? 2 : (u < split4 ? 3 : (u < wildAt[1] ? 4 : (u < wildAt[2] ? 5 : 6)))));
        if (split4 >= 1.f) ri = std::min(ri, 3);   // a land without the wild sections ends on the city route
        if (ri != routeNow) { routeNow = ri; skip = 4; }
        const std::vector<glm::vec3>& route = ri == 0 ? pts : (ri == 1 ? castlePts : (ri == 2 ? southPts : (ri == 3 ? cityPts : wild[ri - 4])));
        float ur = ri == 0 ? u / split : (ri == 1 ? (u - split) / (split2 - split) : (ri == 2 ? (u - split2) / (split3 - split2) : (ri == 3 ? (u - split3) / (split4 - split3)
                 : (u - wildAt[ri - 4]) / ((ri == 6 ? 1.f : wildAt[ri - 3]) - wildAt[ri - 4]))));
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
        float avg, low, worst, favg, flow, fw, cavg, clow, cw, gavg = 0, gl, gw, kavg, klow, kw, mavg, mlow, mw, davg, dlow, dw, yavg, ylow, yw;
        float wavg[3], wlow[3], ww;
        for (int i = 0; i < 3; ++i) stats(wildFrames[i], wavg[i], wlow[i], ww);
        stats(cityFrames, yavg, ylow, yw);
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
            "Dwarven city:        %.1f fps avg, %.1f fps 1%% low\n"
            "Deep forest:         %.1f fps avg, %.1f fps 1%% low\n"
            "Swamp:               %.1f fps avg, %.1f fps 1%% low\n"
            "Mountain pass:       %.1f fps avg, %.1f fps 1%% low\n"
            "GPU time per frame:  %.2f ms avg\n"
            "  world ray tracing: %.2f ms, creatures and effects: %.2f ms (%.0f triangles per frame)\n"
            "CPU per frame:       game update %.2f ms (worst %.2f), creature drawing %.2f ms (worst %.2f)\n"
            "60 fps target:       %s\n",
            label.c_str(), r.gpuName.c_str(), r.renderW, r.renderH, fb.c_str(), w.dim.x, w.dim.y, w.dim.z, w.brickCount(),
            frames.size(), duration - warmup, 1000.f / avg, avg, 1000.f / low, low, worst,
            favg > 0 ? 1000.f / favg : 0, flow > 0 ? 1000.f / flow : 0, cavg > 0 ? 1000.f / cavg : 0, clow > 0 ? 1000.f / clow : 0,
            kavg > 0 ? 1000.f / kavg : 0, klow > 0 ? 1000.f / klow : 0,
            mavg > 0 ? 1000.f / mavg : 0, mlow > 0 ? 1000.f / mlow : 0, davg > 0 ? 1000.f / davg : 0, dlow > 0 ? 1000.f / dlow : 0,
            yavg > 0 ? 1000.f / yavg : 0, ylow > 0 ? 1000.f / ylow : 0,
            wavg[0] > 0 ? 1000.f / wavg[0] : 0, wlow[0] > 0 ? 1000.f / wlow[0] : 0, wavg[1] > 0 ? 1000.f / wavg[1] : 0, wlow[1] > 0 ? 1000.f / wlow[1] : 0,
            wavg[2] > 0 ? 1000.f / wavg[2] : 0, wlow[2] > 0 ? 1000.f / wlow[2] : 0,
            gavg, r.statTraceMs / std::max(r.statFrames, 1), r.statRestMs / std::max(r.statFrames, 1), r.statTris / std::max(r.statFrames, 1),
            r.statGameMs / std::max(r.statCpuFrames, 1), r.statGameWorst, r.statDrawMs / std::max(r.statCpuFrames, 1), r.statDrawWorst,
            (1000.f / low >= 60.f) ? "MET (1% low is at or above 60 fps)" : (1000.f / avg >= 60.f ? "average met, 1% low below 60 fps" : "NOT met"));
        r.statTraceMs = r.statRestMs = r.statTris = 0; r.statFrames = 0;
        r.statGameMs = r.statDrawMs = r.statGameWorst = r.statDrawWorst = 0; r.statCpuFrames = 0;
        std::sort(slow.begin(), slow.end(), [](const Slow& a, const Slow& b) { return a.ms > b.ms; });
        {
            char u[200]; int nf = std::max(r.statUploadN, 1);
            snprintf(u, sizeof(u), "World uploads:       %.2f ms avg CPU, worst %.2f ms, in %.0f%% of frames%s\n", r.statUploadMs / nf, r.statUploadWorst,
                     100.0 * r.statUploadFrames / nf, "");
            fputs(u, stdout);
            r.statUploadMs = r.statUploadWorst = 0; r.statUploadFrames = r.statUploadN = 0;
        }
        std::string sl = "Slowest moments (frame ms: world tracing + rasterized on the GPU; game update + creature drawing + world uploads on the CPU):\n";
        for (size_t i = 0; i < std::min<size_t>(slow.size(), 10); ++i) {
            char l[200]; const Slow& o = slow[i];
            snprintf(l, sizeof(l), "  t=%5.1f s at (%.0f, %.0f, %.0f): %.1f ms: GPU %.1f + %.1f, CPU %.1f + %.1f + %.1f, %.0f triangles\n", o.t, o.pos.x, o.pos.y, o.pos.z, o.ms, o.trace, o.rest, o.game, o.draw, o.upload, o.tris);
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
    std::vector<glm::vec3> pts, castlePts, southPts, cityPts;
    int routeNow = 0, skip = 0;
    std::vector<float> frames, gpu, caveFrames, forestFrames, castleFrames, moorFrames, dungeonFrames, cityFrames;
    float duration = 100, t = 0, warmup = 1.0f, caveStart = 0.5f, dungeonStart = 0.4f;
    std::vector<glm::vec3> wild[3];
    std::vector<float> wildFrames[3];
    float split4 = 1.f, wildAt[4] = { 1.f, 1.f, 1.f, 1.f };
    float split = 0.40f, split2 = 0.64f, split3 = 1.f;    // forest and caves until split, the castle until split2, then the south and the dungeon
};
