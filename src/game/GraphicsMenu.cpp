// The graphics page of the menu (Tab, or F2 straight to it): screen resolution, fullscreen, and an on/off switch for each of the picture's refinements.
// The game stands still while it is open. main.cpp applies what was changed (Game::gfxDirty) and keeps it in graphics.cfg.
#include "game/Game.h"
#include "render/Renderer.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

using namespace glm;

namespace {
enum { ROW_RES, ROW_FULL, ROW_TAA, ROW_TORCH, ROW_SUN, ROW_BOUNCE, ROW_GLOW, ROW_FIGURES, ROW_FIGSHADOW, ROW_LIMBS, ROW_KICK, ROW_SHINE, ROW_SHAPES, ROW_SWAY, ROW_FAR, ROW_REFLECT, ROW_SOFT, ROW_MIRROR, ROW_SHAFTS, ROW_COUNT };
const char* kNames[ROW_COUNT] = { "SCREEN RESOLUTION", "FULLSCREEN", "SMOOTH EDGES", "TORCH AND FIRE SHADOWS", "SOFT SUN SHADOWS", "BOUNCED SUNLIGHT", "GLOW AROUND LIGHTS", "FIGURE SHADING", "FIGURE SHADOWS BY SHAPE", "BENDING LIMBS", "HITS JOLT THE VIEW", "WET AND METAL SHINE", "SHAPED GRASS AND LEAVES", "SWAYING GRASS AND LEAVES", "FAR LAND DETAIL", "WATER REFLECTIONS", "SOFT SHADING WHERE SHAPES MEET", "MIRROR IMAGES IN WET STREETS", "LIGHT SHAFTS" };
const char* kNotes[ROW_COUNT] = {      // at most 68 letters: one line of the panel
    "THE SIZE THE PICTURE IS DRAWN AT. SMALLER IS FASTER.",
    "FILL THE WHOLE SCREEN, OR PLAY IN A WINDOW.",
    "NO STAIR-STEPS OR SHIMMER, AND FASTER. OFF: SHARPER BUT SLOWER.",
    "CARRIED LIGHTS AND FIRES THROW SHADOWS. COSTS MOST UNDERGROUND.",
    "SUN SHADOWS SOFTEN WITH DISTANCE FROM WHAT CASTS THEM. FREE.",
    "GROUND, WALLS AND LEAVES THROW SUNLIGHT BACK IN THEIR COLOUR.",
    "WINDOWS, LAMPS, FLAMES AND SPELLS GLOW. COSTS A FEW FRAMES.",
    "FIGURES ARE LIT AS PART OF THE LAND: STEEL, SKIN, CLOTH, CREASES.",
    "FIGURES SHADE THE LAND AND THEMSELVES BY THEIR TRUE SHAPE.",
    "KNEES AND ELBOWS BEND AS FIGURES WALK AND FIGHT. FREE.",
    "THE VIEW KICKS WHEN A BLOW LANDS. OFF: IT STAYS STILL. FREE.",
    "RAIN-WET GROUND AND WORKED METAL MIRROR THE SKY AND GLINT.",
    "NEARBY GRASS IS DRAWN AS BLADES AND LEAVES AS PLATES, NOT CUBES.",
    "THE WIND MOVES NEARBY GRASS AND LEAVES. OFF: THEY STAND STILL.",
    "FAR TREES, TOWERS AND MEADOWS KEEP THEIR SHAPE. OFF: BLOCKS.",
    "WATER MIRRORS BANKS, TREES AND WALLS. COSTS A FEW FRAMES AT LAKES.",
    "CREASES AND CORNERS DARKEN SOFTLY, ON LAND AND FIGURES ALIKE.",
    "WET STREETS, WATER AND PANES MIRROR LAMPS, WALLS AND FIGURES.",
    "SUNBEAMS IN MISTY AIR. COSTS THE MOST. NEEDS SMOOTH EDGES.",
};

// The sizes on offer: the usual ones that fit the screen, the screen's own, and the one in use.
std::vector<ivec2> resolutions(ivec2 current) {
    std::vector<ivec2> v;
    ivec2 screen(1 << 30);
    if (GLFWmonitor* m = glfwGetPrimaryMonitor()) if (const GLFWvidmode* vm = glfwGetVideoMode(m)) screen = ivec2(vm->width, vm->height);
    const ivec2 usual[] = { {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1080}, {2560, 1440}, {3440, 1440}, {3840, 2160} };
    for (ivec2 u : usual) if (u.x <= screen.x && u.y <= screen.y) v.push_back(u);
    if (screen.x < (1 << 30)) v.push_back(screen);
    v.push_back(current);
    std::sort(v.begin(), v.end(), [](ivec2 a, ivec2 b) { return a.x * a.y != b.x * b.y ? a.x * a.y < b.x * b.y : a.x < b.x; });
    v.erase(std::unique(v.begin(), v.end(), [](ivec2 a, ivec2 b) { return a == b; }), v.end());
    return v;
}
}

