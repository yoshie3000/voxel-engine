#!/usr/bin/env python3
"""Writes megadungeons/examples/hollow-deeps/mega.txt: a stand-in mega dungeon of three large levels, laid out by a
fixed random seed, in the format docs/MEGA_DUNGEONS.md describes. It exists to try the mega dungeon code on something
of the right size; a real mega dungeon is drawn in tools/mega_creator.html."""
import heapq, random, sys

STONE, FLOOR, CAVE = 0, 1, 2
DX, DY = (1, -1, 0, 0), (0, 0, 1, -1)          # east, west, south, north
STEP = ">", "<", "v", "^"

class Level:
    def __init__(s, W, H, rng):
        s.W, s.H, s.rng = W, H, rng
        s.cell = [[STONE] * W for _ in range(H)]
        s.room = [[-1] * W for _ in range(H)]
        s.feat = {}                    # (x, y) -> character
        s.edges = {}                   # (x, y, dir) -> "W" or "D", dir 0 east or 2 south
        s.rooms = []                   # (x0, y0, x1, y1) inclusive
        s.ent = s.exit = None
        s.links = []

    def edge(s, x, y, d, v):
        if d == 1: x, d = x - 1, 0
        if d == 3: y, d = y - 1, 2
        s.edges[(x, y, d)] = v

    def place_rooms(s, n, cave_share=0.0):
        tries = 0
        while len(s.rooms) < n and tries < 4000:
            tries += 1
            w, h = s.rng.randint(4, 9), s.rng.randint(4, 8)
            x0, y0 = s.rng.randint(4, s.W - w - 4), s.rng.randint(3, s.H - h - 3)
            if any(x0 - 3 <= r[2] and x0 + w + 2 >= r[0] and y0 - 3 <= r[3] and y0 + h + 2 >= r[1] for r in s.rooms): continue
            i = len(s.rooms); s.rooms.append((x0, y0, x0 + w - 1, y0 + h - 1))
            cave = s.rng.random() < cave_share
            for y in range(y0, y0 + h):
                for x in range(x0, x0 + w):
                    if cave and (x in (x0, x0 + w - 1)) and (y in (y0, y0 + h - 1)): continue      # a cave's corners stay rock
                    s.cell[y][x] = CAVE if cave else FLOOR; s.room[y][x] = i
            if not cave and w >= 6 and h >= 6:
                for px, py in ((x0 + 1, y0 + 1), (x0 + w - 2, y0 + 1), (x0 + 1, y0 + h - 2), (x0 + w - 2, y0 + h - 2)): s.feat[(px, py)] = "o"

    def path(s, starts, goal_test):
        """The cheapest way through stone and passages from any of starts to a cell goal_test accepts."""
        dist, prev, heap = {}, {}, []
        for c in starts: dist[c] = 0; heapq.heappush(heap, (0, c))
        while heap:
            d, c = heapq.heappop(heap)
            if d > dist[c]: continue
            if goal_test(c):
                out = [c]
                while c in prev: c = prev[c]; out.append(c)
                return out[::-1]
            for k in range(4):
                x, y = c[0] + DX[k], c[1] + DY[k]
                if x < 1 or y < 1 or x >= s.W - 1 or y >= s.H - 1 or s.room[y][x] >= 0: continue
                near = sum(1 for j in range(4) if s.room[y + DY[j]][x + DX[j]] >= 0)
                nd = d + (1 if s.cell[y][x] != STONE else 3) + near * 4 + s.rng.random() * 0.3
                if nd < dist.get((x, y), 1e9): dist[(x, y)] = nd; prev[(x, y)] = c; heapq.heappush(heap, (nd, (x, y)))
        return None

    def border(s, i):
        """Cells just outside room i, each with the room square it touches and the direction from that square."""
        x0, y0, x1, y1 = s.rooms[i]; out = {}
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                if s.room[y][x] != i: continue
                for k in range(4):
                    a, b = x + DX[k], y + DY[k]
                    if 0 < a < s.W - 1 and 0 < b < s.H - 1 and s.room[b][a] < 0: out.setdefault((a, b), (x, y, k))
        return out

    def carve(s, way, kind=FLOOR):
        for x, y in way:
            if s.cell[y][x] == STONE: s.cell[y][x] = kind

    def link(s, a, b):
        ba, bb = s.border(a), s.border(b)
        way = s.path(list(ba), lambda c: c in bb)
        if not way: return False
        cave = any(s.cell[y][x] == CAVE for i in (a, b) for (x, y, _k) in [s.border(i)[c] for c in list(s.border(i))[:1]])
        s.carve(way, CAVE if cave and s.cell[ba[way[0]][1]][ba[way[0]][0]] == CAVE and s.cell[bb[way[-1]][1]][bb[way[-1]][0]] == CAVE else FLOOR)
        for end, bd in ((way[0], ba), (way[-1], bb)):
            x, y, k = bd[end]
            s.doors.add((x, y, k))
        s.links.append((a, b, way))
        return True

    def connect(s, extra):
        s.doors = set()
        mids = [((r[0] + r[2]) / 2, (r[1] + r[3]) / 2) for r in s.rooms]
        d = lambda a, b: abs(mids[a][0] - mids[b][0]) + abs(mids[a][1] - mids[b][1])
        done, deg = {0}, [0] * len(s.rooms)
        while len(done) < len(s.rooms):
            a, b = min(((a, b) for a in done for b in range(len(s.rooms)) if b not in done), key=lambda p: d(*p))
            if s.link(a, b): deg[a] += 1; deg[b] += 1
            done.add(b)
        s.tree_links = len(s.links); s.deg = deg
        for _ in range(extra):
            a = s.rng.randrange(len(s.rooms))
            b = min((b for b in range(len(s.rooms)) if b != a and not any({a, b} == {l[0], l[1]} for l in s.links)), key=lambda b: d(a, b), default=None)
            if b is not None: s.link(a, b)

    def to_edge(s, i, east):
        """A passage from room i to the page's west or east edge; its last square is a dead end."""
        bd = s.border(i)
        x_goal = s.W - 2 if east else 1
        way = s.path(list(bd), lambda c: c[0] == x_goal and s.cell[c[1]][c[0]] == STONE and s.cell[c[1] - 1][c[0]] == STONE and s.cell[c[1] + 1][c[0]] == STONE)
        s.carve(way); s.doors.add(bd[way[0]])
        return way[-1]

    def finish(s):
        # walls between a room and every floor square that is not its own, but for its doorways
        for y in range(s.H):
            for x in range(s.W):
                i = s.room[y][x]
                if i < 0: continue
                for k in range(4):
                    a, b = x + DX[k], y + DY[k]
                    if s.cell[b][a] == STONE or s.room[b][a] == i: continue
                    if (x, y, k) in s.doors: s.edge(x, y, k, "D" if s.cell[y][x] == FLOOR and s.rng.random() < 0.7 else " ")
                    else: s.edge(x, y, k, "W")
        # a flight of steps down into rooms that have one way in only
        for a, b, way in s.links[:s.tree_links]:
            leaf = b if s.deg[b] == 1 else a if s.deg[a] == 1 else None
            if leaf is None or len(way) < 5 or s.rng.random() < 0.4: continue
            if any(l is not (a, b, way) and leaf in l[:2] for l in s.links): continue
            if any(sum(1 for k in range(4) if s.cell[c[1] + DY[k]][c[0] + DX[k]] != STONE) != 2 for c in way[1:-1]): continue      # a passage others join
            seq = way if leaf == b else way[::-1]
            for j in range(1, len(seq) - 2):
                (px, py), (x, y), (nx, ny) = seq[j - 1], seq[j], seq[j + 1]
                if (x - px, y - py) == (nx - x, ny - y) and s.cell[y][x] == FLOOR:
                    s.feat[(x, y)] = STEP[(DX.index(nx - x) if nx != x else 2 + DY[2:].index(ny - y))]
                    break

    def text(s):
        # no pillar in line with a way into its room: whoever comes through the opening walks straight on
        for (px, py), ch in list(s.feat.items()):
            if ch != "o": continue
            i = s.room[py][px]; x0, y0, x1, y1 = s.rooms[i]
            if any(s.cell[b][a] != STONE for a, b in ((x0 - 1, py), (x1 + 1, py), (px, y0 - 1), (px, y1 + 1))): del s.feat[(px, py)]
        rows = []
        for r in range(2 * s.H + 1):
            y, line = r // 2, []
            for c in range(2 * s.W + 1):
                x, ch = c // 2, " "
                if r & 1 and c & 1:
                    ch = "#" if s.cell[y][x] == STONE else "E" if (x, y) == s.ent else "X" if (x, y) == s.exit else s.feat.get((x, y), "~" if s.cell[y][x] == CAVE else ".")
                elif r & 1: ch = {"W": "|", "D": "D"}.get(s.edges.get((x - 1, y, 0), " "), " ")
                elif c & 1: ch = {"W": "-", "D": "D"}.get(s.edges.get((x, y - 1, 2), " "), " ")
                line.append(ch)
            rows.append("".join(line).rstrip())
        return "\n".join(rows)

