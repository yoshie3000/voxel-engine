# Mega dungeons

A mega dungeon is an encounter area made by hand: several large levels, each a map on squared paper, with
numbered encounter areas that say who waits there, what treasure lies there and what the player reads on
entering. It is story content: nothing in it is rolled unless you leave it to the dice.

A finished mega dungeon is **saved as a folder**. When a new world is made, every saved mega dungeon marked
`fixed: yes` is built into the land, and the seed picks one of the others to go with them. Each is built
under an area of the kind its theme asks for, and each takes an area of its own.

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
- **Map to trace (picture or PDF)**: load a scan, a photo or a PDF page of your own map of that level. It is
  stretched over the grid. **Cut picture to the map** lets you drag a box round the map itself, so that a
  page with a title and text beside the map is cut down to the map; then set the squares across and down to
  the map's own and press Resize, and paint floor, walls and doors over it. The slider fades it.
- **Paste room key**: the numbered descriptions of an annotated map ("3. The Vault. Two ghouls guard ...").
  From a PDF they are read for you and wait in this box. Each number becomes an encounter area with its
  name, its first sentence as the text shown to the player, the whole description as notes, the creatures
  it names with their numbers, and its gold. Areas already boxed on the map are filled in; the others wait
  in the list, and you drag their boxes one after another in number order. Read what it found: it works by
  rules of thumb (a number before a creature's name, "treat as peasants", "1,500 gp"). A clean black-on-white map on squared paper can instead be read by the
  game (`--read-map picture.png out.txt`, see DUNGEON_MAPS.md) and brought in with **Import map text**.
- **The way in** (green) and **the stair down to the next level** (red): see "How levels join".
- **Encounter area**: drag a box over a room. It gets a number, like the keyed rooms of a printed
  adventure, and a form: name, kind, what it is furnished as, up to four kinds of creature with their
  numbers, gold, things, the text shown to the player on first entering, notes (events, traps, rulings) and
  art direction for the room.
- **On map**, beside a creature group: click the square of the area where that group stands. Its letter shows
  there, as the letters on an annotated map do, and the game puts the group on that square.
- **Art direction**, **Wandering monsters** and **Creatures of your own** for the whole place, on the right.
- **Reference pictures**: add the pictures that show how the place should look and feel. They travel with
  the package. The game does not read them: they are what the look of the theme is tuned from (stonework,
  light, colours, and models for anything the bestiary lacks).
- **Save package** writes the folder. In Chrome and Edge it asks for a folder to write into: choose the
  game's `megadungeons` folder. Other browsers download a zip to unpack there.
- **Open package folder** reads a saved package back with its pictures.
- **Check** on the right lists what the game would refuse, as you draw.

### The drawn map and its pens

The creator draws the level as an inked map on squared paper, and you choose the pens:

- **Wall pen**: how the rock round the rooms is drawn. `stippled ink` (dots), `cross-hatched` (sheaves of
  strokes), `masonry blocks` (courses of dressed stone), `timbered mine` (props of timber along the worked
  walls) or `solid rock`. Left at *by dungeon type* it follows the theme: a dungeon or ruin is stippled,
  a castle and a tower are of blocks, a mine is timbered, caves are hatched.
- **Cave pen (draw freely)**: drag it over the rock like a brush, in the **pen width** you pick, and the
  squares it covers become cave floor. Cave walls are not ruled along the squares: the creator follows
  the edge of the cave round as one line, rounds it and strokes it with a brush that swells and thins.
  The **Cave pen** choice in the top row picks that line: `soft brush`, `jagged rock`, or `straight lines`.
- **Save map picture** saves the level as a clean picture (PNG) with its title, the key numbers in rings,
  the creatures' letters and a north arrow: a map to print or hand round.

The pens are kept in `mega.txt` as `pen:` and `cave pen:`. They change the drawing only: the game builds
worked rooms as masonry and cave floor as caves whatever the pen.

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

The abbey's stair, like every way down into a first hall, comes in through the middle of one wall of that hall
(`SiteRoom::wayIn`). The furniture is placed with that wall and the way from it kept clear, whatever the dice make of
the hall.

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
| `fixed:` | `yes`: this package is built into every world |
| `rest:` | `rolled`: rooms outside your areas are found and filled by the dice (up to 14 a level); `empty`: only your areas hold anything |
| `pen:`, `cave pen:` | the creator's pens for the drawn map (`stipple`, `hatch`, `blocks`, `timber`, `solid`; `jagged`, `plain`); the game does not use them |
| `at:` | the area's first and last square, across and down, counted from 0 |
| `kind:` | `empty`, `monster`, `mob`, `boss`, `treasure`, `trap`, `hazard`, `danger` (a major hazard), `npc`. Left out: by what the area holds |
| `creatures:` | numbers and names from the bestiary, at most four kinds |
| `gold:` `items:` | what lies there. A thing may end in its worth in gold |
| `look:` | what the room is furnished as, see below. Left out: by its kind |
| `creatures:` ... `at x y` | `3 ghoul at 41 22`: the square that group stands on |
| `creatures:` ... `friendly`, `wary` | `2 friendly scholar`, `4 wary automaton at 23 18`: the group leaves the hero alone unless it is struck; the wary ones shrink back when the hero comes close. Without the word a group is hostile, or aggressive if its kind is (see Dispositions in `CREATURES.md`) |
| `text:` | shown in a panel when the area is first entered, under its number and name |
| `event:` | something that happens in the room, see Room events |
| `notes:` | rulings of the room that the game does not play. Kept with it, not shown in the game |
| `art:` | art direction, in the head for the whole place or in an area for one room. Not shown in the game |
| `wandering:` | in the head, one line each: `1d4 giant rat`, `2 ghoul`. With any such line the place has its own wandering monsters in place of its table's |
| `creature:` | in the head: `metallic sister = animated armor`. A creature of your key that the game does not have is played by one it has |

### Rooms by name

`look:` furnishes a room as what it is, whatever waits in it:

| look | what is built |
| --- | --- |
| `throne room` | raised vault, two rows of pillars, a carpet to a stepped dais, a high-backed throne, braziers, banners |
| `vault` | raised vault, a heap of coin with chests about it, shelves of gold, coin across the floor, a chandelier |
| `torture chamber` | a rack, a cage hung on a chain, shackles on the back wall, a brazier with irons, a table of tools, a chair |
| `wizard's lab` | a long table of flasks and candles, a furnace with a still, shelves of books and jars, a circle on the floor, a crystal |
| `cells` | barred cells down both sides, doors hanging open, straw, chains |
| `crypt` | raised vault, pillars, tombs along the walls with figures in niches above them |
| `altar chamber` | raised vault, a stepped dais, a dark altar with candles, a carving behind it, braziers, banners |
| `storeroom` | shelves, casks, crates, a table |
| `pillared hall` | raised vault, a forest of great pillars with torches |
| `forge` | a great forge on a low step in the middle of the room, its glow, ingots about it |
| `battle room` | raised vault, the corners filled to make it round, a ring of pillars, old weapons and bones |

A look needs a clear rectangle of floor of at least 3 by 3 squares; the raised vault (5 m in place of 3) needs
the rectangle to be all masonry. A room with a trap or a hazard keeps that besides its furniture.

### Secret doors

On the map a secret door is an `S` where a door's `D` would stand (the creator's **Secret door** tool,
key T). In the game its leaf is of the wall's own stone, with no planks and no plate. It is never locked.
Standing right in front of it the hero is told the wall sounds hollow, and the interact key pushes it in.

