#pragma once
// Weather: what the sky is doing, apart from the hour. One spell of weather follows another (clear, fair,
// overcast, rain, storm), each lasting a few minutes of real time and passing into the next gradually.
// Nothing here draws: Sky.cpp turns the state into light and colours, the renderers into clouds, rain,
// lightning and moving foliage. No OpenGL and no game state, so it can be run on its own.
#include <cstdint>
#include <glm/glm.hpp>

namespace weather {

enum Kind { Clear, Fair, Overcast, Rain, Storm, KindCount };
const char* name(int kind);
int byName(const char* s);            // -1 when it is not the name of a kind ("auto" included)

struct State {
    float cover = 0.37f;              // how much of the sky is cloud, 0 to 1 (0.37: the scattered clouds of the earlier versions)
    float rain = 0;                   // 0 to 1
    float wind = 0.25f;               // the spell's wind, 0 (still) to 1 (gale)
    float gust = 0.25f;               // the wind at this moment: it rises and falls around `wind`
    float wet = 0;                    // how wet the land is: rises in rain, dries slowly afterwards
    float flash = 0;                  // lightning lighting the sky and the land, 0 to 1
    float bolt = 0;                   // a bolt can be seen (0 to 1), at
    glm::vec2 boltDir{1, 0};          // this bearing,
    float boltShape = 0;              // with this shape
    glm::vec2 windDir{1, 0};          // where the wind blows to (unit)
    glm::vec2 cloudDrift{0};          // how far the cloud layer has travelled, in cloud uv (1 = about 180 m)
    float swayPhase = 0;              // phase of the gust waves that cross grass and trees
};

class Sim {
public:
    State s;
    int kind = Fair, next = Fair;
    bool held = false;                // the kind was chosen (--weather, the K key): it stays
    float left = 0;                   // seconds until the next spell
    int strikes = 0;                  // lightning strikes so far
    bool struck = false;              // a strike began in the last update
    void start(uint32_t seed, int heldKind = -1);      // heldKind >= 0: that weather, at once and for good
    void hold(int k);                 // change to kind k (gradually) and stay; k < 0: let the weather run again
    void update(float dt);
    static float coverOf(int kind);
private:
    uint32_t rng = 1;
    float t = 0, toStrike = 6, strikeT = 100, windBase = 0;
    float pulse[3] = {0, 0, 0};
    float rnd();
    void choose();
};

}
