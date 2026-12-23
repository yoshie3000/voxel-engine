# Architecture

## Units

* 1 voxel = 2.5 cm, 40 voxels per meter. Gameplay code works in meters, the tracer in voxel units.
* Brick = 8^3 voxels (20 cm). Coarse cell = 8^3 bricks = 64^3 voxels (1.6 m).
* Light cell = 16^3 voxels (40 cm).

## World storage (`VoxelWorld`)

```
coarse[]  uint32 per coarse cell   empty | SOLID|material | page index
pages[]   512 uint32 per page      empty | SOLID|material | brick index
bricks[]  512 bytes per brick      material id per voxel (0 = air)
```

* `SOLID_BIT | material` marks a uniform cell with no stored children. Deep rock is a handful of coarse entries.
* An empty entry is `EMPTY_BIT | d`, where `d` (1..8) is the Chebyshev distance to the nearest non-empty cell
  at that level. A ray standing in such a cell can skip the whole cube of radius `d-1` in one step. This is
  what keeps rays that skim over the grass or cross the sky cheap. `set()` keeps the distances conservative when
  new bricks appear; removing voxels never invalidates them.
* After generation `collapseHidden` turns every fully solid brick whose six neighbours are also fully solid into
  a uniform entry. In the demo that removes about 300,000 bricks nobody can ever see.
* The same three arrays are uploaded unchanged to the GPU as integer texture buffers. Brick bytes are read as
  packed `uint32` words (4 voxels per texel). If the driver's texture buffer limit is too small for all bricks,
  they are spread over up to four buffers.
* Edits (`set`) record dirty bricks and pages; `Renderer::syncWorldEdits` uploads only those ranges.

Foliage is the largest share of the stored bricks.

## Paging (`WorldStream`)

The land is far larger than what fits in memory at full detail, so only the surroundings of the camera are
held in full, in three tiers: full detail near the camera, 20 cm blocks further out, 1.6 m cells beyond.
That is what collision, lighting and the map see. What is *drawn* out there is finer, from **sketches** (below).

* The land is cut into **regions**: columns of 16 x 16 coarse cells (25.6 m), each in two layers (what lies deep
  under the land, and the rest). A region's bricks are stored together in `regions.bin`.
* Within `--far` (170 m) of the camera a region that is not loaded holds its pages in **far form**:
  each brick is one solid material (the commonest in it) or empty. Hills, walls and tree crowns are
  therefore still there, at 20 cm instead of 2.5 cm, and cost nothing but their pages (`far.bin`, read in the
  background; the page pool is `--pages`, in thousands).
* Beyond that a region is **distant**: it has no pages at all. Each of its coarse cells is one material or
  empty (with a flag that tells the ray marcher not to leap over its neighbours), so far land is drawn in
  1.6 m steps behind the fog. This form is part of `index.bin` and is all that is in memory for most of the
  island.
* **Sketches** (`src/world/Sketch.h`) keep far land from looking like blocks. A sketch is 16 bytes: a 4 x 4 x 4
  mask and one material for each of its eight octants. Every brick of a region in far form has one (5 cm cells,
  the size a ray stops at beyond 60 m anyway), so grass, leaves, branches and wall tops keep their shape out to
  the far radius; they are worked out on the paging thread from the region's bricks on disk and arrive together
  with its pages. And every coarse cell of the land that has a page on disk has one (40 cm cells) that is drawn
  whenever the page is not in memory: beyond the far radius trees stand as trees, towers have roofs and meadows
  are green, where there used to be 1.6 m blocks of bare earth. Those are built once per world from `far.bin` and
  `regions.bin` into `sketch.bin` (on first open, a few threads, seconds to minutes) and are all in memory.
  A cell of 40 cm is drawn when it is a third full or holds a little that hides what is behind it (a crown, a
  paling); its colour is what shows on top, with grass and leaves counted four times. Far slopes are lit by the
  lie of the cells around the hit, so they do not show as stripes of lit tops and dark sides. A grid entry
  names its sketch in spare bits (13 and up), so the CPU reads it as before; only the tracer follows it, into
  the buffer of the brick masks (`uMasks`), which the sketches share. `--far-detail off|land|bricks|on`
  turns them off for comparison; `--sketches N` sizes the pool of brick sketches (thousands). A region stays
  distant when that pool is full, since its 40 cm sketch looks finer than 20 cm blocks would.
