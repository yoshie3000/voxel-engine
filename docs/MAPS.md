# Maps

**M** opens the map, **M** or **Esc** closes it. The game stands still while it is open. There are three maps,
from the widest to the closest, and the map opens on the closest one there is for where the hero stands:

| Key | Map | Shows |
|---|---|---|
| 1 | The world | the whole land, where the hero is, and every named place: the town, the castle, the dungeon, the caves, the mines, the towers |
| 2 | The biome | the stretch of country the hero is in (plains, forest, mountains or swamp, as far as it reaches unbroken), larger, with the hero and the named places in it |
| 3 | The area | the encounter area the hero stands in (dungeon, mines, castle, tower or caves) as a floor plan |

Left and right (or A and D) step from one map to the next. In a fight fought in turns M is still first aid
(`docs/PARTY.md`); the map cannot be opened during one.

On every map the hero is a white arrow pointing the way they look, the others of a party are blue squares, and a
bar in the corner gives the scale.

## The world and the biome

Both are drawn by the generator's own map code (`worldgen::drawMap` in `src/world/WorldGen.cpp`, the same code
`--map` uses) from the seed's plan, so roads, brooks, lakes, woods, the relief and the town are exactly where the
land has them. Nothing is stored in the world cache for them: the world map is drawn on a thread of its own when
the game starts, the biome map when it is first asked for.

Every named place has a sign, coloured by its danger (yellow unsafe, orange risky, red deadly; the town is
green). On the world map the castle, the dungeon, the caves, the mines and the town always carry their names;
a tower's name is written where there is room for it.

The showcase places, which are the mega dungeons (`docs/MEGA_DUNGEONS.md`) and the dwarven mines, stand out from
all others: a sign of twice the size in a glowing gold frame, and the name in large gold letters on a framed plate
with a second line saying which of the two it is. The side panel lists them under SHOWCASE DUNGEONS with their
danger, how far off they are and which way (north is the top of the map). On the biome map those that lie outside
it are shown too, by a gold pointer at the edge of the map, with the name and the distance. Any mega dungeon a
world holds is picked up by itself: an area counts as one when a room of its site has a `megaLevel`.

The biome map takes the cells of the biome grid (`docs/BIOMES.md`) that hang together with the one the hero
stands in. The land outside them is greyed and a dark line runs round them. A biome up to 700 m across is shown
whole; of a larger one (the plains reach across most of the island) the map shows the 700 m around the hero and
says so. Named places inside the biome, or at its edge, carry their names; those outside it are shown faint.

## The area

The floor plan is not drawn from the generator's layout but read from the voxels: starting from where the hero
stands, from the way in and from every room and guard post of the area, the game finds every 20 cm square of
floor that can be walked to (something solid underfoot, 1.4 m of room above, steps of at most 40 cm up and 60 cm
down). So the plan shows what is really there: passages, stairs, pillars, pits, and walls that have been knocked
down since. It ends where the way leads out under the open sky, except on a tower's floors and on the castle's
platform.

The floor is sorted into levels by its height. **Up** and **Down** (or W and S, Page Up and Page Down, `[` and
`]`) change the level shown; the plan opens on the hero's. The level shown is light, with higher floor lighter
(stairs and ramps show as a fade), water blue and floor under the open sky green; the levels above and below lie
faintly under it.

The plan covers the land the game holds in memory around the hero: full detail within 66 m and 20 cm blocks
within 170 m (`--far`). Every area but the mines fits into that; of the dwarven mines the plan shows the part
within reach, and more as the hero goes deeper.

## For a menu with pages

`Game::drawMapPage(x, y, w, h, s)` draws the open map into any rectangle and `Game::mapKeys()` reads its keys, so
a menu can show the maps as one of its pages: call `openMap(-1)` when the page is turned to. `Game::updateMap`
and `Game::drawMap` are only the screen of its own that M opens.

## Tools

- `VX_MAP="world,biome,area,down,up,close"` with `VX_SHOTS=prefix`: the game opens the maps in turn
  `VX_MAP_AT` seconds in (3 by default) and writes a numbered picture of each.
- `VX_MAP_GAME=1 ./build/voxelgame --seed 7 --map world.bmp`: the world map as the game shows it, without
  starting the game.
- `[map]` lines in the log (with `VX_MAP`, `VX_AREAS` or `--bot`) give the size of each floor plan and the time
  it took to read.

## Choices made here

1. The whole of a map is shown from the start: there is no fog over places the hero has not been to.
2. The game stands still while the map is open.
3. The map opens on the closest map there is (the area inside one, otherwise the biome), not on the world.
4. A sign's colour gives away an area's danger before the hero has been there.
5. The floor plan shows the whole area, the rooms not yet entered too, but nothing of who or what is in them.
