// The controls of play (Input.h): the table of actions with their first bindings, reading the three devices,
// names for keys and buttons, and controls.cfg.
#include "game/Input.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace input {

namespace {
constexpr int K = KEYBOARD, M = MOUSE, P = GAMEPAD;
Bind B(int key, int mouse = -1, int pad = -1) { Bind b; b.code[K] = key; b.code[M] = mouse; b.code[P] = pad; return b; }

const ActionInfo kActions[ACTION_COUNT] = {
    { "move_forward",  "WALK FORWARD",                 "MOVING", B(GLFW_KEY_W) },
    { "move_back",     "WALK BACK",                    "MOVING", B(GLFW_KEY_S) },
    { "move_left",     "STEP LEFT",                    "MOVING", B(GLFW_KEY_A) },
    { "move_right",    "STEP RIGHT",                   "MOVING", B(GLFW_KEY_D) },
    { "sprint",        "SPRINT",                       "MOVING", B(GLFW_KEY_LEFT_SHIFT, -1, GLFW_GAMEPAD_BUTTON_LEFT_THUMB) },
    { "jump",          "JUMP",                         "MOVING", B(GLFW_KEY_SPACE, -1, GLFW_GAMEPAD_BUTTON_A) },
    { "dodge",         "DODGE ROLL",                   "MOVING", B(GLFW_KEY_LEFT_CONTROL, -1, GLFW_GAMEPAD_BUTTON_B) },
    { "attack",        "STRIKE, OR LOOSE AN ARROW",    "FIGHTING", B(-1, GLFW_MOUSE_BUTTON_LEFT, kPadRT) },
    { "aim",           "DRAW THE BOW, RAISE THE SHIELD", "FIGHTING", B(-1, GLFW_MOUSE_BUTTON_RIGHT, kPadLT) },
    { "quick",         "QUICK ABILITY (FLASK, VOLLEY, SPELL)",     "FIGHTING", B(GLFW_KEY_Q, -1, GLFW_GAMEPAD_BUTTON_Y) },
    { "interact",      "TALK TO A KEEPER, RISE AGAIN", "FIGHTING", B(GLFW_KEY_E, -1, GLFW_GAMEPAD_BUTTON_X) },
    { "slot_1",        "HOT BAR 1",                    "HOT BAR", B(GLFW_KEY_1) },
    { "slot_2",        "HOT BAR 2",                    "HOT BAR", B(GLFW_KEY_2) },
    { "slot_3",        "HOT BAR 3",                    "HOT BAR", B(GLFW_KEY_3) },
    { "slot_4",        "HOT BAR 4",                    "HOT BAR", B(GLFW_KEY_4) },
    { "slot_5",        "HOT BAR 5",                    "HOT BAR", B(GLFW_KEY_5) },
    { "slot_6",        "HOT BAR 6",                    "HOT BAR", B(GLFW_KEY_6) },
    { "slot_7",        "HOT BAR 7",                    "HOT BAR", B(GLFW_KEY_7) },
    { "slot_8",        "HOT BAR 8",                    "HOT BAR", B(GLFW_KEY_8) },
    { "slot_9",        "HOT BAR 9",                    "HOT BAR", B(GLFW_KEY_9) },
    { "slot_10",       "HOT BAR 10",                   "HOT BAR", B(GLFW_KEY_0) },
    { "light",         "TORCH OR LANTERN",             "THE HERO", B(GLFW_KEY_L, -1, GLFW_GAMEPAD_BUTTON_DPAD_UP) },
    { "backpack",      "BACKPACK",                     "THE HERO", B(GLFW_KEY_B, -1, GLFW_GAMEPAD_BUTTON_BACK) },
    { "sheet",         "CHARACTER SHEET",              "THE HERO", B(GLFW_KEY_P, -1, GLFW_GAMEPAD_BUTTON_DPAD_LEFT) },
    { "camp",          "MAKE CAMP, GET UP",            "THE HERO", B(GLFW_KEY_Z, -1, GLFW_GAMEPAD_BUTTON_DPAD_DOWN) },
    { "forage",        "FORAGE",                       "THE HERO", B(GLFW_KEY_G) },
    { "change_hero",   "CHANGE HERO, NEXT LEADER",     "THE HERO", B(GLFW_KEY_H, -1, GLFW_GAMEPAD_BUTTON_DPAD_RIGHT) },
    { "view",          "VIEW: SHOULDER, FIRST PERSON, OLD-SCHOOL", "THE HERO", B(GLFW_KEY_V, -1, GLFW_GAMEPAD_BUTTON_RIGHT_THUMB) },
    { "map",           "THE MAP",                      "THE HERO", B(GLFW_KEY_M, -1, GLFW_GAMEPAD_BUTTON_LEFT_BUMPER) },
    { "end_turn",      "END THE TURN",                 "A FIGHT IN TURNS", B(GLFW_KEY_F, -1, GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER) },
    { "next_target",   "NEXT TARGET",                  "A FIGHT IN TURNS", B(GLFW_KEY_E, -1, GLFW_GAMEPAD_BUTTON_X) },
    { "first_aid",     "FIRST AID",                    "A FIGHT IN TURNS", B(GLFW_KEY_M, -1, GLFW_GAMEPAD_BUTTON_LEFT_BUMPER) },
    { "zoom_in",       "VIEW FROM ABOVE: CLOSER",      "THE VIEW FROM ABOVE", B(GLFW_KEY_EQUAL) },
    { "zoom_out",      "VIEW FROM ABOVE: FARTHER",     "THE VIEW FROM ABOVE", B(GLFW_KEY_MINUS) },
    { "turn_left",     "OLD-SCHOOL VIEW: TURN LEFT",   "THE VIEW FROM ABOVE", B(GLFW_KEY_COMMA) },
    { "turn_right",    "OLD-SCHOOL VIEW: TURN RIGHT",  "THE VIEW FROM ABOVE", B(GLFW_KEY_PERIOD) },
    { "old_mouse",     "OLD-SCHOOL VIEW: MOUSE TURNS THE VIEW / POINTER", "THE VIEW FROM ABOVE", B(GLFW_KEY_C) },
    { "menu",          "THIS MENU",                    "OTHER", B(GLFW_KEY_TAB, -1, GLFW_GAMEPAD_BUTTON_START) },
    { "help",          "KEY HELP ON SCREEN ON / OFF",  "OTHER", B(GLFW_KEY_F1) },
    { "free_camera",   "FREE CAMERA",                  "OTHER", B(GLFW_KEY_GRAVE_ACCENT) },
    { "clock_back",    "TURN THE CLOCK BACK",          "OTHER", B(GLFW_KEY_LEFT_BRACKET) },
    { "clock_forward", "TURN THE CLOCK FORWARD",       "OTHER", B(GLFW_KEY_RIGHT_BRACKET) },
    { "weather",       "NEXT KIND OF WEATHER",         "OTHER", B(GLFW_KEY_K) },
};

Bind gBinds[ACTION_COUNT];
bool gBindsSet = false;
Settings gSettings;
GLFWwindow* gWindow = nullptr;
int gPad = -1;
GLFWgamepadstate gState, gPrevState;
bool gKeyWas[GLFW_KEY_LAST + 1] = {}, gKeyNow[GLFW_KEY_LAST + 1] = {};
bool gMouseWas[8] = {}, gMouseNow[8] = {};

void ensure() { if (!gBindsSet) { for (int a = 0; a < ACTION_COUNT; ++a) gBinds[a] = kActions[a].def; gBindsSet = true; } }

float gScroll = 0, gScrollAcc = 0;            // the mouse wheel: what this frame has, and what has come in since
float dead(float v) { const float d = 0.22f; return std::fabs(v) < d ? 0.f : (v - (v > 0 ? d : -d)) / (1.f - d); }
bool padCode(const GLFWgamepadstate& s, int code) {
    if (code < 0 || code >= kPadCodes) return false;
    if (code == kPadLT) return s.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] > 0.f;
    if (code == kPadRT) return s.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] > 0.f;
    return s.buttons[code] == GLFW_PRESS;
}

