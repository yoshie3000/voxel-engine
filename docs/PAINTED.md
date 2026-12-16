# Painted renderer (look test)

`--renderer painted` draws the same voxel world as smooth, brush-painted meshes instead of ray traced cubes.
The voxel grid stays the game's source of truth: collision, destruction, fire, paging and creatures do not
know which renderer is on. The ray tracer remains the default.

## What it does

* **Meshing** (`src/render/Painted.cpp`): surface nets over cells of 5 cm (2 voxels) within `--paint-radius`
  (48 m) and of 20 cm (one brick) out to 150 m. Vertices are relaxed toward their neighbours but stay near
  their own corner, which rounds trunks and turns voxel steps into slopes while thin wood survives. Normals
  and ambient occlusion come from a blurred copy of the solid fraction. Colour is per vertex and is the
  material's own colour (Josh, 2026-12-10: the style changes, the colours do not); a paint table only adds a
  surface kind (ground, meadow, bark, rock, path, water, far crown). Ground under grass takes the grass colour.
* **Cards**: leaf sprays on the outside of crowns (one or two per 40 cm of crown surface), grass tufts and
  flower blooms in their materials' colours. The atlas and the brush-stroke texture are made in code at start-up.
* **Shading** (`shaders/painted*.glsl`): strokes projected from three sides (running up trunks) that only make
  the colour lighter or darker, a shadow edge that follows the strokes, the game's own sun, sky and fog
  colours, a rasterized 4096 sun shadow map over the near ring.
* **Air**: dim haze in the surface shaders plus a quarter-resolution march through the shadow map that adds
  sunlit air, so trunks and crowns cut shafts into it. The final pass only tone maps: nothing in the
  picture may be fixed to the screen, because it shows as a mask when the camera moves.

## Following the game (phase 1)

The land is cut into squares of 12.8 m. Each is meshed whole on worker threads, near (5 cm cells with cards)
within the near radius or far (20 cm cells) out to the far radius, and swapped in when ready (two uploads a
frame), so the old mesh stays until its replacement arrives. Squares are re-requested when the camera enters
another square, with one square of hysteresis between near and far. `VoxelWorld::set` keeps a second edit
box (`paintMin/paintMax`); near squares it touches are meshed again ahead of everything else, which is how
cut grass, felled trees, fire and hammer blows show up. The shadow map is redrawn when the camera leaves its
middle or the land under it changed, at most four times a second.

## What it does not do yet

* Heroes, creatures, particles and falling bodies (a felled tree while it falls) are still the cube meshes.
* An edit shows after its 12.8 m square is meshed again (a fraction of a second), not in the same frame.
* Region paging does not trigger a re-mesh; far squares meshed before their region loaded keep the coarse form.
* No level of detail between the two rings; the seam at the edge of the near ring is hidden only by haze.

## Flags

    --renderer painted         switch it on
    --paint-radius N,F         meters meshed at 5 cm and at 20 cm (default 48,150)
    --sun AZ,EL                sun position in degrees
    --spawn X,Z,YAW            test hook: hero starts on the ground at X,Z
    --paint-bench SEC          camera turns on the spot, then flies a 60 m circle; prints frame rates for both

A forest path on seed 1337: `--renderer painted --spawn 90,222,180 --hero wizard`.

## Measured on the Mac mini M4 (2026-12-10, fullscreen, 2560x1440 internal, 3440x1440 window)

Camera turning on the spot at `--spawn 90,222,180`, 20 s:

| | average | 1% low | GPU per frame | peak memory |
| --- | --- | --- | --- | --- |
| painted, no creatures | 105 fps | 90 fps | 8.5 ms | 3.8 GB |
| painted, with creatures | 105 fps | 83 fps | 8.5 ms | 4.0 GB |
| ray tracer, same spot | 68 fps | 58 fps | 14.0 ms | 3.1 GB |

7.9 M triangles are drawn per frame of 21.1 M built (493 k cards); meshing takes 2.8 s on the M4. There is
no level of detail yet, so the triangle count is the first thing to cut. These numbers are from the first
look test (autumn palette, thicker haze); the geometry is the same with the original colours.

### Phase 1 (commit 4838f21, same Mac, `--paint-bench 40`, original colours, meshes following the camera)

| | average | 1% low | slowest frame |
| --- | --- | --- | --- |
| turning on the spot | 112 fps | 87 to 93 fps | 11 to 18 ms |
| flying a 60 m circle at 9 m/s | 92 fps | 59 to 66 fps | 16 to 35 ms |

