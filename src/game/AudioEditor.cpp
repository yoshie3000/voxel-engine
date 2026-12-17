// Music and sound in the game: where the hero is decides the music, what the hero's feet, the fires and the weather
// do is heard (audioFrame), and the editor (a page of the menu, Tab or F10) in which music is set biome by biome and encounter area by encounter
// area, and a sound for every action. The tables and the playing are in audio/Audio.h; the editor keeps them in
// assets/audio/audio.cfg. The game stands still while the editor is open.
#include "audio/Audio.h"
#include "game/Game.h"
#include "render/Renderer.h"
#include "world/Materials.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

using namespace glm;

// ---------------------------------------------------------------------------
// The area whose music is wanted where the hero stands: the town, an encounter area, or else the biome of the hex.
int Game::musicArea() const {
    const vec3 at = overrideCam || flyMode ? camPos : player.pos;
    if (snd.fightT > 0 && !audio::musicSlot(audio::AR_COMBAT).files.empty()) return audio::AR_COMBAT;      // a fight takes over, if it has music of its own
    if (inTown(at, 0.f)) return audio::AR_TOWN;
    int site = -1;
    if (siteNow >= 0 && siteNow < (int)info->sites.size()) site = info->sites[(size_t)siteNow].kind;      // inside a rolled site
    else if ((heroTier >> 3) > 0) site = heroTier & 7;                                                    // near a place of the castle, the city, a level underground
    if (site < 0 && areaNow >= 0 && areaNow < (int)info->areas.size())                                     // inside a named area (castle, mines)
        switch (info->areas[(size_t)areaNow].kind) {
        case ::AR_DUNGEON: return audio::AR_DUNGEON;
        case ::AR_CASTLE: return audio::AR_CASTLE;
        case ::AR_TOWER: return audio::AR_TOWER;
        case ::AR_CAVES: return audio::AR_CAVE;
        case ::AR_MINES: return audio::AR_MINE;
        default: break;
        }
    switch (site) {
    case ES_DUNGEON: return audio::AR_DUNGEON;
    case ES_CAVE: return audio::AR_CAVE;
    case ES_TOWER: return audio::AR_TOWER;
    case ES_CITY: return audio::AR_MINE;
    case ES_CASTLE: return audio::AR_CASTLE;
    default: break;
    }
    const int hx = info->hexAt(at.x, at.z);
    const int hex = hx < 0 ? -1 : (info->hexes[(size_t)hx] & 15);
    if (hex == HT_RIVER) return audio::AR_RIVER;          // the biome grid has no river of its own
    switch (biomeAt(at)) {                                // the same grid that shows the biome's name on entering
    case BI_FOREST: return audio::AR_FOREST;
    case BI_SWAMP: return audio::AR_SWAMP;
    case BI_MOUNTAIN: return audio::AR_MOUNTAINS;
    case BI_PLAINS: return audio::AR_PLAINS;
    default: break;                                       // open water or a land without the grid: fall back on the hex
    }
    switch (hex) {
    case HT_FOREST: return audio::AR_FOREST;
    case HT_SWAMP: return audio::AR_SWAMP;
    case HT_RIVER: return audio::AR_RIVER;
    case HT_MOUNTAIN: return audio::AR_MOUNTAINS;
    default: return audio::AR_PLAINS;
    }
}

