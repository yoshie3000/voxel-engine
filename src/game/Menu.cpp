// The menu: Tab (or Esc) brings it up over the game, and at launch it stands before the game as the title screen.
// Four pages: the game (start, save, load, restart, quit), the controls (every action of play on the keyboard,
// the mouse and a gamepad, each of them changeable), graphics (GraphicsMenu.cpp) and music and sound
// (AudioEditor.cpp). The game stands still while it is open. Keys: Q and E change the page, the arrows or WASD
// choose, enter takes, escape goes back; the mouse can press whatever it points at; on a gamepad the cross and
// the left stick choose, A takes, B goes back and the shoulders change the page.
#include "audio/Audio.h"
#include "game/Game.h"
#include "game/Input.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace glm;

namespace {
enum { HIT_TAB = 1, HIT_ROW, HIT_SLOT, HIT_CTL, HIT_GFX, HIT_AUD_TAB, HIT_AUD_ROW, HIT_AUD_FILE };
enum { ACT_RESUME = 1, ACT_CONTINUE, ACT_NEW, ACT_SAVE, ACT_LOAD, ACT_RESTART, ACT_TITLE, ACT_QUIT, ACT_CONTROLS, ACT_GRAPHICS, ACT_SOUND, ACT_VIEW, ACT_HELP };
const char* kPages[4] = { "THE GAME", "CONTROLS", "GRAPHICS", "MUSIC AND SOUND" };
const vec4 kGold(1, 0.85f, 0.4f, 1), kPlain(0.8f, 0.82f, 0.85f, 1), kDim(0.55f, 0.57f, 0.6f, 1), kWhite(1), kGreen(0.55f, 0.9f, 0.55f, 1), kRed(0.9f, 0.5f, 0.45f, 1);
const vec4 kPanel(0.05f, 0.06f, 0.08f, 0.94f), kMark(0.85f, 0.7f, 0.35f, 0.25f);
const char* kControlsFile = "controls.cfg";

// The rows of the controls page.
enum { C_HEAD, C_SET, C_ACT, C_RESET };
struct CRow { int kind, index; const char* label; };
std::vector<CRow> controlRows() {
    std::vector<CRow> v;
    v.push_back({ C_HEAD, 0, "LOOKING AROUND" });
    v.push_back({ C_SET, 0, "MOUSE: HOW FAST THE VIEW TURNS" });
    v.push_back({ C_SET, 1, "MOUSE: UP AND DOWN SWAPPED" });
    v.push_back({ C_SET, 2, "GAMEPAD: HOW FAST THE VIEW TURNS" });
    v.push_back({ C_SET, 3, "GAMEPAD: UP AND DOWN SWAPPED" });
    const char* group = "";
    for (int a = 0; a < input::ACTION_COUNT; ++a) {
        const input::ActionInfo& in = input::info(a);
        if (std::strcmp(group, in.group)) { group = in.group; v.push_back({ C_HEAD, 0, group }); }
        v.push_back({ C_ACT, a, in.label });
    }
    v.push_back({ C_HEAD, 0, "ALL OF THEM" });
    v.push_back({ C_RESET, 0, "BACK TO THE CONTROLS THE GAME CAME WITH" });
    return v;
}
const int kCtlVisible = 19;
}

// ---------------------------------------------------------------------------
// keys, buttons and the test script
// ---------------------------------------------------------------------------
bool Game::keyDown(int key) const {
    if (key == keyInject) return true;
    if (glfwGetKey(window, key) == GLFW_PRESS) return true;
    return screenUp() && !menu.capture && input::padNav(key);
}

bool Game::actDown(int action) const {
    if (keyInject >= 0 && input::bind(action).code[input::KEYBOARD] == keyInject) return true;
    // while a screen is open the gamepad walks it; only the buttons that open and close screens keep their meaning
    const bool pad = !screenUp() || action == input::MENU || action == input::PACK || action == input::SHEET || action == input::MAP;
    return input::down(action, pad);
}

bool Game::actPressed(int action) {
    const bool down = actDown(action);
    const bool pressed = down && !prevAct[action];
    prevAct[action] = down;
    return pressed;
}

void Game::syncInput() {
    for (int k = GLFW_KEY_SPACE; k <= GLFW_KEY_LAST && k < 400; ++k) prevKeys[k] = keyDown(k);
    for (int a = 0; a < input::ACTION_COUNT; ++a) prevAct[a] = actDown(a);
    prevLmb = prevRmb = true;
    menu.lmbWas = menu.rmbWas = true;
}

// VX_KEYS="TAB wait DOWN ENTER +W shot ...": a test presses keys. Each name is held for two frames (+W: W for 45);
// "wait" lets 30 frames pass, "shot" asks for a numbered picture (VX_SHOTS=prefix).
void Game::scriptKeys() {
    static const char* script = getenv("VX_KEYS");
    keyInject = -1;
    if (!script) return;
    static int hold = 0, wait = 40, key = -1;
    static const char* at = script;
    if (hold > 0) { --hold; keyInject = key; return; }
    if (wait > 0) { --wait; return; }
    while (*at == ' ') ++at;
    if (!*at) return;
    const char* end = at;
    while (*end && *end != ' ') ++end;
    const std::string tok(at, end);
    at = end;
    static const struct { const char* name; int key; } names[] = {
        { "TAB", GLFW_KEY_TAB }, { "ESC", GLFW_KEY_ESCAPE }, { "ENTER", GLFW_KEY_ENTER }, { "UP", GLFW_KEY_UP }, { "DOWN", GLFW_KEY_DOWN }, { "LEFT", GLFW_KEY_LEFT },
        { "RIGHT", GLFW_KEY_RIGHT }, { "SPACE", GLFW_KEY_SPACE }, { "BACKSPACE", GLFW_KEY_BACKSPACE }, { "PGUP", GLFW_KEY_PAGE_UP }, { "PGDN", GLFW_KEY_PAGE_DOWN } };
    printf("[keys] %s\n", tok.c_str()); fflush(stdout);
    if (tok == "wait") { wait = 30; return; }
    if (tok.size() == 2 && tok[0] == '+') { key = tok[1]; hold = 45; wait = 6; return; }     // +W: the key held for 45 frames
    if (tok == "shot") { ++shotRequest; wait = 4; return; }
    key = -1;
    for (auto& n : names) if (tok == n.name) key = n.key;
    if (key < 0 && tok.size() == 1 && ((tok[0] >= 'A' && tok[0] <= 'Z') || (tok[0] >= '0' && tok[0] <= '9'))) key = tok[0];
    if (key < 0 && tok.size() >= 2 && tok[0] == 'F' && atoi(tok.c_str() + 1) > 0) key = GLFW_KEY_F1 + atoi(tok.c_str() + 1) - 1;
    if (key < 0) { printf("[keys] unknown key %s\n", tok.c_str()); return; }
    hold = 2; wait = 6; keyInject = key; --hold;
}

