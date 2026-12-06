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

Memory for the demo: about 440 MB of voxel data, the same again on the GPU. Foliage is the largest share.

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
* Dynamic lights: up to eight unshadowed point lights (lantern, fireballs, explosions).
* Character shadows: up to sixteen spheres tested analytically along the sun direction.
* Distance fog, a procedural sky with clouds, eye adaptation between forest and cave, ACES tone mapping.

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
* The world is a single fixed-size region held fully in memory. Larger maps need streaming of pages and bricks.
* Terrain is a height field with carved caves, so there are no overhangs outside the caves.
* No water, no skeletal animation, no audio, no saving.
* macOS caps OpenGL at 4.1, which is why the tracer is a fragment shader over texture buffers rather than a
  compute shader. The renderer is isolated in `src/render` so a Metal or Vulkan backend can replace it.
