# The town's services

Five people inside the walls serve the hero. Each stands at their work, and a painted placard hangs in front
of the place:

| Placard | Place | Keeper | What they offer |
|---|---|---|---|
| a foaming tankard | the inn, on the square | the innkeeper, behind the counter | a meal and a bed; carousing |
| a gold sun cross | the temple (the church tower's door) | the priest, before the altar | healing; cleansing |
| hammer and anvil | the smithy, behind the market stalls | the smith, at the anvil | armor, shields, arrows |
| crossed swords | the fighting school, first house on the gate street | the master-at-arms | lessons |
| a pair of scales | the market stalls | the merchant, behind the middle stall | gear to buy, treasure to sell |

**Talking to them.** Walk up to a keeper and look at them: a line under the crosshair says who they are. A left
click, a right click or `E` then talks to them instead of striking or shooting, and opens their screen. On the
screen click a line, or press its number (`Up` / `Down` and `Enter` work too). `Esc` or `B` closes it. The
merchant opens the backpack with the market beside it, as `B` does anywhere in town.

The townsfolk in the streets carry no weapons. The watch at the gate keeps its spears.

## The inn

* **A meal and a bed for the night, 5 sp.** Eight hours of safe sleep, as a rest inside the walls always was,
  but it takes no ration from the pack. Every wound and ailment is healed and lost spells come back.
* **Carousing** turns coin into experience, by the rulebook's table. Pay for the event, then a d8 plus the
  event's bonus says what came of it:

  | Cost | Event | Bonus | Days |
  |---|---|---|---|
  | 30 gp | a night of drinking | +0 | 1 |
  | 100 gp | a day and a night | +1 | 1 |
  | 300 gp | two days of taverns | +2 | 2 |
  | 600 gp | a three-day voyage | +3 | 3 |
  | 900 gp | a weeklong bender | +4 | 7 |
  | 1,200 gp | a ten-day fete | +5 | 10 |
  | 1,800 gp | two legendary weeks | +6 | 14 |

  The outcome gives 2 experience on a 1 or 2, 3 on 3 to 5, 4 on 6 to 8, 5 on 9 to 12 and 6 on 13 and up. Some
  cost a share of all the coin carried (20% and one to four days in the stocks on a 2, 15% on a 3, 10% on a 4
  or 5, 5% on a 6). An 8 or a 10 brings a luck token (a failed roll made again; three at most are kept). A 13
  brings an item from the top of the treasure table (80 to 100), a 14 or more one from the very top (90 to
  100) if a Dexterity check against 12 gets the hero away with it. The days pass on the game's clock.

## The temple

* **Healing, 5 gp.** Every wound is closed at once (and those of the party standing near).
* **Cleansing, 20 gp.** Poison, sickness, weakness and the Constitution lost to hunger are lifted.

## The smithy

Armor at the rulebook's prices, for those who may wear it: the fighter and the priest anything, the thief
leather and mithral chainmail, the wizard nothing.

| Armor | Price | Armor class | Gear slots |
|---|---|---|---|
| leather | 10 gp | 11 + DEX | 1 |
| chainmail | 60 gp | 13 + DEX | 2 |
| plate mail | 130 gp | 15 | 3 |
| mithral chainmail | 240 gp | 13 + DEX | 1 |
| mithral plate | 520 gp | 15 | 2 |
| shield | 10 gp | +2 | 1 |

Armor class now comes from what is in the pack: the best armor there that the calling allows, and a shield
for fighter and priest. The starting outfits give the same numbers as before. The smith takes the armor that
is taken off for half its price. He also sells arrows, twenty for 1 gp.

## The fighting school

The master-at-arms teaches skills by the rulebook's learning rule: a day of instruction, then an Intelligence
check against 18. A failed try makes the next one easier (15, then 12, then 9). A lesson learned stays with
the hero.

| Lesson | What it gives |
|---|---|
| woodcraft | foraging for food: the better of two dice |
| field surgery | first aid for a dying comrade: the better of two dice |
| campcraft | the Constitution check when a rest is broken: the better of two dice |

## Where the game leaves the rulebook

The rulebook gives the carousing table, the learning rule and the price of every piece of armor. These parts
are the game's own:

* the price of a bed (5 sp; the rulebook prices a standard meal at 1d6 sp and lodging not at all);
* the temple's healing and cleansing and their prices (the least and the second sacrifice value of the
  priest's penance table);
* the three lessons and the fee of 10 gp a try (the rulebook leaves both to the game master);
* the smith's part exchange at half price;
* carousing: allies, enemies, debts and the tavern that bars its door are told but have no effect yet; a
  party's leader pays and rolls, and the others share the experience; the days in town heal as rest does.
  A luck token is not kept between sessions.
* There is no repair, because the rules have no wear on gear.

## Test switches

`VX_SERVICE="inn:2;temple:1;smith:1;trainer:1"` talks to the keepers named at the start of a run and chooses
the rows listed (counted from 1, several with commas); the last screen stays open for a screenshot.
`VX_GOLD=500` fills the purse first. `VX_TOWN=1` prints what is done as `[town]` lines.
