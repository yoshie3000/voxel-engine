#pragma once
#include <functional>
// Gameplay layer of the demo: over-the-shoulder camera, player and enemy
// melee/ranged combat, projectiles, particles and HUD.
#include <deque>
#include <future>
#include <memory>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include "app/Options.h"
#include "game/Destruction.h"
#include "game/Stats.h"
#include "game/Travel.h"
#include "game/Fire.h"
#include "game/Weather.h"
#include "render/Renderer.h"
#include "world/Lighting.h"
#include "world/SunShadow.h"
#include "world/VoxelWorld.h"
#include "world/WorldGen.h"
#include "world/WorldStream.h"

struct GLFWwindow;

// What the graphics menu (F2) holds. Kept in graphics.cfg beside the game between runs.
struct GraphicsSettings {
    int w = 2560, h = 1440;       // the size the picture is drawn at
    bool fullscreen = false, taa = true, torchShadows = true, softSun = true, bounce = true, glow = true, figures = true, figShadows = true, limbs = true, shine = true, reflections = true, shapes = true, sway = true, hitKick = true, shafts = false, farDetail = true, softShade = true, mirrors = true;
    bool load(const std::string& path);
    bool save(const std::string& path) const;
};


// Kinds from AK_COUNT up are the creatures of the bestiary (rpg::actorKind in Bestiary.h).
enum ActorKind : int { AK_PLAYER = 0, AK_GOBLIN, AK_SKELETON, AK_TROLL, AK_BAT, AK_COUNT };
struct SkinPose { float lean = 0, twist = 0, headPitch = 0, legSwing = 0, arm[2] = { 0, 0 }, spread[2] = { 0, 0 }, elbow[2] = { 0, 0 }, knee[2] = { 0, 0 }; bool holds[2] = { false, false }, hideHead = false, plant = false; };   // index 0 left, 1 right
enum Hero { HERO_KNIGHT = 0, HERO_WIZARD, HERO_THIEF, HERO_PRIEST, HERO_COUNT };

// How fast figures walk and move their limbs, against the first version of the game. Josh, 2026-12-20: a quarter slower.
constexpr float kFigurePace = 0.75f;
constexpr float kRollTime = 0.42f / kFigurePace;     // seconds a dodge roll takes (it covers the same ground as before)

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
    // Creatures of the bestiary (CreatureModels.cpp, Creatures.cpp): the body plan decides how the parts
    // are put together and moved; part[] and m[] mean what that plan's builder says they mean.
    int body = -1, creature = -1;
    int part[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    float m[10] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    float stride = 3.6f;                   // walk cycle speed per meter walked
    // Called once where a figure's numbers are set: walking and blows take the game's pace (the walk cycle goes by
    // the meters walked, so it slows with the walking).
    void takePace() { speed *= kFigurePace; attackTime /= kFigurePace; attackHit /= kFigurePace; }
    bool shield = false, swims = false, built = false;
    // Drawn as one skinned, textured mesh instead of voxel parts (render/SkinnedModel.h): its id, its height in
    // meters and how far its arms hang out from the body (radians).
    std::string skinFile; float skinUsedT = -1e9f; bool skinLoading = false, skinFailed = false;   // a model read when needed, see Game::streamSkins
    int skin = -1; float skinScale = 1.f, skinHang = 0.2f, skinGrip = 0.018f, skinCurl = 1.35f; bool skinPalmBack = false;
};

// Meshes of one creature, made off the main thread and handed to the renderer afterwards.
struct MeshSink {
    std::vector<MeshData> lo, hi;
    int add(MeshData&& l, MeshData&& h) { lo.push_back(std::move(l)); hi.push_back(std::move(h)); return (int)lo.size() - 1; }
};

// What is seen of the blows a figure deals and takes (Impact.cpp). The rules never read it.
constexpr float kFallTime = 0.42f;             // seconds the slain take to reach the ground
struct Feel {
    bool on = false;                       // kept up once a frame; off for figures only put up to be looked at
    float blowT = -1, blowWas = -1;        // the moment of its blow that is shown; attackT at the last frame
    float hold = 0, held = 0;              // seconds its own blow, or its struck body, still stands still
    float stood = 0, low = 0;              // how long this blow has stood still; how much shorter than it its mark is (meleeBlow)
    float power = 0, shiver = 0, flash = 0;
    float tilt = 0, tiltV = 0, turn = 0, turnV = 0;     // thrown over along `push`, and twisted; both swing back
    float fallT = 0; bool landed = false;
    glm::vec3 push{0}, at{0}, slide{0};    // the way the last blow went; where the body was then; how far from its place it is drawn
};

