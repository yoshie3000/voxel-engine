#!/usr/bin/env python3
"""Writes megadungeons/crypt-of-death/mega.txt: the four maps of "Crypt of Death" (Raging Swan Press, 2026, a
Shadowdark gauntlet by Creighton Broadhurst, maps by Tommi Salama) traced by hand onto 5 ft squares, with its
twenty keyed locations in words of our own. Squares are given as on the printed maps (column, row from the
top left of each map) and shifted by the level's margin onto its sheet.

How the book's five parts became four sheets, one under the other (a mega dungeon's levels only go down, one
stair between two of them):
  1 The Crypt          locations 1-6, with the caves beyond the chasm (19, 20) on the same sheet
  2 The Undercrypt     locations 7-10; the stair down leaves the niches east of location 4 (in the book, 4 itself)
  3 The Chapel         locations 11-16; reached by the chimney from the Undercrypt (in the book it climbs)
  4 The Spider Lair    locations 17, 18; reached by the chimney (in the book it climbs)
"""
import os
import sys


class Level:
    def __init__(self, name, w, h, ox=1, oy=1):
        self.name, self.W, self.H, self.OX, self.OY = name, w + 2 * ox, h + 2 * oy, ox, oy
        self.cell, self.doors, self.secret, self.walls = {}, set(), set(), set()
        self.entry = self.exit = None
        self.areas = []

    def fill(self, c0, r0, c1, r1, ch=".", skip=()):
        for r in range(r0, r1 + 1):
            for c in range(c0, c1 + 1):
                if (c, r) not in skip: self.cell[(c, r)] = ch

    def rows(self, r0, lines, c0=0):
        """Rows of signs: '.' stone, anything else is that square."""
        for j, line in enumerate(lines):
            for i, ch in enumerate(line):
                if ch != ".": self.cell[(c0 + i, r0 + j)] = ch

    def put(self, ch, *squares):
        for s in squares: self.cell[s] = ch

    @staticmethod
    def pair(a, b): return (a, b) if a < b else (b, a)

    def door(self, a, b): self.doors.add(self.pair(a, b))
    def secretDoor(self, a, b): self.secret.add(self.pair(a, b))
    def wall(self, a, b): self.walls.add(self.pair(a, b))

    def edge(self, a, b, wallCh):
        if a not in self.cell or b not in self.cell: return " "
        p = self.pair(a, b)
        if p in self.secret: return "S"
        if p in self.doors: return "D"
        if p in self.walls: return wallCh
        return " "

    def drawing(self):
        out = []
        for rr in range(2 * self.H + 1):
            y, line = rr // 2 - self.OY, []
            for cc in range(2 * self.W + 1):
                x, ch = cc // 2 - self.OX, " "
                if rr & 1 and cc & 1:
                    ch = "#" if (x, y) not in self.cell else "E" if (x, y) == self.entry else "X" if (x, y) == self.exit else self.cell[(x, y)]
                    if ch == ",": ch = "."
                elif rr & 1: ch = self.edge((x - 1, y), (x, y), "|")
                elif cc & 1: ch = self.edge((x, y - 1), (x, y), "-")
                line.append(ch)
            out.append("".join(line).rstrip())
        return "\n".join(out)

    def at(self, c0, r0, c1, r1): return "%d %d %d %d" % (c0 + self.OX, r0 + self.OY, c1 + self.OX, r1 + self.OY)
    def sq(self, c, r): return "%d %d" % (c + self.OX, r + self.OY)

    def area(self, n, name, box, kind, text, notes, look="", creatures="", gold=0, items="", events=(), art=""):
        self.areas.append((n, name, self.at(*box), kind, look, creatures, gold, items, text, events, notes, art))

    def text(self):
        for sq in (self.entry, self.exit):
            if sq is not None and sq not in self.cell: raise SystemExit("%s: %s is no square of the map" % (self.name, sq))
        o = "\nlevel: %s\nsquares: %d %d\nfeet: 5\nmap\n%s\n" % (self.name, self.W, self.H, self.drawing())
        for n, name, box, kind, look, creatures, gold, items, text, events, notes, art in self.areas:
            o += "area %d: %s\n  at: %s\n  kind: %s\n" % (n, name, box, kind)
            if look: o += "  look: %s\n" % look
            if creatures: o += "  creatures: %s\n" % creatures
            if gold: o += "  gold: %d\n" % gold
            if items: o += "  items: %s\n" % items
            o += "  text: %s\n" % text
            for ev in events: o += "  event: %s\n" % ev
            o += "  notes: %s\n" % notes
            if art: o += "  art: %s\n" % art
        return o


