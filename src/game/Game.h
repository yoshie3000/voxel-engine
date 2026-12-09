#pragma once
// Gameplay layer of the demo: over-the-shoulder camera, player and enemy
// melee/ranged combat, projectiles, particles and HUD.
#include <deque>
#include <future>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include "app/Options.h"
#include "game/Destruction.h"
#include "game/Stats.h"
#include "game/Fire.h"
#include "render/Renderer.h"
#include "world/Lighting.h"
#include "world/SunShadow.h"
#include "world/VoxelWorld.h"
#include "world/WorldGen.h"
#include "world/WorldStream.h"

struct GLFWwindow;

enum ActorKind { AK_PLAYER = 0, AK_GOBLIN, AK_SKELETON, AK_TROLL, AK_BAT, AK_COUNT };
enum Hero { HERO_KNIGHT = 0, HERO_WIZARD, HERO_THIEF, HERO_PRIEST, HERO_COUNT };

struct ActorDef {
    int torso = -1, head = -1, arm = -1, leg = -1, weapon = -1, offhand = -1;   // mesh ids
    float hipX, legLen, shoulderX, shoulderY, neckY, armLen;                   // meters
    float radius, height, speed, maxHp;
    float meleeRange, meleeDamage, attackTime, attackHit, attackCooldown;
    bool ranged = false, flying = false;
    int hero = -1;                         // which hero this is (players only)
    int offItem = -1;                      // left-hand item: the thief's second dagger, the priest's shield
    int wing[4] = { -1, -1, -1, -1 };      // flying creatures: inner and outer wing, left then right
    std::vector<uint8_t> debrisMats;
    const char* name = "";
};

struct Actor {
    ActorKind kind = AK_GOBLIN;
    glm::vec3 pos{0}, vel{0};
    float yaw = 0, hp = 1;
    bool onGround = false, alive = true, removed = false;
    float walkPhase = 0, moveAmount = 0;
    float attackT = -1; bool attackHitDone = false; int attackSide = 1;
    float cooldown = 0, hurtT = 0, deathT = 0, draw = 0, rollT = -1, block = 0;
    glm::vec3 rollDir{0};
    // AI
    bool aware = false; float aiTimer = 0, strafeT = 0, strafeDir = 1, stuckT = 0, wanderYaw = 0;
    glm::vec3 lastPos{0}, home{0};
    float visualY = 0;
    float seenT = -10.f; int seenK = 0;    // when the camera last had a clear line to it, see Game::inView
    float fleeT = 0, burnT = 0, regenT = 0;    // rules upkeep (HeroStats.cpp): turned undead run, burns stop a troll's healing
    int mode = 0; float modeT = 0;         // flyers: 0 circling, 1 hovering near the player, 2 swooping, 3 climbing away
};

struct Projectile {
    glm::vec3 pos, vel;
    int type;            // 0 arrow, 1 fireball
    bool fromPlayer, stuck;
    float life, damage;
};

struct Particle {
    glm::vec3 pos, vel, color;
    float life, maxLife, size, emissive, gravity;
};

class Game {
public:
    void init(GLFWwindow* window, VoxelWorld* world, WorldInfo* info, LightVolume* light, Renderer* renderer, const Options& opt,
              WorldStream* stream, LightStore* lightStore);
    glm::vec3 viewPos() const { return camPos; }
    void update(float dt);
    FrameParams frameParams(float aspect);
    void drawEntities();
    bool inView(Actor& a);
    void drawHud(int fbW, int fbH, float fps, float cpuMs, double gpuMs, const std::string& statusLine);
    void setCameraOverride(const CamPose& p) { overrideCam = true; camOverride = p; }
    void setQuality(int sunShadowMode, int voxelAO) { shadowMode = sunShadowMode; aoMode = voxelAO; }
    int shotRequest = 0;           // --chop: numbered screenshots wanted so far
    int variant = 0;               // experimental renderer switches (--variant)
    float renderScale = 1.0f;      // fraction of the base resolution, changed with F7/F8

private:
    void buildModels();
    void spawnAll();
    void respawnPlayer();
    void jumpTo(glm::vec3 pos);
    glm::vec3 streamPos{0}; bool streamPosValid = false;
    float lavaT = 0;
    void updatePlayer(float dt);
    void updateEnemy(Actor& a, float dt);
    void updateBat(Actor& a, float dt);
    void drawBat(const Actor& a);
    void moveActor(Actor& a, float dt);
    void updateProjectiles(float dt);
    void updateParticles(float dt);
    void updateCamera(float dt);
    // foeKind: the creature making an attack roll against the hero (dmg is then rolled from its statistics).
    void damageActor(Actor& a, float dmg, glm::vec3 from, float knock, int foeKind = kNoRoll);
    void fireArrow(glm::vec3 origin, glm::vec3 dir, float speed, float damage, bool fromPlayer);
    void explode(glm::vec3 pos, float damage = 70.f);
    void carve(glm::vec3 pos);
    void burst(glm::vec3 pos, int n, glm::vec3 color, float speed, float emissive, float size = 0.03f, float life = 0.8f);
    void drawActor(const Actor& a);
    bool keyPressed(int key);
    void botInput(glm::vec3& wish, bool& lmb, bool& rmb, bool& jump, bool& fire);
    bool botHop = false; int botWaypoint = 0, botDeaths = 0; float botStuckT = 0, botLogT = 0, botBlockedT = 0, botRouteT = 0; glm::vec3 botLastPos{0};