struct KeyName { int key; const char* name; };
const KeyName kKeyNames[] = {
    { GLFW_KEY_SPACE, "SPACE" }, { GLFW_KEY_APOSTROPHE, "APOSTROPHE" }, { GLFW_KEY_COMMA, "," }, { GLFW_KEY_MINUS, "-" }, { GLFW_KEY_PERIOD, "." }, { GLFW_KEY_SLASH, "/" },
    { GLFW_KEY_SEMICOLON, "SEMICOLON" }, { GLFW_KEY_EQUAL, "=" }, { GLFW_KEY_LEFT_BRACKET, "[" }, { GLFW_KEY_BACKSLASH, "BACKSLASH" }, { GLFW_KEY_RIGHT_BRACKET, "]" },
    { GLFW_KEY_GRAVE_ACCENT, "KEY LEFT OF 1" }, { GLFW_KEY_ESCAPE, "ESC" }, { GLFW_KEY_ENTER, "ENTER" }, { GLFW_KEY_TAB, "TAB" }, { GLFW_KEY_BACKSPACE, "BACKSPACE" },
    { GLFW_KEY_INSERT, "INSERT" }, { GLFW_KEY_DELETE, "DELETE" }, { GLFW_KEY_RIGHT, "RIGHT ARROW" }, { GLFW_KEY_LEFT, "LEFT ARROW" }, { GLFW_KEY_DOWN, "DOWN ARROW" }, { GLFW_KEY_UP, "UP ARROW" },
    { GLFW_KEY_PAGE_UP, "PAGE UP" }, { GLFW_KEY_PAGE_DOWN, "PAGE DOWN" }, { GLFW_KEY_HOME, "HOME" }, { GLFW_KEY_END, "END" }, { GLFW_KEY_CAPS_LOCK, "CAPS LOCK" },
    { GLFW_KEY_LEFT_SHIFT, "LEFT SHIFT" }, { GLFW_KEY_LEFT_CONTROL, "LEFT CTRL" }, { GLFW_KEY_LEFT_ALT, "LEFT ALT" }, { GLFW_KEY_LEFT_SUPER, "LEFT CMD" },
    { GLFW_KEY_RIGHT_SHIFT, "RIGHT SHIFT" }, { GLFW_KEY_RIGHT_CONTROL, "RIGHT CTRL" }, { GLFW_KEY_RIGHT_ALT, "RIGHT ALT" }, { GLFW_KEY_RIGHT_SUPER, "RIGHT CMD" },
    { GLFW_KEY_KP_DECIMAL, "PAD ." }, { GLFW_KEY_KP_DIVIDE, "PAD /" }, { GLFW_KEY_KP_MULTIPLY, "PAD *" }, { GLFW_KEY_KP_SUBTRACT, "PAD -" }, { GLFW_KEY_KP_ADD, "PAD +" },
    { GLFW_KEY_KP_ENTER, "PAD ENTER" }, { GLFW_KEY_KP_EQUAL, "PAD =" }, { GLFW_KEY_MENU, "MENU KEY" },
};
const char* kPadNames[kPadCodes] = { "A", "B", "X", "Y", "LEFT SHOULDER", "RIGHT SHOULDER", "VIEW (BACK)", "MENU (START)", "GUIDE", "LEFT STICK PRESS", "RIGHT STICK PRESS",
                                     "CROSS UP", "CROSS RIGHT", "CROSS DOWN", "CROSS LEFT", "LEFT TRIGGER", "RIGHT TRIGGER" };
