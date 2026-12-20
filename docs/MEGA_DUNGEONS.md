# Mega dungeons

A mega dungeon is an encounter area made by hand: several large levels, each a map on squared paper, with
numbered encounter areas that say who waits there, what treasure lies there and what the player reads on
entering. It is story content: nothing in it is rolled unless you leave it to the dice.

A finished mega dungeon is **saved as a folder**. When a new world is made, the seed picks one of the saved
mega dungeons and builds it into the land, under an area of the kind its theme asks for.

## The package

```
megadungeons/
  the-hollow-deeps/
    mega.txt            everything the game reads
    reference/          pictures that set the tone: architecture, light, colour, creatures
    trace/              the scans or photos its levels were drawn over
```

The game looks for `megadungeons/` beside itself and one folder up (the repository's `megadungeons/`), or in
the folder `VX_MEGA` names. Every sub-folder with a `mega.txt` is a saved mega dungeon. Folders without one
are not read: `megadungeons/examples/` holds a stand-in to copy or to try (`VX_MEGA=megadungeons/examples`).

## The creator

Open `tools/mega_creator.html` in a browser. It is the map creator grown to hold a whole mega dungeon:

- **Levels** along the top: add, name, reorder, resize. Each level is its own sheet of squares.
- **Tracing picture**: load a scan or a photo of your own map of that level. It is stretched over the grid,
  so set the squares across and down to the picture's own and press Resize; then paint floor, walls and
  doors over it. The slider fades it. A clean black-on-white map on squared paper can instead be read by the
  game (`--read-map picture.png out.txt`, see DUNGEON_MAPS.md) and brought in with **Import map text**.
- **The way in** (green) and **the stair down to the next level** (red): see "How levels join".
- **Encounter area**: drag a box over a room. It gets a number, like the keyed rooms of a printed
  adventure, and a form: name, kind, up to four kinds of creature with their numbers, gold, things, and the
  text shown to the player on first entering.
- **Reference pictures**: add the pictures that show how the place should look and feel. They travel with
  the package. The game does not read them: they are what the look of the theme is tuned from (stonework,
  light, colours, and models for anything the bestiary lacks).
- **Save package** writes the folder. In Chrome and Edge it asks for a folder to write into: choose the
  game's `megadungeons` folder. Other browsers download a zip to unpack there.
- **Open package folder** reads a saved package back with its pictures.
- **Check** on the right lists what the game would refuse, as you draw.

## How levels join

Each level is entered at one square, its **way in**. On level 1 that is where the long stair from the
surface arrives. On every deeper level it is where the stair from the level above arrives.

Each level but the last has one **stair down**: a square at the end of a passage, with solid stone beyond
it. From there a straight stair, two meters wide, runs on through the stone, down to the way in of the next
level. The game lays each level wholly below the one above (six meters or more, deeper if the level has
steps of its own), so where a level lies on its sheet never has to match the level above.

- Put the stair down at a dead end near the edge of the sheet, pointing outward. The stair needs solid
  stone straight on for about ten squares and one square to each side; beyond the edge of the sheet all is
  stone.
- Put the way in of the next level at a dead end at the edge of its sheet too: the level spreads out from
  there, away from the stair.
- One stair joins two levels in this version. Steps inside a level (a meter a flight) work as on any map.

## Where it is built

| theme | built under | stonework |
| --- | --- | --- |
| `ruin` | one of the land's ruined abbeys (a dungeon) | dungeon masonry, caves where the map shows cave |
| `mine` | a dwarven mine's gate hall | dwarven stone |
| `castle` | the keep of the castle | dungeon masonry |
| `tower` | a tower's ground floor | dungeon masonry |
| `cave` | the first hall of a cave system | dungeon masonry, caves where the map shows cave |

The area's own way in stays (the abbey's stair and hall, the mine's gate, the keep's hall). The game tries
each area of that kind in turn and takes the first where every level finds solid ground: clear of the
shore, rivers and lakes, the town, and the other areas. If none has room, the world is built without the
mega dungeon and the game says why. The area takes the mega dungeon's name; each deeper level shows its own
name on entering.

