# Your own dungeon maps

Every dungeon, mine, cave system, tower and the castle is laid out by the land's seed. A dungeon can also be
built from a map you draw: a text file with one grid per level. The game reads it in place of the dice and
builds rooms, corridors and stairs from it; residents, traps, treasure, the title on entering and the area map
(M) then work as for any other dungeon.

There are two kinds of map. A **picture of a map on squared paper** (or the text the map creator saves) is
built square for square, with its walls, doors, pillars, stairs and caves: see "Maps on squared paper" below.
A **room map** is a short text file of lettered rooms and corridors, one grid per level: see "The file".

## Where the files go

Put `.txt` files and pictures (`.png`, `.jpg`) into the folder `maps/` beside the game (the repository's `maps/`, or `build/maps/`), or name
another folder with `VX_MAPS=/path/to/folder`. Files in sub-folders are not read: `maps/examples/` holds an
example to copy.

The land has three dungeons, each under a ruined abbey. A map's `dungeon: 2` line says which one it replaces
(1, 2 or 3). Maps without that line, and pictures, fill the dungeons in the order of their file names.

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

## Maps on squared paper

A picture of a map drawn the way dungeon maps usually are, black ink on white paper:

| On the paper | In the game |
| --- | --- |
| Hatched, stippled or blank paper | Solid stone |
| Squares with a drawn grid | Floor. One square is 5 ft (1.52 m) |
| Bold lines | Walls. Stone lies behind the bold line round a room; a bold line between two floor squares becomes a thin wall |
| A small rectangle astride a line | A door: an opening in that wall |
| A circle, in a square or on a crossing of the grid | A pillar from floor to ceiling |
| A row of strokes that grow shorter | A flight of steps. It leads **down** toward its short end, and the floor beyond it lies one meter lower |
| Floor with a faint, broken grid inside a wandering outline | Cave: hollowed out of the living rock with uneven walls and floor. Everything drawn with straight lines is masonry of dungeon stone |
| A star or another drawing in a square | A marked spot: a brazier stands there, and its room holds treasure. The farthest marked room holds the boss |

The file's name gives the map's name and its size in squares, across then down:
`The Lost Citadel 68 wide x 44 high.jpg`, `Crypt 30x20.png`. The grid must fill the picture edge to edge, and a
square needs at least 24 pixels (60 or more read best).

**Where it is built.** The abbey's stair comes down into a hall as always. From the hall's west wall a long
stair leads further down to the map's way in: the map lies 12 m or more below the hall, deep enough that
solid ground covers all of it. The way in is a dead end near the edge of the paper, by preference one with
steps close behind it (a stair from above); in the map text an `E` square sets it. Rooms are the larger clear
rectangles of floor (3 by 3 squares and up): they get residents, traps and treasure by the dice, like the
rooms of a rolled dungeon. Floor that cannot be reached from the way in is not built.

If the map cannot be built under its abbey (a river, a lake, a cave system, the mines or the shore is in the
way), the game says so at the start and rolls that dungeon as usual. `dungeon: 2` in the map text, or another
file name order, tries another abbey.

**Checking what the game saw.** `./voxelgame --read-map "maps/My Map 30x20.png" my_map.txt` reads a picture
and writes it as map text, with a summary: floor squares, doors, pillars, flights of steps, the way in, how
many squares can be reached. Open that text in the map creator to see it and to put right what was misread,
then use the text file in place of the picture.

`maps/examples/The Lost Citadel 68 wide x 44 high.jpg` is the example (104 by 67 m, 8 flights of steps, three
caves). The unit tests read it on every run.

## The map creator

Open `tools/map_creator.html` in a browser (no installation; it works from the file). Paint floor, cave floor
and stone by dragging; click a line between two squares for a wall or a door; click a square or a crossing
for a pillar; drag across a square for steps in the direction that leads down; set marked spots and the way
in. **Save map** downloads the text file to put into `maps/`; **Open map** reads one back, also one written by
`--read-map`. **Save picture** downloads the same map as a picture in the drawing style above, which the game
reads too.

The text has a head (`name:`, `squares: across down`, `feet:`, optionally `dungeon:`) and, after a line
`map`, one character for every square, every edge between two squares and every crossing:

```
squares   # stone   . floor   ~ cave floor   o pillar   * marked spot   E the way in
          > < v ^   steps leading DOWN toward that side
edges     | or - wall   D door   blank: open
crossings o pillar
```

## Maps for caves, towers, the castle and the mines

A map on squared paper can take the place of any named area, not only a dungeon. The folder says what a map
is for:

| folder | the map takes the place of | how it is entered |
| --- | --- | --- |
| `maps/` or `maps/dungeons/` | a dungeon under an abbey | the abbey's stair and hall |
| `maps/towers/` | the rooms under a tower | the tower and its floors stay; the stair in its ground floor leads to a hall, and on down to the map |
| `maps/castle/` | (the castle has no rooms below of its own) | a stair in the floor of the keep's hall, a hall under the yard |
| `maps/caves/` | the chambers of a cave system | the mouth in the hill and the first hall stay; a stair head in its wall leads down |
| `maps/mines/` | a mine's halls, chasm and deeps | the gate in the mountain and the gate hall stay; the stair leaves the far end of the hall |

A text map from the map creator may say it itself with `area: cave` (or `tower`, `castle`, `mine`) in its
head, wherever the file lies; the creator's **For a** choice writes that line. A picture cannot say it, so a
picture goes into the folder.

Which area of its kind a map replaces: `number: 2` in a text map's head (the creator's **number** box) names
the second one; maps without a number take the areas that are left, in the order of their file names. The
areas are numbered as `--sites` lists them. The area takes the map's name.

