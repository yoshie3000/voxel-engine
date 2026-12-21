// Included in WorldGen.cpp. The dwarven city under the mountain.
// Its frame has the origin at the gate, u running into the mountain, v to the side and y as world height:
//
//   gate -> gate hall -> the great stair (two or three flights down) -> the Hall of Kings (level A, across
//        the axis) -> the great bridge over the chasm -> a hall beyond it
//   one or both ends of the hall: a stair down to level B -> a landing with a hall to the west and, over a
//        second bridge, a hall east of the chasm
//   from one landing the deep stair goes on down to level C -> the deep road, a bare span over the chasm and
//        natural caves beyond; more caves run west from the foot of that stair.
// Every mine rolls its own plan of this kind from the land's seed (minePlan): no two are alike.
//
// Level A counts as depth 1 for what lives there, B as 2, C and the caves as 3.

const float kCityG = worldgen::kGateY;      // the gate
const float kLavaY = -52.f;                 // the surface of the lava in the chasm

vec3 cityM(float u, float y, float v) { vec2 w = gPlan.cityToWorld(vec2(u, v)); return vec3(w.x, y, w.y); }

struct CityCave { int type; vec3 a, b; float ra, rb; int what; };      // in the city's frame, meters (see addTunnel / addChamber)
enum MineHallKind { MH_PILLARS = 0, MH_TREASURY, MH_FORGE, MH_ARMOURY, MH_TOMBS, MH_FEAST, MH_COUNT };
const char* mineHallName(int k) { static const char* n[] = { "hall of pillars", "treasury", "forges", "armoury", "tombs", "feast hall" }; return n[k]; }

// The plan of one mine, rolled from the land's seed and the mine's number: how deep the great stair goes, the size
// of the Hall of Kings and which end the throne stands at, where the great bridge leaves it, which ends of the
// hall have a stair down, what halls lie on the second level and on which side of the chasm, which side the deep
// stair is on, and the natural caves of the deepest level. Everything is in the city's frame (see the top).
struct MinePlan {
    int flights = 3;
    float A = 0, B = 0, C = 0;                  // the three levels
    float U0 = 87, U1 = 119, hub[2] = { 40, 40 }, hubH = 22;      // the Hall of Kings: u range, reach toward -v and +v, height
    float chasmU = 136, bridgeV = 0;
    int throne = 1;                             // the end the throne is at (+1: +v)
    float guard[2] = { 0, 0 };                  // |v| of the guard room on each side, 0: none
    bool stair[2] = { true, true };             // a stair down to level B at the -v / +v end
    int deep = 0;                               // index of the side the deep stair is on
    float Lc[2] = { 70, 70 };                   // |v| of the middle of each landing
    int west[2] = { -1, -1 }, east[2] = { -1, -1 };       // kinds of the halls of level B, -1: none
    float westLen[2] = { 0, 0 }, eastLen[2] = { 0, 0 }, westHw[2] = { 0, 0 }, eastHw[2] = { 0, 0 };
    int farKind = MH_FORGE; float farLen = 26, farHw = 18;
    float fu = 87;                              // the foot of the deep stair
    std::vector<CityCave> caves;
    float sg(int side) const { return side ? 1.f : -1.f; }
    float sU() const { return U1 - 3.f; }
};