// Once a frame, after the game's step (and also while a screen holds the game still).
void Game::audioFrame(float dt) {
    // A fight is on while a fight in turns is, or while a creature that has noticed the hero is near. Its music holds
    // a few seconds past the last of them, so a foe losing sight of the hero for a moment changes nothing.
    bool fight = combat.on;
    if (!fight && player.alive && !choosing && !overrideCam && !flyMode && !heroSafe)
        for (auto& e : enemies) if (e.alive && !e.removed && e.aware && !e.friendly && !foeCalm(e) && distance(e.pos, player.pos) < 32.f) { fight = true; break; }
    snd.fightT = fight ? 5.f : std::max(0.f, snd.fightT - dt);
    audio::setArea(musicArea());
    const vec3 ear = camPos;
    // the beds: fire near the hero, rain and wind by the weather and by how much sky is overhead
    float flames = 0, strength = 0; vec3 fp;
    if (fire.burning() && fire.lightNear(player.pos + vec3(0, 1.f, 0), fp, strength)) flames = clamp(strength, 0.f, 1.f) * clamp(1.f - distance(fp, ear) / 16.f, 0.f, 1.f);
    if (campfire.left > 0) flames = std::max(flames, 0.7f * clamp(1.f - distance(campfire.pos, ear) / 12.f, 0.f, 1.f));
    audio::loop(audio::A_FIRE_LOOP, flames);
    const float open = smoothstep(0.f, 0.4f, light->sample(lightProbe()).a);
    audio::loop(audio::A_RAIN_LOOP, wx.s.rain * mix(0.25f, 1.f, open));
    audio::loop(audio::A_WIND_LOOP, clamp((wx.s.gust - 0.3f) / 0.6f, 0.f, 1.f) * mix(0.12f, 1.f, open));
    if (snd.strikes < 0) snd.strikes = wx.strikes;
    if (wx.strikes != snd.strikes) { snd.strikes = wx.strikes; audio::play(audio::A_THUNDER, mix(0.35f, 1.f, open)); }
    // the hero's feet
    const Actor& p = player;
    const bool walking = p.alive && !choosing && !flyMode && !overrideCam && p.rollT < 0 && camp.lie <= 0;
    const int step = (int)std::floor(p.walkPhase / 3.14159265f);
    if (walking && p.onGround && step != snd.step && snd.stepKnown && p.moveAmount > 0.25f) {
        const ivec3 v = ivec3(floor((p.pos + vec3(0, 0.12f, 0)) * VOXELS_PER_METER));
        audio::playAt(matWater(world->get(v.x, v.y, v.z)) ? audio::A_SPLASH : audio::A_FOOTSTEP, p.pos, clamp(0.45f + 0.4f * p.moveAmount, 0.5f, 1.f));
    }
    snd.step = step; snd.stepKnown = walking;
    if (walking && !p.onGround) snd.airT += dt;
    else { if (walking && snd.airT > 0.32f) audio::playAt(audio::A_LANDING, p.pos, clamp(0.5f + snd.airT, 0.6f, 1.3f)); snd.airT = 0; }
    audio::update(dt, ear, camFwd);
}

// ---------------------------------------------------------------------------
// The editor.
namespace {
enum { ROW_HEAD = 0, ROW_VOLUME, ROW_ITEM };
struct EdRow { int kind, index; std::string label; };      // index: a volume (0 master, 1 music, 2 sound), an area or an action
const int kVisible = 20;

std::vector<EdRow> rowsOf(int tab) {
    std::vector<EdRow> v;
    v.push_back({ ROW_VOLUME, 0, "EVERYTHING" });
    if (tab == 0) {
        v.push_back({ ROW_VOLUME, 1, "ALL MUSIC" });
        static const char* heads[audio::AK_KINDS] = { "BIOMES", "ENCOUNTER AREAS", "WHATEVER THE AREA" };
        for (int kind = 0; kind < audio::AK_KINDS; ++kind) {
            v.push_back({ ROW_HEAD, 0, heads[kind] });
            for (int i = 0; i < audio::areaCount(); ++i) if (audio::areaInfo(i).kind == kind) v.push_back({ ROW_ITEM, i, audio::areaInfo(i).label });
        }
    } else {
        v.push_back({ ROW_VOLUME, 2, "ALL SOUNDS" });
        for (int g = 0; g < audio::G_COUNT; ++g) {
            v.push_back({ ROW_HEAD, 0, audio::groupName(g) });
            for (int i = 0; i < audio::A_COUNT; ++i) if (audio::actionInfo(i).group == g) v.push_back({ ROW_ITEM, i, audio::actionInfo(i).label });
        }
    }
    return v;
}
float& volumeOf(int which) { return which == 0 ? audio::masterVolume() : which == 1 ? audio::musicVolume() : audio::soundVolume(); }
audio::Slot& slotOf(int tab, const EdRow& r) { return tab == 0 ? audio::musicSlot(r.index) : audio::soundSlot(r.index); }
// The files on offer for a row: what lies in the folder, then whatever is assigned but no longer there.
std::vector<std::string> filesOf(int tab, const audio::Slot* slot) {
    std::vector<std::string> v = tab == 0 ? audio::musicFiles() : audio::soundFiles();
    const size_t there = v.size();
    if (slot) for (auto& f : slot->files) if (std::find(v.begin(), v.begin() + (long)there, f) == v.begin() + (long)there) v.push_back(f);
    return v;
}
std::string fit(const std::string& s, size_t n) { return s.size() <= n ? s : n > 2 ? s.substr(0, n - 2) + ".." : s.substr(0, n); }
std::string fitTail(const std::string& s, size_t n) { return s.size() <= n ? s : ".." + s.substr(s.size() - (n - 2)); }
}