    GLFWwindow* window = nullptr;
    VoxelWorld* world = nullptr;
    WorldInfo* info = nullptr;
    LightVolume* light = nullptr;
    Renderer* r = nullptr;
    Options opt;

    ActorDef defs[AK_COUNT];
    ActorDef heroDefs[HERO_COUNT];
    int hero = HERO_KNIGHT;
    bool choosing = false; float chooseT = 0;   // the hero selection screen
    void setHero(int h);
    void drawActor(const Actor& a, const ActorDef& d);
    // Character statistics (HeroStats.cpp): one sheet per hero, kept between runs.
    static constexpr int kNoRoll = -100;         // damageActor: harm that asks no attack roll (falls, blasts, trees)
    rpg::Party party;
    rpg::Rng dice;
    bool sheetOpen = false, keepHeroes = false;
    rpg::Sheet& sheet() { return party.sheet[hero]; }
    void initStats();
    void applySheet();                           // hit points, pace and cooldown of the player from the sheet
    void saveHeroes();
    bool heroStrikes(Actor& e, rpg::Action act, float damage, glm::vec3 from, float knock);
    float defendRoll(int foeKind);               // a foe's attack roll against the hero's armor; 0 = a miss
    void foeUpkeep(Actor& a, float dt);          // regeneration and fleeing
    void turnUndead(const rpg::Roll& prayer);
    struct Loot { glm::vec3 pos; rpg::Treasure what; float born; };
    std::vector<Loot> loot;
    int lootMesh = -1;
    void dropTreasure(const Actor& a);           // a slain creature may leave its treasure behind
    void drawLoot();
    void updateSheet();                          // sheet keys and treasure pickup; called once a frame
    void drawSheet(int fbW, int fbH, float s);
    void drawHeroLine(int fbW, int fbH, float s);   // the abilities under the selection screen
    int arrowMesh = -1, fireballMesh = -1, boltMesh = -1;
    float fireCooldownMax = 2.5f;
    Actor player;
    std::vector<Actor> enemies;
    std::vector<Projectile> projectiles;
    std::vector<Particle> particles;
    std::vector<DynLight> flashes;
    std::vector<glm::vec3> pendingCarves;
    Fire fire;
    std::vector<glm::vec4> pendingIgnites;   // xyz meters, w radius
    float fireHurtT = 0;
    void smash(glm::vec3 origin, glm::vec3 dir);
    std::future<LightPatch> pendingLight;
    std::future<std::vector<LightRead>> lightReads;      // light blocks being read from disk for the window
    std::deque<LightRead> lightReady;
    SunShadowMap sunMap;
    struct SunTile { glm::ivec2 tile; uint32_t epoch; std::future<int> done; };
    std::vector<SunTile> sunTiles;      // shadow map tiles being baked on worker threads
    uint32_t sunEpoch = 0;              // counts changes of the land under the map
    WorldStream* stream = nullptr;
    LightStore* lightStore = nullptr;
    Destruction destruction;
    struct SunJob { glm::ivec4 rect; int row; };
    std::vector<SunJob> sunQueue;       // shadow map areas waiting for a refresh
    bool worldWritable = true;
    float shotT = 0; bool chopFound = false; int chopMiss = 0; float chopYaw = 0, chopLogT = 0; glm::vec3 chopStand{0};
    float sunStill = 0;            // seconds since the sun last moved
    glm::vec3 sunDirection() const;

    // camera
    float camYaw = 0.6f, camPitch = -0.15f, camDist = 2.9f, fov = 62.f;
    glm::vec3 camPos{0}, camFwd{0, 0, 1};
    bool flyMode = false, overrideCam = false, mouseCaptured = false;
    CamPose camOverride, flyCam;
    double lastMx = 0, lastMy = 0; bool haveMouse = false;
    bool prevKeys[400] = {}; bool prevLmb = false, prevRmb = false;

    float time = 0, exposure = 1, sunAngle = 0, fireCooldown = 0, sinceDamage = 10, messageT = 0, helpT = 14;
    std::string message;
    int shadowMode = 1;            // 0 off, 1 sun shadow map, 2 map with traced edges, 3 fully traced
    int aoMode = 1;                // 0 off, 1 fast, 2 full
    bool lantern = true, showDebug = false, trollSlain = false;
    int debugMode = 0, kills = 0;
    glm::mat4 lastViewProj{1};
    uint32_t lightEditVersion = 0; float relightTimer = 0;
    uint32_t rng = 12345;
    float frand() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng & 0xFFFFFF) / 16777216.f; }
    float frand(float a, float b) { return a + (b - a) * frand(); }
};

// Models.cpp
void buildActorModels(Renderer& r, ActorDef defs[AK_COUNT], ActorDef heroes[HERO_COUNT], int& arrowMesh, int& fireballMesh, int& boltMesh);