LEVELS = [
    ("The Outer Halls", 64, 46, 20, 0.12,
     [("4 goblin", 10), ("3 goblin, 1 hobgoblin", 25), ("2 bandit", 30), ("5 giant rat", 0), ("2 hobgoblin", 40), ("1 bugbear", 60), ("3 dire rat", 0), ("2 orc", 35)],
     "Broken pillars line a hall the roots have reached. Someone has swept the dust from the stair.",
     ("The Warlord's Hall", "1 bugbear, 4 hobgoblin", 300, "A banner of stitched hides hangs over a seat of piled shields.")),
    ("The Crypts of the Nameless", 70, 50, 24, 0.1,
     [("4 skeleton", 20), ("3 zombie", 0), ("2 ghoul", 60), ("6 skeleton", 40), ("1 shadow", 80), ("2 animated armor", 50), ("3 cultist, 1 acolyte", 70), ("1 gray ooze", 0)],
     "The air is cold and still. Niches in the walls hold the dead, row upon row.",
     ("The Sealed Tomb", "1 wight, 4 skeleton", 600, "The lid of the great sarcophagus lies broken on the floor.")),
    ("The Sunless Hollows", 60, 44, 16, 0.6,
     [("2 giant spider", 30), ("1 ettercap, 2 giant spider", 90), ("4 mushroomfolk", 0), ("1 gray ooze", 20), ("3 giant centipede", 0), ("2 darkmantle", 40), ("2 violet fungus", 0), ("3 deep one", 80)],
     "Worked stone gives way to living rock. Water drips somewhere below.",
     ("The Brood Mother's Web", "1 ettercap, 4 giant spider, 2 spider swarm", 1200, "Webs as thick as sailcloth hang from the roof, heavy with what they have caught.")),
]