struct Actor {
    ActorKind kind = AK_GOBLIN;
    glm::vec3 pos{0}, vel{0};
    float yaw = 0, hp = 1;
    bool onGround = false, alive = true, removed = false;
    float walkPhase = 0, moveAmount = 0;
    float attackT = -1; bool attackHitDone = false; int attackSide = 1;
    float cooldown = 0, hurtT = 0, deathT = 0, draw = 0, rollT = -1, block = 0;
    float lastHitT = -1e9f;                // when its last blow landed (the bear's crush)
    glm::vec3 rollDir{0};
    // AI
    bool aware = false; float aiTimer = 0, strafeT = 0, strafeDir = 1, stuckT = 0, wanderYaw = 0;
    glm::vec3 lastPos{0}, home{0};
    float visualY = 0;
    float seenT = -10.f; int seenK = 0;    // when the camera last had a clear line to it, see Game::inView
    float fleeT = 0, burnT = 0, regenT = 0;    // rules upkeep (HeroStats.cpp): turned undead run, burns stop a troll's healing
    int mode = 0; float modeT = 0;         // flyers: 0 circling, 1 hovering near the player, 2 swooping, 3 climbing away
    // bestiary creatures (Creatures.cpp)
    int spot = -1;                         // the encounter spot it belongs to
    float trickT = 0, hideT = 0, size = 1; // time to its next trick, time left unseen, how much it has grown
    bool provoked = false, shooting = false, raged = false;
    uint8_t mood = rpg::DS_HOSTILE;        // its disposition toward the hero (rpg::Disposition); once provoked it fights whatever this says
    float watchT = 0, warnedT = -1e9f;     // it keeps an eye on the hero for this long; when its band last gave warning
    bool noTreasure = false;               // half of those met by a random encounter (spot kWildSpot or below, one number per band) carry none
    float notice = 1.f;                    // how far it notices the hero, by what it was doing
    // what the hero's spells and oil have done to it (Abilities.cpp)
    float sleepT = 0, heldT = 0;           // asleep until hurt; held fast while the caster keeps focus
    float dotT = 0, dotTick = 0;           // acid or burning oil: time left, and time to the next round's damage
    int dotDice = 0, dotSides = 0;
    // a fight fought in turns (PartyMode.cpp)
    bool engaged = false, turnDone = false;   // it is part of the fight; it has had its turn this round
    // the town (Services.cpp): a keeper stands at their work and serves the hero (Game::Keeper); townsfolk carry no weapon
    int keeper = 0; bool unarmed = false;
    Feel feel;
    float turnMoved = 0; int turnBlows = 0, turnTarget = -1, lostRounds = 0;
};

struct Projectile {
    glm::vec3 pos, vel;
    int type;            // 0 arrow, 1 fireball
    bool fromPlayer, stuck;
    float life, damage;
    int kind = AK_SKELETON, look = 0;      // who shot it (for the attack roll); 1 venom, 2 web, 3 dark bolt; the hero's: 4 force, 5 acid
    int spell = -1;                        // the hero's spell it carries (rpg::Spell), kOilFlask for the fighter's flask
    int seat = -1;                         // a foe's missile in a fight in turns: the hero it was sent at
};
constexpr int kOilFlask = -2;

struct Particle {
    glm::vec3 pos, vel, color;
    float life, maxLife, size, emissive, gravity;
};

namespace worldgen { struct MegaDungeon; struct MegaArea; }
class Game {
public:
    void init(GLFWwindow* window, VoxelWorld* world, WorldInfo* info, LightVolume* light, Renderer* renderer, const Options& opt,
              WorldStream* stream, LightStore* lightStore);
    glm::vec3 viewPos() const { return camPos; }
    void update(float dt);
    void playFrame(float dt);
    FrameParams frameParams(float aspect);
    void drawEntities();
    bool inView(Actor& a);
    void drawHud(int fbW, int fbH, float fps, float cpuMs, double gpuMs, const std::string& statusLine);
    void setCameraOverride(const CamPose& p) { overrideCam = true; camOverride = p; }
    void setQuality(int sunShadowMode, int voxelAO) { shadowMode = sunShadowMode; aoMode = voxelAO; }
    bool inFight() const { return combat.on; }
    int shotRequest = 0;           // --chop: numbered screenshots wanted so far
    int variant = 0;               // experimental renderer switches (--variant)
    float renderScale = 1.0f;      // fraction of the base resolution, changed with F7/F8
    GraphicsSettings gfx;          // the graphics menu's settings; main.cpp applies them when gfxDirty is set
    bool gfxDirty = false, gfxOpen = false;
    int gfxRow = 0;
    void changeGraphics(int row, int dir);
    void drawGraphicsMenu(int fbW, int fbH, float s);
    // Music and sound (AudioEditor.cpp; audio/Audio.h plays them): the editor (F10), and what the game itself makes heard.
    bool audioOpen = false;
    bool updateAudioEditor(float dt);
    void audioEditorKey(char k);
    void audioRowVolume(float v);
    void drawAudioEditor(int fbW, int fbH);
    void audioFrame(float dt);     // once a frame, after update
    int musicArea() const;         // the area (audio::Area) whose music belongs where the hero is
    // The menu (Menu.cpp): Tab brings up its pages (the game, the controls, graphics, music and sound); at launch it
    // stands before the game as the title screen. The graphics menu and the audio editor above are two of its pages.
    bool menuUp() const { return menu.open; }
    void leaving();                // the window is being closed: the game in play is kept as the autosave
    // The maps (MapScreen.cpp): the world, the biome the hero is in, the encounter area they stand in. M opens them as
    // a screen of their own; drawMapPage and mapKeys let a menu show them as one of its pages.
    struct MapPic { int tex = -1, w = 0, h = 0; glm::vec2 lo{0}, hi{0}; bool ready = false, busy = false; std::future<std::vector<uint8_t>> job; };   // a picture and the land it shows (meters)
    struct MapNode { int32_t x, z; int16_t y; uint8_t level, flags; };       // a 20 cm square of floor that can be walked to
    enum : uint8_t { MN_OPEN = 1 /* under the open sky */, MN_WATER = 2 };
    struct Maps {
        bool open = false, started = false, wasCaptured = false, biomeAsked = false;
        int level = 1;                           // 0 the world, 1 the biome, 2 the area
        MapPic world, biome, area;
        int biomeKind = 0, biomeKey = -1; bool biomeWhole = true;
        std::vector<uint8_t> biomeMask;          // the cells of the biome grid that make up the hero's stretch of country
        int areaIndex = -1, viewLevel = 0, heroLevel = 0, areaStep = 1;
        std::vector<MapNode> nodes; std::vector<float> levelY; glm::ivec2 areaLo{0};
        std::string script; float scriptAt = 3.f; int scriptWait = 0;       // test hook, see updateMap
    } maps;
    bool updateMap();              // once a frame; true while the map is open (the game stands still behind it)
    void drawMap(int fbW, int fbH, float s);
    void drawMapPage(float x, float y, float w, float h, float s);
    bool mapKeys();                // the open map's keys; true when it was closed
    void openMap(int level);       // -1: the closest map there is
    void closeMap();
    bool mapAllowed() const;
    int mapArea() const;           // the encounter area the hero stands in, or -1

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
    // rule 0: a blast that weakens with distance (test hooks); 1: the fireball spell, the same for all near it; 2: burning oil
    void explode(glm::vec3 pos, float damage = 70.f, int rule = 0);
    void carve(glm::vec3 pos);
    void burst(glm::vec3 pos, int n, glm::vec3 color, float speed, float emissive, float size = 0.03f, float life = 0.8f);
    void drawActor(const Actor& a);
    // How a blow feels (Impact.cpp): only what is seen.
    struct Flinch { float lean = 0, twist = 0, head = 0, arms = 0; };
    struct Kick { float yaw = 0, yawV = 0, pitch = 0, pitchV = 0, zoom = 0, zoomV = 0, shake = 0; } kick;
    void updateImpact(float dt);
    void feelActor(Actor& a, const ActorDef& d, float dt);
    void struck(Actor& a, float dmg, glm::vec3 from, float knock, int foeKind);
    void swayed(Actor& a, glm::vec3 from);
    void blowLanded(const Actor& e, bool crit);
    void holdBlow(Actor& a, float seconds);
    void jolt(glm::vec3 along, float size);
    void joltedView(glm::vec3& fwd, float& fovDeg) const;
    float blowTime(const Actor& a) const;
    float fallOf(const Actor& a) const;
    glm::mat4 fallTurn(const Actor& a, float angle) const;
    glm::vec4 hurtTint(const Actor& a) const;
    Flinch flinchOf(const Actor& a) const;
    glm::mat4 placeOf(const Actor& a, const ActorDef& d) const;
    void drawTrails();
    bool keyPressed(int key);
    // Controls (Input.h): an action's key, mouse button or gamepad button. While a screen is open the gamepad walks
    // the screen (keyDown answers for its cross and buttons as for the arrows, enter and escape) and plays no action.
    bool keyDown(int key) const;
    bool actDown(int action) const;
    bool actPressed(int action);
    bool screenUp() const { return menu.open || maps.open || packOpen || sheetOpen || choosing; }
    void syncInput();              // whatever is held now is not a fresh press
    bool prevAct[64] = {};
    int keyInject = -1;            // VX_KEYS: the key a test script holds this frame
    void scriptKeys();