// ---------------------------------------------------------------------------
// opening, closing, pages
// ---------------------------------------------------------------------------
void Game::setMenuPage(int page) {
    Menu& m = menu;
    m.capture = false;
    m.page = clamp(page, 0, (int)PG_COUNT - 1);
    gfxOpen = m.page == PG_GRAPHICS;
    if ((m.page == PG_SOUND) != audioOpen) audioEditorKey('o');
    gfxOpen = m.page == PG_GRAPHICS;
    m.sub = SUB_MAIN; m.askAct = -1; m.noteT = 0;       // a page starts without the last page's note
}

void Game::openMenu(int page) {
    Menu& m = menu;
    if (packOpen) setPack(false);
    sheetOpen = false;
    if (!m.open) {
        m.wasCaptured = mouseCaptured;
        if (mouseCaptured) { glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL); mouseCaptured = false; }
        m.frame = 0; m.row = 0; m.mouseWas = vec2(-1);
    }
    m.open = true;
    setMenuPage(page);
    syncInput();
}

void Game::closeMenu() {
    Menu& m = menu;
    if (m.title) { setMenuPage(PG_GAME); return; }       // the title screen is left by starting or loading a game
    setMenuPage(PG_GAME);
    m.open = false;
    if (m.wasCaptured && !mouseCaptured) { glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED); mouseCaptured = true; haveMouse = false; }
    syncInput();
}

// ---------------------------------------------------------------------------
// the game page
// ---------------------------------------------------------------------------
std::vector<Game::MenuRow> Game::menuRows() const {
    std::vector<MenuRow> v;
    static const char* viewName[3] = { "OVER THE SHOULDER", "FIRST PERSON", "OLD-SCHOOL, FROM ABOVE" };
    static const char* viewNote = "ENTER CHANGES IT: OVER THE SHOULDER, FIRST PERSON, OR THE OLD-SCHOOL VIEW FROM ABOVE WITH ITS STATUS WINDOW.";
    bool anySave = false;
    for (auto& sl : menu.slots) anySave = anySave || (sl.there && sl.fits);
    std::string why;
    const bool savable = canSave(&why);
    const bool help = input::settings().keyHelp;
    const MenuRow helpRow{ help ? "KEY HELP ON SCREEN: ON" : "KEY HELP ON SCREEN: OFF", help ? "THE KEYS ARE LISTED AT THE BOTTOM OF THE SCREEN." : "HIDDEN. THE CONTROLS PAGE LISTS EVERY KEY.", ACT_HELP, true };
    if (menu.title) {
        v.push_back({ "CONTINUE", anySave ? "TAKE UP THE NEWEST SAVED GAME." : "NO GAME HAS BEEN SAVED YET.", ACT_CONTINUE, anySave });
        v.push_back({ "NEW GAME", "CHOOSE A HERO, OR ALL FOUR, AND SET OUT FROM THE TOWN.", ACT_NEW, true });
        v.push_back({ "LOAD GAME", anySave ? "CHOOSE ONE OF THE SAVED GAMES." : "NO GAME HAS BEEN SAVED YET.", ACT_LOAD, anySave });
        v.push_back({ std::string("VIEW: ") + viewName[viewNow()], viewNote, ACT_VIEW, true });
        v.push_back({ "CONTROLS", "KEYBOARD, MOUSE AND GAMEPAD.", ACT_CONTROLS, true });
        v.push_back({ "GRAPHICS", "RESOLUTION, AND WHAT THE PICTURE SHOWS.", ACT_GRAPHICS, true });
        v.push_back({ "MUSIC AND SOUND", "VOLUMES, AND THE MUSIC AND SOUND EDITOR.", ACT_SOUND, true });
        v.push_back(helpRow);
        v.push_back({ "QUIT", "LEAVE THE GAME.", ACT_QUIT, true });
    } else {
        v.push_back({ "RESUME", "BACK TO THE GAME.", ACT_RESUME, true });
        v.push_back({ "SAVE GAME", savable ? "KEEP THE HEROES AND WHERE THE ADVENTURE STANDS IN ONE OF SIX SLOTS." : why, ACT_SAVE, savable });
        v.push_back({ "LOAD GAME", anySave ? "GO BACK TO A SAVED GAME. WHAT IS NOT SAVED IS LOST." : "NO GAME HAS BEEN SAVED YET.", ACT_LOAD, anySave });
        v.push_back({ std::string("VIEW: ") + viewName[viewNow()], viewNote, ACT_VIEW, true });
        v.push_back({ "RESTART", "BACK TO WHERE YOU SET OUT, OR TO THE GAME YOU LOADED LAST.", ACT_RESTART, true });
        v.push_back({ "NEW GAME", "BEGIN AGAIN ON DAY 1 IN THE TOWN, WITH THE HERO YOU CHOOSE.", ACT_NEW, true });
        v.push_back(helpRow);
        v.push_back({ "QUIT TO THE TITLE SCREEN", savable ? "THE GAME IS KEPT AS THE AUTOSAVE." : "NOT SAVED NOW: " + why, ACT_TITLE, true });
        v.push_back({ "QUIT THE GAME", savable ? "THE GAME IS KEPT AS THE AUTOSAVE." : "NOT SAVED NOW: " + why, ACT_QUIT, true });
    }
    return v;
}