bool GraphicsSettings::load(const std::string& path) {
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return false;
    char key[64]; int a = 0, b = 0;
    while (fscanf(f, "%63s %d %d", key, &a, &b) == 3) {
        const std::string k = key;
        if (k == "resolution" && a >= 320 && b >= 180 && a <= 16384 && b <= 16384) { w = a; h = b; }
        else if (k == "fullscreen") fullscreen = a != 0;
        else if (k == "smooth_edges") taa = a != 0;
        else if (k == "torch_shadows") torchShadows = a != 0;
        else if (k == "soft_sun") softSun = a != 0;
        else if (k == "bounced_sunlight") bounce = a != 0;
        else if (k == "glow") glow = a != 0;
        else if (k == "figure_shading") figures = a != 0;
        else if (k == "figure_shadows_by_shape") figShadows = a != 0;
        else if (k == "soft_shading") softShade = a != 0;
        else if (k == "mirror_images") mirrors = a != 0;
        else if (k == "bending_limbs") limbs = a != 0;
        else if (k == "hit_kick") hitKick = a != 0;
        else if (k == "shine") shine = a != 0;
        else if (k == "shaped_foliage") shapes = a != 0;
        else if (k == "swaying_foliage") sway = a != 0;
        else if (k == "far_detail") farDetail = a != 0;
        else if (k == "water_reflections") reflections = a != 0;
        else if (k == "light_shafts") shafts = a != 0;
    }
    fclose(f);
    return true;
}

bool GraphicsSettings::save(const std::string& path) const {
    FILE* f = fopen(path.c_str(), "w");
    if (!f) return false;
    fprintf(f, "resolution %d %d\nfullscreen %d 0\nsmooth_edges %d 0\ntorch_shadows %d 0\nsoft_sun %d 0\nbounced_sunlight %d 0\nglow %d 0\nfigure_shading %d 0\nfigure_shadows_by_shape %d 0\nbending_limbs %d 0\nshine %d 0\nwater_reflections %d 0\nshaped_foliage %d 0\nswaying_foliage %d 0\nlight_shafts %d 0\nfar_detail %d 0\nsoft_shading %d 0\nmirror_images %d 0\nhit_kick %d 0\n",
            w, h, (int)fullscreen, (int)taa, (int)torchShadows, (int)softSun, (int)bounce, (int)glow, (int)figures, (int)figShadows, (int)limbs, (int)shine, (int)reflections, (int)shapes, (int)sway, (int)shafts, (int)farDetail, (int)softShade, (int)mirrors, (int)hitKick);
    return fclose(f) == 0;
}

void Game::changeGraphics(int row, int dir) {
    switch (row) {
    case ROW_RES: {
        std::vector<ivec2> v = resolutions(ivec2(gfx.w, gfx.h));
        int cur = 0;
        for (int i = 0; i < (int)v.size(); ++i) if (v[i] == ivec2(gfx.w, gfx.h)) cur = i;
        cur = (cur + (dir < 0 ? (int)v.size() - 1 : 1)) % (int)v.size();
        gfx.w = v[cur].x; gfx.h = v[cur].y;
        break; }
    case ROW_FULL: gfx.fullscreen = !gfx.fullscreen; break;
    case ROW_TAA: gfx.taa = !gfx.taa; break;
    case ROW_TORCH: gfx.torchShadows = !gfx.torchShadows; break;
    case ROW_SUN: gfx.softSun = !gfx.softSun; break;
    case ROW_BOUNCE: gfx.bounce = !gfx.bounce; break;
    case ROW_GLOW: gfx.glow = !gfx.glow; break;
    case ROW_FIGURES: gfx.figures = !gfx.figures; break;
    case ROW_FIGSHADOW: gfx.figShadows = !gfx.figShadows; break;
    case ROW_SOFT: gfx.softShade = !gfx.softShade; break;
    case ROW_MIRROR: gfx.mirrors = !gfx.mirrors; break;
    case ROW_LIMBS: gfx.limbs = !gfx.limbs; break;
    case ROW_KICK: gfx.hitKick = !gfx.hitKick; break;
    case ROW_SHINE: gfx.shine = !gfx.shine; break;
    case ROW_SHAPES: gfx.shapes = !gfx.shapes; break;
    case ROW_SWAY: gfx.sway = !gfx.sway; break;
    case ROW_FAR: gfx.farDetail = !gfx.farDetail; break;
    case ROW_REFLECT: gfx.reflections = !gfx.reflections; break;
    case ROW_SHAFTS: gfx.shafts = !gfx.shafts; break;
    default: return;
    }
    gfxDirty = true;
}