    enum { PG_GAME = 0, PG_CONTROLS, PG_GRAPHICS, PG_SOUND, PG_COUNT };
    enum { SUB_MAIN = 0, SUB_SAVE, SUB_LOAD };
    struct MenuHit { float x, y, w, h; int kind, a, b; };
    struct MenuRow { std::string label, note; int act = 0; bool can = true; };
    struct SlotInfo { std::string id, label, summary, when; long long stamp = 0; bool there = false, fits = true; };
    struct Menu {
        bool open = false, title = false, wasCaptured = false;
        int page = 0, row = 0, sub = 0, slot = 0, frame = 0;
        int askAct = -1, askArg = -1; float askT = 0;      // an act that must be asked for twice
        std::string note; float noteT = 0;
        int crow = 1, ccol = 0, cscroll = 0; bool capture = false; int captureFrame = 0; float captureT = 0, holdT = 0;
        glm::vec2 mouse{0}, mouseWas{-1}; bool lmbWas = true, rmbWas = true;
        std::vector<MenuHit> hits;                         // what the last frame drew that the mouse can press
        std::vector<SlotInfo> slots;
        float s = 2, x0 = 0, y0 = 0, top = 0;              // the layout of the frame being drawn: scale, corner, where a page begins
    } menu;
    bool keyHelpOn() const;                                 // the lines of key help at the bottom of the screen
    void setKeyHelp(bool on);                             // kept in controls.cfg
    bool updateMenu(float dt);
    void openMenu(int page);
    void closeMenu();
    void setMenuPage(int page);
    void menuNote(const std::string& text) { menu.note = text; menu.noteT = 4.f; }
    std::vector<MenuRow> menuRows() const;
    void menuAct(int act);
    void menuHit(const MenuHit& h, int how);              // how: 0 the mouse is over it, 1 a click, 2 a right click
    void updateGamePage();
    void updateControlsPage(float dt);
    bool graphicsKeys();
    void drawMenu(int fbW, int fbH);
    void drawGamePage(int fbW, int fbH);
    void drawControlsPage();
    void hit(float x, float y, float w, float h, int kind, int a = 0, int b = 0) { menu.hits.push_back({ x, y, w, h, kind, a, b }); }
    // Saved games (SaveGame.cpp): the heroes' sheets and where the adventure stands, one pair of files to a slot.
    bool startSaved = false;                     // the state to restart from has been written
    bool canSave(std::string* why = nullptr) const;
    bool saveGame(const std::string& slot);
    bool loadGame(const std::string& slot, std::string* why = nullptr);
    void newGame();
    void toTitle();
    void readSlots();
    std::string saveSummary() const;
    void botInput(glm::vec3& wish, bool& lmb, bool& rmb, bool& jump, bool& fire);
    bool botHop = false; int botWaypoint = 0, botDeaths = 0; float botOverT = 0, botSkipFliersT = 0, botStuckT = 0, botLogT = 0, botBlockedT = 0, botRouteT = 0; glm::vec3 botLastPos{0};