# ------------------------------------------------------------------ 1: the Crypt (locations 1-6, 19, 20)
def crypt():
    L = Level("The Crypt", 37, 39)
    f = L.fill
    f(15, 36, 16, 38)                                                    # 1 the entry passage
    L.entry = (15, 38)
    # 2 the entrance temple: a nave of eight squares, two side aisles behind long walls
    f(15, 23, 16, 23); f(14, 24, 17, 24); f(13, 25, 18, 25); f(10, 26, 21, 26)
    f(10, 27, 10, 32); f(12, 27, 19, 32); f(21, 27, 21, 32)
    f(10, 33, 21, 34); f(14, 35, 17, 35)
    L.put("o", (13, 27), (13, 29), (13, 31), (18, 27), (18, 29), (18, 31))
    # 3 the trapped corridor and its crossing; the steps down to the crypt proper (in the book they are cut
    # into the temple's floor and run on under it)
    f(15, 17, 16, 22); f(14, 19, 17, 19)
    L.put("^", (15, 21), (16, 21))
    L.door((13, 19), (14, 19)); L.door((17, 19), (18, 19))
    L.door((15, 16), (15, 17)); L.door((16, 16), (16, 17))
    f(14, 14, 17, 16)                                                    # 5 the inner antechamber
    L.door((15, 13), (15, 14)); L.door((16, 13), (16, 14))
    # 6 the chasm: the passage, the broken bridge, the pool, the far abutment with its statues
    f(15, 11, 16, 13); f(14, 10, 17, 10); f(15, 8, 16, 9)
    L.rows(2, ["..........~~~~~..~~~~~",
               ".........~~~~~~..~~~~~~",
               ".........~WWWWWWWWWWWWW~~",
               ".........~WWWWWWWWWWWWWW~",
               ".........~WWWWWWWWWWWWWW~",
               "..........~WWWWWWWWWWWW~~",
               "..........~~~~~..~~~~~~~~",
               "............~~~..~~"])
    f(15, 1, 16, 3)
    # 19, 20 beyond the chasm: a twisting passage and the bear's den
    L.rows(1, ["...........................~~",
               "..........................~~..~~~~~",
               ".........................~~..~~~~~~~",
               "..............................~~~~~~",
               "...............................~~~~",
               "................................~~"])
    L.put("~", (25, 4), (28, 1), (29, 1), (29, 2))
    # the labyrinth west of the crossing, and the stair that led up to the Chapel
    f(2, 8, 3, 18); f(2, 19, 13, 19); f(4, 12, 7, 12); f(6, 13, 7, 13); f(6, 14, 12, 14); f(10, 12, 12, 13)
    f(8, 15, 8, 15); f(10, 15, 10, 15); f(6, 16, 10, 16); f(6, 17, 8, 17); f(8, 18, 8, 18)
    f(11, 17, 12, 18); f(11, 20, 12, 21)
    f(13, 13, 14, 13)                                                    # the secret way from the labyrinth to the chasm passage
    L.secretDoor((12, 13), (13, 13)); L.secretDoor((14, 13), (15, 13)); L.wall((14, 13), (14, 14))
    # 4 the antechamber to the Undercrypts, the stair down, the niches of the labyrinth east of it
    f(18, 19, 21, 19); f(19, 15, 21, 18); f(21, 20, 21, 20)
    f(22, 17, 22, 17); f(23, 15, 23, 19); f(25, 14, 25, 19)
    for r in (15, 17, 19): L.put(".", (24, r), (26, r))
    L.put(".", (27, 17), (28, 17))                                      # the stair down: in the book it leaves area 4 itself; here it needs solid rock ahead of it
    L.exit = (28, 17)
    f(24, 20, 24, 24); f(21, 24, 23, 24); f(21, 25, 21, 25)             # the secret way round to the temple
    L.secretDoor((24, 19), (24, 20)); L.secretDoor((21, 25), (21, 26))

    L.area(1, "Entry Passageway", (15, 36, 16, 38), "empty",
           "Great carven skulls flank the way in. A passage strewn with rubble slopes down into the dark.",
           "The Five wait outside with the rest of their prisoners. Start no wandering encounters before the temple is passed.")
    L.area(2, "Entrance Temple", (12, 26, 19, 33), "treasure",
           "Two lines of stone pillars march up a great hall to a black altar. Behind it a cowled figure of black stone stands fifteen feet high. Your light does not reach the far walls.",
           "Bone darts from the carved skulls (in the book on the stair cut into the floor: 3 in 6 each round, +1 to hit, 1d2; the switch is in the folds of the statue's cloak). Three dead peasants. The altar hides the Talisman of the Dead behind an old gas trap (DC 12 DEX disarms, the gas is inert). A secret door in the north east, opened by a raised stone, leads by a passage with a hidden pit to the labyrinth.",
           look="altar chamber", items="talisman of the dead 50",
           events=("trap; DEX 12 or 1d4; bone darts spray from the carved skulls",),
           art="Unworked ceiling 20 ft up. Black stone altar 8 ft long, rust-red stains, shards of skulls. Statue of Braal in a cowl, no face.")
    L.area(3, "Trapped Corridor", (15, 17, 16, 20), "trap",
           "Dust lies thick here. Three sets of footprints lead on; one of them ends at the lip of an open pit.",
           "An open pit ten feet deep with a dead peasant on its bone stakes, and a hidden one beyond it (1d6, and DC 15 DEX or 1d4 more from the spikes). Iron-banded double doors carved with a grinning skull open north into area 5.",
           events=("trap; DEX 15 or 1d6; the floor drops away onto bone stakes",))
    L.area(4, "Antechamber to the Undercrypts", (19, 15, 21, 18), "monster",
           "Two skulls float above a peasant's body in a welter of blood, chewing. A passage runs east, toward a stair down.",
           "The flying skulls attack if they see the party; left alone for a few minutes they drift off. Tracks of one runner lead down the stair (Ahti Osma, Undercrypt 8a).",
           creatures="1 flying skull at %s, 1 flying skull at %s" % (L.sq(20, 16), L.sq(21, 17)), items="frayed rope 1")
    L.area(5, "Inner Antechamber", (14, 14, 17, 16), "empty",
           "Open coffins stand upright in niches, a yellowed skeleton with a cloven skull in each, to either side of iron-banded double doors.",
           "The doors screech when forced: check for wanderers at once. Coffins hold grave goods (the book's table: a belt, boots, iron spikes, a gold tooth 2 gp, an onyx 5 gp, a morningstar).",
           look="crypt", gold=7, art="Ceiling 15 ft. Skull engravings on the doors' iron bands.")
    L.area(6, "The Chasm", (15, 8, 16, 13), "monster",
           "A stone bridge once crossed the chasm ahead. Its middle arch is gone. Far below, water runs in the dark.",
           "In the book the gap is 20 ft and cannot be crossed, the pool lies 30 ft down and breaks a fall. Here the chasm is a cold pool to wade: the crystal ooze lives in it, and on the far side two statues of skeletons with morningstars come alive. Beyond them are bronze doors green with verdigris that play no part yet. A cave passage leaves the pool's east end for areas 19 and 20.",
           creatures="1 crystal ooze at %s, 1 guardian statue at %s, 1 guardian statue at %s" % (L.sq(13, 6), L.sq(15, 2), L.sq(16, 2)),
           art="Natural rock, 40 ft of dark above the bridge. Still black water.")
    L.area(19, "Twisting Passage", (25, 3, 27, 4), "empty",
           "A narrow natural passage, its floor all fallen rock and broken stalagmites, twists upward.",
           "No wanderers here: the bear keeps them away.")
    L.area(20, "Den of the Shaggy One", (30, 3, 34, 5), "boss",
           "Rubble and gnawed bones cover the floor of a long cave. Something very large is snoring.",
           "The bear sleeps. In the book it can be crept past (three DC 12 checks before four fail) or calmed once awake (DC 12 WIS or DC 15 CHA, three times), and daylight shows at a cave mouth beyond: a way out.",
           creatures="1 bear at %s" % L.sq(32, 4), art="Animal bones, rubble, a draught of fresh air.")
    L.area(21, "Labyrinth Niches", (23, 15, 25, 19), "monster",
           "Four niches each hold a skeleton upright in an open coffin. Two of them have no heads.",
           "Unnumbered in the book (the Labyrinth Corridors). A sleeping flying skull sits on each whole skeleton: 3 in 6 to wake it when the coffin is searched. The two missing heads are the skulls of area 4. A secret door in the south wall leads to the temple.",
           creatures="2 flying skull, 2 headless skeleton")
    return L


