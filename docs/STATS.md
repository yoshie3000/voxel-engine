# Character statistics

The four heroes and the creatures run on a lean old-school tabletop rule set, implemented in code
from the rules' mechanics (`src/game/Stats.*`, game hooks in `src/game/HeroStats.cpp`, checks in
`tests/stats_test.cpp`). Press **P** in the game for the character sheet.

## What follows the rules

| Rule | In the game |
| --- | --- |
| Six abilities, 3d6 each, modifier from -4 (3) to +4 (18) | Rolled per hero. `R` on the selection screen rolls a level 1 hero again |
| Hit die per level: fighter d8, priest d6, thief d4, wizard d4 | One die is rolled at every new level |
| Armor class: leather 11 + DEX, mail 13 + DEX, plate 15, shield +2, none 10 + DEX | Knight wears plate, priest mail and shield, thief leather, wizard a robe |
| Attack: d20 + modifier must reach the target's armor class; 1 misses, 20 doubles | Every sword stroke, arrow and creature attack rolls; a miss shows as grey sparks |
| Melee uses STR, ranged DEX, daggers the better of the two | Same |
| Fighter weapon mastery: +1 and half level to attack and damage | With the sword |
| Thief backstab: one extra weapon die, plus one per two levels, on an unaware target | Replaces the old triple damage |
| Casting: d20 + INT (wizard) or WIS (priest) against 10 + spell tier | Fire bolt is tier 1 with the better of two rolls, fireball tier 3, healing tier 1 |
| Healing: 1 + half level d6 | The priest's Q |
| Turn undead: undead roll d20 + CHA against the prayer's roll; fail and flee five rounds, fail by 10 and crumble if not above the priest's level | Cast together with the healing prayer |
| Level up at level x 10 experience, which then resets to 0; highest level 10 | Same |
| A talent at levels 1, 3, 5, 7, 9, rolled on 2d6 on the class table; 12 = any talent or two ability points | Results with a choice wait on the sheet: press 1 to 6 |
| Experience comes from treasure: poor 0, normal 1, fabulous 3 | Creatures drop a pouch; walk to it |
| A creature's treasure table follows its level; roaming creatures carry treasure half the time | Goblins, skeletons and bats 50%, the troll in its lair always |
| Creature statistics (level, hit points, armor class, attack bonus, damage dice, ability modifiers) | Goblin, skeleton, troll and giant bat entries; the troll regenerates 2d6 a round unless burned |

One hit point on the sheet is 10 hit points in the engine, and a round is 6 seconds.

## Where a real-time game needed something else

- **Starting hit points**: a full hit die plus 4 plus the CON modifier, instead of one rolled die. Blows
  land several times a second here; `kStartHp` in `Stats.h` sets the 4.
- **Ability scores**: the best of the six rolls is moved to the class's main ability.
- **Failed spells** are lost for that cast only (the cooldown is the price), not until a rest. No spell mishaps or penance.
- **Fireball** grows from 2d6 to the full 4d6 at level 5, the level a wizard would learn it. The knight's
  fireball stays 2d6 and needs no roll.
- **Talents without a real-time meaning** are replaced: the thief's initiative talent makes her 6% faster
  on foot, the wizard's magic item makes Q ready 15% sooner, an extra spell adds a die to the fireball.
- **Treasure** is value only: gold is counted, items are not usable yet. The finds are this game's own
  list with the same spread of values. No gear slots, ancestries, backgrounds, alignment or luck tokens.
- **Death** is a respawn, and the hero keeps levels and treasure. Heroes are saved in `heroes.sav`.
- **The troll** makes one attack per swing (claw, sometimes the bite) instead of three a round.

## Options

`--new-heroes` rolls fresh characters, `--level N` starts a test run at level N without saving,
`--sheet` opens the sheet at start. Benchmark, bot and screenshot runs use fixed dice and never touch the save.