bool Game::keyHelpOn() const { return opt.help && input::settings().keyHelp; }

void Game::setKeyHelp(bool on) {
    input::settings().keyHelp = on;
    if (!input::save(kControlsFile)) printf("could not write %s\n", kControlsFile);
    if (!menu.open) { message = on ? "KEY HELP SHOWN" : "KEY HELP HIDDEN (F1 OR THE MENU BRINGS IT BACK)"; messageT = 2.f; }
}

void Game::menuAct(int act) {
    Menu& m = menu;
    // some things are asked for twice: what they undo cannot be had back
    auto twice = [&](const char* ask) {
        if (m.askAct == act && m.askT > 0) { m.askAct = -1; return true; }
        m.askAct = act; m.askT = 5.f; menuNote(ask);
        return false;
    };
    const bool playing = !m.title && !choosing;
    switch (act) {
    case ACT_RESUME: closeMenu(); break;
    case ACT_VIEW: setView((viewNow() + 1) % 3); break;
    case ACT_CONTINUE: {
        const SlotInfo* best = nullptr;
        for (auto& sl : m.slots) if (sl.there && sl.fits && (!best || sl.stamp > best->stamp)) best = &sl;
        std::string why;
        if (!best) menuNote("NO GAME HAS BEEN SAVED YET");
        else if (!loadGame(best->id, &why)) menuNote(why);
        break; }
    case ACT_NEW:
        if (playing && !twice("PRESS AGAIN FOR A NEW GAME: WHAT IS NOT SAVED IS LOST")) break;
        newGame();
        break;
    case ACT_SAVE: {
        std::string why;
        if (!canSave(&why)) { menuNote(why); break; }
        readSlots(); m.sub = SUB_SAVE; m.slot = 0;
        break; }
    case ACT_LOAD:
        readSlots(); m.sub = SUB_LOAD; m.slot = 0;
        break;
    case ACT_RESTART: {
        if (!twice("PRESS AGAIN TO RESTART: WHAT IS NOT SAVED IS LOST")) break;
        std::string why;
        if (!loadGame("start", &why)) menuNote("NOTHING TO RESTART FROM: " + why);
        break; }
    case ACT_TITLE:
        if (playing && !canSave() && !twice("PRESS AGAIN TO LEAVE: THIS GAME CANNOT BE SAVED NOW")) break;
        toTitle();
        break;
    case ACT_QUIT:
        if (playing && !canSave() && !twice("PRESS AGAIN TO QUIT: THIS GAME CANNOT BE SAVED NOW")) break;
        glfwSetWindowShouldClose(window, GLFW_TRUE);      // main.cpp calls leaving() on the way out: the autosave
        break;
    case ACT_CONTROLS: setMenuPage(PG_CONTROLS); break;
    case ACT_GRAPHICS: setMenuPage(PG_GRAPHICS); break;
    case ACT_SOUND: setMenuPage(PG_SOUND); break;
    case ACT_HELP: setKeyHelp(!input::settings().keyHelp); break;
    default: break;
    }
}

void Game::updateGamePage() {
    Menu& m = menu;
    const bool up = keyPressed(GLFW_KEY_UP) | keyPressed(GLFW_KEY_W), down = keyPressed(GLFW_KEY_DOWN) | keyPressed(GLFW_KEY_S);
    const bool enter = keyPressed(GLFW_KEY_ENTER) | keyPressed(GLFW_KEY_KP_ENTER) | keyPressed(GLFW_KEY_SPACE);
    const bool esc = keyPressed(GLFW_KEY_ESCAPE);
    if (m.sub == SUB_MAIN) {
        const std::vector<MenuRow> rows = menuRows();
        const int n = (int)rows.size();
        m.row = clamp(m.row, 0, n - 1);
        if (up) { m.row = (m.row + n - 1) % n; m.askAct = -1; }
        if (down) { m.row = (m.row + 1) % n; m.askAct = -1; }
        if (enter) { if (rows[(size_t)m.row].can) menuAct(rows[(size_t)m.row].act); else menuNote(rows[(size_t)m.row].note); }
        else if (esc) closeMenu();
        return;
    }
    // the list of slots
    std::vector<int> list;
    for (int i = 0; i < (int)m.slots.size(); ++i) if (m.sub == SUB_SAVE ? m.slots[(size_t)i].id != "auto" : m.slots[(size_t)i].there) list.push_back(i);
    if (esc || list.empty()) { m.sub = SUB_MAIN; m.askAct = -1; return; }
    const int n = (int)list.size();
    m.slot = clamp(m.slot, 0, n - 1);
    if (up) { m.slot = (m.slot + n - 1) % n; m.askAct = -1; }
    if (down) { m.slot = (m.slot + 1) % n; m.askAct = -1; }
    if (!enter) return;
    const SlotInfo sl = m.slots[(size_t)list[(size_t)m.slot]];
    auto twice = [&](const char* ask) {
        if (m.askAct == 100 + m.slot && m.askT > 0) { m.askAct = -1; return true; }
        m.askAct = 100 + m.slot; m.askT = 5.f; menuNote(ask);
        return false;
    };
    if (m.sub == SUB_SAVE) {
        if (sl.there && !twice("PRESS AGAIN TO WRITE OVER THIS SAVED GAME")) return;
        if (saveGame(sl.id)) { menuNote("SAVED IN " + sl.label); m.sub = SUB_MAIN; }
        else menuNote("COULD NOT WRITE THE SAVED GAME");
        readSlots();
    } else {
        if (!sl.fits) { menuNote("THIS GAME WAS SAVED IN ANOTHER LAND OR AN OLDER VERSION OF IT"); return; }
        if (!m.title && !choosing && !twice("PRESS AGAIN TO LOAD: WHAT IS NOT SAVED IS LOST")) return;
        std::string why;
        if (!loadGame(sl.id, &why)) menuNote(why);
    }
}

