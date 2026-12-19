// Included in WorldGen.cpp. The points of interest of the hexes (Overland.h). Every hex of the land rolls a d6; on
// a 1 it holds one point of interest: a d20 says what stands there, a second what has become of it. Small towers
// and fortified keeps are the land's towers (the planner sets them down in the hexes that rolled them), villages,
// towns and cities are its settlements (so many to a map, see Settle.inl); everything else is built here, where the
// ground of its hex will carry it: a natural landmark, a temple, barrow mounds, a ravine, a monster nest, a hermit's
// abode, a cave formation, ancient dolmens, a barbarian camp, a holy shrine.

struct PoiSite {
    vec2 c{0};                   // where it stands
    int col = 0, row = 0;
    worldgen::HexRoll roll;
    int location = 0;
    int settlement = -1;         // index into the plan's settlements, -2 the town the hero starts in
    int tower = -1;              // index into the plan's towers
    bool chosen = false;         // set on the map, not rolled
    float radius = 5.f;
    float yaw = 0;
};
std::vector<PoiSite> gPois;
int gPoiLost = 0;                // hexes whose point of interest found no ground to stand on

static float poiRadius(int location) {
    switch (location) {
        case worldgen::PL_TEMPLE: return 8.f;
        case worldgen::PL_BARROWS: return 12.f;
        case worldgen::PL_RAVINE: return 19.f;
        case worldgen::PL_CAMP: return 9.f;
        case worldgen::PL_CAVES: return 7.f;
        case worldgen::PL_SHRINE: return 4.f;
        default: return 6.f;
    }
}

static void registerPoi(int index) {
    const PoiSite& s = gPois[(size_t)index];
    const float R = s.radius + 10.f;
    for (int z = (int)std::floor((s.c.y - R) / kPoiCell); z <= (int)std::floor((s.c.y + R) / kPoiCell); ++z)
        for (int x = (int)std::floor((s.c.x - R) / kPoiCell); x <= (int)std::floor((s.c.x + R) / kPoiCell); ++x)
            if (x >= 0 && z >= 0 && x < gPoiNx && z < gPoiNz) gPoiCells[(size_t)z * gPoiNx + x].push_back({ s.c, s.radius });
}
static void addBump(const Bump& b) {
    const vec2 lo = min(b.a, b.b) - vec2(b.r + 8.f), hi = max(b.a, b.b) + vec2(b.r + 8.f);
    gBumps.push_back(b);
    for (int z = (int)std::floor(lo.y / kPoiCell); z <= (int)std::floor(hi.y / kPoiCell); ++z)
        for (int x = (int)std::floor(lo.x / kPoiCell); x <= (int)std::floor(hi.x / kPoiCell); ++x)
            if (x >= 0 && z >= 0 && x < gPoiNx && z < gPoiNz) gBumpCells[(size_t)z * gPoiNx + x].push_back((uint16_t)(gBumps.size() - 1));
}

