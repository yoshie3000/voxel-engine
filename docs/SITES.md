# Dungeons, caves and towers by the site rules

The dungeon under the abbey, the caves under their hill and every tower are rolled the way the rule book maps
an adventuring site, from the land's seed. The same seed always gives the same sites.

`./build/voxelgame --seed 7 --sites` prints every site of a seed (name, size, kind, danger, each room's die and
details) in about a second, without generating the land.

![The dungeon under the abbey](sites_dungeon.png)

*The Barrow of the Lost Ravine under the abbey of seed 7: its name and danger level stand top right.*

![A tower's cellar](sites_tower_cellar.png)

*Under the Tower of the Deepwood Peak: the objective room is a major hazard (toxic vapors) with the hoard in it.*

![The objective chamber of the caves](sites_cave_objective.png)

*The deepest chamber of the Caves of the Cursed Depths, four levels down.*

## What is rolled

| Step | Rule | In the game |
|---|---|---|
| Size | d6: 1-2 small, 3-5 medium, 6 large | 5, 8 or 12 d10 are dropped: that many rooms |
| Kind | d6: cave, tomb, deep tunnels, ruins | fixed by what stands there, see below |
| Danger | d6: 1-3 unsafe, 4-5 risky, 6 deadly | how often wandering monsters are checked, how hard traps hit |
| Name | three d20 on the name table | shown on entering and in the corner of the screen while inside |
| Rooms | where each die lands is a room | positions on the site's sheet, then joined by passages |
| Room type | the d10: 1-2 empty, 3 trap, 4 minor hazard, 5 solo monster, 6 NPC, 7 monster mob, 8 major hazard, 9 treasure, 10 boss | decides how the room is built, dressed and filled |
| Details | d6 on the table of that room type | e.g. a "large, ensnaring" trap, a "mighty, brute" solo monster |
| Objective | the room with the highest die | the boss's hall, or the hoard the site is entered for |

Code: `src/world/SitePlan.*` rolls (no voxels, no engine), `src/world/Sites.inl` builds, `src/game/Sites.cpp` fills
the rooms in play, the wandering-monster tables are in `src/game/Travel.cpp`. `WorldInfo::sites` and
`WorldInfo::rooms` carry the result from the generator to the game.

## How the three kinds of site are built

- **The abbey's dungeon.** Rooms and passages of dressed stone on one to four levels, 3.4 m apart, joined by
  stairs. The stair from the abbey always arrives in the first room. Rooms that fell far from the entrance lie
  on deeper levels.
- **The caves.** Each die is a chamber, each link a tunnel. Two to four levels, 8 m apart. The mouth in the
  hillside and the first tunnel are as before; everything behind them is rolled.
- **Towers.** The dice are shared between the tower's floors (one room each, bottom to top) and rooms dug under
  it, reached by a stair down from the ground floor. A tower whose ground leaves no room for an undercroft
  (water, a steep slope, a neighbour) is a small site of its floors alone.

## What the rooms hold

| Room | In play |
|---|---|
| Empty | nothing lives here |
| Trap | a plate slightly proud of the floor. Stepping on it asks a DEX check (DC 9 / 12 / 15 by danger); failed, it deals 1d6 / 2d8 / 3d10 and, by its detail, ensnares (slowed), poisons, or weakens and blinds for a moment. A "deadly" trap strikes one band higher. Thieves get a second try. Each trap springs once. |
| Minor hazard | short fall (a pit, 1d6), stuck barrier (a forced gate), dense rubble (slow going), collapsing walls (DEX 12 or 1d6, once), enfeebling magic (weaker blows while inside) |
| Solo monster | one creature of the room's depth; "mighty", "brute" and "mutated" are larger and tougher, "sneaky" and "ambusher" let you come close, a "spellcaster" is one that has a spell-like attack |
| NPC | someone hiding, a captive in a cell, or a wounded traveller (all friendly), or a band of rival crawlers whose attitude is rolled (2d6 + CHA) |
| Monster mob | three to six of one kind; "vermin" are small things or swarms, "warriors" and "organized" walk upright, "stealthy" notice you late, "reckless" early |
| Major hazard | long fall (a deep pit with spikes, 2d6), toxic vapors (CON 12 each round or 1d4 and poison), entrapping terrain (webs and mire), antimagic zone (no spell can be cast inside), drowning hazard (a pool: CON 12 each round you wade it or 1d6) |
| Treasure | a chest: hidden behind crates (found when you search close), guarded by a monster, trapped (DEX check at the lock), or warded (CON 12 while near) |
| Boss | a hall with a dais. The boss has double hit points and is larger; "guarded by minions" brings three to five guards, the others two. "Supreme sorcerer" and "religious leader" pick a creature that fits. |

The objective room always holds the site's hoard (three treasure rolls two levels above the room's depth).
Creatures are rolled on the encounter table of the site's kind (see `docs/BIOMES.md`); the room's depth decides
which of the table's creatures is preferred.