// ---------------------------------------------------------------------------
// the controls page
// ---------------------------------------------------------------------------
void Game::updateControlsPage(float dt) {
    Menu& m = menu;
    const std::vector<CRow> rows = controlRows();
    const int n = (int)rows.size();
    m.crow = clamp(m.crow, 0, n - 1);
    m.ccol = clamp(m.ccol, 0, 2);
    const CRow cur = rows[(size_t)m.crow];
    auto store = [&]() { if (!input::save(kControlsFile)) menuNote(std::string("COULD NOT WRITE ") + kControlsFile); };
    if (m.capture) {            // waiting for the key or button that is to do it
        m.captureT -= dt;
        if (m.frame <= m.captureFrame) return;
        if (keyPressed(GLFW_KEY_ESCAPE) || m.captureT <= 0 || cur.kind != C_ACT) { m.capture = false; syncInput(); return; }
        static int skip = -1;                // a test script's key that began the capture is not the answer to it
        if (m.frame == m.captureFrame + 1) skip = keyInject;
        if (keyInject != skip) skip = -1;
        const int code = m.ccol == input::KEYBOARD ? (keyInject >= 0 && keyInject != skip ? keyInject : input::newKey()) : m.ccol == input::MOUSE ? input::newMouse() : input::newPad();
        if (code < 0) return;
        input::bind(cur.index).code[m.ccol] = code;
        m.capture = false;
        store();
        const int other = input::sharedWith(cur.index, m.ccol);
        if (other >= 0) menuNote(input::name(m.ccol, code) + " IS ALSO: " + input::info(other).label);
        syncInput();
        return;
    }
    const bool upHeld = keyDown(GLFW_KEY_UP), downHeld = keyDown(GLFW_KEY_DOWN);
    m.holdT = upHeld != downHeld ? m.holdT + dt : 0.f;
    int step = 0;
    if (keyPressed(GLFW_KEY_UP) | keyPressed(GLFW_KEY_W)) step = -1;
    if (keyPressed(GLFW_KEY_DOWN) | keyPressed(GLFW_KEY_S)) step = 1;
    if (!step && m.holdT > 0.4f) { m.holdT -= 0.07f; step = upHeld ? -1 : 1; }
    if (step) { do m.crow = (m.crow + step + n) % n; while (rows[(size_t)m.crow].kind == C_HEAD); m.askAct = -1; return; }
    const bool left = keyPressed(GLFW_KEY_LEFT) | keyPressed(GLFW_KEY_A), right = keyPressed(GLFW_KEY_RIGHT) | keyPressed(GLFW_KEY_D);
    const bool enter = keyPressed(GLFW_KEY_ENTER) | keyPressed(GLFW_KEY_KP_ENTER) | keyPressed(GLFW_KEY_SPACE);
    const bool clear = keyPressed(GLFW_KEY_BACKSPACE) | keyPressed(GLFW_KEY_DELETE);
    if (keyPressed(GLFW_KEY_ESCAPE)) { closeMenu(); return; }
    input::Settings& st = input::settings();
    switch (cur.kind) {
    case C_ACT:
        if (left) m.ccol = (m.ccol + 2) % 3;
        if (right) m.ccol = (m.ccol + 1) % 3;
        if (enter) {
            if (m.ccol == input::GAMEPAD && !input::padPresent()) menuNote("NO GAMEPAD FOUND: PLUG ONE IN FIRST");
            else { m.capture = true; m.captureFrame = m.frame; m.captureT = 8.f; }
        }
        if (clear && input::bind(cur.index).code[m.ccol] >= 0) {
            if (cur.index == input::MENU && m.ccol == input::KEYBOARD) menuNote("THE MENU KEEPS A KEY (ESC OPENS IT AS WELL)");
            else { input::bind(cur.index).code[m.ccol] = -1; store(); }
        }
        break;
    case C_SET: {
        const int dir = left ? -1 : (right || enter) ? 1 : 0;
        if (!dir) break;
        if (cur.index == 0 || cur.index == 2) {
            float& v = cur.index == 0 ? st.mouseSens : st.padSens;
            float nv = std::round((v + 0.1f * dir) * 10.f) / 10.f;
            if (enter && !right && nv > 3.f) nv = 0.2f;
            v = clamp(nv, 0.2f, 3.f);
        } else (cur.index == 1 ? st.mouseInvertY : st.padInvertY) ^= true;
        store();
        break; }
    case C_RESET:
        if (!enter) break;
        if (m.askAct == 200 && m.askT > 0) { m.askAct = -1; input::resetDefaults(); store(); menuNote("THE CONTROLS ARE AS THE GAME CAME"); }
        else { m.askAct = 200; m.askT = 5.f; menuNote("PRESS AGAIN TO PUT EVERY CONTROL BACK"); }
        break;
    default: break;
    }
}

