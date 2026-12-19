# The world generator: a land from your own map

The land is normally laid out by its seed. The world generator builds it from a **world map you draw**
instead: the shape of the island, where the plains, hills, forests, swamps, moors and mountains lie, the lakes
and rivers, and where the town, the castle, the dungeons, the cave systems, the mines and the towers stand.
Each of those places can name a hand-drawn area map of its own ([DUNGEON_MAPS.md](DUNGEON_MAPS.md)).

The seed still decides what the map leaves open: the lie of each hill, the trees, the rooms of every area
without a map of its own, the residents, the names you did not give.

## Drawing one

Open `tools/world_creator.html` in a browser (no installation; it works from the file).

- **Country**: choose a kind and paint by dragging. The brush slider sets its width.
- **Places**: choose a kind and click the land. Click a place again to give it a name, the file name of its
  own area map, or (for a tower) its kind. "Remove a place" takes one off.
- **Save map** downloads the world as a text file. **Open map** reads one back.
- **Import a map (PDF or picture)** takes an outside map: see "Importing a PDF or a picture" below.

## Importing a PDF or a picture

An existing map, as a PDF or a picture (a published map, a scan, a drawing from a paint program), can be
turned into a world map as long as its kinds of country are told apart by colour.

1. Set "Squares across" (how fine the land is drawn; 60 to 120 is a good range), then press **Import a map
   (PDF or picture)** and choose the file. For a PDF with several pages, set the page.
2. Cut off the margins (title, frame, legend) with the four percent boxes.
3. The creator lists the map's own colours, most common first, and guesses what each stands for. Put each
   right in its list: sea, plains, forest, mountains and so on. Blank paper counts as sea.
4. **Trace into squares.** Change a colour, the margins or the number of squares and trace again as often as
   needed. The imported map stays visible under the squares (the slider sets how strongly), so anything the
   colours could not tell, such as a thin river, a pass, or hills drawn as symbols, can be painted over by hand.
5. Set the places, name them, and save the map. The saved text holds the squares: the game does not need the
   PDF again.

Labels, symbols and hatching on a map are read as whatever colour they are nearest to; a few stray squares
are normal and quick to paint over. The PDF reader (pdf.js, Apache 2.0) lies in `tools/vendor/pdfjs/` and
works without a network.

The game can also read a PDF or picture itself, without the creator: see `picture:` in "The file".

## Using it