# ------------------------------------------------------------------ 2: the Undercrypt (locations 7-10)
def undercrypt():
    L = Level("The Undercrypt", 28, 19)
    f = L.fill
    f(13, 12, 16, 12); f(16, 10, 16, 11)                                 # the stair from area 4
    L.entry = (13, 12)
    f(16, 7, 16, 7); f(15, 8, 17, 8); f(13, 9, 22, 9)                    # 7 and the long passage east
    f(16, 4, 16, 6); L.put(".", (15, 5), (17, 5))
    f(15, 1, 17, 3); f(18, 2, 18, 2)                                     # 8
    f(19, 1, 21, 3); f(22, 2, 22, 2)                                     # 8a
    f(20, 4, 20, 5); f(21, 5, 22, 5)
    f(23, 1, 25, 3); L.put(".", (24, 0), (26, 2), (23, 5))               # the north east hall of coffins
    f(24, 4, 24, 6); f(23, 7, 25, 11); f(24, 12, 24, 12)
    f(23, 13, 25, 17); L.put(".", (24, 18))                             # 10
    f(9, 2, 14, 2); L.put(".", (10, 1), (12, 1))                         # the north passage and its niches
    f(13, 3, 13, 8); L.put(".", (12, 4), (12, 6), (12, 8))
    f(9, 3, 9, 3); f(8, 4, 10, 12); L.put(".", (7, 5), (11, 5), (7, 7), (11, 7))      # 9
    L.put("v", (8, 9), (9, 9), (10, 9)); L.put("o", (9, 12))
    L.put("~", (9, 1), (8, 1), (7, 1))                                   # the foot of the chimney
    L.exit = (7, 1)
    L.door((14, 2), (15, 2)); L.door((22, 2), (23, 2)); L.door((22, 5), (23, 5)); L.door((20, 9), (21, 9)); L.door((24, 12), (24, 13))

    L.area(7, "Entrance Chamber", (15, 8, 17, 9), "treasure",
           "At the foot of the stair a white mosaic of a huge skull gapes across the dusty floor. You step into its mouth. Words are carved in its forehead.",
           "The mosaic is of bone. Speaking \"Praise his Shadowy Glory\" once gives 1d4 HP for good; a second time, DC 18 CON or die. Pushing in the eye sockets opens a niche with a glassy obsidian sacrificial knife (1d4). A faint breeze and confused tracks lead north.",
           items="obsidian sacrificial knife 15")
    L.area(8, "Collapsed Chamber", (15, 1, 17, 3), "empty",
           "A jagged hole gapes in the north wall. Beyond is a far larger dark, the sound of water, and a breath of cold air.",
           "The hole opens on the chasm of the Crypt, 20 ft above its pool. Torchlight flickers from 8a.")
    L.area(80, "Lone Survivor", (19, 1, 21, 3), "npc",
           "A thin man in peasant clothes cowers in a corner, clutching the stub of a torch.",
           "Location 8a. Ahti Osma, a baker taken by the Five on the road to Woodridge: terrified, one scare from hysteria. He has seen areas 1, 2, 3, 4, 7 and 8.",
           creatures="1 friendly ahti osma at %s" % L.sq(21, 1), items="torch 1")
    L.area(9, "Chamber of Skulls", (8, 4, 10, 8), "monster",
           "A short flight of steps cuts this chamber in two. Below them stands a thick tower of skulls, as high as three men.",
           "A skull cloud sleeps on the pillar of skulls until loud noise wakes it, then hunts through the whole Undercrypt. The pillar is bound by magic and can be climbed (DC 12). Shards of onyx and bloodstone sit in the skulls' mouths: 5 gp a round, 60 gp in all. A natural chimney in the north west corner climbs away.",
           creatures="1 skull cloud at %s" % L.sq(9, 7), gold=60,
           art="Walls faced with patterns of bones. The pillar of skulls is 5 ft thick and 15 ft high.")
    L.area(10, "Tomb of the Faithless One", (23, 13, 25, 17), "boss",
           "Tapestries stiff with dust hang round a tomb. On a low stone bier a wasted figure in filthy black vestments lies spread-eagled, nailed there with silver.",
           "Urko Toiva, who betrayed Vilho Antero, now a ghoul. Each round after he sees the living, a growing 1 in 6 chance to wrench free; at half hit points he breaks free at once. He kills one, drags the body off and eats. The Obsidian Dagger of Vinras is in his belt; four silver spikes (5 gp each) pin him. The tapestries fall on the careless (DC 12 DEX).",
           look="crypt", creatures="1 ghoul at %s" % L.sq(24, 15), items="obsidian dagger of vinras 100, silver spike 5, silver spike 5, silver spike 5, silver spike 5")
    return L


