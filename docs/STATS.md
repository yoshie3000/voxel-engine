# Character statistics

The four heroes and the creatures run on a lean old-school tabletop rule set, implemented in code
from the rules' mechanics (`src/game/Stats.*`, game hooks in `src/game/HeroStats.cpp`, checks in
`tests/stats_test.cpp`). Press **P** in the game for the character sheet.

## What follows the rules

| Rule | In the game |
| --- | --- |
| Six abilities, 3d6 each, modifier from -4 (3) to +4 (18) | Rolled per hero. `R` on the selection screen rolls a new hero again. `Up` / `Down` there sets the level it starts at, 1 to 5 (see [CAMPING.md](CAMPING.md)) |
| Hit die per level: fighter d8, priest d6, thief d4, wizard d4 | One die is rolled at every new level |
| Armor class: leather 11 + DEX, mail 13 + DEX, plate 15, shield +2, none 10 + DEX | Knight wears plate, priest mail and shield, thief leather, wizard a robe |
| Attack: d20 + modifier must reach the target's armor class; 1 always misses, 20 always hits | Rolled when a blow, arrow or creature attack reaches its target in the world; a miss shows as grey sparks |
| Damage: the weapon's or creature's dice plus bonuses; a 20 doubles the dice, not the bonuses | Sword and longbow d8, one-handed hammer d6, daggers, shortbow and staff d4; creatures use their own dice |
| Every roll is shown | The dice log at the lower right lists each d20, its bonus, the armor class it met and the damage dice |
| Melee uses STR, ranged DEX, daggers the better of the two | Same |
| Fighter weapon mastery: +1 and half level to attack and damage | With the sword |
| Thief backstab: one extra weapon die, plus one per two levels, on an unaware target | With dagger or arrow. The BACKSTAB tile lights when a foe near you has not noticed you |
| Thief's skill at hiding: the better of two dice | Key 2, HIDE: Dexterity against 12 (one die against 15 while a foe watches). Unseen for five rounds or until you strike or are hurt |
| Fighter's grit: the better of two dice on Strength checks against a force | Applies to every Strength check a creature's grab, web or throw asks for |
| Oil flask: covers a close area, 1d4 a round for four rounds | The knight's key 1 |
| Casting: d20 + INT (wizard) or WIS (priest) against 10 + spell tier | Every spell on the hot bar. A 20 doubles one number of the spell |
| A failed casting loses the spell until a rest | Lost for 20 seconds (`kRest`); the tile turns red and counts down |
| A wizard's 1 is a mishap | Eight of the table's results: explosion, the spell turns on you, mind wound, another spell lost, lights out, a scream, a glow that helps foes hit, a faltering tier |
| A priest's 1 needs penance: a sacrifice by tier (5, 20, 40 gp) | Taken from the gold found as soon as there is enough; until then the spell stays lost |
| Spells known by level and tier | From the class tables. The first ones are given (magic missile, burning hands, light; cure wounds, light, and turn undead for every priest); later ones are chosen on the sheet |
| Focus spells: a casting roll every round and whenever hurt, one at a time | Acid arrow, hold person |
| Turn undead: undead roll d20 + CHA against the casting roll; fail and flee five rounds, fail by 10 and crumble if not above the priest's level | Its own key |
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
- **Actions**: the rules give one action a round. Here a weapon swings as fast as its animation and every spell
  has a short time before it can be tried again (`recast` in the spell table of `Stats.cpp`).
- **A rest** is 20 seconds: the game has no camp. A mind wound keeps a spell away for three minutes.
- **Distances**: near is 9 m, close 2.2 m; a fireball burns everything within 3.6 m of where it lands.
- **Your own fireball** still weakens with distance for you, so a blast at your feet is not certain death.
- **Talents without a real-time meaning** are replaced: the thief's initiative talent makes her 6% faster
  on foot, the wizard's magic item makes spells ready 15% sooner.
- **The priest's hammer** is one-handed (d6), because the other arm carries the shield.
- **Mage armor** sets armor class 14 as written; talents that raise armor class still add to it.
- **Treasure** is value only: gold is counted, items are not usable yet. The finds are this game's own
  list with the same spread of values. No gear slots, ancestries, backgrounds, alignment or luck tokens.
- **Death** is a respawn, and the hero keeps levels and treasure. Heroes are saved in `heroes.sav`.
- **The troll** makes one attack per swing (claw, sometimes the bite) instead of three a round.

## The hot bar

Number keys use what is on the bar at the bottom of the screen; `Q` is the first tile (the wizard's second, the
priest's healing). A tile shows its recast time filling, turns red while the spell is lost, green while it is at work.

| Spell | Tier | What it does here |
| --- | --- | --- |
| Magic missile (wizard) | 1 | A bolt at the foe under the crosshair, 1d4, always the better of two casting dice. Left click casts it |
| Burning hands (wizard) | 1 | 1d6 to all within close reach; what burns in front of you catches fire |
| Light (both) | 1 | Bright light for an hour of real time: on a surface within arm's reach if you look at one, else on you |
| Mage armor (wizard) | 1 | Armor class 14 for ten rounds, 18 on a 20 |
| Sleep (wizard) | 1 | The living of level 2 or less within near fall asleep until hurt |
| Acid arrow (wizard) | 2 | 1d6 when it lands and every round while focus holds |
| Mirror image (wizard) | 2 | Half your level in doubles; each takes one attack |
| Misty step (wizard) | 2 | Teleport to the place you look at, within near |
| Hold person (wizard) | 2 | A two-legged creature of level 4 or less cannot act while focus holds |
| Fireball (wizard) | 3 | 4d6 to all in the blast |
| Lightning bolt (wizard) | 3 | 3d6 to all in a straight line |
| Turn undead (priest) | 1 | See above |
| Cure wounds (priest) | 1 | 1 + half level d6 healed |
| Holy weapon (priest) | 1 | Five rounds: +1 to hit and damage, and the hammer counts as magic |
| Shield of faith (priest) | 1 | +2 armor class for five rounds |
| Smite (priest) | 2 | 1d6 to the foe under the crosshair within near |
| Cleansing weapon (priest) | 2 | Five rounds: +1d4 fire on each blow, 1d6 on undead |
| Bless (priest) | 2 | A luck token: your next failed roll is made again |
| Mass cure (priest) | 3 | 2d6 healed |

Not in the game yet: spells of tiers 4 and 5, the spells that do not fight or light (charm, detect magic and the
like), learning from scrolls, morale checks for creatures, and the death timer (death is still a respawn).

## Options

`--new-heroes` rolls fresh characters, `--level N` starts a test run at level N without saving,
`--sheet` opens the sheet at start. Benchmark, bot and screenshot runs use fixed dice and never touch the save.
`VX_DICE=1` prints every line of the dice log to the terminal.