const char* kMouseNames[8] = { "LEFT BUTTON", "RIGHT BUTTON", "MIDDLE BUTTON", "BUTTON 4", "BUTTON 5", "BUTTON 6", "BUTTON 7", "BUTTON 8" };
}

const ActionInfo& info(int a) { return kActions[std::clamp(a, 0, (int)ACTION_COUNT - 1)]; }
Bind& bind(int a) { ensure(); return gBinds[std::clamp(a, 0, (int)ACTION_COUNT - 1)]; }
Settings& settings() { return gSettings; }

void init(GLFWwindow* window) {
    ensure();
    gWindow = window;
    std::memset(&gState, 0, sizeof(gState)); std::memset(&gPrevState, 0, sizeof(gPrevState));
    gState.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] = gState.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = -1.f;
    gPrevState = gState;
    glfwSetScrollCallback(window, [](GLFWwindow*, double, double dy) { gScrollAcc += (float)dy; });
}

float scroll() { return gScroll; }

void poll() {
    if (!gWindow) return;
    gScroll = gScrollAcc; gScrollAcc = 0;
    gPrevState = gState;
    GLFWgamepadstate s;
    std::memset(&s, 0, sizeof(s));
    s.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] = s.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = -1.f;
    if (gPad >= 0 && !(glfwJoystickIsGamepad(gPad) && glfwGetGamepadState(gPad, &s))) gPad = -1;
    if (gPad < 0) {
        static int wait = 0;                    // looking for a gamepad that was plugged in later: twice a second is enough
        if (wait-- <= 0) {
            wait = 30;
            for (int j = GLFW_JOYSTICK_1; j <= GLFW_JOYSTICK_LAST; ++j)
                if (glfwJoystickIsGamepad(j) && glfwGetGamepadState(j, &s)) { gPad = j; printf("[input] gamepad: %s\n", glfwGetGamepadName(j)); break; }
        }
    }
    gState = s;
    for (int k = GLFW_KEY_SPACE; k <= GLFW_KEY_LAST; ++k) { gKeyWas[k] = gKeyNow[k]; gKeyNow[k] = glfwGetKey(gWindow, k) == GLFW_PRESS; }
    for (int b = 0; b < 8; ++b) { gMouseWas[b] = gMouseNow[b]; gMouseNow[b] = glfwGetMouseButton(gWindow, b) == GLFW_PRESS; }
}

