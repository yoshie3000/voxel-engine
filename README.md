# Voxel Engine

A small voxel ray tracing engine written from scratch in C++17, built for an over-the-shoulder
high-fantasy action RPG. No Unreal, Unity, Godot or other ready-made engine: only GLFW (window and
input), GLM (math) and OpenGL 4.1.

Three rules drive the design:

1. **Tiny cubes.** Every voxel is 2.5 cm. The world, the characters, the weapons and the arrows are all made of them.
2. **A detailed world.** Individual grass blades, flowers, bark ridges, leaves, pebbles, stalactites and crystals are real voxels.
3. **60+ fps at 2560x1440.** One primary ray per pixel, traced on the GPU through a sparse grid of 8x8x8 bricks.

![Forest](docs/forest.png)
![Cave mouth](docs/cave_mouth.png)
![Crystal grotto](docs/crystal_grotto.png)

The demo is an island of 7.6 square kilometers (forty times the earlier 435 m land) in a 3328 m x 3328 m sea,
144 m from its deepest cave to the sky (133120 x 5760 x 133120 voxels, paged from disk around the hero). It holds
a castle, three dungeons under abbey ruins, four cave systems, two dwarven mines and a handful of towers, and
**every seed gives a different one**: `--seed N` decides the shoreline, where everything lies, how the hills
roll and what grows on them. Lakes lie in the open country and drain to the sea by streams; a head lake feeds
the river to the castle moat. A beach runs all round the island. Rivers, moats and lake shores can be waded,
but water deeper than a hero's chest (the sea beyond the shelf, the middle of the great lakes) cannot be crossed.
The strongholds lie far from the town: several hundred meters to the cave hill, the best part of a kilometer
to the castle.

**The lie of the land** is a height map of the whole island, worked out before anything is built. It is laid out
from the seed (plains in one part, hill country in another, high ground swelling toward every mountain range) and
then worn the way real land is: rain is run downhill from every point to the sea, a lake, a river or a swamp, and the
ground is cut down where much water gathers and the slope is steep, so branching valleys run back into the hills and
spurs stand between them; slopes too steep to hold slide down as scree. The methods are the published ones of terrain
modelling (see `docs/ARCHITECTURE.md`). What comes out: grassland that rises into hills, hills that rise into the feet
of the mountains, and long flanks that climb, wooded or bare, to the crags and the rocky peaks. Where enough water
gathers a **brook** runs, some ten kilometers of them on the island: they rise on the high ground, come down in
little falls and level reaches, and end in a lake, a river, a swamp or the sea. They are ankle deep and can be
crossed anywhere. Up the slopes the woods turn to pine, thin out and stop at a tree line; above it the ground is
bare, then rock, then snow.

**Mountain ranges** cross the island: a great range some 50 m high with the dwarven gate in its flank, and four
to six lesser ones, each with side ridges, standing a valley's width apart. Snow lies on their tops. A wall of
crags runs round every range two thirds of the way up, where the rock begins, and nobody climbs it: the ways into and through the mountains
are the **passes**, one to three over each range. A pass is a valley that climbs to a saddle a third of the
height of the crest and comes down the other side; a road runs over each and joins the roads of the low country
at both ends. From the saddle the high ground above the crags is open to anyone who leaves the road.

Two kinds of country lie in large stretches of their own:

* **Swamps**, three to five of them, most beside a lake: ground level with the water, pools and winding creeks
  to wade (nowhere deeper than a hero's chest), reed beds, lily pads, peat hummocks with marsh grass and bog
  cotton, and trees of their own on arching roots with beards of moss, among dead trees and half-sunk trunks.
  A road that must cross one runs on a causeway.
* **Deep forests**, three to five, up to half a kilometer across: old trees twice the height of those in the
  open woods with trunks over a meter thick, young poles and dead stems close between them, a shut canopy of
  dark leaves, and under it leaf mould, moss, ferns everywhere, fallen trunks and mossy boulders, with hardly a
  blade of grass.

The open woods stand close too: a wood is a wood up to its rim, with two trees to most places where there was one
and young poles between. The land
is meant to feel empty of people: towers are few, nothing lives in the open country, and what is met there is
rolled by the travel and resting rules (`docs/TRAVEL.md`, `docs/BIOMES.md`).

Six things are in every land, placed by the generator where they fit:

* **The town:** a walled town in the manner of old German towns: timber-framed houses with their gables to the
  street and upper storeys that jut out, steep slate roofs, an inn, a church with lancet windows and a spire, a
  smithy, a market square with a pillory, slate hats on the wall towers and a gibbet outside the gate. The hero
  starts here, and nothing hostile comes inside the walls. An innkeeper, a priest, a smith, a master-at-arms and
  a merchant serve the hero there, each under a painted placard: click on one to talk (docs/TOWN.md). The whole world is drawn in a gothic mood (muted
  colours, cold light, mist); `--look classic` gives the bright colours of the earlier versions. See
  docs/GOTHIC.md.

* **The castle:** curtain wall, corner towers, gatehouse, a keep with a furnished hall, a yard with a well, market
  stall and stable. It stands in a moat fed by a river whose water visibly flows; a road with lamp posts leads over a
  stone bridge to its gate. A fenced paddock with hay stacks and a graveyard lie outside the walls.
* **The cave system:** a rocky hill with a cave mouth, tunnels, a hall with a light shaft, a crystal grotto and a
  troll's lair. Each seed turns, mirrors and bends the tunnels differently. A path leads there from the camp where
  the hero starts.
* **The ruined abbey and the dungeon under it**, on three levels. A stair in the chancel goes down to an entry hall,
  a crypt and a guard room; a second stair to a landing, a pillared chapel of bones and a prison; a third to a
  vestibule and the deep hall, where a troll sits on a hoard among glowing runes.

* **Towers to climb:** a handful, far apart, a track leading to each door. Round watchtowers with a beacon on
  the battlements, square keeps, and wizards' spires with a crystal in the room under the roof. Every floor is
  a room; flights of wooden steps change sides from floor to floor up to the roof.
* **The dwarven city under the mountain.** A gate in a cliff, a pillared gate hall, and a grand stair going down
  32 m under stepped, angular vaults between banded pillars. It opens on the Deep: one cavern 150 m long, 68 m
  wide and more than 60 m from its water to its roof. A great bridge crosses it between four dwarf kings 17 m
  high who lean on their hammers; slender single-arch bridges cross above and below. One side of the chasm is
  stacked arcades with firelight behind them, the other bare crag, and at the far end cold blue light falls
  through tall pointed arches beside waterfalls. The bridge leads to a gate wall with an eight-sided opening and
  the Hall of Kings behind it. Halls on three levels, caves behind both banks. A fall into the Deep is death.

Around them the generator lays out the river (in at one edge of the land, round the moat, on into a marshy lake with
reed beds, islands, a jetty and a fisher's hut, and out again), woodland, meadows and heather moor, six to eleven rocky
tors, a stone circle with a goblin camp beside it, and the roads that join it all up. Where a road has to cross the
river there is a ford.

```sh
./build/voxelgame --seed 7                 # another land (the default seed is 1337)
./build/voxelgame --seed 7 --map land.bmp  # a top-down map of that land in a few seconds, without generating it
VX_MAP_RELIEF=1 ./build/voxelgame --seed 7 --map relief.bmp   # the same map tinted by height, with the brooks
VX_MAP_BIOMES=1 ./build/voxelgame --seed 7 --map biomes.bmp   # the same map tinted by biome (docs/BIOMES.md)
```

Goblins, skeleton archers and giant bats guard all of it.

## Heroes

The game opens on a selection screen (keys 1 to 4 or left / right, Enter or click to begin). `H` changes hero
later without leaving the spot, and `--hero knight|wizard|thief|priest` skips the screen.
`Up` / `Down` on that screen sets the level a new hero starts at, 1 to 5, with the hit points, talents, spells
and bonuses of that level: see [docs/CAMPING.md](docs/CAMPING.md), which also covers camping, hunger and foraging.

`T` on the selection screen (or `--party`) sends out all four heroes as a party: you lead one, the others
follow, and a fight stops the action and is played in turns, in the order of an initiative roll, seen from
above. See [docs/PARTY.md](docs/PARTY.md).

Every hero has a character sheet (`P`): six abilities, hit points, armor class, levels and talents, with
attack rolls behind every blow. Creatures drop treasure, and treasure is what earns experience. See
[docs/STATS.md](docs/STATS.md).

Eighty-six kinds of creature live in the land, and the deeper you go the worse they get: see
[docs/CREATURES.md](docs/CREATURES.md). The castle, the towers, the dungeon, the caves and the dwarven city are
crowded with them; on the open land between, what you meet is rolled hex by hex as you travel: see
[docs/TRAVEL.md](docs/TRAVEL.md).

Every hex of the land rolls its danger and, one time in six, a point of interest (a temple, barrows, a monster
nest, a hermit, a shrine ...) with what has become of it; three settlements to a land are rolled as villages,
towns, cities or a metropolis with their districts, alignment and names; the castle and the mines roll their
rooms like every other encounter area. All by the rule book: see [docs/OVERLAND.md](docs/OVERLAND.md).

The land is divided into biomes (plains, forest, mountains, swamp) and encounter areas (dungeon, castle, towers,
caves, mines). Each is peopled from the rule book's encounter table for its kind, every encounter area has a name
from the rule book's name table, and the name is shown as you enter: see [docs/BIOMES.md](docs/BIOMES.md). Every area's layout comes from the seed, and a dungeon can be built from a map you draw, as a picture on squared paper or with the map creator (`tools/map_creator.html`): see [docs/DUNGEON_MAPS.md](docs/DUNGEON_MAPS.md). The whole land can be drawn too: the world generator lays it out from a world map of your own, with its country, rivers and places (`tools/world_creator.html`, `--world file`): see [docs/WORLD_MAPS.md](docs/WORLD_MAPS.md). A mega dungeon is story content made by hand: several large levels joined by stairs, with numbered encounter areas that name their creatures, treasure and text. It is drawn in `tools/mega_creator.html`, saved as a folder in `megadungeons/`, and one of the saved ones is built into each new world (`--mega name`, `--mega-test`): see [docs/MEGA_DUNGEONS.md](docs/MEGA_DUNGEONS.md).

| Hero | Left click | Right click | Number keys (the hot bar) |
|---|---|---|---|
| Knight | sword | hold to draw the bow | 1 flask of burning oil. Weapon mastery and grit always apply |
| Wizard | hold for magic missiles (the staff when the spell is lost) | the second spell on the bar | the spells known: burning hands and light to begin with |
| Thief | hold for two daggers (backstab dice on an enemy that has not seen her) | hold to draw the bow, quickly | 1 three arrows at once, 2 hide |
| Priest | hammer | hold to raise the shield (stops most damage from the front) | turn undead, cure wounds, light, and more with levels |

A blow, an arrow or a spell still has to reach its target in the world. When it does, the dice decide: a d20
against armor class, then the damage dice, for heroes and creatures alike. Spells ask a casting roll, and a failed
one is lost for a while. The rolls are listed at the lower right of the screen. `Q` uses the first tile of the bar
(the wizard's second, the priest's healing). All of it is described in [docs/STATS.md](docs/STATS.md). How blows are shown is in [docs/COMBAT_FEEL.md](docs/COMBAT_FEEL.md).

## Build

Requirements: CMake 3.16+, a C++17 compiler, git, and an internet connection for the first configure
(CMake downloads GLFW and GLM).

```sh
# macOS: xcode-select --install && brew install cmake
# Linux: sudo apt install build-essential cmake git libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/voxelgame
```

The first launch generates the world (a few minutes, depending on core count) and keeps it in the directory
`world_<seed>_v<n>/` (about 8 GB) under the current directory. Later launches open it in a few seconds: only
the land around the hero is read, and the rest is paged in while walking (`--radius M` sets how far, `--pool N`
the size of the brick pool in thousands).

**Far land keeps its detail.** Voxels are held in memory within 66 m of the hero. Beyond that the land is drawn
from small sketches of itself: in 5 cm cells out to 170 m (`--far M`) and in 40 cm cells to the limit of sight,
so trees, towers, walls and meadows on the horizon keep their shape and colour instead of turning into blocks.
The far sketches are worked out once per world, on the first launch after it is generated (`sketch.bin`).
`--far-detail off` shows the land without them, for comparison.

![The horizon without and with far detail](docs/far_detail_before_after.jpg)

## Checking the 60 fps target

```sh
./build/voxelgame --benchmark              # 125 s camera flight: forest, caves, castle, river, lake, dungeon, dwarven city, deep forest, swamp, mountain pass
./build/voxelgame --benchmark --fullscreen
./build/voxelgame --benchmark --res 1920x1080
```

The benchmark turns vsync off, renders at 2560x1440 internally (regardless of window size), and prints
average fps, 1% low, GPU time per frame and a per-section breakdown. It also writes `benchmark_results.txt`.
Where two points of a route lie more than 80 m apart the camera jumps instead of flying; the frames of a jump do not count.
In normal play the top-left corner always shows fps, frame time and GPU time.

**Status of the target:** the engine was developed on a cloud machine with no GPU, where only a software
rasterizer was available for correctness tests. The 1440p / 60 fps figure has therefore **not been measured
on real hardware yet**. Run the benchmark on the target machine to find out. If it falls short, `F5`
(sun shadow rays), `F6` (voxel ambient occlusion) and `F7`/`F8` (internal resolution) show where the time goes,
and `F4` cycles to a traversal-cost heat map.

## Controls

The game opens on a title screen: continue the newest saved game, start a new one, load one, or go to the
settings pages. In play, **Tab** (or Esc) brings up the menu with four pages: the game (save, load, restart,
new game, quit), the controls, graphics, and music and sound. See `docs/MENU.md`.

Every key and button of play in the table below can be changed on the menu's CONTROLS page, for the keyboard,
the mouse and a gamepad (kept in `controls.cfg`). The table shows what the game comes with.

| Input | Action |
| --- | --- |
| Tab or Esc | The menu: save, load, restart, quit; controls; graphics; music and sound |
| W A S D, mouse | Move, look (over-the-shoulder camera) |
| Shift / Space / Ctrl | Sprint / jump / dodge roll (brief invulnerability) |
| Left click | Sword swing |
| Hold right click, release | Draw the bow and shoot (longer draw = faster arrow) |
| 1 to 9, 0, Q | The hot bar: class abilities and spells (the fireball spell blasts a crater out of the voxel world) |
| Left mouse (on the world) | The sword cuts grass, leaves, wood and soil. Stone only sparks. Notch a trunk and the tree falls toward the notch |
| L | Light a torch or the lantern, or put it out |
| B | Backpack: a grid of gear slots to drag things in and out of, the town's market, rest, campfire (see docs/GEAR.md) |
| M | The map: the world, the biome the hero is in, and the floor plan of the encounter area they stand in (M or Esc closes, 1 2 3 or left and right choose, up and down change the level of a floor plan; see docs/MAPS.md) |
| Z | Make camp: eat a ration and sleep eight hours (see docs/CAMPING.md) |
| G | Forage for a ration, once a day |
| V | Go round the three views: over the shoulder, first person, and the old-school view from above with its status window, see [docs/OLD_SCHOOL.md](docs/OLD_SCHOOL.md) (a party's fight is always seen from above; the chosen view returns when it ends) |
| , . | Old-school view: turn the land (the mouse turns and tilts it too, and slides it with the middle button held; C makes the mouse a pointer); - and = move the view farther and closer |
| ` (left of 1) | Free camera (W A S D, Q/E down/up, Shift fast) |
| [ and ] | Turn the clock back and forward |
| K | Hold the next kind of weather: clear, fair, overcast, rain, storm, then as it comes again (see docs/WEATHER.md) |
| F1 / F3 | Lines of key help at the bottom of the screen on or off (remembered; also the row KEY HELP ON SCREEN on the menu's game page) / engine statistics |
| F4 | Debug view: traversal steps, normals, light volume |
| F5 / F6 | Sun shadow mode (map, map plus rays, rays, off) / ambient occlusion (fast, full, off) |
| F2 | Straight to the menu's graphics page: screen resolution, fullscreen, and on/off for smooth edges, torch shadows, soft sun shadows, bounced sunlight, glow, figure shading, light shafts (kept in `graphics.cfg`) |
| F10 | Straight to the menu's music and sound page, with the volumes and the editor: music for each biome and encounter area, a sound for each action (see `docs/AUDIO.md`; kept in `assets/audio/audio.cfg`) |
| F7 / F8 | Lower / raise internal resolution |
| F9 | Respawn enemies |
| R | Respawn after death |
| T (selection screen) | Set out alone or as the full party of four. In a party: H hands the lead to the next hero, fights are played in turns (E next foe, M first aid, F ends the turn, - and = zoom): see docs/PARTY.md |
| Gamepad | Left stick walks, right stick looks; A jump, B dodge, X talk, Y quick ability, right trigger strike, left trigger bow or shield, Start the menu, View the backpack, the cross: light, sheet, camp, change hero |

Enemies: goblins (melee), skeleton archers (ranged, lead their shots and arc their arrows) and a cave troll
(heavy melee) in the deepest hall.

Command line options: `--help`.

## Wiki

`wiki/index.html` is a small wiki of the whole project: the engine, how the tabletop rules are used and where they
were bent, the four heroes and every creature. Open it in a browser.

## How it works

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the full description. In short:

* **Paging** (`src/world/WorldStream.*`): the bricks of the land within 66 m of the camera are held in fixed
  pools; further away each 20 cm brick is drawn as one material. Regions are read on a worker thread.
* **World storage** (`src/world/VoxelWorld.*`): a three-level sparse grid. Coarse cells of 64^3 voxels point to
  pages of 8^3 brick pointers, which point to bricks of 8^3 one-byte voxels. Uniform regions (open air,
  solid rock) store no voxels at all, and bricks that can never be seen are collapsed. Empty entries carry
  the distance to the nearest non-empty cell so rays can leap across open space.
* **Rendering** (`shaders/common.glsl`, `shaders/trace.frag`): a full-screen fragment shader casts one
  primary ray per pixel and walks the hierarchy with a DDA. Shading uses a per-material palette with per-voxel
  variation, a sun shadow ray, per-voxel ambient occlusion, a baked light volume (sky visibility plus light
  from torches, crystals and glowing fungi, flood-filled so it does not leak through rock) and up to eight dynamic lights.
* **Characters** (`src/game/Models.cpp`, `src/render/VoxelModel.*`): built procedurally from the same 2.5 cm
  voxels, meshed, animated as rigid parts and rasterized into the traced depth buffer. They are lit by the same
  light volume and shadow rays, and they cast soft shadows on the world.
* **Gameplay** (`src/game/Game.*`): character controller with step-up on rough voxel terrain, melee and ranged
  combat for the player and for enemies, projectiles, particles, destructible terrain with background relighting.
* **World generation** (`src/world/WorldPlan.*`, `src/world/WorldGen.*`): a seeded planner lays out the land
  (sites, water, roads, biomes), then a multi-threaded generator turns the plan into voxels.

## Testing without a person at the keyboard

```sh
./build/voxelgame --bot                    # the hero plays itself: walks the path, fights, enters the cave
./build/voxelgame --bot dungeon --hero priest   # in at the abbey door and through the rolled dungeon to its objective room
./build/voxelgame --bot tower              # down the stair of the first tower with rooms under it, to their far end
./build/voxelgame --seed 7 --sites         # the biomes and every encounter area of a seed: names, danger, rooms as the dice fell (docs/SITES.md, docs/BIOMES.md)
./build/voxelgame --bot city               # in at the dwarven gate, down the great stair, over the bridge to the forges
./build/voxelgame --gallery                # every hero and creature in a row, standing still
./build/voxelgame --screenshot out.png --cam 13,13.6,9,40,-12 --no-hud    # positions depend on the seed: see --map
```

## Destruction and physics

Everything except stone can be cut with the sword and with arrows; the fireball removes stone too.
After each cut a background job checks what the removed voxels were holding up:

- Wood that no longer reaches the ground becomes a rigid body, together with the leaves it carries.
- A trunk that is cut part of the way is tested for bending: the weight above the thinnest layer times
  its lever arm, against the section modulus of the wood that is left. When it fails, the tree hinges
  on the edge of the remaining wood, so it falls toward the notch (or toward its lean).
- Bodies get mass, centre of mass and inertia tensor from their voxels, collide with the world through
  sample points on their wooden surface, and are written back into the voxel grid when they come to rest.
  Falling trees hurt whoever is underneath.

`./build/voxelgame --chop` runs an automated lumberjack as a test (`src/game/Destruction.cpp`).