From the hall a straight stair goes 12 m or more down to the map's way in, so the map lies under whatever
the land has there. A map that finds no room (water or low ground above it, another area in its way) is
refused with the reason, and the area is built from the seed as before. A cave system tries each of the four
ways its stair can turn.

Whatever the area, straight-walled squares are built as masonry and cave squares as natural cave.

## Doors and locks

A door drawn on a map (a small rectangle across an edge, or `D` in a text map) is a plank door in the
doorway. Walk up to it and press the interact key to open it. Open doors stay open for the session.

One door in four is locked (decided by the seed, so a land always has the same locked doors; a locked door
shows an iron lock plate). What a hero can do about a locked door depends on the class:

| class | way | roll |
| --- | --- | --- |
| warrior (knight) | break it down | Strength check against 13, the better of two dice |
| priest | bash it down | Strength check against 13 |
| thief | pick the lock | Dexterity check against 12, the better of two dice |
| wizard | cast knock | Intelligence check against 12 |

A natural 20 always opens the door and a natural 1 never does. A failed try can be repeated after a moment.
A forced door bursts open; a picked or knocked one swings open.

## What image maps do not do yet

- Room maps in text (the letter grids at the top of this guide) are for dungeons only.
- Under a tower, the castle, a cave system or a mine, the map is reached by a built stair, and its worked
  squares are dungeon masonry whatever the area: a mine drawn by hand has no dwarven stonework, bridges or
  lava, and creatures in it are rolled as for a dungeon of its depth.
- A map is one sheet. Steps change the height of the floor by a meter a flight; one part of a map cannot lie
  under another. Several sheets, one under the other and joined by stairs, with encounters written room by room,
  are a mega dungeon: see [MEGA_DUNGEONS.md](MEGA_DUNGEONS.md).
- Squares cut by a slanted wall are built whole or left as stone, whichever the reader takes them for.
- Doors do not close again, and which doors are open is not kept in a saved game.
- Secret doors, traps and other special signs are not read. Parts of a map that only a secret door joins to
  the rest are not built; draw an opening in the map creator to join them.