bool padPresent() { return gPad >= 0; }
std::string padName() {
    if (gPad < 0) return "";
    const char* n = glfwGetGamepadName(gPad);
    std::string s = n ? n : "GAMEPAD";
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}

bool padDown(int code) { return gPad >= 0 && padCode(gState, code); }

bool down(int action, bool usePad) {
    if (!gWindow || action < 0 || action >= ACTION_COUNT) return false;
    const Bind& b = bind(action);
    if (b.code[K] >= GLFW_KEY_SPACE && b.code[K] <= GLFW_KEY_LAST && glfwGetKey(gWindow, b.code[K]) == GLFW_PRESS) return true;
    if (b.code[M] >= 0 && b.code[M] < 8 && glfwGetMouseButton(gWindow, b.code[M]) == GLFW_PRESS) return true;
    return usePad && padDown(b.code[P]);
}

glm::vec2 moveStick() {
    if (gPad < 0) return glm::vec2(0);
    glm::vec2 v(dead(gState.axes[GLFW_GAMEPAD_AXIS_LEFT_X]), -dead(gState.axes[GLFW_GAMEPAD_AXIS_LEFT_Y]));
    return v;
}
glm::vec2 lookStick() {
    if (gPad < 0) return glm::vec2(0);
    return glm::vec2(dead(gState.axes[GLFW_GAMEPAD_AXIS_RIGHT_X]), -dead(gState.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y]));
}

bool padNav(int key) {
    if (gPad < 0) return false;
    const float lx = gState.axes[GLFW_GAMEPAD_AXIS_LEFT_X], ly = gState.axes[GLFW_GAMEPAD_AXIS_LEFT_Y];
    switch (key) {
    case GLFW_KEY_UP: return padCode(gState, GLFW_GAMEPAD_BUTTON_DPAD_UP) || ly < -0.6f;
    case GLFW_KEY_DOWN: return padCode(gState, GLFW_GAMEPAD_BUTTON_DPAD_DOWN) || ly > 0.6f;
    case GLFW_KEY_LEFT: return padCode(gState, GLFW_GAMEPAD_BUTTON_DPAD_LEFT) || lx < -0.6f;
    case GLFW_KEY_RIGHT: return padCode(gState, GLFW_GAMEPAD_BUTTON_DPAD_RIGHT) || lx > 0.6f;
    case GLFW_KEY_ENTER: return padCode(gState, GLFW_GAMEPAD_BUTTON_A);
    case GLFW_KEY_ESCAPE: return padCode(gState, GLFW_GAMEPAD_BUTTON_B);
    case GLFW_KEY_SPACE: return padCode(gState, GLFW_GAMEPAD_BUTTON_X);
    case GLFW_KEY_BACKSPACE: return padCode(gState, GLFW_GAMEPAD_BUTTON_Y);
    case GLFW_KEY_PAGE_UP: return padCode(gState, GLFW_GAMEPAD_BUTTON_LEFT_BUMPER);
    case GLFW_KEY_PAGE_DOWN: return padCode(gState, GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER);
    case GLFW_KEY_T: return padCode(gState, GLFW_GAMEPAD_BUTTON_BACK);
    default: return false;
    }
}

