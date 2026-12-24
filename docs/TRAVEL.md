# Travel, random encounters and the town

Creatures have fixed homes in five kinds of place only: the castle, the towers, the dungeon under the abbey,
the caves and the dwarven city. Those are crowded. Everything met on the open land between them is rolled
while travelling, by the rules for overland travel and random encounters. The town is safe.

## The hexes

The land is divided into pointy-topped hexes 64 m across (`WorldInfo::hexes`, about 70 of them). Each has

* a **kind of country**: since the biomes (`docs/BIOMES.md`) this is the biome the hero stands in (plains,
  forest, mountains, swamp), with the River and Coast table mixed in at the water's edge. The hex's own terrain
  is only used by lands without a biome grid;
* a **danger level**, a d6 rolled per hex from the seed: 1 safe, 2-3 unsafe, 4-5 risky, 6 deadly.
  The hex the town stands in is always safe.

`--map land.bmp` draws the hexes with a dot at each centre: green safe, yellow unsafe, orange risky, red deadly.
The top right of the screen shows the country and danger where the hero stands, and the day and hour.

## The clock and the checks

The hours are those of the sky clock: with a day of 24 minutes an hour lasts a minute. The travel clock runs
while the hero is out on the open land and not in a fight. It stands still in the town, inside any of the
five kinds of place, and under any roof.

A check for a random encounter falls due every 3 hours in unsafe country, every 2 in risky and every hour in
deadly country. The check is a d6, and a 1 brings an encounter. Safe country is never checked.

So the open land is empty most of the time: in deadly country a band turns up about every six minutes of
walking, in unsafe country about every eighteen. (Until the land was made emptier the hours were counted by the
ground covered, four to a hex, about 3.6 seconds each, which brought a band every half minute or so.
`VX_TRAVEL_CLOCK=hex` brings that back.) Nothing else lives in the open: see "An empty country" in
`docs/BIOMES.md`.

## What is met

A d100 on the table of that kind of country (`src/game/Travel.cpp`, five tables). Then, as the rules say:

* **how many**: the dice on that line of the table;
* **how far**: d6, 1 close (about 5 m), 2-4 near (9 to 12 m), 5-6 far (20 to 27 m);
* **what it is doing**: 2d6, hunting, eating, nesting, at play, on guard or asleep. Hunters that are hostile
  come straight for the hero; the others notice the hero from nearer or farther, a sleeper only from a few steps;
* **how it takes to the hero**: 2d6 plus the hero's Charisma modifier, shifted by the alignment and the nature of
  the creature, gives its disposition, from friendly to aggressive (see Dispositions in `CREATURES.md`);
* **treasure**: half of all random encounters carry none.

The roll is shown on screen ("4 HOSTILE WOLF NEAR: HUNTING"). `VX_TRAVEL=1` prints every check and roll.

## What was bent

* The tables hold only the lines the game can show: creatures of levels 1 to 3 that are in the bestiary.
  Lines that call for a bigger creature, a storm, a trap or a landmark are rolled again. Where a line names
  prey, a mount or a prisoner the game has no model for, the party that faces the hero is kept (the gnolls
  without their rhino). 98-99, "roll twice and combine", is done as written.
* No more than 8 of one kind appear at once, whatever the dice say.
* The Charisma modifier is always added to the reaction roll (there is no talking yet).
* Close and near encounters appear behind the camera when there is room, so nothing pops into view at arm's length.
* The kind of country comes from the land, not from the hex terrain table; navigation checks, rations and
  getting lost are left out.

## The town

Every land has a walled town, 48 m square, with its gate toward the caves: a gatehouse, corner towers, a market
square with a well and stalls, an inn, a chapel, a smithy, a stable and some twenty cottages. The hero starts
(and rises again after dying) in the square. Inside the walls nothing notices or attacks the hero, no random
encounter is placed within 8 m of the walls, and the townsfolk and the watch cannot be harmed.

## The crowded places

`WorldInfo::encounters` lists where creatures live, with a site and a depth (see `docs/CREATURES.md`). The
castle is now a site of its own (yard and grounds 1, wall walk 2, the keep's hall 3), the dungeon and the caves
have a place in every room and tunnel, the towers two on every floor, and every place holds one more creature
than the bestiary's pick. Up to 72 creatures are alive around the hero at once (44 before),
and wandering bands have a count of their own (no new band while 16 wanderers are about) so that a crowded
stronghold nearby does not keep the road empty. `VX_TRAVEL_TEST=1` makes every check bring an encounter, for testing.
