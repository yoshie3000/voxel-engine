// Voxel engine demo: forest with a cave system, over-the-shoulder action RPG prototype.
#include "audio/Audio.h"
#include "render/SkinnedModel.h"
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "app/Options.h"
#include "app/Benchmark.h"
#include "game/Game.h"
#include "render/Renderer.h"
#include "world/SiteMap.h"
#include "world/MegaDungeon.h"
#include "world/WorldMap.h"
#include "world/Lighting.h"
#include "world/VoxelWorld.h"
#include "world/Materials.h"
#include "world/WorldGen.h"

using namespace glm;

static double now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static std::string findShaderDir(const char* argv0) {
    std::vector<std::string> candidates;
    std::string exe = argv0;
    size_t slash = exe.find_last_of("/\\");
    if (slash != std::string::npos) candidates.push_back(exe.substr(0, slash) + "/shaders");
    candidates.push_back("shaders");
    candidates.push_back(VE_SOURCE_SHADER_DIR);
    for (auto& c : candidates) {
        FILE* f = fopen((c + "/common.glsl").c_str(), "rb");
        if (f) { fclose(f); return c; }
    }
    return "shaders";
}

int main(int argc, char** argv) {
    // --world <file>: lay the land out from this hand-drawn world map (docs/WORLD_MAPS.md). Without it the first
    // world map in the maps folder is used, if there is one. --world none: the seed alone, whatever the folder holds.
    // --mega <name>: build this saved mega dungeon into the world (docs/MEGA_DUNGEONS.md); --mega none: no mega dungeon.
    // Without it the seed picks one of those saved in megadungeons/.
    for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--mega") worldgen::setMegaChoice(argv[i + 1]);
    // --mega-check <mega.txt>: read a mega dungeon file and say what it holds, or what is wrong with it
    for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--mega-check") {
        std::ifstream in(argv[i + 1], std::ios::binary);
        if (!in) { fprintf(stderr, "%s cannot be opened\n", argv[i + 1]); return 1; }
        std::stringstream ss; ss << in.rdbuf();
        worldgen::MegaDungeon md; std::string err;
        if (!worldgen::parseMega(ss.str(), md, err)) { fprintf(stderr, "%s: %s\n", argv[i + 1], err.c_str()); return 1; }
        printf("%s: theme %s, built under a %s, %zu levels, %zu reference pictures\n", md.name.c_str(), md.theme.c_str(), worldgen::mapKindName(md.kind), md.levels.size(), md.refs.size());
        int unknown = 0;
        for (size_t l = 0; l < md.levels.size(); ++l) {
            const worldgen::MegaLevel& L = md.levels[l];
            printf("  level %zu %s: %d by %d squares, %d of %d floor squares reached from the way in, %zu encounter areas, %zu further rooms%s\n", l + 1, L.name.c_str(), L.grid.W, L.grid.H, L.plan.reached, L.grid.floors(),
                   L.areas.size(), L.plan.rooms.size() - L.areas.size(), L.grid.exitX >= 0 ? ", a stair down" : "");
            for (const worldgen::MegaArea& a : L.areas) for (const worldgen::MegaGroup& g : a.creatures)
                if (rpg::creatureByName(md.creatureFor(g.creature).c_str()) < 0) { ++unknown; printf("    area %d: the bestiary has no creature called %s\n", a.key, g.creature.c_str()); }
        }
        for (const worldgen::MegaWander& w : md.wander) if (rpg::creatureByName(md.creatureFor(w.creature).c_str()) < 0) { ++unknown; printf("    wandering: the bestiary has no creature called %s\n", w.creature.c_str()); }
        for (const auto& si : md.standIns) if (rpg::creatureByName(si.second.c_str()) < 0) { ++unknown; printf("    creature %s: the bestiary has no creature called %s to play it\n", si.first.c_str(), si.second.c_str()); }
        if (unknown) printf("  (a creature the bestiary lacks can be played by one it has: a head line \"creature: its name = goblin\")\n");
        return unknown ? 1 : 0;
    }
    for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--world") worldgen::setWorldFile(std::string(argv[i + 1]) == "none" ? "/dev/null/none" : argv[i + 1]);
    // --read-world <picture or world text> [out.txt] [--squares W H]: read a world map and write it as the text the
    // map creator opens, with a count of what it shows
    for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--read-world") {
        const std::string file = argv[i + 1];
        int sw = 0, sh = 0; std::string outFile;
        for (int k = i + 2; k < argc; ++k) {
            if (std::string(argv[k]) == "--squares" && k + 2 < argc) { sw = atoi(argv[k + 1]); sh = atoi(argv[k + 2]); k += 2; }
            else if (argv[k][0] != '-' && outFile.empty()) outFile = argv[k];
        }
        std::string ext = file.find_last_of('.') == std::string::npos ? "" : file.substr(file.find_last_of('.'));
        for (char& c : ext) c = (char)std::tolower((unsigned char)c);
        worldgen::WorldMap m; std::string err; bool ok;
        if (ext == ".txt") { std::ifstream in(file, std::ios::binary); std::stringstream ss; ss << in.rdbuf(); const size_t sl = file.find_last_of("/\\"); ok = worldgen::parseWorldText(ss.str(), sl == std::string::npos ? "" : file.substr(0, sl), m, err); }
        else if (sw < 8 || sh < 8) { ok = false; err = "say how many squares the picture holds: --squares <across> <down>"; }
        else ok = worldgen::readWorldImage(file, sw, sh, m, err);
        if (!ok) { fprintf(stderr, "%s: %s\n", file.c_str(), err.c_str()); return 1; }
        const std::string text = worldgen::writeWorldText(m);
        if (!outFile.empty()) { std::ofstream out(outFile, std::ios::binary); out << text; } else fputs(text.c_str(), stdout);
        static const char* names[worldgen::WT_COUNT] = { "sea", "plains", "moor", "hills", "forest", "wooded hills", "deep forest", "swamp", "mountains", "pass", "lake", "river" };
        int n[worldgen::WT_COUNT] = { 0 }, rivers = 0;
        for (uint8_t c : m.cell) ++n[c];
        for (uint8_t r : m.river) rivers += r;
        fprintf(stderr, "%s: %d by %d squares:", m.name.empty() ? file.c_str() : m.name.c_str(), m.W, m.H);
        for (int t = 0; t < worldgen::WT_COUNT; ++t) if (n[t]) fprintf(stderr, " %s %d,", names[t], n[t]);
        fprintf(stderr, " river %d\n", rivers);
        for (int k = 0; k < worldgen::WS_COUNT; ++k) if (m.count(k)) fprintf(stderr, "  %s: %d marked\n", worldgen::worldSiteName(k), m.count(k));
        return 0;
    }
    // --read-map <picture or map text> [out.txt]: read a map on squared paper and write it as the text the map
    // creator opens (to check what the game saw in a picture, and to put right what it misread)
    for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--read-map") {
        const std::string file = argv[i + 1];
        worldgen::GridMap g; worldgen::GridPlan plan; std::string err;
        std::string ext = file.size() > 4 ? file.substr(file.find_last_of('.') == std::string::npos ? 0 : file.find_last_of('.')) : "";
        for (char& c : ext) c = (char)std::tolower((unsigned char)c);
        bool ok;
        if (ext == ".txt") { std::ifstream in(file, std::ios::binary); std::stringstream ss; ss << in.rdbuf(); ok = worldgen::parseGridText(ss.str(), g, err); }
        else ok = worldgen::readGridImage(file, g, err);
        if (!ok) { fprintf(stderr, "%s: %s\n", file.c_str(), err.c_str()); return 1; }
        const bool planned = worldgen::planGrid(g, plan, err);
        if (planned) { g.entX = plan.entX; g.entY = plan.entY; }
        const std::string text = worldgen::writeGridText(g);
        if (i + 2 < argc && argv[i + 2][0] != '-') { std::ofstream out(argv[i + 2], std::ios::binary); out << text; } else fputs(text.c_str(), stdout);
        int doors = 0, walls = 0, pillars = 0, stairs = 0, caves = 0;
        for (uint8_t e : g.ev) { doors += e == worldgen::GE_DOOR; walls += e == worldgen::GE_WALL; }
        for (uint8_t e : g.eh) { doors += e == worldgen::GE_DOOR; walls += e == worldgen::GE_WALL; }
        for (uint8_t f : g.feat) { pillars += f == worldgen::GF_PILLAR; stairs += worldgen::gridStairDir(f) >= 0; }
        for (uint8_t c : g.corner) pillars += c != 0;
        for (uint8_t c : g.cell) caves += c == worldgen::GC_CAVE;
        fprintf(stderr, "%s: %d by %d squares of %g ft (%.0f by %.0f m), %d floor squares (%d of them cave), %d doors, %d stretches of wall between floors, %d pillars, %d flights of steps\n",
                g.name.empty() ? file.c_str() : g.name.c_str(), g.W, g.H, g.feet, g.W * g.meters(), g.H * g.meters(), g.floors(), caves, doors, walls, pillars, stairs);
        if (!planned) { fprintf(stderr, "it cannot be built: %s\n", err.c_str()); return 1; }
        fprintf(stderr, "the way in is square %d, %d; %d squares can be reached from it, %d cannot; %zu rooms; the floors lie %d flights below to %d above the way in\n",
                plan.entX, plan.entY, plan.reached, g.floors() - plan.reached, plan.rooms.size(), -plan.hMin, plan.hMax);
        return 0;
    }
    Options opt;
    if (!opt.parse(argc, argv)) return 0;
    setMaterialLook(opt.look);
    if (opt.sites) { worldgen::printSites(opt.seed); return 0; }
    // --mega-test: a quick land that holds only the ground over the mega dungeon, with the hero in its first hall
    bool megaTest = false;
    for (int i = 1; i < argc; ++i) if (std::string(argv[i]) == "--mega-test") megaTest = true;
    if (megaTest) {
        glm::vec3 hall; glm::vec2 mid; float radius; std::string why;
        if (!worldgen::megaPlace(opt.seed, hall, mid, radius, why)) { fprintf(stderr, "--mega-test: this world has no mega dungeon: %s\n", why.c_str()); return 1; }
        char b[96];
        snprintf(b, sizeof(b), "%.0f,%.0f,%.0f", mid.x, mid.y, radius + 24.f); setenv("VX_GEN_ONLY", b, 0);
        snprintf(b, sizeof(b), "%.1f,%.1f,%.1f", hall.x, hall.y + 1.f, hall.z); setenv("VX_START", b, 0);
        printf("[mega] test land: the ground within %.0f m of (%.0f, %.0f); the hero starts in the first hall\n", radius + 24.f, mid.x, mid.y);
        // --mega-area L.K: the hero starts in encounter area K of level L instead
        for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--mega-area") {
            int lv = 1, key = 0; glm::vec3 st, md;
            if (sscanf(argv[i + 1], "%d.%d", &lv, &key) != 2 || !worldgen::megaAreaAt(opt.seed, lv, key, st, md)) { fprintf(stderr, "--mega-area: there is no encounter area %s (write level.number, as in 2.7)\n", argv[i + 1]); return 1; }
            snprintf(b, sizeof(b), "%.1f,%.1f,%.1f", st.x, st.y + 1.f, st.z); setenv("VX_START", b, 1);
            printf("[mega] the hero starts in area %d of level %d at (%.1f, %.1f, %.1f); its middle is (%.1f, %.1f, %.1f)\n", key, lv, st.x, st.y, st.z, md.x, md.y, md.z);
        }
    }
    if (!opt.map.empty()) {
        bool ok = worldgen::writeMap(opt.seed, opt.map);
        printf(ok ? "wrote %s\n" : "could not write %s\n", opt.map.c_str());
        return ok ? 0 : 1;
    }

    // The graphics menu's settings from the last run. Whoever names any of them on the command line gets exactly
    // what the command line says, and so do benchmarks and screenshots.
    const std::string gfxPath = "graphics.cfg";
    bool gfxFromFile = opt.screenshot.empty() && !opt.benchmark && opt.paintBench <= 0;
    for (int i = 1; i < argc; ++i)
        for (const char* k : { "--res", "--window", "--fullscreen", "--taa", "--scale", "--light-shadows", "--sun-edges", "--bounce", "--figure-shading", "--figure-map", "--figure-contact", "--sheen", "--undersides", "--day-windows", "--soft-shade", "--mirrors", "--limbs", "--shine", "--reflections", "--shapes", "--bloom", "--shafts" })
            if (std::string(argv[i]) == k) gfxFromFile = false;
    bool gfxSway = true, gfxFar = true, gfxKick = true;
    {
        GraphicsSettings g;
        g.w = opt.renderW; g.h = opt.renderH; g.fullscreen = opt.fullscreen; g.taa = opt.taa; g.torchShadows = opt.lightShadows > 0;
        g.softSun = opt.softSun; g.figures = opt.figureShading; g.figShadows = opt.figureMap; g.softShade = opt.softShade; g.mirrors = opt.mirrors; g.limbs = opt.bendLimbs; g.shine = opt.shine; g.reflections = opt.reflections; g.shapes = opt.shapes; g.bounce = opt.bounce; g.glow = opt.bloom > 0; g.shafts = opt.shafts > 0; g.farDetail = opt.farDetail != 0;
        if (gfxFromFile && g.load(gfxPath)) {
            opt.renderW = g.w; opt.renderH = g.h; opt.fullscreen = g.fullscreen; opt.taa = g.taa; opt.softSun = g.softSun; opt.bounce = g.bounce; opt.figureShading = g.figures; opt.figureMap = opt.figureContact = g.figShadows; opt.softShade = g.softShade; opt.mirrors = g.mirrors; opt.bendLimbs = g.limbs; opt.shine = g.shine; opt.reflections = g.reflections; opt.shapes = g.shapes; gfxSway = g.sway; gfxKick = g.hitKick; gfxFar = g.farDetail;
            if (g.torchShadows != (opt.lightShadows > 0)) opt.lightShadows = g.torchShadows ? 2 : 0;
            if (g.glow != (opt.bloom > 0)) opt.bloom = g.glow ? 0.6f : 0.f;
            if (g.shafts != (opt.shafts > 0)) opt.shafts = g.shafts ? 0.5f : 0.f;
            printf("graphics settings read from %s\n", gfxPath.c_str());
        }
    }

    if (!glfwInit()) { fprintf(stderr, "GLFW init failed\n"); return 1; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_FALSE);

    GLFWmonitor* monitor = opt.fullscreen ? glfwGetPrimaryMonitor() : nullptr;
    int winW = opt.windowW, winH = opt.windowH;
    if (monitor) { const GLFWvidmode* m = glfwGetVideoMode(monitor); winW = m->width; winH = m->height; }
    GLFWwindow* window = glfwCreateWindow(winW, winH, "Voxel Engine - Forest & Cave Demo", monitor, nullptr);
    if (!window) { fprintf(stderr, "Could not create an OpenGL 4.1 core window\n"); glfwTerminate(); return 1; }
    glfwMakeContextCurrent(window);
    if (!gladLoadGL(glfwGetProcAddress)) { fprintf(stderr, "Failed to load OpenGL\n"); return 1; }
    bool uncapped = opt.paintBench > 0 || opt.benchmark || opt.noVsync || !opt.screenshot.empty();
    glfwSwapInterval(uncapped ? 0 : 1);
    printf("OpenGL %s on %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    Renderer renderer;
    renderer.swayClasses = opt.sway; renderer.rainDrops = opt.rainDrops;
    VoxelWorld::swayClasses = opt.sway;
    renderer.taaQuality = opt.taaQuality;
    g_assetDir = findAssetDir(argv[0]);          // the renderer reads its stonework pictures from there
    if (!renderer.init(opt.renderW, opt.renderH, findShaderDir(argv[0]))) { fprintf(stderr, "Renderer init failed\n"); return 1; }

    // ---- world: open the cached one or generate it ----
    // The land lives on disk in regions; only those around the camera are held in memory (WorldStream.h).
    VoxelWorld world;
    WorldInfo info;
    WorldStream stream;
    LightStore lightStore;
    std::string cache = "world_" + std::to_string(opt.seed) + "_v" + std::to_string(worldgen::kVersion);
    if (const uint32_t mh = worldgen::userMapsHash()) {       // dungeons from the maps folder, or a hand-drawn world map: a world of its own
        char b[16]; snprintf(b, sizeof(b), "_m%08x", mh); cache += b;
        if (const worldgen::WorldMap* wm = worldgen::userWorld()) printf("[maps] the world is drawn from %s\n", wm->file.c_str());
        for (const auto& m : worldgen::userMaps()) printf("[maps] %s %d from %s\n", worldgen::mapKindName(m.kind), m.dungeon, m.file.c_str());
    }
    if (const uint32_t gh = worldgen::megaHash(opt.seed)) {     // a mega dungeon: a world of its own
        char b[16]; snprintf(b, sizeof(b), "_g%08x", gh); cache += b;
        for (const worldgen::MegaDungeon* m : worldgen::megasFor(opt.seed)) printf("[mega] this world holds %s (%s)\n", m->name.c_str(), m->file.c_str());
    }
    if (megaTest) cache += "_megatest";
    if (worldgen::landRegions() != worldgen::kFullRegions) cache += "_r" + std::to_string(worldgen::landRegions());
    if (opt.rebuildR > 0) {
        if (!WorldStream::exists(cache)) { fprintf(stderr, "[world] there is no %s to rebuild a part of\n", cache.c_str()); return 1; }
        const bool done = worldgen::rebuildArea(cache, opt.seed, opt.rebuildX, opt.rebuildZ, opt.rebuildR);
        if (done) printf("[world] %s: the land within %.0f m of (%.0f, %.0f) is new\n", cache.c_str(), opt.rebuildR, opt.rebuildX, opt.rebuildZ);
        else fprintf(stderr, "[world] %s could not be changed; it is as it was\n", cache.c_str());
        return done ? 0 : 1;
    }
    size_t brickCap = std::min<size_t>((size_t)opt.poolBricks * 1000, renderer.maxBricks());
    size_t fineCap = std::min<size_t>((size_t)opt.poolFine * 1000, brickCap / 3);
    stream.cfg.loadRadius = opt.loadRadius;
    stream.cfg.farRadius = std::max(opt.farRadius, opt.loadRadius + 32.f);
    stream.cfg.sketches = opt.farDetail != 0;
    stream.cfg.brickSketches = (opt.farDetail & 2) != 0;
    stream.cfg.sketchPool = (size_t)opt.poolSketches * 1000;
    stream.cfg.waitSketches = (opt.benchmark || !opt.screenshot.empty()) && !getenv("VX_PLAY_JUMPS");     // test hook: pictures of what a player sees after a jump
    renderer.farDetail = opt.farDetail;
    // tuning switches for the paging budgets (see WorldStream::Config): megabytes of bricks, pages switched and far pages
    // brought in per light frame, and the frame times between which the budgets shrink to VX_LEAN of that
    if (const char* e = getenv("VX_UPLOAD_MB")) stream.cfg.uploadBytes = (size_t)(atof(e) * 1048576.0);
    if (const char* e = getenv("VX_FLIP_PAGES")) stream.cfg.flipPages = atoi(e);
    if (const char* e = getenv("VX_FAR_PAGES")) stream.cfg.farPages = atoi(e);
    if (const char* e = getenv("VX_EASY_MS")) stream.cfg.easyMs = (float)atof(e);
    if (const char* e = getenv("VX_HEAVY_MS")) stream.cfg.heavyMs = (float)atof(e);
    if (const char* e = getenv("VX_LEAN")) stream.cfg.leanShare = (float)atof(e);
    if (getenv("VX_FIXED_UPLOAD")) stream.cfg.easyMs = stream.cfg.heavyMs = 1e9f;     // test switch: full paging budget every frame
    size_t pageCap = (size_t)opt.poolPages * 1000;
    double t0 = now();
    auto openWorld = [&]() {
        std::vector<uint8_t> extra;
        return WorldStream::exists(cache) && stream.open(cache, world, extra, brickCap, fineCap, pageCap) && world.dim == worldgen::demoWorldSize() &&
               worldgen::deserializeInfo(extra, info) && lightStore.open(cache + "/light.bin", world.dim / LIGHT_CELL);
    };
    if (opt.regen || !openWorld()) {
        printf("[world] generating (first run only, the result is kept in %s/)...\n", cache.c_str());
        std::error_code ec;
        std::filesystem::remove_all(cache, ec);
        std::filesystem::create_directories(cache, ec);
        if (!worldgen::generate(cache, info, opt.seed) || !openWorld()) { fprintf(stderr, "[world] could not generate or open %s\n", cache.c_str()); return 1; }
        t0 = now();
    }
    for (int v = 1; v < worldgen::kVersion; ++v) {     // caches written by older generator versions are dead weight
        std::error_code ec;
        std::string old = "world_" + std::to_string(opt.seed) + "_v" + std::to_string(v);
        std::filesystem::remove_all(old, ec);
        std::remove((old + ".vxw").c_str());
    }
    if (opt.hasSpawn) { info.spawn.x = opt.spawnX; info.spawn.z = opt.spawnZ; info.spawnYaw = radians(opt.spawnYaw); }
    // VX_BOT_PASS=n: the test walker (--bot) starts at the foot of pass n and follows its road over the crest and down.
    if (const char* e = getenv("VX_BOT_PASS")) {
        std::vector<vec3> road;
        for (const vec3& q : info.passRoads) if ((int)q.y == atoi(e)) road.push_back(vec3(q.x, 0, q.z));
        if (road.size() > 2) { info.botCaveRoute = road; info.spawn.x = road[0].x; info.spawn.z = road[0].z; opt.hasSpawn = true; printf("[test] walking the road over pass %d, %zu waypoints\n", atoi(e), road.size()); }
        else printf("[test] this land has no pass %d\n", atoi(e));
    }
    // VX_BOT_SITE=n: the test walker goes into one of the further sites: cave system n (1, 2, 3), dungeon n - 10 (11, 12)
    // or mine n - 20 (21). The first of each kind are --bot, --bot dungeon and --bot city.
    if (const char* e = getenv("VX_BOT_SITE")) {
        std::vector<vec3> road; bool mine = false;
        for (const vec3& q : info.siteRoads) { if (q.x == WorldInfo::kRoadMark) mine = (int)q.y == atoi(e); else if (mine) road.push_back(q); }
        const int n = atoi(e);
        if (road.size() > 2 && n > 10 && n < 20) {              // a dungeon: the stair needs the careful walker of --bot dungeon
            int k = 0;
            for (const auto& a : info.areas) if (a.kind == AR_DUNGEON && k++ == n - 10) info.abbeyDoor = a.pos + glm::vec3(-18.8f, 0, 0);
            info.botDungeonRoute.assign(road.begin() + 1, road.end()); opt.botRoute = 1;
            printf("[test] walking into site %d, %zu waypoints\n", n, road.size());
        }
        else if (road.size() > 2 && n >= 30) {                  // a hand-drawn map under the castle (30) or a cave system (40 + its index): the stair walker of --bot tower
            info.botTowerRoute = road; opt.botRoute = 3;
            printf("[test] walking into site %d, %zu waypoints\n", n, road.size());
        }
        else if (road.size() > 2) { info.botCaveRoute = road; info.spawn.x = road[0].x; info.spawn.z = road[0].z; opt.hasSpawn = true; printf("[test] walking into site %d, %zu waypoints\n", n, road.size()); }
        else printf("[test] this land has no site %d\n", n);
    }
    // VX_BOT_CAREFUL=1 with --bot city: the stair walker of --bot tower takes the mine's route (for mines drawn by hand).
    if (getenv("VX_BOT_CAREFUL") && opt.botRoute == 2 && info.botCityRoute.size() > 1) { info.botTowerRoute = info.botCityRoute; opt.botRoute = 3; }
    // VX_BOT_LINE="x0,z0,x1,z1": the test walker goes straight from one point to the other (to check what stops it).
    if (const char* e = getenv("VX_BOT_LINE")) {
        float x0, z0, x1, z1;
        if (sscanf(e, "%f,%f,%f,%f", &x0, &z0, &x1, &z1) == 4) {
            info.botCaveRoute.clear();
            for (int i = 0; i <= 8; i++) info.botCaveRoute.push_back(vec3(x0 + (x1 - x0) * i / 8.f, 0, z0 + (z1 - z0) * i / 8.f));
            info.spawn.x = x0; info.spawn.z = z0; opt.hasSpawn = true;
            printf("[test] walking straight from (%.0f, %.0f) to (%.0f, %.0f)\n", x0, z0, x1, z1);
        }
    }
    vec3 start = opt.hasCam ? opt.cam.pos : info.spawn;
    renderer.skipWorldUploads = opt.painted;
    renderer.surfaceSheen = opt.sheen;
    renderer.undersides = opt.undersides; renderer.dayWindows = opt.dayWindows; renderer.softShade = opt.softShade; renderer.mirrors = opt.mirrors;
    renderer.figureMap = opt.figureMap; renderer.figureContact = opt.figureContact;
    renderer.taa = opt.taa && !opt.painted; renderer.sharpen = opt.sharpen; renderer.lightShadows = opt.lightShadows; renderer.softSun = opt.softSun; renderer.bloom = opt.bloom; renderer.shafts = opt.shafts; renderer.figureShadows = opt.figureShadows; renderer.bounceLight = opt.bounce; renderer.figureShading = opt.figureShading; renderer.bendLimbs = opt.bendLimbs; renderer.shine = opt.shine; renderer.reflections = opt.reflections; renderer.shapes = opt.shapes; renderer.shapeRange = opt.shapeRange;
    renderer.setOutputSize(opt.renderW, opt.renderH);
    renderer.uploadWorld(world);
    stream.loadAround(start);
    if (opt.hasSpawn) {
        RayHit h = world.raycast(vec3(info.spawn.x, info.spawn.y + 40.f, info.spawn.z), vec3(0, -1, 0), 120.f);
        if (h.hit) info.spawn.y = h.pos.y + 0.05f;
        if (!opt.hasCam) start = info.spawn;
    }
    renderer.syncWorldEdits(world);
    printf("[world] opened %s in %.1fs: %s\n", cache.c_str(), now() - t0, stream.status().c_str());
    LightVolume lightVol;
    lightVol.init(world.dim, ivec3(384, 192, 384), worldgen::kLiftVox * VOXEL_SIZE);
    lightVol.recenter(start, true);
    {
        std::vector<std::pair<ivec3, ivec3>> boxes;
        loadLightBlocks(lightVol, lightStore, 1 << 30, boxes);
    }
    renderer.uploadLightVolume(lightVol);

    // The painted renderer comes first: the game's models are meshed smooth for it as they are made.
    PaintedWorld paintedWorld;
    if (opt.painted) {
        if (!paintedWorld.init(findShaderDir(argv[0]))) { fprintf(stderr, "Painted renderer init failed\n"); return 1; }
        paintedWorld.nearRadius = opt.paintNear; paintedWorld.farRadius = opt.paintFar;
        renderer.painted = &paintedWorld;
        g_smoothMesher = paintedModelMesh;
        VoxelModel::organic = true; VoxelModel::sculpted = true;
    }
    Game game;
    // With the temporal pass three quarters of the rays build the full picture (measured on the M4: 110 fps average and
    // 66 fps 1% low against 96 and 50 for one ray per pixel without it). Without it every pixel gets its ray.
    game.renderScale = opt.scale > 0 ? opt.scale : (opt.taa && !opt.painted ? 0.75f : 1.f);
    game.gfx.w = opt.renderW; game.gfx.h = opt.renderH; game.gfx.fullscreen = opt.fullscreen; game.gfx.taa = opt.taa; game.gfx.torchShadows = opt.lightShadows > 0;
    game.gfx.bounce = opt.bounce; game.gfx.figures = opt.figureShading; game.gfx.figShadows = opt.figureMap; game.gfx.softShade = opt.softShade; game.gfx.mirrors = opt.mirrors; game.gfx.limbs = opt.bendLimbs; game.gfx.shine = opt.shine; game.gfx.reflections = opt.reflections; game.gfx.shapes = opt.shapes; game.gfx.sway = gfxSway; game.gfx.hitKick = gfxKick; game.gfx.farDetail = gfxFar && opt.farDetail != 0; renderer.farDetail = game.gfx.farDetail ? opt.farDetail : 0; game.gfx.softSun = opt.softSun; game.gfx.glow = opt.bloom > 0; game.gfx.shafts = opt.shafts > 0;
    g_assetDir = findAssetDir(argv[0]);
    VoxelModel::meshFigures = opt.meshFigures && !opt.painted;
    if (opt.fineFigures && !opt.painted) { VoxelModel::sculpted = true; VoxelModel::organic = true; }       // must be set before the models are built
    // Music and sound: not in the measuring and picture-taking runs, unless a test asks for a recording.
    audio::init(g_assetDir, opt.audio && ((!opt.benchmark && opt.screenshot.empty() && opt.paintBench <= 0) || getenv("VX_AUDIO_DUMP")));
    game.init(window, &world, &info, &lightVol, &renderer, opt, &stream, &lightStore);
    if (opt.painted) paintedWorld.build(world, start);

    Benchmark bench;
    if (opt.benchmark) bench.start(opt.benchSeconds, info);

    const double tProgramStart = now();
    double last = now(), fpsTimer = last;
    int fpsFrames = 0, frameIndex = 0, benchPass = 0;
    float fps = 0, cpuMs = 0;
    while (!glfwWindowShouldClose(window)) {
        double t = now();
        static double worstFrame = 0;
        worstFrame = std::max(worstFrame, t - last);
        float dt = (float)std::min(t - last, 0.1);
        { static const char* fixed = getenv("VX_DT"); if (fixed) dt = (float)atof(fixed); }     // test hook: a fixed step, so a slow software renderer moves things as far per frame as a fast GPU does
        last = t;
        glfwPollEvents();
        int fbW, fbH;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        if (fbW == 0 || fbH == 0) continue;

        if (opt.benchmark) {
            CamPose pose;
            bench.note(dt, renderer);
            if (!bench.update(dt, renderer.gpuMs, pose)) {
                struct Pass { const char* label; int shadows, ao, variant; };
                static const Pass passes[] = {
                    { "default (shadow map, fast AO)", 1, 1, 0 }, { "shadow map, full AO", 1, 2, 0 },
                    { "fully traced shadows, full AO", 3, 2, 0 }, { "shadow map, AO off", 1, 0, 0 },
                    { "experiment: creatures not drawn", 1, 1, 1024 }, { "experiment: creatures drawn unlit", 1, 1, 32 },
                    { "experiment: world traversal only, no shading", 1, 1, 512 }, { "experiment: rays capped at half the steps", 1, 1, 128 },
                    { "experiment: no flat leaps", 1, 1, 256 }, { "experiment: exact voxels at any distance", 1, 1, 16 },
                    { "default (repeat)", 1, 1, 0 } };
                const int nPasses = (int)(sizeof(passes) / sizeof(passes[0]));
                bench.report(renderer, world, fbSizeString(window), opt.profile ? passes[benchPass].label : "current settings", benchPass > 0);
                if (!opt.profile || ++benchPass >= nPasses) break;
                game.setQuality(passes[benchPass].shadows, passes[benchPass].ao);
                game.variant = passes[benchPass].variant;
                bench.start(opt.benchSeconds, info);
                continue;
            }
            game.setCameraOverride(pose);
        }
        if (opt.paintBench > 0) {
            // first half: two slow turns on the spot at eye height; second half: a circle of 60 m flown at 9 m/s, 7 m up,
            // which makes the meshes follow. The first second is warm-up.
            static double tStart = t; static std::vector<float> ms[2]; static double tris = 0, gpu = 0; static int maxPending = 0; static size_t frames = 0;
            double e = t - tStart, half = opt.paintBench * 0.5;
            int phase = e < 1.0 + half ? 0 : 1;
            CamPose pose;
            vec3 eye = start + vec3(0, opt.hasCam ? 0.f : 1.7f, 0);
            if (phase == 0) { pose.pos = eye; pose.yaw = (float)(e / half * 12.566); pose.pitch = -0.1f; }
            else {
                float a = (float)((e - 1.0 - half) * 9.0 / 30.0);
                pose.pos = eye + vec3(30.f * std::sin(a), 7.f * std::min(1.f, a * 2.f), 30.f - 30.f * std::cos(a));
                pose.yaw = a + 1.5708f; pose.pitch = -0.22f;
            }
            game.setCameraOverride(pose);
            if (e > 1.0) { ms[phase].push_back(dt * 1000.f); tris += paintedWorld.drawnTris; gpu += renderer.gpuMs; maxPending = std::max(maxPending, paintedWorld.pendingJobs); ++frames; }
            if (e > 1.0 + opt.paintBench && !ms[0].empty() && !ms[1].empty()) {
                printf("[paint-bench] %s, %dx%d internal, %s\n", renderer.gpuName.c_str(), renderer.renderW, renderer.renderH, fbSizeString(window).c_str());
                for (int ph = 0; ph < 2; ++ph) {
                    std::vector<float> s2 = ms[ph]; std::sort(s2.begin(), s2.end());
                    double sum = 0; for (float m : s2) sum += m;
                    size_t n = s2.size(), worst1 = std::max<size_t>(1, n / 100);
                    double low = 0; for (size_t i = n - worst1; i < n; ++i) low += s2[i];
                    printf("  %s: %zu frames, %.1f fps average, 1%% low %.1f fps, slowest frame %.1f ms\n", ph == 0 ? "turning on the spot" : "flying a circle   ", n, 1000.0 * n / sum, 1000.0 / (low / worst1), s2[n - 1]);
                }
                printf("  GPU %.2f ms average, %.2f M triangles drawn per frame (%.2f M built, %.0f k cards), most groups waiting at once %d, groups meshed again after edits %zu\n",
                       gpu / frames, tris / frames / 1e6, paintedWorld.builtTris / 1e6, paintedWorld.builtCards / 1e3, maxPending, paintedWorld.remeshed);
                fflush(stdout);
                break;
            }
        }
        double tg0 = now();
        game.update(dt);
        game.audioFrame(dt);
        double tg1 = now();
        if (game.gfxDirty) {       // the graphics menu changed something
            game.gfxDirty = false;
            const GraphicsSettings& g = game.gfx;
            if (g.taa != opt.taa) { opt.taa = g.taa; renderer.taa = g.taa && !opt.painted; game.renderScale = renderer.taa ? 0.75f : 1.f; renderer.resetHistory(); }
            if (g.torchShadows != (renderer.lightShadows > 0)) renderer.lightShadows = g.torchShadows ? std::max(opt.lightShadows, 2) : 0;
            renderer.softSun = g.softSun; renderer.bounceLight = g.bounce; renderer.figureShading = g.figures; renderer.figureMap = renderer.figureContact = g.figShadows; renderer.softShade = g.softShade; renderer.mirrors = g.mirrors; renderer.bendLimbs = g.limbs; renderer.shine = g.shine; renderer.reflections = g.reflections; renderer.shapes = g.shapes;
            renderer.farDetail = g.farDetail ? opt.farDetail : 0;       // the sketches stay in memory: the switch only stops the tracer from following them
            if (g.glow != (renderer.bloom > 0)) renderer.bloom = g.glow ? (opt.bloom > 0 ? opt.bloom : 0.6f) : 0.f;
            if (g.shafts != (renderer.shafts > 0)) renderer.shafts = g.shafts ? (opt.shafts > 0 ? opt.shafts : 0.5f) : 0.f;
            const bool sized = g.w != opt.renderW || g.h != opt.renderH;
            if (sized) { opt.renderW = g.w; opt.renderH = g.h; renderer.setOutputSize(g.w, g.h); }
            if (g.fullscreen != opt.fullscreen || (sized && !g.fullscreen)) {
                opt.fullscreen = g.fullscreen;
                GLFWmonitor* mon = glfwGetPrimaryMonitor();
                const GLFWvidmode* vm = mon ? glfwGetVideoMode(mon) : nullptr;
                if (g.fullscreen && vm) glfwSetWindowMonitor(window, mon, 0, 0, vm->width, vm->height, vm->refreshRate);
                else {      // a window as large as the picture, or as the screen allows
                    int ww = g.w, wh = g.h;
                    if (vm) { ww = std::min(ww, vm->width); wh = std::min(wh, vm->height - 60); }
                    glfwSetWindowMonitor(window, nullptr, 40, 60, ww, wh, 0);
                }
                glfwSwapInterval(uncapped ? 0 : 1);
            }
            if (!g.save(gfxPath)) fprintf(stderr, "could not write %s\n", gfxPath.c_str());
            printf("[graphics] %dx%d %s, smooth edges %d, torch shadows %d, soft sun %d, bounced sunlight %d, glow %d, light shafts %d\n", g.w, g.h, g.fullscreen ? "fullscreen" : "window",
                   (int)g.taa, (int)g.torchShadows, (int)g.softSun, (int)g.bounce, (int)g.glow, (int)g.shafts);
            continue;       // sizes are read afresh at the top of the next frame
        }
        {
            int w = std::max(160, (int)(opt.renderW * game.renderScale + 0.5f)), h = std::max(90, (int)(opt.renderH * game.renderScale + 0.5f));
            if (w != renderer.renderW || h != renderer.renderH) renderer.resizeRender(w, h);
        }
        double tu0 = now();
        renderer.syncWorldEdits(world);
        double tu1 = now();
        renderer.lastUploadMs = (tu1 - tu0) * 1000; renderer.statUploadMs += renderer.lastUploadMs;
        renderer.statUploadWorst = std::max(renderer.statUploadWorst, renderer.lastUploadMs);
        if (renderer.lastUploadMs > 0.05) ++renderer.statUploadFrames;
        ++renderer.statUploadN;

        FrameParams fp = game.frameParams((float)renderer.renderW / (float)renderer.renderH);
        if (opt.painted && opt.hasSun) {
            float az = radians(opt.sunAz), el = radians(opt.sunEl);
            fp.sunDir = vec3(std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az)); fp.sunMapValid = false;
        }
        renderer.beginFrame(fp);
        double td0 = now();
        game.drawEntities();
        double td1 = now();
        renderer.lastGameMs = (tg1 - tg0) * 1000; renderer.lastDrawMs = (td1 - td0) * 1000;
        renderer.statGameMs += (tg1 - tg0) * 1000; renderer.statDrawMs += (td1 - td0) * 1000; ++renderer.statCpuFrames;
        renderer.statGameWorst = std::max(renderer.statGameWorst, (tg1 - tg0) * 1000); renderer.statDrawWorst = std::max(renderer.statDrawWorst, (td1 - td0) * 1000);
        renderer.endFrame(fbW, fbH);
        game.drawHud(fbW, fbH, fps, cpuMs, renderer.gpuMs, opt.benchmark ? bench.statusLine() : std::string());
        renderer.flushHud(fbW, fbH);

        ++frameIndex;
        if (opt.chop && !opt.screenshot.empty()) {       // a numbered sequence of the tree coming down
            static int taken = 0;
            if (game.shotRequest > taken) {
                glFinish();
                renderer.screenshot(opt.screenshot + "_" + std::to_string(taken) + ".png", fbW, fbH);
                if (++taken >= 12) break;
            }
        } else if (const char* shots = getenv("VX_SHOTS")) {     // test hook: numbered pictures whenever the game asks for one (a fight in turns does)
            static int taken = 0;
            if (game.shotRequest > taken) {
                glFinish();
                const std::string name = std::string(shots) + "_" + std::to_string(taken) + ".png";
                if (renderer.screenshot(name, fbW, fbH)) printf("wrote %s\n", name.c_str());
                ++taken;
            }
        } else if (!opt.screenshot.empty() && frameIndex >= (renderer.taa ? std::max(opt.screenshotFrame, 24) : opt.screenshotFrame)) {       // the temporal pass needs its 16 frames
            glFinish();
            if (renderer.screenshot(opt.screenshot, fbW, fbH)) printf("wrote %s (%dx%d window, %dx%d internal)\n", opt.screenshot.c_str(), fbW, fbH, renderer.renderW, renderer.renderH);
            break;
        }
        if (opt.quitAfter > 0 && t - tProgramStart > opt.quitAfter) break;
        glfwSwapBuffers(window);

        ++fpsFrames;
        if (t - fpsTimer >= 0.5) {
            fps = (float)(fpsFrames / (t - fpsTimer));
            cpuMs = (float)((t - fpsTimer) * 1000.0 / fpsFrames);
            fpsFrames = 0; fpsTimer = t;
            if (opt.chop) {
                printf("[perf] %.0f fps, frame %.1f ms, worst %.1f ms, GPU %.1f ms; worst game update %.1f ms, entity drawing %.1f ms", fps, cpuMs, worstFrame * 1000.0, renderer.gpuMs, renderer.statGameWorst, renderer.statDrawWorst);
                if (opt.painted) printf(", painted update %.1f ms (%d groups waiting)", paintedWorld.worstUpdateMs, paintedWorld.pendingJobs);
                printf("\n"); fflush(stdout);
                renderer.statGameWorst = renderer.statDrawWorst = 0; paintedWorld.worstUpdateMs = 0;
            }
            // VX_FPS=1: the frame rate twice a second, marked while a fight in turns is on (measuring party mode)
            static const bool fpsLog = getenv("VX_FPS") != nullptr;
            if (fpsLog) { printf("[fps] %.1f fps, worst frame %.1f ms, GPU %.1f ms%s\n", fps, worstFrame * 1000.0, renderer.gpuMs, game.inFight() ? "  fight" : ""); fflush(stdout); }
            worstFrame = 0;
        }
    }
    game.leaving();            // the game in play is kept as the autosave
    audio::shutdown();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
