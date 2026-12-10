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

`--gallery` lines them all up behind the heroes, one row per level. `VX_GALLERY=NAME` shows one alone,
`VX_CREATURES=1` prints triangle counts and every encounter as it is placed.

## What follows the rules and what was bent

Followed: level, hit points, armor class, attack bonus, damage dice, number of attacks, ability modifiers,
undeath, and who is peaceful until struck (the rules' lawful and neutral folk and the grazing beasts).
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

The numbers are in `src/game/Bestiary.cpp`, checked by `voxel_stats_test`.