// ---------------------------------------------------------------------------
// the mouse
// ---------------------------------------------------------------------------
void Game::menuHit(const MenuHit& h, int how) {
    Menu& m = menu;
    switch (h.kind) {
    case HIT_TAB: if (how == 1 && h.a != m.page) setMenuPage(h.a); break;
    case HIT_ROW:
        m.row = h.a;
        if (how == 1) { const std::vector<MenuRow> rows = menuRows(); if (h.a < (int)rows.size()) { if (rows[(size_t)h.a].can) menuAct(rows[(size_t)h.a].act); else menuNote(rows[(size_t)h.a].note); } }
        break;
    case HIT_SLOT:
        m.slot = h.a;
        if (how == 1) { keyInject = GLFW_KEY_ENTER; prevKeys[GLFW_KEY_ENTER] = false; updateGamePage(); keyInject = -1; }
        break;
    case HIT_CTL:
        if (h.b >= 0) m.ccol = h.b;
        m.crow = h.a;
        if (how == 0) break;
        keyInject = how == 1 ? GLFW_KEY_ENTER : GLFW_KEY_BACKSPACE; prevKeys[keyInject] = false;
        updateControlsPage(0);
        keyInject = -1;
        break;
    case HIT_GFX:
        gfxRow = h.a;
        if (how) changeGraphics(h.a, how == 1 ? 1 : -1);
        break;
    case HIT_AUD_TAB: if (how == 1 && h.a != aed.tab) audioEditorKey('t'); break;
    case HIT_AUD_ROW:
        if (how == 0 && aed.right) break;           // the keys are among the files: the mouse passing by does not take them out
        if (h.a != aed.row[aed.tab]) { aed.row[aed.tab] = h.a; aed.file = 0; }
        aed.right = false;
        if (how == 1 && h.b == 1) {                 // a volume row: the bar goes where it is pressed
            const float k = clamp((m.mouse.x - (m.x0 + 208 * m.s)) / (154 * m.s), 0.f, 1.f);
            if (m.mouse.x > m.x0 + 200 * m.s) audioRowVolume(k * 2.f);
        } else if (how == 1) audioEditorKey('e');
        else if (how == 2) audioEditorKey('s');
        break;
    case HIT_AUD_FILE:
        if (how == 0 && !aed.right) break;
        aed.right = true; aed.file = h.a;
        if (how == 1) audioEditorKey('e');
        else if (how == 2) audioEditorKey('s');
        break;
    default: break;
    }
}

// ---------------------------------------------------------------------------
// once a frame; true while the menu is open
// ---------------------------------------------------------------------------
bool Game::updateMenu(float dt) {
    Menu& m = menu;
    m.noteT -= dt; m.askT -= dt;
    if (const char* e = getenv("VX_GFX_MENU")) {      // test hook: 1 opens the graphics page after a few frames; 2 also changes the resolution and two switches through the menu's own code
        static int n = 0;
        if (++n == 12) { openMenu(PG_GRAPHICS); if (atoi(e) == 2) { changeGraphics(0, -1); changeGraphics(6, 1); changeGraphics(4, 1); gfxRow = 6; } }
    }
    if (!m.open) {
        if (getenv("VX_AUDIO_EDITOR")) updateAudioEditor(dt);
        int page = -1;
        if (actPressed(input::MENU)) page = PG_GAME;
        if (keyPressed(GLFW_KEY_F2)) page = PG_GRAPHICS;
        if (keyPressed(GLFW_KEY_F10)) page = PG_SOUND;
        if (page >= 0) openMenu(page);
        return m.open;
    }
    ++m.frame;
    if (m.page == PG_CONTROLS && m.capture) { updateControlsPage(dt); return true; }

    // the mouse: what it is over is chosen, what it presses is taken
    {
        int fbW = 1, fbH = 1, winW = 1, winH = 1;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        glfwGetWindowSize(window, &winW, &winH);
        double mx = 0, my = 0;
        glfwGetCursorPos(window, &mx, &my);
        m.mouse = vec2((float)mx * fbW / std::max(winW, 1), (float)my * fbH / std::max(winH, 1));
        const bool lmb = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS, rmb = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
        const bool moved = m.mouseWas.x >= 0 && m.mouse != m.mouseWas, click = lmb && !m.lmbWas, rclick = rmb && !m.rmbWas;
        m.mouseWas = m.mouse; m.lmbWas = lmb; m.rmbWas = rmb;
        if (m.frame > 2 && (moved || click || rclick)) {
            const MenuHit* over = nullptr;
            for (const MenuHit& h : m.hits) if (m.mouse.x >= h.x && m.mouse.x < h.x + h.w && m.mouse.y >= h.y && m.mouse.y < h.y + h.h) over = &h;
            if (over) { const MenuHit h = *over; menuHit(h, click ? 1 : rclick ? 2 : 0); if (!m.open || click || rclick) return true; }
        }
    }

    if (actPressed(input::MENU)) { closeMenu(); return true; }
    if (keyPressed(GLFW_KEY_F2)) { if (m.page == PG_GRAPHICS) closeMenu(); else setMenuPage(PG_GRAPHICS); return true; }
    if (keyPressed(GLFW_KEY_F10)) { if (m.page == PG_SOUND) closeMenu(); else setMenuPage(PG_SOUND); return true; }
    const bool prev = keyPressed(GLFW_KEY_Q) | keyPressed(GLFW_KEY_PAGE_UP), next = keyPressed(GLFW_KEY_E) | keyPressed(GLFW_KEY_PAGE_DOWN);
    if (prev || next) { setMenuPage((m.page + (next ? 1 : PG_COUNT - 1)) % PG_COUNT); return true; }

    switch (m.page) {
    case PG_GAME: updateGamePage(); break;
    case PG_CONTROLS: updateControlsPage(dt); break;
    case PG_GRAPHICS:
        if (keyPressed(GLFW_KEY_ESCAPE)) closeMenu(); else graphicsKeys();
        break;
    case PG_SOUND:
        updateAudioEditor(dt);
        if (!audioOpen && m.open && m.page == PG_SOUND) { if (m.title) setMenuPage(PG_GAME); else closeMenu(); }
        break;
    }
    return true;
}

