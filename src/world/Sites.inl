// Included in WorldGen.cpp. The dungeon under the abbey, the caves under their hill and the towers, built from
// the sites the dice gave (world/SitePlan.h): rooms and arched passages of dungeon stone with flights of steps
// between the levels, each room dressed for what its die showed; the records the game reads (WorldInfo::sites,
// rooms and their encounter spots); and the routes of the automated player and the benchmark through them.

using worldgen::SiteLayout; using worldgen::SiteRoom; using worldgen::SiteLink; using worldgen::SiteSpec;
using worldgen::RT_EMPTY; using worldgen::RT_TRAP; using worldgen::RT_MINOR; using worldgen::RT_SOLO; using worldgen::RT_NPC;
using worldgen::RT_MOB; using worldgen::RT_MAJOR; using worldgen::RT_TREASURE; using worldgen::RT_BOSS;

// A site as it was built: its layout, where its sheet lies in the world, and which RoomInfo each room became.
struct BuiltSite {
    SiteLayout L;
    int site = -1;                 // index into WorldInfo::sites
    std::vector<int> room;         // RoomInfo index of each layout room
    vec2 origin{0}; int dir = 0;   // the sheet's frame (Kit::frame)
    float yw = 0;                  // added to y1 for positions in the world (a tower's kit stands on the tower's foot)
    float y1 = 0;                  // floor of the first level dug into the ground, meters
    int first = 0;                 // tower floors come before this room
    bool cave = false;
    int inst = 0;                  // which cave system, abbey or tower of the plan
    bool grid = false;             // built from a map on squared paper: buildSiteRooms only dresses and records its rooms
    std::vector<vec3> route;       // grid: the walk from the hall to the boss, in the world
};
std::vector<BuiltSite> gBuilt;
int gAbbeyBuilt = -1, gCaveBuilt = -1;     // the first abbey's dungeon; the cave system in use (useCave)
std::vector<int> gAbbeyBuilts;             // the dungeon of every abbey

int detailOf(const SiteRoom& r, int column) { return worldgen::detailIndex(r.type, column, column ? r.b : r.a); }

int addSite(WorldInfo& info, const SiteLayout& L, int kind, vec3 pos) {
    SiteInfo s{};
    snprintf(s.name, sizeof(s.name), "%s", L.name.c_str());
    s.pos = pos; s.kind = (uint8_t)kind; s.size = (uint8_t)L.size; s.type = (uint8_t)L.type; s.danger = (uint8_t)L.danger;
    s.firstRoom = (uint16_t)info.rooms.size(); s.rooms = (uint16_t)L.rooms.size();
    s.boss = (int16_t)(info.rooms.size() + (size_t)L.boss); s.levels = (int16_t)L.levels;
    info.sites.push_back(s);
    return (int)info.sites.size() - 1;
}
// pos: the middle of the floor (meters); half along world x and z. Adds the room's encounter spots.
int addRoom(WorldInfo& info, int site, const SiteRoom& r, vec3 pos, vec2 half, float height, int tier, int spotSite, int flags) {
    RoomInfo ri{};
    ri.pos = pos; ri.half = half; ri.height = height; ri.feature = pos; ri.featureHalf = vec2(0); ri.chest = pos;
    ri.tier = (int16_t)tier; ri.site = (uint8_t)site; ri.type = (uint8_t)r.type; ri.a = (uint8_t)r.a; ri.b = (uint8_t)r.b; ri.roll = (uint8_t)r.roll;
    ri.flags = (uint8_t)(flags | (r.objective ? RF_OBJECTIVE : 0));
    const uint8_t sf = (uint8_t)(ES_ROOM | (height >= 3.4f ? ES_HIGH : 0) | (half.x * half.y >= 20.f ? ES_LARGE : 0));
    ri.spot = (int32_t)info.encounters.size();
    info.encounters.push_back({ pos + vec3(0, 0.05f, 0), (int16_t)tier, (uint8_t)spotSite, sf });
    ri.spot2 = -1;
    ri.megaLevel = (int16_t)r.megaLevel; ri.megaKey = (int16_t)r.key;
    if (r.key > 0) for (int j = 1; j < kMegaSpots; ++j) info.encounters.push_back({ pos + vec3(0, 0.05f, 0), (int16_t)tier, (uint8_t)spotSite, sf });      // one for each kind of creature its key may name
    else if (r.type == RT_BOSS) {
        ri.spot2 = (int32_t)info.encounters.size();
        const bool wideX = half.x >= half.y;
        info.encounters.push_back({ pos + vec3(wideX ? half.x * 0.45f : 0.f, 0.05f, wideX ? 0.f : half.y * 0.45f), (int16_t)tier, (uint8_t)spotSite, sf });
    }
    info.rooms.push_back(ri);
    return (int)info.rooms.size() - 1;
}

// ---------------------------------------------------------------------------
// Rooms and passages of dungeon stone
// ---------------------------------------------------------------------------
// What is worked out for a room before anything is built: which wall is its back wall, where its doors are,
// and the pit or pool in its floor.
struct RoomPlan {
    vec2 F{1, 0}, S{0, 1};         // toward the back wall, and sideways (sheet axes)
    float hf = 3, hs = 3;          // half size along F and S
    std::vector<vec2> doors;       // where passages leave, relative to the centre (sheet axes)
    std::vector<std::pair<vec2, vec2>> lanes;   // the ways from the doors to the middle of the room, to be kept clear
    bool pit = false, water = false;
    float pitDepth = 0, pa0 = 0, pa1 = 0, pb = 0;      // the pit: from pa0 to pa1 along F, pb to either side along S
};
// Where a passage's line leaves the room.
vec2 doorOf(const SiteRoom& r, const std::vector<vec2>& line, bool fromStart) {
    const int n = (int)line.size();
    for (int i = 0; i + 1 < n; ++i) {
        vec2 p = fromStart ? line[(size_t)i] : line[(size_t)(n - 1 - i)], q = fromStart ? line[(size_t)(i + 1)] : line[(size_t)(n - 2 - i)];
        vec2 d = q - p; float len = length(d);
        if (len < 1e-3f) continue;
        d /= len;
        // the far end of this stretch outside the room: it leaves somewhere on the way
        vec2 o = abs(q - r.c) - r.half;
        if (std::max(o.x, o.y) <= 0.f) continue;
        float t = 0;
        for (int ax = 0; ax < 2; ++ax) if (std::fabs(d[ax]) > 0.5f) t = (d[ax] > 0 ? r.c[ax] + r.half[ax] - p[ax] : p[ax] - (r.c[ax] - r.half[ax]));
        return p + d * clamp(t, 0.f, len) - r.c;
    }
    return vec2(0);
}
float segDist2(vec2 p, vec2 a, vec2 b) {
    vec2 ab = b - a; float t = clamp(dot(p - a, ab) / std::max(dot(ab, ab), 1e-6f), 0.f, 1.f);
    return length(p - (a + ab * t));
}

RoomPlan planRoom(const SiteLayout& L, int idx) {
    const SiteRoom& r = L.rooms[(size_t)idx];
    RoomPlan rp;
    for (const SiteLink& l : L.links) {
        if (l.line.size() < 2 || (l.a != idx && l.b != idx)) continue;
        if (L.rooms[(size_t)l.a].floor || L.rooms[(size_t)l.b].floor) continue;        // the stair from a tower comes down inside the room
        vec2 door = doorOf(r, l.line, l.a == idx);
        rp.doors.push_back(door);
        // the line from the door to the middle of the room, by way of a turn inside the room if it has one
        const int m = (int)l.line.size();
        vec2 prev = vec2(0);
        for (int j = 1; j < m; ++j) {
            vec2 q = (l.a == idx ? l.line[(size_t)j] : l.line[(size_t)(m - 1 - j)]) - r.c;
            vec2 o = abs(q) - r.half;
            if (std::max(o.x, o.y) > 0.f) { rp.lanes.push_back({ prev, door }); break; }
            rp.lanes.push_back({ prev, q }); prev = q;
        }
    }
    // the back wall: a side without a door, by preference the one facing the first door
    static const vec2 sides[4] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    int best = 0; float bestScore = -1e9f;
    for (int s = 0; s < 4; ++s) {
        float score = 0;
        for (size_t d = 0; d < rp.doors.size(); ++d) {
            vec2 n = rp.doors[d] / std::max(length(rp.doors[d]), 1e-3f);
            float along = dot(n, sides[s]);
            if (along > 0.7f) score -= 100.f;                    // a door in this wall
            if (d == 0) score -= along * 10.f;                   // opposite the first door is best
        }
        score += (sides[s].x != 0 ? r.half.x : r.half.y) * 0.5f; // the long way of the room
        if (score > bestScore) { bestScore = score; best = s; }
    }
    rp.F = sides[best]; rp.S = vec2(-rp.F.y, rp.F.x);
    rp.hf = rp.F.x != 0 ? r.half.x : r.half.y; rp.hs = rp.F.x != 0 ? r.half.y : r.half.x;
    // a pit (a fall) or a pool (drowning) against the back wall, if no door opens there
    const int d = detailOf(r, 0);
    const bool fallShort = r.type == RT_MINOR && d == 0, fallLong = r.type == RT_MAJOR && d == 0, pool = r.type == RT_MAJOR && d == 4;
    if ((fallShort || fallLong || pool) && bestScore > -50.f) {
        rp.pit = true; rp.water = pool;
        rp.pitDepth = fallLong ? 2.8f : (pool ? 1.4f : 1.6f);
        rp.pa1 = rp.hf - 0.6f; rp.pa0 = std::max(1.3f, rp.pa1 - 2.6f);
        rp.pb = std::min(rp.hs - 0.8f, 3.f);
        // no pit where a way through the room passes
        for (const auto& l : rp.lanes) for (int j = 0; j <= 8; ++j) {
            vec2 q = mix(l.first, l.second, j / 8.f);
            float a = dot(q, rp.F), b = dot(q, rp.S);
            if (a > rp.pa0 - 1.1f && std::fabs(b) < rp.pb + 1.1f) rp.pit = false;
        }
    }
    return rp;
}

// Furniture and litter of one room, placed in the room's own terms: a toward the back wall, b sideways.
struct Dress {
    Kit& k; const SiteRoom& r; const RoomPlan& rp; float y;
    vec2 P(float a, float b) const { return r.c + rp.F * a + rp.S * b; }
    // true if the spot is in a doorway's way, in the pit, or outside the room
    bool taken(float a, float b, float rad) const {
        if (std::fabs(a) > rp.hf - rad - 0.1f || std::fabs(b) > rp.hs - rad - 0.1f) return true;
        vec2 q = rp.F * a + rp.S * b;
        for (const auto& l : rp.lanes) if (segDist2(q, l.first, l.second) < 1.25f + rad) return true;
        if (rp.pit && a > rp.pa0 - rad - 0.2f && a < rp.pa1 + rad + 0.2f && std::fabs(b) < rp.pb + rad + 0.2f) return true;
        return false;
    }
    void box(int style, uint8_t mat, float a0, float y0, float b0, float a1, float y1, float b1) {
        vec2 p = P(a0, b0), q = P(a1, b1);
        k.box(style, mat, p.x, y + y0, p.y, q.x, y + y1, q.y);
    }
    void air(float a0, float y0, float b0, float a1, float y1, float b1) { vec2 p = P(a0, b0), q = P(a1, b1); k.air(p.x, y + y0, p.y, q.x, y + y1, q.y); }
    vec3 W(float a, float yy, float b) const { vec2 p = P(a, b); return k.W(p.x, y + yy, p.y); }
    vec3 M(float a, float yy, float b) const { vec2 p = P(a, b); return k.M(p.x, y + yy, p.y); }
    void light(float a, float yy, float b, vec3 col) { k.info.lights.push_back({ M(a, yy, b), col }); }
    void pillar(float a, float b, float h, float R = 0.34f) { vec2 p = P(a, b); k.cyl(CS_DPILLAR, 0, p.x, y, p.y, R, h); }
    void sconce(float a, float yy, float b, float s = 1.f) { vec2 p = P(a, b); k.sconce(p.x, y + yy, p.y, s); }
    void barrel(float a, float b) { vec2 p = P(a, b); k.barrel(p.x, y, p.y); }
    void crate(float a, float b, float s, float yy = 0) { vec2 p = P(a, b); k.crate(p.x, y + yy, p.y, s); }
    void coffin(float a, float b, bool alongF, uint8_t cross = 0) { float la = alongF ? 1.1f : 0.45f, lb = alongF ? 0.45f : 1.1f; box(BS_COFFIN, cross, a - la, 0, b - lb, a + la, 0.8f, b + lb); }
    void rubble(float a, float b, float rad, uint8_t mat, float yy = 0) {
        addPrim(P_ROCK, W(a, yy + rad * 0.35f, b), vec3(rad * k.rng.range(0.9f, 1.4f), rad * k.rng.range(0.5f, 0.8f), rad * k.rng.range(0.8f, 1.3f)) * VPM, 0, 0, mat, 0, k.rng.next());
    }
    void skull(float a, float b, float yy = 0) { addPrim(P_SKULL, W(a, yy + 0.09f, b), vec3(0), k.rng.range(4.f, 5.f), 0, Mat::Bone, 0, k.rng.next()); }
    void bone(float a, float b, float yy = 0) {
        float an = k.rng.f() * 6.28f, L = k.rng.range(0.25f, 0.5f);
        vec3 p = W(a, yy + 0.03f, b);
        addPrim(P_BONE, p, p + vec3(std::cos(an), 0, std::sin(an)) * (L * VPM), k.rng.range(0.8f, 1.3f), 0, Mat::Bone, 0, k.rng.next());
    }
    void web(float a, float yy, float b, vec2 into) {
        vec3 n = normalize(vec3(k.U.x * into.x + k.V.x * into.y, 0.4f, k.U.y * into.x + k.V.y * into.y));
        Prim p{ P_WEB, W(a, yy, b), n, k.rng.range(14.f, 24.f), 0, Mat::Cobweb, 0, k.rng.next() }; finishPrim(p); gPrims.push_back(p);
    }
    void fire(float a, float b, float yy = 0) {
        addPrim(P_CAMPFIRE, W(a, yy, b), vec3(0), 0, 0, 0, 0, k.rng.next());
        light(a, yy + 0.5f, b, vec3(3.0f, 1.5f, 0.45f));
    }
    void rune(float a0, float b0, float a1, float b1, uint8_t mat = Mat::RuneGlow) { box(BS_PLAIN, mat, a0, -0.05f, b0, a1, 0, b1); }
    void ring(float a, float b, float rad, uint8_t mat) {
        int n = std::max(10, (int)(rad * 8.f));
        for (int i = 0; i < n; ++i) { float an = i * 6.2832f / n; float ra = a + std::cos(an) * rad, rb = b + std::sin(an) * rad; rune(ra - 0.12f, rb - 0.12f, ra + 0.12f, rb + 0.12f, mat); }
    }
    // a chest with its lid thrown back and a heap of coin; returns where it stands
    vec3 chest(float a, float b, bool hoard) {
        box(BS_CRATE, 0, a - 0.4f, 0, b - 0.3f, a + 0.4f, 0.5f, b + 0.3f);
        box(BS_PLAIN, Mat::Brass, a - 0.42f, 0.2f, b - 0.1f, a + 0.42f, 0.28f, b + 0.1f);
        box(BS_PLAIN, Mat::Gold, a - 0.34f, 0.5f, b - 0.24f, a + 0.34f, 0.56f, b + 0.24f);
        box(BS_PLAIN, Mat::Gem, a - 0.08f, 0.56f, b - 0.08f, a + 0.08f, 0.62f, b + 0.08f);
        if (hoard) {
            addPrim(P_ROCK, W(a - 0.3f, 0.12f, b + 1.1f), vec3(0.9f, 0.3f, 0.7f) * VPM, 0, 0, Mat::Gold, 0, k.rng.next());
            addPrim(P_ROCK, W(a - 0.5f, 0.08f, b - 1.0f), vec3(0.5f, 0.2f, 0.5f) * VPM, 0, 0, Mat::Gold, 0, k.rng.next());
        }
        light(a - 0.6f, 1.1f, b, vec3(1.5f, 1.1f, 0.35f) * (hoard ? 1.f : 0.6f));
        return M(a, 0, b);
    }
    // somewhere against a wall that is neither in a doorway nor in the pit; false if the room has no such place
    bool wallSpot(float rad, float& a, float& b, int salt) const {
        const float cand[8][2] = { { rp.hf - rad - 0.3f, rp.hs - rad - 0.5f }, { rp.hf - rad - 0.3f, -(rp.hs - rad - 0.5f) }, { -(rp.hf - rad - 0.3f), rp.hs - rad - 0.5f },
                                   { -(rp.hf - rad - 0.3f), -(rp.hs - rad - 0.5f) }, { 0.4f, rp.hs - rad - 0.3f }, { 0.4f, -(rp.hs - rad - 0.3f) }, { rp.hf - rad - 0.3f, 0 }, { -(rp.hf - rad - 0.3f), 0 } };
        for (int i = 0; i < 8; ++i) { int c = (i + salt) % 8; if (!taken(cand[c][0], cand[c][1], rad)) { a = cand[c][0]; b = cand[c][1]; return true; } }
        return false;
    }
};