## mega.txt

The creator writes it; it is plain text and can be edited by hand.

```
megadungeon: The Hollow Deeps
theme: ruin
danger: risky
rest: rolled
story: Shown once, when the place is first entered.
reference: reference/gatehouse.jpg

level: The Outer Halls
squares: 64 46
feet: 5
trace: trace/level1_scan.jpg
map
 ... the drawing, as in DUNGEON_MAPS.md, with E for the way in and X for the stair down ...
area 2: The Warlord's Hall
  at: 30 17 36 24
  kind: boss
  creatures: 1 bugbear, 4 hobgoblin
  gold: 300
  items: silver chalice 50, iron key
  text: A banner of stitched hides hangs over a seat of piled shields.

level: The Crypts of the Nameless
 ...
```

| line | meaning |
| --- | --- |
| `theme:` | `ruin`, `mine`, `castle`, `tower` or `cave` |
| `under:` | built under another kind of area than the theme's: `dungeon`, `cave`, `tower`, `castle`, `mine` |
| `danger:` | `unsafe`, `risky` or `deadly` (wandering monsters, traps). Left out: rolled, risky or deadly |
| `table:` | whose encounter table wanderers come from: `ruins`, `tomb`, `tunnels`, `cave`. Left out: by theme |
| `rest:` | `rolled`: rooms outside your areas are found and filled by the dice (up to 14 a level); `empty`: only your areas hold anything |
| `at:` | the area's first and last square, across and down, counted from 0 |
| `kind:` | `empty`, `monster`, `mob`, `boss`, `treasure`, `trap`, `hazard`, `danger` (a major hazard), `npc`. Left out: by what the area holds |
| `creatures:` | numbers and names from the bestiary, at most four kinds |
| `gold:` `items:` | what lies there. A thing may end in its worth in gold |
| `text:` | shown in a panel when the area is first entered, under its number and name |

A level may have at most 200 by 200 squares; a mega dungeon at most 8 levels, and as many as fit above the
bottom of the world (about 55 m under the first hall).

**What is built into the world and what is not.** The levels, the areas' places and their kinds are built
when the world is made: changing them makes a new world. Who lives in an area, its gold, its things, its
name and its text are read from `mega.txt` each time the game starts: change them and play on in the same
world.

An area that is a clear rectangle of level floor is furnished like any room of its kind (a guard room's
table, a chest, a trap's plate). An area of any other shape (part cave, an L, with walls or steps inside)
gets light and, where it holds treasure, a chest, and nothing that needs a plain room.

## Trying it

```
./voxelgame --mega-check megadungeons/my-dungeon/mega.txt     what the file holds, or what is wrong with it
./voxelgame --seed 7 --sites                                  the saved mega dungeons, which one this seed takes, where it lies
./voxelgame --seed 7 --mega-test                              a quick land: only the ground over the mega dungeon, the hero in its first hall
./voxelgame --seed 7 --mega "hollow deeps"                    this mega dungeon whatever the seed would pick
./voxelgame --seed 7 --mega none                              a world without one
```

`--mega-test` builds in minutes where the whole island takes much longer; its world is kept apart
(`world_..._megatest`). `VX_BOT_SITE=50 --bot` walks the test hero from the first hall down every level.
`VX_SITE_DEBUG=1 --sites` prints where each level lies and why an area was passed over.

A world with a mega dungeon is kept in a folder of its own (`world_<seed>_v<n>_g<code>`).

## What it does not do yet

- One stair between two levels: no second way down, no shafts, no levels above ground. A castle or tower
  theme hangs the levels under the castle or tower that stands there.
- The theme chooses between dungeon masonry and dwarven stone. Other stonework, set dressing and creatures
  made after the reference pictures are work done by hand for each mega dungeon.
- The bestiary holds the rulebook's creatures of levels 1 to 3.
- Secret doors, and traps other than the kinds the dice know, are not on the map. Doors are locked one in
  four by the seed, as on any map.
- Which areas were cleared is not kept in a saved game.
