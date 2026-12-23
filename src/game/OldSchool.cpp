// The old-school view: the land seen from high above at an angle, as the old role-playing games showed it, for one
// hero or the whole party. The mouse turns the land and tilts the view as in the other views; one key (C) makes it a
// pointer on the screen instead, and then the hero aims at what it points at. A status window
// in the upper left corner shows the heads of the heroes with their hit points and rations; a click on it and a drag
// moves it, and where it was left is kept in hud.cfg beside the game. See docs/OLD_SCHOOL.md.
#include "game/Game.h"
#include "game/GameUtil.h"
#include "game/Input.h"
#include "render/SkinnedModel.h"
#include "stb_image.h"
#include <GLFW/glfw3.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace glm;
using namespace gameutil;

namespace {
const float kOldPitch = -0.93f;           // to begin with the view looks down at a little over 50 degrees: three quarters from above
const float kPitchSteep = -1.48f, kPitchFlat = -0.30f;     // how far the mouse may tilt it: nearly straight down, to 17 degrees
const float kOldFov = 50.f;
const float kPitchRoofed = -0.70f;        // under a roof: no flatter than 40 degrees
const float kSlideFar = 25.f;             // how far off the hero the view may be slid (meters)
const float kZoomNear = 6.f, kZoomFar = 44.f;      // how near and how far the view may stand from the hero (meters)
const float kWinW = 156.f, kTitleH = 12.f, kRowH = 36.f, kPad = 4.f;      // the status window, in units of the HUD's scale
const char* kHudFile = "hud.cfg";
const char* kPortrait[HERO_COUNT] = { "knight", "wizard", "thief", "priest" };

// VX_OLD_DRAG="x0,y0,x1,y1": a test drags the status window, pressing at the first point (HUD units) on frame 40
// and letting go at the second on frame 70. VX_OLD_POINTER="fx,fy": the pointer stands at that fraction of the screen.
bool scriptMouse(int frame, float s, int fbW, int fbH, vec2& m, bool& down) {
    static const char* drag = getenv("VX_OLD_DRAG");
    static const char* point = getenv("VX_OLD_POINTER");
    if (point) { float fx = 0.5f, fy = 0.5f; sscanf(point, "%f,%f", &fx, &fy); m = vec2(fx * fbW, fy * fbH); down = false; }
    if (!drag) return point != nullptr;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (sscanf(drag, "%f,%f,%f,%f", &x0, &y0, &x1, &y1) != 4) return false;
    const float k = clamp((frame - 44) / 22.f, 0.f, 1.f);
    m = mix(vec2(x0, y0), vec2(x1, y1), k) * s;
    down = frame >= 40 && frame < 70;
    return true;
}
}

void Game::oldTilt(float d) {
    if (combat.camK > 0.5f) return;              // a fight in turns has its own tilt
    old.pitch = clamp(old.pitch + d, kPitchSteep, kPitchFlat);
}

void Game::oldSlide(vec2 px) {
    if (combat.camK > 0.5f || !opt.cutaway || opt.painted) return;        // where nothing is looked through the view stays by the hero
    const vec3 f = yawDir(camYaw), right = cross(f, UP);
    const vec3 d = (f * px.y - right * px.x) * (old.dist * 0.0012f);
    old.slide += vec2(d.x, d.z);
    const float len = length(old.slide);
    if (len > kSlideFar) old.slide *= kSlideFar / len;
}

void Game::saveHudFile() const {
    if (FILE* f = fopen(kHudFile, "w")) {
        fprintf(f, "# the old-school view: where its window was left (in units of the HUD's scale), and what the mouse does\n");
        fprintf(f, "status_window %.1f %.1f\nmouse_turns_view %d\n", old.win.x, old.win.y, old.look ? 1 : 0);
        fclose(f);
    }
}

void Game::setView(int v) {
    firstPerson = v == 1;
    old.on = v == 2;
}