// One step of the editor: o open or close, t the other tab, u d up and down, r l right and left, e enter, s space
// (hear it), + - louder and quieter, x clear, n read the folders again, q back or close.
void Game::audioEditorKey(char k) {
    AudioEd& e = aed;
    auto note = [&](const std::string& t) { e.note = t; e.noteT = 4.f; };
    auto store = [&]() { audio::changed(); if (!audio::save()) note("COULD NOT WRITE " + fitTail(audio::musicDir(), 40) + "/../AUDIO.CFG"); };
    if (k == 'o') {
        audioOpen = !audioOpen;
        if (audioOpen) { if (packOpen) setPack(false); gfxOpen = false; audio::rescan(); e.right = false; }
        else audio::stopPreview();
        e.hearing = false;
        return;
    }
    if (!audioOpen) return;
    std::vector<EdRow> rows = rowsOf(e.tab);
    int& row = e.row[e.tab];
    row = clamp(row, 0, (int)rows.size() - 1);
    const EdRow cur = rows[(size_t)row];
    audio::Slot* slot = cur.kind == ROW_ITEM ? &slotOf(e.tab, cur) : nullptr;
    const std::vector<std::string> files = filesOf(e.tab, slot);
    e.file = clamp(e.file, 0, std::max(0, (int)files.size() - 1));
    auto enter = [&]() {       // into the file list, at the first file the row already holds
        e.right = true; e.file = 0;
        for (size_t i = 0; i < files.size(); ++i) if (std::find(slot->files.begin(), slot->files.end(), files[i]) != slot->files.end()) { e.file = (int)i; break; }
    };
    auto louder = [&](float d) {
        float& v = slot ? slot->volume : volumeOf(cur.index);
        v = clamp(std::round((v + d) * 20.f) / 20.f, 0.f, 2.f);
        store();
    };
    switch (k) {
    case 'q':
        if (e.right) e.right = false;
        else { audioOpen = false; audio::stopPreview(); e.hearing = false; }
        break;
    case 't': e.tab = 1 - e.tab; e.right = false; e.file = 0; audio::stopPreview(); e.hearing = false; break;
    case 'u': case 'd': {
        const int dir = k == 'u' ? -1 : 1;
        if (e.right) { if (!files.empty()) e.file = (e.file + dir + (int)files.size()) % (int)files.size(); }
        else { do row = (row + dir + (int)rows.size()) % (int)rows.size(); while (rows[(size_t)row].kind == ROW_HEAD); e.file = 0; }
        break; }
    case 'r':
        if (!slot) louder(0.05f);
        else if (!e.right) { if (files.empty()) note(e.tab == 0 ? "NO MUSIC FILES YET: SEE THE FOLDER NAMED BELOW" : "NO SOUND FILES YET: SEE THE FOLDER NAMED BELOW"); else enter(); }
        break;
    case 'l':
        if (!slot) louder(-0.05f);
        else e.right = false;
        break;
    case 'e':
        if (!slot) break;
        if (!e.right) { if (files.empty()) note("NO FILES YET: SEE THE FOLDER NAMED BELOW"); else enter(); break; }
        if (!files.empty()) {
            const std::string& f = files[(size_t)e.file];
            auto it = std::find(slot->files.begin(), slot->files.end(), f);
            if (it != slot->files.end()) slot->files.erase(it); else slot->files.push_back(f);
            store();
        }
        break;
    case 's':
        if (e.hearing) { audio::stopPreview(); e.hearing = false; break; }
        if (e.right && !files.empty()) { audio::preview(e.tab == 0, files[(size_t)e.file], slot ? slot->volume : 1.f); e.hearing = e.tab == 0; }
        else if (slot && e.tab == 0) { if (slot->files.empty()) note("NO MUSIC SET FOR THIS AREA"); else { audio::previewArea(cur.index); e.hearing = true; } }
        else if (slot) { if (slot->files.empty()) note("NO SOUND SET FOR THIS ACTION"); else audio::preview(false, slot->files[(size_t)(frand() * slot->files.size()) % slot->files.size()], slot->volume); }
        if (!audio::running() && (slot || e.right)) note("NO SOUND DEVICE IS OPEN: NOTHING CAN BE HEARD");
        break;
    case '+': louder(0.05f); break;
    case '-': louder(-0.05f); break;
    case 'x': if (slot && !slot->files.empty()) { slot->files.clear(); store(); note("CLEARED"); } break;
    case 'n': audio::rescan(); note("FOLDERS READ AGAIN"); break;
    default: break;
    }
}