    GLFWwindow* window = nullptr;
    VoxelWorld* world = nullptr;
    WorldInfo* info = nullptr;
    LightVolume* light = nullptr;
    Renderer* r = nullptr;
    Options opt;

    std::vector<ActorDef> defs;
    ActorDef heroDefs[HERO_COUNT];
    int hero = HERO_KNIGHT;
    bool choosing = false; float chooseT = 0;   // the hero selection screen
    void setHero(int h);
    void drawActor(const Actor& a, const ActorDef& d);
    void drawFigure(const Actor& a, const ActorDef& d);
    // Character statistics (HeroStats.cpp): one sheet per hero, kept between runs.
    static constexpr int kNoRoll = -100;         // damageActor: harm that asks no attack roll (falls, blasts, trees)
    rpg::Party party;
    rpg::Rng dice;
    bool sheetOpen = false, keepHeroes = false;
    rpg::Sheet& sheet() { return party.sheet[hero]; }
    void initStats();
    void applySheet();                           // hit points, pace and cooldown of the player from the sheet
    void saveHeroes();
    bool heroStrikes(Actor& e, rpg::Action act, bool backstab, glm::vec3 from, float knock);
    int foeWhich = -1, foeExtra = 0;             // which attack the next defendRoll is against, and damage added to it
    float defendRoll(int foeKind);               // a foe's attack roll against the hero's armor; 0 = a miss
    void foeUpkeep(Actor& a, float dt);          // regeneration and fleeing
    void turnUndead(int prayerTotal);