// Lists the points of interest of the land a plan gives and shapes the ground under those that need it (a level
// floor for a temple, mounds for the barrows, the cut of a ravine). Called once the plan is made.
void preparePois(uint32_t seed) {
    const worldgen::Plan& P = gPlan;
    gPois.clear(); gBumps.clear(); gPoiLost = 0;
    gPoiNx = (int)std::ceil(P.sizeX / kPoiCell) + 1; gPoiNz = (int)std::ceil(P.sizeZ / kPoiCell) + 1;
    gPoiCells.assign((size_t)gPoiNx * gPoiNz, {}); gBumpCells.assign((size_t)gPoiNx * gPoiNz, {});
    if (getenv("VX_NO_POIS") || P.attempt < 0) return;
    const float A = worldgen::kHexAcross;
    const int cols = (int)std::ceil(P.sizeX / A) + 1, rows = (int)std::ceil(P.sizeZ / (A * 0.8660254f)) + 1;
    std::vector<int> taken((size_t)cols * rows, 0);
    auto take = [&](vec2 q, PoiSite& s) {
        worldgen::hexAtPoint(q, A, s.col, s.row);
        if (s.col < 0 || s.row < 0 || s.col >= cols || s.row >= rows || taken[(size_t)s.row * cols + s.col]) return false;
        taken[(size_t)s.row * cols + s.col] = 1;
        s.roll = worldgen::rollHex(seed, s.col, s.row);
        s.chosen = !s.roll.poi() || s.roll.location != s.location;
        worldgen::rollDevelopment(seed, s.col, s.row, s.roll);
        return true;
    };
    // the places the plan set down are the points of interest of their hexes
    if (P.hasTown) { PoiSite s; s.c = P.town; s.location = worldgen::PL_TOWN; s.settlement = -2; s.radius = worldgen::kTownHalf; if (take(P.town, s)) { s.chosen = true; gPois.push_back(s); } }
    for (size_t i = 0; i < P.settlements.size(); ++i) {
        const worldgen::Settlement& st = P.settlements[i];
        PoiSite s; s.c = st.c; s.settlement = (int)i; s.radius = std::max(st.plan.half().x, st.plan.half().y);
        s.location = st.plan.type == worldgen::SE_VILLAGE ? worldgen::PL_VILLAGE : (st.plan.type == worldgen::SE_TOWN ? worldgen::PL_TOWN : worldgen::PL_CITY);
        if (take(st.c, s)) { s.chosen = true; gPois.push_back(s); }
    }
    for (size_t i = 0; i < P.towers.size(); ++i) {
        PoiSite s; s.c = P.towers[i].c; s.tower = (int)i; s.radius = 9.f;
        s.location = P.towers[i].kind == 1 ? worldgen::PL_KEEP : worldgen::PL_TOWER;
        if (take(s.c, s)) gPois.push_back(s);
    }
    const size_t planned = gPois.size();
    // the rest as the dice of each hex say
    for (int r = 0; r < rows; ++r) for (int c = 0; c < cols; ++c) {
        if (taken[(size_t)r * cols + c]) continue;
        const worldgen::HexRoll h = worldgen::rollHex(seed, c, r);
        if (!h.poi()) continue;
        const vec2 ctr = worldgen::hexCentreOf(c, r, A);
        if (ctr.x < 0 || ctr.y < 0 || ctr.x > P.sizeX || ctr.y > P.sizeZ || P.coast(ctr.x, ctr.y) < -A * 0.5f) continue;      // open sea
        if (h.location == worldgen::PL_TOWER || h.location == worldgen::PL_KEEP) { ++gPoiLost; continue; }                   // the planner found it no ground
        PoiSite s; s.col = c; s.row = r; s.roll = h; s.location = h.location; s.radius = poiRadius(h.location);
        noise::Rng rng(noise::hash3i(c, r, (int)seed, 0x901Au) | 1u);
        const float R = s.radius;
        bool found = false;
        for (int k = 0; k < 60 && !found; ++k) {
            const float an = rng.range(0.f, 6.2832f), rad = rng.range(0.f, A * 0.36f);
            const vec2 q = round(ctr + vec2(std::cos(an), std::sin(an)) * rad);
            if (q.x < R + 10 || q.y < R + 10 || q.x > P.sizeX - R - 10 || q.y > P.sizeZ - R - 10 || P.coast(q.x, q.y) < R + 16.f) continue;
            int hc, hr; worldgen::hexAtPoint(q, A, hc, hr);
            if (hc != c || hr != r) continue;
            const float y = terrainHeight(q.x, q.y);
            if (y < kWaterY + 0.6f || lakeDist(q.x, q.y) < R + 5.f || P.riverDist(q) < R + 5.f) continue;
            if (P.townBox(q.x, q.y) < R + 24.f || castleBox(q.x, q.y) < R + 34.f || length(q - P.abbeyNear(q)) < R + 40.f || P.towerDist(q) < R + 18.f) continue;
            if (hillAmount(q.x, q.y) > 0.f || length(q - P.hillNear(q)) < R + 45.f || length(q - kSpawn) < R + 30.f || P.cityAt(q, R + 20.f) >= 0) continue;
            if (!P.swamps.empty() && P.swampIn(q.x, q.y) > -R) continue;
            bool bad = false;
            const float steep = s.location == worldgen::PL_RAVINE || s.location == worldgen::PL_LANDMARK ? 0.34f : 0.2f;      // how far the ground may rise or fall across it
            for (int i = 0; i < 8 && !bad; ++i) {
                const vec2 o = q + vec2(std::cos(i * 0.7854f), std::sin(i * 0.7854f)) * R;
                float bd, by, bw;
                if (std::fabs(terrainHeight(o.x, o.y) - y) > steep * R + 0.5f || terrainHeight(o.x, o.y) < kWaterY + 0.4f) bad = true;
                else if (keepClear(o.x, o.y, 2.f, 3.f) || P.cragged(o.x, o.y)) bad = true;
                else if (!P.brooks.empty() && P.brookAt(o.x, o.y, bd, by, bw)) bad = true;
            }
            if (bad || keepClear(q.x, q.y, 2.f, std::min(R, 5.5f))) continue;
            for (size_t i = planned; i < gPois.size() && !bad; ++i) if (length(gPois[i].c - q) < gPois[i].radius + R + 12.f) bad = true;
            if (bad) continue;
            s.c = q; s.yaw = rng.range(0.f, 6.2832f);
            found = true;
        }
        if (!found) { ++gPoiLost; continue; }
        gPois.push_back(s);
    }
    // the ground under them
    for (size_t i = planned; i < gPois.size(); ++i) {
        const PoiSite& s = gPois[i];
        const float y = terrainHeight(s.c.x, s.c.y);
        const vec2 d(std::cos(s.yaw), std::sin(s.yaw));
        if (s.location == worldgen::PL_TEMPLE || s.location == worldgen::PL_HERMIT || s.location == worldgen::PL_CAMP || s.location == worldgen::PL_SHRINE)
            addBump({ 0, s.c, s.c, s.radius, std::round(y * 10.f + 1.f) / 10.f });
        else if (s.location == worldgen::PL_BARROWS) {
            for (int k = 0; k < 3; ++k) { const float a = s.yaw + k * 2.0944f; addBump({ 1, s.c + vec2(std::cos(a), std::sin(a)) * 6.2f, vec2(0), k == 0 ? 5.6f : 4.6f, k == 0 ? 2.6f : 2.0f }); }
        } else if (s.location == worldgen::PL_RAVINE) addBump({ 2, s.c - d * 15.f, s.c + d * 15.f, 3.4f, 5.2f });
    }
    for (size_t i = planned; i < gPois.size(); ++i) registerPoi((int)i);
}