Put the saved file into `maps/` beside the game, together with the area maps it names, and start the game.
The first world map found in that folder is used. Or name one: `./voxelgame --world path/to/my_world.txt`
(`--world none` plays the seed's own land whatever the folder holds). `VX_WORLD=file` does the same.

A drawn world is kept in a folder of its own (`world_<seed>_v<n>_m<code>`), so it never touches a world you
already have, and changing the map builds a new world at the next start.

`./voxelgame --world my_world.txt --sites` prints in a second or two where everything was put and what
could not be done as drawn. `./voxelgame --world my_world.txt --map out.bmp` draws the finished land as a
picture in a few seconds. Check a map with these two before building it: a full-size land takes hours to build.

`maps/examples/worlds/isle_of_the_grey_pass.txt` is an example with every kind of country and place.

## The file

```
; a line that starts with ; is a note
world: Isle of the Grey Pass
size: 1430
castle: name = Castle of the Grey Pass
dungeon 1: name = Vault of the Sunken King; map = sunken_vault.txt
tower 1: kind = spire
map
~~~~~~~~~~~~~~~~~~~~
~~~....^^^^.....~~~~
~~...ff^^=^^..l..~~~
~~..fffT.....ll...~~
...
```

The head:

| line | meaning |
| --- | --- |
| `world:` | the name of the land. This line is what makes the file a world map. |
| `size:` | meters along the longer side of the drawing, 600 to 3328. Left out: the full grid (3328 m). The grid is made as large as the map needs, so a small land builds quickly. |
| `dungeon 2: ...` | more about the second dungeon the drawing marks. Places are numbered by kind in reading order: row by row from the top, left to right. Keys, separated by `;`: `name = ` (shown on entering), `map = ` (the file of its own area map), `at = x, y` (sets a place by its square instead of drawing its letter), and for towers `kind = watchtower`, `keep` or `spire` and `floors = `. |
| `picture:` and `squares:` | in place of the drawing: the country is read from a picture or a PDF (`.png`, `.jpg`, `.pdf`), `squares: across down` squares filling it. Places are then set with `at = x, y`. A PDF needs `pdftoppm` (poppler) on the machine; a Mac's own `sips` reads page 1. |
| `page:`, `margins:` | for a picture or PDF: which page (1 if left out), and how much to cut off in percent: `margins: left, top, right, bottom`. |
| `colour:` | for a picture or PDF in its own colours: `colour: 236, 222, 180 = plains`, one line for each colour of the map (red, green, blue, then the kind of country by its name in the table below). Left out: the colours of the table. |

After the line `map`, one sign for every square:

| sign | colour in a picture | country |
| --- | --- | --- |
| `~` or blank | dark blue `47, 95, 158` (and blank white paper) | sea |
| `.` | light green `180, 220, 130` | plains |
| `m` | mauve `180, 140, 200` | moor: heather in place of meadow |
| `h` | ochre `210, 180, 100` | hills |
| `f` | green `70, 160, 70` | forest |
| `w` | olive `140, 140, 50` | wooded hills |
| `d` | dark green `20, 80, 30` | deep forest |
| `s` | teal `60, 150, 144` | swamp |
| `^` | grey `140, 140, 140` | mountains |
| `=` | orange `240, 140, 20` | mountains, with a pass where a road crosses them |
| `l` | light blue `127, 200, 240` | lake |
| `r` | pure blue `0, 0, 255` | a river runs through the square (the country is that of the squares beside it) |

| sign | place |
| --- | --- |
| `T` | the walled town where the heroes start (one) |
| `C` | the castle (one) |
| `D` | a dungeon under a ruined abbey (up to 6) |
| `V` | a cave system under a hill (up to 6). The road from the town leads to caves 1. |
| `M` | mines: a dwarven city with its gate at the foot of the mountains (up to 3) |
| `W` | a tower (up to 40) |
| `S` | a settlement rolled by the rule book: a village, town, city or metropolis (up to 6). `settlement 1: kind = village` sets the kind. A map without any gets three. See `docs/OVERLAND.md`. |

## How the drawing becomes land

- **The squares do not show.** A staircase of squares becomes a slanting or rounded border, and every
  border then swings in and out by up to half a square. Draw shapes, not coastlines square by square.
- **Mountains** rise from their drawn foot to a crest as far in as the range is deep. A range five or more
  squares of 25 m wide grows crags that close it to anyone on foot; a narrow strip makes foothills. Roads
  cross a range only by a pass. Where the map marks none and a stretch of the land would be shut in, the
  game cuts a pass itself at the narrowest place and says so in `--sites`.
- **Hills** and wooded hills are hill country; plains roll gently. Rain then wears the whole land as it does
  the seed's, so valleys and brooks appear on their own.
- **Lakes** keep their drawn shape. A **river** is a line of river squares; it runs on into the lake or the
  sea its last square touches. Rivers and lakes all lie at sea level, in broad level valleys.
- **The castle** brings its own water with it: a moat, a river that feeds it from a small lake inland, and a
  lake below it with a river to the sea. Those are laid out by the seed around the castle's mark.
- **Places stand at their marks** when the ground there can carry them. If it cannot (water, mountains or
  another place too near), the place is tried further from its mark, and further still on later tries.
  `--sites` says when a place ended up more than a square and a half from its mark. A tower that finds no
  room is left out, with a note; for any other place the game says what it lacks.
- A map without a town, a castle, a cave system or a dungeon gets one of each from the seed: the game needs
  them. A map without mines has none. A map without towers gets the seed's towers.
- Roads are laid by the game between the town, the first cave system, the castle and every other place that
  can be reached on foot. A place on a second island gets no road.

Room each place needs, all on dry land:

| place | room |
| --- | --- |
| town | level land 35 m round its middle |
| castle | 60 m from the shore, and 170 m of land on one side for the river that feeds its moat |
| dungeon | 30 m west and 50 m east of the mark, 20 m north and 25 m south; 60 m from the castle |
| caves | 60 m round, 40 m from mountains, 130 m from the next cave system |
| mines | mark the gate at the foot of the mountains: the halls run 190 m into the mountain and 82 m to either side |
| tower | 17 m from water, 34 m from another tower |

## Area maps for the places

`map = file` on a place's line builds that place from the named area map
([DUNGEON_MAPS.md](DUNGEON_MAPS.md)): a dungeon, a cave system, a tower, the castle or a mine. The file is
looked for beside the world map and in the maps folder, so a world and its area maps can live together in a
folder of their own (`--world maps/my_world/world.txt`). The world map decides which place a linked map is
for: its kind and number there overrule the map's own `area:` and `number:` lines and the sub-folder it lies in.
Maps in the maps folder that the world map does not name fill the places that are left, as without a world map.

One limit: towers are matched by their number on the world map. If a tower before it had to be left out
(`--sites` says so), a linked tower map goes to the tower one further on.

## If the map cannot be built

When no layout is found the game says what stood in the way (for example "no room for the castle, its moat,
the river that feeds it and its lake") and lays the land out by the seed instead, so it always starts. The
usual causes are a place marked in the water or deep in the mountains, a castle on a strip of land too
narrow for its river, or the town cut off from the first cave system by the sea.

## Reading a picture from the command line

`./voxelgame --read-world my_island.png my_island.txt --squares 96 96` reads a picture or a PDF in the colours
above and writes the world text, with a count of every kind of country. `--read-world my_world.txt` checks a text.

## In the code

`src/world/WorldMap.h/.cpp`: the text and picture forms, the map in use (`userWorld`), and `UserLand`, the
fields laid over the land (distance to the shore, the lakes, the ranges, the swamps, the woods, hill country).
`Plan::user` makes `coast`, `lakeDist`, `rangeDist`, `rangeAmount`, `swampIn`, `deepIn`, `forest` and `moor`
answer from those fields; `Landform.cpp` reads hill country from them. In `WorldPlan.cpp` the planner's
`runUser` places the sites at their marks (`cand`), `placeCitiesUser` the mines, `connectUser` the passes.
