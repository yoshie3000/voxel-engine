# Hexes, points of interest and settlements by the rule book

The open country, the settlements on it and the dice of the encounter areas follow three spreads of the rule
book: "Shadowdark Maps" (pages 130 and 131), "Overland Hex Maps" (132 and 133) and "Settlement Maps" (134 and
135). The same seed always gives the same land. `./build/voxelgame --seed 7 --sites` prints every die.

## Hexes (pages 132 and 133)

The land is laid over with hexes 64 m across. For each hex on land:

* **Danger**: a d6. 1 safe, 2-3 unsafe, 4-5 risky, 6 deadly. It sets how often random encounters are checked
  (`docs/TRAVEL.md`).
* **Point of interest**: a d6; on a 1 the hex holds one. A d20 says what stands there and a second d20 what has
  become of it. A disaster rolls a d8 on the cataclysm table.
* **Terrain is not rolled.** The hex terrain table and the "new hex" table are left out: the country is made when
  the map is made (from the seed, or from a world map you draw).

| d20 | what stands there | in the game |
| --- | --- | --- |
| 1 | small tower | one of the land's towers (watchtower or spire), an encounter area of its own; only one such hex in four has it standing |
| 2 | fortified keep | one of the land's keeps, an encounter area of its own; one such hex in four |
| 3-4 | natural landmark | a great standing rock with lesser stones about it |
| 5 | temple | a roofed hall on a platform with an altar |
| 6 | barrow mounds | three grassed mounds with stone doors |
| 7-11 | village, town, city | left out: a map's settlements are set for themselves (below) |
| 12 | ravine | a cut through the ground with a way down |
| 13-14 | monster nest | a ring of thorn and bone |
| 15 | hermit's abode | a hut with a fire |
| 16-17 | cave formation | a rock outcrop with a hollow |
| 18 | ancient dolmens | capstones on uprights |
| 19 | barbarian camp | tents in a palisade round a fire |
| 20 | holy shrine | a small shrine with a lamp |

What has become of it (the second d20) changes the place: a disaster or "abandoned and in ruins" breaks what
stands there and empties it; an invader, a siege, residents on guard, a cult, a self-titled king, a tomb, a
sorcerer or an age-old guardian put one to three lairs on the spot (their creatures are rolled on the country's
encounter table as any lair's are); an oracle is a peaceful figure; a door to another plane is a glowing stone
arch; a great treasure lies hidden on the spot and is found by walking to it. A sleeping dragon and a circle of
wizards are told in the name only. The place and its fate are shown across the screen as you reach it, and the
biome map (M) names the points of interest of the country you are in.

The land is meant to feel empty, so towers are rare: of the hexes whose dice show a small tower or a keep, one in
four has it standing (seed 7: 9 towers where there were 43). The others stay bare, and no land has fewer than three.

A point of interest needs ground to stand on: a hex that is all water, cliff, road or somebody's doorstep loses
its roll ("found no ground" in `--sites`). On seed 7 the full land has 2131 hexes, 295 of them rolled a point of
interest and 192 have one (the others found no ground, or are tower hexes left bare).

## Settlements (pages 134 and 135)

Every land gets **three settlements** besides the walled town the heroes start in (`VX_SETTLEMENTS=0..6` sets
another number). The planner finds each a level site near open country, well away from the others and from the
encounter areas, and a road leads from the road net to its gate. Each is then rolled:

* **Kind**: d6. 1 village (3d4), 2-3 town (4d4), 4-5 city (6d6), 6 metropolis (8d8).
* **Districts**: one for each die, by the number it shows: 1 slums, 2 low district, 3 artisan district, 4 market,
  5 high district, 6 temple district, 7 university district, 8 castle district. The district with the highest die
  is the seat of government and flies the flag.
* **Points of interest**: 1d4 to a district, each a d6 on that district's table (taverns, shops, temples, the
  watch, guildhouses, graveyards, the wizard's tower, the castle ...). Each is built as a building of its kind
  with a sign.
* **Alignment**: d6. 1-3 lawful, 4-5 neutral, 6 chaotic. A lawful or neutral settlement is safe ground like the
  first town. A chaotic one is not: random encounters are checked there as in risky country.
* **Name**: a d8 on the name table for villages, towns or cities. The first town takes its name from the town
  column too.

In place of dice dropped on a sheet, the dice are laid on a street grid: blocks of 22 m with streets between
(2 by 2 blocks for a village or a town, 3 by 2 for a city, 3 by 3 for a metropolis). A village is open, with
earth streets; the others stand in a wall with one gate. Townsfolk and the watch walk the streets, and the
keepers of an inn, temple, smithy, fighting school and market serve where the dice put such a house.

The hex a settlement stands in still rolls what has become of it. A disaster or "abandoned" leaves the place
standing empty and unlit.

## Encounter areas (pages 130 and 131)

Dungeons, caves and towers were already rolled room by room (`docs/SITES.md`). The castle and each of the
dwarven mines now get the same dice: a d6 for size (5, 8 or 12 d10), a d6 for danger, and for every d10 the room
table (empty, trap, minor hazard, solo monster, NPC, monster mob, major hazard, treasure, boss) with its two
detail dice. Their halls are built by their own plans, so the dice are laid on the area's posts: the first die
at the post nearest the way in, the highest die (the master of the place, with the hoard) on the deepest one,
the rest spread well apart. A post that took a die holds what the die says; the posts left over keep their
garrison. The area's title shows its size beside its danger.

## Where the game departs from the book

1. Terrain is never rolled (asked for). A cataclysm is named, and ruins the place, but does not reshape the hex.
2. Villages, towns and cities that the hex d20 shows are left out, so a land has exactly its set number of
   settlements. Small towers and keeps the dice show become full towers with rooms.
3. A settlement's dice are laid on a street grid, not dropped.
4. Nothing is built for the castle's and the mines' room dice: a trap is an unseen plate, a fall or dark water
   becomes the next thing on its table, treasure appears as pouches.
5. Found treasures and entered places are not kept in saved games yet.

## Drawn world maps

A world map (`docs/WORLD_MAPS.md`) marks a settlement with `S` (up to 6); `settlement 2: name = Low Ford;
kind = village` names one or sets its kind (village, town, city, metropolis). A map without any `S` gets three
where the planner finds room. `tools/world_creator.html` has the mark and the kind.

## Testing

* `--sites` lists the town's name, each settlement with its districts and dice, every hex's point of interest,
  and the dice of the castle and the mines.
* Unit tests: `./build/voxel_stats_test` ("overland checks").
* `VX_SETTLEMENTS=n`, `VX_NO_POIS=1`, `VX_NO_AREA_DICE=1` switch the parts off. `VX_TRAVEL=1` logs settlements
  and points of interest as the hero reaches them.
