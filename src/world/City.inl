// Included in WorldGen.cpp. The dwarven city under the mountain.
// Its frame has the origin at the gate, u running into the mountain, v to the side and y as world height:
//
//   gate -> gate hall -> the grand stair, 32 m down between banded pillars under corbelled vaults -> a terrace on the
//        lip of the Deep, a cavern 68 m across, 150 m long and more than 60 m from its water to its roof
//   the great bridge crosses the Deep between colossal kings leaning on their hammers -> a stair up to the wall of
//        the inner gate, eight-sided, with more kings in niches beside it -> the Hall of Kings with the throne
//   one long side of the Deep is built up in three storeys of pointed arcades with halls behind them, fire-lit; broad
//        stairs join the storeys. The other end is raw rock, waterfalls and three lancets of cold blue light.
//   galleries run on both banks on every storey, and slender bridges cross on the lower two. From the lowest storey
//        natural caves lead off on both banks.
// Every mine rolls its own plan of this kind from the land's seed (minePlan): which side is lit, what the halls are,
// where the lower bridges cross, how deep the storeys lie, where the caves run.
//
// Storey A (the terrace, the great bridge, the Hall of Kings) counts as depth 1 for what lives there, B as 2, C and the caves as 3.
//
// v is mirrored in a mine whose lit side lies the other way: everything below is written for halls at +v and cold light at -v.

const float kCityG = worldgen::kGateY;      // the gate
constexpr float kDeepWater = -58.f;         // the surface of the water and the lava at the bottom of the Deep
constexpr float kDeepRoof = 3.f;            // as high as the Deep may reach: land without a mountain lies above most of it
constexpr float kNear0 = 79.f, kNear1 = 88.5f, kFar1 = 130.f, kFar0 = 147.f;      // u: the near bank's wall and edge, the far bank's edge and wall
constexpr float kLitEdge = 46.f, kLitWall = 52.f, kLitBack = 78.5f;              // v: the promenade's edge, the arcades, the back of the halls behind them
constexpr float kBank = 36.f;               // the banks are built as far as -kBank; beyond is raw rock

vec3 cityM(float u, float y, float v) { vec2 w = gPlan.cityToWorld(vec2(u, v)); return vec3(w.x, y, w.y); }

struct CityCave { int type; vec3 a, b; float ra, rb; int what; };      // in the city's frame, meters (see addTunnel / addChamber)
enum MineHallKind { MH_PILLARS = 0, MH_TREASURY, MH_FORGE, MH_ARMOURY, MH_TOMBS, MH_FEAST, MH_COUNT };
const char* mineHallName(int k) { static const char* n[] = { "hall of pillars", "treasury", "forges", "armoury", "tombs", "feast hall" }; return n[k]; }

struct MinePlan {
    int lit = 1;                                // which side the halls are on (+1: +v of the plan's frame)
    float A = 0, K = 0, B = 0, C = 0;           // the storeys; K: the inner gate and the Hall of Kings, a stair above A
    float bridgeB = -28, bridgeC = 22;          // v of the lower bridges
    float statueU[2] = { 99, 119.5f };          // where the pairs of kings stand along the great bridge
    int hall[7] = { 0 };                        // kinds: storey A near and far, B near and far, C near and far, and the hall west of the near bank on B
    float westV = -20, westLen = 30;
    float caveW = -8, caveE = -12;              // v of the two ways into the caves
    std::vector<CityCave> caves;
};

MinePlan minePlan(int index) {
    MinePlan m;
    noise::Rng rng(gPlan.seed ^ 0x3A1E5u ^ ((uint32_t)index * 0x9E3779B9u));
    auto pick = [&](int n) { return (int)(rng.next() % (uint32_t)n); };
    m.lit = pick(2) ? 1 : -1;
    m.A = kCityG - 32.f; m.K = m.A + 4.f;
    m.B = m.A - (13.f + (float)pick(3) * 0.5f); m.C = m.B - (11.5f + (float)pick(2) * 0.5f);
    m.bridgeB = -kBank + 8.2f * (pick(2) ? 1.5f : 0.5f); m.bridgeC = -kBank + 8.2f * (pick(2) ? 6.5f : 7.5f);      // each ends under an arch of the galleries
    m.statueU[0] = 98.f + (float)pick(3); m.statueU[1] = 118.f + (float)pick(3);
    int pool[7] = { MH_TREASURY, MH_FORGE, MH_PILLARS, MH_ARMOURY, MH_TOMBS, MH_FEAST, MH_PILLARS };
    for (int i = 6; i > 0; --i) std::swap(pool[i], pool[pick(i + 1)]);
    for (int i = 0; i < 7; ++i) m.hall[i] = pool[i];
    m.westV = -22.f + (float)pick(5); m.westLen = 26.f + 2.f * pick(5);
    m.caveW = -10.f + 2.f * pick(5); m.caveE = -16.f + 2.f * pick(8);
    // the natural caves: one chain west of the near bank, one east of the far bank
    auto chain = [&](vec2 at, vec2 dir, vec2 goal, int chambers) {
        float y = m.C + 1.5f;
        auto ok = [&](vec2 q, float r) { return q.x > 14.f + r && q.x < 184.f - r && std::fabs(q.y) < 80.f - r && (q.x < 74.f - r || q.x > 154.f + r); };
        for (int c = 0; c < chambers; ++c) {
            for (int leg = 0; leg < 2; ++leg) {
                vec2 want = normalize(goal - at), d = normalize(dir + want * (leg || c ? 0.9f : 0.15f));
                const float a = rng.range(-0.35f, 0.35f);
                d = vec2(d.x * std::cos(a) - d.y * std::sin(a), d.x * std::sin(a) + d.y * std::cos(a));
                vec2 to = at + d * rng.range(8.f, 12.f);
                const bool first = c == 0 && leg == 0;                  // the first leg starts at the bank and leads away from it
                if (!first && !ok(to, 3.f)) { d = want; to = at + d * 9.f; }
                if (!first && !ok(to, 3.f)) return;
                const float y1 = std::max(y - rng.range(0.2f, 1.0f), m.C - 3.2f);
                m.caves.push_back({ 0, vec3(at.x, y, at.y), vec3(to.x, y1, to.y), rng.range(2.0f, 2.5f), rng.range(2.0f, 2.6f), 0 });
                at = to; dir = d; y = y1;
            }
            const vec3 r(rng.range(8.f, 10.f), rng.range(4.8f, 5.6f), rng.range(8.f, 9.5f));
            const float rr = std::max(r.x, r.z);
            vec2 mid = at + dir * (rr * 0.75f);
            if (!ok(mid, rr)) return;
            m.caves.push_back({ 1, vec3(mid.x, y + 0.4f, mid.y), r, 0, 0, pick(4) });
            at = mid + dir * (rr * 0.6f); y -= 0.6f;
        }
    };
    for (int side = 0; side < 2; ++side) {                  // a chain that soon runs into something is rolled again
        const int want = side ? 2 : 3 + pick(2); const size_t from = m.caves.size();
        std::vector<CityCave> best;
        for (int t = 0; t < 24; ++t) {
            const float q = pick(2) ? 1.f : -1.f;
            if (side) chain(vec2(151.f, m.caveE), normalize(vec2(0.55f, q)), vec2(168.f, q * 64.f), want);
            else chain(vec2(70.f, m.caveW), vec2(-1, 0), vec2(rng.range(24.f, 40.f), q * rng.range(20.f, 60.f)), want);
            const std::vector<CityCave> got(m.caves.begin() + (long)from, m.caves.end());
            m.caves.resize(from);
            if (got.size() > best.size()) best = got;
            if ((int)best.size() >= want * 3) break;
        }
        m.caves.insert(m.caves.end(), best.begin(), best.end());
    }
    return m;
}

std::string mineSummary(int index) {
    const MinePlan m = minePlan(index);
    int ch = 0; for (const CityCave& c : m.caves) ch += c.type;
    char b[500];
    snprintf(b, sizeof(b), "grand stair of 32 m; the Deep, 68 x 150 m and %.0f m from water to roof, lit halls on the %s: %s and %s above, %s and %s below, %s and %s lowest; "
        "great bridge between four kings of stone to the Hall of Kings; %s behind the near bank; %d caverns",
        kDeepRoof - kDeepWater, m.lit > 0 ? "left" : "right", mineHallName(m.hall[0]), mineHallName(m.hall[1]), mineHallName(m.hall[2]), mineHallName(m.hall[3]),
        mineHallName(m.hall[4]), mineHallName(m.hall[5]), mineHallName(m.hall[6]), ch);
    return b;
}

// The caves of the city in use (Plan::useCity). The Deep itself is a primitive (P_VOID).
void buildCityCaves(int index) {
    if (!gPlan.city) return;
    if (gridSite(gPlan.seed, worldgen::MK_MINE, index)->ok) return;      // a map drawn by hand takes the place of these mines
    const MinePlan m = minePlan(index);
    const float g = (float)m.lit;
    for (const CityCave& c : m.caves) {
        if (c.type == 0) addTunnel(cityM(c.a.x, c.a.y, g * c.a.z), cityM(c.b.x, c.b.y, g * c.b.z), c.ra, c.rb);
        else { vec2 r = abs(gPlan.cityU() * c.b.x + gPlan.cityV() * c.b.z); addChamber(cityM(c.a.x, c.a.y, g * c.a.z), vec3(r.x, c.b.y, r.y)); }
    }
}

