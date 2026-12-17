#pragma once
// Music and sound. The game names what happens (an action: a blow lands, a tree is chopped, a keeper is paid) and
// where the hero is (an area: a biome or an encounter area); which files are heard for each is a table the player
// edits in the game (F10, game/AudioEditor.cpp) and that is kept in assets/audio/audio.cfg.
//
// Files are dropped into assets/audio/music and assets/audio/sounds (wav, mp3, flac or ogg). Nothing here knows the
// game: an area or an action is a name in a table, and both tables can be added to (addArea, or a line in kActions).
#include <string>
#include <vector>
#include <glm/glm.hpp>

namespace audio {

// What can be heard. Every action is a row of the sound editor; kActions in Audio.cpp holds the name the settings
// file uses, the label and the note the editor shows. To add one: a line here and its line there, in the same order.
enum Action : int {
    // --- combat
    A_SWING = 0, A_HIT, A_MISS, A_BOW_SHOT, A_ARROW_HIT, A_ARROW_STICK, A_SHIELD_BLOCK, A_DODGE, A_HERO_HURT, A_HERO_DOWN,
    A_FOE_ATTACK, A_FOE_HURT, A_FOE_DIES, A_SPELL_CAST, A_SPELL_FAIL, A_SPELL_HIT, A_EXPLOSION, A_HEAL, A_FIGHT_START, A_FIGHT_WON, A_LEVEL_UP,
    // --- the town
    A_TOWN_ENTER, A_KEEPER_GREET, A_BUY, A_SELL, A_REFUSED, A_INN_REST, A_TEMPLE, A_SMITH, A_LESSON, A_CAROUSE,
    // --- the land
    A_CHOP_WOOD, A_CUT_GRASS, A_STONE_SPARK, A_BREAK_STONE, A_DIG_EARTH, A_TREE_FALL, A_DEBRIS_LAND, A_FIRE_CATCH, A_FIRE_LOOP,
    A_TORCH_LIT, A_TORCH_OUT, A_CAMPFIRE, A_FOOTSTEP, A_LANDING, A_SPLASH, A_PICKUP, A_PACK, A_FORAGE, A_TRAP, A_RAIN_LOOP, A_WIND_LOOP, A_THUNDER,
    A_COUNT
};
enum Group : int { G_COMBAT = 0, G_TOWN, G_LAND, G_COUNT };
struct ActionInfo { const char* id; const char* label; int group; bool loop; const char* note; };
const ActionInfo& actionInfo(int action);
const char* groupName(int group);

// Where music can differ. The built-in areas are the biomes and the kinds of encounter area the land has; more can be
// added at run time (a named site, a new biome) and show up in the editor and the settings file by their id.
enum AreaKind : int { AK_BIOME = 0, AK_SITE, AK_SITUATION, AK_KINDS };   // a biome, an encounter area, or something going on (a fight) that takes over from both
struct AreaInfo { std::string id, label; int kind; std::string note; };
enum Area : int { AR_PLAINS = 0, AR_FOREST, AR_MOUNTAINS, AR_SWAMP, AR_RIVER, AR_TOWN, AR_DUNGEON, AR_CASTLE, AR_TOWER, AR_CAVE, AR_MINE, AR_COMBAT, AR_BUILTIN };
int areaCount();
const AreaInfo& areaInfo(int area);
int areaIndex(const std::string& id);            // -1 if there is no such area
int addArea(const std::string& id, const std::string& label, int kind, const std::string& note = "");   // returns its index (the existing one if the id is known)

// What is assigned to one area or one action: the files (one of them is picked each time; music plays them in turn)
// and how loud.
struct Slot { std::vector<std::string> files; float volume = 1.f; };

bool init(const std::string& assetDir, bool enabled);   // enabled false: everything below does nothing, the editor still lists and saves
void shutdown();
bool running();                                   // a device (or the test recorder) is open
void update(float dt, glm::vec3 listener, glm::vec3 forward);

void play(int action, float gain = 1.f);                    // heard as loud wherever it happens (the hero's own doings, the screens)
void playAt(int action, glm::vec3 where, float gain = 1.f); // heard from its place in the land
void loop(int action, float gain);                          // a bed that plays for as long as it is asked for every frame (fire, rain); 0 lets it fade
void setArea(int area);                                     // where the hero is; the music follows after a moment

// --- for the editor
Slot& musicSlot(int area);
Slot& soundSlot(int action);
float& masterVolume(); float& musicVolume(); float& soundVolume();
const std::vector<std::string>& musicFiles();     // what lies in assets/audio/music, by name
const std::vector<std::string>& soundFiles();
std::string musicDir(); std::string soundDir();
void rescan();                                    // read the two folders again
bool save();                                      // write audio.cfg; false if it could not be written
void changed();                                   // the tables were edited: volumes and the music in play follow
void preview(bool music, const std::string& file, float volume);   // the editor lets one file be heard
void previewArea(int area);                       // ... or an area's music as the game would play it; -1: back to where the hero is
void stopPreview();
std::string nowPlaying();                         // the music file in play, or ""
int currentArea();
}
