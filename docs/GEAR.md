# Day and night, gear, light and darkness

The rules for what a hero can carry, for light sources and for darkness come from the same tabletop rule set
as the character statistics (see `STATS.md`). The rules themselves are in `src/game/Gear.*` (no engine in
them, tested by `voxel_stats_test`); the game's side is `src/game/Backpack.cpp`, and the sky is `src/game/Sky.cpp`.

## Day and night

* The clock at the top right runs everywhere. A day and its night last 24 minutes of real time by default
  (`--day-minutes M`; 0 stops the clock). A new game starts at 08:00 (`--time H`). `[` and `]` turn the clock.
* The sun rises at 06:00, stands highest at 12:00 and sets at 18:00. The moon is always full and always
  opposite the sun. Sky, horizon, clouds, fog and sunlight change colour by the hour; stars come out at night.
* By the rules there is rarely total darkness outdoors, even at night: a night under the open sky is dim and
  blue, lit by the moon, but nobody is blind in it. A torch reaches much further at night than by day.
* Benchmarks, screenshots and the other unattended pictures keep the clock at noon unless `--time` or
  `--day-minutes` says otherwise, so their numbers compare with earlier versions.

### How the shadows follow the sun

The sun shadow map is baked on the CPU for one direction (about a quarter of a billion voxel steps for the
window around the camera), so it cannot follow a moving sun frame by frame. Instead the light the world is
drawn with moves in steps of a few degrees:

1. While one map is in use, worker threads bake a second one, a tile at a time, for where the light will stand
   a little later. The map being baked follows the camera and hears of every change to the land, like the
   one in use.
2. When it is complete the picture dissolves from one to the other over 2.5 seconds. The dissolve is a fixed
   dither pattern: each pixel reads one map or the other, never both, so it costs nothing extra per pixel.
3. The next map is begun.

The maps themselves live only on the GPU (two 8192 x 8192 float textures); tiles are cast into a small buffer
and uploaded. With the clock standing still none of this runs. At dawn and dusk the light direction is kept
at least 11.5 degrees above the horizon while its strength fades to nothing, and that is when the map changes
over from the sun to the moon. `VX_SUN=1` logs each map change.

## Gear slots

* A hero carries as many gear slots as their Strength score, or ten if that is more. Everything but
  ordinary clothing fills a slot. Chainmail fills two and plate three.
* Small things share a slot: twenty arrows, three rations, ten iron spikes.
* The first hundred coins are carried free; every further hundred fills a slot.
* The backpack itself is free.
* A treasure worth 5 gp or more is a thing to be carried: it fills a slot until it is sold. A hero with no
  slot free cannot pick it up. The experience for a treasure is still earned when it is found.

A new hero has the arms and armor of the calling, the delver's kit (flint and steel, two torches, three
rations, ten iron spikes, a grappling hook, a rope; the fighter also two flasks of oil) as far as the slots
allow, and what is left of 2d6 x 5 gold pieces after the kit's 7. Heroes saved by earlier versions are given
the same gear and keep their gold.

`B` (or `I`) opens the backpack. Inside the town walls its right half is the market: gear at the rulebook's
prices, and a merchant who pays a treasure's worth.

## Light

* `L` lights the lantern if there is one with oil, else a torch; `L` again puts it out.
* A torch lights what is near (9 m) and burns for one hour of real time. A lantern lights twice as far and
  burns a flask of oil an hour, taking the next flask by itself. The light spell is as it was: near, one hour.
* Lighting anything takes flint and steel (with them it never fails).
* Three torches make a campfire (`F` in the backpack): it cannot be moved and burns eight hours of the clock.
* What is lit shows at the bottom left with the minutes left, and warns at five minutes and at one.
* The light is a real light on the world: it is one of the renderer's dynamic point lights, like the
  fireball's glow, and it lights the voxels and the creatures around the hero.

## Darkness

A place is in total darkness when no daylight or moonlight reaches it (underground, or deep indoors) and
nothing burns or glows within reach: no carried light, no light spell, no campfire, no torch on the wall,
no crystal, no fire. While the hero stands in total darkness:

* attack rolls and casting rolls take the worse of two d20 (disadvantage on what needs sight);
* the place counts as deadly: a random encounter is checked every round (6 s) instead of every few, a 1 on
  a d6. What comes is drawn from the creatures of that place and depth, and it comes hunting. The count of
  rounds stands still while a fight is on.

The creatures of the dark see in it: they roll as always.

## Resting

`R` in the backpack: a rest takes a ration and eight hours, and heals every wound and ailment and brings
back spells lost to failed rolls. Inside the town walls it is safe. Elsewhere the night is checked for random
encounters as travel is (every three, two or one hours by the danger of the place); if something comes, the
rest is broken and a Constitution check against 12 decides whether it still did its work. Underground a rest
needs light, which is what the campfire is for. Whatever was burning when the hero lay down has burned out by
morning.

## Where a real-time game needed something else

* **Each light keeps its own hour.** The rules offer two shortcuts for tracking several lights at a table
  (the new one rides on the old timer, or the old ones go out); the game simply times each one.
* **A torch put out keeps what is left of it** and is the one lit next.
* **Hands are not counted.** A torch or lantern is carried beside a shield or a second dagger.
* **Arms and armor are the calling's own** and cannot be left behind or changed; they fill their slots.
* **More coins than the slots hold** (only selling treasure can do that) halves the hero's pace until some
  are spent, instead of being impossible.
* **Arrows** are used up one a shot and not gathered again; unattended test runs have no need of them.
* **The clock and travel.** The travel rules still count their hours by the land crossed (four to a hex,
  see `TRAVEL.md`), which is far faster than the clock in the sky. The two are separate.
* **Darkness spells and tricks** (a creature's darkness, a wizard's mishap) smother the hero's lights for
  their duration, after which they burn again.
* Rope, iron spikes and the grappling hook can be carried, bought and left behind but have no use yet.
  The mishaps table for light sources is not used.

## Options and test hooks

```
--time H           the hour the run starts at (default 8; benchmarks and screenshots 12)
--day-minutes M    real minutes for a day and its night (default 24; 0 stops the clock)
VX_SUN=1           log every change of shadow map
VX_START=x,y,z     the hero starts there (meters)
VX_TORCH=1 / 2     start with a torch / the lantern lit
VX_PACK=1          start with the backpack open
VX_SUN_HOLD=1      stop half way through the dissolve between two shadow maps (to look at it)
VX_SPOTS=1         print the land's encounter spots
```