    // Class abilities and spells on the hot bar (Abilities.cpp).
    enum Skill { SK_FLASK = 0, SK_VOLLEY, SK_HIDE, SKILL_COUNT };
    struct BarSlot { int spell = -1, skill = -1; };
    std::vector<BarSlot> bar;                    // what the number keys do for this hero
    void buildBar();
    void updateAbilities(float dt, bool canAct, bool quickKey);
    bool useSlot(int i);
    bool castSpell(int sp);                      // the casting roll and what follows; false if nothing was tried
    void spellEffect(int sp, bool crit, Actor* foe, glm::vec3 place);
    void spellStrikes(Actor& e, const Projectile& pr);       // a spell's missile has reached its target
    bool useSkill(int sk);
    void mishap(int sp);                         // a wizard's 1 on a casting roll
    void endFocus();
    void focusCheck();
    void heroHurt();                             // pain tests focus and ends hiding
    bool foeHelpless(Actor& a, float dt);        // asleep or held: true if it does nothing this step
    Actor* aimedFoe(float range, bool needSight = true);
    glm::vec3 aimPoint(float range);
    int heroArmor();                             // armor class with the spells that guard
    void drawBar(int fbW, int fbH, float s);
    void drawImages();                           // the wizard's mirror images
    void rollNote(const std::string& text, glm::vec3 color);     // a line of the dice log
    struct RollLine { std::string text; glm::vec3 color; float born; };
    std::deque<RollLine> rollLog;
    float lostT[rpg::SPELL_COUNT] = {}, readyT[rpg::SPELL_COUNT] = {}, skillT[SKILL_COUNT] = {}, castT = 0;
    bool penance[rpg::SPELL_COUNT] = {};         // a priest's spell that waits for a sacrifice of gold
    struct Magic {
        float armorT = 0, shieldT = 0, holyT = 0, cleanseT = 0, imagesT = 0, lightT = 0, hiddenT = 0, glowT = 0, conduitT = 0;
        int armorAC = 14, shieldBonus = 2, holyBonus = 1, images = 0, luck = 0, conduitTier = 0, lastTotal = 0;
        int focus = -1; float focusT = 0;        // the spell held by focus, and time to the next roll to keep it
        bool lightPlaced = false; glm::vec3 lightPos{0}; float lightRange = 15.f;
    } magic;
    // What lies on the ground: a creature's treasure, or gear the hero put down (item >= 0; dropped: it waits to be
    // taken back through the backpack screen and is not picked up by walking over it).
    struct Loot { glm::vec3 pos; rpg::Treasure what; float born; int item = -1, count = 0; bool dropped = false; int room = -1; /* a keyed area's treasure: its room */ };
    std::vector<Loot> loot;
    int lootMesh = -1;
    void dropTreasure(const Actor& a);           // a slain creature may leave its treasure behind
    void drawLoot();
    void updateSheet();                          // sheet keys and treasure pickup; called once a frame
    void drawSheet(int fbW, int fbH, float s);
    void drawHeroLine(int fbW, int fbH, float s);   // the abilities under the selection screen
    int arrowMesh = -1, fireballMesh = -1, boltMesh = -1;
    // The bestiary (Creatures.cpp): models, drawing, tricks, and who is met where.
    void initCreatures();
    void streamSkins();
    struct SkinLoad { int kind; std::future<std::shared_ptr<SkinnedData>> done; };
    std::vector<SkinLoad> skinLoads;
    void drawCreature(const Actor& a, const ActorDef& d);
    bool creatureThinks(Actor& a, float dt, bool los, float flat, glm::vec3 to, glm::vec3& wish, float& speed);   // true: it has acted this step
    void creatureTouch(Actor& a, float hpBefore);          // what its blow does beyond the wound
    void updateSwimmer(Actor& a, float dt);
    void updateEncounters(float dt);
    // Travel over the open land (Wilderness.cpp): the clock, the checks hex by hex, the town's peace.
    static constexpr int kWildSpot = -2;
    void updateTravel(float dt);
    void drawTravelHud(int fbW, int fbH, float s);
    bool inTown(glm::vec3 p, float margin) const;
    // Settlements and the points of interest of the hexes (world/Overland.h)
    int settleNow = -1, poiNow = -1; float overlandT = 0;
    std::vector<uint8_t> poiLooted;
    int settlementAt(glm::vec3 p, float margin) const;    // the settlement p lies in (or -1); ruins do not count
    void updateOverland(float dt);
    float hourSeconds() const;
    float travelHours = 8.f, sinceCheck = 0, travelTickT = 0;
    int hexNow = -1, wildSerial = 0, travelChecks = 0, travelMet = 0;
    int hudTerrain = 0, hudDanger = 0; bool hudAbroad = false, hudTown = false, wasInTown = false;
    bool heroSafe = false;                 // the hero is inside the town walls: nothing notices or attacks them
    // Adventuring sites (Sites.cpp): what the rolled rooms of the dungeon, the caves and the towers hold.
    struct RoomState { bool entered = false, sprung = false, looted = false, fell = false; float roundT = 0;
                       int rounds = 0, lootLeft = -1; bool lootGone = false, dimTold = false; uint32_t trapsSprung = 0; };     // a keyed area's events (RoomEvents.cpp)
    void roomEvents(const worldgen::MegaArea& key, int room, float dt, bool round);
    int megaLockDC(glm::vec3 door);
    float lightDrain = 1.f;                      // how many times as fast light burns where the hero stands
    // The mega dungeon this world holds (world/MegaDungeon.h): its key is read when the game starts, so who waits in an
    // encounter area, its treasure and its text can change without building the world again.
    const worldgen::MegaDungeon* megaOf(int megaLevel);              // the mega dungeon a room's megaLevel names (nullptr: none)
    const worldgen::MegaArea* megaArea(const RoomInfo& r);
    float storyShotT = 0; int storyShots = 0;
    std::string storyText; float storyT = 0, storyLife = 0;      // an area's text, shown in a panel at the foot of the screen
    void showStory(const std::string& head, const std::string& text);
    void drawStory(int fbW, int fbH, float s);
    std::vector<RoomState> roomStates;
    std::vector<int> spotRoom;             // the room an encounter spot belongs to, or -1
    int siteNow = -1, roomNow = -1, crawlRound = 0, crawlChecks = 0, crawlMet = 0;
    float crawlT = 0, siteCheckT = 0;
    // Biomes and encounter areas (Areas.cpp): who lives where by the rules' tables, and the name shown on entering.
    std::vector<int> spotArea;             // the encounter area a spot belongs to (index into WorldInfo::areas), or -1
    bool areasReady = false;
    int castleArea = -1, minesArea = -1, areaNow = -1, areaRound = 0;
    int biomeSeen = -1, biomeShown = -1;
    float biomeT = 0, areaTickT = 0, areaOutT = 0, areaCrawlT = 0;
    std::string titleText, titleSub; float titleT = 0;
    void startMaps();
    void buildBiomeMap();
    void buildAreaMap();
    void paintAreaMap();
    void initAreas();
    void updateAreas(float dt);
    void showTitle(const std::string& title, const std::string& sub);
    void drawTitle(int fbW, int fbH, float s);
    int biomeAt(glm::vec3 p) const;        // BI_ in WorldGen.h, or -1 where the land has no biome grid
    int minesAt(glm::vec3 p) const;        // the area of the mines whose gate is nearest, or -1
    void spotTables(int spot, int& own, int& around) const;
    int rollResident(int own, int around, int tier, uint32_t hash, int& count, const std::function<bool(const rpg::Creature&)>& fits) const;
    void dressLairActor(Actor& a, int spot);
    void initSites();
    void updateSites(float dt);
    // doors of hand-drawn dungeons (Doors.cpp)
    struct DoorState { bool open = false, unlocked = false; float cool = 0; int tries = 0; };
    std::vector<DoorState> doorStates;
    float doorCheckT = 0;
    void updateDoors(float dt);
    bool doorStands(size_t i) const;
    void carveDoor(size_t i);
    int roomCreature(int spot, uint32_t hash, int& count);
    void dressRoomActor(Actor& a, int spot, int k);
    bool antimagic() const;                // the hero stands where no spell can be cast
    void updateAilments(float dt);
    Actor& spawnCreature(int kind, glm::vec3 p, int spot);
    bool heroSaves(int ability, int dc, bool edge = false);      // edge: the better of two dice
    struct SpotState { int creature = -1, count = 0, alive = 0; bool live = false, cleared = false; float restT = 0; };
    std::vector<SpotState> spots;
    float encounterT = 0; int heroTier = 0, shownTier = -1; float tierT = 0;
    struct Ailments { float poisonT = 0, poisonTick = 0, poisonDmg = 0, stunT = 0, stunGuardT = 0, slowT = 0, weakT = 0, darkT = 0, pullT = 0, corrodeT = 0; glm::vec3 pullTo{0}; } ail;
    int webMesh = -1, spitMesh = -1, warmNext = 0;
    float fireCooldownMax = 2.5f;
    Actor player;
    // Full party mode (PartyMode.cpp): all four heroes are in the land. One is played (`player`, `hero` and the
    // state above are that one's); the others wait in their seats, follow the leader, and take their turns in a fight.
    struct Seat {
        Actor a; Magic magic; Ailments ail;
        float lostT[rpg::SPELL_COUNT] = {}, readyT[rpg::SPELL_COUNT] = {}, skillT[SKILL_COUNT] = {}, castT = 0, fireCooldown = 0, sinceDamage = 10;
        bool penance[rpg::SPELL_COUNT] = {};
        float stuckT = 0, checkT = 0; glm::vec3 lastPos{0};
    };
    struct Down { bool dying = false, stable = false, dead = false, rolled = false; int rounds = 0; float riseT = 0; };   // a hero at 0 hit points
    enum { TURN_FOES = HERO_COUNT };
    struct Combat {
        bool on = false, surprise = false;
        int phase = 0;                         // 0 the call to arms, 1 a turn is being played, 2 the fight is over
        std::vector<int> order; int turn = 0, round = 0;
        int rolls[HERO_COUNT + 1] = {}, d20[HERO_COUNT + 1] = {};
        float t = 0, turnT = 0, moved = 0, idleT = 0, foesT = 0;
        bool acted = false, wantEnd = false, quiet = true; int quietRounds = 0;
        glm::vec3 lastPos{0}, targetPos{0}; bool hasTarget = false;
        int leaderWas = 0, foesAtStart = 0;
        glm::vec3 focus{0}; float cutY = 0, zoom = 12.f, camK = 0, dist = 12.f;
        float graceT = 0, provokedT = -10.f, partyStruckT = -10.f; bool foesAmbush = false;
        std::string banner; float bannerT = 0;
        int botStuck = 0; glm::vec3 botLast{0}; float botT = 0;
    } combat;
    bool partyOn = false;
    Seat seats[HERO_COUNT]; Down down[HERO_COUNT]; ActorDef seatDef[HERO_COUNT];
    int lightBearer = 0;
    std::deque<glm::vec3> trail;             // where the leader has walked: the others come the same way
    glm::vec3 aimPos{0}, aimFwd{0, 0, 1}; float aimYaw = 0;     // what the hero aims along: the camera's view, or in a fight the line to the target
    Actor& heroActor(int h) { return h == hero ? player : seats[h].a; }
    const Actor& heroActor(int h) const { return h == hero ? player : seats[h].a; }
    Magic& magicOf(int h) { return h == hero ? magic : seats[h].magic; }
    const Actor& lightActor() const { return partyOn ? heroActor(lightBearer) : player; }
    bool heroUp(int h) const { return heroActor(h).alive && !down[h].dead; }
    void calcSeatDef(int h);
    void initParty();
    void placeParty();                       // the others take their places behind the leader
    void stow(int h); void unstow(int h);
    void sitIn(int h, bool full);            // another hero becomes the one that is played
    void nextLeader();
    void updateFollowers(float dt);
    void updateParty(float dt);              // once a frame: who is down, whether a fight begins
    void tickSeat(Seat& s, float dt);
    void shareXp(int xp);
    void restParty();
    bool healParty(const char* what, int hp, const std::string& dice, bool all);
    void heroFalls();
    bool foeCalm(const Actor& a) const;            // it leaves the hero alone as things stand
    void rouse(Actor& a);                          // struck or crowded: it fights, and so does its band
    void takeStock(Actor& a, float dist, float reach);   // a creature that sees the hero decides: attack, warn or watch
    Actor* swingTarget(float range);               // the one creature a swing of the hero's weapon can land on
    bool foeReaches(const Actor& e);         // it can see one of the heroes, or stands right by one
    void startCombat();
    void endCombat(const char* why, bool wiped);
    void rollInitiative();
    void beginTurn();
    void endTurn();
    void roundEnds();
    void combatStep(float dt);
    void foesTurn(float dt);
    void botCombat(glm::vec3& wish, bool& lmb, bool& rmb, bool& jump, bool& fire);
    Actor* combatTarget();
    void nextTarget(int dir);
    void firstAid();
    void dotBite(Actor& e);
    void combatCamera(float dt, glm::vec3 followPos, glm::vec3 followFwd);
    void drawPartyHud(int fbW, int fbH, float s);
    void drawParty();
    void partyLights(FrameParams& p, float daySky);
    glm::vec3 lightProbe() const;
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
    // Day and night (Sky.cpp).
    float dayHours = 12.f, dayRate = 0;  // the hour of the day, and game hours that pass in a second (0: the clock stands)
    int dayNumber = 1;
    struct Sky { glm::vec3 orbDir{0, 1, 0}, sunColor{2.8f, 2.5f, 2.1f}, orbColor{2.8f, 2.5f, 2.1f}, sky{0.30f, 0.50f, 0.95f}, horizon{0.5f, 0.6f, 0.7f}, cloud{1.f}; float daylight = 1, night = 0, stars = 0; } skyNow;
    weather::Sim wx;                    // the weather (Weather.h); Sky.cpp turns it into light
    void updateWeather(float dt);
    void rainSplashes(float dt);
    glm::vec3 orbDirection(float hours) const;
    glm::vec3 lightDirection(float hours) const;
    void updateSky(float dt);
    SunShadowMap sunMaps[2];            // the shadow map in use and the one being baked for the light's next stand
    int sunFront = 0; bool sunBack = false; float sunFade = 0, sunBakeStart = 0, sunBakeSeconds = 12.f;
    void resetSunMaps(glm::vec3 around);
    void bakeSunWindow(int which, int around);
    void updateSunMaps(float dt);
    void refreshSunRects();
    struct SunTile { int which; uint32_t gen; glm::ivec2 tile; uint32_t epoch; std::future<std::vector<float>> done; };
    std::vector<SunTile> sunTiles;      // shadow map tiles being baked on worker threads
    uint32_t sunEpoch = 0;              // counts changes of the land under the map
    WorldStream* stream = nullptr;
    LightStore* lightStore = nullptr;
    Destruction destruction;
    struct SunJob { glm::ivec4 rect; int row; };
    std::vector<SunJob> sunQueue;       // shadow map areas waiting for a refresh
    bool worldWritable = true;
    float shotT = 0; bool chopFound = false; int chopMiss = 0; float chopYaw = 0, chopLogT = 0; glm::vec3 chopStand{0};
    // Gear, light and darkness (Backpack.cpp; the rules are in Gear.h).
    bool packOpen = false, inDark = false, travelForce = false, overloaded = false;
    // The backpack screen (PackScreen.cpp): a grid of squares, one to a gear slot, and things dragged between
    // the grid, the hand that holds the light, the ground and the town's market.
    struct PackDrag { int zone = 0, index = -1, part = 0; glm::vec2 start{0}; bool moved = false; } drag;
    int packCursor = 0;                      // the square the keys act on
    glm::vec2 packMouse{0}, packMouseWas{-1};
    bool packWasCaptured = false; int packFrame = 0;
    void setPack(bool open);
    bool takeLoot(size_t index, int cell);   // from the ground into the pack; cell -1: wherever there is room
    void dropStack(int index);
    void lightEvent(int ev, bool quiet);
    std::vector<int> groundNear() const;     // what lies within reach, as indices into loot
    std::string packNote; float packNoteT = -10.f;
    rpg::Lights lights;                      // the torch or lantern in the hero's hand
    float darkRoundT = 0, lightWarned = 0;
    struct Campfire { glm::vec3 pos{0}; float left = 0; } campfire;     // hours of the game's clock it still burns
    int torchMesh = -1, lanternMesh = -1;
    glm::vec3 lightHand = glm::vec3(0); bool lightHandOn = false;   // where a mesh figure's hand holds the light this frame
    void initGear();
    void updateGear(float dt);
    void updatePack();
    void drawPack(int fbW, int fbH, float s);
    void drawLightHud(int fbW, int fbH, float s);
    void drawGear();
    void pressLight(bool quiet);
    bool litAt(glm::vec3 p) const;           // is there light to see by at a place
    void heroLights(FrameParams& p, float daySky);
    void poseSkin(const ActorDef& d, const glm::mat4& body, const SkinPose& p, const glm::vec4& tint, glm::mat4 handM[2], glm::mat4 foreM[2], float foreLen[2]);
    glm::vec3 handPos() const;
    bool takeArrows(int n);
    bool takeOil();
    void makeCampfire();
    // Camping (Camp.cpp): lying down to rest, the hours of the night and what they bring, hunger and foraging.
    struct Camp {
        rpg::Rest rest;                      // the hours of sleep still owed
        bool asleep = false, safe = false, bedOut = false, forced = false;
        float lie = 0;                       // 0 standing, 1 lying down
        glm::vec3 bed{0}; float bedYaw = 0;  // where the bedroll is spread
        float fireAwayT = 0, hpWas = 0;
    } camp;
    int startPick = 1; float newAskT = 0;    // the selection screen: the level a new hero sets out at; N pressed once
    int foragedDay[HERO_COUNT] = {};
    int bedMesh = -1, logsMesh = -1;
    // set pieces of the great rooms drawn as models (Props.cpp)
    int propMesh[PK_COUNT], propSkin[PK_COUNT] = {}; glm::vec3 propLo[PK_COUNT], propHi[PK_COUNT];      // initProps fills them
    void initProps();
    void drawProps();
    void initCamp();
    void rest(bool bed = false);             // lie down: a new rest, or the hours left of a broken one; bed: at the inn, which also feeds the hero
    void wake(bool stressed);
    void finishRest();
    void forage();
    void passHours(float hours);             // the clock, the fire and whatever burns, while the hero sleeps
    void updateCamp(float dt);
    void drawCamp();
    void drawCampHud(int fbW, int fbH, float s);
    void darkEncounter();