// ---------------------------------------------------------------------------
// drawing
// ---------------------------------------------------------------------------
void Game::drawMenu(int fbW, int fbH) {
    Menu& m = menu;
    m.hits.clear();
    const float s = std::max(1.f, std::floor(std::min(fbH / 384.f, fbW / 720.f)));
    m.s = s; m.x0 = std::floor((fbW - 700 * s) * 0.5f); m.y0 = std::floor((fbH - 366 * s) * 0.5f); m.top = m.y0 + 28 * s;
    const bool front = m.title && m.page == PG_GAME && m.sub == SUB_MAIN;
    r->hudRect(0, 0, (float)fbW, (float)fbH, vec4(0, 0, 0, front ? 0.28f : 0.5f));
    // the pages along the top
    r->hudRect(m.x0, m.y0, 700 * s, 24 * s, kPanel);
    r->hudRect(m.x0, m.y0, 700 * s, 2 * s, vec4(0.85f, 0.7f, 0.35f, 1));
    float tx = m.x0 + 8 * s;
    for (int p = 0; p < PG_COUNT; ++p) {
        const float w = Renderer::textWidth(kPages[p], s * 1.5f) + 16 * s;
        r->hudRect(tx, m.y0 + 5 * s, w, 16 * s, p == m.page ? vec4(0.85f, 0.7f, 0.35f, 0.32f) : vec4(1, 1, 1, 0.05f));
        r->hudText(tx + 8 * s, m.y0 + 8 * s, s * 1.5f, kPages[p], p == m.page ? kWhite : kDim);
        hit(tx, m.y0 + 5 * s, w, 16 * s, HIT_TAB, p);
        tx += w + 6 * s;
    }
    const char* hint = m.title ? "Q / E CHANGE THE PAGE" : "Q / E CHANGE THE PAGE   TAB CLOSES";
    r->hudText(m.x0 + 700 * s - 8 * s - Renderer::textWidth(hint, s), m.y0 + 10 * s, s, hint, kDim);
    switch (m.page) {
    case PG_GAME: drawGamePage(fbW, fbH); break;
    case PG_CONTROLS: drawControlsPage(); break;
    case PG_GRAPHICS: drawGraphicsMenu(fbW, fbH, s); break;
    case PG_SOUND: drawAudioEditor(fbW, fbH); break;
    }
}

namespace {
// text with line breaks; returns the y below it
float lines(Renderer* r, float x, float y, float s, const std::string& text, vec4 col, float lh) {
    size_t at = 0;
    while (at <= text.size()) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        r->hudText(x, y, s, text.substr(at, nl - at), col);
        y += lh; at = nl + 1;
    }
    return y;
}
}