// Sets the hexes' flag for a point of interest.
static void markPoiHexes(WorldInfo& info) {
    for (const PoiSite& s : gPois) if (s.col >= 0 && s.row >= 0 && s.col < info.hexCols && s.row < info.hexRows) info.hexes[(size_t)s.row * info.hexCols + s.col] |= HX_POI;
}

static PoiInfo poiInfo(const PoiSite& s) {
    const worldgen::Plan& P = gPlan;
    PoiInfo pi{};
    vec2 at = s.c;
    if (s.tower >= 0) at = s.c + worldgen::Plan::dirVec(P.towers[(size_t)s.tower].dir) * 8.f;
    if (s.settlement >= 0) at = P.settlements[(size_t)s.settlement].gate();
    pi.pos = vec3(at.x, terrainHeight(at.x, at.y), at.y);
    pi.cache = pi.pos;
    pi.radius = s.radius;
    pi.location = (uint8_t)s.location;
    pi.development = s.settlement == -2 ? 255 : (uint8_t)s.roll.development;
    pi.cataclysm = s.settlement == -2 ? 0 : (uint8_t)s.roll.cataclysm;
    pi.flags = (uint8_t)((s.chosen ? PF_CHOSEN : 0) | (pi.development == worldgen::PD_TREASURE ? PF_TREASURE : 0));
    pi.col = (int16_t)s.col; pi.row = (int16_t)s.row;
    pi.settlement = (int16_t)s.settlement;
    return pi;
}

