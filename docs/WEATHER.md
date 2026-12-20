# Weather

The sky has weather as well as an hour. One spell follows another: **clear**, **fair**, **overcast**, **rain**,
**storm**. Each lasts two to five minutes of real time (a storm one and a half to three) and passes into the next
gradually: the clouds close in over about a minute, rain begins only once they have closed and stops before they
part. A new game always sets out in fair weather. The same seed gives the same weather.

| | clouds | rain | wind | what follows |
|---|---|---|---|---|
| clear | a few | none | nearly still | fair |
| fair | scattered | none | a breeze | clear, overcast |
| overcast | closed | none | fresh | fair, rain, sometimes a storm |
| rain | closed | steady | strong | overcast, storm, fair |
| storm | closed and dark | heavy | gale, lightning | rain, overcast |

Over a long time about 10% of the hours are clear, 28% fair, 31% overcast, 22% rain and 9% storm.

## What it does

* **Clouds and light.** There is one cloud layer, 400 m up, drifting with the wind. The sky shows it from below and
  the land lies in its shadow: a point is in cloud shadow when the line from it to the sun passes through a cloud
  that can be seen. So on a fair day shadows of clouds travel over the land, and under a closed sky there is no
  sunlight and no sun shadows, only the grey light of the sky. With rain in them the clouds and the sky turn dark,
  the air thickens (fog up to 3.6 times denser in a storm) and the stars are hidden at night.
* **Rain.** Up to 9 000 streaks fall in a box of 22 x 14 x 22 m that travels with the camera. Each drop keeps its
  place in the world while the camera moves, slants with the wind, and is left out where the sky is closed: in
  caves, indoors and under thick crowns (it reads the same baked sky light as the darkness rules). Drops splash
  where they land near the hero. The land darkens as it gets wet (half a minute of rain) and dries in two to three
  minutes.
* **Lightning.** Only a storm at its height has it: a strike every 4 to 15 seconds. A strike is two or three
  flashes within a third of a second that light the whole sky and, through it, the land; a jagged bolt stands in
  the sky at a random bearing while it flashes. There is no thunder: the engine has no sound yet.
* **Wind.** Grass, reeds, heather, ferns, flowers and the leaves of trees move with it; trunks, branches and
  everything built do not.
  * Ray tracer: the voxels themselves stay where they are (collision, light and physics never see the wind).
    Within 14 m of the camera (`--sway-range`) a ray that enters a brick with foliage in it draws that foliage one or two voxels
    downwind, by an amount that follows gust waves crossing the land; every 40 cm clump answers a little out of
    step with its neighbours. Leaves move whole; a grass blade moves above its lowest voxel, so it bends from its
    root and the turf stays still. Each brick carries a second 64-bit mask (the cells foliage may be blown into),
    so bricks without foliage, and all bricks when the air is still, cost nothing extra. `--no-sway` turns it off, and so does the row SWAYING GRASS AND LEAVES on the menu's graphics page
    (kept in `graphics.cfg` as `swaying_foliage`). The gust waves cross at half the speed of the first version (`kSwayPace` in `Weather.cpp`).
  * Painted renderer: the leaf and grass cards already swayed; their strength, direction and gusts now come from
    the weather.

The weather has no effect on the rules: it does not put out torches or fires, slow travel or change encounter
checks. The darkness rules still go by the hour and by what light reaches the hero.

## Controls, flags, test hooks

* `K` holds the next kind of weather (clear, fair, overcast, rain, storm), and after the storm lets it run by
  itself again. The kind is shown top right, after the hour.
* `--weather auto|clear|fair|overcast|rain|storm`: `auto` is the default in play. Benchmarks and screenshots
  hold `fair`, which is the scattered sky of the earlier versions, so their pictures and numbers stay comparable.
* `--sway all|leaves|grass|off` (`--no-sway` = off) and `--sway-range M`: what the wind moves in the ray tracer and how far out.
* `--no-cloud-shadows`, `--rain-drops N`: for cost comparisons.
* `VX_WEATHER=1` logs changes of weather, lightning strikes and the state every 10 seconds.
  `VX_BOLT=1` keeps a bolt standing ahead of the camera (for pictures).
* `voxel_weather_test` runs 24 hours of weather without a window and checks its rules.

## Where it is

* `src/game/Weather.{h,cpp}`: the simulation, no OpenGL and no game state.
* `src/game/Sky.cpp`: `updateSky` turns it into sky colours and light; `updateWeather`, `rainSplashes`.
* `shaders/common.glsl`: `cloudAt`, `cloudShade`, lightning in `skyColor`, and the wind in `traceRay`
  (`windOffset`, `blownVoxel`). `shaders/rain.*`: the rain. `shaders/painted_*`: the same for the painted renderer.
* `VoxelWorld::updateBrickMask`: the second mask. `matSway` in `Materials.h` says which materials the wind moves.
