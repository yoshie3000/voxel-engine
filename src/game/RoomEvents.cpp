// What happens in an encounter area of a mega dungeon while the hero is in it: the `event:` lines of its key
// (docs/MEGA_DUNGEONS.md, "Room events"). Read live from mega.txt like the area's creatures and treasure.
//   gravity     the room turns over: a save or a fall
//   lightning   an arc leaps across the room: a save for whoever stands in its path, or the burn
//   curse       each thing taken from the area's treasure: a save or the loss
//   dim         light burns faster here
//   lock        the doors into the area are locked, and harder than other doors (Doors.cpp)
//   trap        sprung once when the hero has come into the area (or again and again with `every`): a save or the hurt
#include "game/Game.h"
#include "audio/Audio.h"
#include "world/MegaDungeon.h"
#include <algorithm>
#include <cstdio>

using namespace glm;

namespace {
const char* kStat[6] = { "STR", "DEX", "CON", "INT", "WIS", "CHA" };
}

void Game::roomEvents(const worldgen::MegaArea& key, int room, float dt, bool round) {
    (void)dt;
    RoomState& st = roomStates[(size_t)room];
    const RoomInfo& r = info->rooms[(size_t)room];
    const bool log = opt.bot || getenv("VX_SITES");
    const float sheetHp = 10.f;
    // what is left of the area's treasure on the floor
    int left = 0;
    for (const Loot& l : loot) if (l.room == room) ++left;
    const int taken = st.lootLeft >= 0 ? std::max(0, st.lootLeft - left) : 0;
    if (st.looted) { if (st.lootLeft > 0 && left == 0) st.lootGone = true; st.lootLeft = left; }
    if (round) ++st.rounds;
    for (const worldgen::MegaEvent& ev : key.events) {
        if (ev.untilLoot && st.lootGone) continue;
        const bool due = round && st.rounds % std::max(1, ev.every) == 0;
        char b[160];
        switch (ev.kind) {
        case worldgen::ME_GRAVITY: {
            if (!due) break;
            audio::playAt(audio::A_TRAP, player.pos);
            const bool safe = ev.stat >= 0 && heroSaves(ev.stat, ev.dc);
            const char* what = ev.text.empty() ? "THE ROOM TURNS OVER" : ev.text.c_str();
            if (safe) snprintf(b, sizeof(b), "%s: YOU LAND ON YOUR FEET (%s %d)", what, kStat[ev.stat], ev.dc);
            else {
                player.vel.y = 7.5f;                                    // thrown at the ceiling, and down again
                if (ev.dice > 0) damageActor(player, (float)dice.dice(ev.dice, ev.sides) * sheetHp, player.pos + vec3(0, 3, 0), 0.f, kNoRoll);
                snprintf(b, sizeof(b), "%s: YOU FALL (%dD%d)", what, ev.dice, ev.sides);
            }
            for (char& c : b) c = (char)std::toupper((unsigned char)c);
            message = b; messageT = 2.5f; rollNote(b, safe ? vec3(0.6f, 1.f, 0.6f) : vec3(1.f, 0.5f, 0.4f));
            if (log) printf("[event] area %d: %s\n", key.key, b);
            break;
        }
        case worldgen::ME_LIGHTNING: {
            if (!due) break;
            // an arc between two points of a ring about the middle of the room
            const float rad = std::max(1.2f, std::min(r.half.x, r.half.y) * 0.62f);
            const int n0 = dice.die(6) - 1, n1 = (n0 + 1 + (dice.die(5) - 1) % 5) % 6;
            auto pole = [&](int j) { const float an = (float)j * 1.0472f + 0.5236f; return r.pos + vec3(std::cos(an) * rad, 1.1f, std::sin(an) * rad); };
            const vec3 a = pole(n0), c = pole(n1);
            for (int j = 0; j <= 12; ++j) burst(mix(a, c, (float)j / 12.f) + vec3(0, 0.25f * std::sin((float)j * 2.1f), 0), 5, vec3(0.45f, 0.7f, 1.f), 1.2f, 6.f, 0.035f, 0.45f);
            audio::playAt(audio::A_SPELL_HIT, (a + c) * 0.5f);
            if (log && getenv("VX_SITE_DEBUG")) printf("[event] area %d: an arc from (%.1f %.1f) to (%.1f %.1f)\n", key.key, a.x, a.z, c.x, c.z);
            // is the hero in its path?
            const vec2 p(player.pos.x, player.pos.z), a2(a.x, a.z), c2(c.x, c.z), ac = c2 - a2;
            const float t = clamp(dot(p - a2, ac) / std::max(dot(ac, ac), 1e-4f), 0.f, 1.f);
            if (length(p - (a2 + ac * t)) > 0.9f || std::fabs(player.pos.y - r.pos.y) > 2.5f) break;
            const bool safe = ev.stat >= 0 && heroSaves(ev.stat, ev.dc);
            const char* what = ev.text.empty() ? "LIGHTNING LEAPS ACROSS THE ROOM" : ev.text.c_str();
            if (safe) snprintf(b, sizeof(b), "%s: YOU DUCK UNDER IT (%s %d)", what, kStat[ev.stat], ev.dc);
            else {
                if (ev.dice > 0) damageActor(player, (float)dice.dice(ev.dice, ev.sides) * sheetHp, (a + c) * 0.5f, 1.5f, kNoRoll);
                snprintf(b, sizeof(b), "%s: IT STRIKES YOU (%dD%d)", what, ev.dice, ev.sides);
            }
            for (char& ch : b) ch = (char)std::toupper((unsigned char)ch);
            message = b; messageT = 2.5f; rollNote(b, safe ? vec3(0.6f, 1.f, 0.6f) : vec3(1.f, 0.5f, 0.4f));
            if (log) printf("[event] area %d: %s\n", key.key, b);
            break;
        }
        case worldgen::ME_CURSE: {
            for (int k = 0; k < taken; ++k) {
                const bool safe = ev.stat >= 0 && heroSaves(ev.stat, ev.dc);
                const char* what = ev.text.empty() ? "THE TREASURE IS CURSED" : ev.text.c_str();
                if (safe) snprintf(b, sizeof(b), "%s: YOUR WILL HOLDS (%s %d)", what, kStat[ev.stat], ev.dc);
                else if (ev.xp) {
                    const int lost = std::min(sheet().xp, ev.dice > 0 ? dice.dice(ev.dice, ev.sides) : 1);
                    sheet().xp -= lost;
                    if (lost > 0) snprintf(b, sizeof(b), "%s: YOU LOSE %d XP", what, lost); else snprintf(b, sizeof(b), "%s: YOU HAVE NO XP LEFT TO LOSE", what);
                } else {
                    if (ev.dice > 0) damageActor(player, (float)dice.dice(ev.dice, ev.sides) * sheetHp, player.pos, 0.f, kNoRoll);
                    snprintf(b, sizeof(b), "%s: IT BURNS YOU (%dD%d)", what, ev.dice, ev.sides);
                }
                for (char& ch : b) ch = (char)std::toupper((unsigned char)ch);
                message = b; messageT = 2.5f; rollNote(b, safe ? vec3(0.6f, 1.f, 0.6f) : vec3(1.f, 0.5f, 0.4f));
                if (log) printf("[event] area %d: %s\n", key.key, b);
            }
            break;
        }
        case worldgen::ME_TRAP: {
            const uint32_t bit = 1u << (uint32_t)((&ev - key.events.data()) & 31);
            if (ev.repeats ? !due : (!round || (st.trapsSprung & bit))) break;
            st.trapsSprung |= bit;
            audio::playAt(audio::A_TRAP, player.pos);
            const bool safe = ev.stat >= 0 && heroSaves(ev.stat, ev.dc);
            const char* what = ev.text.empty() ? "A TRAP IS SPRUNG" : ev.text.c_str();
            if (safe) snprintf(b, sizeof(b), "%s: YOU LEAP CLEAR (%s %d)", what, kStat[ev.stat], ev.dc);
            else {
                if (ev.dice > 0) damageActor(player, (float)dice.dice(ev.dice, ev.sides) * sheetHp, player.pos, 0.f, kNoRoll);
                snprintf(b, sizeof(b), "%s: IT CATCHES YOU (%dD%d)", what, ev.dice, ev.sides);
            }
            for (char& ch : b) ch = (char)std::toupper((unsigned char)ch);
            message = b; messageT = 2.5f; rollNote(b, safe ? vec3(0.6f, 1.f, 0.6f) : vec3(1.f, 0.5f, 0.4f));
            if (log) printf("[event] area %d: %s\n", key.key, b);
            break;
        }
        case worldgen::ME_DIM:
            lightDrain = std::max(lightDrain, ev.factor);
            if (!st.dimTold) { st.dimTold = true; message = ev.text.empty() ? "YOUR LIGHT GUTTERS: IT BURNS FASTER HERE" : ev.text; for (char& ch : message) ch = (char)std::toupper((unsigned char)ch); messageT = 2.5f; if (log) printf("[event] area %d: light burns %.0f times as fast\n", key.key, ev.factor); }
            break;
        default: break;
        }
    }
}

// The lock an area's key puts on a door: the save's number of its `lock` event, 0 if the door is none of its doors.
int Game::megaLockDC(glm::vec3 door) {
    for (size_t i = 0; i < info->rooms.size(); ++i) {
        const RoomInfo& r = info->rooms[i];
        if (r.megaKey <= 0 || std::fabs(door.y - r.pos.y) > 2.f) continue;
        if (std::fabs(door.x - r.pos.x) > r.half.x + 0.9f || std::fabs(door.z - r.pos.z) > r.half.y + 0.9f) continue;
        const worldgen::MegaArea* key = megaArea(r);
        if (!key) continue;
        for (const worldgen::MegaEvent& ev : key->events) if (ev.kind == worldgen::ME_LOCK) return std::max(1, ev.dc);
    }
    return 0;
}