int newKey() {
    for (int k = GLFW_KEY_SPACE; k <= GLFW_KEY_LAST; ++k) if (gKeyNow[k] && !gKeyWas[k]) return k;
    return -1;
}
int newMouse() {
    for (int b = 0; b < 8; ++b) if (gMouseNow[b] && !gMouseWas[b]) return b;
    return -1;
}
int newPad() {
    if (gPad < 0) return -1;
    for (int c = 0; c < kPadCodes; ++c) if (padCode(gState, c) && !padCode(gPrevState, c)) return c;
    return -1;
}

std::string name(int device, int code) {
    if (code < 0) return "-";
    if (device == M) return code < 8 ? kMouseNames[code] : "-";
    if (device == P) return code < kPadCodes ? kPadNames[code] : "-";
    if ((code >= GLFW_KEY_0 && code <= GLFW_KEY_9) || (code >= GLFW_KEY_A && code <= GLFW_KEY_Z)) return std::string(1, (char)code);
    if (code >= GLFW_KEY_F1 && code <= GLFW_KEY_F25) return "F" + std::to_string(code - GLFW_KEY_F1 + 1);
    if (code >= GLFW_KEY_KP_0 && code <= GLFW_KEY_KP_9) return "PAD " + std::to_string(code - GLFW_KEY_KP_0);
    for (const KeyName& k : kKeyNames) if (k.key == code) return k.name;
    return "KEY " + std::to_string(code);
}

int sharedWith(int action, int device) {
    const int code = bind(action).code[device];
    if (code < 0) return -1;
    for (int a = 0; a < ACTION_COUNT; ++a) if (a != action && gBinds[a].code[device] == code) return a;
    return -1;
}

void resetDefaults() {
    gBindsSet = false; ensure();
    const bool help = gSettings.keyHelp;        // not a control: the reset leaves it be
    gSettings = Settings();
    gSettings.keyHelp = help;
}

bool load(const std::string& path) {
    ensure();
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return false;
    char key[64]; int a = 0, b = 0, c = 0;
    while (fscanf(f, "%63s %d %d %d", key, &a, &b, &c) == 4) {
        const std::string k = key;
        if (k == "mouse") { gSettings.mouseSens = std::clamp(a / 100.f, 0.2f, 3.f); gSettings.mouseInvertY = b != 0; continue; }
        if (k == "gamepad") { gSettings.padSens = std::clamp(a / 100.f, 0.2f, 3.f); gSettings.padInvertY = b != 0; continue; }
        if (k == "key_help") { gSettings.keyHelp = a != 0; continue; }
        for (int i = 0; i < ACTION_COUNT; ++i)
            if (k == kActions[i].id) {
                gBinds[i].code[K] = a >= GLFW_KEY_SPACE && a <= GLFW_KEY_LAST ? a : -1;
                gBinds[i].code[M] = b >= 0 && b < 8 ? b : -1;
                gBinds[i].code[P] = c >= 0 && c < kPadCodes ? c : -1;
            }
    }
    fclose(f);
    // the menu must stay within reach whatever the file says
    if (gBinds[MENU].code[K] < 0) gBinds[MENU].code[K] = kActions[MENU].def.code[K];
    return true;
}

bool save(const std::string& path) {
    ensure();
    FILE* f = fopen(path.c_str(), "w");
    if (!f) return false;
    fprintf(f, "mouse %d %d 0\ngamepad %d %d 0\n", (int)std::lround(gSettings.mouseSens * 100), (int)gSettings.mouseInvertY, (int)std::lround(gSettings.padSens * 100), (int)gSettings.padInvertY);
    fprintf(f, "key_help %d 0 0\n", (int)gSettings.keyHelp);
    for (int i = 0; i < ACTION_COUNT; ++i) fprintf(f, "%s %d %d %d\n", kActions[i].id, gBinds[i].code[K], gBinds[i].code[M], gBinds[i].code[P]);
    return fclose(f) == 0;
}

}
