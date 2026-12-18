# Your own dungeon maps

Every dungeon, mine, cave system, tower and the castle is laid out by the land's seed. A dungeon can also be
built from a map you draw: a text file with one grid per level. The game reads it in place of the dice and
builds rooms, corridors and stairs from it; residents, traps, treasure, the title on entering and the area map
(M) then work as for any other dungeon.

## Where the files go

Put `.txt` files into the folder `maps/` beside the game (the repository's `maps/`, or `build/maps/`), or name
another folder with `VX_MAPS=/path/to/folder`. Files in sub-folders are not read: `maps/examples/` holds an
example to copy.

The land has three dungeons, each under a ruined abbey. A map's `dungeon: 2` line says which one it replaces
(1, 2 or 3). Maps without that line fill the dungeons in the order of their file names.

A world built with maps is kept in a folder of its own (`world_<seed>_v<n>_m<code>`): changing a map, or
adding one, builds a new world the next time the game starts. A map only changes a land when the world is
built, never a world that already exists.

## The file

```
; a line that starts with ; is a note
name: Vault of the Sunken King
dungeon: 1
danger: risky
type: tomb
scale: 2
A = entrance
D = trap
G = boss

level 1
##########AAAA####
##BBB.....AAAA####
##BBB#####AAAA####
##BBB#####AAAA####
###.##############
###>##############

level 2
...
```

The head, before the first `level` line:

| line | meaning |
| --- | --- |
| `name:` | the dungeon's name, shown on entering. Left out: rolled on the name table. |
| `dungeon:` | which dungeon of the land the map is for: 1, 2 or 3. |
| `danger:` | `unsafe`, `risky` or `deadly`. Left out: rolled. |
| `type:` | `tomb` or `ruins` (which encounter table the residents come from). Left out: ruins. |
| `scale:` | meters to one square, 1 to 4. Left out: 2. |
| `A = ...` | what room A holds: `entrance`, `empty`, `trap`, `hazard`, `monster`, `npc`, `mob`, `danger`, `treasure` or `boss`. Rooms the head does not name roll their contents from the seed. |

Then one grid for each level, top level first, each under a line `level`. All levels share one set of
columns and rows: a square of level 2 lies straight under the same square of level 1.

| sign | meaning |
| --- | --- |
| a letter | a room. All squares with the same letter are one room, built as the box round them. Upper and lower case are different rooms. |
| `.` | corridor (always built 2 m wide) |
| `>` | corridor with the stair down. The same square of the level below must be `<`. |
| `<` | corridor where the stair from above arrives |
| `#` or a blank | rock |

## Rules the land sets

The reader says which rule a map breaks, with the room or the square, and the dungeon is then rolled as usual.

- **The entrance** is a room of level 1: the one the head calls `entrance`, or else the first letter of the
  alphabet on level 1. The stair from the abbey floor comes down onto the middle of its **east** wall
  (the right-hand side of the map), so nothing else of level 1 may lie in the 8 m east of that spot.
- **Room for level 1**: measured from the middle of the entrance room's east wall, level 1 may reach 27 m
  west, 16 m east, 7 m north and 20 m south. That is the ground the land keeps free close under the abbey.
- **Room for the deeper levels**: 27 m west, 47 m east, 16 m north and 23 m south. At most 6 levels.
- **Rooms** are at least 3 m across. Two rooms that touch get a doorway in the middle of the shared wall.
- **Corridors** run along the squares, with right-angled turns. A corridor that touches a room opens into it
  and ends there. Corridors may fork; every room must be reachable from the entrance.
- **Stairs**: a corridor between two rooms changes level once at most (put a room between two stairs). The
  steps need about 6 m of straight corridor through the stair square, clear of rooms and turns (3 squares at
  scale 2), counting the squares on both levels.
- A level is 3.4 m below the one above. Rooms are 2.8 m high, larger ones on deeper levels 3.4 m.

## Checking a map

`VX_MAPS=maps ./voxelgame --seed 1337 --sites` prints every site of the land in a few seconds without building
anything: a map that was read shows up as its dungeon with its rooms, a map that was refused prints why.
