# Painted renderer (look test)

`--renderer painted` draws the same voxel world as smooth, brush-painted meshes instead of ray traced cubes.
The voxel grid stays the game's source of truth: collision, destruction, fire, paging and creatures do not
know which renderer is on. The ray tracer remains the default.

## What it does

* **Meshing** (`src/render/Painted.cpp`): surface nets over cells of 5 cm (2 voxels) within `--paint-radius`
  (48 m) and of 20 cm (one brick) out to 150 m. Vertices are relaxed toward their neighbours but stay near
  their own corner, which rounds trunks and turns voxel steps into slopes while thin wood survives. Normals
  and ambient occlusion come from a blurred copy of the solid fraction. Colour is per vertex, from a paint
  table that maps every material to an autumn palette and a surface kind (forest floor, bark, rock, path,
  water, far crown).
* **Cards**: leaf sprays on the outside of crowns (one or two per 40 cm of crown surface), grass tufts and
  fallen leaves on the forest floor. The atlas and the brush-stroke texture are made in code at start-up.
* **Shading** (`shaders/painted*.glsl`): strokes projected from three sides (running up trunks), a leaf carpet
  painted in patches on the forest floor, a shadow edge that follows the strokes, violet ambient, a
  rasterized 4096 sun shadow map over the near ring.
* **Air**: dim haze in the surface shaders plus a quarter-resolution march through the shadow map that adds
  sunlit air, so trunks and crowns cut shafts into it. The final pass wobbles the image by a pixel or two
  along the brush texture, tone maps and grades.

## What it does not do yet

* The meshes are built once around the start. They do not follow the camera, paging, tree felling or fire.
* Caves and interiors are not lit from the light volume, so underground is wrong.
* Heroes, creatures and particles are still the cube meshes, lit by the old entity shader.
* No level of detail between the two rings; the seam at the edge of the near ring is hidden only by haze.

## Flags

    --renderer painted         switch it on
    --paint-radius N,F         meters meshed at 5 cm and at 20 cm (default 48,150)
    --sun AZ,EL                sun position in degrees
    --spawn X,Z,YAW            test hook: hero starts on the ground at X,Z
    --paint-bench SEC          camera turns on the spot for SEC seconds, then prints frame rates
    VX_PAINT_STATS=1           far-ring triangle counts by height and kind

A forest path on seed 1337: `--renderer painted --spawn 90,222,180 --hero wizard`.

## Measured on the Mac mini M4 (2026-12-10, fullscreen, 2560x1440 internal, 3440x1440 window)

Camera turning on the spot at `--spawn 90,222,180`, 20 s:

| | average | 1% low | GPU per frame | peak memory |
| --- | --- | --- | --- | --- |
| painted, no creatures | 105 fps | 90 fps | 8.5 ms | 3.8 GB |
| painted, with creatures | 105 fps | 83 fps | 8.5 ms | 4.0 GB |
| ray tracer, same spot | 68 fps | 58 fps | 14.0 ms | 3.1 GB |

7.9 M triangles are drawn per frame of 21.1 M built (493 k cards); meshing takes 2.8 s on the M4. There is
no level of detail yet, so the triangle count is the first thing to cut.
