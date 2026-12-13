# The gothic look

The world is meant to look like the grim, late-medieval fantasy of old German towns: black timber frames,
steep slate roofs, needle spires, soot-dark stone, cold light and mist, with candle-lit windows as the only
warm thing in the picture. Nothing here is taken from an existing game or setting; the references are real
half-timbered towns.

There are two halves to it, and they are switched differently.

## Architecture (in the generated world, cache v24)

| What | Where |
|------|-------|
| Timber-framed walls: posts, rails, corner braces, St Andrew's crosses, plaster in four washes with damp stains, optional stone ground floor, jettied upper storey on joist ends | `BS_FACHWERK` in `evalStructure` (`src/world/WorldGen.cpp`) |
| Steep saddle roofs with slate, oxblood tile or thatch, sagging ridges, moss, and timber-framed gable walls with a garret window | `P_GABLE`, `Kit::gable` |
| Witch's hat roofs (flared cones and spires) in slate | `P_ROOF` with bit 1 of `mat2`, `Mat::Slate` |
| Pointed arches for gates and doors | `P_AIR` codes 3 and 4, `Kit::air(..., 3 or 4)` |
| Lancet windows of stained glass in lead | `BS_LANCET` |
| Gibbet cage | `BS_CAGE` |

`src/world/Town.inl` uses them: every house is a timber frame with its gable to the street, about half have a
second storey that juts out, the inn has guest rooms over a stone hall, the chapel became a church with a tower
over the door, buttresses, lancets and a spire 22 m high, the wall towers and the castle's towers wear slate hats,
the gate has a pointed arch, there is a pillory on the square, a gibbet outside the gate and a wayside shrine at
the fork of the castle road.

Beyond the town: the castle keep has lancet windows of stained glass, the lone towers of the land wear slate hats
instead of red tiles, the graveyard has a stone mausoleum and a lychgate, and the fisher's hut by the lake has a
steep thatched roof.

Roofs are sampled at whole voxels on purpose. A slope sampled at 1.25 cm turns every brick of a roof into a fine
brick, and the town would not fit the pool of fine bricks (520 thousand). As built, the town holds 223 thousand
fine bricks (the old one held 146 thousand) and 4% more bricks in all.

## Colours and mood (`--look gothic`, the default, or `--look classic`)

* `gothic()` in `src/world/Materials.cpp` recolours the land: everything that grows or is built is pulled
  toward grey, darkened and cooled; thatch is old and grey, tiles are oxblood, heather is dull.
* Water loses its teal and reflects a grey sky (`uMood` in `shaders/common.glsl` and `trace.frag`). Heroes,
  creatures, flames and everything that glows keep their colours.
* `Game::frameParams` greys and dims the sky, the horizon and the sun a little and thickens the mist.
  This sits on top of whatever `Sky.cpp` computes, so the day/night cycle (and weather) work unchanged.
* The post pass (`shaders/post.frag`, `painted_post.frag`, `uMood`) takes out a fifth of the colour, pushes
  shadows toward blue and lights toward amber and steepens the curve. It is a pure colour transform, nothing
  in it is fixed to the screen.

`--look classic` turns all three off and gives the colours of the earlier versions on the same buildings.

## Frame rate

Mac mini M4, 13 Dec, seed 1337, fullscreen `--benchmark`, three alternated runs each: main f0980f5 averaged 102.6 fps with a 1% low of 56.3 and 8.07 ms of world tracing; this branch (55df1c6) 103.0 fps, 56.6 and 8.06 ms; `--look classic` 103.1 / 56.6. Every section is within run-to-run noise (castle 1% low 54.0-54.5 on main, 54.3-54.5 here; forest 56.4-57.6 and 56.6-56.8). The look costs nothing measurable, and the 1% low stays under 60 exactly as on main. The full island built in 4437 s: 470.9M bricks (64 thousand more than v23), 2.95M of them fine (79 thousand more), 36.6 GB. No shader errors or warnings on the Apple driver.
