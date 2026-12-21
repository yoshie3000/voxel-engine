#!/usr/bin/env python3
"""Writes megadungeons/examples/forge-of-the-metallic-sisters/mega.txt: the map of the one-page adventure
"Forge of the Metallic Sisters" (K. Dionne, 2026, for Shadowdark RPG) traced by hand onto 5 ft squares, with
its eight keyed rooms. Squares are given as on the printed map (column, row from its top corridor) and
shifted by OX, OY onto the sheet."""
import os

OX, OY, W, H = 1, 2, 35, 26
cell, region, feat = {}, {}, {}


def fill(name, c0, r0, c1, r1, skip=()):
    for r in range(r0, r1 + 1):
        for c in range(c0, c1 + 1):
            if (c, r) not in skip: cell[(c, r)] = "."; region[(c, r)] = name


# passages north and west, the vault, the library, the golem's room
fill("A", 3, 0, 16, 0); fill("A", 3, 1, 3, 10); fill("A", 13, 1, 13, 1)
fill("8", 17, -1, 21, 1, skip=((21, -1), (21, 1)))
fill("2", 0, 11, 6, 15)
fill("1", 2, 16, 4, 22)
# the middle: passage, the Rheingold, the way north to the lava, the passage east, the lightning rods
fill("B", 5, 19, 10, 19); fill("B", 11, 18, 11, 20); fill("B", 12, 17, 16, 21)
fill("B", 12, 13, 13, 16); fill("B", 14, 14, 18, 14)
fill("B", 19, 8, 25, 14, skip=((19, 8), (20, 8), (19, 9), (24, 8), (25, 8), (25, 9)))
for p in ((22, 9), (20, 10), (24, 10), (20, 12), (24, 12), (22, 13)): feat[p] = "o"
# east: passage to the dross room, the dross room with the way in, the menders
fill("C", 26, 11, 29, 11); fill("C", 29, 12, 29, 14)
fill("6", 29, 15, 30, 15); fill("6", 28, 16, 31, 16); fill("6", 27, 17, 31, 20); fill("6", 32, 18, 32, 18)
fill("4", 21, 16, 24, 22); fill("4", 25, 17, 26, 21); fill("4", 17, 19, 20, 19)
# the forge: an island at the north end of a sea of lava
LAVA_ROWS = {2: (10, 15), 3: (9, 16), 4: (8, 17), 5: (8, 17), 6: (8, 17), 7: (8, 17), 8: (8, 17), 9: (8, 17), 10: (9, 16), 11: (10, 15), 12: (11, 14)}
for r, (c0, c1) in LAVA_ROWS.items():
    fill("7", c0, r, c1, r)
    for c in range(c0, c1 + 1):
        if not (2 <= r <= 4 and 10 <= c <= 15): feat[(c, r)] = "L"
ENTRY = (32, 18)

SECRET = [((3, 10), (3, 11))]         # behind the library's bookshelf, the way round to the vault
DOORS = [((16, 0), (17, 0)), ((3, 15), (3, 16)), ((4, 19), (5, 19)), ((16, 19), (17, 19)),
         ((26, 19), (27, 19)), ((25, 11), (26, 11)), ((29, 14), (29, 15)), ((12, 12), (12, 13)), ((13, 12), (13, 13))]
OPEN = [((13, 1), (13, 2))]


def edge(a, b):
    """'D', a wall or open between two neighbouring squares."""
    if a not in cell or b not in cell: return " "
    if (a, b) in SECRET or (b, a) in SECRET: return "S"
    if (a, b) in DOORS or (b, a) in DOORS: return "D"
    if (a, b) in OPEN or (b, a) in OPEN or region[a] == region[b]: return " "
    return None


