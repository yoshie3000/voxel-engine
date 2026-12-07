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

The demo is a 154 m x 77 m land (6144 x 1280 x 3072 voxels, about 1.5 million stored bricks). The west half is
a forest with a path from the camp to a cave mouth, tunnels, a crystal grotto and a troll's lair. The east half is
new: a road with lamp posts leads over a stone bridge to a castle (curtain wall, corner towers, gatehouse, a keep
with a furnished hall, a yard with a well, market stall and stable) standing in a moat fed by a river whose water
visibly flows. Around it lie meadows, birches, a fenced paddock with hay stacks and a graveyard. Goblins, skeleton
archers and giant bats guard it; the bats also roost in the caves.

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

The first launch generates the world (roughly 10 to 40 seconds depending on core count) and caches it
as `world_<seed>_v<n>.vxw` (about 440 MB) in the current directory. Later launches load in under a second.

## Checking the 60 fps target

```sh
./build/voxelgame --benchmark              # 64 s camera flight: forest, cave, then the castle, moat and river
./build/voxelgame --benchmark --fullscreen
./build/voxelgame --benchmark --res 1920x1080
```

The benchmark turns vsync off, renders at 2560x1440 internally (regardless of window size), and prints
average fps, 1% low, GPU time per frame and a per-section breakdown. It also writes `benchmark_results.txt`.
In normal play the top-left corner always shows fps, frame time and GPU time.

**Status of the target:** the engine was developed on a cloud machine with no GPU, where only a software
rasterizer was available for correctness tests. The 1440p / 60 fps figure has therefore **not been measured
on real hardware yet**. Run the benchmark on the target machine to find out. If it falls short, `F5`
(sun shadow rays), `F6` (voxel ambient occlusion) and `F7`/`F8` (internal resolution) show where the time goes,
and `F4` cycles to a traversal-cost heat map.

## Controls

| Input | Action |
| --- | --- |
| W A S D, mouse | Move, look (over-the-shoulder camera) |
| Shift / Space / Ctrl or C | Sprint / jump / dodge roll (brief invulnerability) |
| Left click | Sword swing |
| Hold right click, release | Draw the bow and shoot (longer draw = faster arrow) |
| Q | Fireball: area damage, and it blasts a crater out of the voxel world |
| Left mouse (on the world) | The sword cuts grass, leaves, wood and soil. Stone only sparks. Notch a trunk and the tree falls toward the notch |
| L | Lantern on/off |
| Tab | Free camera (W A S D, Q/E down/up, Shift fast) |
| [ and ] | Move the sun |
| F1 / F3 | Help / engine statistics |
| F4 | Debug view: traversal steps, normals, light volume |
| F5 / F6 | Sun shadow mode (map, map plus rays, rays, off) / ambient occlusion (fast, full, off) |
| F7 / F8 | Lower / raise internal resolution |
| F9 | Respawn enemies |
| R | Respawn after death |
| Esc | Release the mouse, press again to quit |

Enemies: goblins (melee), skeleton archers (ranged, lead their shots and arc their arrows) and a cave troll
(heavy melee) in the deepest hall.

Command line options: `--help`.

## How it works

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the full description. In short:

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
* **World generation** (`src/world/WorldGen.*`): multi-threaded procedural generator for the demo scene.

## Testing without a person at the keyboard

```sh
./build/voxelgame --bot                    # the knight plays itself: walks the path, fights, enters the cave
./build/voxelgame --screenshot out.png --cam 13,13.6,9,40,-12 --no-hud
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