GPU 8.7 ms, 7.1 M triangles drawn per frame, 22 M built, up to 43 squares waiting to be meshed, peak
footprint 5.5 GB (9.7 GB before the ray tracer's buffers were left off the GPU). Before the shadow map was
spread over frames the circle had a 1% low of 20 fps. Felling a tree (`--chop`): 125 to 140 fps while
chopping, 75 to 96 fps average with 90 to 120 ms worst frames while the tree falls; that run also wrote a
15 MB screenshot every 0.45 s, so the worst frames are not yet attributed. The falling tree is the cube
body, brighter than the painted crown it replaces, and its shadow disappears at the cut.

## Falling trees (2026-12-10)

A body that breaks loose (a felled tree, a beam) is meshed by the land's own mesher on the body's voxels,
on the world's 5 cm grid, so it comes out as the same painted bark and leaf cards as the tree it replaces.
It is drawn with a model matrix (`uModel` in `painted.vert` / `painted_card.vert`) and goes into the sun
shadow map at the end of every rebuild while it moves. Bodies too thin for 5 cm cells keep the cube mesh.

Mac mini M4, fullscreen, `--chop --renderer painted --spawn 90,222,180 --quit-after 60` (no screenshots):
125 fps while chopping, 95 to 109 fps while the tree falls and settles, worst frame 10 to 14 ms, except one
frame of 25 to 28 ms when the tree breaks loose (game update 17 to 20 ms: taking 700k voxels out of the
world) and one of 22 ms when the landed tree has been stamped back. The 90 to 120 ms frames seen earlier
came from the test itself: `--chop --screenshot` writes a 15 MB PNG every 0.45 s. Peak footprint 4.6 GB.

## Caves, foliage and air (phases 2 and 3, 2026-12-11)

Nothing here changes a colour: materials, sun, moon, sky, fog and lamp colours are the game's. Only how
they are laid on differs, and every stroke, mote and mist layer has a place in the world, none on the screen.

**Caves and interiors.** The painted shaders read the game's baked light volume (the same 40 cm cells the
ray tracer uses): sky light and sunlight fade as the sky is lost, and what remains underground is the baked
light of sconces, crystals and fungi plus the carried lights. Torch, lantern, light spell, campfire, fire and
spell flashes use the ray tracer's falloff (each light's `soft` reach), so a lantern lights a room in both
renderers. Nothing is added underground: with no light the picture is black, as the darkness rules assume.
Glowing materials (crystals, glow fungi, flames, lava, lit windows) are painted with their own glow; a
vertex's fourth byte now holds openness in 0..63 and glow above that. Cave rock and water catch a small wet
glint of the carried light. The light shafts no longer hang daylight in caves, and each carried light has
a soft glow in the air around it.

**Foliage.** The card atlas grew from 4 to 11 tiles (4 x 4 at 256 px, the same texture size): firs and
pines get needle sprays, ivy broad leaves, blossom trees petals; ferns are fans of fronds, reeds tall
blades with heads, heather low beaded bushes, flowers five-petalled blooms. Grass tufts are lighter at
the tip than at the foot, come in two shapes and are half again as many. Sprays inside a crown keep to
its shade, the outer ones take the light, which gives crowns depth. Wind crosses the land in slow gusts
that bend crowns and comb the grass.

**Air and sky.** The sky pass now draws the game's sun or moon, its stars and its cloud colour for the
hour (it used white clouds at night). A layer of mist two metres thick lies on the ground around the
camera: faint at noon, thicker at dawn, dusk and by night, none underground. About 2,600 motes drift in a
24 m block of air that repeats through the world; they show where a shaft of sun or a lamp catches them,
and a few are fireflies under the night sky.

**Cost.** Per pixel: one more 3D texture read on land and cards, eight in the quarter-resolution shaft
march. About 5,000 more triangles for motes. Not yet measured on the Mac mini.

**With the character work (PR 10):** its `figure()` shading in `painted.frag` still takes sky ambient and sun
without asking the light volume, so heroes and creatures will look lit by the sky underground until it calls
`lightVolume()` / `sunGate()` from `painted_common.glsl` the way the land does.

## Heroes and creatures (2026-12-10)

In the painted renderer every model is drawn as a smooth figure (`paintedModelMesh` in `Painted.cpp`, hooked in
through `g_smoothMesher` in `VoxelModel::mesh()`): exposed voxel faces share corner vertices, which are relaxed
by an amount that depends on the local thickness. `VoxelModel::organic` makes `box()` fill rounded forms, so the
box-built bestiary comes out as limbs and cushions. The heroes, the goblin and the troll are sculpted by hand
from tapered limbs and ellipsoids at 0.625 cm (`*Sculpt` functions in `Models.cpp`, `VoxelModel::limb`,
`paintAt`), with the old rig numbers and materials. The land shader has four figure kinds (metal, skin, cloth,
other), each lit its own way; strokes are laid in object space. Figures cast shadows through a 2048 map around
the camera, redrawn every frame from where they stood in the previous one.

Mac mini M4, fullscreen, `--paint-bench 40` at `--spawn 90,222,180` (commit d20a036): turning 99 fps average,
81 low; flying 80.5 average, 58.9 low; GPU 10.0 ms. With the whole gallery on screen: 81 / 56 turning,
67 / 46 flying. Not done: bending elbows and knees, cloth that moves, hand-sculpted bestiary.
