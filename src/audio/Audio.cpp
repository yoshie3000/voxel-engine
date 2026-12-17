// Music and sound: see Audio.h. Playback is miniaudio's engine (CoreAudio on the Mac); the tables of what is heard
// for which action and which area are read from and written to assets/audio/audio.cfg.
#include "audio/Audio.h"
#include "miniaudio.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>

using namespace glm;

namespace audio {
namespace {
// id (the settings file), label, group, loop, note (when it is heard; at most 68 letters)
const ActionInfo kActions[A_COUNT] = {
    { "swing", "WEAPON SWUNG", G_COMBAT, false, "THE HERO'S SWORD, STAFF, DAGGER OR HAMMER BEGINS ITS STROKE." },
    { "hit", "BLOW LANDS", G_COMBAT, false, "THE HERO'S WEAPON OR ARROW WOUNDS A CREATURE." },
    { "miss", "BLOW MISSES", G_COMBAT, false, "THE HERO'S ATTACK ROLL FAILS AGAINST A CREATURE IN REACH." },
    { "bow_shot", "ARROW LOOSED", G_COMBAT, false, "A BOW IS SHOT, BY THE HERO OR BY A CREATURE." },
    { "arrow_hit", "ARROW OR BOLT STRIKES THE HERO", G_COMBAT, false, "A CREATURE'S ARROW, SPIT OR DARK BOLT REACHES THE HERO." },
    { "arrow_stick", "ARROW STICKS", G_COMBAT, false, "AN ARROW ENDS IN WOOD, EARTH OR STONE." },
    { "shield_block", "SHIELD STOPS A BLOW", G_COMBAT, false, "THE PRIEST'S RAISED SHIELD TAKES A BLOW FROM THE FRONT." },
    { "dodge", "DODGE ROLL", G_COMBAT, false, "THE HERO ROLLS OUT OF THE WAY." },
    { "hero_hurt", "HERO WOUNDED", G_COMBAT, false, "THE HERO LOSES HIT POINTS." },
    { "hero_down", "HERO FALLS", G_COMBAT, false, "THE HERO DROPS TO NO HIT POINTS." },
    { "foe_attack", "CREATURE ATTACKS", G_COMBAT, false, "A CREATURE BEGINS ITS BLOW." },
    { "foe_hurt", "CREATURE WOUNDED", G_COMBAT, false, "A CREATURE LOSES HIT POINTS, WHATEVER THE CAUSE." },
    { "foe_dies", "CREATURE DIES", G_COMBAT, false, "A CREATURE IS SLAIN." },
    { "spell_cast", "SPELL CAST", G_COMBAT, false, "A WIZARD'S OR PRIEST'S CASTING ROLL SUCCEEDS." },
    { "spell_fail", "SPELL FAILS", G_COMBAT, false, "A CASTING ROLL FAILS AND THE SPELL IS LOST FOR THE DAY." },
    { "spell_hit", "SPELL STRIKES", G_COMBAT, false, "A MAGIC MISSILE, ACID ARROW OR OTHER BOLT REACHES ITS MARK." },
    { "explosion", "EXPLOSION", G_COMBAT, false, "A FIREBALL BURSTS OR A FLASK OF OIL BREAKS AND BURNS." },
    { "heal", "HEALING", G_COMBAT, false, "A SPELL, A POTION OR FIRST AID GIVES HIT POINTS BACK." },
    { "fight_start", "FIGHT BEGINS", G_COMBAT, false, "PARTY MODE: THE CALL TO ARMS AS INITIATIVE IS ROLLED." },
    { "fight_won", "FIGHT ENDS", G_COMBAT, false, "PARTY MODE: THE FIGHT IN TURNS IS OVER." },
    { "level_up", "LEVEL GAINED", G_COMBAT, false, "THE HERO HAS THE EXPERIENCE FOR A NEW LEVEL." },

    { "town_enter", "ENTERING THE TOWN", G_TOWN, false, "THE HERO COMES IN THROUGH THE TOWN GATE." },
    { "keeper_greet", "KEEPER GREETS", G_TOWN, false, "A CLICK ON A KEEPER OPENS THEIR SERVICE SCREEN." },
    { "buy", "COINS PAID", G_TOWN, false, "SOMETHING IS BOUGHT AT THE MARKET, THE SMITHY OR A SERVICE." },
    { "sell", "COINS RECEIVED", G_TOWN, false, "SOMETHING IS SOLD OR TRADED IN." },
    { "refused", "CANNOT BE DONE", G_TOWN, false, "TOO LITTLE GOLD, NO ROOM IN THE PACK, OR NOTHING TO DO." },
    { "inn_rest", "A BED AT THE INN", G_TOWN, false, "THE HERO PAYS FOR A BED AND LIES DOWN." },
    { "temple", "TEMPLE BLESSING", G_TOWN, false, "THE PRIEST OF THE TEMPLE HEALS OR CLEANSES." },
    { "smith", "SMITH AT WORK", G_TOWN, false, "THE SMITH FORGES, FITS OR TAKES IN ARMS AND ARMOUR." },
    { "lesson", "LESSON", G_TOWN, false, "A LESSON AT THE FIGHTING SCHOOL IS TAKEN." },
    { "carouse", "CAROUSING", G_TOWN, false, "A NIGHT OF CAROUSING AT THE INN." },

    { "chop_wood", "CHOPPING WOOD", G_LAND, false, "A BLADE OR HAMMER BITES INTO A TRUNK, A BEAM OR A DOOR." },
    { "cut_grass", "CUTTING GRASS AND LEAVES", G_LAND, false, "A STROKE MOWS GRASS, REEDS OR FOLIAGE." },
    { "stone_spark", "BLADE ON STONE", G_LAND, false, "A BLADE MEETS ROCK OR MASONRY AND ONLY THROWS SPARKS." },
    { "break_stone", "BREAKING STONE", G_LAND, false, "THE HAMMER CHIPS A BITE OUT OF ROCK OR A WALL." },
    { "dig_earth", "DIGGING EARTH", G_LAND, false, "A STROKE SCRAPES OR DENTS SOIL." },
    { "tree_fall", "TREE COMES DOWN", G_LAND, false, "A TRUNK IS CUT THROUGH AND BEGINS TO FALL." },
    { "debris_land", "FALLEN PIECE LANDS", G_LAND, false, "A FALLING TREE, BEAM OR BOULDER HITS THE GROUND." },
    { "fire_catch", "FIRE CATCHES", G_LAND, false, "WOOD, GRASS OR OIL IS SET ALIGHT." },
    { "fire_loop", "FIRE BURNING", G_LAND, true, "A LOOP, LOUDER THE NEARER THE HERO IS TO FLAMES OR A CAMPFIRE." },
    { "torch_lit", "TORCH OR LANTERN LIT", G_LAND, false, "THE HERO LIGHTS A TORCH OR A LANTERN." },
    { "torch_out", "LIGHT PUT OUT", G_LAND, false, "THE LIGHT IS PUT OUT OR BURNS DOWN." },
    { "campfire", "CAMPFIRE BUILT", G_LAND, false, "THREE TORCHES ARE LAID AND LIT AS A CAMPFIRE." },
    { "footstep", "FOOTSTEP", G_LAND, false, "EACH STEP OF THE HERO ON THE GROUND." },
    { "landing", "LANDING", G_LAND, false, "THE HERO COMES DOWN FROM A JUMP OR A DROP." },
    { "splash", "WADING", G_LAND, false, "EACH STEP OF THE HERO IN WATER." },
    { "pickup", "TREASURE TAKEN", G_LAND, false, "COINS, GEMS OR GEAR ARE PICKED UP." },
    { "pack", "BACKPACK", G_LAND, false, "THE BACKPACK IS OPENED OR CLOSED." },
    { "forage", "FORAGING", G_LAND, false, "THE HERO SEARCHES THE LAND FOR FOOD." },
    { "trap", "TRAP SPRINGS", G_LAND, false, "A TRAP IN A DUNGEON, CAVE OR TOWER GOES OFF." },
    { "rain_loop", "RAIN", G_LAND, true, "A LOOP, AS LOUD AS THE RAIN IS HEAVY. QUIETER UNDER A ROOF." },
    { "wind_loop", "WIND", G_LAND, true, "A LOOP, AS LOUD AS THE WIND IS STRONG. QUIETER UNDERGROUND." },
    { "thunder", "THUNDER", G_LAND, false, "LIGHTNING STRIKES IN A STORM." },
};
const char* kGroups[G_COUNT] = { "COMBAT", "IN TOWN", "THE LAND" };

std::vector<AreaInfo>& areas() {
    static std::vector<AreaInfo> v = {
        { "plains", "PLAINS", AK_BIOME, "OPEN GRASSLAND AND MEADOWS." },
        { "forest", "FOREST", AK_BIOME, "WOODS AND THE DEEP FORESTS." },
        { "mountains", "MOUNTAINS", AK_BIOME, "THE RANGES, THEIR FLANKS AND THE PASSES." },
        { "swamp", "SWAMP", AK_BIOME, "MARSH AND FEN." },
        { "river", "RIVERS AND LAKES", AK_BIOME, "COUNTRY ALONG THE WATER." },
        { "town", "TOWN", AK_BIOME, "WITHIN THE WALLS OF THE TOWN." },
        { "dungeon", "DUNGEON", AK_SITE, "THE ROOMS UNDER THE ABBEY." },
        { "castle", "CASTLE", AK_SITE, "THE CASTLE'S YARD, WALLS AND KEEP." },
        { "tower", "TOWER", AK_SITE, "THE FLOORS AND CELLARS OF THE TOWERS." },
        { "cave", "CAVES", AK_SITE, "THE CAVE SYSTEM." },
        { "mine", "MINES", AK_SITE, "THE DWARVEN CITY AND ITS HALLS UNDER THE MOUNTAIN." },
        { "combat", "COMBAT", AK_SITUATION, "WHILE A FIGHT IS ON, WHEREVER IT IS. LEFT EMPTY, THE AREA'S MUSIC PLAYS ON." },
    };
    return v;
}

struct Voice { ma_sound s; bool used = false; float age = 0; };
struct Deck { ma_sound s; bool live = false; std::string file; float fadeLeft = -1; };
struct LoopBed { ma_sound s; bool live = false; std::string file; float gain = 0, want = 0; };

struct State {
    bool on = false, log = false;
    std::string dir;
    ma_engine engine; ma_sound_group musicGroup, soundGroup;
    Voice voices[32];
    std::map<std::string, std::unique_ptr<ma_sound>> pinned;     // keeps the decoded data of every assigned sound in memory
    Deck deck[2]; int front = 0, trackIndex = 0;
    LoopBed loops[A_COUNT];
    float lastPlayed[A_COUNT];
    double clock = 0;
    int area = -1, wantArea = -1, shownArea = -2; float areaT = 0;
    int previewAreaIx = -1;
    ma_sound previewSound; bool previewLive = false, previewMusic = false;
    // the tables
    float master = 1.f, music = 0.6f, sound = 1.f;
    std::map<std::string, Slot> musicSlots, soundSlots;
    std::vector<std::string> musicList, soundList;
    // the test recorder (VX_AUDIO_DUMP): what would be heard, written to a wav file as the game's clock runs
    bool dump = false; ma_encoder encoder; double dumpOwed = 0;
    uint32_t rng = 0x2545F491u;
    float frand() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng & 0xFFFFFF) / 16777216.f; }
};
State& st() { static State s; return s; }

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::vector<std::string> listDir(const std::string& dir) {
    std::vector<std::string> v;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        if (ext == ".wav" || ext == ".mp3" || ext == ".flac" || ext == ".ogg") v.push_back(it->path().filename().string());
    }
    std::sort(v.begin(), v.end());
    return v;
}
bool has(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

void load() {
    State& a = st();
    std::ifstream f(a.dir + "/audio.cfg");
    std::string line;
    while (std::getline(f, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> parts;
        std::stringstream ss(line); std::string part;
        while (std::getline(ss, part, '|')) parts.push_back(trim(part));
        std::stringstream head(parts[0]);
        std::string kind, id; float vol = 1.f;
        if (!(head >> kind >> id >> vol)) continue;
        vol = clamp(vol, 0.f, 2.f);
        if (kind == "volume") { if (id == "master") a.master = vol; else if (id == "music") a.music = vol; else if (id == "sound") a.sound = vol; continue; }
        if (kind != "music" && kind != "sound") continue;
        Slot& s = (kind == "music" ? a.musicSlots : a.soundSlots)[id];
        s.volume = vol; s.files.clear();
        for (size_t i = 1; i < parts.size(); ++i) if (!parts[i].empty()) s.files.push_back(parts[i]);
    }
}

const unsigned kSoundFlags = MA_SOUND_FLAG_DECODE | MA_SOUND_FLAG_ASYNC;

void pinSounds() {
    State& a = st();
    if (!a.on) return;
    for (auto& kv : a.soundSlots) for (auto& file : kv.second.files) {
        if (a.pinned.count(file) || !has(a.soundList, file)) continue;
        auto s = std::make_unique<ma_sound>();
        if (ma_sound_init_from_file(&a.engine, (soundDir() + "/" + file).c_str(), kSoundFlags, &a.soundGroup, nullptr, s.get()) == MA_SUCCESS) a.pinned[file] = std::move(s);
    }
}

void applyVolumes() {
    State& a = st();
    if (!a.on) return;
    ma_engine_set_volume(&a.engine, a.master);
    ma_sound_group_set_volume(&a.musicGroup, a.previewLive && a.previewMusic ? 0.f : a.music);
    ma_sound_group_set_volume(&a.soundGroup, a.sound);
}

void dropDeck(Deck& d) { if (d.live) { ma_sound_uninit(&d.s); d.live = false; } d.file.clear(); d.fadeLeft = -1; }

// The area's music: stay with the file in play if the area has it, else fade to the area's next one (or to silence).
void steerMusic(float dt) {
    State& a = st();
    const int area = a.previewAreaIx >= 0 ? a.previewAreaIx : a.area;
    static const Slot none;
    const Slot& slot = area >= 0 && area < areaCount() ? a.musicSlots[areaInfo(area).id] : none;
    std::vector<std::string> files;
    for (auto& f : slot.files) if (has(a.musicList, f)) files.push_back(f);
    Deck& cur = a.deck[a.front];
    Deck& old = a.deck[1 - a.front];
    if (old.live && old.fadeLeft >= 0 && (old.fadeLeft -= dt) <= 0) dropDeck(old);
    const bool ended = cur.live && ma_sound_at_end(&cur.s);
    if (cur.live && !ended && has(files, cur.file)) { ma_sound_set_volume(&cur.s, slot.volume); return; }
    if (!cur.live && files.empty()) return;
    // a change: the file in play fades away, the next one comes in
    std::string next;
    if (!files.empty()) {
        if (ended && has(files, cur.file)) a.trackIndex = (int)(std::find(files.begin(), files.end(), cur.file) - files.begin()) + 1;
        else a.trackIndex = (int)(a.frand() * files.size());
        next = files[(size_t)a.trackIndex % files.size()];
    }
    if (cur.live) {
        dropDeck(old);
        if (ended) dropDeck(cur);
        else { ma_sound_set_fade_in_milliseconds(&cur.s, -1, 0, 1800); cur.fadeLeft = 1.9f; a.front = 1 - a.front; }
    }
    Deck& in = a.deck[a.front];
    dropDeck(in);
    if (next.empty()) { if (a.log) printf("[audio] music: silence (%s)\n", area >= 0 ? areaInfo(area).id.c_str() : "nowhere"); return; }
    if (ma_sound_init_from_file(&a.engine, (musicDir() + "/" + next).c_str(), MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION, &a.musicGroup, nullptr, &in.s) != MA_SUCCESS) {
        fprintf(stderr, "[audio] could not open music file %s\n", next.c_str());
        // not asked for again every frame: it stays out of the list until the folder is read again
        a.musicList.erase(std::remove(a.musicList.begin(), a.musicList.end(), next), a.musicList.end());
        return;
    }
    in.live = true; in.file = next; in.fadeLeft = -1;
    ma_sound_set_looping(&in.s, files.size() == 1 ? MA_TRUE : MA_FALSE);
    ma_sound_set_volume(&in.s, slot.volume);
    ma_sound_set_fade_in_milliseconds(&in.s, 0, 1, ended ? 300 : 1800);
    ma_sound_start(&in.s);
    if (a.log) printf("[audio] music: %s -> %s\n", areaInfo(area).id.c_str(), next.c_str());
}

Voice* freeVoice() {
    State& a = st();
    Voice* oldest = &a.voices[0];
    for (Voice& v : a.voices) {
        if (v.used && (ma_sound_at_end(&v.s) || v.age > 30.f)) { ma_sound_uninit(&v.s); v.used = false; }
        if (!v.used) return &v;
        if (v.age > oldest->age) oldest = &v;
    }
    ma_sound_uninit(&oldest->s); oldest->used = false;
    return oldest;
}

void start(int action, bool placed, vec3 where, float gain) {
    State& a = st();
    if (action < 0 || action >= A_COUNT || gain <= 0) return;
    const ActionInfo& info = kActions[action];
    if (info.loop) return;
    // The same thing twice in a blink is one sound; a pile of fallen pieces settling is not a drum roll, and one tree falls once.
    const double gap = action == A_TREE_FALL ? 2.5 : action == A_DEBRIS_LAND ? 0.22 : action == A_FOE_HURT || action == A_HERO_HURT ? 0.12 : 0.05;
    if (a.clock - a.lastPlayed[action] < gap) return;
    a.lastPlayed[action] = (float)a.clock;
    auto it = a.soundSlots.find(info.id);
    std::vector<const std::string*> files;
    if (it != a.soundSlots.end()) for (auto& f : it->second.files) if (has(a.soundList, f)) files.push_back(&f);
    if (files.empty()) { if (a.log) printf("[audio] sound %s: nothing assigned\n", info.id); return; }
    const std::string& file = *files[(size_t)(a.frand() * files.size()) % files.size()];
    if (a.log) { if (placed) printf("[audio] sound %s -> %s at (%.1f %.1f %.1f)\n", info.id, file.c_str(), where.x, where.y, where.z); else printf("[audio] sound %s -> %s\n", info.id, file.c_str()); }
    if (!a.on) return;
    Voice* v = freeVoice();
    if (ma_sound_init_from_file(&a.engine, (soundDir() + "/" + file).c_str(), kSoundFlags | (placed ? 0 : MA_SOUND_FLAG_NO_SPATIALIZATION), &a.soundGroup, nullptr, &v->s) != MA_SUCCESS) return;
    v->used = true; v->age = 0;
    ma_sound_set_volume(&v->s, it->second.volume * gain);
    ma_sound_set_pitch(&v->s, 0.94f + 0.12f * a.frand());      // never twice quite the same
    if (placed) {
        ma_sound_set_position(&v->s, where.x, where.y, where.z);
        ma_sound_set_min_distance(&v->s, 4.f); ma_sound_set_max_distance(&v->s, 90.f); ma_sound_set_rolloff(&v->s, 1.f);
        ma_sound_set_doppler_factor(&v->s, 0.f);
    }
    ma_sound_start(&v->s);
}

void steerLoops(float dt) {
    State& a = st();
    for (int i = 0; i < A_COUNT; ++i) {
        if (!kActions[i].loop) continue;
        LoopBed& b = a.loops[i];
        const float want = b.want; b.want = 0;      // asked for afresh every frame
        b.gain += clamp(want - b.gain, -dt / 1.2f, dt / 0.6f);
        const Slot& slot = a.soundSlots[kActions[i].id];
        std::string file;
        for (auto& f : slot.files) if (has(a.soundList, f)) { file = f; break; }
        if (b.live && (b.gain <= 0.001f || file != b.file)) { ma_sound_uninit(&b.s); b.live = false; if (a.log) printf("[audio] loop %s stops\n", kActions[i].id); }
        if (!b.live && b.gain > 0.001f && want > 0 && !file.empty()) {
            if (ma_sound_init_from_file(&a.engine, (soundDir() + "/" + file).c_str(), kSoundFlags | MA_SOUND_FLAG_NO_SPATIALIZATION, &a.soundGroup, nullptr, &b.s) == MA_SUCCESS) {
                b.live = true; b.file = file;
                ma_sound_set_looping(&b.s, MA_TRUE); ma_sound_start(&b.s);
                if (a.log) printf("[audio] loop %s -> %s\n", kActions[i].id, file.c_str());
            }
        }
        if (b.live) ma_sound_set_volume(&b.s, b.gain * slot.volume);
    }
}
}   // namespace

const ActionInfo& actionInfo(int action) { return kActions[clamp(action, 0, A_COUNT - 1)]; }
const char* groupName(int group) { return kGroups[clamp(group, 0, G_COUNT - 1)]; }
int areaCount() { return (int)areas().size(); }
const AreaInfo& areaInfo(int area) { return areas()[(size_t)clamp(area, 0, areaCount() - 1)]; }
int areaIndex(const std::string& id) { for (int i = 0; i < areaCount(); ++i) if (areas()[(size_t)i].id == id) return i; return -1; }
int addArea(const std::string& id, const std::string& label, int kind, const std::string& note) {
    int i = areaIndex(id);
    if (i >= 0) return i;
    areas().push_back({ id, label, kind, note });
    return areaCount() - 1;
}

std::string musicDir() { return st().dir + "/music"; }
std::string soundDir() { return st().dir + "/sounds"; }
const std::vector<std::string>& musicFiles() { return st().musicList; }
const std::vector<std::string>& soundFiles() { return st().soundList; }
Slot& musicSlot(int area) { return st().musicSlots[areaInfo(area).id]; }
Slot& soundSlot(int action) { return st().soundSlots[actionInfo(action).id]; }
float& masterVolume() { return st().master; }
float& musicVolume() { return st().music; }
float& soundVolume() { return st().sound; }
bool running() { return st().on; }
int currentArea() { return st().area; }
std::string nowPlaying() { State& a = st(); return a.on && a.deck[a.front].live ? a.deck[a.front].file : std::string(); }

void rescan() {
    State& a = st();
    if (a.dir.empty()) return;
    a.musicList = listDir(musicDir()); a.soundList = listDir(soundDir());
    pinSounds();
}

bool init(const std::string& assetDir, bool enabled) {
    State& a = st();
    for (float& t : a.lastPlayed) t = -1.f;
    a.log = getenv("VX_AUDIO") != nullptr;
    if (assetDir.empty()) { if (enabled) fprintf(stderr, "[audio] no assets folder: no music or sound\n"); return false; }
    std::error_code ec;
    const std::filesystem::path full = std::filesystem::absolute(assetDir, ec);      // the editor shows the folder: in full, so it can be found
    a.dir = (ec ? std::filesystem::path(assetDir) : full.lexically_normal()).string();
    while (a.dir.size() > 1 && (a.dir.back() == '/' || a.dir.back() == '\\')) a.dir.pop_back();
    a.dir += "/audio";
    std::filesystem::create_directories(musicDir(), ec); std::filesystem::create_directories(soundDir(), ec);
    load();
    a.musicList = listDir(musicDir()); a.soundList = listDir(soundDir());
    if (!enabled) return false;
    ma_engine_config cfg = ma_engine_config_init();
    const char* dump = getenv("VX_AUDIO_DUMP");
    if (dump) { cfg.noDevice = MA_TRUE; cfg.channels = 2; cfg.sampleRate = 48000; }
    if (ma_engine_init(&cfg, &a.engine) != MA_SUCCESS) { fprintf(stderr, "[audio] no sound device could be opened: the game is silent\n"); return false; }
    if (dump) {
        ma_encoder_config ec2 = ma_encoder_config_init(ma_encoding_format_wav, ma_format_s16, 2, 48000);
        if (ma_encoder_init_file(dump, &ec2, &a.encoder) == MA_SUCCESS) a.dump = true;
        else fprintf(stderr, "[audio] could not write %s\n", dump);
    }
    ma_sound_group_init(&a.engine, 0, nullptr, &a.musicGroup);
    ma_sound_group_init(&a.engine, 0, nullptr, &a.soundGroup);
    a.on = true;
    applyVolumes();
    pinSounds();
    int nm = 0, ns = 0;
    for (auto& kv : a.musicSlots) nm += !kv.second.files.empty();
    for (auto& kv : a.soundSlots) ns += !kv.second.files.empty();
    printf("[audio] %s; %zu music files, %zu sound files; music set for %d areas, sounds for %d actions\n",
           dump ? "recording to a file" : "device open", a.musicList.size(), a.soundList.size(), nm, ns);
    return true;
}

void shutdown() {
    State& a = st();
    if (!a.on) return;
    a.on = false;
    if (a.dump) { ma_encoder_uninit(&a.encoder); a.dump = false; }
    ma_engine_uninit(&a.engine);       // takes every sound with it
}

void update(float dt, vec3 listener, vec3 forward) {
    State& a = st();
    a.clock += dt;
    // The hero's area has to hold for a moment before the music turns: a walk along a border changes nothing.
    if (a.wantArea != a.area) { if ((a.areaT += dt) > 1.5f || a.area < 0) { a.area = a.wantArea; a.areaT = 0; } } else a.areaT = 0;
    if (a.log && a.area != a.shownArea) { a.shownArea = a.area; printf("[audio] area: %s\n", a.area >= 0 ? areaInfo(a.area).id.c_str() : "none"); }
    if (!a.on) return;
    for (Voice& v : a.voices) if (v.used) v.age += dt;
    ma_engine_listener_set_position(&a.engine, 0, listener.x, listener.y, listener.z);
    if (dot(forward, forward) > 1e-6f) ma_engine_listener_set_direction(&a.engine, 0, forward.x, forward.y, forward.z);
    ma_engine_listener_set_world_up(&a.engine, 0, 0, 1, 0);
    if (a.previewLive && ma_sound_at_end(&a.previewSound)) stopPreview();
    steerMusic(dt);
    steerLoops(dt);
    if (a.dump) {
        a.dumpOwed += (double)dt * 48000.0;
        static std::vector<float> mix; static std::vector<int16_t> pcm;
        while (a.dumpOwed >= 1.0) {
            ma_uint64 n = (ma_uint64)std::min(a.dumpOwed, 4800.0), got = 0;
            mix.resize((size_t)n * 2); pcm.resize((size_t)n * 2);
            ma_engine_read_pcm_frames(&a.engine, mix.data(), n, &got);
            for (size_t i = 0; i < (size_t)got * 2; ++i) pcm[i] = (int16_t)(clamp(mix[i], -1.f, 1.f) * 32767.f);
            ma_encoder_write_pcm_frames(&a.encoder, pcm.data(), got, nullptr);
            a.dumpOwed -= (double)n;
        }
    }
}

void play(int action, float gain) { start(action, false, vec3(0), gain); }
void playAt(int action, vec3 where, float gain) { start(action, true, where, gain); }
void loop(int action, float gain) { if (action >= 0 && action < A_COUNT && kActions[action].loop) st().loops[action].want = std::max(st().loops[action].want, clamp(gain, 0.f, 1.5f)); }
void setArea(int area) { st().wantArea = area; }

void changed() { applyVolumes(); pinSounds(); }

bool save() {
    State& a = st();
    if (a.dir.empty()) return false;
    FILE* f = fopen((a.dir + "/audio.cfg").c_str(), "w");
    if (!f) return false;
    fprintf(f, "# What is heard where and when. Written by the game's music and sound editor (F10); it can be edited by hand too.\n"
               "# music AREA VOLUME | file | file ...     files in assets/audio/music, played in turn\n"
               "# sound ACTION VOLUME | file | file ...   files in assets/audio/sounds, one picked each time\n");
    fprintf(f, "volume master %.2f\nvolume music %.2f\nvolume sound %.2f\n", a.master, a.music, a.sound);
    auto put = [&](const char* kind, const std::string& id, const Slot& s) {
        if (s.files.empty() && std::fabs(s.volume - 1.f) < 0.005f) return;
        fprintf(f, "%s %s %.2f", kind, id.c_str(), s.volume);
        for (auto& file : s.files) fprintf(f, " | %s", file.c_str());
        fputc('\n', f);
    };
    // the known areas and actions in the editor's order, then whatever else the file held (an area some other build knows)
    for (int i = 0; i < areaCount(); ++i) { auto it = a.musicSlots.find(areaInfo(i).id); if (it != a.musicSlots.end()) put("music", it->first, it->second); }
    for (auto& kv : a.musicSlots) if (areaIndex(kv.first) < 0) put("music", kv.first, kv.second);
    for (int i = 0; i < A_COUNT; ++i) { auto it = a.soundSlots.find(kActions[i].id); if (it != a.soundSlots.end()) put("sound", it->first, it->second); }
    for (auto& kv : a.soundSlots) { bool known = false; for (auto& k : kActions) known |= kv.first == k.id; if (!known) put("sound", kv.first, kv.second); }
    return fclose(f) == 0;
}

void stopPreview() {
    State& a = st();
    if (a.previewLive) { ma_sound_uninit(&a.previewSound); a.previewLive = false; }
    a.previewAreaIx = -1;
    applyVolumes();
}

void preview(bool music, const std::string& file, float volume) {
    State& a = st();
    stopPreview();
    if (a.log) printf("[audio] preview %s %s\n", music ? "music" : "sound", file.c_str());
    if (!a.on) return;
    const std::string path = (music ? musicDir() : soundDir()) + "/" + file;
    if (ma_sound_init_from_file(&a.engine, path.c_str(), (music ? MA_SOUND_FLAG_STREAM : MA_SOUND_FLAG_DECODE) | MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, nullptr, &a.previewSound) != MA_SUCCESS) return;
    a.previewLive = true; a.previewMusic = music;
    ma_sound_set_volume(&a.previewSound, volume * (music ? a.music : a.sound));
    ma_sound_start(&a.previewSound);
    applyVolumes();
}

void previewArea(int area) {
    State& a = st();
    if (a.previewLive) { ma_sound_uninit(&a.previewSound); a.previewLive = false; }
    a.previewAreaIx = area;
    applyVolumes();
}
}   // namespace audio