// The bar of a volume row set by the mouse.
void Game::audioRowVolume(float v) {
    std::vector<EdRow> rows = rowsOf(aed.tab);
    const int row = clamp(aed.row[aed.tab], 0, (int)rows.size() - 1);
    if (rows[(size_t)row].kind != ROW_VOLUME) return;
    volumeOf(rows[(size_t)row].index) = clamp(std::round(v * 20.f) / 20.f, 0.f, 2.f);
    audio::changed(); audio::save();
}

// The keys of the music and sound page of the menu (Menu.cpp opens and closes it).
bool Game::updateAudioEditor(float dt) {
    AudioEd& e = aed;
    e.noteT -= dt;
    if (const char* script = getenv("VX_AUDIO_EDITOR")) {      // test hook: the keys above, one every few frames
        static int frame = 0; static size_t at = 0;
        if (++frame >= 12 && frame % 4 == 0 && script[at]) {
            const char c = script[at++];
            if (c != 'o') audioEditorKey(c);
            else if (menu.open) { menu.title = false; closeMenu(); }
            else openMenu(PG_SOUND);
        }
    }
    if (!audioOpen) return false;
    struct Key { int key; char cmd; };
    static const Key keys[] = {
        { GLFW_KEY_ESCAPE, 'q' }, { GLFW_KEY_T, 't' }, { GLFW_KEY_UP, 'u' }, { GLFW_KEY_W, 'u' }, { GLFW_KEY_DOWN, 'd' }, { GLFW_KEY_S, 'd' },
        { GLFW_KEY_LEFT, 'l' }, { GLFW_KEY_A, 'l' }, { GLFW_KEY_RIGHT, 'r' }, { GLFW_KEY_D, 'r' }, { GLFW_KEY_ENTER, 'e' }, { GLFW_KEY_KP_ENTER, 'e' },
        { GLFW_KEY_SPACE, 's' }, { GLFW_KEY_EQUAL, '+' }, { GLFW_KEY_KP_ADD, '+' }, { GLFW_KEY_MINUS, '-' }, { GLFW_KEY_KP_SUBTRACT, '-' },
        { GLFW_KEY_BACKSPACE, 'x' }, { GLFW_KEY_DELETE, 'x' }, { GLFW_KEY_R, 'n' } };
    // held arrows walk the lists
    const bool up = keyDown(GLFW_KEY_UP), down = keyDown(GLFW_KEY_DOWN);
    e.holdT = up != down ? e.holdT + dt : 0.f;
    for (const Key& k : keys) if (keyPressed(k.key)) audioEditorKey(k.cmd);
    if (e.holdT > 0.4f) { e.holdT -= 0.07f; audioEditorKey(up ? 'u' : 'd'); }
    return true;
}