LOOKS = [
    [("pillared hall", "The Hall of Pillars", "Rows of great pillars march into the dark, a torch guttering on each."),
     ("battle room", "The Round Hall", "Broken shields and old bones lie where they fell on the round floor."),
     ("cells", "The Cells", "Iron bars line both walls. Most of the doors hang open."),
     ("torture chamber", "The Torture Chamber", "A rack, a hanging cage, and irons still warm in the brazier."),
     ("wizard's lab", "The Wizard's Laboratory", "Glass gleams on a long table. Something still bubbles over the furnace."),
     ("storeroom", "The Storeroom", "Shelves, casks and crates under a skin of dust."),
     ("vault", "The Vault", "Coin lies heaped in the middle of the floor, and no dust has settled on it.")],
    [("altar chamber", "The Dark Altar", "Candles burn on a black altar. The stone beneath them is stained."),
     ("crypt", "The Crypt of the Abbots", "Stone figures watch from their niches over the tombs."),
     ("vault", "The Reliquary Vault", "Gold on every shelf, and the tracks of bare feet in the dust."),
     ("crypt", "The Lesser Crypt", "One of the lids has been thrown down from inside."),
     ("pillared hall", "The Undercroft", "The pillars here are older than the abbey above."),
     ("cells", "The Penitents' Cells", "The straw in the cells is fresh."),
     ("wizard's lab", "The Embalmers' Room", "Jars of all colours, and a smell of spice and rot.")],
    [("altar chamber", "The Drowned Shrine", "An altar older than the masonry around it."),
     ("storeroom", "The Miners' Store", "Whoever left these stores meant to come back.")]]
BOSS_LOOK = ["throne room", "crypt", ""]