# ------------------------------------------------------------------ 3: the Chapel of Horrors (locations 11-16)
def chapel():
    L = Level("The Chapel of Horrors", 28, 18)
    f = L.fill
    L.put("~", (10, 0), (10, 1), (10, 2), (10, 3), (9, 3), (11, 2), (12, 2))          # 11 the chimney
    L.entry = (10, 0); L.exit = (12, 2)
    f(6, 3, 8, 4); f(7, 5, 8, 6)                                         # the landing and the stair that led down to the Crypt
    f(7, 7, 11, 7); f(7, 8, 12, 8); f(7, 9, 14, 10); f(11, 11, 14, 11); f(12, 12, 14, 12)       # 12
    f(6, 8, 6, 8); f(3, 7, 5, 15); f(6, 14, 6, 14)                       # 15 and its two gates
    f(7, 13, 9, 16); f(10, 15, 10, 15)                                   # 14
    f(11, 14, 13, 16); f(12, 13, 12, 13)                                 # 13
    f(14, 15, 17, 15)                                                    # the secret way from the vestry to the chapel
    f(18, 6, 22, 6); f(17, 7, 23, 7); f(16, 8, 24, 8); f(15, 9, 25, 12); f(16, 13, 24, 13); f(17, 14, 23, 14); f(18, 15, 22, 15)      # 16
    L.put("o", (18, 8), (20, 8), (16, 9), (16, 12), (18, 13), (20, 13))
    L.door((5, 8), (6, 8)); L.door((5, 14), (6, 14)); L.door((12, 12), (12, 13))
    L.door((14, 10), (15, 10)); L.door((14, 11), (15, 11))
    L.secretDoor((13, 15), (14, 15)); L.secretDoor((17, 15), (18, 15)); L.wall((17, 14), (17, 15))

    L.area(11, "The Chimney", (9, 2, 11, 3), "empty",
           "A narrow chimney of raw rock leads on into darkness. A cool draught comes down it, carrying a smell of carrion.",
           "In the book the chimney climbs 40 ft from here to the spider lair, drops 20 ft to the Undercrypt, and a fissure opens on the chasm. Easy to climb when not pressed (DC 9 in a fight).")
    L.area(12, "The Processional", (7, 7, 11, 10), "trap",
           "Carvings of murder and betrayal cover the walls of a hall. An iron gate bars a passage west. To the east, runes glow a soft purple on double doors.",
           "Over the doors: \"Praise the Shadow\". Opening them sets off the glyph (2d6, DC 12 DEX halves) in the two squares before them, once; opened from a distance it bursts harmlessly, and whoever chants Braal's name with his symbol in hand passes freely. DC 15 DEX or INT wipes the glyph away.",
           events=("trap; DEX 12 or 2d6; the glyph on the doors bursts",))
    L.area(13, "Vestry", (11, 14, 13, 16), "treasure",
           "Crumbling chests and shelves line the south wall. A dozen black and grey cloaks hang from pegs, two of them furred with white mould.",
           "Among the rubbish: a morningstar, an iron unholy symbol of Braal (the key to the two gates), two azurites (10 gp each), wood and cloaks enough for six poor torches. Behind the mouldy cloaks a secret door opens on a passage to the chapel.",
           look="storeroom", items="morningstar 8, unholy symbol of Braal 5, azurite 10, azurite 10, torch 1, torch 1")
    L.area(14, "Empty Chamber", (7, 13, 9, 16), "treasure",
           "Shapeless shadow-things swallow men, elves and dwarves in the carvings on these walls. An iron gate closes an arch to the west.",
           "Six of the carved shadows have eyes of snowflake obsidian (10 gp each; DC 9 DEX to prise one out, a bad failure shatters it). The gate: DC 18 to force or pick, or Braal's symbol turned in the hollow beside it.",
           items="snowflake obsidian 10, snowflake obsidian 10, snowflake obsidian 10, snowflake obsidian 10, snowflake obsidian 10, snowflake obsidian 10")
    L.area(15, "Haunted Oubliettes", (3, 7, 5, 15), "npc",
           "Six holes, two feet square, pierce the floor of a long room. From the nearest one a voice begins to plead.",
           "Bottle-shaped pits 10 ft deep (DC 18 to climb out). In each lingers a haunt that begs to be carried out of the crypt in a living body, and blesses whoever does it: A Ilja Auvo, urchin (thievery for five checks); B Konrad Ilma, ranger (+1 to ranged attacks); C Mateli Otra, minstrel (sleep); D Anrra Gimsten, dwarf scholar (light); E Allyshe Natiyrr, elf apprentice (magic missile); F Jegor Tornia, half-orc acolyte (cure wounds). The haunts are not played by the game yet.",
           look="cells", events=("lock; DEX 18",))
    L.area(16, "Chapel of Shadows", (16, 9, 25, 12), "boss",
           "Two rows of pillars carved like waves flank a pit heaped with bones. Beyond it steps climb into the dark, to an altar hung with rusted manacles.",
           "The shadow gibberer lies in the bone pit and strikes when the bones are stirred: its bite drains 1d4 Strength, and its gibbering sends those near it wandering (DC 12 WIS). On the altar lies the great morningstar Skull Crusher. A secret door in the south west leads back to the vestry.",
           look="altar chamber", creatures="1 shadow gibberer at %s" % L.sq(19, 10), items="skull crusher 150",
           art="Ceiling 20 ft. Altar 4 ft high and 10 ft long, skulls on its sides, old blood. A bone pit 15 ft deep, nearly full.")
    return L