    // The town's services (Services.cpp; the rules are in TownRules.h): the keepers of the inn, the temple, the
    // smithy, the fighting school and the market, whom a click in town talks to, and the screen each of them opens.
    enum Keeper { KP_NONE = 0, KP_INN, KP_TEMPLE, KP_SMITH, KP_TRAINER, KP_MARKET, KP_COUNT };
    struct SvcRow { std::string label, price, note; bool can = true; int act = 0, arg = 0; };
    struct SvcLine { std::string text; glm::vec3 color; };
    struct Service { int keeper = 0, row = 0, frame = 0; std::vector<SvcLine> log; glm::vec2 mouse{0}, mouseWas{-1}; } svc;
    ActorDef townDefs[KP_COUNT];             // how they look: [0] the townsfolk, unarmed; the rest the keepers
    int keeperSkin[KP_COUNT] = { -1, -1, -1, -1, -1, -1 };   // the keepers' own models
    int keeperHint = 0; float keeperHintT = -10.f;
    void serviceScript(const char* script);  // a test hook, see Services.cpp
    void initServices();
    const ActorDef& townLook(const Actor& a);
    Actor* keeperAimed();
    void openService(int keeper);
    std::vector<SvcRow> serviceRows();
    void serviceAct(const SvcRow& row);
    void serviceSay(const std::string& text, glm::vec3 color);
    void updateService();
    void drawService(int fbW, int fbH, float s);
    void drawKeeperHint(int fbW, int fbH, float s);
    void gainXp(int xp);                     // experience that does not come from a treasure taken up