vec3 Game::lightProbe() const {
    if (combat.camK > 0.5f) return combat.focus + vec3(0, 1.4f, 0);
    if (old.k > 0.5f && !flyMode && !overrideCam && !choosing) return old.focus + vec3(0, 1.4f, 0);     // the light where the hero is, not up where the view hangs
    return camPos;
}

// ---------------------------------------------------------------------------
// the camera: behind and high above the hero, looking down
// ---------------------------------------------------------------------------
void Game::oldSchoolCamera(float dt, vec3& pos, vec3& fwd) {
    old.k = approach(old.k, old.on ? 1.f : 0.f, dt * 2.2f);
    const float k = ease(old.k);
    const vec3 me(player.pos.x, player.visualY, player.pos.z);
    if (distance(me, old.focus) > 30.f) { old.focus = me; old.dist = old.zoom; old.cutY = me.y + 2.5f; }
    old.focus += (me - old.focus) * std::min(1.f, dt * 7.f);
    old.dist += (old.zoom - old.dist) * std::min(1.f, dt * 5.f);
    old.pitchNow += (old.pitch - old.pitchNow) * std::min(1.f, dt * 18.f);
    if (length(vec2(player.vel.x, player.vel.z)) > 0.5f || combat.on) old.slide -= old.slide * std::min(1.f, dt * 4.f);      // a step, and the view is over the hero again
    // The view never sinks below the height above which it looks through things: close by it stays steeper.
    // What is looked through begins at that height (cutY), so a wall right behind the hero would still hide them from a
    // low view: the view rises over it, at most to the tilt it begins with. A single trunk is not worth that.
    const float rise = std::max(0.5f, old.cutY - old.focus.y - 1.f);
    float steep = 0;
    if (old.pitch > kOldPitch) {
        const vec3 back = -yawDir(camYaw), side = cross(back, UP), chest = old.focus + vec3(0, 1.0f, 0);
        auto wall = [&](float tilt, float off) {
            const RayHit h = world->raycast(chest + side * off, back * std::cos(tilt) - UP * std::sin(tilt), rise / std::sin(-tilt), true);
            const CutClass c = h.hit ? cutClass(h.mat) : CC_AIR;
            return h.hit && c != CC_LEAF && c != CC_PLANT;
        };
        for (steep = old.pitch; steep > kOldPitch; steep -= 0.09f)
            if (!(wall(steep, 0) && wall(steep, 0.5f) && wall(steep, -0.5f))) break;
        steep = std::max(steep, kOldPitch);
    }
    old.steep += (steep - old.steep) * std::min(1.f, dt * 6.f);
    // Under a roof it stays steeper too: from low down a room without its ceiling is only a slit in the floor above.
    const float pitch = std::min(std::min(std::min(old.pitchNow, old.steep), kPitchRoofed * ease(old.roofT)), -std::asin(clamp((old.cutY - old.focus.y - 1.f + 0.6f) / std::max(old.dist, 1.f), 0.f, 0.9f)));
    const vec3 dirT(std::sin(camYaw) * std::cos(pitch), std::sin(pitch), std::cos(camYaw) * std::cos(pitch));
    const vec3 look = old.focus + vec3(old.slide.x, 1.0f, old.slide.y);

    // What stands between the view and the hero is looked through (FrameParams::cut): under a roof or under the
    // ground everything above the heads, as wide as the picture; under a tree only a small round window in its crown.
    const vec3 head = me + vec3(0, 1.7f, 0);
    const RayHit up = world->raycast(head, UP, 60.f, true);
    const CutClass upClass = up.hit ? cutClass(up.mat) : CC_AIR;
    const bool roofed = up.hit && upClass != CC_LEAF && upClass != CC_PLANT && upClass != CC_WOOD;
    old.roofT = approach(old.roofT, roofed ? 1.f : 0.f, dt * 2.5f);
    const bool hidden = world->raycast(head, -dirT, std::max(2.f, old.dist - 1.5f), false).hit;
    const float wantR = old.roofT > 0.5f ? old.dist * 1.4f + 8.f : (hidden ? std::max(5.f, 2.f + (old.cutY - old.focus.y - 1.f) / std::tan(-pitch)) : 0.f);
    old.cutR = approach(old.cutR, wantR, dt * (wantR > old.cutR ? 40.f : 9.f));
    float top = me.y + 2.5f;
    if (partyOn) for (int h = 0; h < HERO_COUNT; ++h) { const float y = heroActor(h).pos.y; if (y < me.y + 3.f) top = std::max(top, y + 2.4f); }
    if (std::fabs(top - old.cutY) > 12.f) old.cutY = top;
    old.cutY += (top - old.cutY) * std::min(1.f, dt * 4.f);

    old.cutAt = old.roofT > 0.5f ? look : old.focus;

    float dist = old.dist;
    // Tilted low, the view would stand inside a hill or a wall behind the hero: it comes nearer until it is in the open.
    float open = 60.f;
    if (old.roofT <= 0.5f)
        for (float d = dist; d > 3.f; d -= 0.4f) {
            const ivec3 v(floor((look - dirT * d) * VOXELS_PER_METER));
            bool in = world->solid(v.x, v.y, v.z);
            if (!in) {                           // nor in a house or a tower
                const RayHit h = world->raycast(look - dirT * d, UP, 30.f, true);
                const CutClass c = h.hit ? cutClass(h.mat) : CC_AIR;
                in = h.hit && c != CC_LEAF && c != CC_PLANT && c != CC_WOOD;
            }
            if (!in) { if (d < dist) open = std::max(3.f, d - 0.8f); break; }
        }
    if (open < old.clear) old.clear = open; else old.clear += (open - old.clear) * std::min(1.f, dt * 1.5f);
    dist = std::min(dist, old.clear);
    if (!opt.cutaway || opt.painted) {           // no looking through roofs: the view stays under them
        RayHit h = world->raycast(look, -dirT, dist + 0.3f, true);
        if (h.hit) dist = std::max(1.2f, h.t - 0.3f);
    }
    const vec3 posT = look - dirT * dist;
    pos = mix(pos, posT, k);
    fwd = normalize(mix(fwd, dirT, k));
    fov = mix(fov, kOldFov, k);
}

