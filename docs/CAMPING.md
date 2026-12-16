# Starting level, camping, food

## The level a hero sets out at

A single hero meets a land that was laid out for a party, so a new hero may begin at any level from 1 to 5.
On the selection screen `Up` / `Down` (or `W` / `S`) changes the starting level of the hero in front, and the
line under the abilities shows what the level brings. Everything is worked out as if the hero had earned the
levels in play:

* hit points: the first level's, plus one roll of the class's hit die for every level after it;
* talents: one roll on the class's table at levels 1, 3 and 5. Rolls that leave a choice (which ability, which
  spell to master) wait on the sheet, `P`, once the hero has set out;
* spells: what a wizard or priest of that level knows, by tier. The first spells are given, the others are
  picked on the sheet;
* bonuses that grow with level: the fighter's weapon mastery (+1 and half the level to attack and damage),
  the thief's backstab (one die and half the level in dice), the dice of magic missile and cure wounds;
* experience starts at 0 toward the next level. Gear and purse are those of any new hero.

Changing the level keeps the abilities as they were rolled; `R` rolls them again at the level shown. The
choice stays open until the hero earns the first experience. After that the selection screen says so, and
`N` pressed twice gives that hero up for a new one at the level shown. `--level N` still starts a test run
at any level without saving.

## Camping

`Z` out in the world, or `R` in the backpack, makes camp: the hero eats a ration, spreads a bedroll and lies
down, and eight hours pass in about a quarter of a minute while the sky turns. A rest that runs its eight
hours heals every wound and ailment, brings back spells lost to failed rolls, and mends ability scores that
hunger has worn down.

* **Danger.** Inside the town walls sleep is safe. Anywhere else the sleeper is checked for a random encounter
  as a traveller is: every three hours in unsafe country, every two in risky, every hour in deadly, a 1 on a
  d6. Below ground it is every two hours. What the check brings comes from the table of that country (or from
  the creatures of that place and depth, below ground), and it need not be hostile.
* **Interruption.** Whatever breaks the sleep (the check, a creature that has found the hero, a wound) asks a
  Constitution check against 12. Failed: the ration is gone and the rest gives nothing. Passed: when it is
  over the hero can lie down again by the bedroll (`Z`) and sleep the hours that were left, without another
  ration. Every further interruption asks the check again.
* **Getting up.** `Z` or a move key gets the hero up without a check; the hours left wait at the bedroll.
  Walking more than 30 m from it gives the rest up.
* **Light.** Under the sky there is light enough, even at night. Below ground a rest needs light, which is
  what the campfire is for: three torches (`F` in the backpack), eight hours, light to near distance, and it
  cannot be moved. A campfire burns only while someone stays near it: half a minute after the hero has gone
  further than near (9 m), it is out.
* Torches, lantern oil and the light spell burn down while the hero sleeps, by as much as the clock moved.

## Food

* A hero can go three days without a ration. Every day after that costs a point of Constitution (and the hit
  points that hang on it), and at 0 the hero dies. A rest that runs its course gives the points back. The
  screen says `HUNGRY` after two days and `STARVING` after three.
* `G` forages: one try a day, outside under the sky, an Intelligence check against 12 for one ration.
* Rations are eaten when making camp. The market in town sells them.

## Where a real-time game needed something else

* **Eight hours in sixteen seconds.** The night is shown, not skipped: creatures keep moving while the hero
  sleeps, and a check that brings an encounter stops the clock at that hour.
* **No check in the last hour.** The rules check "every N hours"; the game does not roll at the moment of
  waking, so deadly country is checked seven times in a night, risky three times, unsafe twice.
* **Half a minute for the fire.** The rule says a campfire lasts while someone remains near. A fight often
  carries the hero a few steps past near distance, so the fire is given 30 seconds before it dies.
* **The bedroll is not an item.** The rules list none; every hero has one when making camp.
* **Hunger by the sky clock.** A day lasts 24 minutes, so three days are 72 minutes of play; hours slept
  count too. A hero who dies is fed in town: hunger and its damage are gone at the respawn.
* **Foraging takes no time.** The rules say one ration a day with an Intelligence check and name no
  difficulty; the game uses the normal 12.
* Lost spells still also come back after 20 seconds (docs/STATS.md); the rest brings them all back at once.

## Test hooks

`VX_CAMP=1` the hero lies down a moment after the start and again after every interruption (`2`: lights a
campfire first). `VX_CAMP_MEET=H` forces an encounter after H hours of sleep. `VX_HUNGER=H` starts H hours
without food and counts hunger in scripted runs. With any of them, or `VX_TRAVEL=1`, `[camp]` lines are printed.