void Game::drawGamePage(int fbW, int fbH) {
    Menu& m = menu;
    const float s = m.s, x0 = m.x0, top = m.top, pw = 700 * s, ph = 338 * s;
    const std::string note = m.noteT > 0 ? m.note : std::string();
    if (m.sub != SUB_MAIN) {              // the slots
        r->hudRect(x0, top, pw, ph, kPanel);
        r->hudText(x0 + 12 * s, top + 9 * s, s * 2, m.sub == SUB_SAVE ? "SAVE THE GAME" : "LOAD A GAME", kGold);
        r->hudText(x0 + 12 * s, top + 30 * s, s, m.sub == SUB_SAVE ? "CHOOSE THE SLOT TO KEEP IT IN." : "CHOOSE THE GAME TO GO BACK TO.", kPlain);
        std::vector<int> list;
        for (int i = 0; i < (int)m.slots.size(); ++i) if (m.sub == SUB_SAVE ? m.slots[(size_t)i].id != "auto" : m.slots[(size_t)i].there) list.push_back(i);
        const float lh = 30 * s;
        for (int k = 0; k < (int)list.size(); ++k) {
            const SlotInfo& sl = m.slots[(size_t)list[(size_t)k]];
            const float y = top + 50 * s + k * lh;
            const bool sel = k == m.slot;
            if (sel) r->hudRect(x0 + 8 * s, y - 3 * s, pw - 16 * s, lh - 3 * s, kMark);
            r->hudText(x0 + 18 * s, y + 4 * s, s * 1.5f, sl.label, sel ? kWhite : kPlain);
            if (!sl.there) r->hudText(x0 + 130 * s, y + 6 * s, s, "EMPTY", kDim);
            else {
                r->hudText(x0 + 130 * s, y, s, sl.summary, sl.fits ? (sel ? kWhite : kPlain) : kRed);
                r->hudText(x0 + 130 * s, y + 12 * s, s, sl.fits ? "SAVED " + sl.when : "SAVED " + sl.when + "   IN ANOTHER LAND OR AN OLDER VERSION OF IT", kDim);
            }
            hit(x0 + 8 * s, y - 3 * s, pw - 16 * s, lh - 3 * s, HIT_SLOT, k);
        }
        if (!note.empty()) r->hudText(x0 + 12 * s, top + ph - 34 * s, s * 1.5f, note, kGold);
        r->hudText(x0 + 12 * s, top + ph - 14 * s, s, "UP / DOWN CHOOSE   ENTER TAKES IT   ESC BACK", vec4(1, 0.85f, 0.4f, 0.9f));
        return;
    }
    const std::vector<MenuRow> rows = menuRows();
    const int row = clamp(m.row, 0, (int)rows.size() - 1);
    if (m.title) {                        // the title screen: the name of the game over the heroes, and what can be done
        const float cx = fbW * 0.5f;
        const char* name = "VOXEL ENGINE";
        r->hudText(cx - Renderer::textWidth(name, s * 6) * 0.5f, top + 22 * s, s * 6, name, kGold);
        const char* sub = "A HIGH FANTASY ADVENTURE";
        r->hudText(cx - Renderer::textWidth(sub, s * 1.5f) * 0.5f, top + 78 * s, s * 1.5f, sub, kPlain);
        const float lh = 24 * s, bw = 300 * s, y1 = top + 106 * s;
        r->hudRect(cx - bw * 0.5f - 8 * s, y1 - 10 * s, bw + 16 * s, rows.size() * lh + 14 * s, vec4(0.05f, 0.06f, 0.08f, 0.72f));
        for (int i = 0; i < (int)rows.size(); ++i) {
            const float y = y1 + i * lh;
            const bool sel = i == row;
            if (sel) r->hudRect(cx - bw * 0.5f, y - 5 * s, bw, lh - 3 * s, kMark);
            r->hudText(cx - Renderer::textWidth(rows[(size_t)i].label, s * 2) * 0.5f, y, s * 2, rows[(size_t)i].label, !rows[(size_t)i].can ? kDim : sel ? kWhite : kPlain);
            hit(cx - bw * 0.5f, y - 5 * s, bw, lh - 3 * s, HIT_ROW, i);
        }
        const std::string line = !note.empty() ? note : rows[(size_t)row].note;
        r->hudText(cx - Renderer::textWidth(line, s * 1.5f) * 0.5f, y1 + rows.size() * lh + 14 * s, s * 1.5f, line, !note.empty() ? kGold : kWhite);
        const char* keys = "UP / DOWN CHOOSE   ENTER TAKES IT   THE MOUSE AND A GAMEPAD WORK AS WELL";
        r->hudText(cx - Renderer::textWidth(keys, s) * 0.5f, top + ph - 14 * s, s, keys, vec4(1, 0.85f, 0.4f, 0.9f));
        (void)fbH;
        return;
    }
    r->hudRect(x0, top, pw, ph, kPanel);
    r->hudText(x0 + 12 * s, top + 9 * s, s * 2, "THE GAME", kGold);
    const float lh = 26 * s, y1 = top + 44 * s, lw = 300 * s;
    for (int i = 0; i < (int)rows.size(); ++i) {
        const float y = y1 + i * lh;
        const bool sel = i == row;
        if (sel) r->hudRect(x0 + 8 * s, y - 6 * s, lw, lh - 4 * s, kMark);
        r->hudText(x0 + 20 * s, y, s * 2, rows[(size_t)i].label, !rows[(size_t)i].can ? kDim : sel ? kWhite : kPlain);
        hit(x0 + 8 * s, y - 6 * s, lw, lh - 4 * s, HIT_ROW, i);
    }
    r->hudRect(x0 + lw + 16 * s, top + 36 * s, s, ph - 70 * s, vec4(1, 1, 1, 0.12f));
    const float rx = x0 + lw + 28 * s;
    float y = top + 44 * s;
    r->hudText(rx, y, s, "NOW", kGold);
    y = lines(r, rx, y + 12 * s, s, choosing ? "CHOOSING A HERO" : saveSummary(), kWhite, 12 * s) + 10 * s;
    r->hudText(rx, y, s, rows[(size_t)row].label, kGold);
    lines(r, rx, y + 12 * s, s, rows[(size_t)row].note, kPlain, 12 * s);
    lines(r, rx, top + ph - 110 * s, s, "A SAVED GAME HOLDS THE HEROES WITH ALL THEY OWN, WHERE\nTHEY STAND, THE DAY AND THE HOUR, WHAT LIES ON THE\nGROUND, AND WHICH LAIRS AND ROOMS ARE CLEARED.\nFELLED TREES AND BROKEN WALLS ARE NOT KEPT.", kDim, 12 * s);
    if (!note.empty()) r->hudText(x0 + 12 * s, top + ph - 34 * s, s * 1.5f, note, kGold);
    r->hudText(x0 + 12 * s, top + ph - 14 * s, s, "UP / DOWN CHOOSE   ENTER TAKES IT   ESC OR TAB BACK TO THE GAME", vec4(1, 0.85f, 0.4f, 0.9f));
}