// ---------------------------------------------------------------------------
// the pointer: it is let go when the view begins, drags the window, and says what the hero aims at
// ---------------------------------------------------------------------------
void Game::updateOldSchool(float dt) {
    OldSchool& o = old;
    if (!o.cfgRead) {                            // where the window was left the last time
        o.cfgRead = true;
        if (FILE* f = fopen(kHudFile, "r")) {
            char line[128]; float x, y; int n;
            while (fgets(line, sizeof(line), f)) {
                if (sscanf(line, "status_window %f %f", &x, &y) == 2) o.win = vec2(x, y);
                else if (sscanf(line, "mouse_turns_view %d", &n) == 1) o.look = n != 0;
            }
            fclose(f);
        }
        if (const char* mode = getenv("VX_OLD_MOUSE")) o.look = strcmp(mode, "pointer") != 0;      // VX_OLD_MOUSE=pointer|look: a test says what the mouse does
        else if (getenv("VX_OLD_POINTER") || getenv("VX_OLD_DRAG")) o.look = false;                  // the pointer tests need the pointer
    }
    if (oldView() && !screenUp() && actPressed(input::OLD_MOUSE)) {
        o.look = !o.look;
        message = o.look ? "THE MOUSE TURNS THE VIEW" : "THE MOUSE IS A POINTER"; messageT = 1.5f;
        saveHudFile();
    }
    // The mouse: free as a pointer in this view, taken again for looking around when the view is left.
    const bool want = oldPointer();
    if (!screenUp() && opt.screenshot.empty()) {
        if (want && mouseCaptured) { glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL); mouseCaptured = false; o.freed = true; }
        else if (!want && !mouseCaptured && o.freed) { glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED); mouseCaptured = true; haveMouse = false; o.freed = false; }
    }
    if (!oldView()) { o.dragging = false; o.overWin = false; o.aimOk = false; return; }
    if (!combat.on) {                            // in a fight the same keys move the fight's view
        if (actPressed(input::ZOOM_OUT)) o.zoom = std::min(kZoomFar, o.zoom + 4.f);
        if (actPressed(input::ZOOM_IN)) o.zoom = std::max(kZoomNear, o.zoom - 4.f);
    }
    {   // the mouse wheel: away from the player goes nearer, a tenth of the distance a notch
        static const char* test = getenv("VX_OLD_ZOOM");          // VX_OLD_ZOOM=N: a test turns the wheel N notches on frame 30
        float notches = screenUp() ? 0.f : input::scroll();
        if (test && o.frame == 30) notches += (float)atof(test);
        if (notches != 0) {
            if (combat.on) combat.zoom = clamp(combat.zoom * std::pow(0.9f, notches), 6.f, 20.f);
            else o.zoom = clamp(o.zoom * std::pow(0.9f, notches), kZoomNear, kZoomFar);
        }
    }

    static const bool log = getenv("VX_OLD") != nullptr;
    if (o.look) {                                // the mouse turns the view (Game::updateCamera): no pointer, the hero aims up the screen
        o.dragging = false; o.overWin = false; o.aimOk = false; o.lmbWas = false;
        o.pad = length(input::moveStick()) > 0.3f || length(input::lookStick()) > 0.3f ? true : (mouseCaptured && haveMouse && (o.mx != lastMx || o.my != lastMy) ? false : o.pad);
        o.mx = lastMx; o.my = lastMy;
        if (log && o.frame % 60 == 0) printf("[old-school] view %.2f dist %.1f mouse turns the view: yaw %.1f tilt %.1f degrees  slid %.1f %.1f  clear %.1f\n", o.k, o.dist, degrees(camYaw), degrees(std::min(std::min(o.pitch, o.steep), kPitchRoofed * ease(o.roofT))), o.slide.x, o.slide.y, o.clear);
        ++o.frame;
        return;
    }
    int fbW = 1, fbH = 1, winW = 1, winH = 1;
    glfwGetFramebufferSize(window, &fbW, &fbH);
    glfwGetWindowSize(window, &winW, &winH);
    const float s = std::max(1.f, std::floor(fbH / 540.f));
    double mx = 0, my = 0;
    glfwGetCursorPos(window, &mx, &my);
    vec2 m((float)mx * fbW / std::max(winW, 1), (float)my * fbH / std::max(winH, 1));
    bool down = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    const bool scripted = scriptMouse(o.frame++, s, fbW, fbH, m, down);
    // Who is steering: the mouse, or a gamepad (then the hero aims the way it faces).
    if (mx != o.mx || my != o.my || down || scripted) o.pointer = true;
    else if (length(input::moveStick()) > 0.3f || length(input::lookStick()) > 0.3f) o.pointer = false;
    o.mx = mx; o.my = my; o.mouse = m;

    // the status window: a press on it takes hold of it, and it goes where the pointer goes until the button is let go
    const bool shown = oldWindowUp() && !screenUp();
    if (o.win.x < 0) o.win = vec2(8, 22);
    const vec2 lo = o.win * s, size = o.winSize * s;
    o.overWin = shown && m.x >= lo.x && m.y >= lo.y && m.x < lo.x + size.x && m.y < lo.y + size.y;
    if (!shown) o.dragging = false;
    else if (down && !o.lmbWas && o.overWin) { o.dragging = true; o.grab = m - lo; }
    if (o.dragging) {
        o.win = (m - o.grab) / s;
        o.win = clamp(o.win, vec2(0), max(vec2(0), vec2(fbW, fbH) / s - o.winSize));
        if (!down) {
            o.dragging = false;
            saveHudFile();
        }
    }
    o.lmbWas = down;

    // What the pointer is on: a foe it passes over, or else the ground (the hero aims breast-high over that spot).
    o.aimOk = false;
    if (o.pointer && !o.overWin && !o.dragging) {
        const mat4 inv = inverse(lastViewProj);
        const float nx = m.x / fbW * 2.f - 1.f, ny = 1.f - m.y / fbH * 2.f;
        vec4 a = inv * vec4(nx, ny, -1, 1), b = inv * vec4(nx, ny, 1, 1);
        if (std::fabs(a.w) > 1e-6f && std::fabs(b.w) > 1e-6f) {
            vec3 org = vec3(a) / a.w; const vec3 dir = normalize(vec3(b) / b.w - org);
            // the picture looks through roofs and crowns; so does the pointer
            const bool fightCut = combat.camK > 0.35f && opt.cutaway && !opt.painted;
            const vec3 c = fightCut ? combat.focus : o.cutAt; const float cy = fightCut ? combat.cutY : o.cutY, cr = fightCut ? combat.dist * 1.5f + 5.f : (opt.cutaway && !opt.painted ? o.cutR : 0.f);
            if (cr > 0.3f && org.y > cy && dir.y < -1e-3f) {
                const vec3 q = org + dir * ((cy - org.y) / dir.y);
                if (distance(vec2(q.x, q.z), vec2(c.x, c.z)) < cr) org = q;
            }
            const RayHit h = world->raycast(org, dir, 160.f, true);
            float best = h.hit ? h.t + 0.8f : 160.f;
            if (h.hit) { o.aimAt = h.pos + vec3(0, 1.0f, 0); o.aimOk = true; }
            for (auto& e : enemies) {
                if (!e.alive || e.removed || foeCalm(e) || e.keeper) continue;
                const ActorDef& d = defs[e.kind];
                const vec3 ec = e.pos + vec3(0, d.height * 0.5f, 0);
                const float along = dot(ec - org, dir);
                if (along < 0 || along > best) continue;
                if (length(ec - (org + dir * along)) > d.radius + std::max(0.5f, d.height * 0.4f)) continue;
                best = along; o.aimAt = e.pos + vec3(0, d.height * 0.6f, 0); o.aimOk = true;
            }
        }
    }
    if (log && o.frame % 60 == 0)
        printf("[old-school] view %.2f dist %.1f cut r %.1f y %.1f (hero y %.1f) roof %.2f  pointer %.0f,%.0f %s aim %.1f %.1f %.1f %s  window %.0f,%.0f%s\n", o.k, o.dist, o.cutR, o.cutY, player.pos.y, o.roofT,
               m.x, m.y, o.pointer ? "mouse" : "pad", o.aimAt.x, o.aimAt.y, o.aimAt.z, o.aimOk ? "ok" : "none", o.win.x, o.win.y, o.dragging ? " (dragged)" : "");
    (void)dt;
}