# ------------------------------------------------------------------ 4: the Spider Lair (locations 17, 18)
def spiderLair():
    L = Level("The Spider Lair", 28, 14)
    L.rows(0, ["............................",
               ".....~~~....~..~~...........",
               "....~~..~.~~~~~~~~...~......",
               "....~~..~.~~~~~~~~~~~~..~~..",
               ".....~~~~.~~...~~~~~~~~.~~..",
               "...~~~~~~~~~...~~~~~~~~~~~~.",
               "...~~~~~~~~~~..~.~~~~~~~~~~.",
               "......~~~~~~~~~~.~~~~~~~~...",
               "......~~~..~~~...~~~~~~~~...",
               "......~~....~~....~~~~~~~~..",
               ".....~~.~~~~~~....~~~~~~~...",
               ".....~...~~~~~~....~~~~~....",
               ".............~.........~~~..",
               "........................~~~."])
    L.entry = (5, 11)
    L.area(17, "Spiders' Haunt", (6, 5, 9, 7), "mob",
           "Thick, dusty webs sheet the walls and hang from the roof of a cavern. Shapes are bound up in them. The air reeks of rot.",
           "Spiders past counting. Every fight here has a 1 in 6 chance of waking the Mother in area 18. Disturbing a web to reach a body draws spiders. The book's victims carry a staff, a spear, a shield with a rearing stag, a lantern, a greataxe and a few coins.",
           creatures="2 spider at %s, 1 spider swarm at %s, 2 spider at %s" % (L.sq(7, 6), L.sq(12, 3), L.sq(11, 10)), gold=12, items="spear 5, lantern 5",
           art="Grey webs wall to wall, bones and rusted gear underfoot.")
    L.area(18, "Den of the Mother", (18, 5, 23, 10), "boss",
           "Webs fill this cave from floor to roof. In the middle of them sleeps a black spider the size of a horse. Bones litter the floor.",
           "The Mother. In the book daylight shows at a cave mouth beyond her, and she will not follow into the sun; she can be crept past (three DC 12 checks before four fail) and the webs burn (1d4 a round to whatever is in them).",
           creatures="1 the mother at %s, 2 spider at %s" % (L.sq(21, 7), L.sq(19, 9)), gold=23, items="gold earring 15, greataxe 10, steel shield 10",
           art="Dense webs, bones mixed with rubble.")
    return L