// The keys of the graphics page of the menu (Menu.cpp opens and closes it).
bool Game::graphicsKeys() {
    if (keyPressed(GLFW_KEY_UP) | keyPressed(GLFW_KEY_W)) gfxRow = (gfxRow + ROW_COUNT - 1) % ROW_COUNT;
    if (keyPressed(GLFW_KEY_DOWN) | keyPressed(GLFW_KEY_S)) gfxRow = (gfxRow + 1) % ROW_COUNT;
    const bool back = keyPressed(GLFW_KEY_LEFT) | keyPressed(GLFW_KEY_A);
    const bool fwd = keyPressed(GLFW_KEY_RIGHT) | keyPressed(GLFW_KEY_D) | keyPressed(GLFW_KEY_ENTER) | keyPressed(GLFW_KEY_KP_ENTER) | keyPressed(GLFW_KEY_SPACE);
    if (back) changeGraphics(gfxRow, -1);
    else if (fwd) changeGraphics(gfxRow, 1);
    return true;
}

// Drawn as a page of the menu, which has set the scale and the place (Game::Menu).
void Game::drawGraphicsMenu(int, int, float) {
    const float s = menu.s;
    const float ts = s * 1.5f, lh = 18 * s;
    const float pw = 430 * s, ph = (ROW_COUNT * 18 + 78) * s;
    const float x0 = menu.x0 + (700 * s - pw) * 0.5f, y0 = menu.top;
    r->hudRect(x0, y0, pw, ph, vec4(0.05f, 0.06f, 0.08f, 0.94f));
    r->hudText(x0 + (pw - Renderer::textWidth("GRAPHICS", s * 2)) * 0.5f, y0 + 10 * s, s * 2, "GRAPHICS", vec4(1, 0.85f, 0.4f, 1));
    char buf[64];
    for (int i = 0; i < ROW_COUNT; ++i) {
        const float y = y0 + 36 * s + i * lh;
        const bool sel = i == gfxRow;
        if (sel) r->hudRect(x0 + 8 * s, y - 4 * s, pw - 16 * s, lh - 1 * s, vec4(0.85f, 0.7f, 0.35f, 0.22f));
        hit(x0 + 8 * s, y - 4 * s, pw - 16 * s, lh - 1 * s, 5 /* HIT_GFX in Menu.cpp */, i);
        bool on = false;
        std::string value;
        switch (i) {
        case ROW_RES: snprintf(buf, sizeof(buf), "%d X %d", gfx.w, gfx.h); value = buf; on = true; break;
        case ROW_FULL: on = gfx.fullscreen; break;
        case ROW_TAA: on = gfx.taa; break;
        case ROW_TORCH: on = gfx.torchShadows; break;
        case ROW_SUN: on = gfx.softSun; break;
        case ROW_BOUNCE: on = gfx.bounce; break;
        case ROW_GLOW: on = gfx.glow; break;
        case ROW_FIGURES: on = gfx.figures; break;
        case ROW_FIGSHADOW: on = gfx.figShadows; break;
        case ROW_SOFT: on = gfx.softShade; break;
        case ROW_MIRROR: on = gfx.mirrors; break;
        case ROW_LIMBS: on = gfx.limbs; break;
        case ROW_KICK: on = gfx.hitKick; break;
        case ROW_SHINE: on = gfx.shine; break;
        case ROW_SHAPES: on = gfx.shapes; break;
        case ROW_SWAY: on = gfx.sway; break;
        case ROW_FAR: on = gfx.farDetail; break;
        case ROW_REFLECT: on = gfx.reflections; break;
        case ROW_SHAFTS: on = gfx.shafts; break;
        }
        if (value.empty()) value = on ? "ON" : "OFF";
        if (i == ROW_SHAFTS && gfx.shafts && !gfx.taa) value = "ON (NEEDS SMOOTH EDGES)";
        const vec4 col = sel ? vec4(1, 1, 1, 1) : vec4(0.8f, 0.82f, 0.85f, 1);
        r->hudText(x0 + 16 * s, y, ts, kNames[i], col);
        r->hudText(x0 + pw - 16 * s - Renderer::textWidth(value, ts), y, ts, value, on ? (sel ? vec4(0.6f, 1, 0.6f, 1) : vec4(0.5f, 0.85f, 0.5f, 1)) : vec4(0.75f, 0.5f, 0.45f, 1));
    }
    const float yn = y0 + 36 * s + ROW_COUNT * lh + 8 * s;
    r->hudText(x0 + (pw - Renderer::textWidth(kNotes[gfxRow], s)) * 0.5f, yn, s, kNotes[gfxRow], vec4(0.8f, 0.82f, 0.85f, 1));
    const char* keys = "UP / DOWN CHOOSE   LEFT / RIGHT, ENTER OR A CLICK CHANGE   ESC CLOSE";
    r->hudText(x0 + (pw - Renderer::textWidth(keys, s)) * 0.5f, yn + 14 * s, s, keys, vec4(1, 0.85f, 0.4f, 0.9f));
}