// Dresses one hall of the second level or the hall beyond the great bridge. The kit's frame has its origin in the
// hall's door, u running away from the door, v across and y = 0 on the floor: the hall is L long, hw to each side, H high.
// Set pieces of the dwarves, each a plain core of voxels (what the hero bumps into) under a model the game draws.
void dwarfStatue(Kit& h, float u, float y, float v, float fu, float fv, float size) {
    const float pl = size * 0.19f;
    h.box(BS_PLAIN, Mat::DwarfStoneDark, u - pl, y, v - pl, u + pl, y + size * 0.24f, v + pl);
    h.box(BS_PLAIN, Mat::DwarfStoneDark, u - pl * 0.55f, y + size * 0.24f, v - pl * 0.55f, u + pl * 0.55f, y + size * 0.8f, v + pl * 0.55f);
    h.prop(PK_STATUE, u, y, v, fu, fv, size);
}
void dwarfAnvil(Kit& h, float u, float y, float v, float fu, float fv) {
    h.box(BS_PLAIN, Mat::Iron, u - 0.22f, y, v - 0.22f, u + 0.22f, y + 0.6f, v + 0.22f);
    h.prop(PK_ANVIL, u, y, v, fu, fv, 0.95f);
}
void mineCart(Kit& h, float u, float y, float v, float fu, float fv) {
    const float a = fu != 0 ? 0.55f : 0.32f, b = fu != 0 ? 0.32f : 0.55f;
    h.box(BS_PLAIN, Mat::PlankDark, u - a, y, v - b, u + a, y + 0.7f, v + b);
    h.prop(PK_CART, u, y, v, fv, fu, 1.7f);
}
// open: the side (-1 or +1) that is an arcade and not a wall: nothing is set against it. 0: both are walls.
void dressMineHall(Kit& h, noise::Rng& rng, int kind, float L, float hw, float H, int tier, int open = 0) {
    const vec3 lavaGlow(3.4f, 1.0f, 0.2f), coolGlow(0.5f, 1.0f, 1.9f), runeGlow(0.2f, 1.4f, 0.9f);
    const float big = std::max(1.f, H / 12.f);              // the columns of a high hall are stouter
    if (open >= 0) h.box(BS_DWTRIM, 0, 0, H * 0.5f, -hw, L, H * 0.5f + 0.8f, -hw + 0.1f);
    if (open <= 0) h.box(BS_DWTRIM, 0, 0, H * 0.5f, hw - 0.1f, L, H * 0.5f + 0.8f, hw);
    if (kind == MH_PILLARS) {
        int i = 0;
        for (float u = 4.f; u < L - 2.5f; u += 8.f, ++i) { int j = 0; for (float v = -hw + 4.f; v < hw - 2.5f; v += 8.f, ++j) {
            h.cyl(CS_DCOL, 0, u, 0, v, 1.2f * big, H);
            if ((i + j) & 1) h.brazier(u + 1.7f, 0, v, 0.45f, 1.1f, 1.3f);
        } }
        for (float u = 8.f; u < L - 6.f; u += 16.f) for (int s = -1; s <= 1; s += 2) if (s != open) dwarfStatue(h, u, 0, s * (hw - 1.3f), 0, (float)-s, 4.2f);      // warriors of stone along both walls
        for (int a = 0; a < 2; ++a) for (int b = 0; b < 2; ++b) h.spot(L * (0.25f + 0.5f * a), 0, hw * (b ? 0.5f : -0.5f), tier, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    } else if (kind == MH_TREASURY) {
        for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) h.cyl(CS_DCOL, 0, L * (0.28f + 0.44f * i), 0, hw * (j ? 0.5f : -0.5f), 1.1f * big, H);
        for (int i = 0; i < 5; ++i) {                                                               // heaps of gold between the pillars
            const float u = i ? rng.range(3.f, L - 4.f) : L * 0.5f, v = i ? rng.range(-hw + 2.5f, hw - 2.5f) : 0.f, sz = i ? rng.range(1.1f, 1.8f) : 2.6f, y = sz * 0.13f;
            addPrim(P_ROCK, h.W(u, y, v), vec3(sz, sz * 0.42f, sz) * VPM, 0, 0, i == 2 ? Mat::GoldDark : Mat::Gold, 0, rng.next());
            if (i < 3) h.box(BS_PLAIN, Mat::Gem, u - 0.1f, y + sz * 0.42f, v - 0.1f, u + 0.1f, y + sz * 0.42f + 0.2f, v + 0.1f);
        }
        for (float v = -hw + 2.f; v < hw - 1.f; v += 5.2f) h.crate(L - 0.7f, 0, v, 0.5f);
        h.brazier(2, 0, -hw + 2, 0.5f, 1.2f, 1.4f); h.brazier(2, 0, hw - 2, 0.5f, 1.2f, 1.4f); h.brazier(L - 2.f, 0, 0, 0.5f, 1.2f, 1.4f);
        h.spot(L * 0.33f, 0, 0, tier, ES_CITY, ES_HIGH | ES_FIRE);
        h.spot(L * 0.66f, 0, -hw * 0.4f, tier, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    } else if (kind == MH_FORGE) {
        for (int i = 0; i < 2; ++i) for (int s = -1; s <= 1; s += 2) { h.cyl(CS_DCOL, 0, L * (0.27f + 0.42f * i), 0, s * hw * 0.42f, 1.3f * big, H); h.brazier(L * (0.27f + 0.42f * i), 0, s * (hw * 0.42f - 2.1f), 0.55f, 1.2f, 1.5f); }
        h.box(BS_DWARF, 0, L - 5.6f, 0, -hw + 4, L, 0.6f, hw - 4);                                  // the lava trough along the far wall
        h.box(BS_LAVA, 0, L - 5.0f, 0.2f, -hw + 4.6f, L, 0.6f, hw - 4.6f);
        for (int i = -1; i <= 1; ++i) {                                                             // lava runs down the far wall into the trough
            const float v = i * hw * 0.5f;
            h.box(BS_PLAIN, Mat::DwarfStoneDark, L - 1.7f, H * 0.6f, v - 1.2f, L, H * 0.6f + 0.8f, v + 1.2f);
            h.box(BS_PLAIN, Mat::Lava, L - 1.4f, 0.5f, v - 0.8f, L - 1.1f, H * 0.6f + 0.4f, v + 0.8f);
            h.light(L - 4.f, 2.f, v, lavaGlow);
            h.light(L - 3.f, H * 0.5f, v, lavaGlow * 0.8f);
        }
        for (float u = 5.f; u < L - 9.f; u += 8.f) for (int s = -1; s <= 1; s += 2) {               // a forge against each side wall
            if (s == open) continue;
            const float w = s * hw;
            const float v0 = s > 0 ? w - 2.6f : w, v1 = s > 0 ? w : w + 2.6f, face = s > 0 ? v0 : v1;
            h.box(BS_DWARF, 0, u - 1.6f, 0, v0, u + 1.6f, 3.2f, v1);
            h.cyl(CS_PLAIN, Mat::Basalt, u, 3.2f, (v0 + v1) * 0.5f, 0.7f, H - 3.2f);                // the flue
            h.air(u - 0.8f, 0.7f, face - (s > 0 ? 0.1f : 1.5f), u + 0.8f, 2.1f, face + (s > 0 ? 1.5f : 0.1f), 2);
            h.box(BS_PLAIN, Mat::Ember, u - 0.8f, 0.7f, s > 0 ? face + 0.5f : face - 1.5f, u + 0.8f, 1.0f, s > 0 ? face + 1.5f : face - 0.5f);
            h.light(u, 1.5f, face - s * 0.6f, kTorchLight * 1.4f);
            dwarfAnvil(h, u, 0, face - s * 2.4f, 0, (float)-s);
            h.barrel(u + 2.3f, 0, w - s * 0.6f);
            h.crate(u - 2.5f, 0, w - s * 0.7f, 0.45f);
        }
        for (int s = -1; s <= 1; s += 2) {
            h.table(L * 0.5f, 0, s * 3.2f, 1.6f, 0.7f);
            addPrim(P_ROCK, h.W(L - 9.5f, 0.3f, s * hw * 0.66f), vec3(34, 20, 30), 0, 0, Mat::Ore, 0, rng.next());      // heaps of ore and coal
            addPrim(P_ROCK, h.W(2.5f, 0.3f, s * hw * 0.72f), vec3(30, 18, 30), 0, 0, Mat::Charcoal, 0, rng.next());
            mineCart(h, L - 8.2f, 0, s * 1.7f, 1, 0);                                           // a cart of ore drawn up beside the heap
        }
        h.spot(L * 0.46f, 0, 0, tier, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
        h.spot(L * 0.65f, 0, -hw * 0.5f, tier, ES_CITY, ES_HIGH | ES_FIRE);
        h.spot(L * 0.15f, 0, hw * 0.5f, tier, ES_CITY, ES_HIGH | ES_FIRE);
    } else if (kind == MH_ARMOURY) {
        for (float u = 5.f; u < L - 3.f; u += 7.f) for (int s = -1; s <= 1; s += 2) {               // racks of arms along both walls
            if (s == open) continue;
            const float w = s * (hw - 0.5f);
            h.box(BS_PLANKS_X, Mat::PlankDark, u - 2.2f, 0, w - 0.35f, u + 2.2f, 2.0f, w + 0.35f);
            for (int i = -2; i <= 2; ++i) h.box(BS_PLAIN, i & 1 ? Mat::Iron : Mat::Brass, u + i * 0.8f - 0.06f, 0.3f, w - s * 0.5f - 0.06f, u + i * 0.8f + 0.06f, 2.2f, w - s * 0.5f + 0.06f);
            h.sconce(u + 3.4f, 2.1f, s * (hw - 0.15f));
        }
        for (float u = 6.f; u < L - 4.f; u += 9.f) { h.table(u, 0, 0, 1.6f, 0.7f); dwarfAnvil(h, u + 3.05f, 0, 0, -1, 0); h.crate(u - 2.6f, 0, rng.range(-1.f, 1.f), 0.45f); }
        for (int i = -1; i <= 1; ++i) h.box(BS_BANNER, i ? (uint8_t)Mat::ClothBlue : (uint8_t)Mat::ClothRed, L - 0.15f, 2.2f, i * hw * 0.5f - 1.3f, L - 0.08f, H - 0.8f, i * hw * 0.5f + 1.3f);
        h.brazier(L - 2.5f, 0, -hw + 2.5f, 0.5f, 1.2f, 1.4f); h.brazier(L - 2.5f, 0, hw - 2.5f, 0.5f, 1.2f, 1.4f);
        h.spot(L * 0.3f, 0, hw * 0.3f, tier, ES_CITY, ES_HIGH | ES_FIRE);
        h.spot(L * 0.7f, 0, -hw * 0.3f, tier, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    } else if (kind == MH_TOMBS) {
        int i = 0;
        for (float u = 5.f; u < L - 5.f; u += 6.f, ++i) for (int s = -1; s <= 1; s += 2) {          // the dead lie in two rows
            const float v = s * hw * 0.55f;
            h.box(BS_DWARF, 0, u - 0.7f, 0, v - 1.4f, u + 0.7f, 0.9f, v + 1.4f);
            h.box(BS_PLAIN, Mat::DwarfStoneLight, u - 0.8f, 0.9f, v - 1.5f, u + 0.8f, 1.05f, v + 1.5f);
            h.box(BS_PLAIN, Mat::RuneGlow, u - 0.1f, 1.05f, v - 0.5f, u + 0.1f, 1.1f, v + 0.5f);
            if ((i & 1) == (s > 0)) h.light(u, 2.f, v, runeGlow * 0.6f);
        }
        h.box(BS_DWFLOOR, 0, L - 5.f, 0, -3, L - 1.f, 0.6f, 3);                                     // a pillar of runes over the oldest grave
        h.cyl(CS_DCOL, 0, L - 3.f, 0.6f, 0, 1.3f, H - 2.f);
        h.box(BS_PLAIN, Mat::RuneGlow, L - 3.3f, H - 1.4f, -0.3f, L - 2.7f, H - 0.8f, 0.3f);
        h.light(L - 4.5f, H * 0.6f, 0, runeGlow * 1.2f); h.light(L * 0.4f, H * 0.6f, 0, coolGlow * 0.6f);
        h.spot(L * 0.3f, 0, 0, tier, ES_CITY, ES_HIGH);
        h.spot(L * 0.7f, 0, 0, tier, ES_CITY, ES_HIGH | ES_LARGE);
    } else {                                                                                        // the feast hall
        for (int s = -1; s <= 1; s += 2) {
            h.table(L * 0.45f, 0, s * hw * 0.45f, L * 0.3f, 0.7f);
            for (float u = L * 0.2f; u < L * 0.72f; u += 2.4f) for (int t = -1; t <= 1; t += 2) h.box(BS_PLANKS_X, Mat::Plank, u - 0.6f, 0, s * hw * 0.45f + t * 1.3f - 0.2f, u + 0.6f, 0.45f, s * hw * 0.45f + t * 1.3f + 0.2f);
            h.barrel(1.2f, 0, s * (hw - 1.f)); h.barrel(2.1f, 0, s * (hw - 0.9f)); h.barrel(1.6f, 0, s * (hw - 1.9f));
            h.brazier(L * 0.45f, 0, s * (hw - 1.5f), 0.5f, 1.2f, 1.4f);
        }
        h.box(BS_DWARF, 0, L - 1.6f, 0, -3.2f, L, 4.2f, 3.2f);                                      // the great hearth in the far wall
        h.air(L - 1.7f, 0.3f, -2.2f, L - 0.4f, 2.6f, 2.2f, 1);
        h.box(BS_PLAIN, Mat::Ember, L - 1.4f, 0.3f, -1.6f, L - 0.5f, 0.6f, 1.6f);
        h.light(L - 2.4f, 1.6f, 0, kTorchLight * 1.8f);
        for (int s = -1; s <= 1; s += 2) h.box(BS_BANNER, s > 0 ? (uint8_t)Mat::ClothRed : (uint8_t)Mat::ClothBlue, L - 0.15f, 2.4f, s * hw * 0.6f - 1.3f, L - 0.08f, H - 0.6f, s * hw * 0.6f + 1.3f);
        h.spot(L * 0.45f, 0, 0, tier, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
        h.spot(L * 0.8f, 0, hw * 0.3f, tier, ES_CITY, ES_HIGH | ES_FIRE);
    }
}

// Mines drawn by hand: the gate in the mountain's face and the gate hall stay, the stair at the hall's far end
// leads down to the map.
void buildGridMine(WorldInfo& info, uint32_t seed, int index, const GridSite& gs) {
    noise::Rng rng(seed ^ 0xD3A2F5u ^ ((uint32_t)index * 0x9E3779B9u));
    Kit k(info, rng);
    k.frame(gPlan.gate, gPlan.gateDir ^ 1, 0.f);
    const float G = kCityG, T = 0.6f;
    k.box(BS_DWARF, 0, 3 - T, G - T, -2.6f - T, 10 + T, G + 7 + T, 2.6f + T);                   // the gate passage
    k.box(BS_DWARF, 0, 10 - T, G - T, -9 - T, 34 + T, G + 10 + T, 9 + T);                       // the gate hall
    k.box(BS_DWARF, 0, -1.5f, G - 2, -9, 3.2f, G + 13, 9);                                      // the face of the gate
    k.box(BS_DWARF, 0, -2.4f, G - 2, -9, -1.5f, G + 11.5f, -6.4f);
    k.box(BS_DWARF, 0, -2.4f, G - 2, 6.4f, -1.5f, G + 11.5f, 9);
    k.box(BS_PLAIN, Mat::DwarfStoneLight, -2.7f, G + 11.5f, -9.6f, -1.5f, G + 12.3f, 9.6f);
    k.box(BS_DWTRIM, 0, -1.7f, G + 8.4f, -6.4f, -1.5f, G + 9.6f, 6.4f);
    k.box(BS_PLAIN, Mat::RuneGlow, -1.6f, G + 7.5f, -1.8f, -1.5f, G + 7.65f, 1.8f);
    k.box(BS_DWFLOOR, 0, -16, G - 0.4f, -6, -1.5f, G, 6);                                       // the forecourt
    k.air(-16, G, -6, -2.4f, G + 0.8f, 6);
    {   // the hall, the stair and the map, in a frame that looks the other way (the stair leaves the hall deeper into the mountain)
        noise::Rng r2(seed ^ 0x6A4D31u ^ ((uint32_t)index * 0x9E3779B9u));
        Kit g(info, r2); g.frame(gs.origin, gs.dir, gs.base);
        buildGridArea(g, info, seed, gs, ES_DUNGEON, k.M(-2, G, 0));
    }
    k.box(BS_DWFLOOR, 0, 3, G - 0.2f, -2.6f, 10.5f, G, 2.6f);
    k.air(3, G, -2.6f, 10, G + 7, 2.6f, 1);
    k.air(-3, G, -2.6f, 3.5f, G + 7, 2.6f, 1);                                                  // the gate
    k.air(9.5f, G, -2.6f, 10.5f, G + 7, 2.6f, 1);
    k.brazier(-5, G, -4.6f, 0.75f, 1.5f, 1.6f); k.brazier(-5, G, 4.6f, 0.75f, 1.5f, 1.6f);
    for (int i = 0; i < 4; ++i) for (int s = -1; s <= 1; s += 2) k.cyl(CS_DCOL, 0, 14 + i * 5.33f, G, s * 5.2f, 1.0f, 10);
    for (int i = 0; i < 2; ++i) for (int s = -1; s <= 1; s += 2) k.brazier(16.7f + i * 10.6f, G, s * 7.6f, 0.55f, 1.2f, 1.4f);
    for (int i = 0; i < 3; ++i) for (int s = -1; s <= 1; s += 2) dwarfStatue(k, 11.6f + i * 10.4f, G, s * 7.7f, 0, (float)-s, 4.6f);      // the grand entrance hall: a guard of stone warriors between the columns
    // the test walk: in at the gate, down the hall, on by the map's route
    std::vector<vec3> walk = { k.M(-14, G, 0), k.M(-2, G, 0), k.M(8, G, 0), k.M(22, G, 0) };
    if (index == 0) { for (const vec3& q : walk) info.botCityRoute.push_back(q); for (const vec3& q : gs.route) info.botCityRoute.push_back(q); info.benchCity.push_back(k.M(-24, G + 3.5f, 3)); for (const vec3& q : walk) info.benchCity.push_back(q + vec3(0, 2.8f, 0)); }
    else { info.siteRoads.push_back(vec3(WorldInfo::kRoadMark, 20.f + index, 0)); for (const vec3& q : walk) info.siteRoads.push_back(q); for (const vec3& q : gs.route) info.siteRoads.push_back(q); }
}

// Builds the city in use (Plan::useCity) to its own plan (minePlan).
void buildCity(WorldInfo& info, uint32_t seed, int index) {
    if (!gPlan.city) return;
    if (const GridSite* gs = gridSite(seed, worldgen::MK_MINE, index); gs->ok) { buildGridMine(info, seed, index, *gs); return; }
    const MinePlan m = minePlan(index);
    noise::Rng rng(seed ^ 0xD3A2F5u ^ ((uint32_t)index * 0x9E3779B9u));
    Kit k(info, rng);
    k.frame(gPlan.gate, gPlan.gateDir ^ 1, 0.f);
    k.V *= (float)m.lit;
    const float G = kCityG, A = m.A, K = m.K, B = m.B, C = m.C, W = kDeepWater, R = kDeepRoof, T = 0.6f;
    const vec3 lavaGlow(3.4f, 1.0f, 0.2f), coolGlow(0.5f, 1.0f, 1.9f), shroomGlow(0.3f, 1.2f, 0.8f), runeGlow(0.2f, 1.4f, 0.9f);
    const vec3 coldLight(0.55f, 1.35f, 2.4f), fireLight(3.3f, 1.45f, 0.42f), goldLight(1.7f, 1.35f, 0.5f), tealLight(0.10f, 0.34f, 0.36f);

    auto mass = [&](float u0, float ya, float v0, float u1, float yb, float v1) { k.box(BS_DWARF, 0, u0, ya, v0, u1, yb, v1); };
    auto floorOf = [&](float u0, float y, float v0, float u1, float v1) { k.box(BS_DWFLOOR, 0, u0, y - 0.2f, v0, u1, y, v1); };
    // a piece of colossal architecture; alongU: which way it runs
    auto grand = [&](int style, bool alongU, float u0, float ya, float v0, float u1, float yb, float v1, float ra = 0, float rb = 0, int blind = 0) {
        vec3 a, b; k.span(u0, ya, v0, u1, yb, v1, a, b);
        const bool ax = std::fabs((alongU ? k.U : k.V).x) > 0.5f;
        uint8_t f = ax ? GA_X : 0;
        if (blind) {                                        // blind: its open face looks toward +1 or -1 of the frame's other axis
            const vec2 q = (alongU ? k.V : k.U) * (float)blind;
            f |= q.x + q.y < 0 ? GA_BLIND : GA_BLIND_HI;
        }
        addPrim(P_GRAND, a, b, std::round(ra * VPM), std::round(rb * VPM), f, (uint8_t)style, rng.next());
    };
    auto column = [&](float u, float v, float half, float ya, float yb) { grand(GS_CLUSTER, true, u - half, ya, v - half, u + half, yb, v + half); };
    auto king = [&](float u, float y, float v, float fu, float fv, float size) {
        addPrim(P_COLOSS, k.W(u, y, v), vec3(0), std::round(size * VPM), 0, (uint8_t)Kit::dirCode(k.U * fu + k.V * fv), 0, rng.next());
        for (int i = 0; i < 2; ++i) k.light(u + fu * size * 0.5f, y + size * (i ? 0.92f : 0.6f), v + fv * size * 0.5f, fireLight * (i ? 0.45f : 0.6f));      // firelight climbs to the face
    };
    // a parapet with gaps: from q0 to q1 along v at u (alongU false) or along u at v, open where a gap (middle, half width) is given
    auto parapet = [&](bool alongU, float at, float y, float q0, float q1, std::initializer_list<vec2> gaps = {}, float h = 1.15f) {
        std::vector<vec2> cut(gaps); std::sort(cut.begin(), cut.end(), [](vec2 a, vec2 b) { return a.x < b.x; });
        cut.push_back(vec2(q1, 0));
        float q = q0;
        for (vec2 c : cut) {
            const float e = std::min(c.x - c.y, q1);
            if (e - q > 0.6f) { if (alongU) grand(GS_BALUSTER, true, q, y, at - 0.22f, e, y + h, at + 0.22f); else grand(GS_BALUSTER, false, at - 0.22f, y, q, at + 0.22f, y + h, e); }
            q = std::max(q, c.x + c.y);
        }
    };
    auto fire = [&](float u, float y, float v, float size, float glow) { k.brazier(u, y, v, 0.45f * size, 1.0f * size, glow); };

    // ---------------- the gate and the gate hall ----------------
    mass(3 - T, G - T, -2.6f - T, 9 + T, G + 7 + T, 2.6f + T);
    mass(9 - T, G - T, -9 - T, 27 + T, G + 14 + T, 9 + T);

    // ---------------- the grand stair: four flights of 8 m ----------------
    const float S0 = 29.f, S1 = 75.f;
    auto stairY = [&](float u) {                            // the floor under a point of the way down
        if (u <= S0) return G;
        const float q = u - S0; const int i = std::min(3, (int)(q / 12.f));
        return G - 8.f * i - std::min(8.f, (q - 12.f * i) * 0.8f);
    };
    auto stairTop = [&](float u) { return mix(G + 14.f, A + 22.f, clamp((u - 27.f) / 50.f, 0.f, 1.f)); };
    const int slices = 17;
    for (int i = 0; i < slices; ++i) { const float u = 27.f + 3.f * i; mass(u, stairY(u + 3) - 1.f, -12 - T, u + 3, stairTop(u) + T, 12 + T); }

    // ---------------- the raw cavern and what is built into it ----------------
    { vec3 a, b; k.span(kNear0, -64.f, -76.f, kFar0, R, 76.f, a, b); addPrim(P_VOID, a, b, 5.f * VPM, 0, 0, 0, rng.next()); }
    for (int i = 0; i < 9; ++i) {                           // crags in the cold depths, and the shoal that keeps the lava from the water
        const bool shoal = i >= 5;
        const float u = shoal ? 92.f + 12.f * (i - 5) : rng.range(92.f, 126.f), v = shoal ? 7.f : -68.f + 8.f * i, w = shoal ? 8.f : rng.range(3.5f, 6.5f), h = shoal ? rng.range(8.f, 11.f) : rng.range(16.f, 40.f);
        grand(GS_CRAG, true, u - w, -64, v - (shoal ? 5.f : w), u + w, -64 + h, v + (shoal ? 5.f : w));
    }
    mass(77.5f, -64, -kBank, kNear1, A, kLitEdge);                                              // the near bank
    mass(kFar1, -64, -kBank, 149, A, kLitEdge);                                                 // the far bank
    mass(77.5f, -64, kLitEdge, 149, C, kLitWall);                                               // the lit side's lowest promenade
    mass(77.5f, -64, kLitWall, 149, R + T, kLitBack + T);                                       // the lit halls
    k.air(kNear0 + 1, A, -kBank + 1, kNear1, R - 0.8f, kLitWall); k.air(kFar1, A, -kBank + 1, kFar0, R - 0.8f, kLitWall);
    k.air(kNear0 + 1, C, kLitEdge, kFar0, R - 0.8f, kLitWall);
    mass(77.4f, A - 1, -kBank, kNear0 + 1, R + T, kLitWall);                                    // the wall the grand stair comes out of
    mass(kFar0, A - 1, -kBank, 153, R + T, kLitWall);                                           // the wall of the inner gate
    mass(152, K - T, -32 - T, 184 + T, R + T, 32 + T);                                          // the Hall of Kings
    mass(kFar1 + 9, A, -30, kFar0, K, 30);                                                      // the platform before the inner gate

    // ---------------- hollowing out the halls ----------------
    floorOf(3, G, -2.6f, 9.5f, 2.6f); floorOf(9, G, -9, 27, 9);
    k.air(9, G, -9, 27, G + 14, 9);
    k.air(3, G, -2.6f, 9.5f, G + 7, 2.6f, 1);
    for (int i = 0; i < slices; ++i) { const float u = 27.f + 3.f * i; k.air(u, stairY(u + 3), -12, i == slices - 1 ? 77.5f : u + 3, stairTop(u), 12); }
    struct Tier { float y, h; int bays; float pier; };
    const Tier tiers[3] = { { A, R - 0.6f - A, 6, 1.45f }, { B, A - 1.4f - B, 8, 1.2f }, { C, B - 1.4f - C, 8, 1.2f } };
    for (int t = 0; t < 3; ++t) {
        const Tier& q = tiers[t];
        for (int e = 0; e < 2; ++e) { const float u0 = e ? 114.f : 80.f; floorOf(u0, q.y, kLitWall + 2.5f, u0 + 32, kLitBack); k.air(u0, q.y, kLitWall + 2.5f, u0 + 32, q.y + q.h, kLitBack); }
        grand(GS_ARCADE, true, 80, q.y, kLitWall, 146, q.y + q.h, kLitWall + 2.5f, 66.f / q.bays, q.pier);
        k.air(111.5f, q.y, 62, 114.5f, q.y + std::min(q.h - 2.f, 11.f), 71, 3);                 // from hall to hall
        if (!t) continue;
        for (int e = 0; e < 2; ++e) {                                                           // the galleries of both banks
            const float u0 = e ? kFar1 + 2 : 80.f, u1 = e ? 146.f : kNear1 - 2, f0 = e ? kFar1 : kNear1 - 2;
            floorOf(e ? kFar1 : 80.f, q.y, -kBank + 1, e ? 146.f : kNear1, kLitWall);
            k.air(u0, q.y, -kBank + 1, u1, q.y + q.h, kLitWall);
            grand(GS_ARCADE, false, f0, q.y, -kBank, f0 + 2, q.y + q.h, kLitEdge, 82.f / 10, q.pier);
            for (int i = 0; i < 9; ++i) {                                                       // vaulting ribs at every pier, and fires between
                const float v = -kBank + 8.2f * (i + 1);
                grand(GS_RIB, true, u0, q.y, v - 0.5f, u1, q.y + q.h, v + 0.5f, std::min(3.5f, (u1 - u0) * 0.4f), 0.3f);
                const float s = e ? u1 - 0.9f : u0 + 0.9f;
                if ((i + t) & 1) fire(s, q.y, v - 4.1f, 1.f, 1.5f);
                k.light(e ? u1 - 3.f : u0 + 2.5f, q.y + 5.5f, v - 4.1f, fireLight * ((i + t) & 1 ? 0.62f : 0.3f) * (i < 2 ? 0.5f : 1.f));
            }
        }
    }
    // below the lowest storey the walls go on down to the water as blind arcades
    grand(GS_ARCADE, false, kNear1 - 2, W, -kBank, kNear1, C - 1.6f, kLitEdge, 8.2f, 1.2f, 1); mass(kNear1 - 3, W, -kBank, kNear1 - 1.2f, C - 1.6f, kLitEdge);
    grand(GS_ARCADE, false, kFar1, W, -kBank, kFar1 + 2, C - 1.6f, kLitEdge, 8.2f, 1.2f, -1); mass(kFar1 + 1.2f, W, -kBank, kFar1 + 3, C - 1.6f, kLitEdge);

    // ---------------- the promenades of the lit side and the stairs between the storeys ----------------
    floorOf(80, A, -kBank + 1, kNear1, kLitWall); floorOf(kFar1, A, -kBank + 1, kFar0, kLitWall);
    mass(80, A - 1.4f, kLitEdge, 98, A - 0.2f, kLitWall); floorOf(80, A, kLitEdge, 98, kLitWall);
    mass(kFar1, A - 1.4f, kLitEdge, kFar0, A - 0.2f, kLitWall); floorOf(kFar1, A, kLitEdge, kFar0, kLitWall);
    mass(80, B - 1.4f, kLitEdge, 125, B - 0.2f, kLitWall); floorOf(80, B, kLitEdge, 125, kLitWall);
    mass(140, B - 1.4f, kLitEdge, kFar0, B - 0.2f, kLitWall); floorOf(140, B, kLitEdge, kFar0, kLitWall);
    floorOf(80, C, kLitEdge, kFar0, kLitWall);
    const float ab0 = 98, ab1 = 98 + (A - B) * 1.25f, bc1 = 140, bc0 = 140 - (B - C) * 1.25f;
    k.stairs(ab0, B, kLitEdge, ab1, A, kLitWall, 1, 2);
    k.stairs(bc0, C, kLitEdge, bc1, B, kLitWall, 0, 2);
    k.air(bc0 - 0.1f, B - 1.4f, kLitEdge, bc1, B, kLitWall); k.stairs(bc0, C, kLitEdge, bc1, B, kLitWall, 0, 2);
    for (int i = 0; i < 8; ++i) {                                                               // stepped cheeks beside the stairs
        const float f0 = i / 8.f, f1 = (i + 1) / 8.f;
        mass(mix(ab0, ab1, f0), B, kLitEdge - 0.6f, mix(ab0, ab1, f1), mix(A, B, f0) + 0.9f, kLitEdge);
        mass(mix(bc0, bc1, f0), C, kLitEdge - 0.6f, mix(bc0, bc1, f1), mix(C, B, f1) + 0.9f, kLitEdge);
    }
    fire(ab0 - 1.2f, A, kLitEdge + 1.1f, 1.3f, 2.f); fire(ab1 + 1.2f, B, kLitEdge + 1.1f, 1.3f, 2.f); fire(bc1 + 1.2f, B, kLitEdge + 1.1f, 1.3f, 2.f); fire(bc0 - 1.2f, C, kLitEdge + 1.1f, 1.3f, 2.f);
    for (float u : { 84.f, 93.f, 120.f }) column(u, kLitEdge + 0.9f, 0.75f, C, B - 1.4f);
    for (float u : { 84.f, 93.f, 135.f, 144.f }) column(u, kLitEdge + 0.9f, 0.75f, B, A - 1.4f);

    // ---------------- the great bridge ----------------
    const float deck = 4.5f;
    mass(kNear1 - 0.5f, A - 1.2f, -deck, kFar1 + 0.5f, A, deck);
    for (int i = 0; i < 2; ++i) {
        const float u = m.statueU[i];
        for (int st = 0; st < 2; ++st) {                                                        // the piers: open arches standing on one another
            const float y0 = st ? -41.f : W - 5.f, y1 = st ? A - 2.2f : -41.f;
            grand(GS_ARCADE, false, u - 3.6f, y0, -15.9f, u + 3.6f, y1, 15.9f, 10.6f, 1.7f);
        }
        mass(u - 4.1f, A - 2.2f, -16.2f, u + 4.1f, A - 0.2f, 16.2f);
        for (int s = -1; s <= 1; s += 2) {
            const float v = s * 10.4f;
            mass(u - 4.1f, A - 0.2f, v - 5.6f, u + 4.1f, A + 1.4f, v + 5.6f);
            k.box(BS_PLAIN, Mat::DwarfStoneLight, u - 4.3f, A + 1.4f, v - 5.8f, u + 4.3f, A + 1.7f, v + 5.8f);
            king(u, A + 1.7f, v, -1, 0, 17.f);
            fire(u - 3.4f, A + 1.7f, v - 4.9f, 1.6f, 3.2f); fire(u - 3.4f, A + 1.7f, v + 4.9f, 1.6f, 3.2f);
            k.light(u - 5.5f, A + 7.f, v, fireLight * 0.8f); k.light(u + 5.5f, A + 9.f, v, coldLight * 0.35f);
        }
    }
    {
        const float e[6] = { kNear1 - 0.5f, m.statueU[0] - 3.6f, m.statueU[0] + 3.6f, m.statueU[1] - 3.6f, m.statueU[1] + 3.6f, kFar1 + 0.5f };
        for (int i = 0; i < 6; i += 2) grand(GS_SPAN, true, e[i], A - 1.f - std::min(8.f, (e[i + 1] - e[i]) * 0.6f), -deck, e[i + 1], A - 0.2f, deck, 0.8f);
    }
    floorOf(kNear1 - 0.5f, A, -deck, kFar1 + 0.5f, deck);
    for (int s = -1; s <= 1; s += 2) {
        parapet(true, s * (deck - 0.25f), A, kNear1, kFar1);
        for (float u = kNear1 + 2.8f; u < kFar1; u += 7.7f) if (std::fabs(u - m.statueU[0]) > 5.f && std::fabs(u - m.statueU[1]) > 5.f) fire(u, A, s * (deck - 0.95f), 0.8f, 1.5f);
    }

    // ---------------- the slender bridges ----------------
    const float bB = m.bridgeB, bC = m.bridgeC;
    grand(GS_SPAN, true, kNear1 - 0.2f, B - 13.f, bB - 1.9f, kFar1 + 0.2f, B, bB + 1.9f, 0.95f);
    for (int s = -1; s <= 1; s += 2) parapet(true, bB + s * 1.65f, B, kNear1, kFar1, {}, 0.95f);
    grand(GS_SPAN, true, kNear1 - 0.2f, C - 8.f, bC - 1.3f, kFar1 + 0.2f, C, bC + 1.3f, 0.75f);
    struct High { float v, y, w; };
    for (const High& h : { High{ -49.f, A + 9.f, 1.5f }, High{ -61.f, B + 5.f, 1.3f }, High{ -56.f, C - 2.f, 1.2f } }) {      // more of them, far off against the light
        grand(GS_SPAN, true, kNear0, h.y - 17.f, h.v - h.w, kFar0, h.y, h.v + h.w, 1.1f);
        for (int s = -1; s <= 1; s += 2) parapet(true, h.v + s * (h.w - 0.25f), h.y, kNear0, kFar0);
        k.light(113, h.y + 2.f, h.v, kTorchLight * 0.5f);
        fire(107, h.y, h.v - h.w + 0.6f, 0.6f, 1.f); fire(119, h.y, h.v - h.w + 0.6f, 0.6f, 1.f);
    }
    parapet(false, kNear1 - 0.3f, A, -kBank, kLitEdge, { { 0, deck } });
    parapet(false, kFar1 + 0.3f, A, -kBank, kLitEdge, { { 0, deck } });
    parapet(true, kLitEdge + 0.3f, A, kNear1, ab0); parapet(false, ab0 - 0.3f, A, kLitEdge, kLitEdge + 0.2f);
    parapet(true, kLitWall + 1.2f, A, ab0, kFar1);                                              // in the arches that open on the drop
    parapet(false, kFar1 + 0.3f, A, kLitEdge, kLitWall);
    for (int t = 1; t < 3; ++t) {
        const float y = tiers[t].y; const vec2 gap = t == 1 ? vec2(bB, 2.1f) : vec2(bC, 1.5f);
        parapet(false, kNear1 - 1.f, y, -kBank, kLitEdge, { gap }); parapet(false, kFar1 + 1.f, y, -kBank, kLitEdge, { gap });
    }
    parapet(true, kLitEdge + 0.3f, B, ab1, bc0 - 0.2f); parapet(true, kLitWall + 1.2f, B, bc0, bc1); parapet(false, bc0 - 0.3f, B, kLitEdge, kLitWall);
    parapet(true, kLitEdge + 0.3f, C, kNear1, bc0); parapet(true, kLitEdge + 0.3f, C, bc1, kFar1);

    // ---------------- columns from the water to the roof ----------------
    for (float u : { 101.f, 122.f }) for (float v : { -43.f, 35.f }) {
        column(u, v, 3.8f, -64, R + T);
        for (float y : { C + 4.f, A + 4.f }) k.light(u, y, v + (v < 0 ? 5.5f : -5.5f), v < 0 ? coldLight * 0.5f : fireLight * 0.45f);
    }

    // ---------------- the inner gate ----------------
    floorOf(kFar1 + 9, K, -30, kFar0, 30);
    k.stairs(kFar1 + 4, A, -9, kFar1 + 9, K, 9, 0, 2);
    parapet(false, kFar1 + 9.3f, K, -30, 30, { { 0, 9 } });
    grand(GS_OCTAGON, false, kFar0, K, -12, 153, R, 12, 7.3f, 7.f);
    k.air(152.5f, K, -8.5f, 153.5f, K + 14, 8.5f);
    for (float y : { 4.f, 10.f }) for (float v : { -4.f, 4.f }) k.light(154.5f, K + y, v, fireLight * 1.1f);      // the hall behind it is full of light
    floorOf(kFar0 - 0.5f, K, -5, 153.5f, 5);
    for (int s = -1; s <= 1; s += 2) {
        column(kFar0 - 1.4f, s * 12.2f, 2.1f, K, R + T); column(kFar0 - 1.4f, s * 28.6f, 2.1f, K, R + T);
        grand(GS_ARCADE, false, kFar0, K, s > 0 ? 14.2f : -26.6f, kFar0 + 3.2f, R - 0.4f, s > 0 ? 26.6f : -14.2f, 12.4f, 1.1f, -1);
        mass(kFar0 - 4.f, K, s * 20.4f - 5.4f, kFar0 + 3.f, K + 1.2f, s * 20.4f + 5.4f);
        king(kFar0 - 0.4f, K + 1.2f, s * 20.4f, -1, 0, 15.2f);
        fire(kFar0 - 5.2f, K, s * 15.6f, 1.6f, 3.2f); fire(kFar0 - 5.2f, K, s * 25.2f, 1.6f, 3.2f);
        fire(kFar1 + 5.f, A, s * 10.2f, 1.5f, 2.6f);
        k.light(kFar0 - 6.f, K + 7.f, s * 20.4f, fireLight * 0.8f);
        k.light(kFar0 - 2.5f, K + 11.f, s * 5.f, fireLight * 1.1f);
        for (float y : { 3.f, 8.f }) k.light(150, K + y, s * 4.f, fireLight * 1.3f);                      // the light that spills out of it
        fire(kNear0 + 3.f, A, s * 8.6f, 1.6f, 2.6f);
        column(kNear0 + 2.2f, s * 6.9f, 1.3f, A, R + T);
        // the leaves of the stair's great door stand open
        mass(kNear0 + 1.2f, A, s * 5.0f - (s < 0 ? 0.5f : 0.f), kNear0 + 5.4f, A + 12.f, s * 5.0f + (s > 0 ? 0.5f : 0.f));
        k.box(BS_DWTRIM, 0, kNear0 + 1.2f, A + 5.6f, s * 5.0f - (s < 0 ? 0.56f : 0.06f), kNear0 + 5.4f, A + 6.4f, s * 5.0f + (s > 0 ? 0.56f : 0.06f));
        k.box(BS_DWTRIM, 0, kNear0 + 1.2f, A + 10.8f, s * 5.0f - (s < 0 ? 0.56f : 0.06f), kNear0 + 5.4f, A + 11.6f, s * 5.0f + (s > 0 ? 0.56f : 0.06f));
    }
    grand(GS_ARCADE, false, kFar0, A, 31, kFar0 + 1.4f, R - 0.4f, 51, 10, 1.3f, -1);
    grand(GS_ARCADE, false, kNear0 - 0.4f, A, 10, kNear0 + 1, R - 0.4f, 46, 9, 1.3f, 1); grand(GS_ARCADE, false, kNear0 - 0.4f, A, -35, kNear0 + 1, R - 0.4f, -8, 9, 1.3f, 1);
    k.air(74, A, -4.9f, kNear0 + 1.1f, A + 17, 4.9f, 3);                                        // the mouth of the grand stair
    for (float v = -30.f; v < 46.f; v += 9.f) if (std::fabs(v) > 9.f) { fire(kNear0 + 2.1f, A, v, 0.9f, 1.5f); if (v > 32.f) fire(kFar0 - 1.2f, A, v, 1.f, 1.7f); }

    // ---------------- the cold end: three lancets, and the water that falls before them ----------------
    mass(88, -64, -78.5f, 138, R, -74.6f);
    k.air(88.5f, W, -81.4f, 137.5f, 1.f, -78.4f);
    k.air(89.5f, W, -74.6f, 136.5f, 1.f, -69.5f);                                               // no rock hangs before them
    grand(GS_ARCADE, true, 89, W, -78.5f, 137, 1.f, -74.6f, 16, 2.7f);
    for (int i = 0; i < 3; ++i) {
        const float u = 97.f + 16.f * i;
        grand(GS_FALL, true, u - 3.f - 0.8f * (i == 1), W, -73.9f, u + 3.f + 0.8f * (i == 1), 1.f, -72.6f);
        for (float y = W + 4.f; y < 0.f; y += 7.f) k.light(u, y, -80.f, coldLight * 2.3f);
    }
    for (float y = W + 5.f; y < 0.f; y += 11.f) for (float u = 90.f; u <= 136.f; u += 15.f) for (float v = -70.f; v <= -30.f; v += 13.f)
        k.light(u, y, v, coldLight * mix(0.85f, 0.16f, (v + 70.f) / 40.f));

    // ---------------- the bottom of the Deep ----------------
    k.box(BS_PLAIN, Mat::Basalt, kNear0 - 2, -64, -81, kFar0 + 2, W - 0.8f, 6);
    k.box(BS_PLAIN, Mat::Water0 + 7, kNear0 - 2, W - 0.8f, -81, kFar0 + 2, W, 6);
    k.box(BS_LAVA, 0, kNear1 - 1.3f, -64, 9, kFar1 + 1.3f, W, kLitEdge + 0.5f);
    for (float u = 92.f; u <= 128.f; u += 9.f) {
        for (float v = 13.f; v < 46.f; v += 9.f) k.light(u, W + 2.5f, v, lavaGlow * 0.9f);
        for (float v = -26.f; v < 8.f; v += 11.f) k.light(u, W + 4.f, v, tealLight * 2.f);
    }

    // ---------------- the grand stair ----------------
    floorOf(27, G, -12, S0, 12);
    for (int i = 0; i < 4; ++i) {
        const float u = S0 + 12.f * i, y = G - 8.f * (i + 1);
        k.stairs(u, y, -12, u + 10, y + 8, 12, 1, 2);
        if (i < 3) { mass(u + 10, y - 1.f, -12, u + 12, y - 0.2f, 12); floorOf(u + 10, y, -12, u + 12, 12); }
        for (int s = -1; s <= 1; s += 2) { fire(u + 11, y, s * 5.4f, 1.3f, 2.2f); k.light(u + 5, y + 9.f, s * 4.f, goldLight * 1.1f); }
        k.light(u + 11, y + 12.f, 0, goldLight); k.light(u + 7, y + 17.f, 0, goldLight * vec3(0.7f, 0.95f, 0.8f));
        if (i == 0 || i == 2) k.spot(u + 11, y, 0, 1, ES_CITY, ES_HIGH);
    }
    floorOf(S1, A, -12, kNear0 + 1, 12);
    for (int i = 0; i < 8; ++i) {
        const float u = 31.5f + 6.f * i, top = stairTop(27.f + 3.f * std::floor((u - 1.3f - 27.f) / 3.f));
        for (int s = -1; s <= 1; s += 2) grand(GS_PILLAR, true, u - 1.7f, stairY(u + 1.7f), s * 8.6f - 1.7f, u + 1.7f, top, s * 8.6f + 1.7f);
        grand(GS_RIB, false, u - 1.3f, top - 11.f, -7.1f, u + 1.3f, top, 7.1f, 6.2f, 0.25f);
    }

    // ---------------- the face of the gate, the gate hall ----------------
    k.box(BS_DWARF, 0, -1.5f, G - 2, -9, 3.2f, G + 13, 9);
    k.box(BS_DWARF, 0, -2.4f, G - 2, -9, -1.5f, G + 11.5f, -6.4f);
    k.box(BS_DWARF, 0, -2.4f, G - 2, 6.4f, -1.5f, G + 11.5f, 9);
    k.box(BS_PLAIN, Mat::DwarfStoneLight, -2.7f, G + 11.5f, -9.6f, -1.5f, G + 12.3f, 9.6f);
    k.box(BS_DWTRIM, 0, -1.7f, G + 8.4f, -6.4f, -1.5f, G + 9.6f, 6.4f);
    k.box(BS_PLAIN, Mat::RuneGlow, -1.6f, G + 7.5f, -1.8f, -1.5f, G + 7.65f, 1.8f);
    k.box(BS_DWFLOOR, 0, -16, G - 0.4f, -6, -1.5f, G, 6);                                       // the forecourt
    k.air(-16, G, -6, -2.4f, G + 0.8f, 6);
    k.air(-3, G, -2.6f, 3.5f, G + 7, 2.6f, 1);                                                  // the gate
    k.air(8.5f, G, -2.6f, 9.5f, G + 7, 2.6f, 1);
    k.air(26.5f, G, -5, 27.5f, G + 12, 5, 3);                                                   // gate hall -> stair
    k.brazier(-5, G, -4.6f, 0.75f, 1.5f, 1.6f); k.brazier(-5, G, 4.6f, 0.75f, 1.5f, 1.6f);
    for (int i = 0; i < 3; ++i) for (int s = -1; s <= 1; s += 2) column(12.5f + i * 5.6f, s * 5.6f, 1.05f, G, G + 14);
    for (int i = 0; i < 2; ++i) for (int s = -1; s <= 1; s += 2) { k.brazier(15.3f + i * 5.6f, G, s * 5.8f, 0.55f, 1.2f, 1.7f); dwarfStatue(k, 15.3f + i * 5.6f, G, s * 7.7f, 0, (float)-s, 4.6f); }
    k.box(BS_DWTRIM, 0, 9, G + 7, -9, 27, G + 7.8f, -8.9f); k.box(BS_DWTRIM, 0, 9, G + 7, 8.9f, 27, G + 7.8f, 9);
    k.spot(18, G, 0, 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    k.spot(23, G, 6.5f, 1, ES_CITY, ES_HIGH | ES_FIRE);

    // ---------------- the Hall of Kings ----------------
    {
        const float H = R - K;
        floorOf(153, K, -32, 184, 32); k.air(153, K, -32, 184, R, 32);
        k.air(152.5f, K, -8.4f, 153.5f, K + 14.f, 8.4f);
        grand(GS_OCTAGON, false, kFar0, K, -12, 153.2f, R, 12, 7.3f, 7.f);
        for (float u : { 158.f, 165.5f, 173.f }) {
            for (float v : { -21.f, -9.2f, 9.2f, 21.f }) column(u, v, 1.6f, K, R);
            grand(GS_RIB, false, u - 0.9f, R - 9.f, -7.9f, u + 0.9f, R, 7.9f, 6.f, 0.2f);
            for (int s = -1; s <= 1; s += 2) {
                grand(GS_RIB, false, u - 0.9f, R - 9.f, s > 0 ? 10.4f : -19.8f, u + 0.9f, R, s > 0 ? 19.8f : -10.4f, 4.5f, 0.2f);
                fire(u, K, s * 6.6f, 1.5f, 2.6f); if (u > 160.f && u < 170.f) fire(u, K, s * 26.f, 1.4f, 2.2f);
                k.light(u, K + 9.f, s * 5.f, fireLight * 0.5f);
            }
        }
        // the dais, the throne, and the first king of all behind it
        k.box(BS_DWFLOOR, 0, 174.5f, K, -7, 184, K + 1.4f, 7);
        k.stairs(172.4f, K, -5, 174.5f, K + 1.4f, 5, 0, 2);
        king(180.4f, K + 1.4f, 0, -1, 0, 14.5f);
        k.box(BS_PLAIN, Mat::DwarfStoneDark, 175.6f, K + 1.4f, -1, 176.8f, K + 2.1f, 1);
        k.box(BS_DWARF, 0, 176.8f, K + 1.4f, -1.3f, 177.3f, K + 5.2f, 1.3f);
        k.box(BS_DWTRIM, 0, 176.7f, K + 4.4f, -1.3f, 176.8f, K + 5.2f, 1.3f);
        for (int s = -1; s <= 1; s += 2) {
            k.box(BS_PLAIN, Mat::DwarfStoneLight, 175.6f, K + 1.4f, s * 1.2f - 0.2f, 176.8f, K + 2.7f, s * 1.2f + 0.2f);
            fire(175.6f, K + 1.4f, s * 5.6f, 1.6f, 3.2f);
            k.box(BS_BANNER, s > 0 ? (uint8_t)Mat::ClothRed : (uint8_t)Mat::ClothBlue, 183.85f, K + 4.f, s * 13.f - 2.f, 183.92f, R - 1.5f, s * 13.f + 2.f);
            // a pillar of runes at each end of the hall
            k.box(BS_DWFLOOR, 0, 161, K, s * 27.f - 3, 170, K + 0.6f, s * 27.f + 3); column(165.5f, s * 27.f, 1.2f, K + 0.6f, K + 9.6f);
            k.box(BS_PLAIN, Mat::RuneGlow, 165.2f, K + 9.6f, s * 27.f - 0.3f, 165.8f, K + 10.2f, s * 27.f + 0.3f);
            k.light(165.5f, K + 10.8f, s * 27.f, runeGlow * 1.3f);
            k.spot(165.5f, K, s * 15.f, 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE); k.spot(160.f, K, s * 24.5f, 1, ES_CITY, ES_HIGH | ES_FIRE);
        }
        k.light(174, K + 4.f, 0, runeGlow * 0.8f);
        k.spot(161.5f, K, 0, 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE); k.spot(170, K, 0, 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
        k.spot(169, K + H * 0.55f, 0, 1, ES_CITY, ES_AIR | ES_HIGH);
    }

    // ---------------- the rooms behind the near bank, and the ways into the caves ----------------
    for (int s = -1; s <= 1; s += 2) {                                                          // guard rooms beside the grand stair
        const float v = s * 21.f, u = 66;
        mass(u - T, A - T, v - 6 - T, 77.5f, A + 4.6f + T, v + 6 + T); floorOf(u, A, v - 6, 77, v + 6); k.air(u, A, v - 6, 77, A + 4.6f, v + 6);
        k.air(76.5f, A, v - 1.4f, kNear0 + 1.1f, A + 3.2f, v + 1.4f, 1); floorOf(76.5f, A, v - 1.4f, kNear0 + 1.1f, v + 1.4f);
        k.table(u + 4, A, v, 1.3f, 0.6f); k.barrel(u + 1, A, v - s * 5.2f); k.barrel(u + 1.8f, A, v - s * 5.3f); k.crate(u + 1.2f, A, v + s * 5.1f, 0.45f);
        k.box(BS_HAY, 0, u + 6.5f, A, v + s * 4.2f, u + 8.5f, A + 0.45f, v + s * 5.6f);
        k.sconce(u + 0.15f, A + 1.7f, v);
        k.spot(u + 5, A, v + s * 2.5f, 1, ES_CITY, 0);
    }
    struct Hall { float u, v, y; int fwd, kind; float L, hw, H; int tier, open; };
    std::vector<Hall> halls;
    {
        const float v = m.westV, u1 = 74, u0 = u1 - m.westLen;
        mass(u0 - T, B - T, v - 12 - T, u1 + T, B + 9.5f + T, v + 12 + T); mass(u1, B - T, v - 2.5f - T, 80, B + 6 + T, v + 2.5f + T);
        floorOf(u0, B, v - 12, u1, v + 12); k.air(u0, B, v - 12, u1, B + 9.5f, v + 12);
        floorOf(u1 - 0.5f, B, v - 2.5f, 80.5f, v + 2.5f); k.air(u1 - 0.5f, B, v - 2.5f, 80.5f, B + 6, v + 2.5f, 1);
        halls.push_back({ u1, v, B, -1, m.hall[6], m.westLen, 12, 9.5f, 2, 0 });
    }
    for (int e = 0; e < 2; ++e) {
        const float v = e ? m.caveE : m.caveW, u0 = e ? 145.5f : 69.f, u1 = e ? 152.f : 80.5f;
        mass(u0 + (e ? 1.f : 0.f), C - T, v - 2.5f - T, u1 - (e ? 0.f : 1.f), C + 5 + T, v + 2.5f + T);
        floorOf(u0, C, v - 2.5f, u1, v + 2.5f); k.air(u0 - (e ? 0.f : 1.f), C + 0.02f, v - 2.5f, u1 + (e ? 1.f : 0.f), C + 5, v + 2.5f, 1);
        k.sconce(e ? 149.f : 75.f, C + 2.f, v + 2.35f);
    }
    for (int t = 0; t < 3; ++t) for (int e = 0; e < 2; ++e) {
        halls.push_back({ e ? 114.f : 80.f, (kLitWall + 2.5f + kLitBack) * 0.5f, tiers[t].y, 1, m.hall[t * 2 + e], 32, (kLitBack - kLitWall - 2.5f) * 0.5f, tiers[t].h, t + 1, -1 });
        for (int i = 0; i < 4; ++i) for (float y : { 3.f, 9.f, 15.f }) if (y < tiers[t].h - 1.f)       // firelight fills the arches
            k.light((e ? 118.f : 84.f) + 8.f * i, tiers[t].y + y, kLitWall + 5.f, fireLight * (y < 5.f ? 1.0f : 0.75f));
    }
    for (const Hall& hl : halls) {
        Kit h(info, rng);
        h.o = k.o + k.U * hl.u + k.V * hl.v; h.U = k.U * (float)hl.fwd; h.V = k.V; h.y0 = hl.y;
        dressMineHall(h, rng, hl.kind, hl.L, hl.hw, hl.H, hl.tier, hl.open);
    }

    // ---------------- who is met on the banks and the bridges ----------------
    k.spot(84, A, -16, 1, ES_CITY, ES_HIGH | ES_FIRE); k.spot(84, A, 28, 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    k.spot(109, A, 0, 1, ES_CITY, ES_HIGH | ES_FIRE); k.spot(136, A, 26, 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    k.spot(143, K, 11, 1, ES_CITY, ES_HIGH | ES_FIRE); k.spot(109, A + 7.f, -21, 1, ES_CITY, ES_AIR | ES_HIGH);
    k.spot(83, B, 10, 2, ES_CITY, ES_HIGH | ES_FIRE); k.spot(109, B, bB, 2, ES_CITY, ES_HIGH | ES_FIRE); k.spot(139, B, -12, 2, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    k.spot(120, B, 49, 2, ES_CITY, ES_HIGH | ES_FIRE); k.spot(110, B + 5.f, 22, 2, ES_CITY, ES_AIR | ES_HIGH | ES_FIRE);
    k.spot(83, C, 18, 3, ES_CITY, ES_HIGH | ES_FIRE); k.spot(109, C, bC, 3, ES_CITY, ES_HIGH | ES_FIRE); k.spot(139, C, 4, 3, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    k.spot(110, C + 5.f, -16, 3, ES_CITY, ES_AIR | ES_HIGH | ES_FIRE);

    // ---------------- the Deep, as the game needs to know it (its air, and what becomes of whoever falls in) ----------------
    { vec3 a = k.M(27, W, -81), b = k.M(184, R + 1, 80); info.voids.push_back(min(a, b)); info.voids.push_back(max(a, b)); info.voids.push_back(vec3(-k.V.x, W, -k.V.y)); }

    // ---------------- routes for the benchmark camera and for --bot city ----------------
    {
        const vec3 walk[] = { { -14, G, 0 }, { -2, G, 0 }, { 8, G, 0 }, { 18, G, 0 }, { 28, G, 0 }, { 40, G - 8, 0 }, { 52, G - 16, 0 }, { 64, G - 24, 0 }, { 76, A, 0 }, { 84, A, 0 },
                              { 95, A, 0 }, { 109, A, 0 }, { 126, A, 0 }, { 133, A, 0 }, { 141, K, 0 }, { 150, K, 0 }, { 158, K, 0 }, { 169, K, 0 } };
        if (index == 0) {
            info.benchCity.push_back(k.M(-24, G + 3.5f, 3));
            int i = 0;
            for (const vec3& p : walk) { if (i++) info.benchCity.push_back(k.M(p.x, p.y + (p.x > 90.f && p.x < 128.f ? 6.f : 3.f), (i & 1) ? 0.5f : -0.5f)); info.botCityRoute.push_back(k.M(p.x, G, p.z)); }
        } else { info.siteRoads.push_back(vec3(WorldInfo::kRoadMark, 20.f + index, 0)); for (const vec3& p : walk) info.siteRoads.push_back(k.M(p.x, G, p.z)); }
    }

    // ---------------- the natural caves: glowing mushrooms, crystals, bones and a pool of lava ----------------
    for (const CityCave& c : m.caves) {
        if (c.type == 0) {
            vec3 mm = (c.a + c.b) * 0.5f;
            float fy = mm.y - 0.62f * (c.ra + c.rb) * 0.5f;
            addPrim(P_GLOWSHROOM, k.W(mm.x + 0.8f, fy - 0.25f, mm.z + 0.6f), vec3(0), rng.range(7.f, 11.f), rng.range(22.f, 34.f), Mat::GlowShroom, 0, rng.next());
            k.light(mm.x, fy + 1.2f, mm.z, shroomGlow * 0.7f);
            k.spot(mm.x, fy + 0.15f, mm.z, 3, ES_CAVE, 0);
            continue;
        }
        float fy = c.a.y - 0.55f * c.b.y;
        const int what = c.what;                            // 0 mushrooms, 1 crystals, 2 embers, 3 bones
        for (int j = 0; j < 9; ++j) {
            float an = j * 0.7f + rng.f(); float d = rng.range(0.25f, 0.72f);
            float u = c.a.x + std::cos(an) * c.b.x * d, v = c.a.z + std::sin(an) * c.b.z * d;
            if (what == 0 || (what == 3 && j < 3)) addPrim(P_GLOWSHROOM, k.W(u, fy - 0.3f, v), vec3(0), rng.range(9.f, 24.f), rng.range(26.f, 72.f), Mat::GlowShroom, 0, rng.next());
            else if (what == 1 && j < 6) {
                vec3 base = k.W(u, fy - 0.4f, v);
                vec3 dir = normalize(vec3(rng.range(-0.4f, 0.4f), 1.f, rng.range(-0.4f, 0.4f)));
                addPrim(P_CRYSTAL, base, base + dir * rng.range(40.f, 75.f), rng.range(5.f, 9.f), 0, (j & 1) ? Mat::CrystalBlue : Mat::CrystalPurple, 0, rng.next());
            } else if (what == 3) {
                vec3 a = k.W(u, fy + 0.03f, v);
                addPrim(P_BONE, a, a + vec3(std::cos(an), 0, std::sin(an)) * rng.range(10.f, 20.f), rng.range(0.8f, 1.3f), 0, Mat::Bone, 0, rng.next());
                if (j % 3 == 0) addPrim(P_SKULL, a + vec3(8, 3.6f, 6), vec3(0), rng.range(4.f, 5.f), 0, Mat::Bone, 0, rng.next());
            }
        }
        if (what == 2) {                                                                           // the ember cavern
            k.box(BS_LAVA, 0, c.a.x - 4.5f, fy - 2.5f, c.a.z - 4, c.a.x + 4.5f, fy - 0.25f, c.a.z + 4);
            k.air(c.a.x - 4.5f, fy - 0.25f, c.a.z - 4, c.a.x + 4.5f, fy + 0.2f, c.a.z + 4);
            k.light(c.a.x, fy + 1.8f, c.a.z, lavaGlow);
        }
        k.light(c.a.x, fy + 2.2f, c.a.z, what == 0 || what == 3 ? shroomGlow : what == 1 ? coolGlow : lavaGlow * 0.6f);
        k.light(c.a.x + c.b.x * 0.5f, fy + 1.6f, c.a.z - c.b.z * 0.4f, what == 0 || what == 3 ? shroomGlow * 0.7f : what == 1 ? coolGlow * 0.8f : lavaGlow * 0.5f);
        int flags = ES_HIGH | ES_LARGE | (what == 2 ? ES_FIRE : 0);
        k.spot(c.a.x - c.b.x * 0.35f, fy + 0.15f, c.a.z + c.b.z * 0.3f, 3, ES_CAVE, flags);
        k.spot(c.a.x + c.b.x * 0.4f, fy + 0.15f, c.a.z - c.b.z * 0.25f, 3, ES_CAVE, flags);
        k.spot(c.a.x, fy + 4.f, c.a.z, 3, ES_CAVE, ES_AIR | ES_HIGH);
    }
}
