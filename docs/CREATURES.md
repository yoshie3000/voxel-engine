# Creatures

The game holds every creature of levels 1, 2 and 3 of the rule set the heroes use: 86 of them (19, 34 and 33).
Which ones you meet depends on how deep you are.

## Depth decides what you meet

The land lists places where creatures may be met (`WorldInfo::encounters`, filled by `worldgen::fillSpawns`).
Each place has a **tier**:

| Tier | Where | What lives there |
|------|-------|------------------|
| 0 | open land | mostly level 1 near where the hero sets out, level 2 and 3 farther away |
| 1 | first dungeon level, upper caves, ground floor of a tower, first level of the city | level 1 only |
| 2 | one level deeper or one floor higher | level 2, with some level 1 |
| 3 | the next | level 3, with some level 2 |
| 4+ | below that | level 3, in larger bands |

A place also says what kind of site it is (land, dungeon, cave, tower, city) and whether it has water, a high
ceiling, a large room or a forge. Creatures have habitats, so pirates are not met in the dwarven city and
fish are only met in water. `rpg::pickEncounter` makes the choice from the seed and the place alone, so a
place holds the same creatures every time you come back until you clear it.

Places are filled when the hero comes within about 45 m and emptied again beyond about 70 m, and never more
than 44 creatures are alive at once. That keeps the cost of creatures the same however large the land is.
A banner names the level when you change depth.

## How the creatures are made

Nobody carved 86 models by hand. `CreatureModels.cpp` has a builder for each body plan (upright, four-legged,
two-legged runner, winged, many-legged, serpent, ooze, plant, swarm, fish, light), and each creature is a
handful of measures, materials and features given to one of them. All models are built in 2.5 cm voxels for
the distance and 1.25 cm voxels for close up, on worker threads at start-up (about half a second).
`Creatures.cpp` draws and animates each plan.

`--gallery` lines them all up behind the heroes, one row per level. `VX_GALLERY=NAME` shows one alone (`VX_GALLERY_AT=x,z` stands the row on the open ground there),
`VX_CREATURES=1` prints triangle counts and every encounter as it is placed.

## Dispositions

Every creature has a disposition toward the hero, and each has a distance within which it attacks a hero it sees:

| Disposition | Attacks within | What it does until then |
|---|---|---|
| aggressive | 22 m | nothing: it comes as soon as it sees the hero |
| hostile | 15 m | goes about its business |
| territorial | 8 m | from 13 m on it faces the hero and gives warning; it stays if the hero does |
| neutral | only when struck | watches the hero and backs away from one who comes close |
| friendly | only when struck | watches the hero |

One roll of 2d6 plus the hero's Charisma modifier stands for a whole band, and is the same on every return to a
place. The creature's alignment (from the rulebook) and nature shift it:

| | Shift |
|---|---|
| lawful / neutral / chaotic | +3 / -1 / -4 |
| hunting beasts / vermin / gentle creatures | -2 / -1 / +4 |

3 or less is aggressive, 4-6 hostile, 7-8 territorial, 9-10 neutral, 11 and more friendly. Gentle creatures (horses,
camels, fairies, centaurs, mushroomfolk, pegasi) are never worse than territorial. The undead and fiends are always
aggressive; oozes, plants and guardians (animated armor, statues, scarecrows) always hostile. So of 36 rolls an orc
attacks on sight in 33, a wolf in 30, an apprentice in 21 and a guard in 3 (at Charisma +0).

What a creature is doing changes the distances: a sleeper notices the hero at a quarter of them, one on guard from
farther. Those that lie in wait keep their short distance (statues 4.5 m, ambushers 8 m). Once one of a band is struck,
or a territorial band is crowded, all of it fights. In a site, masters, their guards and the keepers of a treasure are
never better than hostile; captives and the wounded are friendly; a mega dungeon's key has the last word.
The name and disposition stand over a band that watches the hero without attacking.

`VX_CREATURES=1` prints when a creature warns or attacks and from how far. `VX_BAND="WOLF,4,18,2"` puts four wolves
18 m in front of the hero; the last number is the disposition (0 friendly to 4 aggressive), or leave it out to roll.

A swing of a weapon is one attack on one creature: the one it is aimed at most directly within reach, and never a
peaceful one while a foe is in reach. Spells and burning oil still strike an area.

## What follows the rules and what was bent

Followed: level, hit points, armor class, attack bonus, damage dice, number of attacks, ability modifiers,
undeath, and alignment.
A creature's attack is a d20 roll against the hero's armor, as before.

Bent to suit a real-time game where one hero fights alone:

- **Deadly poison** does not kill outright. A failed Constitution check means damage over six seconds.
- **Paralysis and sleep** last a second or two, not rounds, and cannot strike twice within eight seconds.
  Pain wakes a sleeper.
- **Turning to stone** stiffens the limbs (slow); only a second failure while stiff locks them for a moment.
- **Life drain and strength drain** halve the hero's damage for a while instead of lowering scores for good.
- **Only harmed by silver or magic** became half damage from plain weapons. The priest's hammer counts as blessed.
- **Charm songs** pull the hero's feet toward the singer for a few seconds.
- **Darkness** smothers the hero's lights for seven seconds.
- **Latching on** is bleeding for four seconds.
- **Swallowing, shape changing, spell lists and speech** are left out. Spell casters throw a bolt.
- Two attacks a round became a shorter pause between blows.
- Creatures of the water never leave it and only go for a hero who wades in.

## Creatures a mega dungeon brought

After the rulebook's 86 the table holds creatures made for a mega dungeon, with the numbers of its key. They
have no habitat, so they are met only where a map or its wandering table names them.

| Creature | LV | HP | AC | Attack | What is special, and how the game plays it |
| --- | --- | --- | --- | --- | --- |
| Flying skull | 1 | 3 | 12 | bite +1 (1) | undead, flies |
| Skull cloud | 2 | 10 | 12 | batter and bite +2 (1d6) | undead, flies; a swarm of skulls that thins as it is hurt. It never lies in wait |
| Crystal ooze | 2 | 9 | 11 | tentacle +2 (1d6) | swims, fire does nothing. Corrosive: three times in six a blow pits the hero's armour, 1 worse armor class for a minute (the key dissolves plain metal for good) |
| Guardian statue | 2 | 11 | 15 | morningstar +3 (1d6) | stands like a statue until the hero is close |
| Shadow gibberer | 3 | 11 | 12 | death bite +2 (1d4) | undead, flies. Life drain: the bite halves the hero's damage for a while (the key lowers Strength, death at 0). Gibbering: WIS 12 or frozen for a moment (the key's table of random actions is not played) |
| Spider | 0 | 1 | 11 | 2 bites +1 (1) | climbs; poison, CON 9 or 1d4 more over a few seconds |
| Bear | 5 | 25 | 13 | 2 claws +4 (1d8) | climbs. Crush: a second claw landing right after the first deals one more die |
| Headless skeleton | 2 | 11 | 13 | club +1 (1d6) | undead; the key gives it no block of its own, so it has the skeleton's numbers without the bow |

Being immune to morale checks changes nothing: the game has no morale checks. Their models were made with 3D
AI Studio like the others (`tools/characters/creatures/` holds the joints and parts files they were rigged with).

The numbers are in `src/game/Bestiary.cpp`, checked by `voxel_stats_test`.