* All world files are written in zstd-compressed chunks (bricks pack about 5.6 to 1). Page records name their
  coarse cell, not a page slot, because slots are handed out as regions come and go.
* The generator builds the land in strips and keeps only a few rows of regions at full detail at a time, so
  building needs no more memory than playing does.
* Past the edge of the grid the shader carries the sea on to the horizon (`uSeaY`).
* `WorldStream::update` keeps the regions within `--radius` (66 m) of the camera loaded. A worker thread reads a
  region into free slots of the fixed brick pool (`--pool`, in thousands of bricks); the main thread sends the
  bricks to the GPU a few megabytes per frame and then switches the region's page entries, 192 pages per frame.
  Regions further than the radius plus a margin are dropped the same way in reverse.
* The CPU pools and the GPU buffers are allocated once at their full size and never move, so background
  workers can read them while regions come and go.
* Only loaded land can be edited. A region that was edited is written to its own overlay file when it leaves.
* The light volume and the sun shadow map are windows that follow the camera (154 x 77 x 154 m of light cells
  fed from `light.bin` in blocks; shadow tiles baked on worker threads). Outside the windows the shader falls
  back to open sky above ground and darkness below.
* When the camera moves more than 30 m at once (a respawn, a benchmark route), `Game::jumpTo` brings in the
  surroundings before the next frame.

## World generation (`WorldPlan`, `WorldGen`)

Generation has two stages. Both are deterministic for a seed, so a cached world can be reloaded and the spawn
points, routes and lights recreated without generating again.

**1. The plan** (`worldgen::makePlan`, meters only, no voxels, about 30 ms). It places, in this order and each
with rejection sampling against what is already there:

* the castle (its gate always faces west) and the water: a river from the edge of the land into the moat, out of
  the moat to a lake, and from the lake to another edge. The lines are midpoint-displaced and corner-cut;
* first of all the mountain and the gate of the dwarven city, which looks out along one of the four directions.
  The city runs 190 m into and past the mountain, so the gate lies toward one edge of the land. Everything
  placed later keeps clear of the mountain, the forecourt and the halls that reach up toward the surface;
* the cave hill and the frame of the cave system: a rotation, an optional mirror and a slow warp that bends the
  tunnels (`Plan::caveToWorld`). Every tunnel and hall must stay clear of the water and the castle;
* the abbey, with dry ground over the first dungeon level and no cave in the way of any level;
* the walled town where the hero starts (48 m square, on ground clear of water, caves and halls, its gate turned
  toward the caves) with a camp outside the gate where the road begins, then the stone circle, six to eleven
  tors, the paddock and the graveyard;
* eight to eleven towers at least 55 m apart, the first within 85 m of the camp, each with a track to the
  nearest road and its door turned toward it;
* the roads, as cheapest routes over a 1.6 m grid (slope, obstacles and a noise term that makes them wander):
  camp to cave mouth, then branches to the castle bridge, the abbey door and the stone circle. A road crosses
  the river only as a last resort, and where it does the plan records a ford;
* the biome balance: two noise fields, pushed up near some sites and down near others, are shifted until
  woodland and moor cover the share of the land this seed asks for. The rest is meadow.

If a step fails the whole plan is retried with the next sub-seed (5 tries on average, never more than 40 in the
first 1000 seeds). `--map file.bmp` draws the plan with the real height function in about a second.

**1b. The lie of the land** (`Plan::buildLand`, `src/world/Landform.cpp`; the island only, about 5 s). Once the
sites, the water, the ranges and the passes are placed, and before the roads are laid, the height of the ground is
worked out on a 4 m grid for the whole island (590 x 590 points). The ground itself (`terrainHeight`) reads that
grid with a Catmull-Rom patch and adds only fine detail, the sites and the beds of the brooks.

1. *The raw land.* Level ground wherever the hill mask says so (sites, water, shore, swamps). Elsewhere slow noise
   chooses between plains and hill country, the land swells toward every range over some 300 m (the apron), and
   the ranges stand on that, with a hollow profile: long gentle flanks, steepening to the crest. All noise is read
   through a warped domain (I. Quilez, "Domain warping") and the crests are ridged multifractal noise
   (F. K. Musgrave).
