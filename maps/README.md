# maps

Maps in this folder are built as the land's dungeons in place of rolled ones: pictures of maps on squared
paper (`.png`, `.jpg`), the text files the map creator saves (`tools/map_creator.html`), and room maps in
text. See [docs/DUNGEON_MAPS.md](../docs/DUNGEON_MAPS.md). `examples/` is not read: copy a file from there to
here to use it.

Maps for other areas go into sub-folders: `towers/`, `castle/`, `caves/`, `mines/` (and `dungeons/`, the same
as this folder). Each map takes the place of one named area of that kind.

A text file whose head has a `world:` line is a **world map**: the whole land is laid out from it (its shore,
country, rivers and where every place stands). Draw one with `tools/world_creator.html`; see
[docs/WORLD_MAPS.md](../docs/WORLD_MAPS.md). `examples/worlds/` holds an example.