HEAD = """; Crypt of Death, a Shadowdark gauntlet by Creighton Broadhurst (Raging Swan Press, 2026), as Josh gave it:
; its four maps traced by hand onto 5 ft squares, its twenty locations in words of our own.
; Written by tools/make_crypt_mega.py, which also says how the book's parts became four levels.
megadungeon: Crypt of Death
theme: ruin
danger: deadly
table: tomb
rest: rolled
story: Vilho Antero, high priest of Braal the Hated, lies in a tomb-vault in the hills east of Woodridge. A band of cut-throats called the Five has found it, and drives its prisoners in ahead to spring the traps.
art: Smooth worked stone, dust, upright coffins in wall niches, skulls carved on every door. Bones on the walls of the Undercrypt. Raw rock, webs and still black water in the caves.
wandering: 2 skeleton; patrolling mindlessly
wandering: 2 flying skull; they gnaw whoever they kill
wandering: 1 flying skull
wandering: 1 skeleton
wandering: 1 headless skeleton
wandering: 1 spider; it drops from above
creature: flying skull = stingbat
creature: headless skeleton = skeleton
creature: crystal ooze = gray ooze
creature: guardian statue = animated armor
creature: skull cloud = giant bat
creature: shadow gibberer = shadow
creature: spider = spider swarm
creature: the mother = giant spider
creature: bear = smilodon
creature: ahti osma = peasant
"""


def main():
    out = HEAD
    for lv in (crypt(), undercrypt(), chapel(), spiderLair()): out += lv.text()
    d = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "megadungeons", "crypt-of-death")
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, "mega.txt"), "w").write(out)
    print("wrote", os.path.normpath(os.path.join(d, "mega.txt")))


if __name__ == "__main__":
    main()
