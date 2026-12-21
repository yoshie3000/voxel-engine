// Doors of hand-drawn dungeons: planks that stand shut in their doorway until the hero opens them with the
// interact key. One in four is locked, and each class has its way through (game/DoorRules.h). A door is voxels
// like everything else: opening it takes them out of the world.
#include "game/Game.h"
#include "game/DoorRules.h"
#include "game/GameUtil.h"
#include "game/Input.h"

using glm::vec2; using glm::vec3; using glm::ivec3;

namespace {
struct DoorBox { ivec3 lo, hi; };
DoorBox doorBox(const WorldInfo& info, size_t i) {
    const vec3 pos = info.doors[2 * i], e = info.doors[2 * i + 1];
    const float hw = e.z, ht = WorldInfo::kDoorThick * 0.5f;
    const vec3 h = e.x > 0.5f ? vec3(ht, 0, hw) : vec3(hw, 0, ht);
    DoorBox b;
    b.lo = ivec3(glm::round((pos - h) * VOXELS_PER_METER));
    b.hi = ivec3(glm::round((pos + h + vec3(0, WorldInfo::kDoorHeight, 0)) * VOXELS_PER_METER));
    return b;
}
}  // namespace

bool Game::doorStands(size_t i) const {
    const vec3 c = (info->doors[2 * i] + vec3(0, 1.6f, 0)) * VOXELS_PER_METER;
    return world->get((int)c.x, (int)c.y, (int)c.z) != 0;
}
void Game::carveDoor(size_t i) {
    const DoorBox b = doorBox(*info, i);
    for (int z = b.lo.z; z < b.hi.z; ++z) for (int y = b.lo.y; y < b.hi.y; ++y) for (int x = b.lo.x; x < b.hi.x; ++x) if (world->get(x, y, z)) world->set(x, y, z, 0);
}

void Game::updateDoors(float dt) {
    const size_t n = info->doors.size() / 2;
    if (!n) return;
    if (doorStates.size() != n) doorStates.assign(n, DoorState());
    if (flyMode || overrideCam || !player.alive) return;
    const vec3 p = player.pos;
    // a door that was opened stands again when its part of the land has been read from disk anew
    doorCheckT -= dt;
    if (doorCheckT <= 0) {
        doorCheckT = 1.f;
        for (size_t i = 0; i < n; ++i) if (doorStates[i].open && glm::distance(info->doors[2 * i], p) < 40.f && doorStands(i)) carveDoor(i);
    }
    int near = -1; float best = 1.7f;
    for (size_t i = 0; i < n; ++i) {
        if (doorStates[i].open) continue;
        const vec3 d = info->doors[2 * i];
        const float flat = glm::length(vec2(p.x - d.x, p.z - d.z));
        if (info->doors[2 * i + 1].y > 1.5f && flat > 1.25f) continue;       // a secret door is found only from right in front of it
        if (std::fabs(p.y - d.y) < 1.6f && flat < best) { best = flat; near = (int)i; }
    }
    if (near < 0) return;
    DoorState& st = doorStates[(size_t)near];
    st.cool -= dt;
    if (info->doors[2 * (size_t)near + 1].y > 1.5f) {                    // a secret door: no lock, it only has to be found and pushed
        const std::string kn = input::name(input::KEYBOARD, input::bind(input::INTERACT).code[input::KEYBOARD]);
        if (messageT < 0.25f) { message = "THE WALL SOUNDS HOLLOW HERE.  " + kn + ": PUSH"; messageT = 0.25f; }
        if (actPressed(input::INTERACT) || opt.bot) {
            st.open = true; carveDoor((size_t)near); message = "A SECRET DOOR SWINGS INWARD"; messageT = 1.8f;
            if (opt.bot || getenv("VX_DOORS")) printf("[door] %d A SECRET DOOR SWINGS INWARD\n", near);
        }
        return;
    }
    static const bool lockAll = getenv("VX_LOCK_ALL") != nullptr;        // a test: every door is locked
    const int keyDC = megaLockDC(info->doors[2 * (size_t)near]);        // a lock its key puts on the door
    const bool locked = (lockAll || keyDC > 0 || info->doors[2 * (size_t)near + 1].y > 0.5f) && !st.unlocked;
    const int cls = sheet().cls;
    const rpg::DoorWay way = rpg::doorWay(cls);
    const std::string keyName = input::name(input::KEYBOARD, input::bind(input::INTERACT).code[input::KEYBOARD]);
    const char* key = keyName.c_str();
    if (messageT < 0.25f) {
        char b[120];
        if (!locked) snprintf(b, sizeof(b), "%s: OPEN THE DOOR", key);
        else if (keyDC > 0) snprintf(b, sizeof(b), "A GREAT LOCK HOLDS THE DOOR.  %s: %s (%d)", key, way == rpg::DOOR_PICK ? "PICK IT" : way == rpg::DOOR_KNOCK ? "CAST KNOCK" : "FORCE IT", keyDC);
        else snprintf(b, sizeof(b), "THE DOOR IS LOCKED.  %s: %s", key, way == rpg::DOOR_PICK ? "PICK THE LOCK (DEX 12)" : way == rpg::DOOR_KNOCK ? "CAST KNOCK (INT 12)" : "FORCE IT (STR 13)");
        message = b; messageT = 0.25f;
    }
    if (st.cool > 0 || !(actPressed(input::INTERACT) || opt.bot)) return;
    const bool log = opt.bot || getenv("VX_DOORS");
    auto open = [&](const char* how) {
        st.open = true; carveDoor((size_t)near);
        message = how; messageT = 1.6f;
        if (log) printf("[door] %d %s\n", near, how);
    };
    if (!locked) { open("THE DOOR OPENS"); return; }
    st.cool = 1.2f; ++st.tries;
    const int ability = rpg::doorAbility(cls), dc = keyDC > 0 ? keyDC : rpg::doorDC(cls);
    int d = dice.die(20);
    if (way == rpg::DOOR_PICK || cls == rpg::FIGHTER) d = std::max(d, dice.die(20));     // the thief's trade, the fighter's grit: the better of two dice
    const int total = d + sheet().mod(ability);
    const bool ok = d == 20 || (d != 1 && total >= dc);
    char b[120];
    snprintf(b, sizeof(b), "%s  D20 %d%+d = %d VS %d  %s", way == rpg::DOOR_PICK ? "PICK THE LOCK" : way == rpg::DOOR_KNOCK ? "KNOCK" : "FORCE THE DOOR", d, sheet().mod(ability), total, dc, ok ? "OPEN" : "IT HOLDS");
    rollNote(b, ok ? vec3(0.6f, 0.8f, 1.0f) : vec3(1.0f, 0.5f, 0.42f));
    if (log) printf("[door] %d %s\n", near, b);
    if (ok) { st.unlocked = true; open(way == rpg::DOOR_PICK ? "THE LOCK CLICKS OPEN" : way == rpg::DOOR_KNOCK ? "KNOCK: THE DOOR SWINGS OPEN" : "THE DOOR BURSTS OPEN"); }
    else { message = way == rpg::DOOR_PICK ? "THE LOCK RESISTS YOUR PICKS" : way == rpg::DOOR_KNOCK ? "THE SPELL FIZZLES ON THE LOCK" : "THE DOOR HOLDS"; messageT = 1.1f; }
}
