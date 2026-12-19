#pragma once
// Locked doors (game/Doors.cpp). One door in four of a hand-drawn dungeon is locked (worldgen::gridDoorLocked).
// Each class has its own way through:
//   the fighter and the priest force the door: a strength check,
//   the thief picks the lock: a dexterity check, the better of two dice (it is the thief's trade),
//   the wizard casts knock: a casting roll like any spell of the second tier.
// A failed try costs a moment; the next may follow.
#include "game/Stats.h"

namespace rpg {
enum DoorWay : uint8_t { DOOR_FORCE = 0, DOOR_PICK, DOOR_KNOCK };
inline DoorWay doorWay(int cls) { return cls == THIEF ? DOOR_PICK : cls == WIZARD ? DOOR_KNOCK : DOOR_FORCE; }
inline int doorAbility(int cls) { return cls == THIEF ? DEX : cls == WIZARD ? INT : STR; }
constexpr int kDoorForceDC = 13, kDoorPickDC = 12, kDoorKnockDC = 12;      // knock: 10 + the spell's tier (2)
inline int doorDC(int cls) { return cls == THIEF ? kDoorPickDC : cls == WIZARD ? kDoorKnockDC : kDoorForceDC; }
}  // namespace rpg
