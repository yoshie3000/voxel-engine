# Saved mega dungeons

Every folder here that holds a `mega.txt` is a saved mega dungeon. When a new world is made, the seed picks one
of them and builds it into the land. See [docs/MEGA_DUNGEONS.md](../docs/MEGA_DUNGEONS.md), and draw them with
`tools/mega_creator.html`.

`forge-of-the-metallic-sisters/` is fixed (`fixed: yes` in its head): every new world holds it.

`examples/` is not read by the game. It holds a stand-in of three levels written by
`tools/make_example_mega.py`; try it with `VX_MEGA=megadungeons/examples ./voxelgame --mega-test`.