    struct AudioEd { int tab = 0, row[2] = { 3, 3 }, scroll[2] = { 0, 0 }, file = 0, fileScroll = 0; bool right = false, hearing = false; std::string note; float noteT = 0, holdT = 0; } aed;
    struct Heard { int strikes = -1, step = 0; bool stepKnown = false; float airT = 0, fightT = 0; } snd;     // what audioFrame last saw

    // camera
    float camYaw = 0.6f, camPitch = -0.15f, camDist = 2.9f, fov = 62.f;
    glm::vec3 camPos{0}, camFwd{0, 0, 1};
    bool flyMode = false, overrideCam = false, mouseCaptured = false;
    bool firstPerson = false; float fpBlend = 0;     // V: seen through the hero's eyes; fpBlend eases between the two views
    // The old-school view (OldSchool.cpp): the land seen from high above at an angle, the mouse free as a pointer the
    // hero aims at, and a status window with the heroes' heads that the mouse drags about.
    struct OldSchool {
        bool on = false, freed = false;          // freed: it was this view that let the mouse go
        bool look = true;                        // the mouse turns and tilts the view, as in the other views; false: it is a pointer on the screen
        float pitch = -0.93f, pitchNow = -0.93f; // how steeply the view looks down (radians); the mouse tilts it
        float k = 0, zoom = 24.f, dist = 24.f;   // k eases between the views; meters from the hero
        glm::vec3 focus{0}; float cutY = 0, cutR = 0, roofT = 0;
        glm::vec2 mouse{0}, win{-1}, grab{0};    // the pointer (pixels); the window's corner (in units of the HUD's scale; below zero: not placed yet)
        glm::vec2 winSize{0};
        bool dragging = false, overWin = false, lmbWas = false, pointer = true, cfgRead = false, pad = false;      // pad: a gamepad steers, not the mouse
        double mx = 0, my = 0; float padT = 0; int frame = 0;
        glm::vec3 aimAt{0}; bool aimOk = false;
        glm::vec2 slide{0};                      // how far the view was slid off the hero (meters east and north)
        glm::vec3 cutAt{0}, mark{0};             // the middle of what is looked through; where the hero aims while the mouse turns the view
        float steep = 0;                         // the flattest tilt at which nothing low stands between the view and the hero
        float clear = 60.f;                      // how far back the view can stand before it is inside a hill
        int tex[HERO_COUNT] = { -1, -1, -1, -1 }; bool texTried = false;
    } old;
    bool oldView() const { return old.on && !choosing && !flyMode && !overrideCam && !opt.benchmark; }      // the old-school view is what is played in
    bool oldPointer() const { return oldView() && !old.look; }      // the mouse is a pointer on the screen
    void oldTilt(float d);                   // the view tilts by so much (radians; below zero: steeper)
    void oldSlide(glm::vec2 px);             // the view slides over the land, as if the land were pulled by the mouse (pixels)
    void saveHudFile() const;
    bool oldWindowUp() const { return old.on && !choosing && !flyMode && !overrideCam && !packOpen && !sheetOpen && svc.keeper == 0; }
    void setView(int v);                     // 0 over the shoulder, 1 first person, 2 old-school
    int viewNow() const { return old.on ? 2 : (firstPerson ? 1 : 0); }
    void updateOldSchool(float dt);          // once a frame of play: the pointer, the window being dragged, what the hero aims at
    void oldSchoolCamera(float dt, glm::vec3& pos, glm::vec3& fwd);
    void drawStatusWindow(int fbW, int fbH, float s);
    bool fpView() const { return fpBlend > 0.5f && !old.on && !(partyOn && combat.on) && camp.lie <= 0 && player.alive && !flyMode && !overrideCam && !choosing; }
    CamPose camOverride, flyCam;
    double lastMx = 0, lastMy = 0; bool haveMouse = false;
    bool prevKeys[400] = {}; bool prevLmb = false, prevRmb = false;