// ---------------------------------------------------------------------------
// the status window: the heads of the heroes, their hit points and rations
// ---------------------------------------------------------------------------
void Game::drawStatusWindow(int fbW, int fbH, float s) {
    OldSchool& o = old;
    if (!o.texTried) {                           // the heads: assets/portraits/<hero>.png (tools/portraits.sh makes them from the game's own figures)
        o.texTried = true;
        for (int h = 0; h < HERO_COUNT && !g_assetDir.empty(); ++h) {
            const std::string file = g_assetDir + "/portraits/" + kPortrait[h] + ".png";
            int w = 0, ht = 0, comp = 0;
            std::vector<unsigned char> bytes;
            if (FILE* f = fopen(file.c_str(), "rb")) { unsigned char chunk[4096]; size_t n; while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0) bytes.insert(bytes.end(), chunk, chunk + n); fclose(f); }
            if (bytes.empty()) continue;
            if (unsigned char* px = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &ht, &comp, 4)) { o.tex[h] = r->hudTexture(-1, w, ht, px, true); stbi_image_free(px); }
        }
    }
    std::vector<int> who;
    if (partyOn) for (int h = 0; h < HERO_COUNT; ++h) who.push_back(h); else who.push_back(hero);
    o.winSize = vec2(kWinW, kTitleH + kRowH * (float)who.size() + kPad);
    if (o.win.x < 0) o.win = vec2(8, 22);
    o.win = clamp(o.win, vec2(0), max(vec2(0), vec2(fbW, fbH) / s - o.winSize));
    const float x0 = std::floor(o.win.x * s), y0 = std::floor(o.win.y * s), W = o.winSize.x * s, H = o.winSize.y * s;
    const vec4 gold(0.86f, 0.68f, 0.26f, 1), goldDim(0.55f, 0.42f, 0.16f, 1), ink(0.05f, 0.06f, 0.12f, 1.f);
    auto frame = [&](float x, float y, float w, float h, float t, vec4 c) {
        r->hudRect(x, y, w, t, c); r->hudRect(x, y + h - t, w, t, c); r->hudRect(x, y, t, h, c); r->hudRect(x + w - t, y, t, h, c);
    };
    r->hudRect(x0, y0, W, H, ink);
    frame(x0, y0, W, H, s, o.dragging ? vec4(1, 0.9f, 0.5f, 1) : gold);
    frame(x0 + 2 * s, y0 + 2 * s, W - 4 * s, H - 4 * s, s * 0.5f, goldDim);
    // the title bar, with a grip to say that it can be taken hold of
    r->hudRect(x0 + s, y0 + s, W - 2 * s, (kTitleH - 1) * s, o.dragging || o.overWin ? vec4(0.34f, 0.25f, 0.08f, 0.95f) : vec4(0.2f, 0.15f, 0.06f, 0.95f));
    r->hudText(x0 + 6 * s, y0 + 3 * s, s, partyOn ? "THE PARTY" : "STATUS", vec4(1, 0.88f, 0.5f, 1));
    for (int i = 0; i < 3; ++i) r->hudRect(x0 + W - 22 * s, y0 + (3.5f + i * 2.f) * s, 16 * s, s * 0.75f, goldDim);

    char buf[96];
    const int turnOf = combat.on && combat.phase == 1 ? combat.order[(size_t)combat.turn] : -1;
    float y = y0 + kTitleH * s + s;
    for (int h : who) {
        const Actor& a = heroActor(h);
        const rpg::Sheet& c = party.sheet[h];
        const Ailments& sick = h == hero ? ail : seats[h].ail;
        const bool lead = partyOn && (combat.on ? turnOf == h : h == hero);
        const bool gone = !a.alive;
        if (lead) r->hudRect(x0 + 3 * s, y, W - 6 * s, (kRowH - 1) * s, vec4(0.35f, 0.27f, 0.08f, 0.55f));
        // the head
        const float px = x0 + 6 * s, py = y + 2 * s, ps = 31 * s;
        r->hudRect(px - s, py - s, ps + 2 * s, ps + 2 * s, lead ? gold : goldDim);
        r->hudRect(px, py, ps, ps, vec4(0.1f, 0.1f, 0.13f, 1));
        if (o.tex[h] >= 0) r->hudImage(o.tex[h], px, py, ps, ps, vec2(0), vec2(1), gone ? vec4(0.45f, 0.4f, 0.4f, 1) : vec4(1));
        else { const char letter[2] = { heroDefs[h].name[0], 0 }; r->hudText(px + ps / 2 - 9 * s, py + ps / 2 - 10 * s, s * 3, letter, vec4(0.8f, 0.8f, 0.85f, 1)); }
        if (gone) { r->hudRect(px, py + ps / 2 - s, ps, 2 * s, vec4(0.7f, 0.1f, 0.08f, 0.9f)); }
        // the name, and how the hero fares
        const float tx = px + ps + 6 * s, tw = x0 + W - 6 * s - tx;
        snprintf(buf, sizeof(buf), "%s %d", heroDefs[h].name, c.level);
        r->hudText(tx, y + 2 * s, s, buf, lead ? vec4(1, 0.9f, 0.45f, 1) : vec4(1, 1, 1, 0.95f));
        const char* state = "GOOD"; vec4 sc(0.55f, 1, 0.55f, 0.95f);
        if (partyOn && down[h].dead) { state = "DEAD"; sc = vec4(1, 0.4f, 0.35f, 1); }
        else if (gone) { state = partyOn ? (down[h].stable ? "STABLE" : "DYING") : "DEAD"; sc = vec4(1, 0.4f, 0.35f, 1); }
        else if (turnOf == h) { state = "TURN"; sc = vec4(1, 0.9f, 0.45f, 1); }
        else if (sick.poisonT > 0) { state = "POISON"; sc = vec4(0.6f, 1, 0.3f, 1); }
        else if (sick.stunT > 0) { state = "STUNNED"; sc = vec4(1, 0.8f, 0.4f, 1); }
        else if (c.starved > 0) { state = "STARVING"; sc = vec4(1, 0.5f, 0.35f, 1); }
        else if (c.fasting >= 1.f) { state = "HUNGRY"; sc = vec4(1, 0.8f, 0.4f, 1); }
        r->hudText(x0 + W - 6 * s - Renderer::textWidth(state, s), y + 2 * s, s, state, sc);
        // hit points
        const float maxHp = h == hero ? defs[AK_PLAYER].maxHp : seatDef[h].maxHp;
        const float frac = gone ? 0.f : clamp(a.hp / std::max(1.f, maxHp), 0.f, 1.f);
        const float by = y + 12 * s, bh = 9 * s;
        r->hudRect(tx, by, tw, bh, vec4(0, 0, 0, 0.75f));
        r->hudRect(tx, by, tw * frac, bh, frac > 0.5f ? vec4(0.72f, 0.12f, 0.1f, 0.95f) : (frac > 0.25f ? vec4(0.8f, 0.4f, 0.08f, 0.95f) : vec4(0.9f, 0.1f, 0.1f, std::fmod(time, 0.8f) < 0.5f ? 0.95f : 0.55f)));
        snprintf(buf, sizeof(buf), "HP %d/%d", gone ? 0 : (int)std::max(0.f, std::ceil(a.hp / rpg::kHpScale)), c.maxHp);
        r->hudText(tx + 3 * s, by + s, s, buf, vec4(1));
        // rations
        const int food = c.pack.count(rpg::IT_RATIONS);
        snprintf(buf, sizeof(buf), "RATIONS %d", food);
        r->hudText(tx, y + 25 * s, s, buf, food > 0 ? vec4(0.85f, 0.92f, 1, 0.95f) : vec4(1, 0.5f, 0.35f, 1));
        snprintf(buf, sizeof(buf), "GP %d", c.gold);
        r->hudText(x0 + W - 6 * s - Renderer::textWidth(buf, s), y + 25 * s, s, buf, vec4(1, 0.88f, 0.5f, 0.95f));
        y += kRowH * s;
    }
    // how this view is steered, while the help lines are up
    if (keyHelpOn() && !combat.on) {
        const char* line = o.look ? "OLD-SCHOOL VIEW: MOUSE TURNS AND TILTS, MIDDLE BUTTON HELD SLIDES   WHEEL ZOOMS   C POINTER, TO AIM AND TO DRAG THE STATUS WINDOW   V OTHER VIEWS"
                                  : "OLD-SCHOOL VIEW: AIM WITH THE POINTER   , . TURN THE LAND   WHEEL OR - = ZOOM   DRAG THE STATUS WINDOW   C MOUSE TURNS THE VIEW   V OTHER VIEWS";
        r->hudText(fbW * 0.5f - Renderer::textWidth(line, s) / 2, fbH - 90 * s, s, line, vec4(1, 0.9f, 0.55f, 0.95f));
    }
}