### Room events

`event:` lines in an area make things happen while the hero is in it. One line an event, its parts divided by
semicolons; the creator offers them in a list.

| event | what happens |
| --- | --- |
| `gravity; every 2 rounds; DEX 15 or 3d6` | the room turns over: a save, or the hero is thrown at the ceiling and takes the damage |
| `lightning; every round; DEX 12 or 3d6` | an arc leaps between two points of a ring about the middle of the room; whoever stands in its path saves or burns |
| `curse; CHA 15 or lose 1d6 xp` | each thing taken from the area's treasure: a save, or the loss. `curse; CON 13 or 2d6` harms instead |
| `dim; light burns 4 times as fast` | torch and lantern burn down faster here |
| `lock; DEX 21` | the doors into the area are locked and need this number. Each class opens it its own way (pick, force, knock) |
| `trap; DEX 15 or 1d6; the floor falls away` | a trap, sprung once a round after the hero has come in: a save or the hurt. With `every 3 rounds` it goes off again and again |

`every other round` and `every N rounds` set the pace (a round is 6 seconds). `until the treasure is taken` ends
an event when nothing of the area's treasure is left on the floor. Any other part is shown as the event's own
words when it happens. Events are read each time the game starts, like creatures and treasure.

**Caves.** Cave squares are hollowed out of living rock and carry the cave rock pictures. Stalagmites and
mushroom clusters (the cave models) stand by their walls. An encounter area with cave squares in it is never
furnished as a room.

