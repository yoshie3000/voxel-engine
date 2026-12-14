# Full party and fights in turns

## The party

On the selection screen `T` switches between setting out alone and the full party (`--party` on the command
line). With the full party all four heroes enter the land. The one in front on the selection screen leads; the
others walk where the leader walked, a few steps behind.

* `H` hands the lead to the next hero, where they stand. Sheet (`P`), backpack (`B`), hot bar and light are
  always those of the hero being led: each hero carries their own pack, purse, arrows and spells.
* A torch or lantern stays in the hand of whoever lit it.
* Treasure gives its experience to all four (the rules award it to the party). The gold and the thing itself
  go to the hero who picked it up.
* A night's rest (`Z`) heals everyone.
* The panel on the left shows the four heroes, their hit points and who leads.

Alone, the game is as it was: one hero and fights in real time.

## A fight

A fight begins when a creature has seen the party and means harm, or when the party strikes one. The action
stops, the camera rises behind the heroes and looks down at about 55 degrees, and the fight is played in
turns until one side is down or the fight breaks off.

**Initiative.** Everyone makes a Dexterity check (d20 + Dexterity modifier). The foes make one check
together, with the best Dexterity modifier among them. The highest result takes the first turn, and the
turns then go round the table: knight, wizard, thief, priest, the foes, and round again, starting from
whoever won. The bar at the top of the screen shows the order and each roll.

**Surprise.** If a hero strikes a creature that has not noticed the party, that blow was the hero's surprise
turn, and the three others each take a turn before initiative is rolled. Creatures that lie in ambush or
stand as statues take one turn first when they catch the party close by.

**A hero's turn.** One action and a move of "near" (9 m), split as you like; or no action and two moves.

* `W A S D` moves, relative to the camera; the mouse turns the camera. The bar at the bottom counts the
  meters. Dodge roll and sprint are not part of a turn.
* The action is what the hero does in real-time play, with the same dice: left click (sword, hammer,
  daggers, magic missile), right click (bow: hold to draw, release to shoot), or a number key or `Q` (spell,
  flask, volley, hide). A blow still has to reach: walk up to the foe first.
* The action goes to the marked foe (yellow corners, with its armor class and distance). `E` marks the next
  one, nearest first.
* `M` is first aid to a dying comrade within arm's reach, and uses the action.
* The turn ends by itself about a second after the action if you stand still, or at once when the move is
  used up too. `Enter` or `F` ends it early.
* `-` and `=` (or Page Down / Page Up) move the camera out and in, 6 to 20 m.

**The foes' turn.** All of them move at once. Each goes for the nearest hero who is on their feet and not
hidden, moves up to near, and strikes as many blows as its statistics give it in a round. Their arrows and
spittle land before the turn passes on.

**Time.** A round counts as six seconds for everything that is timed in rounds: burning oil and acid bite
once at the end of each round, a spell held by focus is tested once a round, regeneration heals once a round.
A spell needs no time to be ready again, since one action a turn is the limit; a spell lost to a failed roll
stays lost.

**Falling.** A hero at 0 hit points falls unconscious and is dying. On their next turn they roll
d4 + Constitution modifier (at least 1): that many rounds are left. On each turn after that they roll a d20;
a 20 puts them back on their feet with 1 hit point. Healing wakes them at once. First aid (Intelligence
check against 15) stops the dying. When the rounds run out the hero is dead for this fight.

**The end.** The fight is won when no foe in it is left standing. It breaks off when three rounds pass
without a blow struck or a spell cast (the foes are out of reach, or the party walked away). If all four
heroes are down the party has fallen, and `R` raises it again at the start, as for a hero alone.

## The camera and what it looks through

Most fights are under a roof: in the dungeon, the caves, a tower, under trees. So within about 23 m of the
fight the ray tracer does not draw anything that stands higher than the tallest fighter's head: roofs, cave
ceilings and tree tops are cut away, and rock or masonry that the cut goes through shows as a dark fill.
Shadows and light are not changed by this, so a cave stays as dark as it is. `--no-cutaway` turns it off;
the camera then comes down under the ceiling instead. The painted renderer has no cutaway yet and does the
same.

The first person view (`V`) belongs to the walk between fights. When a fight starts the view leaves the
leader's eyes and rises to the fight camera, and when it ends it goes back to whichever view was chosen.
`V` pressed during a fight changes the view the fight will end in.

## What was adapted

* **Death is softened**, as it is for a hero alone (who rises again with `R`). After a fight that the party
  wins or leaves, every fallen hero stands up with 1 hit point, the dead included. By the rules a hero whose
  timer runs out is gone for good.
* Outside a fight a hero who drops (a trap, lava) is tended by the others and stands up with 1 hit point
  after six seconds; the next hero leads meanwhile.
* **Stun, sleep and paralysis** from a creature's touch cost the hero their next turn, instead of a second
  or two as in real-time play. Poison bites during the poisoned hero's own turns.
* **Ties in initiative** go to the hero, and among heroes to the earlier seat (the rules reroll). The thief's
  initiative talent, which alone makes the hero a little faster on foot, gives the better of two dice here.
* **Who the foes attack** is always the nearest hero who can be seen.
* **Seating** is fixed: knight, wizard, thief, priest, then the foes.
* Followers are not attacked or hurt outside a fight (a fight starts as soon as anything has seen the
  party), and traps, lava and falling trees touch only the hero being led.
* Morale (foes fleeing at half strength) is not in yet.
* Hunger, rations and foraging are still counted for the leader only.

## Testing without a person

`--bot --party` plays the whole thing: the leader walks the route, and in a fight each hero in turn walks up
and strikes, shoots or casts. `VX_PARTY=1` prints the fights to the terminal (`--bot` does too):

    [party] fight begins at (240.1 70.0 231.5): 3 foes
    [party] INITIATIVE   THIEF 19  PRIEST 7  FOES 12  KNIGHT 9  WIZARD 14
    [party] round 1: THIEF's turn (hp 50)
    [party] fight over after 3 rounds: VICTORY! THE ENEMIES ARE SLAIN

`VX_FPS=1` prints the frame rate twice a second and marks the lines that fall in a fight. `VX_SHOTS=prefix`
saves a numbered picture early in each turn.

The initiative roll itself is in `Stats.cpp` (`rpg::rollInitiative`) and is checked by `voxel_stats_test`.
The code of the party and the fight is `src/game/PartyMode.cpp`; its opening comment says how it sits on the
rest of the game.