2. *Drainage.* Every cell must drain to an outlet: the sea, a lake, a river or a swamp. The cells are reached from
   the outlets upward, lowest first, with a priority queue; a hollow is filled to its brim on the way, so no water
   is ever trapped (Priority-Flood: Barnes, Lehman and Mulla 2014). Each cell drains to its steepest lower
   neighbour, the diagonals weighed by chance (rho8: Fairfield and Leymarie 1991) so that valleys do not follow the
   lines of the grid. Summing from the top down gives the land that drains through every cell.
3. *Wear by water.* The stream-power law says the ground falls at a rate K * A^m * S (A = drained area, S =
   slope; m = 0.5 here). It is solved implicitly, cell by cell in drainage order from the outlets up, which is
   stable for any step (Braun and Willett 2013, the method of FastScape; used for game terrain by Cordonnier et
   al. 2016). 48 rounds, the drainage found anew in each. The hard rock of the high crests wears at a third of
   the rate, and a slope that drains less than 480 m2 is not cut at all.
4. *Scree and creep.* After each round, any slope steeper than loose ground can lie at (about 37 degrees, bare
   rock 55) sheds the excess to the cell below (thermal erosion: Musgrave, Kolb and Mace 1989), and a little
   diffusion rounds the hill tops.
5. *Sites.* No water runs over a site and its ground is not worn; the wear fades in over 40 m around it.
6. *Brooks.* Cells that drain more than 26000 m2 (rain counts up to 2.5 times on the heights) carry a brook. Each
   is followed from its spring to its outlet, the level of its water only ever falling, and kept as a line
   (`Plan::brooks`). The ground cuts a bed under that level and the columns there hold water up to it
   (`Column::wtop`); every other water in the world stays at the one level `kWaterLevel`. No brook is drawn above
   the wall of crags, where its bed would be a way through the wall.

`Landform.cpp` is compiled with `-ffp-contract=off` and uses no library function but `sqrt`, so that a seed wears
into the same land on the Mac and on Linux. `VX_PLAN_DEBUG=1` prints the highest point and the steepest brooks;
`VX_MAP_RELIEF=1 --map` draws the heights; `VX_PROBE="x,z,r"` prints the ground height at a point and the brooks
within r meters; `VX_LAND_ROUNDS=n` and `VX_BROOK_AREA=m2` change the wear and how readily brooks form (they change
the land, so use them with a cache of their own).

**2. The voxels** (`worldgen::generate`). The height function, the water channels, the ground cover, the trees
and the clutter all read the plan. The castle, the abbey and the dungeon are lists of primitives built relative
to their anchor (`Plan::castle`, `Plan::abbey`), which stand on whole meters so masonry, doors and stairs fall
on the same voxels in every land. Structures can therefore be generated or stamped separately from the terrain.
The benchmark camera routes and the `--bot` waypoints are derived from the plan in `worldgen::fillSpawns`.

The towers (`Towers.inl`) and the dwarven city (`City.inl`) are written in their own frame with a small builder
(`Kit.inl`): u and v are meters along two horizontal axes that can point in any of the four directions, so the
same code builds a tower with its door to the north or a city whose gate looks east. A room is a block of
dressed stone, a floor, and a box of air cut out of it; doors are further boxes of air.

The generator works region by region and keeps only a few regions in memory. Great halls would be slow if every
brick in them were sampled voxel by voxel, so a brick (or a whole coarse cell) is skipped when it lies wholly
inside a plain box of air, inside stone that nothing reaches, outside the round of a column or above an arch
(`insideAir`, `insideSolid`, `reaches` in `WorldGen.cpp`).

The great pieces of the city (`Grand.inl`: arcades, spans, clustered columns, stepped vaults, crags, falling water)
answer the same question for a whole brick (`grandWhole`), and so does the cavern itself (`P_VOID`), whose rock edge
is noise. The dwarf kings are a volume, `assets/world/colossus.vol`, made from a model with
`tools/world/statue_volume.py` and read at the size the city asks for.

A cavern that large has its own air. `WorldInfo::voids` names its box, the end its cold light comes from and the
height of its water. While the eye is inside, `trace.frag` replaces the plain fog with a march of ten steps through
the baked light volume, so the air glows orange around the fires, blue at the cold end, and thickens over the water.