**Water.** A square drawn as `W` (the creator's Water tool) is cave floor under a pool some 60 cm deep. It is waded
through; ways are planned round it where they can be.

**Lava.** A square drawn as `L` (the creator's Lava tool) is a pool of lava a step below the floor. Whoever
stands in it burns. Ways through the level are planned round lava and round pillars.

**Broken walls.** Where a masonry square meets a cave square with no wall drawn between them, the game
builds a wall broken through: a ragged hole with its stones fallen to both sides. Draw cave floor against a
room or a corridor to open it into the caves.

**Models and stonework.** The great pieces (throne, treasure heap, rack, cage, still, tomb, altar) are
models in `assets/props/` stood over a plain block of the same size; a missing model shows the block.
Dungeon masonry everywhere in the game carries pictures of stonework from `assets/textures/`:
`dungeon_wall.jpg` on upright faces, `dungeon_floor.jpg` on faces that look up, `dungeon_ceiling.jpg` on
faces that look down (1024 pixels square, tiling; a wall and floor picture covers 3 m, the ceiling 2 m).
Replace a file to change the look; `VX_SURF=0` shows the plain colours. Models and pictures were made
with 3D AI Studio.

**The same looks outside the mega dungeons.** The looks, models and pictures are not kept for mega dungeons:

- A rolled dungeon furnishes its rooms by what the dice made them: the boss sits in a throne room, treasure
  lies in a vault, captives in cells, a lone monster in a crypt, a laboratory or a torture chamber, and
  some empty rooms are storerooms or chapels.
- Cave rock everywhere carries `cave_wall.jpg` and `cave_floor.jpg`; caves hold stands of stalagmites and
  clusters of glowing mushrooms as models (`stalagmites.glb`, `shrooms.glb`).
- Dwarven masonry (the mines, and a mega dungeon of theme `mine`) carries `dwarf_wall.jpg`, with its bands
  of knotwork, and `dwarf_floor.jpg`. The mines have stone warriors in the gate hall, the Hall of Kings and
  the pillared halls (`statue.glb`), anvils (`anvil.glb`) and ore carts (`cart.glb`) at the forges.

The reference boards these follow are in `megadungeons/reference/`.

A level may have at most 200 by 200 squares; a mega dungeon at most 8 levels, and as many as fit above the
bottom of the world (about 55 m under the first hall).

**What is built into the world and what is not.** The levels, the areas' places and their kinds are built
when the world is made: changing them makes a new world. Who lives in an area, its gold, its things, its
name and its text are read from `mega.txt` each time the game starts: change them and play on in the same
world.

An area that is a clear rectangle of level floor is furnished like any room of its kind (a guard room's
table, a chest, a trap's plate). An area of any other shape (part cave, an L, with walls or steps inside)
gets light and, where it holds treasure, a chest, and nothing that needs a plain room.

## The examples

`megadungeons/forge-of-the-metallic-sisters/` is **fixed**: its head says `fixed: yes`, so every new world
holds it (the creator's "In every world" box). It takes the first dungeon of the land.

`megadungeons/crypt-of-death/` is the first true mega dungeon: the Crypt of Death (Raging Swan Press), four
levels and twenty keyed locations, written by `tools/make_crypt_mega.py`, which also says how the book's five
parts became four sheets. Not being fixed, it is one of those the seed picks among; while it is the only
one, every world holds it, under the second dungeon of the land. `--mega name` builds one package alone.
Its eight creatures that the rulebook's first three levels do not hold (flying skull, skull cloud, crystal
ooze, guardian statue, shadow gibberer, spider, bear, headless skeleton) are in the bestiary under their own
names, with the numbers of its key and models of their own: see [CREATURES.md](CREATURES.md).

A land with fewer dungeons than mega dungeons builds those it has room for and says which it left out
(`--sites`).

`megadungeons/examples/` is not read by the game unless `VX_MEGA` points at it.

- `examples/hollow-deeps/`: a stand-in of three large levels, written by `tools/make_example_mega.py`.
- `forge-of-the-metallic-sisters/`: the one-page adventure by K. Dionne (2026, for Shadowdark RPG), the first
  dungeon built from a real map and key. The map was traced by hand in `tools/make_forge_mega.py`; its rooms
  carry the key's creatures on their letters, treasure, a text of the room and the key's rulings as notes.
  Its own creatures are played by bestiary ones (`creature:` lines).

```
./voxelgame --seed 1337 --mega-test
```

## Trying it

```
./voxelgame --mega-check megadungeons/my-dungeon/mega.txt     what the file holds, or what is wrong with it
./voxelgame --seed 7 --sites                                  the saved mega dungeons, which one this seed takes, where it lies
./voxelgame --seed 7 --mega-test                              a quick land: only the ground over the mega dungeon, the hero in its first hall
./voxelgame --seed 7 --mega-test --mega-area 2.7              the same, with the hero in area 7 of level 2
./voxelgame --seed 7 --mega "hollow deeps"                    this mega dungeon whatever the seed would pick
./voxelgame --seed 7 --mega none                              a world without one
```

`--mega-test` builds in minutes where the whole island takes much longer; its world is kept apart
(`world_..._megatest`). `VX_BOT_SITE=50 --bot` walks the test hero from the abbey floor down the stair to the first hall and on through every level.
`VX_SITE_DEBUG=1 --sites` prints where each level lies and why an area was passed over.

A world with a mega dungeon is kept in a folder of its own (`world_<seed>_v<n>_g<code>`).

## What it does not do yet

- One stair between two levels: no second way down, no shafts, no levels above ground. A castle or tower
  theme hangs the levels under the castle or tower that stands there.
- The theme chooses between dungeon masonry and dwarven stone. Other stonework, set dressing and creatures
  made after the reference pictures are work done by hand for each mega dungeon.
- The bestiary holds the rulebook's creatures of levels 1 to 3 and those added for a mega dungeon (the Crypt
  of Death's eight). Stat blocks are not read from a package: any other creature of a key with its own
  numbers is played by one the game has (`creature:`) until it is added to `src/game/Bestiary.cpp` by hand.
- A trap is a `trap` event of its area: it is not a thing on a square, cannot be found or disarmed, and is
  sprung a round after the hero comes in. Doors are locked one in four by the seed, as on any map.
- A level cannot lie above the one before it, and pits, chasms and chimneys are not built: the Crypt of
  Death's chasm is a pool to wade, and its chimney is the stair between its levels.
- Which areas were cleared is not kept in a saved game.