void buildPois(WorldInfo& info, uint32_t seed) {
    using namespace worldgen;
    const worldgen::Plan& P = gPlan;
    info.pois.clear();
    for (size_t pi = 0; pi < gPois.size(); ++pi) {
        const PoiSite& s = gPois[pi];
        PoiInfo out = poiInfo(s);
        const int dev = out.development;
        const bool ruined = dev != 255 && developmentRuined(dev);
        noise::Rng rng(noise::hash3i(s.col, s.row, (int)seed, 0xB01Du) | 1u);
        Kit k(info, rng);
        const float y0 = terrainHeight(s.c.x, s.c.y);
        k.frame(s.c, (int)(rng.next() & 3u), y0);
        SettleKit tk(k, info, rng);
        auto ground = [&](vec2 q) { return vec3(q.x, terrainHeight(q.x, q.y), q.y); };
        auto G = [&](float u, float v) { vec3 m = k.M(u, 0, v); return ground(vec2(m.x, m.z)); };                           // a point of the frame, on the ground
        auto stone = [&](float u, float v, vec3 radii, float lift, uint8_t mat) { vec3 g = G(u, v); addPrim(P_ROCK, vec3(g.x, g.y + lift, g.z) * VPM, radii * VPM, 0, 0, mat, 0, rng.next()); };
        auto lair = [&](vec2 q) {
            const float y = terrainHeight(q.x, q.y);
            if (y < kWaterY + 0.35f || q.x < 4 || q.y < 4 || q.x > P.sizeX - 4 || q.y > P.sizeZ - 4) return;
            info.encounters.push_back({ vec3(q.x, y + 0.3f, q.y), 0, ES_LAND, (uint8_t)ES_LAIR });
        };
        auto bones = [&](float u, float v, float spread, int n) {
            for (int i = 0; i < n; ++i) {
                vec3 g = G(u + rng.range(-spread, spread), v + rng.range(-spread, spread));
                const float an = rng.range(0.f, 6.28f), L = rng.range(0.35f, 0.7f);
                if (i % 3 == 0) addPrim(P_SKULL, g * VPM + vec3(0, 5, 0), vec3(0), rng.range(4.0f, 5.0f), 0, Mat::Bone, 0, rng.next());
                else addPrim(P_BONE, g * VPM + vec3(0, 2, 0), g * VPM + vec3(std::cos(an), 0, std::sin(an)) * (L * VPM) + vec3(0, 2, 0), rng.range(0.8f, 1.3f), 0, Mat::Bone, 0, rng.next());
            }
        };
        auto fire = [&](float u, float v) { vec3 g = G(u, v); addPrim(P_CAMPFIRE, g * VPM, vec3(0), 0, 0, 0, 0, rng.next()); info.lights.push_back({ g + vec3(0, 0.5f, 0), vec3(3.0f, 1.5f, 0.45f) }); };
        // a dolmen: two or three uprights under a capstone
        auto dolmen = [&](float u, float v, float turn, float size) {
            const vec2 d(std::cos(turn), std::sin(turn)), n(-d.y, d.x);
            for (int sg = -1; sg <= 1; sg += 2) stone(u + d.x * sg * 0.95f * size, v + d.y * sg * 0.95f * size, vec3(0.34f + 0.3f * std::fabs(n.x), 0.95f, 0.34f + 0.3f * std::fabs(n.y)) * size, 0.7f * size, Mat::StandingStone);
            stone(u - n.x * 0.6f * size, v - n.y * 0.6f * size, vec3(0.42f, 0.9f, 0.42f) * size, 0.65f * size, Mat::StandingStoneDark);
            stone(u, v, vec3(1.0f + 0.7f * std::fabs(d.x), 0.3f, 1.0f + 0.7f * std::fabs(d.y)) * size, 1.72f * size, Mat::StandingStone);
        };

        float around = s.radius + 3.f;                             // how far out those who hold the place stand
        vec2 centre = s.c;
        if (s.tower >= 0 || s.settlement >= 0) { centre = vec2(out.pos.x, out.pos.z); around = 9.f; }
        if (s.settlement == -2) { info.pois.push_back(out); continue; }
        if (s.tower < 0 && s.settlement < 0) switch (s.location) {
        case PL_LANDMARK: {
            const Biome b = biomeAt(s.c.x, s.c.y);
            if ((b == B_FOREST || b == B_DEEP || (rng.next() & 3u) == 0) && !ruined) makeGiant(rng, s.c.x, s.c.y, terrainHeight(s.c.x, s.c.y), (rng.next() & 3u) == 0);     // a tree older than the land's names
            else {                                                 // needles of rock, one of them carrying a balanced stone
                stone(0, 0, vec3(1.5f, 5.2f, 1.3f), 3.4f, Mat::Stone);
                stone(2.4f, 0.9f, vec3(1.1f, 3.6f, 1.2f), 2.3f, Mat::StoneDark);
                stone(-1.9f, 1.8f, vec3(1.0f, 2.6f, 0.9f), 1.6f, Mat::Stone);
                stone(0.2f, -0.1f, vec3(2.1f, 0.8f, 1.7f), 8.9f, Mat::StoneLight);
                stone(-2.6f, -1.6f, vec3(1.3f, 0.7f, 1.0f), 0.3f, Mat::StoneDark);
            }
            break;
        }
        case PL_TEMPLE: {
            SettleKit::Lot L{ vec2(0), 0 };
            tk.chapel(L, 4.6f, 3.0f, 4.8f, !ruined, ruined, !ruined);
            if (!ruined) { tk.postSign(vec2(6.6f, 2.4f), vec2(0, -1), vec2(1, 0), 1); k.sconce(4.75f, 2.3f, 1.4f, 0.8f); }
            for (int i = 0; i < 4; ++i) { vec3 g = G(-1.5f + i * 1.6f, 5.6f + rng.range(-0.3f, 0.3f)); addPrim(P_GRAVE, g * VPM, vec3(0), rng.range(6.5f, 9.5f), rng.range(20.f, 32.f), 0, 0, rng.next() & ~1u); }
            out.cache = k.M(-3.4f, 0.1f, 1.3f);
            break;
        }
        case PL_BARROWS: {
            for (int i = 0; i < 3; ++i) {                          // a door of stone in the flank of each mound, looking outward
                const float a = s.yaw + i * 2.0944f, R = i == 0 ? 5.6f : 4.6f;
                const vec2 m = s.c + vec2(std::cos(a), std::sin(a)) * 6.2f, o(std::cos(a), std::sin(a)), n(-o.y, o.x);
                const vec2 f = m + o * (R * 0.72f);
                for (int sg = -1; sg <= 1; sg += 2) { vec3 g = ground(f + n * (0.75f * sg)); addPrim(P_ROCK, (g + vec3(0, 0.6f, 0)) * VPM, vec3(0.32f, 1.0f, 0.32f) * VPM, 0, 0, Mat::StandingStone, 0, rng.next()); }
                { vec3 g = ground(f); addPrim(P_ROCK, (g + vec3(0, 1.55f, 0)) * VPM, vec3(0.5f + 0.75f * std::fabs(n.x), 0.26f, 0.5f + 0.75f * std::fabs(n.y)) * VPM, 0, 0, Mat::StandingStoneDark, 0, rng.next());
                  addPrim(P_ROCK, (g + vec3(-o.x * 0.25f, 0.7f, -o.y * 0.25f)) * VPM, vec3(0.3f + 0.45f * std::fabs(n.x), 0.75f, 0.3f + 0.45f * std::fabs(n.y)) * VPM, 0, 0, Mat::Basalt, 0, rng.next()); }
            }
            { vec3 g = ground(s.c); addPrim(P_ROCK, (g + vec3(0, 0.5f, 0)) * VPM, vec3(0.4f, 1.1f, 0.3f) * VPM, 0, 0, Mat::StandingStone, 0, rng.next()); }      // a marker stone between them
            bones(0, 0, 2.5f, 5);
            out.cache = ground(s.c + vec2(std::cos(s.yaw), std::sin(s.yaw)) * 6.2f) + vec3(0, 0.2f, 0);
            break;
        }
        case PL_RAVINE: {
            const vec2 d(std::cos(s.yaw), std::sin(s.yaw)), n(-d.y, d.x);
            for (int i = 0; i < 9; ++i) {                          // fallen rock along its floor and on its lips
                const float t = rng.range(-13.f, 13.f), o = (i % 3 == 0) ? rng.range(-0.8f, 0.8f) : (i & 1 ? 1.f : -1.f) * rng.range(4.2f, 5.6f);
                vec3 g = ground(s.c + d * t + n * o);
                const float r = rng.range(0.35f, 0.9f);
                addPrim(P_ROCK, (g + vec3(0, r * 0.3f, 0)) * VPM, vec3(r * rng.range(0.9f, 1.4f), r * rng.range(0.6f, 0.9f), r * rng.range(0.8f, 1.3f)) * VPM, 0, 0, (i & 1) ? Mat::Stone : Mat::StoneDark, 0, rng.next());
            }
            { vec3 g = ground(s.c); for (int i = 0; i < 4; ++i) addPrim(P_BONE, (g + vec3(rng.range(-0.8f, 0.8f), 0.08f, rng.range(-0.8f, 0.8f))) * VPM, (g + vec3(rng.range(-1.2f, 1.2f), 0.08f, rng.range(-1.2f, 1.2f))) * VPM, 1.0f, 0, Mat::Bone, 0, rng.next()); }
            out.cache = ground(s.c + d * 9.f) + vec3(0, 0.2f, 0);
            centre = s.c; around = 3.f;                            // whoever holds it waits on its floor
            break;
        }
        case PL_NEST: {
            for (int i = 0; i < 9; ++i) {                          // a ring of torn branches
                const float a = i * 0.698f + rng.range(-0.1f, 0.1f), R = 3.3f + rng.range(-0.3f, 0.3f);
                vec3 g0 = G(std::cos(a) * R, std::sin(a) * R), g1 = G(std::cos(a + 0.6f) * (R + 0.3f), std::sin(a + 0.6f) * (R + 0.3f));
                addPrim(P_LOG, g0 * VPM + vec3(0, 6, 0), g1 * VPM + vec3(0, 9, 0), rng.range(5.f, 7.5f), rng.range(4.f, 6.f), (i & 1) ? Mat::Bark : Mat::BarkDark, 0, rng.next());
            }
            bones(0, 0, 2.4f, 14);
            { vec3 g = G(0, 0); addPrim(P_ROCK, (g + vec3(0, -0.1f, 0)) * VPM, vec3(2.2f, 0.25f, 2.0f) * VPM, 0, 0, Mat::Hay, 0, rng.next()); }
            lair(s.c + vec2(1.2f, 0.6f)); lair(s.c + vec2(-6.f, 5.f));
            out.cache = G(-1.0f, 0.4f) + vec3(0, 0.3f, 0);
            break;
        }
        case PL_HERMIT: {
            SettleKit::Lot L{ vec2(0), 0 };
            if (!ruined) {
                tk.lhouse(L, 2.5f, 2.3f, 2.2f, 1 | 4, 4 | 64);
                fire(5.0f, 1.6f);
                k.spot(4.4f, 0, -1.2f, 1, ES_TOWN, 0);             // the hermit, at the door
            } else {
                tk.lbox(L, BS_MASON, 0, -2.5f, -0.6f, -2.3f, 2.5f, 1.1f, 2.3f);
                tk.lair(L, -2.2f, 0, -2.0f, 2.2f, 1.3f, 2.0f); tk.lair(L, 2.1f, 0, -0.6f, 2.6f, 1.3f, 0.6f);
                for (int i = 0; i < 7; ++i) tk.rubble(L, rng.range(-2.0f, 3.4f), rng.range(-2.0f, 2.0f), rng.range(0.2f, 0.45f), Mat::CastleStoneDark);
            }
            { vec3 a = G(-3.6f, -3.4f), b = G(3.6f, -3.4f), c = G(-3.6f, 3.4f); addPrim(P_FENCE, a * VPM, b * VPM, 0, 0, 0, 0, rng.next()); addPrim(P_FENCE, a * VPM, c * VPM, 0, 0, 0, 0, rng.next()); }
            k.cyl(CS_STUMP, 0, 4.6f, -0.2f, 3.0f, 0.4f, 0.7f);
            out.cache = k.M(-1.6f, 0.1f, 1.2f);
            break;
        }
        case PL_CAVES: {
            for (int i = 0; i < 7; ++i) {                          // a horseshoe of limestone, open to one side, teeth of stone inside it
                const float a = 0.7f + i * 0.78f, R = 4.2f;
                stone(std::cos(a) * R, std::sin(a) * R, vec3(rng.range(1.5f, 2.1f), rng.range(2.4f, 4.4f), rng.range(1.5f, 2.1f)), 1.2f, (i & 1) ? Mat::Limestone : Mat::CaveRock);
            }
            stone(-0.6f, 0, vec3(4.6f, 0.9f, 4.2f), 5.0f, Mat::CaveRockDark);                                   // the roof over the back of it
            for (int i = 0; i < 7; ++i) {
                vec3 g = G(rng.range(-2.4f, 1.6f), rng.range(-2.2f, 2.2f));
                const float len = rng.range(0.5f, 1.5f);
                addPrim(P_SPIKE, g * VPM - vec3(0, 3, 0), g * VPM + vec3(0, len * VPM, 0), rng.range(4.f, 7.f), 0.6f, Mat::Limestone, 0, rng.next());
            }
            for (int i = 0; i < 4; ++i) {
                vec3 g = G(rng.range(-2.6f, 0.4f), rng.range(-2.0f, 2.0f));
                const vec3 d = normalize(vec3(rng.range(-0.4f, 0.4f), 1.f, rng.range(-0.4f, 0.4f)));
                addPrim(P_CRYSTAL, g * VPM - d * 3.f, g * VPM + d * (rng.range(0.5f, 1.1f) * VPM), rng.range(3.f, 5.5f), 0, (i & 1) ? Mat::CrystalBlue : Mat::CrystalPurple, 0, rng.next());
            }
            { vec3 g = G(-1.2f, 0); info.lights.push_back({ g + vec3(0, 1.1f, 0), vec3(0.35f, 0.6f, 1.5f) }); }
            out.cache = G(-2.4f, 0.4f) + vec3(0, 0.2f, 0);
            break;
        }
        case PL_DOLMENS: {
            dolmen(0, 0, s.yaw, 1.25f);
            dolmen(4.4f, 2.6f, s.yaw + 1.1f, 0.9f);
            if (!ruined) dolmen(-3.8f, 3.4f, s.yaw + 2.3f, 1.0f);
            else { stone(-3.8f, 3.4f, vec3(1.6f, 0.35f, 1.1f), 0.2f, Mat::StandingStone); stone(-4.6f, 2.2f, vec3(0.5f, 0.4f, 1.0f), 0.2f, Mat::StandingStoneDark); }
            stone(1.6f, -3.6f, vec3(0.45f, 1.3f, 0.35f), 0.9f, Mat::StandingStone);
            out.cache = G(0, 0) + vec3(0, 0.2f, 0);
            break;
        }
        case PL_CAMP: {
            fire(0, 0);
            for (int i = 0; i < 4; ++i) {                          // tents of hide round the fire
                const float a = 0.5f + i * 1.45f, R = 4.6f;
                const float u = std::cos(a) * R, v = std::sin(a) * R;
                if (ruined && (i & 1)) { stone(u, v, vec3(1.2f, 0.12f, 1.0f), 0.05f, Mat::Charcoal); continue; }
                tk.roof(u, 0, v, 1.75f, 2.7f, 1, (i & 1) ? Mat::Leather : Mat::LeatherDark);
                addPrim(P_BEAM, k.W(u, 0, v), k.W(u, 3.1f, v), 1.2f, 1.2f, Mat::BowWood, 0, rng.next());
            }
            for (int i = 0; i < 10; ++i) {                         // a ring of stakes, open on one side
                const float a0 = 1.0f + i * 0.53f, a1 = a0 + 0.53f, R = 8.2f;
                vec3 p0 = G(std::cos(a0) * R, std::sin(a0) * R), p1 = G(std::cos(a1) * R, std::sin(a1) * R);
                addPrim(P_FENCE, p0 * VPM, p1 * VPM, 0, 0, 0, 0, rng.next());
            }
            { vec3 g = G(2.0f, -1.6f); addPrim(P_BEAM, g * VPM, (g + vec3(0, 2.6f, 0)) * VPM, 1.4f, 1.4f, Mat::BowWood, 0, rng.next()); addPrim(P_SKULL, (g + vec3(0, 2.7f, 0)) * VPM, vec3(0), 5.0f, 0, Mat::Bone, 0, rng.next()); }
            bones(-2.0f, 2.0f, 1.5f, 5);
            if (!ruined) { lair(s.c + vec2(2.2f, 2.0f)); lair(s.c + vec2(-2.6f, -1.8f)); }
            out.cache = G(-1.2f, -1.4f) + vec3(0, 0.2f, 0);
            centre = s.c; around = 5.f;
            break;
        }
        case PL_SHRINE: {
            k.box(BS_MASON, 0, -1.4f, -0.8f, -1.4f, 1.4f, 0.4f, 1.4f);
            k.box(BS_MASON, 0, -0.9f, 0.4f, -0.9f, 0.9f, 0.7f, 0.9f);
            if (!ruined) {
                k.cyl(CS_MASON, 0, 0, 0.7f, 0, 0.32f, 1.7f);
                k.box(BS_PLAIN, Mat::CastleStoneLight, -0.5f, 2.4f, -0.5f, 0.5f, 2.6f, 0.5f);
                k.box(BS_PLAIN, Mat::HolyGlow, -0.14f, 2.6f, -0.14f, 0.14f, 2.95f, 0.14f);
                k.light(0, 3.3f, 0, vec3(1.9f, 1.7f, 1.1f));
            } else { stone(1.9f, 0.6f, vec3(0.35f, 0.32f, 1.0f), 0.25f, Mat::CastleStone); stone(-0.2f, -1.9f, vec3(0.6f, 0.3f, 0.5f), 0.2f, Mat::CastleStoneDark); }
            for (int sg = -1; sg <= 1; sg += 2) stone(sg * 2.6f, -2.2f, vec3(0.4f, 1.2f, 0.3f), 0.8f, Mat::StandingStone);
            out.cache = k.M(0, 0.1f, 1.9f);
            break;
        }
        default: break;
        }

        // ---- what has become of it ----
        if (dev != 255) {
            const int n = developmentDwellers(dev);
            for (int i = 0; i < n; ++i) {                          // those who hold it, besiege it or guard it
                const float a = s.yaw + 1.3f + i * 2.2f;
                lair(centre + vec2(std::cos(a), std::sin(a)) * (around + (dev == PD_SIEGE || dev == PD_INVADER ? 5.f : 0.f)));
            }
            if (dev == PD_ORACLE) { vec2 q = centre + vec2(std::cos(s.yaw), std::sin(s.yaw)) * (around - 1.f); float y = terrainHeight(q.x, q.y); if (y > kWaterY + 0.3f) info.encounters.push_back({ vec3(q.x, y + 0.05f, q.y), 1, ES_TOWN, 0 }); }
            if (dev == PD_DOOR) {                                  // a door to another plane: two stones and a lintel, and a light between them that is not daylight
                const vec2 q = centre + vec2(std::cos(s.yaw + 2.6f), std::sin(s.yaw + 2.6f)) * (around + 1.f), n2(-std::sin(s.yaw + 2.6f), std::cos(s.yaw + 2.6f));
                for (int sg = -1; sg <= 1; sg += 2) { vec3 g = ground(q + n2 * (0.95f * sg)); addPrim(P_ROCK, (g + vec3(0, 1.1f, 0)) * VPM, vec3(0.34f, 1.5f, 0.34f) * VPM, 0, 0, Mat::Basalt, 0, rng.next()); }
                vec3 g = ground(q);
                addPrim(P_ROCK, (g + vec3(0, 2.75f, 0)) * VPM, vec3(0.45f + 1.0f * std::fabs(n2.x), 0.28f, 0.45f + 1.0f * std::fabs(n2.y)) * VPM, 0, 0, Mat::BasaltDark, 0, rng.next());
                addPrim(P_BOXM, round((g + vec3(-0.08f - 0.5f * std::fabs(n2.x), 0.3f, -0.08f - 0.5f * std::fabs(n2.y))) * VPM), round((g + vec3(0.08f + 0.5f * std::fabs(n2.x), 2.3f, 0.08f + 0.5f * std::fabs(n2.y))) * VPM), 0, 0, Mat::ArcaneGlow, BS_PLAIN, rng.next());
                info.lights.push_back({ g + vec3(0, 1.5f, 0), vec3(1.0f, 0.4f, 2.4f) });
            }
            if (dev == PD_DISASTER && s.tower < 0 && s.settlement < 0) {       // what the cataclysm left: scorched ground or fallen rock about the place
                const int cat = s.roll.cataclysm;
                for (int i = 0; i < 8; ++i) {
                    vec3 g = ground(centre + vec2(rng.range(-1.f, 1.f), rng.range(-1.f, 1.f)) * (s.radius + 2.f));
                    const float r = rng.range(0.3f, 0.8f);
                    addPrim(P_ROCK, (g + vec3(0, r * 0.2f, 0)) * VPM, vec3(r * 1.3f, r * (cat <= 2 || cat == 6 ? 0.25f : 0.7f), r * 1.1f) * VPM, 0, 0, cat <= 2 ? Mat::Basalt : (cat == 6 || cat == 8 ? Mat::Charcoal : Mat::StoneDark), 0, rng.next());
                }
            }
        }
        info.pois.push_back(out);
    }
}