def drawing():
    rows = []
    for rr in range(2 * H + 1):
        y, line = rr // 2 - OY, []
        for cc in range(2 * W + 1):
            x, ch = cc // 2 - OX, " "
            if rr & 1 and cc & 1:
                ch = "#" if (x, y) not in cell else "E" if (x, y) == ENTRY else feat.get((x, y), ".")
            elif rr & 1:
                e = edge((x - 1, y), (x, y)); ch = "|" if e is None else e
            elif cc & 1:
                e = edge((x, y - 1), (x, y)); ch = "-" if e is None else e
            line.append(ch)
        rows.append("".join(line).rstrip())
    return "\n".join(rows)


def at(c0, r0, c1, r1): return "%d %d %d %d" % (c0 + OX, r0 + OY, c1 + OX, r1 + OY)
def sq(c, r): return "%d %d" % (c + OX, r + OY)


AREAS = [
    (1, "Guardian Golem", at(2, 16, 4, 22), "monster", "", "1 stone golem at " + sq(3, 17), 0, "",
     "A grand archway carved with suns and moons opens into a high, narrow room. A stone figure stands before the far door.",
     "Gravity flips every other round once the party is inside (DC 15 DEX or 3d6 falling damage, the golem is immune). The golem does not leave the room. The room is 30 ft high.",
     "Tall and narrow, suns and moons carved round the arch."),
    (2, "Schematics Room", at(0, 11, 6, 15), "npc", "storeroom", "1 friendly bronze scholar at %s, 1 friendly bronze scholar at %s" % (sq(0, 12), sq(6, 14)), 0, "scroll of the Kytherian Mechanism",
     "Ivory shelves burst with books and scrolls. Two thin bronze men in scholar's robes shriek and drop their armloads of schematics.",
     "Argot and Hestus, twin automatons, witty and talkative, younger brothers of the sisters. They warn that the sisters allow the forge only for a just cause. A scroll here shows where the Kytherian Mechanism lies. A secret door behind a bookshelf leads north to area 8.",
     "Ivory shelves, books and scrolls, schematics on the floor."),
    (3, "The Rheingold", at(12, 17, 16, 21), "treasure", "altar chamber", "", 0, ", ".join(["gold ingot 100"] * 15),
     "A stack of gold ingots sits on an altar draped with blue silk. Each is stamped with a long-necked dragon.",
     "15 ingots, 100 gp each. Each time someone takes one: DC 15 CHA or lose 1d6 XP (a level can be lost). A worn thing forged of 3 or more ingots makes its wearer immune to one kind of dragon breath.",
     "Blue silk over the altar, gold stamped with a dragon."),
    (4, "Automaton Menders", at(21, 16, 24, 22), "npc", "wizard's lab",
     "1 wary automaton at %s, 1 wary automaton at %s, 1 wary automaton at %s, 1 wary automaton at %s" % (sq(23, 16), sq(21, 17), sq(24, 20), sq(22, 21)), 0, "wand of warding, potion of healing",
     "Willowy figures of scrap wood, glass and metal tinker at workshop tables under stained glass lamps.",
     "Four automatons, as peasants. Halting Common, fearful of outsiders, cowering at the first sign of trouble. One has a Wand of Warding set in its leg, another a Potion of Healing in its driftwood ribcage.",
     "Workshop tables, stained glass lamps, scrap wood, glass and metal."),
    (5, "Magic Lightning Rods", at(19, 8, 25, 14), "trap", "", "", 0, "wand of lightning bolts",
     "Six metal poles jut from the floor in a circle. Blue lightning leaps from one to another.",
     "Each round an arc joins two random poles (DC 12 DEX or 3d6 damage in its path). A weapon held in the arc is +2 and magical for an hour. A socket under a floor tile holds a Wand of Lightning Bolts; taking it stops the poles.",
     "Six bare metal poles, blue arcs."),
    (6, "Dross Room", at(27, 17, 31, 20), "mob", "", "1 rust monster at %s, 1 rust monster at %s, 1 rust monster at %s" % (sq(28, 16), sq(30, 20), sq(27, 20)), 0, "bellows carved with a tornado",
     "Rust-coloured beasts pick through piles of slag. The way out is the stair behind you.",
     "Three rust monsters. Among the slag lies a bellows carved with a tornado: puffed at steam wyrds it frees them. A barred chute in the floor leads outside (DC 20 STR to open).",
     "Slag heaps, rust, a barred chute in the floor."),
    (7, "The Cosmic Forge", at(10, 2, 15, 4), "boss", "forge", "1 metallic sister at %s, 1 metallic sister at %s, 1 metallic sister at %s" % (sq(12, 2), sq(11, 4), sq(15, 4)), 0, "",
     "Beyond a sea of black lava dotted with pale points of light, three winged women of filigreed metal stand about a grand, ivory-white forge.",
     "The Leaden Crone (no hostile spell within near of her), the Bronze Maiden (casts fireball in place of attacks), the Silver Mother (heals 3d6 in place of attacks). The lava cuts light timers to 15 minutes and deals 5d10 a round. Once every 100 years the forge turns a pile of ingots into a magical thing of the same size.",
     "Ivory-white forge, black lava with pale points of light, metal wings."),
    (8, "Ingot Vault", at(17, -1, 20, 1), "treasure", "vault", "", 3000, "",
     "Behind a massive door with a great spinning wheel, a neat pyramid of gold ingots sits on the floor.",
     "30 ingots, 100 gp each. The door: DC 21 DEX to pick, or any sister opens it with a touch.",
     "A wheel-locked door, a pyramid of ingots."),
]

