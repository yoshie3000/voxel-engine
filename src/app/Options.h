#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <glm/glm.hpp>

struct CamPose { glm::vec3 pos{0}; float yaw = 0, pitch = 0; };

struct Options {
    int renderW = 2560, renderH = 1440;    // internal ray tracing resolution
    int windowW = 1600, windowH = 900;
    // macOS composites every window, so nothing tears with vsync off, and with it on a frame that
    // misses a refresh by a hair is held for a whole extra one (50 fps on a 100 Hz display).
#ifdef __APPLE__
    bool noVsync = true;
#else
    bool noVsync = false;
#endif
    bool fullscreen = false, regen = false;
    float rebuildX = 0, rebuildZ = 0, rebuildR = 0;      // --rebuild-area
    bool benchmark = false, profile = false; float benchSeconds = 100.f;
    uint32_t seed = 1337;
    std::string screenshot; int screenshotFrame = 3;
    std::string map;                       // --map: write a top-down map of the seed's land and exit
    bool sites = false;                    // --sites: print the dungeon, the caves and the towers the seed gives, room by room, and exit
    bool hasCam = false; CamPose cam;
    bool oldSchool = false;                    // --old-school: start in the old-school view from above (V switches in play)
    bool firstPerson = false;                  // --first-person: start seen through the hero's eyes (V switches in play)
    int shadowMode = 1;
    int aoMode = 1;
    bool fly = false, enemies = true, hud = true, help = true, bot = false, chop = false, gallery = false;
    int debug = 0, variant = 0;
    int botRoute = 0;                      // 0 = forest and caves, 1 = abbey and dungeon
    bool hasIgnite = false, hasSmash = false; glm::vec3 ignite{0}, smash{0};   // test hooks: start a fire / hammer a spot
    bool party = false, cutaway = true;    // --party: all four heroes, fights in turns; --no-cutaway: the fight camera stays under roofs
    int hero = -1; bool choose = false;    // --hero picks one and skips the selection screen
    int title = -1;                        // --title, --no-title: the title screen at launch (by default whenever a person plays)
    bool newHeroes = false, sheet = false; int level = 0;    // character statistics: see the help text
    int poolBricks = 3400, poolFine = 520;     // thousands of bricks held in memory (and on the GPU); poolFine of them for 1.25 cm structures
    bool hasSpawn = false; float spawnX = 0, spawnZ = 0, spawnYaw = 0;   // --spawn: test hook, the hero starts elsewhere
    float quitAfter = 0;                   // --quit-after SEC: leave after SEC seconds of running (test runs)
    float paintBench = 0;                  // --paint-bench SEC: turn on the spot and report frame rates
    bool undersides = true, dayWindows = true, softShade = true, mirrors = true;     // environment light: see Renderer.h
    bool sheen = false;              // dry stone, slate, wood and leaves throw back sun, sky and lamps at a slant
    bool figureMap = true, figureContact = true;     // figures throw the shadow of their own shape; they darken the land beside them out of the sun too
    bool bendLimbs = true; bool shine = true; bool reflections = true; bool shapes = true; bool meshFigures = true; float shapeRange = 5.f; bool fineFigures = true, bounce = true, figureShading = true; int figureShadows = 8; float bloom = 0.6f; float shafts = 0.f; bool softSun = true; int lightShadows = 2;      // --light-shadows N
    bool taa = true; int taaQuality = 1; float scale = 0.f, sharpen = 0.25f;     // --taa on|off, --scale F, --sharpen F (see Renderer.h)
    bool painted = false; float paintNear = 48.f, paintFar = 150.f; bool hasSun = false; float sunAz = 0, sunEl = 0;   // --renderer painted
    float loadRadius = 66.f;                   // meters around the camera kept at full detail
    float viewDist = 640.f;                    // meters a ray travels before the land is lost in the haze
    float farRadius = 170.f;                   // meters around the camera drawn in 20 cm blocks; beyond, in 1.6 m blocks
    int poolPages = 420;                       // thousands of pages held in memory (and on the GPU)
    int farDetail = 3; int poolSketches = 20000;   // --far-detail off|land|bricks|on, --sketches THOUSANDS: see WorldStream.h
    int look = 1;                              // --look gothic (default) or classic: the colours and the mood, not the buildings
    std::string weather;                       // --weather: empty = the default for the kind of run
    int sway = 3; float swayRange = 14.f;      // --sway: what the wind moves in the ray tracer (bit 0 grass, bit 1 leaves), --sway-range
    bool cloudShadows = true; int rainDrops = 9000;
    bool audio = true;                         // --no-audio: no music and no sound
    float startHour = -1, dayMinutes = -1;     // --time, --day-minutes (below zero: the default for the kind of run)