MinePlan minePlan(int index) {
    MinePlan m;
    noise::Rng rng(gPlan.seed ^ 0x3A1E5u ^ ((uint32_t)index * 0x9E3779B9u));
    auto pick = [&](int n) { return (int)(rng.next() % (uint32_t)n); };
    m.flights = 2 + pick(2);
    m.A = kCityG - 10.f * m.flights;
    const float dB = m.flights == 3 ? 12.f + 2.f * pick(2) : 12.f + 2.f * pick(3);
    const float dC = 12.f + 2.f * pick(2);
    m.B = m.A - dB; m.C = m.B - dC;
    m.U0 = 51.f + 18.f * (m.flights - 1);
    m.U1 = m.U0 + 26.f + 2.f * pick(4);
    m.hub[0] = 26.f + 2.f * pick(5); m.hub[1] = 26.f + 2.f * pick(5);
    m.hubH = std::min(std::max(16.f + 2.f * pick(4), (m.U1 - m.U0) * 0.5f + 6.f), 5.f - m.A);        // a shallow mine has a low hall
    m.chasmU = m.U1 + 17.f;
    m.bridgeV = (float)(pick(5) - 2) * 5.f;
    m.throne = pick(2) ? 1 : -1;
    for (int s = 0; s < 2; ++s) m.guard[s] = pick(4) ? 15.f + (float)pick((int)m.hub[s] - 22) : 0.f;
    const int st = pick(4);                     // both ends twice in four
    m.stair[0] = st != 0; m.stair[1] = st != 1;
    m.deep = m.stair[0] && m.stair[1] ? pick(2) : m.stair[1] ? 1 : 0;
    int pool[5] = { MH_PILLARS, MH_FORGE, MH_ARMOURY, MH_TOMBS, MH_FEAST };
    for (int i = 4; i > 0; --i) std::swap(pool[i], pool[pick(i + 1)]);
    m.farKind = pick(5) < 3 ? MH_FORGE : pool[0] == MH_FORGE ? pool[1] : pool[0];
    m.farLen = 22.f + 2.f * pick(3); m.farHw = 14.f + 2.f * pick(3);
    int next = 0; bool treasury = false;
    auto hall = [&]() { if (!treasury) { treasury = true; return (int)MH_TREASURY; } while (pool[next % 5] == m.farKind) ++next; return pool[next++ % 5]; };
    for (int s = 0; s < 2; ++s) {
        if (!m.stair[s]) continue;
        m.Lc[s] = m.hub[s] + 9.f + 1.5f * dB;
        const float room = 80.f - m.Lc[s];
        const bool both = m.stair[0] && m.stair[1];
        if (s != m.deep) { m.west[s] = hall(); m.westLen[s] = 24.f + 2.f * pick(6); m.westHw[s] = std::min(10.f + 2.f * pick(4), room); }
        if (!both || s == m.deep ? pick(4) != 0 || !both : pick(5) < 3) { m.east[s] = hall(); m.eastLen[s] = 16.f + 2.f * pick(4); m.eastHw[s] = std::min(8.f + 2.f * pick(3), room); }
    }
    m.fu = m.sU() - 8.f - 1.5f * dC;
    // the natural caves: one chain east of the chasm from the far end of the bare span, one west of the foot of the deep stair
    const float s = m.sg(m.deep), Lc = m.Lc[m.deep];
    auto chain = [&](vec2 at, vec2 dir, vec2 goal, int chambers) {
        float y = m.C + 1.5f;
        auto ok = [&](vec2 q, float r) { return q.x > 14.f + r && q.x < 184.f - r && std::fabs(q.y) < 80.f - r && std::fabs(q.x - m.chasmU) > 15.f + r; };
        for (int c = 0; c < chambers; ++c) {
            for (int leg = 0; leg < 2; ++leg) {
                vec2 want = normalize(goal - at), d = normalize(dir + want * (leg || c ? 0.9f : 0.15f));
                const float a = rng.range(-0.35f, 0.35f);
                d = vec2(d.x * std::cos(a) - d.y * std::sin(a), d.x * std::sin(a) + d.y * std::cos(a));
                vec2 to = at + d * rng.range(8.f, 12.f);
                if (!ok(to, 3.f)) { d = want; to = at + d * 9.f; }
                if (!ok(to, 3.f)) return;
                const float y1 = std::max(y - rng.range(0.2f, 1.0f), m.C - 3.2f);
                m.caves.push_back({ 0, vec3(at.x, y, at.y), vec3(to.x, y1, to.y), rng.range(2.0f, 2.5f), rng.range(2.0f, 2.6f), 0 });
                at = to; dir = d; y = y1;
            }
            const vec3 r(rng.range(8.f, 10.f), rng.range(5.f, 6.5f), rng.range(8.f, 9.5f));
            const float rr = std::max(r.x, r.z);
            vec2 mid = at + dir * (rr * 0.75f);
            if (!ok(mid, rr)) return;
            m.caves.push_back({ 1, vec3(mid.x, y + 0.4f, mid.y), r, 0, 0, pick(4) });
            at = mid + dir * (rr * 0.6f); y -= 0.6f;
        }
    };
    chain(vec2(m.chasmU + 8.5f, s * (Lc + 8.f)), vec2(1, 0), vec2(m.chasmU + rng.range(24.f, 34.f), s * rng.range(-10.f, 15.f)), 2 + pick(3));
    chain(vec2(m.fu - 9.f, s * Lc), vec2(-1, 0), vec2(rng.range(20.f, 36.f), s * rng.range(-10.f, 20.f)), 2 + pick(3));
    return m;
}

std::string mineSummary(int index) {
    const MinePlan m = minePlan(index);
    char b[400]; int n = snprintf(b, sizeof(b), "great stair of %d flights, Hall of Kings %.0f x %.0f m and %.0f high, throne at the %s end, great bridge to the %s",
        m.flights, m.U1 - m.U0, m.hub[0] + m.hub[1], m.hubH, m.throne > 0 ? "left" : "right", mineHallName(m.farKind));
    for (int s = 0; s < 2; ++s) {
        if (!m.stair[s]) continue;
        n += snprintf(b + n, sizeof(b) - (size_t)n, "; %s stair down:", s ? "left" : "right");
        if (m.west[s] >= 0) n += snprintf(b + n, sizeof(b) - (size_t)n, " %s,", mineHallName(m.west[s]));
        if (m.east[s] >= 0) n += snprintf(b + n, sizeof(b) - (size_t)n, " %s over a bridge,", mineHallName(m.east[s]));
        if (s == m.deep) n += snprintf(b + n, sizeof(b) - (size_t)n, " the deep stair");
    }
    int ch = 0; for (const CityCave& c : m.caves) ch += c.type;
    snprintf(b + n, sizeof(b) - (size_t)n, "; %d caverns", ch);
    return b;
}