# what happens in the rooms, as the game plays it (docs/MEGA_DUNGEONS.md, "Room events")
EVENTS = {
    1: ("gravity; every other round; DEX 15 or 3d6",),
    3: ("curse; CHA 15 or lose 1d6 xp",),
    5: ("lightning; every round; DEX 12 or 3d6; until the treasure is taken",),
    7: ("dim; light burns 4 times as fast",),
    8: ("lock; DEX 21",),
}

HEAD = """; Forge of the Metallic Sisters, a one-page adventure by K. Dionne (2026) for Shadowdark RPG, as Josh gave it:
; the map traced by hand onto 5 ft squares, the eight rooms of its key. Written by tools/make_forge_mega.py.
megadungeon: Forge of the Metallic Sisters
theme: ruin
danger: risky
rest: empty
story: The Bronze Maiden, the Silver Mother and the Leaden Crone guard the Cosmic Forge, where anything can be made real.
art: Worked stone, brass and ivory. Steam in the passages, slag and rust by the way in, a sea of black lava under the forge.
wandering: 1d4 rust monster; starving
wandering: 2 steam wyrd; patrolling, cloaked in steam, see the bellows in area 6
wandering: 1d4 primordial slime
wandering: 1 electrum ghost; the ghost of the slain electrum sister
creature: stone golem = animated armor
creature: bronze scholar = peasant
creature: automaton = peasant
creature: rust monster = ankheg
creature: metallic sister = seraph
creature: steam wyrd = shadow
creature: primordial slime = gray ooze
creature: electrum ghost = wight

level: The Forge
squares: %d %d
feet: 5
map
""" % (W, H)


def main():
    out = HEAD + drawing() + "\n"
    for n, name, box, kind, look, creatures, gold, items, text, notes, art in AREAS:
        events = EVENTS.get(n, ())
        out += "area %d: %s\n  at: %s\n  kind: %s\n" % (n, name, box, kind)
        if look: out += "  look: %s\n" % look
        if creatures: out += "  creatures: %s\n" % creatures
        if gold: out += "  gold: %d\n" % gold
        if items: out += "  items: %s\n" % items
        out += "  text: %s\n" % text
        for ev in events: out += "  event: %s\n" % ev
        out += "  notes: %s\n  art: %s\n" % (notes, art)
    d = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "megadungeons", "examples", "forge-of-the-metallic-sisters")
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, "mega.txt"), "w").write(out)
    print("wrote", os.path.normpath(os.path.join(d, "mega.txt")))


if __name__ == "__main__":
    main()