def main(out):
    rng = random.Random(20261220)
    rng2 = random.Random(77)
    o = ["; A stand-in mega dungeon written by tools/make_example_mega.py: three large levels to try the code on.",
         "megadungeon: The Hollow Deeps", "theme: ruin", "danger: risky", "rest: rolled",
         "story: Three levels of halls, crypts and caves under a ruined abbey. A stand-in until a drawn mega dungeon takes its place.",
         "art: Grey-brown dressed stone in large blocks, round arches and ribbed vaults, torches in iron brackets, wet flagstones, bones and fallen masonry. Where a wall has broken, raw cave shows behind it.",
         "reference: reference/dungeon_board_1_rooms.jpg", "reference: reference/dungeon_board_2_halls_and_caves.jpg", "reference: reference/dungeon_board_3_unique_rooms.jpg",
         "wandering: 1d4 giant rat", "wandering: 1d4 skeleton", "wandering: 2 ghoul", "wandering: 1d6 goblin", ""]
    for li, (name, W, H, n, caves, table, first_text, boss) in enumerate(LEVELS):
        while True:
            L = Level(W, H, rng)
            L.place_rooms(n, caves)
            L.connect(max(2, n // 5))
            order = sorted(range(len(L.rooms)), key=lambda i: L.rooms[i][0])
            west = next(i for i in order if L.cell[L.rooms[i][1] + 1][L.rooms[i][0]] == FLOOR or caves)
            L.ent = L.to_edge(west, False)
            east = order[-1]
            if li + 1 < len(LEVELS): L.exit = L.to_edge(east, True)
            L.finish()
            if len(L.rooms) >= n - 3: break
        o += ["level: " + name, "squares: %d %d" % (W, H), "feet: 5", "map", L.text()]
        far = max(range(len(L.rooms)), key=lambda i: L.rooms[i][0] + (0 if i == east and L.exit else 5)) if li + 1 == len(LEVELS) else None
        boss_room = far if far is not None else max((i for i in range(len(L.rooms)) if i not in (west, east)), key=lambda i: (L.rooms[i][2] - L.rooms[i][0]) * (L.rooms[i][3] - L.rooms[i][1]))
        # the rooms the place is known for: the largest worked rooms are furnished as these, in this order
        masonry = lambda i: L.cell[L.rooms[i][1] + 1][L.rooms[i][0] + 1] == FLOOR
        big = sorted((i for i in range(len(L.rooms)) if i not in (west, east, boss_room) and masonry(i) and L.rooms[i][2] - L.rooms[i][0] >= 4 and L.rooms[i][3] - L.rooms[i][1] >= 4),
                     key=lambda i: -(L.rooms[i][2] - L.rooms[i][0]) * (L.rooms[i][3] - L.rooms[i][1]))
        look_of = dict(zip(big, LOOKS[li]))
        for i, (x0, y0, x1, y1) in enumerate(L.rooms):
            key = i + 1
            if i == boss_room:
                o += ["area %d: %s" % (key, boss[0]), "  at: %d %d %d %d" % (x0, y0, x1, y1), "  kind: boss"] + (["  look: " + BOSS_LOOK[li]] if BOSS_LOOK[li] and masonry(i) else []) + ["  creatures: " + boss[1], "  gold: %d" % boss[2], "  text: " + boss[3]]
                continue
            if i in look_of:
                look, name, text = look_of[i]
                o += ["area %d: %s" % (key, name), "  at: %d %d %d %d" % (x0, y0, x1, y1)]
                if look == "vault": o += ["  kind: treasure", "  look: " + look, "  gold: %d" % (900 * (li + 1)), "  items: a jewelled circlet 250, a silver ewer 120"]
                else:
                    o += ["  look: " + look]
                    who, gold = table[rng2.randrange(len(table))]
                    o.append("  creatures: " + who)
                    if gold: o.append("  gold: %d" % gold)
                o.append("  text: " + text)
                continue
            o += ["area %d: %s" % (key, "The way in" if i == west else "Chamber %d" % key), "  at: %d %d %d %d" % (x0, y0, x1, y1)]
            if i == west: o += ["  kind: empty", "  text: " + first_text]; continue
            roll = rng.random()
            if roll < 0.62:
                who, gold = table[rng.randrange(len(table))]
                o.append("  creatures: " + who)
                if gold and rng.random() < 0.5: o.append("  gold: %d" % gold)
            elif roll < 0.72: o += ["  kind: trap"]
            elif roll < 0.82: o += ["  kind: treasure", "  gold: %d" % rng.choice((40, 80, 150))]
            else: o += ["  kind: empty"]
        o.append("")
    open(out, "w").write("\n".join(o))

if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "megadungeons/examples/hollow-deeps/mega.txt")