void Game::drawAudioEditor(int fbW, int fbH) {
    if (!audioOpen) return;
    (void)fbW; (void)fbH;
    AudioEd& e = aed;
    const float s = menu.s;                    // a page of the menu (Menu.cpp), which has set the scale and the place
    const float lh = 12 * s, pw = 700 * s, ph = 338 * s, leftW = 410 * s;
    const float x0 = menu.x0, y0 = menu.top;
    const vec4 gold(1, 0.85f, 0.4f, 1), plain(0.8f, 0.82f, 0.85f, 1), dim(0.55f, 0.57f, 0.6f, 1), white(1), green(0.55f, 0.9f, 0.55f, 1), red(0.9f, 0.5f, 0.45f, 1);
    r->hudRect(x0, y0, pw, ph, vec4(0.05f, 0.06f, 0.08f, 0.94f));
    r->hudText(x0 + 12 * s, y0 + 9 * s, s * 2, "MUSIC AND SOUND", gold);
    // the two tabs
    const char* tabs[2] = { "MUSIC BY AREA", "SOUNDS BY ACTION" };
    float tx = x0 + 220 * s;
    for (int t = 0; t < 2; ++t) {
        const float w = Renderer::textWidth(tabs[t], s * 1.5f) + 16 * s;
        r->hudRect(tx, y0 + 8 * s, w, 16 * s, t == e.tab ? vec4(0.85f, 0.7f, 0.35f, 0.3f) : vec4(1, 1, 1, 0.05f));
        r->hudText(tx + 8 * s, y0 + 11 * s, s * 1.5f, tabs[t], t == e.tab ? white : dim);
        hit(tx, y0 + 8 * s, w, 16 * s, 6 /* HIT_AUD_TAB in Menu.cpp */, t);
        tx += w + 6 * s;
    }
    r->hudText(tx + 6 * s, y0 + 13 * s, s, "T SWITCHES", dim);

    const std::vector<EdRow> rows = rowsOf(e.tab);
    const int row = clamp(e.row[e.tab], 0, (int)rows.size() - 1);
    const EdRow& cur = rows[(size_t)row];
    const audio::Slot* slot = cur.kind == ROW_ITEM ? &slotOf(e.tab, cur) : nullptr;
    const float top = y0 + 34 * s;
    // --- left: the areas or the actions
    int& scroll = e.scroll[e.tab];
    if (row < scroll + 1) scroll = std::max(0, row - 1);
    if (row > scroll + kVisible - 2) scroll = row - kVisible + 2;
    scroll = clamp(scroll, 0, std::max(0, (int)rows.size() - kVisible));
    char buf[96];
    for (int i = scroll; i < (int)rows.size() && i < scroll + kVisible; ++i) {
        const EdRow& rw = rows[(size_t)i];
        const float y = top + (i - scroll) * lh;
        const bool sel = i == row;
        if (rw.kind == ROW_HEAD) { r->hudText(x0 + 12 * s, y + 2 * s, s, rw.label, gold); r->hudRect(x0 + 12 * s + Renderer::textWidth(rw.label, s) + 6 * s, y + 5 * s, leftW - 30 * s - Renderer::textWidth(rw.label, s), s, vec4(0.85f, 0.7f, 0.35f, 0.35f)); continue; }
        if (sel) r->hudRect(x0 + 8 * s, y - 1 * s, leftW - 12 * s, lh - 1 * s, vec4(0.85f, 0.7f, 0.35f, e.right ? 0.12f : 0.25f));
        hit(x0 + 8 * s, y - 1 * s, leftW - 12 * s, lh - 1 * s, 7 /* HIT_AUD_ROW */, i, rw.kind == ROW_VOLUME ? 1 : 0);
        r->hudText(x0 + 18 * s, y + 2 * s, s, rw.label, sel ? white : plain);
        const float vol = rw.kind == ROW_VOLUME ? volumeOf(rw.index) : slotOf(e.tab, rw).volume;
        snprintf(buf, sizeof(buf), "%3d%%", (int)std::lround(vol * 100));
        r->hudText(x0 + leftW - 16 * s - Renderer::textWidth(buf, s), y + 2 * s, s, buf, sel ? white : plain);
        if (rw.kind == ROW_VOLUME) {       // a bar for the volume
            const float bx = x0 + 208 * s, bw = 154 * s;
            r->hudRect(bx, y + 4 * s, bw, 3 * s, vec4(1, 1, 1, 0.12f));
            r->hudRect(bx, y + 4 * s, bw * clamp(vol / 2.f, 0.f, 1.f), 3 * s, vec4(0.85f, 0.7f, 0.35f, 0.9f));
            r->hudRect(bx + bw * 0.5f, y + 2 * s, s, 7 * s, vec4(1, 1, 1, 0.4f));
        } else {
            const audio::Slot& sl = slotOf(e.tab, rw);
            const std::vector<std::string>& have = e.tab == 0 ? audio::musicFiles() : audio::soundFiles();
            std::string what = "-"; vec4 col = dim;
            if (!sl.files.empty()) {
                bool missing = false;
                for (auto& f : sl.files) missing |= std::find(have.begin(), have.end(), f) == have.end();
                what = fit(sl.files[0], sl.files.size() > 1 ? 23 : 27);
                if (sl.files.size() > 1) { snprintf(buf, sizeof(buf), " +%d", (int)sl.files.size() - 1); what += buf; }
                col = missing ? red : green;
            }
            r->hudText(x0 + 208 * s, y + 2 * s, s, what, col);
        }
    }
    if (scroll > 0) r->hudText(x0 + leftW - 8 * s, top + 2 * s, s, "^", dim);
    if (scroll + kVisible < (int)rows.size()) r->hudText(x0 + leftW - 8 * s, top + (kVisible - 1) * lh + 2 * s, s, "V", dim);
    r->hudRect(x0 + leftW + 4 * s, top - 2 * s, s, kVisible * lh, vec4(1, 1, 1, 0.12f));

    // --- right: the files that can be given to the chosen row
    const float rx = x0 + leftW + 12 * s, rw2 = pw - leftW - 20 * s;
    const std::string folder = e.tab == 0 ? audio::musicDir() : audio::soundDir();
    if (!slot) {
        r->hudText(rx, top + 2 * s, s, "VOLUME", gold);
        r->hudText(rx, top + 2 * s + lh, s, "LEFT / RIGHT MAKE IT QUIETER OR LOUDER.", plain);
        r->hudText(rx, top + 2 * s + 2 * lh, s, "100% IS A FILE AS IT WAS RECORDED.", plain);
    } else {
        snprintf(buf, sizeof(buf), e.tab == 0 ? "MUSIC FOR: %s" : "SOUND FOR: %s", fit(cur.label, 32).c_str());
        r->hudText(rx, top + 2 * s, s, buf, gold);
        const std::vector<std::string> files = filesOf(e.tab, slot);
        const size_t there = (e.tab == 0 ? audio::musicFiles() : audio::soundFiles()).size();
        const int vis = kVisible - 2, sel = clamp(e.file, 0, std::max(0, (int)files.size() - 1));
        int& fs = e.fileScroll;
        if (sel < fs) fs = sel;
        if (sel > fs + vis - 1) fs = sel - vis + 1;
        fs = clamp(fs, 0, std::max(0, (int)files.size() - vis));
        if (files.empty()) {
            r->hudText(rx, top + 2 * s + 2 * lh, s, "NO FILES YET.", plain);
            r->hudText(rx, top + 2 * s + 3 * lh, s, "PUT WAV, MP3, FLAC OR OGG FILES INTO", plain);
            r->hudText(rx, top + 2 * s + 4 * lh, s, "THE FOLDER NAMED BELOW AND PRESS R.", plain);
        }
        for (int i = fs; i < (int)files.size() && i < fs + vis; ++i) {
            const float y = top + (i - fs + 2) * lh;
            const bool on = std::find(slot->files.begin(), slot->files.end(), files[(size_t)i]) != slot->files.end(), gone = (size_t)i >= there;
            if (i == sel && e.right) r->hudRect(rx - 4 * s, y - 1 * s, rw2 + 4 * s, lh - 1 * s, vec4(0.85f, 0.7f, 0.35f, 0.25f));
            hit(rx - 4 * s, y - 1 * s, rw2 + 4 * s, lh - 1 * s, 8 /* HIT_AUD_FILE */, i);
            r->hudText(rx, y + 2 * s, s, on ? "[X]" : "[ ]", on ? green : dim);
            r->hudText(rx + 24 * s, y + 2 * s, s, fit(files[(size_t)i], gone ? 30 : 39) + (gone ? " (MISSING)" : ""), gone ? red : (i == sel && e.right ? white : plain));
        }
        if (fs > 0) r->hudText(x0 + pw - 10 * s, top + 2 * lh, s, "^", dim);
        if (fs + vis < (int)files.size()) r->hudText(x0 + pw - 10 * s, top + (kVisible - 1) * lh, s, "V", dim);
    }

    // --- below: when it is heard, what plays now, where the files go, the keys
    float y = top + kVisible * lh + 6 * s;
    r->hudRect(x0 + 8 * s, y - 4 * s, pw - 16 * s, s, vec4(1, 1, 1, 0.12f));
    std::string line;
    if (e.noteT > 0) line = e.note;
    else if (!slot) line = cur.index == 0 ? "HOW LOUD THE WHOLE GAME IS." : cur.index == 1 ? "HOW LOUD ALL MUSIC IS, UNDER EACH AREA'S OWN VOLUME." : "HOW LOUD ALL SOUNDS ARE, UNDER EACH ACTION'S OWN VOLUME.";
    else if (e.tab == 0) line = audio::areaInfo(cur.index).note + (slot->files.size() > 1 ? "  ITS FILES PLAY IN TURN." : "");
    else line = std::string(audio::actionInfo(cur.index).note) + (slot->files.size() > 1 ? "  ONE OF ITS FILES IS PICKED EACH TIME." : "");
    r->hudText(x0 + 12 * s, y, s, line, e.noteT > 0 ? gold : white);
    y += lh;
    const int here = audio::currentArea();
    const std::string playing = audio::nowPlaying();
    if (!audio::running()) line = "NO SOUND DEVICE IS OPEN (OR --NO-AUDIO): THE TABLES CAN BE EDITED BUT NOT HEARD.";
    else line = std::string("THE HERO IS IN: ") + (here >= 0 ? audio::areaInfo(here).label : std::string("-")) + "     PLAYING: " + (playing.empty() ? std::string("NOTHING") : fit(playing, 50));
    r->hudText(x0 + 12 * s, y, s, line, plain);
    y += lh;
    r->hudText(x0 + 12 * s, y, s, "FILES GO IN: " + fitTail(folder, 98), plain);
    y += lh + 2 * s;
    r->hudText(x0 + 12 * s, y, s, e.right ? "UP / DOWN CHOOSE A FILE   ENTER GIVE OR TAKE IT   SPACE HEAR IT   LEFT OR ESC BACK   - / = VOLUME"
                                          : "UP / DOWN CHOOSE   RIGHT OR ENTER ITS FILES   SPACE HEAR IT   - / = VOLUME   BACKSPACE CLEAR   R READ FOLDERS", gold);
    y += lh;
    r->hudText(x0 + 12 * s, y, s, "T MUSIC OR SOUNDS   CLICK: CHOOSE, GIVE OR TAKE   RIGHT CLICK: HEAR   SAVED TO ASSETS/AUDIO/AUDIO.CFG", vec4(1, 0.85f, 0.4f, 0.75f));
}
