#pragma once
// The controls of play: every action of the game, and what is bound to it on the keyboard, the mouse and a
// gamepad. The menu's CONTROLS page (Menu.cpp) lists and changes them; they are kept in controls.cfg beside
// the game. The keys that work inside a screen (arrows, enter, escape) are fixed and are not listed here.
#include <string>
#include <glm/glm.hpp>

struct GLFWwindow;

namespace input {

enum Action {
    MOVE_FWD = 0, MOVE_BACK, MOVE_LEFT, MOVE_RIGHT, SPRINT, JUMP, DODGE,
    ATTACK, AIM, QUICK, INTERACT,
    SLOT1, SLOT2, SLOT3, SLOT4, SLOT5, SLOT6, SLOT7, SLOT8, SLOT9, SLOT10,
    LIGHT, PACK, SHEET, CAMP, FORAGE, HERO, VIEW, MAP,
    END_TURN, NEXT_TARGET, FIRST_AID, ZOOM_IN, ZOOM_OUT, TURN_LEFT, TURN_RIGHT, OLD_MOUSE,
    MENU, HELP, FREE_CAM, CLOCK_BACK, CLOCK_FWD, WEATHER,
    ACTION_COUNT
};
enum Device { KEYBOARD = 0, MOUSE, GAMEPAD, DEVICE_COUNT };
// Gamepad codes: GLFW's buttons 0 to 14, then the two triggers.
constexpr int kPadLT = 15, kPadRT = 16, kPadCodes = 17;

struct Bind { int code[DEVICE_COUNT] = { -1, -1, -1 }; };      // -1: nothing bound on that device
struct ActionInfo { const char* id; const char* label; const char* group; Bind def; };
const ActionInfo& info(int action);
Bind& bind(int action);

struct Settings {
    float mouseSens = 1.f, padSens = 1.f;       // 0.2 to 3
    bool mouseInvertY = false, padInvertY = false;
    bool keyHelp = true;                        // the lines of key help at the bottom of the screen
};
Settings& settings();

void init(GLFWwindow* window);
void poll();                                    // once a frame: reads the gamepad, remembers what was held
bool padPresent();
std::string padName();

// Is the action's key, mouse button or gamepad button held? usePad false leaves the gamepad out (while a
// screen is open its buttons walk the screen instead).
bool down(int action, bool usePad = true);
bool padDown(int code);
glm::vec2 moveStick();                          // x right, y forward; dead zone taken out
glm::vec2 lookStick();                          // x right, y up
float scroll();                                 // notches the mouse wheel was turned this frame; away from the player is positive
// A screen's fixed key as the gamepad has it: the cross and the left stick are the arrows, A is enter, B escape,
// X space, Y backspace, the shoulders page up and page down, the view button T.
bool padNav(int glfwKey);

// For rebinding: the key or button that went down this frame, or -1.
int newKey();
int newMouse();
int newPad();
std::string name(int device, int code);         // "LEFT SHIFT", "LEFT BUTTON", "A"; "-" for none
// The other action that has the same key or button on that device, or -1.
int sharedWith(int action, int device);

void resetDefaults();
bool load(const std::string& path);
bool save(const std::string& path);

}