**Wandering monsters.** Inside a site the crawl is counted in rounds. A check falls due every third round in an
unsafe site, every second in a risky one, every round in a deadly one; a 1 on a d6 brings a roll on the d100
table of the site's kind (cave, tomb, deep tunnels, ruins). They arrive from a neighbouring room. The count
stands still during a fight. `VX_SITES=1` prints every check; `VX_SITE_TEST=1` makes every check bring one.

## Where the game departs from the book

These are choices made to fit a real-time 3D land. Each is easy to change.

1. **The kind of site is not rolled.** The cave hill is always a Cave, towers are always Ruins, the abbey's
   dungeon is a Tomb one time in three and Ruins otherwise. "Deep tunnels" is kept for a later mine.
2. **The first word of the name is rolled again until it fits** (a tower is never "Mines of the ..."). The names
   are now rolled for all encounter areas together, the castle and the mines included: see `docs/BIOMES.md`.
3. **The entrance.** The room the way in leads to is the first die. If that die holds the highest roll, it
   swaps with the last die, so the boss never stands at the door. Ties for the highest go to the later die.
4. **A round of crawling is 20 seconds** of exploring outside a fight. The book counts rounds by turns at the
   table; 6 s (a combat round here) would bring a wandering band every half minute in a deadly site.
5. **No more than five of a kind wander in at once**, and table lines whose creatures the game does not have
   (above level 3, or not in the bestiary) are rolled again, as on the land.
6. **Pits are shallower than the book's** (1.6 m and 2.8 m, with a stair or a burrow out) and their damage is
   fixed at 1d6 and 2d6. A fall or a pool that finds no place in its room, or lands on a tower floor, becomes
   the next thing on its table (dense rubble, toxic vapors).
7. **Water deeper than 1.4 m stops a walker** in this engine, so the drowning hazard is a pool you can wade but
   should not linger in.
8. **The physically strongest boss of the dungeon or the caves is the cave troll** the game has always had.
9. **Treasure appears as pouches by the chest** when you reach it; the chests themselves do not open.
10. **NPCs stand where they are**; there is no talking yet. Captives and the wounded are simply friendly.
12. **The castle and the mines take the same dice** (size, danger, a d10 with its details for each room), laid on
    the posts of their own halls: see `docs/OVERLAND.md`.
11. **The name word lists and the encounter lines the game can show are in the source** as game data, like the
    bestiary. The rule book itself is not in the repository.

## Testing

- `--sites` as above. `VX_SITE_SIZE=0|1|2` forces every site small, medium or large.
- `tests/stats_test.cpp` checks the dice (sizes, the d10 table, the highest die is the objective), that every
  room can be walked to, that rooms of one level keep apart and that a seed always gives the same site, over
  150 seeds for each kind of site, and that every line of the four site tables names a creature the game has.
- `--bot dungeon` walks from the abbey to the objective room of the dungeon, `--bot` goes on from the cave
  mouth to the objective chamber of the caves, `--bot tower` goes down the stair of the first tower that has
  rooms under it. `VX_ROUTE=1` prints the route and every room's position.