// Builds the rooms of a site that are dug into the ground (those from bs.first on) and the passages between them,
// in the frame the Kit is set to, and records them in the world's lists. tier0: the tier of the first level.
void buildSiteRooms(Kit& k, WorldInfo& info, BuiltSite& bs, int tier0, int spotSite, uint32_t seed) {
    const SiteLayout& L = bs.L;
    const float T = 0.4f, CH = 2.6f, drop = 3.4f;
    const int n = (int)L.rooms.size();
    auto yOf = [&](const SiteRoom& r) { return bs.y1 + r.y; };
    std::vector<RoomPlan> plans((size_t)n);
    for (int i = bs.first; i < n; ++i) { plans[(size_t)i] = planRoom(L, i); if (bs.grid) plans[(size_t)i].pit = false; }
    // the stretches of passage: level ones, and flights of steps
    struct Run { vec2 a, b; float y, ylo, yhi; bool stair, alongU; vec2 d; };
    std::vector<Run> runs;
    for (const SiteLink& l : L.links) {
        if (l.a < bs.first || l.b < bs.first || l.line.size() < 2) continue;
        const float ya = yOf(L.rooms[(size_t)l.a]), yb = yOf(L.rooms[(size_t)l.b]);
        for (size_t s = 0; s + 1 < l.line.size(); ++s) {
            vec2 p = l.line[s], q = l.line[s + 1];
            float len = length(q - p);
            if (len < 1e-3f) continue;
            vec2 d = (q - p) / len;
            const bool alongU = std::fabs(d.x) > 0.5f;
            auto add = [&](vec2 from, vec2 to, float y, bool stair) {
                Run r; r.d = d; r.alongU = alongU; r.stair = stair; r.y = y; r.ylo = yb; r.yhi = ya;
                vec2 lo = min(from, to), hi = max(from, to);
                if (alongU) { lo.y -= 1.f; hi.y += 1.f; } else { lo.x -= 1.f; hi.x += 1.f; }
                r.a = lo; r.b = hi;
                runs.push_back(r);
            };
            if ((int)s != l.stairSeg) add(p - d, q + d, l.stairSeg >= 0 && (int)s > l.stairSeg ? yb : ya, false);
            else {
                add(p - d, p + d * l.stair0, ya, false);
                add(p + d * l.stair0, p + d * l.stair1, ya, true);
                add(p + d * l.stair1, q + d, yb, false);
            }
        }
    }
    if (!bs.grid) {
    // 1: the stone everything is cut from
    for (int i = bs.first; i < n; ++i) {
        const SiteRoom& r = L.rooms[(size_t)i]; const RoomPlan& rp = plans[(size_t)i]; const float y = yOf(r);
        k.box(BS_DUNGEON, 0, r.c.x - r.half.x - T, y - T, r.c.y - r.half.y - T, r.c.x + r.half.x + T, y + r.height + T, r.c.y + r.half.y + T);
        if (rp.pit) { Dress d{ k, r, rp, y }; d.box(BS_DUNGEON, 0, rp.pa0 - T, -rp.pitDepth - T, -rp.pb - T, rp.pa1 + T, -0.2f, rp.pb + T); }
    }
    for (const Run& r : runs) {
        if (r.stair) k.box(BS_DUNGEON, 0, r.a.x - T, r.ylo - T, r.a.y - T, r.b.x + T, r.yhi + CH + T, r.b.y + T);
        else k.box(BS_DUNGEON, 0, r.a.x - T, r.y - T, r.a.y - T, r.b.x + T, r.y + CH + T, r.b.y + T);
    }
    // 2: floors
    for (int i = bs.first; i < n; ++i) { const SiteRoom& r = L.rooms[(size_t)i]; const float y = yOf(r); k.box(BS_DFLOOR, 0, r.c.x - r.half.x, y - 0.2f, r.c.y - r.half.y, r.c.x + r.half.x, y, r.c.y + r.half.y); }
    for (const Run& r : runs) if (!r.stair) k.box(BS_DFLOOR, 0, r.a.x, r.y - 0.2f, r.a.y, r.b.x, r.y, r.b.y);
    // 3: the hollows
    for (int i = bs.first; i < n; ++i) { const SiteRoom& r = L.rooms[(size_t)i]; const float y = yOf(r); k.air(r.c.x - r.half.x, y, r.c.y - r.half.y, r.c.x + r.half.x, y + r.height, r.c.y + r.half.y); }
    for (const Run& r : runs) {
        if (r.stair) k.air(r.a.x, r.ylo, r.a.y, r.b.x, r.yhi + CH, r.b.y);
        else k.air(r.a.x, r.y, r.a.y, r.b.x, r.y + CH, r.b.y, r.alongU ? 1 : 2);
    }
    // 4: steps, pits and pools
    for (const Run& r : runs) if (r.stair) {
        int dir = r.alongU ? (r.d.x > 0 ? 1 : 0) : (r.d.y > 0 ? 3 : 2);        // the steps rise toward the upper room
        k.stairs(r.a.x, r.ylo, r.a.y, r.b.x, r.yhi, r.b.y, dir, 1);
        vec2 top = (r.a + r.b) * 0.5f - r.d * (drop * 0.75f - 0.6f), side = vec2(-r.d.y, r.d.x) * 0.94f;
        k.sconce(top.x + side.x, r.yhi + 1.5f, top.y + side.y, 0.6f);
    }
    for (int i = bs.first; i < n; ++i) {
        const SiteRoom& r = L.rooms[(size_t)i]; const RoomPlan& rp = plans[(size_t)i];
        if (!rp.pit) continue;
        Dress d{ k, r, rp, yOf(r) };
        d.air(rp.pa0, -rp.pitDepth, -rp.pb, rp.pa1, 0.02f, rp.pb);
        if (rp.water) d.box(BS_PLAIN, Mat::Water0, rp.pa0, -rp.pitDepth, -rp.pb, rp.pa1, -0.2f, rp.pb);
        // the way out: steps along the back of the pit, rising toward -b
        const float run = rp.pitDepth * 1.5f;
        vec2 p = d.P(rp.pa1 - 0.75f, -rp.pb), q = d.P(rp.pa1, -rp.pb + run), rise = -rp.S;
        k.stairs(p.x, d.y - rp.pitDepth, p.y, q.x, d.y, q.y, rise.x > 0.5f ? 0 : (rise.x < -0.5f ? 1 : (rise.y > 0.5f ? 2 : 3)), 1);
    }
    }
    // 5: what stands in the rooms, and the records the game reads
    const bool swapAxes = std::fabs(k.U.x) < 0.5f;
    const bool tomb = L.type == worldgen::ST_TOMB;
    for (int i = bs.first; i < n; ++i) {
        const SiteRoom& r = L.rooms[(size_t)i]; const RoomPlan& rp = plans[(size_t)i];
        const float y = yOf(r), hf = rp.hf, hs = rp.hs, H = r.height;
        Dress d{ k, r, rp, y };
        noise::Rng& rng = k.rng;
        const int tier = tier0 + r.level - 1;
        const int ri = addRoom(info, bs.site, r, k.M(r.c.x, y, r.c.y), swapAxes ? vec2(r.half.y, r.half.x) : r.half, H, tier, spotSite, i == bs.first && bs.first == 0 ? RF_ENTRANCE : 0);
        bs.room[(size_t)i] = ri;
        RoomInfo& out = info.rooms[(size_t)ri];
        if (r.key > 0) {                                  // a keyed area of a mega dungeon: its creatures stand where its key's floor is
            for (int j = 0; j < kMegaSpots; ++j) { const vec2 q = r.stands > 0 ? r.stand[j % r.stands] : r.c; info.encounters[(size_t)(out.spot + j)].pos = k.M(q.x, y + 0.05f, q.y); }
            const vec2 q = r.stands > 0 ? r.stand[r.stands - 1] : r.c;
            out.chest = out.feature = k.M(q.x, y, q.y);
        }
        if (r.rough) {                                    // not a clear rectangle: no furniture that needs one
            const vec2 q = r.stands > 0 ? r.stand[r.stands - 1] : r.c, m0 = r.stands > 0 ? r.stand[0] : r.c;
            if (r.type == RT_TRAP) { k.box(BS_PLAIN, Mat::DungeonFloorDark, m0.x - 0.6f, y, m0.y - 0.6f, m0.x + 0.6f, y + 0.025f, m0.y + 0.6f); out.feature = k.M(m0.x, y, m0.y); out.featureHalf = vec2(0.6f); }
            if (r.type == RT_TREASURE || r.type == RT_BOSS) {
                k.crate(q.x, y, q.y, 0.3f);
                k.box(BS_PLAIN, Mat::Gold, q.x - 0.24f, y + 0.6f, q.y - 0.24f, q.x + 0.24f, y + 0.66f, q.y + 0.24f);
                k.light(q.x, y + 1.2f, q.y, vec3(1.5f, 1.1f, 0.35f) * 0.5f);
                const vec2 from = r.stands > 1 ? r.stand[0] : q + vec2(0.9f, 0); const vec2 dq = from - q; const float dl = length(dq);
                const vec2 st = dl > 0.1f ? q + dq / dl * std::min(dl, 0.9f) : q;
                out.chest = k.M(st.x, y, st.y);
            }
            k.light(m0.x, y + 2.2f, m0.y, kTorchLight * 0.45f);
            continue;
        }
        int da = detailOf(r, 0); const int db = detailOf(r, 1);
        // a fall or a pool that found no place in this room becomes the next thing on its table
        if (!rp.pit && r.type == RT_MINOR && da == 0) { da = 2; out.a = 4; }
        if (!rp.pit && r.type == RT_MAJOR && (da == 0 || da == 4)) { da = 1; out.a = 3; }
        // every room: light on the back wall, cobwebs under the ceiling, a little fallen stone
        d.sconce(hf - 0.25f, 1.3f, hs * 0.5f); d.sconce(hf - 0.25f, 1.3f, -hs * 0.5f, 0.8f);
        if (hf >= 5.f) { d.sconce(-0.5f, 1.3f, hs - 0.25f, 0.8f); d.sconce(-0.5f, 1.3f, -hs + 0.25f, 0.8f); }
        d.web(hf - 0.4f, H - 0.4f, hs - 0.4f, vec2(-rp.F.x - rp.S.x, -rp.F.y - rp.S.y)); d.web(-hf + 0.4f, H - 0.4f, -hs + 0.4f, vec2(rp.F.x + rp.S.x, rp.F.y + rp.S.y));
        for (int j = 0; j < 5; ++j) { float a = rng.range(-hf + 0.5f, hf - 0.5f), b = rng.range(-hs + 0.5f, hs - 0.5f); if (!d.taken(a, b, 0.3f)) d.rubble(a, b, rng.range(0.07f, 0.18f), Mat::DungeonStone); }
        if (!bs.grid && hf >= 4.5f && hs >= 4.f && r.type != RT_BOSS) for (int j = 0; j < 4; ++j) { float a = (j & 1 ? 1.f : -1.f) * (hf - 1.5f), b = (j & 2 ? 1.f : -1.f) * (hs - 1.5f); if (!d.taken(a, b, 0.4f)) d.pillar(a, b, H); }
        if (tomb && (r.type == RT_EMPTY || r.type == RT_SOLO || r.type == RT_TRAP)) {
            for (int j = 0; j < 3; ++j) for (int sg = -1; sg <= 1; sg += 2) { float a = -hf * 0.5f + j * hf * 0.5f, b = sg * (hs - 0.9f); if (!d.taken(a, b, 0.9f)) d.coffin(a, b, true, j == 1 && sg > 0 ? (uint8_t)Mat::Gold : (uint8_t)0); }
        }
        float wa = 0, wb = 0;
        switch (r.type) {
        case RT_EMPTY: {
            for (int j = 0; j < 3; ++j) { float a = rng.range(-hf + 0.6f, hf - 0.6f), b = rng.range(-hs + 0.6f, hs - 0.6f); if (!d.taken(a, b, 0.3f)) { if (j) d.bone(a, b); else d.skull(a, b); } }
            if (d.wallSpot(0.45f, wa, wb, i)) { d.crate(wa, wb, 0.35f); if (!d.taken(wa - 0.9f, wb, 0.35f)) d.barrel(wa - 0.9f, wb); }
            break;
        }
        case RT_TRAP: {
            // the tell: a plate a finger's breadth proud of the floor where the ways through the room cross
            d.box(BS_PLAIN, Mat::DungeonFloorDark, -0.6f, 0, -0.6f, 0.6f, 0.025f, 0.6f);
            if (db == 3) d.ring(0, 0, 0.9f, Mat::ArcaneGlow);                              // magical
            if (db == 1) { d.box(BS_PLAIN, Mat::Slime, -0.25f, 0.025f, -0.25f, 0.25f, 0.05f, 0.25f); }   // toxic
            for (int j = 0; j < 4; ++j) { float a = rng.range(-1.8f, 1.8f), b = rng.range(-1.8f, 1.8f); if (std::max(std::fabs(a), std::fabs(b)) > 0.8f && !d.taken(a, b, 0.2f)) d.bone(a, b); }
            d.skull(0.9f, -0.8f);
            out.feature = d.M(0, 0, 0); out.featureHalf = vec2(0.6f);
            break;
        }
        case RT_MINOR: {
            if (da == 1) {                                                                  // a barrier, long since forced
                d.box(BS_GRID, Mat::Iron, 0.9f, 0, -hs, 1.f, H, -1.3f); d.box(BS_GRID, Mat::Iron, 0.9f, 0, 1.3f, 1.f, H, hs);
                d.box(BS_GRID, Mat::Iron, 1.0f, 0, 1.2f, 2.2f, 2.2f, 1.3f);                 // the gate, swung open
            } else if (da == 2) {                                                           // dense rubble
                for (int j = 0; j < 26; ++j) { float a = rng.range(-hf + 0.5f, hf - 0.5f), b = rng.range(-hs + 0.5f, hs - 0.5f); if (!d.taken(a, b, 0.35f)) d.rubble(a, b, rng.range(0.2f, 0.42f), (j & 3) ? Mat::DungeonStone : Mat::DungeonStoneDark); }
                for (int j = 0; j < 14; ++j) { float a = rng.range(-hf + 0.4f, hf - 0.4f), b = rng.range(-hs + 0.4f, hs - 0.4f); d.rubble(a, b, rng.range(0.05f, 0.1f), Mat::DungeonStoneLight); }
            } else if (da == 3) {                                                           // collapsing walls: heaps under the back wall, props
                for (int j = 0; j < 12; ++j) { float a = hf - rng.range(0.3f, 1.3f), b = rng.range(-hs + 0.5f, hs - 0.5f); if (!d.taken(a, b, 0.3f)) d.rubble(a, b, rng.range(0.2f, 0.45f), Mat::DungeonStone); }
                for (int sg = -1; sg <= 1; sg += 2) if (!d.taken(hf - 1.6f, sg * hs * 0.4f, 0.2f)) k.beam(Mat::PlankDark, d.W(hf - 1.6f, 0, sg * hs * 0.4f), d.W(hf - 0.5f, H - 0.3f, sg * hs * 0.4f), 0.09f);
            } else if (da == 4) {                                                           // enfeebling magic
                d.ring(0, 0, std::min(hf, hs) - 1.f, Mat::ArcaneGlow);
                d.light(0, 0.8f, 0, vec3(0.9f, 0.3f, 1.6f));
            }
            if (rp.pit) for (int j = 0; j < 3; ++j) d.bone(rng.range(rp.pa0 + 0.2f, rp.pa1 - 1.f), rng.range(-rp.pb + 0.3f, rp.pb - 0.3f), -rp.pitDepth);
            break;
        }
        case RT_SOLO: {
            if (d.wallSpot(0.9f, wa, wb, i)) { d.box(BS_HAY, 0, wa - 0.8f, 0, wb - 0.6f, wa + 0.8f, 0.2f, wb + 0.6f); d.skull(wa + 0.2f, wb, 0.2f); }
            for (int j = 0; j < 9; ++j) { float a = rng.range(-hf + 0.5f, hf - 0.5f), b = rng.range(-hs + 0.5f, hs - 0.5f); if (!d.taken(a, b, 0.2f)) { if (j % 3 == 0) d.skull(a, b); else d.bone(a, b); } }
            break;
        }
        case RT_NPC: {
            if (da == 1) {                                                                  // a captive: a cell of iron bars in a back corner
                float sg = d.taken(hf - 1.2f, hs - 1.2f, 1.1f) ? -1.f : 1.f;
                if (!d.taken(hf - 1.2f, sg * (hs - 1.2f), 1.1f)) {
                    const float c0 = sg * (hs - 2.4f);
                    d.box(BS_GRID, Mat::Iron, hf - 2.4f, 0, c0, hf - 2.3f, H, sg * (hs - 1.2f));     // the bars toward the room; the gap by the wall is the door, standing open
                    d.box(BS_GRID, Mat::Iron, hf - 2.3f, 0, c0, hf, H, c0 + sg * 0.1f);
                    d.box(BS_HAY, 0, hf - 1.9f, 0, sg * (hs - 0.9f), hf - 0.3f, 0.12f, sg * (hs - 0.2f));
                    addPrim(P_BEAM, d.W(hf - 0.1f, 1.6f, sg * (hs - 1.2f)), d.W(hf - 0.25f, 0.6f, sg * (hs - 1.2f)), 1.3f, 1.3f, Mat::Chain, 1, rng.next());
                }
            } else if (da == 0) {                                                           // hiding: behind stacked crates
                if (d.wallSpot(0.5f, wa, wb, i)) { d.crate(wa, wb, 0.4f); d.crate(wa, wb, 0.3f, 0.8f); if (!d.taken(wa - 1.f, wb, 0.4f)) d.crate(wa - 1.f, wb, 0.4f); if (!d.taken(wa - 1.9f, wb, 0.4f)) d.barrel(wa - 1.9f, wb); }
            } else {                                                                        // wounded, or rivals at rest: a fire and a bedroll
                if (d.wallSpot(0.7f, wa, wb, i)) { d.fire(wa, wb); float ba = wa - (wa > 0 ? 1.3f : -1.3f); if (!d.taken(ba, wb, 0.5f)) d.box(BS_HAY, 0, ba - 0.4f, 0, wb - 0.9f, ba + 0.4f, 0.1f, wb + 0.9f); }
                if (da == 3 && d.wallSpot(0.4f, wa, wb, i + 3)) { d.crate(wa, wb, 0.3f); }
            }
            break;
        }
        case RT_MOB: {                                                                      // a guard room: table, benches, stores, a fire
            const float ta = std::min(hf - 1.7f, 2.6f);                                     // the middle of the table
            if (!d.taken(ta, 0, 0.7f)) {
                d.box(BS_PLANKS_X, Mat::Plank, ta - 0.6f, 0.72f, -1.5f, ta + 0.6f, 0.8f, 1.5f);
                for (int j = 0; j < 4; ++j) { float a = ta + (j & 1 ? 0.5f : -0.5f), b = j & 2 ? 1.4f : -1.4f; d.box(BS_PLAIN, Mat::PlankDark, a - 0.05f, 0, b - 0.05f, a + 0.05f, 0.72f, b + 0.05f); }
                d.box(BS_PLANKS_X, Mat::Plank, ta + 0.9f, 0.4f, -1.3f, ta + 1.2f, 0.46f, 1.3f);
                for (int sg = -1; sg <= 1; sg += 2) d.box(BS_PLAIN, Mat::PlankDark, ta + 1.f, 0, sg * 1.2f - 0.05f, ta + 1.1f, 0.4f, sg * 1.2f + 0.05f);
                d.box(BS_PLAIN, Mat::Brass, ta - 0.1f, 0.8f, 0.2f, ta + 0.1f, 0.98f, 0.4f); d.box(BS_PLAIN, Mat::Bone, ta - 0.2f, 0.8f, -0.6f, ta + 0.1f, 0.84f, -0.3f);
            }
            for (int j = 0; j < 3; ++j) if (d.wallSpot(0.45f, wa, wb, i + j * 3)) { if (j == 1) d.crate(wa, wb, 0.35f); else d.barrel(wa, wb); }
            if (!d.taken(-hf + 1.2f, hs - 1.2f, 0.6f)) d.fire(-hf + 1.2f, hs - 1.2f); else if (!d.taken(-hf + 1.2f, -hs + 1.2f, 0.6f)) d.fire(-hf + 1.2f, -hs + 1.2f);
            if (!d.taken(hf - 0.2f, 0, 0.2f)) {                                             // spears in a rack on the back wall
                for (int j = 0; j < 5; ++j) d.box(BS_PLAIN, j & 1 ? Mat::Steel : Mat::SteelDark, hf - 0.16f, 0.5f, -0.5f + j * 0.22f, hf - 0.1f, 2.f, -0.44f + j * 0.22f);
                d.box(BS_PLANKS_Z, Mat::Plank, hf - 0.2f, 0.9f, -0.6f, hf - 0.02f, 1.f, 0.6f);
            }
            break;
        }
        case RT_MAJOR: {
            if (da == 1) {                                                                  // toxic vapors: slime on the floor, a sick light
                for (int j = 0; j < 7; ++j) { float a = rng.range(-hf + 0.8f, hf - 0.8f), b = rng.range(-hs + 0.8f, hs - 0.8f), s = rng.range(0.4f, 0.9f); d.box(BS_PLAIN, Mat::Slime, a - s, -0.04f, b - s * 0.7f, a + s, 0, b + s * 0.7f); }
                d.light(0, 1.2f, 0, vec3(0.5f, 1.5f, 0.25f)); d.light(hf * 0.5f, 0.6f, -hs * 0.5f, vec3(0.3f, 0.9f, 0.15f));
            } else if (da == 2) {                                                           // entrapping terrain: webs across the room, mire underfoot
                for (int j = 0; j < 8; ++j) { float a = rng.range(-hf + 0.6f, hf - 0.6f), b = rng.range(-hs + 0.6f, hs - 0.6f); d.web(a, rng.range(0.9f, 2.1f), b, vec2(rng.range(-1.f, 1.f), rng.range(-1.f, 1.f))); }
                for (int j = 0; j < 5; ++j) { float a = rng.range(-hf + 0.8f, hf - 0.8f), b = rng.range(-hs + 0.8f, hs - 0.8f), s = rng.range(0.5f, 1.f); d.box(BS_PLAIN, Mat::Mud, a - s, -0.04f, b - s, a + s, 0, b + s); }
            } else if (da == 3) {                                                           // antimagic zone
                d.ring(0, 0, std::min(hf, hs) - 0.8f, Mat::RuneGlow); d.ring(0, 0, std::min(hf, hs) * 0.45f, Mat::RuneGlow);
                d.light(0, 0.8f, 0, vec3(0.2f, 1.f, 0.65f));
            }
            if (rp.pit && !rp.water) for (int j = 0; j < 6; ++j) {
                float a = rng.range(rp.pa0 + 0.2f, rp.pa1 - 1.f), b = rng.range(-rp.pb + 0.3f, rp.pb - 0.3f);
                if (j < 3) { vec3 base = d.W(a, -rp.pitDepth, b); addPrim(P_SPIKE, base, base + vec3(0, rng.range(0.4f, 0.7f) * VPM, 0), 0.09f * VPM, 0.6f, Mat::Iron, 0, rng.next()); }
                else if (j == 3) d.skull(a, b, -rp.pitDepth); else d.bone(a, b, -rp.pitDepth);
            }
            break;
        }
        case RT_TREASURE: {
            const float ca = rp.pit ? -hf + 1.f : hf - 0.9f;
            float cb = 0; if (d.taken(ca, cb, 0.5f)) cb = hs * 0.5f; if (d.taken(ca, cb, 0.5f)) cb = -hs * 0.5f;
            if (detailOf(r, 0) == 0) {                                                      // hidden: behind a stack of old crates
                if (!d.taken(ca - 1.1f, cb, 0.45f)) { d.crate(ca - 1.1f, cb, 0.45f); d.crate(ca - 1.1f, cb + 0.95f, 0.4f); d.crate(ca - 1.1f, cb - 0.95f, 0.4f); }
            }
            if (detailOf(r, 0) == 2) d.box(BS_PLAIN, Mat::Brass, ca - 0.9f, 0, cb - 0.6f, ca + 0.5f, 0.025f, cb + 0.6f);     // trapped: the chest stands on a plate
            if (detailOf(r, 0) == 3) { d.ring(ca, cb, 1.6f, Mat::ArcaneGlow); d.light(ca - 0.8f, 0.7f, cb, vec3(0.9f, 0.3f, 1.6f)); }
            d.chest(ca, cb, r.objective);
            out.chest = d.M(ca - (ca > 0 ? 0.9f : -0.9f), 0, cb);                          // in front of it: where the hero stands to take it
            break;
        }
        case RT_BOSS: default: break;
        }
        if (r.type == RT_BOSS) {                                                            // a hall: pillars in two rows, a dais and a throne, braziers, banners
            const int np = std::max(2, (int)(hf / 2.6f));
            for (int j = 0; j < np; ++j) for (int sg = -1; sg <= 1; sg += 2) { float a = -hf + 2.f + j * (2.f * hf - 5.f) / std::max(1, np - 1), b = sg * (hs - 1.6f); if (!d.taken(a, b, 0.5f)) d.pillar(a, b, H, 0.5f); }
            d.rune(-hf + 1.f, -0.06f, hf - 2.4f, 0.06f); d.ring(0, 0, std::min(hf, hs) * 0.55f, Mat::RuneGlow);
            d.light(0, 0.8f, 0, vec3(0.2f, 1.f, 0.65f));
            bool daisOk = true;                                                             // no dais where a door opens beside it
            for (vec2 dr : rp.doors) if (dot(dr, rp.F) > hf - 3.4f) daisOk = false;
            const float dy = daisOk ? 0.35f : 0.f;
            if (daisOk) d.box(BS_DFLOOR, 0, hf - 2.4f, 0, -std::min(hs - 0.6f, 4.f), hf, 0.35f, std::min(hs - 0.6f, 4.f));
            d.box(BS_DUNGEON, 0, hf - 1.4f, dy, -0.8f, hf - 0.3f, dy + 0.6f, 0.8f);
            d.box(BS_DUNGEON, 0, hf - 0.65f, dy + 0.6f, -0.8f, hf - 0.3f, dy + 2.85f, 0.8f);
            d.box(BS_PLAIN, Mat::DungeonStoneDark, hf - 1.4f, dy, -1.0f, hf - 0.3f, dy + 1.1f, -0.75f); d.box(BS_PLAIN, Mat::DungeonStoneDark, hf - 1.4f, dy, 0.75f, hf - 0.3f, dy + 1.1f, 1.0f);
            d.box(BS_PLAIN, Mat::RuneGlow, hf - 0.7f, dy + 2.15f, -0.1f, hf - 0.65f, dy + 2.55f, 0.1f);
            for (int sg = -1; sg <= 1; sg += 2) { if (!d.taken(hf - 1.4f, sg * 2.6f, 0.5f)) d.fire(hf - 1.4f, sg * 2.6f, dy); d.box(BS_BANNER, Mat::ClothPurpleDark, hf - 0.1f, 2.2f, sg * 2.2f - 0.6f, hf - 0.05f, H - 0.3f, sg * 2.2f + 0.6f); }
            for (int j = 0; j < 14; ++j) { float a = rng.range(-hf + 0.6f, hf - 2.6f), b = rng.range(-hs + 0.6f, hs - 0.6f); if (!d.taken(a, b, 0.2f)) { if (j % 4 == 0) d.skull(a, b); else d.bone(a, b); } }
        }
        if (r.objective) {                                                                  // what the site is entered for: a hoard
            if (r.type == RT_BOSS) {
                const float ca = hf - 1.2f, cb = -std::min(hs - 1.4f, 3.4f);
                bool raised = true;
                for (vec2 dr : rp.doors) if (dot(dr, rp.F) > hf - 3.4f) raised = false;
                const float cy = raised ? 0.35f : 0.f;
                d.box(BS_CRATE, 0, ca - 0.4f, cy, cb - 0.3f, ca + 0.4f, cy + 0.5f, cb + 0.3f);
                d.box(BS_PLAIN, Mat::Gold, ca - 0.34f, cy + 0.5f, cb - 0.24f, ca + 0.34f, cy + 0.56f, cb + 0.24f);
                addPrim(P_ROCK, d.W(ca - 0.2f, cy + 0.15f, cb - 1.0f), vec3(1.1f, 0.4f, 0.8f) * VPM, 0, 0, Mat::Gold, 0, rng.next());
                d.light(ca - 0.8f, cy + 1.1f, cb, vec3(1.5f, 1.1f, 0.35f));
                out.chest = d.M(ca - 0.9f, cy, cb);
            } else if (r.type != RT_TREASURE) {
                float ca = rp.pit ? -hf + 1.f : hf - 0.9f, cb = hs * 0.5f;
                if (d.taken(ca, cb, 0.5f)) cb = -cb;
                if (!d.taken(ca, cb, 0.5f)) { d.chest(ca, cb, true); out.chest = d.M(ca - (ca > 0 ? 0.9f : -0.9f), 0, cb); }
                else out.chest = d.M(0, 0, 0);
            }
        }
        if (rp.pit) {
            out.feature = d.M((rp.pa0 + rp.pa1) * 0.5f, 0, 0);
            vec2 h = abs(rp.F * ((rp.pa1 - rp.pa0) * 0.5f) + rp.S * rp.pb);
            out.featureHalf = swapAxes ? vec2(h.y, h.x) : h;
        }
        (void)seed;
    }
    // light along the passages
    for (const Run& r : runs) {
        if (r.stair) continue;
        float len = r.alongU ? r.b.x - r.a.x : r.b.y - r.a.y;
        if (len < 9.f) continue;
        vec2 c = (r.a + r.b) * 0.5f;
        if (r.alongU) k.sconce(c.x, r.y + 1.4f, c.y - 0.94f, 0.6f); else k.sconce(c.x - 0.94f, r.y + 1.4f, c.y, 0.6f);
    }
}