    bool parse(int argc, char** argv) {
        for (int i = 1; i < argc; ++i) {
            std::string a = argv[i];
            auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
            if (a == "--res") { sscanf(next(), "%dx%d", &renderW, &renderH); }
            else if (a == "--window") { sscanf(next(), "%dx%d", &windowW, &windowH); }
            else if (a == "--fullscreen") fullscreen = true;
            else if (a == "--novsync") noVsync = true;
            else if (a == "--vsync") noVsync = false;
            else if (a == "--regen") regen = true;
            else if (a == "--rebuild-area") { if (sscanf(next(), "%f,%f,%f", &rebuildX, &rebuildZ, &rebuildR) != 3 || rebuildR <= 0) { fprintf(stderr, "--rebuild-area wants X,Z,R in meters\n"); return false; } }
            else if (a == "--benchmark") { benchmark = true; if (i + 1 < argc && argv[i + 1][0] != '-') benchSeconds = (float)atof(next()); }
            else if (a == "--profile") { benchmark = true; profile = true; benchSeconds = 34.f; if (i + 1 < argc && argv[i + 1][0] != '-') benchSeconds = (float)atof(next()); }
            else if (a == "--seed") seed = (uint32_t)atoi(next());
            else if (a == "--screenshot") screenshot = next();
            else if (a == "--map") map = next();
            else if (a == "--world") next();                 // read in main(): the hand-drawn world map
            else if (a == "--mega") next();                  // read in main(): which saved mega dungeon the world holds
            else if (a == "--mega-area") next();             // read in main(): with --mega-test, the area the hero starts in
            else if (a == "--mega-test") {}                  // read in main(): a quick land over the mega dungeon alone
            else if (a == "--sites") sites = true;
            else if (a == "--frame") screenshotFrame = atoi(next());
            else if (a == "--cam") { hasCam = true; fly = true; sscanf(next(), "%f,%f,%f,%f,%f", &cam.pos.x, &cam.pos.y, &cam.pos.z, &cam.yaw, &cam.pitch); cam.yaw = glm::radians(cam.yaw); cam.pitch = glm::radians(cam.pitch); }
            else if (a == "--fly") fly = true;
            else if (a == "--first-person") firstPerson = true;
            else if (a == "--old-school") oldSchool = true;
            else if (a == "--no-shadows") shadowMode = 0;
            else if (a == "--shadows") { std::string m = next(); shadowMode = m == "off" ? 0 : m == "edges" ? 2 : m == "traced" ? 3 : 1; }
            else if (a == "--no-ao") aoMode = 0;
            else if (a == "--ao") { std::string m = next(); aoMode = m == "off" ? 0 : m == "full" ? 2 : 1; }
            else if (a == "--no-enemies") enemies = false;
            else if (a == "--no-hud") hud = false;
            else if (a == "--no-help") help = false;
            else if (a == "--bot") { bot = true; if (i + 1 < argc && argv[i + 1][0] != '-') { std::string r = next(); botRoute = r == "dungeon" ? 1 : r == "city" ? 2 : r == "tower" ? 3 : 0; } }
            else if (a == "--chop") chop = true;
            else if (a == "--gallery") gallery = true;
            else if (a == "--choose") choose = true;
            else if (a == "--title") title = 1;
            else if (a == "--no-title") title = 0;
            else if (a == "--party") party = true;
            else if (a == "--no-cutaway") cutaway = false;
            else if (a == "--hero") { std::string h = next(); hero = h == "wizard" ? 1 : h == "thief" ? 2 : h == "priest" ? 3 : 0; }
            else if (a == "--new-heroes") newHeroes = true;
            else if (a == "--sheet") sheet = true;
            else if (a == "--level") level = atoi(next());
            else if (a == "--ignite") { hasIgnite = true; sscanf(next(), "%f,%f,%f", &ignite.x, &ignite.y, &ignite.z); }
            else if (a == "--smash") { hasSmash = true; sscanf(next(), "%f,%f,%f", &smash.x, &smash.y, &smash.z); }
            else if (a == "--debug") debug = atoi(next());
            else if (a == "--variant") variant = atoi(next());
            else if (a == "--pool") { poolBricks = atoi(next()); poolFine = std::min(poolFine, poolBricks / 4); }
            else if (a == "--radius") loadRadius = (float)atof(next());
            else if (a == "--far") farRadius = (float)atof(next());
            else if (a == "--view") viewDist = std::max(100.f, (float)atof(next()));
            else if (a == "--pages") poolPages = atoi(next());
            else if (a == "--far-detail") { std::string v = next(); farDetail = v == "off" ? 0 : (v == "land" ? 1 : (v == "bricks" ? 2 : 3)); }
            else if (a == "--sketches") poolSketches = atoi(next());
            else if (a == "--spawn") { hasSpawn = true; sscanf(next(), "%f,%f,%f", &spawnX, &spawnZ, &spawnYaw); }
            else if (a == "--quit-after") { quitAfter = (float)atof(next()); }
            else if (a == "--paint-bench") { paintBench = (float)atof(next()); }
            else if (a == "--shafts") shafts = (float)atof(next());
            else if (a == "--characters") meshFigures = std::string(next()) != "voxel";
            else if (a == "--figures") fineFigures = std::string(next()) != "coarse";
            else if (a == "--figure-shading") figureShading = std::string(next()) != "off";
            else if (a == "--limbs") bendLimbs = std::string(next()) != "stiff";
            else if (a == "--shine") shine = std::string(next()) != "off";
            else if (a == "--sheen") sheen = std::string(next()) != "off";
            else if (a == "--undersides") undersides = std::string(next()) != "off";
            else if (a == "--day-windows") dayWindows = std::string(next()) != "off";
            else if (a == "--soft-shade") softShade = std::string(next()) != "off";
            else if (a == "--mirrors") mirrors = std::string(next()) != "off";
            else if (a == "--reflections") reflections = std::string(next()) != "off";
            else if (a == "--shapes") shapes = std::string(next()) != "off";
            else if (a == "--shape-range") shapeRange = (float)atof(next());
            else if (a == "--bounce") bounce = std::string(next()) != "off";
            else if (a == "--figure-shadows") figureShadows = atoi(next());
            else if (a == "--figure-map") figureMap = std::string(next()) != "off";
            else if (a == "--figure-contact") figureContact = std::string(next()) != "off";
            else if (a == "--bloom") bloom = (float)atof(next());
            else if (a == "--sun-edges") { std::string m = next(); softSun = m != "hard"; }
            else if (a == "--light-shadows") lightShadows = atoi(next());
            else if (a == "--taa") { std::string r = next(); taa = r != "off"; }
            else if (a == "--scale") { scale = (float)atof(next()); if (scale < 0.3f) scale = 0.3f; if (scale > 1.f) scale = 1.f; }
            else if (a == "--taa-quality") taaQuality = atoi(next());
            else if (a == "--sharpen") sharpen = (float)atof(next());
            else if (a == "--renderer") { std::string r = next(); painted = r == "painted"; }
            else if (a == "--paint-radius") { sscanf(next(), "%f,%f", &paintNear, &paintFar); }
            else if (a == "--sun") { hasSun = true; sscanf(next(), "%f,%f", &sunAz, &sunEl); }
            else if (a == "--look") { std::string l = next(); look = l == "classic" ? 0 : 1; }
            else if (a == "--time") startHour = (float)atof(next());
            else if (a == "--day-minutes") dayMinutes = (float)atof(next());
            else if (a == "--weather") weather = next();
            else if (a == "--no-audio") audio = false;
            else if (a == "--no-sway") sway = 0;
            else if (a == "--sway") { std::string m = next(); sway = m == "off" ? 0 : m == "leaves" ? 2 : m == "grass" ? 1 : 3; }
            else if (a == "--sway-range") swayRange = (float)atof(next());
            else if (a == "--no-cloud-shadows") cloudShadows = false;
            else if (a == "--rain-drops") rainDrops = atoi(next());
            else {
                printf("Voxel engine demo\n"
                       "  --res WxH          internal ray tracing resolution (default 2560x1440)\n"
                       "  --window WxH       window size (default 1600x900)\n"
                       "  --fullscreen       fullscreen on the primary monitor\n"
                       "  --benchmark [sec]  fly a fixed camera path with vsync off and report fps (default 100 s)\n"
                       "  --profile [sec]    benchmark (default 34 s per pass) repeated with features and --variant switches toggled\n"
                       "  --vsync / --novsync   wait for the display refresh or not (default: off on macOS, on elsewhere)\n"
                       "  --seed N           world seed (default 1337): every seed gives a different land, always with the castle,\n"
                       "                     the abbey over its dungeon and the cave system somewhere in it\n"
                       "  --map f.bmp        write a top-down map of the land the seed gives and exit (no window, takes seconds)\n"
                       "  --world f          lay the land out from the hand-drawn world map f (none: by the seed alone); see docs/WORLD_MAPS.md\n"
                       "  --read-world f [out] [--squares W H]  read a world map (text, or a picture in the map colours) and write it as map text\n"
                       "  --read-map f [out] read a map on squared paper (picture or text) and write it as map text; see docs/DUNGEON_MAPS.md\n"
                       "  --sites            print the dungeon, the caves and the towers the seed gives, as the dice fell, and exit\n"
                       "  --regen            regenerate the world even if a cached one exists\n"
                       "  --rebuild-area X,Z,R  build the land within R meters of (X, Z) anew inside the world already saved, and exit:\n"
                       "                     takes a mended generator into an old world in minutes (close the game first)\n"
                       "  --radius M         meters around the camera kept at full detail (default 66); further land is drawn in 20 cm blocks\n"
                       "  --view M           meters a ray travels before the land is lost in the haze (default 640)\n"
                       "  --far M            meters around the camera whose 20 cm pages are held (default 170; drawn in 5 cm cells, see\n"
                       "                     --far-detail); beyond that the land costs no memory but its sketch\n"
                       "  --pages N          room for N thousand pages, the 20 cm form of the land (default 420, about 1.7 GB with the GPU's copy)\n"
                       "  --far-detail MODE  on (default): far land is drawn from sketches, 5 cm cells within --far and 40 cm cells beyond.\n"
                       "                     off: 20 cm and 1.6 m blocks as before. land / bricks: only the 40 cm / only the 5 cm sketches\n"
                       "  --sketches N       room for N thousand sketches of far bricks (default 20000, 16 bytes each in memory and on the GPU)\n"
                       "  --pool N           room for N thousand bricks in memory and on the GPU (default 3400, about 1.8 GB each)\n"
                       "  --paint-bench SEC  the camera turns on the spot, then flies a 60 m circle, SEC seconds in all; frame rates are printed\n"
                       "  --spawn X,Z,YAW    test hook: the hero starts on the ground at X,Z (meters) facing YAW degrees\n"
                       "  --look NAME        gothic (default: muted colours, cold light, mist) or classic (the bright colours of before)\n"
                       "  --shafts F         light shafts: how strongly sunlit air shows against shaded air (default 0 = none, try 0.5; costs about 5 fps; needs --taa on)\n"
                       "  --figures fine|coarse  heroes, goblin and troll from rounded sculpts in 0.625 cm cubes, and rounded creature bodies (default fine)\n"
                       "  --reflections on|off     water mirrors banks, trees and walls up to 45 m off; costs a few frames at lakes (default on)\n"
                       "  --shapes on|off          grass drawn as tapering blades and leaves as tilted plates near the camera (default on)\n"
                       "  --shape-range M          how far from the camera they are shaped (default 5; 8 costs about 5 fps in the worst moments of forest and swamp)\n"
                       "  --shine on|off           rain-wet ground and worked metal mirror the sky and glint (default on)\n"
                       "  --limbs bend|stiff       knees and elbows bend as figures walk and fight (default bend)\n"
                       "  --figure-shading on|off  heroes and creatures lit as part of the land: steel that mirrors sky, ground and lamps, darker creases and undersides (default on)\n"
                       "  --bounce on|off    sunlight thrown back by ground, walls and leaves, in their colour (default on)\n"
                       "  --figure-shadows N how many figures at most throw a shadow (default 8, at most 16, 0 = none)\n"
                       "  --sheen on|off           dry stone, slate, wood and leaves shine at a slant and toward the sun and lamps, by material (default off: on the Mac it showed only on sunlit roofs; needs --shine on)\n"
                       "  --figure-map on|off      figures near the hero throw the shadow of their true shape, on the land and on themselves (default on)\n"
                       "  --undersides on|off      eaves, ceilings of arches and boughs are lit by the ground under them, not by the sky (default on)\n"
                       "  --day-windows on|off     lit windows are dark glass by day and glow from dusk (default on)\n"
                       "  --soft-shade on|off      soft shading where large shapes meet, land and figures alike (screen pass, default on)\n"
                       "  --mirrors on|off         wet streets, water and panes mirror lamps, windows, walls and figures (screen pass, default on)\n"
                       "  --figure-contact on|off  the land under and beside a figure is darker, also out of the sun (default on)\n"
                       "  --bloom F          glow around lit windows, flames and other things brighter than white (default 0.6, 0 = none)\n"
                       "  --sun-edges M      soft (default: sun shadows widen with the distance from what casts them) or hard\n"
                       "  --light-shadows N  how many of the nearest carried lights and fires cast shadows (default 2, 0 = none)\n"
                       "  --taa on|off       temporal anti-aliasing: the picture is built from this frame's rays and the frames before (default on)\n"
                       "  --scale F          share of the resolution that is traced each frame, 0.3 to 1 (F7/F8 in the game). Default 0.75 with\n"
                       "                     --taa on, where the picture is still built at the full resolution, and 1 without\n"
                       "  --sharpen F        edge contrast restored after the temporal pass (default 0.25, 0 = none)\n"
                       "  --renderer NAME    voxel (default: ray traced cubes) or painted (look test: smooth meshes, brush strokes,\n"
                       "                     leaf cards, light shafts; built once around the start, does not follow edits yet)\n"
                       "  --paint-radius N,F painted renderer: meters meshed at 5 cm and at 20 cm around the start (default 48,150)\n"
                       "  --sun AZ,EL        painted renderer: where the sun stands, degrees (default: low autumn sun)\n"
                       "  --shadows MODE     off, map (default: baked sun shadow map), edges (map plus exact rays at shadow edges),\n"
                       "                     traced (one shadow ray per pixel)\n"
                       "  --ao MODE          off, fast (default: 4 neighbours per pixel), full (8 neighbours, darker inner corners)\n"
                       "  --no-shadows / --no-ao   disable sun shadows / voxel ambient occlusion\n"
                       "  --time H           the hour of the day the run starts at, 0 to 24 (default 8; benchmarks and screenshots: 12)\n"
                       "  --day-minutes M    minutes of real time a day and its night last (default 24; 0 stops the clock, as benchmarks\n"
                       "                     and screenshots do unless told otherwise)\n"
                       "  --weather KIND     auto (the weather changes by itself: the default in play), or clear, fair, overcast, rain,\n"
                       "                     storm to hold one (benchmarks and screenshots hold fair unless told otherwise)\n"
                       "  --sway WHAT        what the wind moves in the ray tracer: all (default), leaves, grass, off (--no-sway)\n"
                       "  --sway-range M     meters from the camera within which it does (default 14)\n"
                       "  --no-cloud-shadows clouds do not shade the land; --rain-drops N: streaks in the heaviest rain (default 9000)\n"
                       "  --no-audio         no music and no sound (F10 in the game: the music and sound editor)\n"
                       "  --fly              start in free camera mode\n"
                       "  --first-person     start in the first person view (V switches between it and over the shoulder)\n"
                       "  --cam x,y,z,yaw,pitch    free camera start pose (meters, degrees)\n"
                       "  --screenshot f.png [--frame N]   render N frames, save a PNG and exit\n"
                       "  --debug N          1 = traversal step heat map, 2 = normals, 3 = light volume\n"
                       "  --variant N        cost experiments, bit flags: 1 = unused, 2 = traced shadows within 30 m only,\n"
                       "                     4 = 40-step shadow rays, 8 = shadow rays go coarse after 5 cm\n"
                       "  --no-enemies, --no-hud, --no-help (no lines of key help at the bottom)\n"
                       "  --no-title         skip the title screen (it is skipped anyway when --hero, --bot and the like are given);\n"
                       "                     --title shows it even then\n"
                       "  --hero NAME        knight, wizard, thief or priest: start as that hero without the selection screen\n"
                       "  --party            full party: all four heroes set out, the others follow the one you lead, and a fight is\n"
                       "                     fought in turns in the order of an initiative roll, seen from above (T on the selection screen)\n"
                       "  --no-cutaway       the camera of a fight in turns does not look through roofs and tree tops, it stays under them\n"
                       "  --new-heroes       roll four fresh characters instead of loading heroes.sav (the selection screen sets their level, 1 to 5)\n"
                       "  --level N          this run only: the heroes start at level N (nothing is saved)\n"
                       "  --sheet            start with the character sheet open\n"
                       "  --bot [route]      the hero plays itself (automated gameplay test / attract mode): the path into the caves and on\n"
                       "                     to their objective chamber, or \"dungeon\" (in at the abbey door, to the dungeon's objective\n"
                       "                     room), \"tower\" (down into the rooms under a tower) or \"city\" (the dwarven city)\n"
                       "  --chop             the knight walks to the nearest tree and fells it (destruction test)\n");
                return false;
            }
        }
        return true;
    }
};