void Game::drawControlsPage() {
    Menu& m = menu;
    const float s = m.s, x0 = m.x0, top = m.top, pw = 700 * s, ph = 338 * s, lh = 12 * s;
    r->hudRect(x0, top, pw, ph, kPanel);
    r->hudText(x0 + 12 * s, top + 9 * s, s * 2, "CONTROLS", kGold);
    const float colX[3] = { x0 + 290 * s, x0 + 430 * s, x0 + 545 * s }, colW[3] = { 136 * s, 111 * s, 147 * s };
    const char* colName[3] = { "KEYBOARD", "MOUSE", "GAMEPAD" };
    for (int c = 0; c < 3; ++c) r->hudText(colX[c], top + 14 * s, s, colName[c], kGold);
    const std::vector<CRow> rows = controlRows();
    const int n = (int)rows.size(), row = clamp(m.crow, 0, n - 1);
    int& scroll = m.cscroll;
    if (row < scroll + 2) scroll = row - 2;
    if (row > scroll + kCtlVisible - 2) scroll = row - kCtlVisible + 2;
    scroll = clamp(scroll, 0, std::max(0, n - kCtlVisible));
    const float ly = top + 30 * s;
    const input::Settings& st = input::settings();
    char buf[96];
    for (int i = scroll; i < n && i < scroll + kCtlVisible; ++i) {
        const CRow& rw = rows[(size_t)i];
        const float y = ly + (i - scroll) * lh;
        const bool sel = i == row;
        if (rw.kind == C_HEAD) {
            r->hudText(x0 + 12 * s, y + 2 * s, s, rw.label, kGold);
            const float w = Renderer::textWidth(rw.label, s);
            r->hudRect(x0 + 18 * s + w, y + 5 * s, pw - 36 * s - w, s, vec4(0.85f, 0.7f, 0.35f, 0.35f));
            continue;
        }
        if (sel) r->hudRect(x0 + 8 * s, y - 1 * s, pw - 16 * s, lh - 1 * s, vec4(0.85f, 0.7f, 0.35f, rw.kind == C_ACT ? 0.10f : 0.25f));
        r->hudText(x0 + 18 * s, y + 2 * s, s, rw.label, sel ? kWhite : kPlain);
        if (rw.kind == C_ACT) {
            for (int c = 0; c < 3; ++c) {
                const int code = input::bind(rw.index).code[c];
                const bool cell = sel && c == m.ccol;
                if (cell) r->hudRect(colX[c] - 4 * s, y - 1 * s, colW[c], lh - 1 * s, m.capture ? vec4(0.4f, 0.8f, 0.4f, 0.35f) : vec4(0.85f, 0.7f, 0.35f, 0.3f));
                std::string txt = input::name(c, code);
                vec4 col = code < 0 ? kDim : (input::sharedWith(rw.index, c) >= 0 ? vec4(1, 0.8f, 0.45f, 1) : kGreen);
                if (cell && m.capture) { txt = c == 0 ? "PRESS A KEY" : c == 1 ? "PRESS A BUTTON" : "PRESS A BUTTON"; col = kWhite; }
                r->hudText(colX[c], y + 2 * s, s, txt, col);
                hit(colX[c] - 4 * s, y - 1 * s, colW[c], lh - 1 * s, HIT_CTL, i, c);
            }
        } else if (rw.kind == C_SET) {
            if (rw.index == 0 || rw.index == 2) {
                const float v = rw.index == 0 ? st.mouseSens : st.padSens;
                const float bx = colX[0], bw = 150 * s;
                r->hudRect(bx, y + 4 * s, bw, 3 * s, vec4(1, 1, 1, 0.12f));
                r->hudRect(bx, y + 4 * s, bw * clamp((v - 0.2f) / 2.8f, 0.f, 1.f), 3 * s, vec4(0.85f, 0.7f, 0.35f, 0.9f));
                snprintf(buf, sizeof(buf), "%d%%", (int)std::lround(v * 100));
                r->hudText(bx + bw + 8 * s, y + 2 * s, s, buf, sel ? kWhite : kPlain);
            } else {
                const bool on = rw.index == 1 ? st.mouseInvertY : st.padInvertY;
                r->hudText(colX[0], y + 2 * s, s, on ? "ON" : "OFF", on ? kGreen : kRed);
            }
            hit(x0 + 8 * s, y - 1 * s, pw - 16 * s, lh - 1 * s, HIT_CTL, i, -1);
        } else hit(x0 + 8 * s, y - 1 * s, pw - 16 * s, lh - 1 * s, HIT_CTL, i, -1);
    }
    if (scroll > 0) r->hudText(x0 + pw - 10 * s, ly + 2 * s, s, "^", kDim);
    if (scroll + kCtlVisible < n) r->hudText(x0 + pw - 10 * s, ly + (kCtlVisible - 1) * lh + 2 * s, s, "V", kDim);

    float y = ly + kCtlVisible * lh + 6 * s;
    r->hudRect(x0 + 8 * s, y - 4 * s, pw - 16 * s, s, vec4(1, 1, 1, 0.12f));
    const CRow& cur = rows[(size_t)row];
    std::string line; vec4 col = kWhite;
    if (m.noteT > 0) { line = m.note; col = kGold; }
    else if (m.capture) line = m.ccol == 0 ? "PRESS THE KEY THAT IS TO DO THIS. ESC LEAVES IT AS IT IS." : m.ccol == 1 ? "PRESS THE MOUSE BUTTON THAT IS TO DO THIS. ESC LEAVES IT AS IT IS." : "PRESS THE GAMEPAD BUTTON OR TRIGGER THAT IS TO DO THIS. ESC LEAVES IT AS IT IS.";
    else if (cur.kind == C_ACT) {
        const int other = input::sharedWith(cur.index, m.ccol);
        line = other >= 0 ? input::name(m.ccol, input::bind(cur.index).code[m.ccol]) + " IS ALSO: " + input::info(other).label : std::string("ENTER OR A CLICK, THEN THE NEW KEY OR BUTTON. BACKSPACE OR A RIGHT CLICK TAKES IT AWAY.");
    } else if (cur.kind == C_SET) line = "LEFT / RIGHT CHANGE IT.";
    else line = "ENTER, TWICE, PUTS EVERY KEY AND BUTTON BACK AS THE GAME CAME.";
    r->hudText(x0 + 12 * s, y, s, line, col);
    y += lh;
    r->hudText(x0 + 12 * s, y, s, input::padPresent() ? "GAMEPAD: " + input::padName() + ". THE LEFT STICK WALKS, THE RIGHT STICK LOOKS AROUND."
                                                      : std::string("NO GAMEPAD FOUND. PLUG ONE IN AND IT IS USED AT ONCE: THE LEFT STICK WALKS, THE RIGHT STICK LOOKS."), kPlain);
    y += lh;
    r->hudText(x0 + 12 * s, y, s, "THE MOUSE LOOKS AROUND. IN A SCREEN: ARROWS OR WASD CHOOSE, ENTER TAKES, ESC BACK (GAMEPAD: CROSS, A, B).", kPlain);
    y += lh;
    r->hudText(x0 + 12 * s, y, s, "FIXED: F2 GRAPHICS  F10 SOUND  F3 STATS  F4 DEBUG VIEW  F5 SHADOWS  F6 AO  F7 / F8 RAY SCALE  F9 RESPAWN FOES", kDim);
    y += lh + 2 * s;
    r->hudText(x0 + 12 * s, y, s, "UP / DOWN CHOOSE   LEFT / RIGHT THE DEVICE   ENTER CHANGE   BACKSPACE CLEAR   SAVED TO CONTROLS.CFG", vec4(1, 0.85f, 0.4f, 0.9f));
}