// The caves of the city in use (Plan::useCity).
void buildCityCaves(int index) {
    if (!gPlan.city) return;
    if (gridSite(gPlan.seed, worldgen::MK_MINE, index)->ok) return;      // a map drawn by hand takes the place of these mines
    const MinePlan m = minePlan(index);
    noise::Rng rng(gPlan.seed ^ 0xC4A5Du ^ ((uint32_t)index * 0x9E3779B9u));
    // the chasm: a row of tall hollows without a floor, from far below the lava to near the surface
    for (float v = -72.f; v <= 72.01f; v += 8.f) {
        float ju = rng.range(-3.f, 3.f); float ru = rng.range(9.5f, 12.5f); float jy = rng.range(-2.f, 2.f);
        bool steady = std::fabs(v - m.bridgeV) < 5.f;                                            // steadier where the bridges cross
        for (int s = 0; s < 2; ++s) if (m.stair[s]) steady = steady || std::fabs(v - m.sg(s) * m.Lc[s]) < 5.f || (s == m.deep && std::fabs(v - m.sg(s) * (m.Lc[s] + 8.f)) < 7.f);
        if (steady) { ju *= 0.3f; ru = 11.5f; }
        const float top = m.A + 11.5f, bottom = -66.f;                                            // room over the great bridge, however shallow the mine
        CaveElem e{ 3, cityM(m.chasmU + ju, (top + bottom) * 0.5f + jy, v) * VPM, vec3(0), 0, 0 };
        vec2 r = abs(gPlan.cityU() * ru + gPlan.cityV() * 8.5f);
        e.b = vec3(r.x, (top - bottom) * 0.5f, r.y) * VPM;
        e.bmin = e.a - e.b - vec3(1.0f * VPM); e.bmax = e.a + e.b + vec3(1.0f * VPM);
        gCave.push_back(e);
    }
    for (const CityCave& c : m.caves) {
        if (c.type == 0) addTunnel(cityM(c.a.x, c.a.y, c.a.z), cityM(c.b.x, c.b.y, c.b.z), c.ra, c.rb);
        else { vec2 r = abs(gPlan.cityU() * c.b.x + gPlan.cityV() * c.b.z); addChamber(cityM(c.a.x, c.a.y, c.a.z), vec3(r.x, c.b.y, r.y)); }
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
void dressMineHall(Kit& h, noise::Rng& rng, int kind, float L, float hw, float H, int tier) {
    const vec3 lavaGlow(3.4f, 1.0f, 0.2f), coolGlow(0.5f, 1.0f, 1.9f), runeGlow(0.2f, 1.4f, 0.9f);
    h.box(BS_DWTRIM, 0, 0, H * 0.5f, -hw, L, H * 0.5f + 0.8f, -hw + 0.1f); h.box(BS_DWTRIM, 0, 0, H * 0.5f, hw - 0.1f, L, H * 0.5f + 0.8f, hw);
    if (kind == MH_PILLARS) {
        int i = 0;
        for (float u = 4.f; u < L - 2.5f; u += 8.f, ++i) { int j = 0; for (float v = -hw + 4.f; v < hw - 2.5f; v += 8.f, ++j) {
            h.cyl(CS_DCOL, 0, u, 0, v, 1.2f, H);
            if ((i + j) & 1) h.brazier(u + 1.7f, 0, v, 0.45f, 1.1f, 1.3f);
        } }
        for (float u = 8.f; u < L - 6.f; u += 16.f) for (int s = -1; s <= 1; s += 2) dwarfStatue(h, u, 0, s * (hw - 1.3f), 0, (float)-s, 4.2f);      // warriors of stone along both walls
        for (int a = 0; a < 2; ++a) for (int b = 0; b < 2; ++b) h.spot(L * (0.25f + 0.5f * a), 0, hw * (b ? 0.5f : -0.5f), tier, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    } else if (kind == MH_TREASURY) {
        for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) h.cyl(CS_DCOL, 0, L * (0.28f + 0.44f * i), 0, hw * (j ? 0.5f : -0.5f), 1.1f, H);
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
        for (int i = 0; i < 2; ++i) for (int s = -1; s <= 1; s += 2) { h.cyl(CS_DCOL, 0, L * (0.27f + 0.42f * i), 0, s * hw * 0.42f, 1.3f, H); h.brazier(L * (0.27f + 0.42f * i), 0, s * (hw * 0.42f - 2.1f), 0.55f, 1.2f, 1.5f); }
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
    const float G = kCityG, A = m.A, B = m.B, C = m.C;
    const float U0 = m.U0, U1 = m.U1, mid = (U0 + U1) * 0.5f, chU = m.chasmU, bv = m.bridgeV, sU = m.sU();
    const float T = 0.6f;                                   // dressed stone behind every wall, floor and ceiling
    const vec3 lavaGlow(3.4f, 1.0f, 0.2f), coolGlow(0.5f, 1.0f, 1.9f), shroomGlow(0.3f, 1.2f, 0.8f), runeGlow(0.2f, 1.4f, 0.9f);

    struct Room { float u0, v0, u1, v1, y, h; int arch; bool floor; };
    std::vector<Room> rooms;
    auto room = [&](float u0, float v0, float u1, float v1, float y, float h, int arch = 0, bool floor = true) { rooms.push_back({ u0, std::min(v0, v1), u1, std::max(v0, v1), y, h, arch, floor }); };
    // a hall with its door at (u, v), running toward +u (fwd 1) or -u (-1)
    struct Hall { float u, v, y; int fwd; int kind; float L, hw, H; int tier; };
    std::vector<Hall> halls;

    // ---------------- the rooms ----------------
    room(3, -2.6f, 10, 2.6f, G, 7, 1);                      // gate passage
    room(10, -9, 34, 9, G, 10);                             // gate hall
    for (int i = 0; i < m.flights; ++i)                     // the great stair: flights of fifty steps
        room(i ? 36.f + 18.f * i : 34.f, -4, i == m.flights - 1 ? 51.f + 18.f * i : 54.f + 18.f * i, 4, G - 10.f * (i + 1), i ? 15.5f : 17.f, 0, false);
    room(U0, -m.hub[0], U1, m.hub[1], A, m.hubH, m.hubH >= (U1 - U0) * 0.5f + 6.f ? 2 : 0);        // the Hall of Kings: vaulted where it is high enough, else under a flat roof
    for (int s = 0; s < 2; ++s) if (m.guard[s] > 0) room(U0 - 11, m.sg(s) * (m.guard[s] - 6), U0 - T, m.sg(s) * (m.guard[s] + 6), A, 4.6f);     // guard rooms off the hall
    room(U1, bv - 3.5f, U1 + 6, bv + 3.5f, A, 7, 1);        // to the great bridge
    room(chU + 13, bv - 3.5f, chU + 19, bv + 3.5f, A, 7, 1);
    room(chU + 19, bv - m.farHw, chU + 19 + m.farLen, bv + m.farHw, A, 11);     // the hall beyond the bridge
    halls.push_back({ chU + 19, bv, A, 1, m.farKind, m.farLen, m.farHw, 11, 1 });
    for (int s = 0; s < 2; ++s) {
        if (!m.stair[s]) continue;
        const float g = m.sg(s), h = m.hub[s], Lc = m.Lc[s], Lv0 = Lc - 5.f;
        room(sU - 1.8f, g * h, sU + 1.8f, g * (h + 4.5f), A, 4.6f, 2);                              // down to level B
        room(sU - 1.8f, g * (h + 4), sU + 1.8f, g * (Lv0 + 0.5f), B, A - B + 4.6f, 0, false);
        room(sU - 8, g * Lv0, sU + 4, g * (Lv0 + 10), B, 6);                                        // the landing
        if (m.west[s] >= 0) {
            const float w1 = sU - 20;
            room(w1, g * (Lc - 2), sU - 8, g * (Lc + 2), B, 5, 1);
            room(w1 - m.westLen[s], g * (Lc - m.westHw[s]), w1, g * (Lc + m.westHw[s]), B, 9);
            halls.push_back({ w1, g * Lc, B, -1, m.west[s], m.westLen[s], m.westHw[s], 9, 2 });
        }
        if (m.east[s] >= 0) {
            room(sU + 4, g * (Lc - 2), sU + 10, g * (Lc + 2), B, 5, 1);                             // to the second bridge
            room(chU + 12, g * (Lc - 2), chU + 18, g * (Lc + 2), B, 5, 1);
            room(chU + 18, g * (Lc - m.eastHw[s]), chU + 18 + m.eastLen[s], g * (Lc + m.eastHw[s]), B, 8);
            halls.push_back({ chU + 18, g * Lc, B, 1, m.east[s], m.eastLen[s], m.eastHw[s], 8, 2 });
        }
        if (s == m.deep) {                                                                          // on down to level C
            room(m.fu, g * (Lc - 2), sU - 8, g * (Lc + 2), C, B - C + 4.6f, 0, false);
            room(m.fu - 10, g * (Lc - 6), m.fu, g * (Lc + 11), C, 6);                               // the foot of the deep stair
            room(m.fu, g * (Lc + 6), chU - 9, g * (Lc + 10), C, 5, 1);                              // the deep road
        }
    }

    for (const Room& r : rooms) k.box(BS_DWARF, 0, r.u0 - T, r.y - T, r.v0 - T, r.u1 + T, r.y + r.h + T, r.v1 + T);
    // the face of the gate
    k.box(BS_DWARF, 0, -1.5f, G - 2, -9, 3.2f, G + 13, 9);
    k.box(BS_DWARF, 0, -2.4f, G - 2, -9, -1.5f, G + 11.5f, -6.4f);
    k.box(BS_DWARF, 0, -2.4f, G - 2, 6.4f, -1.5f, G + 11.5f, 9);
    k.box(BS_PLAIN, Mat::DwarfStoneLight, -2.7f, G + 11.5f, -9.6f, -1.5f, G + 12.3f, 9.6f);
    k.box(BS_DWTRIM, 0, -1.7f, G + 8.4f, -6.4f, -1.5f, G + 9.6f, 6.4f);
    k.box(BS_PLAIN, Mat::RuneGlow, -1.6f, G + 7.5f, -1.8f, -1.5f, G + 7.65f, 1.8f);
    k.box(BS_DWFLOOR, 0, -16, G - 0.4f, -6, -1.5f, G, 6);                                       // the forecourt
    k.air(-16, G, -6, -2.4f, G + 0.8f, 6);
    for (const Room& r : rooms) if (r.floor) k.box(BS_DWFLOOR, 0, r.u0, r.y - 0.2f, r.v0, r.u1, r.y, r.v1);
    for (const Room& r : rooms) k.air(r.u0, r.y, r.v0, r.u1, r.y + r.h, r.v1, r.arch);

    // ---------------- doors: cut through the dressed stone between rooms ----------------
    k.air(-3, G, -2.6f, 3.5f, G + 7, 2.6f, 1);                                                  // the gate
    k.air(9.5f, G, -2.6f, 10.5f, G + 7, 2.6f, 1);
    k.air(33.5f, G, -4, 34.5f, G + 7, 4);                                                       // gate hall -> stair
    k.air(U0 - 0.5f, A, -4, U0 + 0.5f, A + 6, 4);                                               // stair -> Hall of Kings
    for (int s = 0; s < 2; ++s) if (m.guard[s] > 0) k.air(U0 - 1, A, m.sg(s) * (m.guard[s] - 1.4f), U0 + 0.5f, A + 3.2f, m.sg(s) * (m.guard[s] + 1.4f), 1);
    k.air(U1 - 0.5f, A, bv - 3.5f, U1 + 0.5f, A + 6, bv + 3.5f, 1);                             // hall -> bridge
    k.air(U1 + 5.5f, A, bv - 3.5f, chU + 13.5f, A + 7, bv + 3.5f, 1);                          // the way over the bridge, clear from door to door
    k.air(chU + 18.5f, A, bv - 3.5f, chU + 19.5f, A + 7, bv + 3.5f, 1);
    for (int s = 0; s < 2; ++s) {
        if (!m.stair[s]) continue;
        const float g = m.sg(s), h = m.hub[s], Lc = m.Lc[s], Lv0 = Lc - 5.f;
        k.air(sU - 1.8f, A, g * (h - 0.6f), sU + 1.8f, A + 4.6f, g * (h + 0.6f), 2);            // hall -> stair down
        k.air(sU - 1.8f, B, g * (Lv0 - 0.6f), sU + 1.8f, B + 4.6f, g * (Lv0 + 1), 2);
        k.stairs(sU - 1.8f, B, g * (h + 4), sU + 1.8f, A, g * Lv0, s ? 3 : 2, 2);               // falling away from the hall
        for (int i = 0; i < 3; ++i) k.sconce(s ? sU - 1.65f : sU + 1.65f, A - (A - B) * (0.2f + 0.3f * i) + 1.9f, g * (h + 4 + (Lv0 - h - 4) * (0.2f + 0.3f * i)));
        k.brazier(sU - 6, B, g * (Lc + 3.6f), 0.5f, 1.2f, 1.4f); k.brazier(sU - 6, B, g * (Lc - 3.6f), 0.5f, 1.2f, 1.4f);
        k.spot(sU - 3, B, g * Lc, 2, ES_CITY, ES_HIGH | ES_FIRE);
        if (m.west[s] >= 0) { k.air(sU - 8.6f, B, g * (Lc - 2), sU - 7.4f, B + 5, g * (Lc + 2), 1); k.air(sU - 20.6f, B, g * (Lc - 2), sU - 19.4f, B + 5, g * (Lc + 2), 1); }
        if (m.east[s] >= 0) {
            k.air(sU + 3.4f, B, g * (Lc - 2), sU + 4.6f, B + 5, g * (Lc + 2), 1); k.air(sU + 9.4f, B, g * (Lc - 2), chU + 12.6f, B + 5, g * (Lc + 2), 1);
            k.air(chU + 17.4f, B, g * (Lc - 2), chU + 18.6f, B + 5, g * (Lc + 2), 1);
            // the second bridge: narrower, low kerbs
            k.box(BS_ARCH, 0, chU - 10.6f, B - 5.5f, g * (Lc - 2), chU + 12.6f, B - 0.8f, g * (Lc + 2));
            k.box(BS_DWFLOOR, 0, chU - 10.6f, B - 0.8f, g * (Lc - 2), chU + 12.6f, B, g * (Lc + 2));
            k.box(BS_DWARF, 0, chU - 10.6f, B, g * (Lc - 2), chU + 12.6f, B + 0.5f, g * (Lc - 1.7f)); k.box(BS_DWARF, 0, chU - 10.6f, B, g * (Lc + 1.7f), chU + 12.6f, B + 0.5f, g * (Lc + 2));
            k.brazier(chU - 7, B + 0.5f, g * (Lc - 1.85f), 0.3f, 0.6f, 1.2f); k.brazier(chU + 9, B + 0.5f, g * (Lc + 1.85f), 0.3f, 0.6f, 1.2f);
            k.spot(chU + 1, B, g * Lc, 2, ES_CITY, ES_HIGH | ES_FIRE);
            k.spot(chU + 2, B + 5.f, g * (Lc - 20), 2, ES_CITY, ES_AIR | ES_HIGH | ES_FIRE);
        }
        if (s == m.deep) {
            const float fu = m.fu;
            k.air(sU - 8.6f, B, g * (Lc - 2), sU - 7.4f, B + 4.6f, g * (Lc + 2));               // landing -> deep stair
            k.air(fu - 0.6f, C, g * (Lc - 2), fu + 0.6f, C + 4.6f, g * (Lc + 2));
            k.air(fu - 0.6f, C, g * (Lc + 6), fu + 0.6f, C + 5, g * (Lc + 10), 1);              // -> deep road
            k.air(chU - 9.6f, C, g * (Lc + 6), chU + 12.6f, C + 4.2f, g * (Lc + 10), 1);
            k.air(fu - 11, C + 0.1f, g * (Lc - 2.5f), fu - 9.4f, C + 3.6f, g * (Lc + 2.5f), 1);  // -> the western caves
            k.stairs(fu, C, g * (Lc - 2), sU - 8, B, g * (Lc + 2), 0, 2);                       // the deep stair, falling toward -u
            // the bare span of the deep road
            k.box(BS_ARCH, 0, chU - 9.6f, C - 4.5f, g * (Lc + 6.8f), chU + 12.6f, C - 0.6f, g * (Lc + 9.2f));
            k.box(BS_PLAIN, Mat::Basalt, chU - 9.6f, C - 0.6f, g * (Lc + 6.8f), chU + 12.6f, C, g * (Lc + 9.2f));
            k.spot(chU + 1, C, g * (Lc + 8), 3, ES_CITY, ES_HIGH | ES_FIRE);
            k.spot(chU, C + 5.f, g * (Lc - 12), 3, ES_CITY, ES_AIR | ES_HIGH | ES_FIRE);
            k.brazier(fu - 8, C, g * (Lc - 4), 0.5f, 1.2f, 1.4f); k.brazier(fu - 2, C, g * (Lc + 9), 0.5f, 1.2f, 1.4f);
            k.spot(fu - 5, C, g * (Lc + 4), 3, ES_CITY, ES_HIGH | ES_FIRE);
            for (float u = fu + 3; u < chU - 10; u += 10.f) k.sconce(u, C + 2.0f, g * (Lc + 9.85f));
            for (int i = 0; i < 3; ++i) k.sconce(fu + (sU - 8 - fu) * (0.2f + 0.3f * i), C + (B - C) * (0.2f + 0.3f * i) + 1.8f, g * (Lc - 1.85f));       // down the deep stair
            k.spot((fu + chU - 9) * 0.5f, C, g * (Lc + 8), 3, ES_CITY, 0);
        }
    }

    // ---------------- the great stair ----------------
    k.box(BS_DWFLOOR, 0, 34, G - 0.2f, -4, 36, G, 4);                         // landings
    k.box(BS_DWFLOOR, 0, 34, G - 10, -4, 36, G - 0.2f, 4);
    for (int i = 0; i < m.flights; ++i) {
        const float y = G - 10.f * (i + 1), u = 36.f + 18.f * i;
        k.stairs(u, y, -4, u + 15, y + 10, 4, 1, 2);
        if (i < m.flights - 1) {
            k.box(BS_DWFLOOR, 0, u + 15, y - 0.2f, -4, u + 18, y, 4);
            for (int s = -1; s <= 1; s += 2) k.brazier(u + 16.5f, y, s * 3.2f, 0.5f, 1.2f, 1.4f);  // fire bowls on the landings
            if (i == 0) k.spot(u + 16.5f, y, 0, 1, ES_CITY, ES_HIGH);
        }
    }
    for (int s = -1; s <= 1; s += 2) k.brazier(35, G, s * 3.3f, 0.45f, 1.1f);

    // ---------------- gate and gate hall ----------------
    k.brazier(-5, G, -4.6f, 0.75f, 1.5f, 1.6f); k.brazier(-5, G, 4.6f, 0.75f, 1.5f, 1.6f);
    for (int i = 0; i < 4; ++i) for (int s = -1; s <= 1; s += 2) k.cyl(CS_DCOL, 0, 14 + i * 5.33f, G, s * 5.2f, 1.0f, 10);
    for (int i = 0; i < 2; ++i) for (int s = -1; s <= 1; s += 2) k.brazier(16.7f + i * 10.6f, G, s * 7.6f, 0.55f, 1.2f, 1.4f);
    k.box(BS_DWTRIM, 0, 10, G + 6, -9, 34, G + 6.8f, -8.9f); k.box(BS_DWTRIM, 0, 10, G + 6, 8.9f, 34, G + 6.8f, 9);
    k.spot(22, G, 0, 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    k.spot(29, G, 6.5f, 1, ES_CITY, ES_HIGH | ES_FIRE);

    // ---------------- the Hall of Kings ----------------
    {
        const float H = m.hubH, off = std::min(8.5f, (U1 - U0) * 0.5f - 6.f);
        int i = 0;
        for (float v = bv + 5.f - 10.f * std::floor((bv + 5.f + m.hub[0] - 5.f) / 10.f); v <= m.hub[1] - 5.f; v += 10.f, ++i) for (int s = -1; s <= 1; s += 2) {
            const float u = mid + s * off;                  // the way to the bridge passes between two pairs of columns
            k.cyl(CS_DCOL, 0, u, A, v, 2.45f, H - 1.4f);
            k.brazier(u - s * 2.6f, A, v, 0.6f, 1.3f, 1.5f);
            if (!(i & 1) && std::fabs(v) > 6.5f) dwarfStatue(k, s < 0 ? U0 + 1.5f : U1 - 1.5f, A, v, (float)-s, 0, 5.5f);      // kings of old against the long walls, clear of the ways in
            if ((i & 1) && H > 12.5f) {                     // a lantern of blue crystal high on every second column
                k.box(BS_PLAIN, Mat::Brass, u - s * 1.75f, A + 9.6f, v - 0.2f, u - s * 1.45f, A + 9.7f, v + 0.2f);
                k.box(BS_PLAIN, Mat::CrystalBlue, u - s * 1.75f, A + 9.7f, v - 0.15f, u - s * 1.5f, A + 10.3f, v + 0.15f);
                k.light(u - s * 2.2f, A + 10.f, v, coolGlow);
            }
        }
        k.box(BS_DWTRIM, 0, U0, A + 5.0f, -m.hub[0], U0 + 0.1f, A + 6.0f, m.hub[1]); k.box(BS_DWTRIM, 0, U1 - 0.1f, A + 5.0f, -m.hub[0], U1, A + 6.0f, m.hub[1]);
        // the dais and the throne at one end; e(d) is d meters in from that end's wall
        const float te = (float)m.throne, E = m.throne > 0 ? m.hub[1] : m.hub[0];
        auto e = [&](float d) { return te * (E - d); };
        k.box(BS_DWFLOOR, 0, mid - 7, A, e(7.6f), mid + 7, A + 1.2f, e(0.6f));
        k.stairs(mid - 5, A, e(10), mid + 5, A + 1.2f, e(7.6f), m.throne > 0 ? 2 : 3, 2);
        k.box(BS_PLAIN, Mat::DwarfStoneDark, mid - 1, A + 1.2f, e(3.6f), mid + 1, A + 1.9f, e(2.2f));                       // the seat
        k.box(BS_DWARF, 0, mid - 1.2f, A + 1.2f, e(2.2f), mid + 1.2f, A + 5.4f, e(1.6f));                                   // its back
        k.box(BS_DWTRIM, 0, mid - 1.2f, A + 4.6f, e(2.3f), mid + 1.2f, A + 5.4f, e(2.2f));
        k.box(BS_PLAIN, Mat::DwarfStoneLight, mid - 1.4f, A + 1.2f, e(3.6f), mid - 1, A + 2.5f, e(2.2f)); k.box(BS_PLAIN, Mat::DwarfStoneLight, mid + 1, A + 1.2f, e(3.6f), mid + 1.4f, A + 2.5f, e(2.2f));
        k.box(BS_PLAIN, Mat::RuneGlow, mid - 0.15f, A + 5.4f, e(2.05f), mid + 0.15f, A + 5.9f, e(1.75f));
        k.light(mid, A + 4.f, e(4), runeGlow);
        k.brazier(mid - 5, A + 1.2f, e(3.5f), 0.7f, 1.5f, 1.6f); k.brazier(mid + 5, A + 1.2f, e(3.5f), 0.7f, 1.5f, 1.6f);
        for (int b = 0; b < 3; ++b) k.box(BS_BANNER, b == 1 ? (uint8_t)Mat::ClothRed : (uint8_t)Mat::ClothBlue, mid - 5.8f + b * 4.4f, A + 6.5f, e(0.15f), mid - 3 + b * 4.4f, A + std::min(15.5f, H - 1.f), e(0.08f));
        // a monument at the other end: a stepped plinth with a pillar of runes
        const float E2 = m.throne > 0 ? m.hub[0] : m.hub[1];
        auto f = [&](float d) { return -te * (E2 - d); };
        k.box(BS_DWFLOOR, 0, mid - 4, A, f(3), mid + 4, A + 0.6f, f(9)); k.box(BS_DWARF, 0, mid - 2.6f, A + 0.6f, f(4), mid + 2.6f, A + 1.8f, f(8));
        k.cyl(CS_DCOL, 0, mid, A + 1.8f, f(6), 1.6f, std::min(9.6f, H - 5.f));
        k.box(BS_PLAIN, Mat::RuneGlow, mid - 0.3f, A + 1.8f + std::min(9.6f, H - 5.f), f(6.3f), mid + 0.3f, A + 2.4f + std::min(9.6f, H - 5.f), f(5.7f));
        k.light(mid, A + 2.8f + std::min(9.6f, H - 5.f), f(6), runeGlow * 1.3f);
        const float span = m.hub[0] + m.hub[1];
        for (int j = 0; j < 4; ++j) k.spot(mid, A, -m.hub[0] + span * (0.17f + 0.22f * j), 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
        for (int j = 0; j < 4; ++j) k.spot(j & 1 ? U0 + 3.5f : U1 - 3.5f, A, -m.hub[0] + span * (0.125f + 0.25f * j), 1, ES_CITY, ES_HIGH | ES_FIRE);
        k.spot(mid, A + H * 0.6f, bv, 1, ES_CITY, ES_AIR | ES_HIGH);
        for (int s = 0; s < 2; ++s) if (m.guard[s] > 0) {                                           // guard rooms
            const float g = m.sg(s), v = g * m.guard[s], u = U0 - 11;
            k.table(u + 4, A, v, 1.3f, 0.6f); k.barrel(u + 1, A, v - g * 5.2f); k.barrel(u + 1.8f, A, v - g * 5.3f); k.crate(u + 1.2f, A, v + g * 5.1f, 0.45f);
            k.box(BS_HAY, 0, u + 6.5f, A, v + g * 4.2f, u + 8.5f, A + 0.45f, v + g * 5.6f);
            k.sconce(u + 0.15f, A + 1.7f, v);
            k.spot(u + 5, A, v + g * 2.5f, 1, ES_CITY, 0);
        }
    }

    // ---------------- the chasm and the great bridge ----------------
    k.box(BS_LAVA, 0, chU - 18, -64, -82, chU + 18, kLavaY, 82);
    for (float v = -72.f; v <= 72.01f; v += 9.f) { k.light(chU - 3.f, kLavaY + 3.f, v, lavaGlow * 1.15f); k.light(chU + 4.f, kLavaY + 9.f, v + 4.5f, lavaGlow * 0.8f); }
    k.box(BS_ARCH, 0, U1 + 5.6f, A - 8.5f, bv - 3.5f, chU + 13.4f, A - 1.0f, bv + 3.5f);
    k.box(BS_DWFLOOR, 0, U1 + 5.6f, A - 1.0f, bv - 3.5f, chU + 13.4f, A, bv + 3.5f);
    for (int s = -1; s <= 1; s += 2) {
        float v0 = bv + (s > 0 ? 3.0f : -3.5f);
        k.box(BS_DWARF, 0, U1 + 5.6f, A, v0, chU + 13.4f, A + 1.1f, v0 + 0.5f);
        k.box(BS_PLAIN, Mat::DwarfStoneLight, U1 + 5.6f, A + 1.1f, v0 - 0.05f, chU + 13.4f, A + 1.2f, v0 + 0.55f);
        for (int i = 0; i < 4; ++i) { float u = U1 + 8.f + i * 6.67f; k.box(BS_DWARF, 0, u - 0.4f, A, v0 - 0.1f, u + 0.4f, A + 1.6f, v0 + 0.6f); k.brazier(u, A + 1.6f, v0 + 0.25f, 0.35f, 0.7f, 1.3f); }
    }
    k.spot(chU + 1, A, bv, 1, ES_CITY, ES_HIGH | ES_FIRE);
    k.spot(chU + 1, A + 6.f, bv + 9.f, 1, ES_CITY, ES_AIR | ES_HIGH);
    k.spot(chU - 3, A - 6.f, bv - 24.f, 2, ES_CITY, ES_AIR | ES_HIGH | ES_FIRE);

    // ---------------- the halls ----------------
    for (const Hall& hl : halls) {
        Kit h(info, rng);
        h.o = k.o + k.U * hl.u + k.V * hl.v; h.U = k.U * (float)hl.fwd; h.V = k.V; h.y0 = hl.y;
        dressMineHall(h, rng, hl.kind, hl.L, hl.hw, hl.H, hl.tier);
    }

    // ---------------- routes for the benchmark camera and for --bot city ----------------
    {
        std::vector<vec2> walk = { { -14, 0 }, { -2, 0 }, { 8, 0 }, { 22, 0 }, { 35, 0 } };
        for (int i = 0; i < m.flights; ++i) { walk.push_back({ 44.f + 18.f * i, 0 }); walk.push_back({ 52.5f + 18.f * i, 0 }); }
        walk.back() = { U0 + 2.5f, 0 };
        if (bv != 0) walk.push_back({ U0 + 2.5f, bv });
        for (float u : { mid, U1 - 2, U1 + 5, chU + 1, chU + 14, chU + 21, chU + 19 + m.farLen * 0.46f }) walk.push_back({ u, bv });
        auto floorAt = [&](float u) { return u < 36.f ? G : u >= U0 ? A : G - 10.f * std::floor((u - 36.f) / 18.f) - std::min(10.f, (u - 36.f - 18.f * std::floor((u - 36.f) / 18.f)) / 1.5f); };
        if (index == 0) {
            info.benchCity.push_back(k.M(-24, G + 3.5f, 3));
            for (size_t i = 1; i < walk.size(); ++i) info.benchCity.push_back(k.M(walk[i].x, floorAt(walk[i].x) + (walk[i].x > U0 && walk[i].x < U1 ? std::min(7.f, m.hubH * 0.5f) : 2.8f), walk[i].y + ((i & 1) ? 0.5f : -0.5f)));
            for (vec2 p : walk) info.botCityRoute.push_back(k.M(p.x, G, p.y));
        } else { info.siteRoads.push_back(vec3(WorldInfo::kRoadMark, 20.f + index, 0)); for (vec2 p : walk) info.siteRoads.push_back(k.M(p.x, G, p.y)); }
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