// The way from one room of a built site to another, in the world: points on the floor along the passages.
void sitePath(const BuiltSite& bs, int from, int to, std::vector<vec3>& out) {
    std::vector<int> rooms = bs.L.path(from, to);
    vec2 U = worldgen::Plan::dirVec(bs.dir), V(-U.y, U.x);
    auto world = [&](vec2 q, float y) { vec2 w = bs.cave ? gPlan.caves[(size_t)bs.inst].toWorld(q) : bs.origin + U * q.x + V * q.y; return vec3(w.x, y, w.y); };
    auto floorY = [&](const SiteRoom& r) { return bs.cave ? kCaveY + r.y - 0.55f * r.height : bs.y1 + bs.yw + r.y; };
    for (size_t i = 0; i + 1 < rooms.size(); ++i) {
        const int a = rooms[i], b = rooms[i + 1];
        for (const SiteLink& l : bs.L.links) {
            if (!((l.a == a && l.b == b) || (l.a == b && l.b == a)) || l.line.size() < 2) continue;
            const float ya = floorY(bs.L.rooms[(size_t)l.a]), yb = floorY(bs.L.rooms[(size_t)l.b]);
            std::vector<vec3> pts;
            for (size_t s = 0; s < l.line.size(); ++s) {
                float y = l.stairSeg < 0 ? (bs.cave ? mix(ya, yb, l.line.size() > 1 ? (float)s / (float)(l.line.size() - 1) : 0.f) : ya) : ((int)s > l.stairSeg ? yb : ya);
                pts.push_back(world(l.line[s], y));
                if ((int)s == l.stairSeg) {
                    vec2 d = normalize(l.line[s + 1] - l.line[s]);
                    pts.push_back(world(l.line[s] + d * l.stair0, ya));
                    pts.push_back(world(l.line[s] + d * l.stair1, yb));
                }
            }
            if (l.a != a) std::reverse(pts.begin(), pts.end());
            // long stretches get points in between, so a walker that is pushed aside finds its way back
            for (size_t p = 0; p < pts.size(); ++p) {
                if (!out.empty() && distance(out.back(), pts[p]) < 0.05f) continue;
                if (!out.empty() && p > 0) { float len = distance(out.back(), pts[p]); int nseg = (int)(len / 7.f); vec3 from3 = out.back(); for (int q = 1; q <= nseg; ++q) out.push_back(mix(from3, pts[p], (float)q / (float)(nseg + 1))); }
                out.push_back(pts[p]);
            }
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// The dungeon under the abbey
// ---------------------------------------------------------------------------
SiteSpec abbeySpec() {
    SiteSpec s;
    s.kind = worldgen::SK_DUNGEON;
    s.lo = vec2(-26, -16); s.hi = vec2(48, 23);                // the footprint the plan keeps free under and east of the abbey
    s.lo1 = vec2(-26, -7); s.hi1 = vec2(17, 20);               // the first level lies close under the ground: only where the plan allows
    s.entry = vec2(-3.5f, 0); s.entryHalf = vec2(4.5f, 4.f);   // the hall at the foot of the stair from the abbey floor
    s.keepOut.push_back({ vec2(0.6f, -1.8f), vec2(8.4f, 1.8f) });   // that stair
    s.drop = 3.4f; s.topHeight = 3.f;
    s.nameMask = worldgen::nameMaskFor(s.kind);
    // a dungeon is a tomb or a ruin: the type die is rolled until it shows one of them (3, or 5-6)
    return s;
}
// ---------------------------------------------------------------------------
// A dungeon from a map on squared paper (world/GridMap.h)
// ---------------------------------------------------------------------------
// The abbey's stair comes down into the usual first hall; from its west wall a long stair leads down to the
// square the map is entered by, deep enough that the whole map lies in solid ground. One square is the map's
// 5 ft; a flight of steps on the map is one meter of height.
const float kGridCH = 3.0f, kGridFlight = 1.0f;
const float kUnderY = -5.4f;       // the first level under a tower: 27 steps down from the ground floor
struct GridSite {
    bool ok = false; std::string why;
    const worldgen::UserMap* m = nullptr;
    int kind = 0, index = 0;                   // MapKind, and which area of that kind
    // the frame the map is built in (Kit::frame): its origin in the world, its direction, and the height of y = 0
    vec2 origin{0}; int dir = 0; float base = 0;
    // the hall the area's own way in leads to; the long stair down to the map leaves by its -u wall
    vec2 hallC{-3.5f, 0}, hallHalf{4.5f, 4.f}; float hallY = 0, hallH = 3.f;
    float drop = 12.f, y0 = 0; int rot = 0; vec2 F{0}; float cs = 1.524f; int ex = 0, ey = 0;
    SiteLayout L;                              // room 0 is the hall
    // a level of a mega dungeon: which one (from 1); child: it hangs under the level above, whose exit square is its hall
    const worldgen::MegaDungeon* mega = nullptr; int megaLevel = 0; bool child = false;
    int wall = BS_DUNGEON, floorStyle = BS_DFLOOR, stairLook = 1;       // its stonework, by the theme
    std::vector<vec3> route;                   // from the hall to the boss, in the generator's world
    float stairTop() const { return hallC.x - hallHalf.x; }
    float stairFoot() const { return stairTop() - 1.5f * drop; }
    // frame position of a point of the map, in squares
    vec2 S(float mx, float my) const { vec2 d = (vec2(mx, my) - vec2((float)ex + 0.5f, (float)ey + 0.5f)) * cs; for (int i = 0; i < rot; ++i) d = vec2(-d.y, d.x); return F + d; }
    vec2 world(vec2 q) const { const vec2 U = worldgen::Plan::dirVec(dir), V(-U.y, U.x); return origin + U * q.x + V * q.y; }
    int sheetDir(int mapDir) const { vec2 d((float)worldgen::gridDx(mapDir), (float)worldgen::gridDy(mapDir)); for (int i = 0; i < rot; ++i) d = vec2(-d.y, d.x); return d.x > 0.5f ? 0 : d.x < -0.5f ? 1 : d.y > 0.5f ? 2 : 3; }
    float floorY(int x, int y) const { return y0 + (float)m->plan.h[(size_t)(y * m->grid.W + x)] * kGridFlight; }
    bool reached(int x, int y) const { return m->grid.in(x, y) && m->plan.h[(size_t)(y * m->grid.W + x)] != worldgen::GridPlan::kNoH; }
};
// May a square of a map lie under w? top: its ceiling. kind, self: the area the map belongs to, which is not in its own way.
const char* gridBlocked(vec2 w, float top, int kind, int self) {
    const worldgen::Plan& P = gPlan;
    if (w.x < 8.f || w.y < 8.f || w.x > P.sizeX - 8.f || w.y > P.sizeZ - 8.f) return "it would reach past the edge of the land";
    if (P.island > 0 && P.coast(w.x, w.y) < 30.f) return "it would reach under the shore";
    const float ground = terrainHeight(w.x, w.y);
    if (ground < top + 2.5f) return "the ground above it is too low";
    if (ground < top + 8.f && (P.riverDist(w) < 8.f || P.lakeDist(w.x, w.y) < 8.f)) return "a river or a lake lies above it";
    if (kind != worldgen::MK_CAVE) { if (length(w - P.hillNear(w)) < 62.f) return "it would run into a cave system"; }
    else for (size_t i = 0; i < P.caves.size(); ++i) if ((int)i != self && length(w - P.caves[i].hill) < 62.f) return "it would run into another cave system";
    { const int c = P.cityAt(w, 20.f); if (c >= 0 && !(kind == worldgen::MK_MINE && c == self)) return "it would run into the mines"; }
    if (kind != worldgen::MK_CASTLE && P.castleBox(w.x, w.y) < 20.f) return "it would run under the castle";
    if (P.townBox(w.x, w.y) < 10.f) return "it would run under the town";
    for (size_t i = 0; i < P.towers.size(); ++i) if (!(kind == worldgen::MK_TOWER && (int)i == self) && length(w - P.towers[i].c) < 34.f) return "it would run under a tower";
    for (size_t i = 0; i < P.abbeys.size(); ++i) { if (kind == worldgen::MK_DUNGEON && (int)i == self) continue; vec2 d = w - P.abbeys[i]; if (d.x > -34.f && d.x < 56.f && d.y > -24.f && d.y < 31.f) return "it would run into a dungeon"; }
    return nullptr;
}
// Where the frame and the hall of an area of a kind lie (false: the land has no such area).
bool gridAnchor(uint32_t seed, int kind, int index, int turn, GridSite& gs);
// A way through the map's squares as waypoints in the generator's world (the turns, the steps, and every third square).
void gridWalk(const GridSite& gs, const std::vector<glm::ivec2>& way, std::vector<vec3>& route) {
    const worldgen::GridMap& g = gs.m->grid;
    auto W3 = [&](vec2 q, float y) { const vec2 w = gs.world(q); return vec3(w.x, gs.base + y, w.y); };
    for (size_t k = 0; k < way.size(); ++k) {
        const bool turn = k > 0 && k + 1 < way.size() && (way[k + 1] - way[k]) != (way[k] - way[k - 1]);
        const bool steps = worldgen::gridStairDir(g.featAt(way[k].x, way[k].y)) >= 0 || (k > 0 && worldgen::gridStairDir(g.featAt(way[k - 1].x, way[k - 1].y)) >= 0) || (k + 1 < way.size() && worldgen::gridStairDir(g.featAt(way[k + 1].x, way[k + 1].y)) >= 0);
        if (!(turn || steps || k % 3 == 0 || k + 1 == way.size())) continue;
        const float y = gs.floorY(way[k].x, way[k].y) - (worldgen::gridStairDir(g.featAt(way[k].x, way[k].y)) >= 0 ? 0.5f * kGridFlight : 0.f);
        route.push_back(W3(gs.S((float)way[k].x + 0.5f, (float)way[k].y + 0.5f), y));
    }
}
// The walk from the hall down the long stair to the map's way in.
void gridWalkIn(const GridSite& gs, std::vector<vec3>& route) {
    auto W3 = [&](vec2 q, float y) { const vec2 w = gs.world(q); return vec3(w.x, gs.base + y, w.y); };
    route.push_back(W3(gs.hallC, gs.hallY)); route.push_back(W3(vec2(gs.stairTop(), gs.hallC.y), gs.hallY));
    route.push_back(W3(vec2(gs.stairFoot(), gs.hallC.y), gs.y0)); route.push_back(W3(vec2(gs.stairFoot() - 1.f, gs.hallC.y), gs.y0));
}
// Once a map has its place (frame, hall, drop, turn): its rooms as a site, and the walk to its boss.
void gridLayout(uint32_t seed, GridSite& gs) {
    const worldgen::GridMap& g = gs.m->grid; const worldgen::GridPlan& P = gs.m->plan;
    const int kind = gs.kind, index = gs.index; const float cs = gs.cs;
    const worldgen::MegaDungeon* md = gs.mega;
    const worldgen::MegaLevel* ml = md ? &md->levels[(size_t)gs.megaLevel - 1] : nullptr;
    // the rooms: the hall under the abbey, then the map's, nearest first
    SiteLayout& L = gs.L;
    L = SiteLayout();
    auto die = [&](int i, int salt, int sides) { return 1 + (int)(noise::hash3i((int)seed, 77 + index * 13 + kind * 1013 + gs.megaLevel * 7717, i, (uint32_t)salt) % (uint32_t)sides); };
    { SiteRoom r; r.c = gs.hallC; r.half = gs.hallHalf; r.height = gs.hallH; r.y = 0; r.level = 1; r.roll = 1; r.type = RT_EMPTY; r.megaLevel = gs.megaLevel; L.rooms.push_back(r); }
    int boss = -1, far = -1;
    for (size_t i = 0; i < P.rooms.size(); ++i) {
        const worldgen::GridRoom& gr = P.rooms[i];
        SiteRoom r;
        const vec2 a = gs.S((float)gr.x0, (float)gr.y0), b = gs.S((float)gr.x1, (float)gr.y1);
        r.c = (a + b) * 0.5f; r.half = abs(b - a) * 0.5f - 0.02f; r.height = kGridCH;
        r.y = gs.y0 + (float)gr.h * kGridFlight - gs.hallY;
        r.level = md ? gs.megaLevel + 1 : clamp(2 + (P.hMax - gr.h) / 2, 2, 6);
        r.roll = std::min(die((int)i, 1, 10), 9); if (gr.mark && !md) r.roll = 9;
        r.a = die((int)i, 2, 6); r.b = die((int)i, 3, 6);
        r.reach = gs.hallHalf.x + 1.5f * gs.drop + (float)P.ways[i].size() * cs;
        r.megaLevel = gs.megaLevel;
        r.type = worldgen::roomTypeOf(r.roll);
        if (md && !md->restRolled) { r.type = RT_EMPTY; r.roll = 1; }
        if (gr.key > 0 && md) {                       // a keyed encounter area: what it is built as, and where its creatures stand
            const worldgen::MegaArea* ar = md->area(gs.megaLevel, gr.key);
            r.key = gr.key;
            int n = 0; for (const worldgen::MegaGroup& mg : ar->creatures) n += mg.count;
            r.type = (worldgen::RoomType)(ar->type >= 0 ? ar->type : n >= 3 ? (int)RT_MOB : n > 0 ? (int)RT_SOLO : (ar->gold > 0 || !ar->items.empty()) ? (int)RT_TREASURE : (int)RT_EMPTY);
            static const int kRollOf[worldgen::RT_COUNT] = { 1, 3, 4, 5, 6, 7, 8, 9, 10 };
            r.roll = kRollOf[r.type];
            if (r.type == RT_BOSS) boss = (int)i + 1;
            // a clear rectangle of level floor is dressed like any room; anything else only lightly
            std::vector<glm::ivec2> free;
            for (int y = gr.y0; y < gr.y1; ++y) for (int x = gr.x0; x < gr.x1; ++x) {
                const bool ok = gs.reached(x, y) && P.h[(size_t)(y * g.W + x)] == gr.h && worldgen::gridStairDir(g.featAt(x, y)) < 0;
                if (!ok || (x > gr.x0 && g.edge(x, y, 1) != worldgen::GE_OPEN) || (y > gr.y0 && g.edge(x, y, 3) != worldgen::GE_OPEN)) r.rough = true;
                if (ok && g.featAt(x, y) == worldgen::GF_NONE) free.push_back({ x, y });
            }
            if (gr.x1 - gr.x0 < 3 || gr.y1 - gr.y0 < 3) r.rough = true;
            // the standing places: the square nearest the middle, then each time the one farthest from those chosen
            const glm::ivec2 mid((gr.x0 + gr.x1 - 1) / 2, (gr.y0 + gr.y1 - 1) / 2);
            std::vector<glm::ivec2> chosen;
            for (int n2 = 0; n2 < 4 && !free.empty(); ++n2) {
                size_t best = 0; int bestScore = -(1 << 30);
                for (size_t f = 0; f < free.size(); ++f) {
                    int score;
                    if (chosen.empty()) score = -(std::abs(free[f].x - mid.x) + std::abs(free[f].y - mid.y));
                    else { score = 1 << 30; for (const glm::ivec2& c : chosen) score = std::min(score, std::abs(free[f].x - c.x) + std::abs(free[f].y - c.y)); }
                    if (score > bestScore) { bestScore = score; best = f; }
                }
                chosen.push_back(free[best]); free.erase(free.begin() + (long)best);
            }
            for (const glm::ivec2& c : chosen) r.stand[r.stands++] = gs.S((float)c.x + 0.5f, (float)c.y + 0.5f);
        } else if (gr.mark && !md) boss = (int)i + 1;          // the farthest marked room, or the farthest room
        L.rooms.push_back(r);
        far = (int)i + 1;
    }
    if (!md) {
        if (boss < 0) boss = far;
        L.rooms[(size_t)boss].roll = 10;
        for (size_t i = 1; i < L.rooms.size(); ++i) { SiteRoom& r = L.rooms[i]; r.type = worldgen::roomTypeOf(r.roll); r.objective = (int)i == boss; }
    } else {                                           // a level has a boss only where its key names one
        if (boss >= 0) L.rooms[(size_t)boss].objective = true;
        else boss = std::max(far, 0);
    }
    L.boss = boss;
    for (size_t i = 0; i < P.rooms.size(); ++i) {
        SiteLink l; l.a = 0; l.b = (int)i + 1;
        l.line.push_back(gs.hallC); l.line.push_back(vec2(gs.stairFoot() - 1.f, gs.hallC.y));
        for (const glm::ivec2& c : P.ways[i]) {
            const vec2 q = gs.S((float)c.x + 0.5f, (float)c.y + 0.5f);
            const size_t n = l.line.size();
            if (n >= 2 && std::fabs((l.line[n - 1].x - l.line[n - 2].x) * (q.y - l.line[n - 1].y) - (l.line[n - 1].y - l.line[n - 2].y) * (q.x - l.line[n - 1].x)) < 1e-3f) l.line[n - 1] = q; else l.line.push_back(q);
        }
        L.links.push_back(l);
    }
    L.levels = md ? 1 : 1 + (P.hMax - P.hMin + 2) / 3;
    L.size = L.rooms.size() <= 5 ? worldgen::SZ_SMALL : L.rooms.size() <= 8 ? worldgen::SZ_MEDIUM : worldgen::SZ_LARGE;
    L.type = worldgen::ST_RUINS;
    { const int d6 = die(99, 4, 6); L.danger = d6 <= 3 ? worldgen::SD_UNSAFE : d6 <= 5 ? worldgen::SD_RISKY : worldgen::SD_DEADLY; }
    L.name = !g.name.empty() ? g.name : worldgen::rollName(seed, 300u + (uint32_t)index + (uint32_t)kind * 40u, worldgen::nameMaskFor(worldgen::SK_DUNGEON));
    if (md) {
        L.type = md->table >= 0 ? md->table : md->theme == "mine" ? (int)worldgen::ST_TUNNELS : md->theme == "cave" ? (int)worldgen::ST_CAVE : (int)worldgen::ST_RUINS;
        if (md->danger > 0) L.danger = md->danger;
        else { const int d6 = 1 + (int)(noise::hash3i((int)seed, 4411, 3, 0x4D47u) % 6u); L.danger = d6 <= 2 ? worldgen::SD_RISKY : worldgen::SD_DEADLY; }      // one danger for the whole place
        if (gs.megaLevel == 1) L.name = md->name;
        else if (ml->name.empty()) L.name = md->name + " LEVEL " + std::to_string(gs.megaLevel);
        else L.name = ml->name;
    }
    for (char& c : L.name) c = (char)std::toupper((unsigned char)c);
    L.attempt = 0;
    // the walk to the boss
    gs.route.clear();
    gridWalkIn(gs, gs.route);
    if (boss >= 1) gridWalk(gs, P.ways[(size_t)boss - 1], gs.route);
    if (getenv("VX_SITE_DEBUG")) {
        vec2 lo(1e9f), hi(-1e9f);
        for (int y = 0; y < g.H; ++y) for (int x = 0; x < g.W; ++x) if (gs.reached(x, y)) { const vec2 w = gs.world(gs.S((float)x + 0.5f, (float)y + 0.5f)); lo = min(lo, w); hi = max(hi, w); }
        const vec2 h = gs.world(gs.hallC);
        printf("[maps] %s %d%s: hall at (%.0f, %.0f), map from (%.0f, %.0f) to (%.0f, %.0f), %.0f m below the hall, floors from %.1f to %.1f m\n", worldgen::mapKindName(kind), index + 1, md ? (" level " + std::to_string(gs.megaLevel)).c_str() : "",
               h.x, h.y, lo.x, lo.y, hi.x, hi.y, gs.drop, gs.base + gs.y0 + (float)P.hMin + kLift, gs.base + gs.y0 + (float)P.hMax + kLift);
    }
}
// Finds the place of gs.m under the area (kind, index): the way its stair turns and how deep it must lie for solid
// ground over every square. False, with the reason in gs.why, if the land has no such area or no room for the map.
bool gridFitTop(uint32_t seed, int kind, int index, GridSite& gs) {
    gs.kind = kind; gs.index = index;
    if (!gridAnchor(seed, kind, index, 0, gs)) { char b[160]; snprintf(b, sizeof(b), "this land has no %s number %d", worldgen::mapKindName(kind), index + 1); gs.why = b; return false; }
    const worldgen::GridMap& g = gs.m->grid; const worldgen::GridPlan& P = gs.m->plan;
    gs.cs = g.meters(); gs.ex = P.entX; gs.ey = P.entY;
    for (gs.rot = 0; gs.rot < 4 && gs.sheetDir(P.entDir) != 1; ++gs.rot) {}
    const float cs = gs.cs;
    // deep enough for the ground above every square (an area that may turn its stair tries each way it can)
    const char* why = nullptr; int bad = 0;
    for (int turn = 0; turn < 4; ++turn) {
        if (turn > 0 && !gridAnchor(seed, kind, index, turn, gs)) break;
        for (float drop : { 12.f, 17.f, 22.f, 28.f, 34.f }) {
            gs.drop = drop; gs.y0 = gs.hallY - drop; gs.F = vec2(gs.stairFoot() - 1.f - cs * 0.5f, gs.hallC.y);
            why = nullptr; bad = 0;
            for (int y = 0; y < g.H; ++y) for (int x = 0; x < g.W; ++x) {
                if (!gs.reached(x, y)) continue;
                const char* b = gridBlocked(gs.world(gs.S((float)x + 0.5f, (float)y + 0.5f)), gs.base + gs.floorY(x, y) + kGridCH, kind, index);
                if (b) { ++bad; if (!why || std::strstr(b, "ground")) why = b; }
            }
            if (!bad) break;
        }
        if (!bad) break;
    }
    if (bad) { char b[220]; snprintf(b, sizeof(b), "there is no room for it under the %s at (%.0f, %.0f): for %d of its squares, %s", worldgen::mapKindName(kind), gs.origin.x, gs.origin.y, bad, why); gs.why = b; return false; }
    return true;
}

// ---- mega dungeons (world/MegaDungeon.h): the levels of the one this world holds, each a GridSite ----
struct MegaSite {
    bool ok = false; std::string why;
    const worldgen::MegaDungeon* md = nullptr;
    int kind = 0, index = -1;                  // the area it is built under
    std::deque<worldgen::UserMap> maps;        // a map for each level (GridSite::m points here)
    std::vector<GridSite> lv;
    std::vector<vec3> route;                   // from the first hall down every level to the last one's boss
};
// The place of a level under the level above: a stair leaves the exit square of `par` through the stone beyond it
// and comes down far enough for the whole of this level to lie under the whole of that one.
bool megaFitChild(uint32_t seed, const GridSite& par, GridSite& gs) {
    const worldgen::GridMap& pg = par.m->grid; const worldgen::GridPlan& pp = par.m->plan;
    const worldgen::GridMap& g = gs.m->grid; const worldgen::GridPlan& P = gs.m->plan;
    const float T = 0.4f;
    gs.kind = par.kind; gs.index = par.index; gs.child = true;
    const vec2 pU = worldgen::Plan::dirVec(par.dir), pV(-pU.y, pU.x);
    const int c = par.sheetDir(pp.exitDir);
    const vec2 e = c == 0 ? pU : c == 1 ? -pU : c == 2 ? pV : -pV;       // the way the stair leaves, in the world
    gs.dir = 0; for (int d = 0; d < 4; ++d) if (dot(worldgen::Plan::dirVec(d), -e) > 0.5f) gs.dir = d;
    gs.origin = par.world(par.S((float)pg.exitX + 0.5f, (float)pg.exitY + 0.5f)); gs.base = par.base;
    gs.hallC = vec2(0); gs.hallHalf = vec2(par.cs * 0.5f); gs.hallY = par.floorY(pg.exitX, pg.exitY); gs.hallH = kGridCH;
    gs.cs = g.meters(); gs.ex = P.entX; gs.ey = P.entY;
    for (gs.rot = 0; gs.rot < 4 && gs.sheetDir(P.entDir) != 1; ++gs.rot) {}
    const float parBottom = par.y0 + (float)pp.hMin * kGridFlight - 0.2f - T;
    gs.drop = std::max(6.f, std::ceil(gs.hallY + (float)P.hMax * kGridFlight + kGridCH + T - parBottom + 0.6f));
    gs.y0 = gs.hallY - gs.drop; gs.F = vec2(gs.stairFoot() - 1.f - gs.cs * 0.5f, gs.hallC.y);
    char b[260];
    if (gs.base + gs.y0 + (float)P.hMin * kGridFlight - 1.f < -kLift + 3.f) { snprintf(b, sizeof(b), "level %d would lie deeper than the world reaches (%.0f m under its first hall)", gs.megaLevel, par.hallY - gs.y0); gs.why = b; return false; }
    // the stair may not cut into the level it leaves
    const vec2 U = worldgen::Plan::dirVec(gs.dir), V(-U.y, U.x);
    const int flights = (int)std::ceil(gs.drop / 3.4f); const float fd = gs.drop / (float)flights, fr = fd * 1.5f;
    int cut = 0;
    for (int y = 0; y < pg.H; ++y) for (int x = 0; x < pg.W; ++x) {
        if (!par.reached(x, y)) continue;
        const vec2 w = par.world(par.S((float)x + 0.5f, (float)y + 0.5f)) - gs.origin, q(dot(w, U), dot(w, V));
        if (std::fabs(q.y) >= 1.f + T + par.cs * 0.5f || q.x > gs.stairTop() - 0.01f || q.x < gs.stairFoot() - 1.f - T - par.cs * 0.5f) continue;
        const int f = clamp((int)std::floor((gs.stairTop() - (q.x + par.cs * 0.5f)) / fr), 0, flights);
        if (par.floorY(x, y) - kGridFlight - T - 0.2f < gs.hallY - (float)f * fd + kGridCH + T) ++cut;
    }
    if (cut) { snprintf(b, sizeof(b), "the stair down from level %d needs solid stone beyond its X square, %d squares straight on and one to each side: %d squares of the level are in its way", gs.megaLevel - 1, (int)std::ceil(1.5f * gs.drop / par.cs) + 1, cut); gs.why = b; return false; }
    const char* why = nullptr; int bad = 0;
    for (int y = 0; y < g.H; ++y) for (int x = 0; x < g.W; ++x) {
        if (!gs.reached(x, y)) continue;
        const char* bl = gridBlocked(gs.world(gs.S((float)x + 0.5f, (float)y + 0.5f)), gs.base + gs.floorY(x, y) + kGridCH, gs.kind, gs.index);
        if (bl) { ++bad; if (!why || std::strstr(bl, "ground")) why = bl; }
    }
    if (bad) { snprintf(b, sizeof(b), "there is no room for level %d: for %d of its squares, %s", gs.megaLevel, bad, why); gs.why = b; return false; }
    return true;
}
const MegaSite& megaSite(uint32_t seed) {
    static std::map<uint32_t, MegaSite> cache;
    auto it = cache.find(seed);
    if (it != cache.end()) return it->second;
    MegaSite& M = cache[seed];
    M.md = worldgen::megaFor(seed);
    if (!M.md) { M.why = "no mega dungeon"; return M; }
    const worldgen::MegaDungeon& md = *M.md;
    M.kind = md.kind;
    for (size_t l = 0; l < md.levels.size(); ++l) {
        worldgen::UserMap m; m.file = md.file; m.name = md.name; m.kind = md.kind; m.isGrid = true; m.grid = md.levels[l].grid; m.plan = md.levels[l].plan;
        m.grid.name = l == 0 ? md.name : md.levels[l].name;
        M.maps.push_back(std::move(m));
    }
    std::string firstWhy;
    for (int index = 0; index < 64 && !M.ok; ++index) {
        std::vector<GridSite> lv(md.levels.size());
        for (size_t l = 0; l < lv.size(); ++l) { lv[l].m = &M.maps[l]; lv[l].mega = &md; lv[l].megaLevel = (int)l + 1; if (md.theme == "mine") { lv[l].wall = BS_DWARF; lv[l].floorStyle = BS_DWFLOOR; lv[l].stairLook = 2; } }
        { GridSite probe; if (!gridAnchor(seed, md.kind, index, 0, probe)) break; }
        bool fits = gridFitTop(seed, md.kind, index, lv[0]);
        std::string why = lv[0].why;
        for (size_t l = 1; l < lv.size() && fits; ++l) { fits = megaFitChild(seed, lv[l - 1], lv[l]); why = lv[l].why; }
        if (!fits) { if (firstWhy.empty()) firstWhy = why; if (getenv("VX_SITE_DEBUG")) printf("[mega] %s does not fit under %s %d: %s\n", md.name.c_str(), worldgen::mapKindName(md.kind), index + 1, why.c_str()); continue; }
        for (GridSite& gs : lv) { gridLayout(seed, gs); gs.ok = true; }
        M.lv = std::move(lv); M.index = index; M.ok = true;
    }
    if (!M.ok) {
        M.why = firstWhy.empty() ? std::string("this land has no ") + worldgen::mapKindName(md.kind) : firstWhy;
        printf("[mega] %s is not built in this world: %s\n", md.name.c_str(), M.why.c_str());
        return M;
    }
    // the walk through every level: to each stair down, and on the last level to its boss (or its farthest room)
    for (size_t l = 0; l < M.lv.size(); ++l) {
        const GridSite& gs = M.lv[l];
        gridWalkIn(gs, M.route);
        if (l + 1 < M.lv.size()) gridWalk(gs, gs.m->plan.exitWay, M.route);
        else if (gs.L.boss >= 1) gridWalk(gs, gs.m->plan.ways[(size_t)gs.L.boss - 1], M.route);
    }
    return M;
}
const GridSite* gridSite(uint32_t seed, int kind, int index) {
    { const MegaSite& M = megaSite(seed); if (M.ok && M.kind == kind && M.index == index) return &M.lv[0]; }     // the mega dungeon takes the area before any map
    static std::map<std::tuple<uint32_t, int, int>, GridSite> cache;
    const auto key = std::make_tuple(seed, kind, index);
    auto it = cache.find(key);
    if (it != cache.end()) return &it->second;
    GridSite& gs = cache[key];
    gs.kind = kind; gs.index = index;
    const worldgen::UserMap* m = worldgen::userMapFor(kind, index + 1);
    if (!m || !m->isGrid) { gs.why = "no map"; return &gs; }
    gs.m = m;
    if (!gridFitTop(seed, kind, index, gs)) {
        static std::vector<std::string> told;
        if (std::find(told.begin(), told.end(), m->file) == told.end()) { told.push_back(m->file); printf("[maps] %s is not used: %s\n", m->file.c_str(), gs.why.c_str()); }
        return &gs;
    }
    gridLayout(seed, gs);
    gs.ok = true;
    return &gs;
}
// The cave parts of the maps: hollows of the cave kind, so their walls are living rock and wander.
void buildGridCaves() {
    std::vector<const GridSite*> all;
    const MegaSite& M = megaSite(gPlan.seed);
    for (int kind = 0; kind < worldgen::MK_COUNT; ++kind) for (int index = 0; index < 64; ++index) {
        if (!worldgen::userMapFor(kind, index + 1) && !(M.ok && M.kind == kind && M.index == index)) continue;
        const GridSite* gp = gridSite(gPlan.seed, kind, index);
        if (gp->ok) all.push_back(gp);
    }
    if (M.ok) for (size_t l = 1; l < M.lv.size(); ++l) all.push_back(&M.lv[l]);
    for (const GridSite* gp : all) {
        const GridSite& gs = *gp; const worldgen::GridMap& g = gs.m->grid; const int kind = gs.kind, index = gs.index + gs.megaLevel * 131;
        noise::Rng rng(gPlan.seed ^ 0x6A1D5u ^ ((uint32_t)(index + kind * 97) * 0x9E3779B9u));
        std::vector<uint8_t> done((size_t)(g.W * g.H), 0);
        auto cave = [&](int x, int y) { return gs.reached(x, y) && g.at(x, y) == worldgen::GC_CAVE && !done[(size_t)(y * g.W + x)]; };
        for (int n = 3; n >= 1; --n) for (int y = 0; y + n <= g.H; ++y) for (int x = 0; x + n <= g.W; ++x) {
            bool all = true; const float fy = cave(x, y) ? gs.floorY(x, y) : 0;
            for (int b = 0; b < n && all; ++b) for (int a = 0; a < n && all; ++a) all = cave(x + a, y + b) && gs.floorY(x + a, y + b) == fy;
            if (!all) continue;
            for (int b = 0; b < n; ++b) for (int a = 0; a < n; ++a) done[(size_t)((y + b) * g.W + x + a)] = 1;
            const vec2 q = gs.world(gs.S((float)x + (float)n * 0.5f, (float)y + (float)n * 0.5f));
            const float rh = gs.cs * (n == 3 ? 2.05f : n == 2 ? 1.5f : 0.9f) * rng.range(0.95f, 1.1f), ry = (n == 3 ? 2.5f : n == 2 ? 2.1f : 1.8f) * rng.range(0.95f, 1.1f);
            addChamber(vec3(q.x, gs.base + fy + 0.55f * ry, q.y), vec3(rh, ry, rh));
        }
    }
}
// The hall, the long stair and the map itself, in the frame the Kit is set to (gs.origin, gs.dir, gs.base).
// The caller builds the area's own way into the hall, before (its stone) and after (its hollows).
void buildGridBody(Kit& k, WorldInfo& info, const GridSite& gs, uint32_t seed) {
    const worldgen::GridMap& g = gs.m->grid; const worldgen::GridPlan& P = gs.m->plan;
    const int index = gs.index + gs.kind * 101 + gs.megaLevel * 1009;
    const float T = 0.4f, CH = kGridCH, cs = gs.cs, hv = gs.hallC.y;
    const int flights = (int)std::ceil(gs.drop / 3.4f); const float fd = gs.drop / (float)flights, fr = fd * 1.5f;
    const float uTop = gs.stairTop(), uFoot = gs.stairFoot();
    const vec2 h0 = gs.hallC - gs.hallHalf, h1 = gs.hallC + gs.hallHalf;
    if (!gs.child) k.box(gs.wall, 0, h0.x - T, gs.hallY - T, h0.y - T, h1.x + T, gs.hallY + gs.hallH + T, h1.y + T);
    for (int f = 0; f < flights; ++f) { const float u0 = uTop - (float)f * fr, yhi = gs.hallY - (float)f * fd; k.box(gs.wall, 0, u0 - fr - T, yhi - fd - T, hv - 1 - T, u0 + T, yhi + CH + T, hv + 1 + T); }
    k.box(gs.wall, 0, uFoot - 1.f - T, gs.y0 - T, hv - 1 - T, uFoot + T, gs.y0 + CH + T, hv + 1 + T);
    // the map: the stone its worked parts are cut from
    struct Run { vec2 a, b; float y; };
    std::vector<Run> runs;
    auto worked = [&](int x, int y) { return gs.reached(x, y) && g.at(x, y) == worldgen::GC_FLOOR; };
    auto isStair = [&](int x, int y) { return worldgen::gridStairDir(g.featAt(x, y)) >= 0; };
    for (int y = 0; y < g.H; ++y) for (int x = 0; x < g.W;) {
        if (!worked(x, y) || isStair(x, y)) { ++x; continue; }
        int x1 = x + 1; const float fy = gs.floorY(x, y);
        while (x1 < g.W && worked(x1, y) && !isStair(x1, y) && gs.floorY(x1, y) == fy) ++x1;
        const vec2 a = gs.S((float)x, (float)y), b = gs.S((float)x1, (float)y + 1.f);
        runs.push_back({ min(a, b), max(a, b), fy });
        x = x1;
    }
    for (const Run& r : runs) k.box(gs.wall, 0, r.a.x - T, r.y - T, r.a.y - T, r.b.x + T, r.y + CH + T, r.b.y + T);
    for (int y = 0; y < g.H; ++y) for (int x = 0; x < g.W; ++x) if (gs.reached(x, y) && isStair(x, y)) {
        const vec2 a = gs.S((float)x, (float)y), b = gs.S((float)x + 1.f, (float)y + 1.f), lo = min(a, b), hi = max(a, b); const float fy = gs.floorY(x, y);
        k.box(gs.wall, 0, lo.x - T, fy - kGridFlight - T, lo.y - T, hi.x + T, fy + CH + T, hi.y + T);
    }
    // floors
    if (!gs.child) k.box(gs.floorStyle, 0, h0.x, gs.hallY - 0.2f, h0.y, h1.x, gs.hallY, h1.y);
    k.box(gs.floorStyle, 0, uFoot - 1.f, gs.y0 - 0.2f, hv - 1, uFoot, gs.y0, hv + 1);
    for (const Run& r : runs) k.box(gs.floorStyle, 0, r.a.x, r.y - 0.2f, r.a.y, r.b.x, r.y, r.b.y);
    // hollows
    k.air(h0.x, gs.hallY, h0.y, h1.x, gs.hallY + gs.hallH, h1.y);
    for (int f = 0; f < flights; ++f) {
        const float u0 = uTop - (float)f * fr, yhi = gs.hallY - (float)f * fd;
        k.air(u0 - fr, yhi - fd, hv - 1, u0, yhi + CH, hv + 1);
        k.stairs(u0 - fr, yhi - fd, hv - 1, u0, yhi, hv + 1, 0, gs.stairLook);
        k.sconce(u0 - 0.6f, yhi + 1.6f, hv - 0.94f, 0.6f);
    }
    k.air(uFoot - 1.f - 0.3f, gs.y0, hv - 1, uFoot, gs.y0 + CH, hv + 1);
    if (gs.kind == worldgen::MK_CAVE) k.air(h1.x - 0.1f, gs.hallY, hv - 1.f, h1.x + T + 1.2f, gs.hallY + 2.4f, hv + 1.f, 1);      // the stair head opens into the chamber
    for (const Run& r : runs) k.air(r.a.x, r.y, r.a.y, r.b.x, r.y + CH, r.b.y);
    for (int y = 0; y < g.H; ++y) for (int x = 0; x < g.W; ++x) if (gs.reached(x, y) && isStair(x, y)) {
        const vec2 a = gs.S((float)x, (float)y), b = gs.S((float)x + 1.f, (float)y + 1.f), lo = min(a, b), hi = max(a, b); const float fy = gs.floorY(x, y);
        k.air(lo.x, fy - kGridFlight, lo.y, hi.x, fy + CH, hi.y);
        k.stairs(lo.x, fy - kGridFlight, lo.y, hi.x, fy, hi.y, gs.sheetDir(worldgen::gridStairDir(g.featAt(x, y)) ^ 1), gs.stairLook);
    }
    // edges: walls and doors between squares, the mouths of the caves, and walls where floors of two heights meet
    auto edgeBox = [&](int x, int y, int d, float halfLen, float halfThick, vec2& lo, vec2& hi) {       // the edge of square (x, y) toward d
        const float mx = (float)x + 0.5f + 0.5f * (float)worldgen::gridDx(d), my = (float)y + 0.5f + 0.5f * (float)worldgen::gridDy(d);
        const vec2 c = gs.S(mx, my); const int sd = gs.sheetDir(d);
        const vec2 h = sd < 2 ? vec2(halfThick, halfLen) : vec2(halfLen, halfThick);
        lo = c - h; hi = c + h;
    };
    auto seam = [&](int x, int y, int d) { for (const glm::ivec3& s : P.seams) if (s.x == x && s.y == y && s.z == d) return true; return false; };
    int doorCount = 0;
    for (int y = 0; y < g.H; ++y) for (int x = 0; x < g.W; ++x) for (int d = 0; d < 4; d += 2) {
        const int a = x + worldgen::gridDx(d), b = y + worldgen::gridDy(d);
        if (!gs.reached(x, y) || !gs.reached(a, b)) continue;
        const uint8_t e = g.edge(x, y, d);
        const float f0 = gs.floorY(x, y) - (isStair(x, y) ? kGridFlight : 0.f), f1 = gs.floorY(a, b) - (isStair(a, b) ? kGridFlight : 0.f);
        const float lo_y = std::min(f0, f1), hi_y = std::max(gs.floorY(x, y), gs.floorY(a, b)) + CH;
        vec2 lo, hi;
        if (e == worldgen::GE_WALL || seam(x, y, d)) { edgeBox(x, y, d, cs * 0.5f + 0.12f, 0.12f, lo, hi); k.box(gs.wall, 0, lo.x, lo_y, lo.y, hi.x, hi_y, hi.y); continue; }
        if (e == worldgen::GE_DOOR) {
            edgeBox(x, y, d, cs * 0.5f + 0.12f, 0.15f, lo, hi); k.box(gs.wall, 0, lo.x, lo_y, lo.y, hi.x, hi_y, hi.y);
            const float fy = std::max(f0, f1), DH = WorldInfo::kDoorHeight, DT = WorldInfo::kDoorThick * 0.5f;
            edgeBox(x, y, d, 0.5f, 0.2f, lo, hi); k.air(lo.x, fy, lo.y, hi.x, fy + DH, hi.y);
            // the door itself: planks that fill the doorway, an iron plate where the lock is
            const bool locked = worldgen::gridDoorLocked(seed ^ (uint32_t)(index * 7919), doorCount++);
            const bool spansV = gs.sheetDir(d) < 2;              // the passage runs along u, so the leaf spans v
            edgeBox(x, y, d, 0.5f, 0.05f, lo, hi); k.box(BS_DOOR, 0, lo.x, fy, lo.y, hi.x, fy + DH, hi.y);
            { const vec2 c = (lo + hi) * 0.5f; const vec2 off = spansV ? vec2(0, 0.32f) : vec2(0.32f, 0), th = spansV ? vec2(DT - 0.02f, 0.07f) : vec2(0.07f, DT - 0.02f);
              k.box(BS_PLAIN, locked ? Mat::Iron : Mat::Plank, c.x + off.x - th.x, fy + 0.95f, c.y + off.y - th.y, c.x + off.x + th.x, fy + (locked ? 1.2f : 1.05f), c.y + off.y + th.y);
              info.doors.push_back(k.M(c.x, fy, c.y)); info.doors.push_back(vec3(spansV ? 1.f : 0.f, locked ? 1.f : 0.f, 0.5f)); }
            continue;
        }
        const bool c0 = g.at(x, y) == worldgen::GC_CAVE, c1 = g.at(a, b) == worldgen::GC_CAVE;
        if (c0 != c1) { edgeBox(x, y, d, cs * 0.5f - 0.1f, 0.75f, lo, hi); k.air(lo.x, std::max(f0, f1), lo.y, hi.x, std::max(f0, f1) + 2.3f, hi.y); }      // out of the masonry into the cave
    }
    // pillars, marked spots, light
    for (int y = 0; y < g.H; ++y) for (int x = 0; x < g.W; ++x) {
        if (!gs.reached(x, y)) continue;
        const vec2 c = gs.S((float)x + 0.5f, (float)y + 0.5f); const float fy = gs.floorY(x, y);
        const uint8_t f = g.featAt(x, y);
        if (f == worldgen::GF_PILLAR) k.cyl(CS_DPILLAR, 0, c.x, fy, c.y, 0.3f, CH);
        if (f == worldgen::GF_MARK) k.brazier(c.x, fy, c.y, 0.35f, 0.9f, 1.1f);
        if (g.corner[(size_t)(y * (g.W + 1) + x)] && gs.reached(x - 1, y) && gs.reached(x, y - 1) && gs.reached(x - 1, y - 1)) { const vec2 q = gs.S((float)x, (float)y); k.cyl(CS_DPILLAR, 0, q.x, fy, q.y, 0.3f, CH); }
        if (f || isStair(x, y) || noise::hash3i(x, y, (int)seed, 0x70C4u) % 9u != 0) continue;
        for (int d = 0; d < 4; ++d) {
            if (g.floor(x + worldgen::gridDx(d), y + worldgen::gridDy(d))) continue;
            const vec2 q = gs.S((float)x + 0.5f + 0.42f * (float)worldgen::gridDx(d), (float)y + 0.5f + 0.42f * (float)worldgen::gridDy(d));
            if (g.at(x, y) == worldgen::GC_CAVE) info.lights.push_back({ k.M(c.x, fy + 1.6f, c.y), kTorchLight * 0.5f });      // a glow in the caves, no bracket in living rock
            else k.sconce(q.x, fy + 1.5f, q.y, 0.7f);
            break;
        }
    }
}
bool gridOk(int kind, int index) { return gridSite(gPlan.seed, kind, index)->ok; }
std::string gridName(int kind, int index) { return gridSite(gPlan.seed, kind, index)->L.name; }
// A map drawn by hand under an area that has no rolled rooms of its own (the castle, a mine, a cave system): the caller
// builds the way to the hall, this the hall, the stair and the map. wayIn: where the area is entered, meters.
void buildGridArea(Kit& k, WorldInfo& info, uint32_t seed, const GridSite& gs, int siteKind, vec3 wayIn) {
    BuiltSite bs;
    bs.L = gs.L; bs.inst = gs.index; bs.grid = true; bs.route = gs.route;
    bs.origin = gs.origin; bs.dir = gs.dir; bs.y1 = gs.hallY; bs.yw = gs.base; bs.first = gs.child ? 1 : 0;       // a lower level's hall is the exit square of the level above
    bs.room.assign(bs.L.rooms.size(), -1);
    bs.site = addSite(info, bs.L, siteKind, wayIn);
    buildGridBody(k, info, gs, seed);
    buildSiteRooms(k, info, bs, gs.child ? 1 : 2, ES_DUNGEON, seed);
    gBuilt.push_back(bs);
    printf("  %s %d: %s, from the map %s: %d squares, %zu rooms, %.0f m below its hall\n", worldgen::mapKindName(gs.kind), gs.index + 1, bs.L.name.c_str(), gs.m->file.c_str(), gs.m->plan.reached, gs.m->plan.rooms.size(), gs.drop);
}
// The levels of the mega dungeon below its first: called once every area is built. Each is a site of its own.
void buildMegaLower(WorldInfo& info, uint32_t seed) {
    const MegaSite& M = megaSite(seed);
    if (!M.ok) return;
    for (size_t l = 1; l < M.lv.size(); ++l) {
        const GridSite& gs = M.lv[l];
        noise::Rng rng(seed ^ 0x4D3A11u ^ ((uint32_t)l * 0x9E3779B9u));
        Kit k(info, rng); k.frame(gs.origin, gs.dir, gs.base);
        buildGridArea(k, info, seed, gs, ES_DUNGEON, k.M(0, gs.hallY, 0));
    }
    std::vector<vec3>& rt = info.siteRoads;                       // a test walk (VX_BOT_SITE=50) from the first hall to the bottom
    rt.push_back(vec3(WorldInfo::kRoadMark, 50.f, 0));
    for (const vec3& q : M.route) rt.push_back(q);
    const GridSite& top = M.lv[0];
    const vec2 h = top.world(top.hallC);
    printf("  mega dungeon: %s under %s %d, %zu levels, first hall at (%.0f, %.1f, %.0f), deepest floor %.0f m below it\n", M.md->name.c_str(), worldgen::mapKindName(M.kind), M.index + 1, M.lv.size(),
           h.x, top.base + top.hallY + kLift, h.y, top.hallY - (M.lv.back().y0 + (float)M.lv.back().m->plan.hMin));
}
// The caves drawn by hand: called once the rolled caves are registered.
void buildGridCaveSites(WorldInfo& info, uint32_t seed) {
    for (size_t i = 0; i < gPlan.caves.size(); ++i) {
        const GridSite* gs = gridSite(seed, worldgen::MK_CAVE, (int)i);
        if (!gs->ok) continue;
        noise::Rng rng(seed ^ 0x6A4D11u ^ ((uint32_t)i * 0x9E3779B9u));
        Kit k(info, rng); k.frame(gs->origin, gs->dir, gs->base);
        buildGridArea(k, info, seed, *gs, ES_CAVE, vec3(gs->origin.x, gs->hallY, gs->origin.y));
    }
}
// The castle's: a stair in the floor of the keep's hall.
void buildGridCastle(WorldInfo& info, uint32_t seed) {
    const GridSite* gs = gridSite(seed, worldgen::MK_CASTLE, 0);
    if (!gs->ok) return;
    noise::Rng rng(seed ^ 0xCA5711u);
    Kit k(info, rng); k.frame(gs->origin, gs->dir, gs->base);
    const float T = 0.4f, top = 2.6f, foot = top + kUnderY * 1.5f;
    k.box(BS_DUNGEON, 0, foot - T, kUnderY - T, -T, top + 0.2f, -0.3f, 2.f + T);
    buildGridArea(k, info, seed, *gs, ES_DUNGEON, k.M(3.2f, 0, 1.f));
    k.air(foot, kUnderY, 0, top, -0.3f, 2.f);
    k.air(-1.4f, -0.4f, 0, top, 0.02f, 2.f);
    k.stairs(foot, kUnderY, 0, top, 0, 2.f, 0, 1);
    k.sconce(-3.f, kUnderY + 3.f, 0.06f, 0.6f);
    std::vector<vec3>& rt = info.siteRoads;                       // a test walk (VX_BOT_SITE=30) from the keep's door
    rt.push_back(vec3(WorldInfo::kRoadMark, 30.f, 0));
    const float cv = gs->origin.y > castleKeepMid(seed).y ? -1.2f : 3.2f;      // the middle of the keep, across the frame
    const float far = cv + (cv < 0 ? -1.6f : 1.6f);                            // round the table by the side away from the stair, to the stair's top by the hearth
    rt.push_back(k.M(-9.f, 0, cv)); rt.push_back(k.M(-2.7f, 0, cv)); rt.push_back(k.M(-2.6f, 0, far)); rt.push_back(k.M(2.35f, 0, far)); rt.push_back(k.M(2.35f, 0, cv));
    rt.push_back(k.M(2.95f, 0, 1.f)); rt.push_back(k.M(2.3f, 0, 1.f)); rt.push_back(k.M(foot + 0.3f, kUnderY, 1.f));
    for (const vec3& q : gs->route) rt.push_back(q);
}
void buildGridDungeon(WorldInfo& info, uint32_t seed, noise::Rng& rng, int index, const GridSite& gs) {
    const worldgen::GridPlan& P = gs.m->plan;
    BuiltSite bs;
    bs.L = gs.L; bs.inst = index; bs.grid = true; bs.route = gs.route;
    bs.origin = kAbbey; bs.dir = 0; bs.y1 = kDun1; bs.first = 0;
    bs.room.assign(bs.L.rooms.size(), -1);
    bs.site = addSite(info, bs.L, ES_DUNGEON, vec3(kAbbey.x + 8.f, kAbbeyY, kAbbey.y));
    Kit k(info, rng);
    k.frame(kAbbey, 0, 0.f);
    const float T = 0.4f, ay = kAbbeyY;
    k.box(BS_DUNGEON, 0, 1.0f - T, kDun1 - T, -1 - T, 7.9f + T, ay, 1 + T);          // the stair from the abbey floor
    buildGridBody(k, info, gs, seed);
    k.air(1.0f, kDun1, -1, 7.9f, ay + 3.2f, 1);
    k.stairs(1.0f, kDun1, -1, 7.9f, ay, 1, 0, 1);
    buildSiteRooms(k, info, bs, 1, ES_DUNGEON, seed);
    // a low wall round the stairwell in the abbey floor (open at the top of the steps)
    k.box(BS_MASON, 0, 0.6f, ay, -1.4f, 7.2f, ay + 0.55f, -1.0f); k.box(BS_MASON, 0, 0.6f, ay, 1.0f, 7.2f, ay + 0.55f, 1.4f); k.box(BS_MASON, 0, 0.6f, ay, -1.4f, 1.0f, ay + 0.55f, 1.4f);
    k.sconce(4.f, kDun1 + 3.6f, -0.94f, 0.6f);
    if (index == 0) gAbbeyBuilt = (int)gBuilt.size();
    gAbbeyBuilts.push_back((int)gBuilt.size());
    gBuilt.push_back(bs);
    printf("  the abbey's dungeon: %s, from the map %s: %d squares, %zu rooms, %.0f m below the hall\n", bs.L.name.c_str(), gs.m->file.c_str(), P.reached, P.rooms.size(), gs.drop);
}

SiteLayout rollAbbey(uint32_t seed, int index = 0) {
    SiteSpec s = abbeySpec();
    s.type = (noise::hash3i((int)seed, 3 + index * 11, 5, 0xD6u) % 3u) == 0 ? worldgen::ST_TOMB : worldgen::ST_RUINS;
    if (const char* e = getenv("VX_SITE_SIZE")) s.size = clamp(atoi(e), 0, 2);
    if (const GridSite* ms = gridSite(seed, worldgen::MK_DUNGEON, index); ms->ok && ms->mega) return ms->L;      // the mega dungeon lies under this abbey
    if (const worldgen::UserMap* m = worldgen::userMapFor(index + 1)) {      // a map drawn by hand takes the place of the dice
        SiteLayout L; std::string err;
        if (m->isGrid) { const GridSite* gs = gridSite(seed, worldgen::MK_DUNGEON, index); if (gs->ok) return gs->L; return worldgen::rollSite(seed, siteId(1, index), s); }
        else if (worldgen::parseSiteMap(m->text, s, seed, L, err)) return L;
        static std::vector<std::string> told;
        if (std::find(told.begin(), told.end(), m->file) == told.end()) { told.push_back(m->file); printf("[maps] %s is not used: %s\n", m->file.c_str(), err.c_str()); }
    }
    return worldgen::rollSite(seed, siteId(1, index), s);
}
void buildAbbeyDungeon(WorldInfo& info, uint32_t seed, noise::Rng& rng, int index) {
    if (const GridSite* gs = gridSite(seed, worldgen::MK_DUNGEON, index); gs->ok) { buildGridDungeon(info, seed, rng, index, *gs); return; }
    BuiltSite bs;
    bs.L = rollAbbey(seed, index); bs.inst = index;
    bs.origin = kAbbey; bs.dir = 0; bs.y1 = kDun1; bs.first = 0;
    bs.room.assign(bs.L.rooms.size(), -1);
    bs.site = addSite(info, bs.L, ES_DUNGEON, vec3(kAbbey.x + 8.f, kAbbeyY, kAbbey.y));
    Kit k(info, rng);
    k.frame(kAbbey, 0, 0.f);
    // the stair from the abbey floor down to the first hall
    const float T = 0.4f, ay = kAbbeyY;
    k.box(BS_DUNGEON, 0, 1.0f - T, kDun1 - T, -1 - T, 7.9f + T, ay, 1 + T);
    buildSiteRooms(k, info, bs, 1, ES_DUNGEON, seed);
    k.air(1.0f, kDun1, -1, 7.9f, ay + 3.2f, 1);
    k.stairs(1.0f, kDun1, -1, 7.9f, ay, 1, 0, 1);
    // a low wall round the stairwell in the abbey floor (open at the top of the steps)
    k.box(BS_MASON, 0, 0.6f, ay, -1.4f, 7.2f, ay + 0.55f, -1.0f); k.box(BS_MASON, 0, 0.6f, ay, 1.0f, 7.2f, ay + 0.55f, 1.4f); k.box(BS_MASON, 0, 0.6f, ay, -1.4f, 1.0f, ay + 0.55f, 1.4f);
    k.sconce(4.f, kDun1 + 3.6f, -0.94f, 0.6f);
    if (index == 0) gAbbeyBuilt = (int)gBuilt.size();
    gAbbeyBuilts.push_back((int)gBuilt.size());
    gBuilt.push_back(bs);
    printf("  the abbey's dungeon: %s (%s %s, %s): %zu rooms on %d levels\n", bs.L.name.c_str(), worldgen::sizeName(bs.L.size), worldgen::typeName(bs.L.type), worldgen::dangerName(bs.L.danger), bs.L.rooms.size(), bs.L.levels);
}

// ---------------------------------------------------------------------------
// The caves
// ---------------------------------------------------------------------------
void registerCaves(WorldInfo& info) {
    if (gCaveLayout.rooms.empty()) return;
    BuiltSite bs;
    bs.L = gCaveLayout; bs.cave = true; bs.first = 0; bs.inst = gCaveNow;
    bs.room.assign(bs.L.rooms.size(), -1);
    bs.site = addSite(info, bs.L, ES_CAVE, vec3(kEntrance.x, kEntrance.y, kEntrance.z));
    for (size_t i = 0; i < bs.L.rooms.size(); ++i) {
        const SiteRoom& r = bs.L.rooms[i];
        vec3 c = caveW(r.c.x, kCaveY + r.y, r.c.y);
        const float floor = c.y - 0.55f * r.height;
        bs.room[i] = addRoom(info, bs.site, r, vec3(c.x, floor + 0.25f, c.z), vec2(std::max(r.half.x, r.half.y)), r.height * 1.55f, r.level, ES_CAVE, RF_CAVE | (i == 0 ? RF_ENTRANCE : 0));
    }
    for (size_t i = 0; i < bs.L.rooms.size(); ++i) {                 // a fall or a pool that found no place becomes the next thing on its table
        const SiteRoom& r = bs.L.rooms[i]; RoomInfo& out = info.rooms[(size_t)bs.room[i]];
        const int d = detailOf(r, 0);
        bool pit = false;
        for (const CavePit& p : gCavePits) if (p.room == (int)i) { pit = true; out.feature = p.c; out.featureHalf = vec2(p.water ? 2.3f : 1.9f); }
        if (!pit && r.type == RT_MINOR && d == 0) out.a = 4;
        if (!pit && r.type == RT_MAJOR && (d == 0 || d == 4)) out.a = 3;
    }
    gCaveBuilt = (int)gBuilt.size();
    gBuilt.push_back(bs);
    printf("  the caves: %s (%s, %s): %zu chambers on %d levels\n", bs.L.name.c_str(), worldgen::sizeName(bs.L.size), worldgen::dangerName(bs.L.danger), bs.L.rooms.size(), bs.L.levels);
}

// ---------------------------------------------------------------------------
// Towers: the dice that fall on the tower are its floors, the rest are rooms under it
// ---------------------------------------------------------------------------
int gBlockWhy[8] = {0};
bool towerLandBlocked(const worldgen::TowerSite& t, vec2 w, float rad) {
    const worldgen::Plan& P = gPlan;
    if (getenv("VX_SITE_DEBUG")) {
        if (P.island > 0 && P.coast(w.x, w.y) < 30.f) ++gBlockWhy[0];
        if (P.riverDist(w) < 9.f + rad || P.lakeDist(w.x, w.y) < 9.f + rad) ++gBlockWhy[1];
        if (P.castleBox(w.x, w.y) < 20.f + rad || P.townBox(w.x, w.y) < 10.f + rad) ++gBlockWhy[2];
        if (length(w - P.hillNear(w)) < 62.f) ++gBlockWhy[3];
        if (terrainHeight(w.x, w.y) < t.baseY - 1.2f) ++gBlockWhy[4];
        for (const worldgen::TowerSite& o : P.towers) if (&o != &t && length(w - o.c) < 34.f) ++gBlockWhy[5];
        ++gBlockWhy[7];
    }
    if (w.x < 3.f + rad || w.y < 3.f + rad || w.x > P.sizeX - 3.f - rad || w.y > P.sizeZ - 3.f - rad) return true;
    if (P.island > 0 && P.coast(w.x, w.y) < 30.f) return true;
    if (P.riverDist(w) < 9.f + rad || P.lakeDist(w.x, w.y) < 9.f + rad) return true;
    if (P.castleBox(w.x, w.y) < 20.f + rad || P.townBox(w.x, w.y) < 10.f + rad) return true;
    if (length(w - P.hillNear(w)) < 62.f) return true;
    for (vec2 ab : P.abbeys) { vec2 d = w - ab; if (d.x > -32.f - rad && d.x < 54.f + rad && d.y > -22.f - rad && d.y < 29.f + rad) return true; }
    if (P.cityAt(w, 12.f + rad) >= 0) return true;
    for (const worldgen::TowerSite& o : P.towers) if (&o != &t && length(w - o.c) < 34.f) return true;
    // the ground must not fall away: the rooms lie only a few meters under the tower's foot
    if (terrainHeight(w.x, w.y) < t.baseY - 1.9f) return true;
    return false;
}
SiteLayout rollTower(uint32_t seed, int index, const worldgen::TowerSite& t, int floors) {
    SiteSpec s;
    s.kind = worldgen::SK_TOWER; s.type = worldgen::ST_RUINS;
    s.towerFloors = floors;
    const float Ri = t.kind == 1 ? 4.6f : (t.kind == 2 ? 3.5f : 4.3f);
    s.towerHalf = vec2(Ri);
    s.lo = vec2(-26, -26); s.hi = vec2(26, 26);
    s.entry = vec2(-9.5f, 1.f); s.entryHalf = vec2(4.f, 3.5f);   // the room at the foot of the stair from the ground floor
    s.keepOut.push_back({ vec2(-5.5f, -0.4f), vec2(3.f, 2.4f) });
    s.drop = 3.4f; s.topHeight = 2.8f;
    s.nameMask = worldgen::nameMaskFor(s.kind);
    vec2 U = worldgen::Plan::dirVec(t.dir), V(-U.y, U.x), c = t.c;
    const worldgen::TowerSite* tp = &t;
    s.blocked = [=](vec2 q, float rad) { return towerLandBlocked(*tp, c + U * q.x + V * q.y, rad); };
    if (const char* e = getenv("VX_SITE_SIZE")) s.size = clamp(atoi(e), 0, 2);
    return worldgen::rollSite(seed, 16u + (uint32_t)index, s);
}
vec2 castleStairSpot(uint32_t seed);
vec2 castleKeepMid(uint32_t seed);
bool gridAnchor(uint32_t seed, int kind, int index, int turn, GridSite& gs) {
    const worldgen::Plan& P = gPlan;
    if (index < 0) return false;
    if (kind == worldgen::MK_CAVE) {                            // a stair head in the far wall of the first chamber, turned the way that has room
        if (index >= (int)P.caves.size()) return false;
        const worldgen::CaveSite& c = P.caves[(size_t)index];
        const worldgen::SiteLayout L = rollCaves(seed, index);
        if (L.rooms.empty()) return false;
        const worldgen::SiteRoom& r = L.rooms[0];
        const vec2 want = c.dir(normalize(r.c - vec2(-7, -4)));                 // away from the mouth
        int order[4] = { 0, 1, 2, 3 };
        std::sort(order, order + 4, [&](int a, int b) { return dot(-worldgen::Plan::dirVec(a), want) > dot(-worldgen::Plan::dirVec(b), want); });
        const float R = std::min(r.half.x, r.half.y);
        gs.origin = c.toWorld(r.c); gs.dir = order[turn]; gs.base = 0;
        gs.hallC = vec2(-(R - 0.5f), 0); gs.hallHalf = vec2(1.5f, 1.5f); gs.hallY = kCaveY + r.y - 0.55f * r.height + 0.3f; gs.hallH = 2.8f;
        return true;
    }
    if (turn > 0) return false;
    if (kind == worldgen::MK_CASTLE) {                          // a stair in the floor of the keep's hall, a hall under the yard
        if (index > 0) return false;
        gs.origin = castleStairSpot(seed); gs.dir = 0; gs.base = kYardY;
        gs.hallC = vec2(-9.5f, 1.f); gs.hallHalf = vec2(4.f, 3.5f); gs.hallY = kUnderY; gs.hallH = 3.f;
        return true;
    }
    if (kind == worldgen::MK_MINE) {                            // the gate hall, the stair from its far end
        if (index >= (int)P.cities.size()) return false;
        const worldgen::CitySite& c = P.cities[(size_t)index];
        gs.origin = c.gate - worldgen::Plan::dirVec(c.gateDir) * 44.f; gs.dir = c.gateDir; gs.base = 0;
        gs.hallC = vec2(22.f, 0); gs.hallHalf = vec2(12.f, 9.f); gs.hallY = worldgen::kGateY; gs.hallH = 10.f;
        return true;
    }
    if (kind == worldgen::MK_DUNGEON) {
        if (index >= (int)P.abbeys.size()) return false;
        gs.origin = P.abbeys[(size_t)index]; gs.dir = 0; gs.base = 0;
        gs.hallC = vec2(-3.5f, 0); gs.hallHalf = vec2(4.5f, 4.f); gs.hallY = kDun1; gs.hallH = 3.f;
        return true;
    }
    if (kind == worldgen::MK_TOWER) {
        if (index >= (int)P.towers.size()) return false;
        const worldgen::TowerSite& t = P.towers[(size_t)index];
        gs.origin = t.c; gs.dir = t.dir; gs.base = t.baseY;
        gs.hallC = vec2(-9.5f, 1.f); gs.hallHalf = vec2(4.f, 3.5f); gs.hallY = kUnderY; gs.hallH = 3.f;      // at the foot of the stair from the ground floor
        return true;
    }
    return false;
}
// Called by buildTowers for each tower once its walls and floors stand. F: its floors; Ri: half the width inside.
int buildTowerSite(Kit& k, WorldInfo& info, uint32_t seed, int index, const worldgen::TowerSite& t, int F, float FH, float Ri, const std::vector<vec3>& floorSpots) {
    BuiltSite bs;
    const GridSite* gsp = gridSite(seed, worldgen::MK_TOWER, index);
    const bool grid = gsp->ok;
    bs.L = rollTower(seed, index, t, F);
    if (bs.L.rooms.empty() || grid) {                                   // no room under this tower for what the dice asked: its floors alone
        SiteSpec s; s.kind = worldgen::SK_TOWER; s.type = worldgen::ST_RUINS; s.size = worldgen::SZ_SMALL; s.towerFloors = 5; s.towerHalf = vec2(Ri); s.nameMask = worldgen::nameMaskFor(s.kind);
        bs.L = worldgen::rollSite(seed, 16u + (uint32_t)index, s);
        bs.L.rooms.resize((size_t)std::min(F, 5)); bs.L.links.resize(bs.L.rooms.size() - 1);
        bs.L.boss = std::min(bs.L.boss, (int)bs.L.rooms.size() - 1);
        for (size_t i = 0; i < bs.L.rooms.size(); ++i) bs.L.rooms[i].objective = (int)i == bs.L.boss;
    }
    bs.origin = t.c; bs.dir = t.dir; bs.first = std::min(F, (int)bs.L.rooms.size());
    if (grid) {                                                 // a map drawn by hand lies under this tower: its floors, then the hall and the map's rooms
        const int n0 = (int)bs.L.rooms.size();
        for (const SiteRoom& r : gsp->L.rooms) bs.L.rooms.push_back(r);
        for (SiteLink l : gsp->L.links) { l.a += n0; l.b += n0; bs.L.links.push_back(l); }
        for (size_t i = 0; i < bs.L.rooms.size(); ++i) bs.L.rooms[i].objective = (int)i == n0 + gsp->L.boss;
        if (bs.L.boss < n0 && bs.L.rooms[(size_t)bs.L.boss].type == RT_BOSS) bs.L.rooms[(size_t)bs.L.boss].type = RT_SOLO;
        bs.L.boss = n0 + gsp->L.boss; bs.L.name = gsp->L.name; bs.L.size = gsp->L.size; bs.L.levels = gsp->L.levels;
        bs.grid = true; bs.route = gsp->route;
    }
    bs.y1 = kUnderY; bs.yw = t.baseY;                           // the kit's frame stands on the tower's foot
    bs.room.assign(bs.L.rooms.size(), -1);
    bs.L.levels += bs.first;
    bs.site = addSite(info, bs.L, ES_TOWER, k.M(Ri + 1.5f, 0, 0));
    // the floors
    for (int f = 0; f < bs.first; ++f) {
        const SiteRoom& r = bs.L.rooms[(size_t)f];
        vec3 a = floorSpots[(size_t)(f * 2)], b = floorSpots[(size_t)(f * 2 + 1)];
        const int ri = addRoom(info, bs.site, r, k.M(0, f * FH, 0), vec2(Ri), FH - 0.3f, f + 1, ES_TOWER, RF_FLOOR | (f == 0 ? RF_ENTRANCE : 0));
        bs.room[(size_t)f] = ri;
        RoomInfo& out = info.rooms[(size_t)ri];
        // creatures stand where the tower's furniture leaves room, not in the stairwell
        info.encounters[(size_t)out.spot].pos = k.M(a.x, a.y + 0.05f, a.z);
        if (out.spot2 >= 0) info.encounters[(size_t)out.spot2].pos = k.M(b.x, b.y + 0.05f, b.z);
        out.feature = k.M(b.x, b.y, b.z); out.featureHalf = vec2(0.5f);
        out.chest = k.M(b.x, b.y, b.z);
        if (r.type == RT_TRAP) k.box(BS_PLAIN, Mat::Iron, b.x - 0.5f, b.y, b.z - 0.5f, b.x + 0.5f, b.y + 0.025f, b.z + 0.5f);
        if (r.type == RT_TREASURE || r.objective) {
            k.crate(b.x, b.y, b.z, 0.3f);
            k.box(BS_PLAIN, Mat::Gold, b.x - 0.24f, b.y + 0.6f, b.z - 0.24f, b.x + 0.24f, b.y + 0.66f, b.z + 0.24f);
            k.light(b.x, b.y + 1.2f, b.z, vec3(1.5f, 1.1f, 0.35f) * 0.5f);
        }
    }
    // the rooms below, and the stair down to them from the ground floor
    if (bs.first < (int)bs.L.rooms.size()) {
        const float T = 0.4f, top = 2.6f, foot = top + kUnderY * 1.5f;          // -5.5
        k.box(BS_DUNGEON, 0, foot - T, kUnderY - T, -T, top + 0.2f, -0.3f, 2.f + T);
        if (grid) buildGridBody(k, info, *gsp, seed);
        buildSiteRooms(k, info, bs, 2, ES_DUNGEON, seed);
        k.air(foot, kUnderY, 0, top, -0.3f, 2.f);
        k.air(-1.4f, -0.4f, 0, top, 0.02f, 2.f);                                  // the opening in the ground floor
        k.stairs(foot, kUnderY, 0, top, 0, 2.f, 0, 1);
        k.sconce(-3.f, kUnderY + 3.f, 0.06f, 0.6f);
        if (info.botTowerRoute.empty()) {                                         // --bot tower: the first tower with rooms below it
            int goal = bs.L.boss >= bs.first ? bs.L.boss : bs.first;
            if (bs.L.boss < bs.first) for (int i = bs.first; i < (int)bs.L.rooms.size(); ++i) if (bs.L.rooms[(size_t)i].reach > bs.L.rooms[(size_t)goal].reach) goal = i;
            std::vector<vec3>& rt = info.botTowerRoute;
            rt.push_back(k.M(std::min(3.5f, Ri - 0.5f), 0, 1.f)); rt.push_back(k.M(2.3f, 0, 1.f)); rt.push_back(k.M(foot + 0.3f, kUnderY, 1.f));
            const vec3 hall = k.M(bs.L.rooms[(size_t)bs.first].c.x, kUnderY, bs.L.rooms[(size_t)bs.first].c.y);
            rt.push_back(hall);
            const size_t n0 = rt.size();
            if (grid) { for (const vec3& q : bs.route) rt.push_back(q); }
            else sitePath(bs, bs.first, goal, rt);
            if (rt.size() > n0 && distance(rt[n0], hall) > 0.2f && distance(rt[n0], hall) > 12.f) printf("  tower route: frames disagree (%.1f %.1f %.1f) vs (%.1f %.1f %.1f)\n", rt[n0].x, rt[n0].y, rt[n0].z, hall.x, hall.y, hall.z);
        }
    }
    gBuilt.push_back(bs);
    return bs.first;
}
// How many floors a tower is built with (it may not reach above the top of the grid).
int towerFloorsBuilt(const worldgen::TowerSite& t) {
    int F = t.floors;
    while (F > 2 && t.baseY + F * 3.6f + (t.kind == 2 ? 8.f : 2.f) > 45.f) --F;
    return F;
}