## Ray traversal (`shaders/common.glsl: traceRay`)

One loop, three levels:

1. Find the coarse cell at the current point. Empty: leap to the exit of the empty cube. Uniform: hit.
2. Find the brick. Empty: leap. Uniform: hit.
3. Otherwise run an incremental voxel DDA inside the brick (at most 22 steps), then continue.

The hit normal is the axis of the last boundary crossed. The primary ray uses up to 220 outer iterations,
the sun shadow ray 96. `--debug 1` (or F4) shows the iteration count per pixel.

## Shading

* Albedo and emission come from a 256-entry material table; a hash of the voxel coordinate adds per-voxel variation.
* Direct sun: Lambert term times one shadow ray, skipped for surfaces facing away or with no sky access.
* Ambient: sky colour times sky visibility from the light volume, times per-voxel AO computed from the eight
  neighbours around the hit face (the classic corner-AO scheme, interpolated across the face).
* Block light: RGB from the light volume. Static lights are flood-filled on the CPU through open cells, so a
  torch around a corner does not light the next tunnel.
* Dynamic lights: up to eight unshadowed point lights (the hero's torch or lantern, a campfire, fireballs, explosions).
* Character shadows: up to sixteen spheres tested analytically along the sun direction.
* The sun and the moon move with the clock; the shadow map follows in steps (see `GEAR.md`).
* Weather: one drifting cloud layer that the sky shows and whose shadow lies on the land, rain, lightning, and wind that
  moves grass and leaves inside the ray traversal (see `WEATHER.md`).
* Distance fog, a procedural sky with clouds, stars and a moon by night, eye adaptation between forest and cave, ACES tone mapping.

## Frame

1. World pass into an RGBA16F + depth target at the internal resolution (default 2560x1440). The shader writes depth.
2. Character meshes and particle cubes are rasterized into the same target with a normal depth test.
3. Post pass: exposure, tone mapping, upscale to the window.
4. HUD (built-in 5x7 bitmap font, no textures).

A GL timer query around steps 1 to 3 gives the GPU time shown on screen.

## Light volume (`Lighting.cpp`)

RGBA8, one texel per 40 cm. Alpha is sky visibility: full in columns open to the sky, attenuated through foliage,
then spread sideways with a 0.8 falloff per cell. RGB is block light spread from each static light with a 0.86
falloff. Solid cells take the average of their open neighbours so trilinear filtering does not darken surfaces.
When terrain is destroyed, the volume is recomputed on a worker thread and swapped in.

## Characters

`VoxelModel` is a small dense grid with a pivot. `mesh()` emits one quad per exposed voxel face with baked
corner AO. A character is seven rigid parts (torso, head, two arms, two legs, weapon or bow) posed procedurally:
walk cycle, sword swing, bow draw, hit flinch, dodge roll, death fall. On death the body bursts into voxel debris.

## Character controller

Characters are vertical cylinders. `groundHeight` scans five columns under the footprint for the highest
walkable voxel within the step height (45 cm), which lets characters walk smoothly over 2.5 cm roughness.
`bodyBlocked` tests rings of sample points above the step height for walls. Grass, leaves and flames are flagged
non-solid in the material table, so characters and arrows pass through them.

## Known limits and next steps

* The 1440p / 60 fps target is unverified on real hardware (see README).
* No anti-aliasing yet. Beyond roughly 30 m a voxel is smaller than a pixel at 1440p, so distant grass and
  leaves shimmer. A temporal accumulation pass or a per-brick 4^3 mip level are the natural fixes.
* The land has a fixed size. Pages for the whole land are held in memory; only bricks are paged.
* Land seen from further than the loading radius is drawn from one material per 20 cm brick.
* Terrain is a height field with carved caves, so there are no overhangs outside the caves.
* The castle and the abbey are not rotated, only moved: the castle gate and the abbey door always face west.
  The cave system keeps its topology (it is turned, mirrored and bent, not regrown).
* No skeletal animation, no saving. (Music and sound: `docs/AUDIO.md`.)
* macOS caps OpenGL at 4.1, which is why the tracer is a fragment shader over texture buffers rather than a
  compute shader. The renderer is isolated in `src/render` so a Metal or Vulkan backend can replace it.
