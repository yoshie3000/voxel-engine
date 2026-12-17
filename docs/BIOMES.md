# Biomes and encounter areas

The land is divided two ways. By its terrain it falls into four **biomes**: plains, forest, mountains and swamp.
And it holds **encounter areas**, the places adventures happen in: the dungeon, the castle, the towers, the caves
and the mines. Who lives where is rolled on the rule book's random encounter tables, every encounter area has a
name from the rule book's adventuring site name table, and the name stands across the screen as the hero enters.

![The biomes of seed 7](biomes_seed7.png)

*`VX_MAP_BIOMES=1 ./build/voxelgame --seed 7 --map biomes.bmp`: plains yellow-green, forest dark green, mountains
grey, swamp violet. Each dark dot is a lair.*

`./build/voxelgame --seed 7 --sites` prints the biomes' shares of the land, the number of lairs and every
encounter area with its name, danger and table, in about a second.

## Biomes

The generator reads the biome off the land it has planned and stores it on a grid of 16 m cells
(`WorldInfo::biomes`, filled by `fillBiomes` in `src/world/WorldGen.cpp`).

| Biome | Where | Encounter table |
|---|---|---|
| Mountains | the ranges up to the foot of their aprons, the mountain over the dwarven gate, the cave hill | Mountain |
| Swamp | the fens | Swamp |
| Forest | the deep forests, and any country where trees cover more than about a quarter of the ground around a cell | Forest |
| Plains | all other dry land: meadow, heath, small copses | Grassland |

A cell within a few meters of a river, a lake or the sea is marked as waterside: there the River and Coast table
is used half the time. The hexes of overland travel (`docs/TRAVEL.md`) stay as they were and still carry the
danger level; the kind of country now comes from the biome the hero stands in.

Walking from one biome into another shows its name ("THE FOREST") with the danger of the hex below it.

### Lairs

The open country has residents now, not only what is met by the travel checks. Every hex that is not safe may hold
lairs: an unsafe hex has one on a 1-2 of a d6, a risky hex on a 1-4, a deadly hex always has one and a second on
a 1-3. Who lives in a lair is rolled on the table of the biome it lies in, with the numbers the line gives (at
most six are shown). What they are doing and how they take to the hero is rolled as for any random encounter
(2d6 activity, 2d6 + CHA reaction), so some lairs hold folk who leave the hero alone. Half carry no treasure.
A lair that has been cleared stays empty. Seed 7 has 574 lairs on its 3.8 square kilometers.

## Encounter areas

| Area | Name begins with | Encounter table | How it is filled |
|---|---|---|---|
| Dungeon (under the abbey) | Abbey, Barrow, Crypt, Monastery, Tomb, Temple, Dungeon, Necropolis, Shrine | Tomb or Ruins, as rolled | room by room (`docs/SITES.md`) |
| Caves | Caves, Warrens | Cave | room by room |
| Towers | watchtower: Tower, Ruin. Keep: Keep, Fortress. Spire: Tower, Citadel | Ruins | room by room |
| Castle | Castle | Ruins | its guard posts; wandering monsters by crawling rounds |
| Mines (the dwarven city) | Mines, Tunnels | Deep Tunnels | its posts, level by level; wandering monsters by crawling rounds |

**Names.** Three d20 on the name table; the first is rolled again until it shows a word that suits what stands
there. No two areas of a land share a name. The castle and the mines also get a danger level (d6: 1-3 unsafe, 4-5
risky, 6 deadly), as the rolled sites always had.

**Residents.** A room or a post rolls a few times on the area's table and keeps the creature that fits the
room's details and its depth best (deeper rooms prefer the higher level creatures of the table). Above ground,
at the castle and on a tower's floors, one roll in three is made on the table of the biome around the area: a
tower in a swamp holds swamp things too. Roosts under high roofs keep the bestiary's flyers, and where a table
holds nobody who fits a room, the bestiary's choice for that depth stands in.

**Wandering monsters.** The castle and the mines are now checked like a rolled site: every third, second or
every crawling round by danger, a 1 on a d6 brings a roll on the area's table. At the castle one band in three
comes in from the country outside (the biome's table).

**On entering** the area's name is shown large across the upper part of the screen with its kind and danger
below, and stays in the top right corner while the hero is inside.

## Several of a kind

The island holds **three dungeons, four cave systems and two mines** (and, as before, one castle and some two
dozen towers). Each is an encounter area of its own, with its own name, danger level, rooms and residents:

- **Dungeons.** Every dungeon lies under its own abbey ruin, entered by the stair in the chancel. The dice are
  rolled apart for each, so one may be a small tomb and the next a ruin of twelve rooms on three levels.
- **Cave systems.** Every system has a hill of its own with a timbered mouth. The first is the one the road from
  the town leads to; a track runs from the nearest road to each of the others.
- **Mines.** The second dwarven city has its gate in the flank of another range (or, where no range offers a
  place, under a mountain of its own). The two share one plan of halls; who lives there is rolled apart.

They keep well apart: about 400 m and more between two cave hills or two abbeys, 700 m between the two gates.
A smaller test land (`VX_REGIONS`) takes as many as fit; the full island always has them all.
`--sites` lists them, and `--map` marks cave mouths (purple), abbey doors (red) and mine gates (yellow).

## Choices made here

1. The castle uses the Ruins table. The book's Castle District table describes a living city quarter (tax
   collectors, playwrights, nobles), which does not suit a fortress held by monsters.
2. The dwarven city is "the mines" and uses the Deep Tunnels table, the type the site rules had kept free.
3. Heath (the old moor) counts as plains, not swamp.
4. Small woods count as plains: a wood has to be about 50 m across before the country around it is forest.
5. The River and Coast table has no biome of its own; it is mixed in at the water's edge.
6. The castle is always named "Castle of the ...", and towers no longer take the castle words of the table.
7. Lair numbers per hex are the game's own; the book only gives the danger level and the tables.
8. The second mine repeats the halls of the first (the dwarven city is laid out by hand, not by dice).
9. The number of towers did not grow with the land.

## Test switches

| Switch | What it does |
|---|---|
| `VX_AREAS=1` | logs every name shown, and the round checks in the castle and the mines |
| `VX_BOT_SITE=n` with `--bot` | the test walker goes into cave system n (1 to 3), dungeon n - 10 (11, 12) or mine n - 20 (21); the first of each kind are `--bot`, `--bot dungeon`, `--bot city` |
| `VX_GEN_ONLY="x,z,r;x,z,r"` | builds only the land round the given places (set it when the world is built) |
| `VX_SITE_TEST=1` | every round check in a site, the castle or the mines brings wandering monsters |
| `VX_CREATURES=1` | logs who is put at each lair, post and room |
| `VX_NO_LAIRS=1` | generates a land without lairs (set it when the world is built) |
| `VX_MAP_BIOMES=1` with `--map` | the biome map above |