    float time = 0, exposure = 1, fireCooldown = 0, sinceDamage = 10, messageT = 0;
    std::string message;
    int shadowMode = 1;            // 0 off, 1 sun shadow map, 2 map with traced edges, 3 fully traced
    int aoMode = 1;                // 0 off, 1 fast, 2 full
    bool showDebug = false, trollSlain = false;
    int debugMode = 0, kills = 0;
    glm::mat4 lastViewProj{1};
    uint32_t lightEditVersion = 0; float relightTimer = 0;
    uint32_t rng = 12345;
    float frand() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng & 0xFFFFFF) / 16777216.f; }
    float frand(float a, float b) { return a + (b - a) * frand(); }
};

// Models.cpp
void buildActorModels(Renderer& r, ActorDef* defs, ActorDef heroes[HERO_COUNT], int& arrowMesh, int& fireballMesh, int& boltMesh);

// CreatureModels.cpp: the shared weapons are made first, on the main thread; after that any thread may
// build a creature's meshes into a sink, and the main thread hands them to the renderer.
void buildCreatureWeapons(Renderer& r);
bool setHeldModel(Renderer& r, const char* file, float tall, float grip, float yaw, int side, const std::vector<int>& meshes);
void buildCreatureModel(int creatureId, ActorDef& d, MeshSink& sink);
void uploadCreatureModel(Renderer& r, ActorDef& d, MeshSink& sink);
