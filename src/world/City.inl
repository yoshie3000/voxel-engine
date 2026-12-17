// Included in WorldGen.cpp. The dwarven city under the mountain.
// Its frame has the origin at the gate, u running into the mountain, v to the side and y as world height:
//
//   gate -> gate hall -> the great stair (30 m down) -> the Hall of Kings (level A, across the axis)
//        -> the bridge over the chasm -> the forges
//   north end of the hall: stair down to level B -> the hall of pillars, a second bridge, the treasury
//   south end of the hall: stair down to level B, on down to level C -> the deep road, a bare span over
//   the chasm and the natural caves beyond; more caves run west from the foot of that stair.
//
// Level A counts as depth 1 for what lives there, B as 2, C and the caves as 3.

const float kCityG = worldgen::kGateY;      // the gate
const float kCityA = kCityG - 30.f;         // the Hall of Kings, the great bridge, the forges
const float kCityB = kCityA - 14.f;         // the hall of pillars, the treasury
const float kCityC = kCityB - 14.f;         // the deep road and the caves
const float kLavaY = -52.f;                 // the surface of the lava in the chasm
const float kChasmU = 136.f;                // the chasm runs along v at this u

vec3 cityM(float u, float y, float v) { vec2 w = gPlan.cityToWorld(vec2(u, v)); return vec3(w.x, y, w.y); }

struct CityCave { int type; vec3 a, b; float ra, rb; };      // in the city's frame, meters (see addTunnel / addChamber)
// The natural caves of the deepest level. Tunnel floors lie 0.62 r under their axis.
const std::vector<CityCave>& cityCaves() {
    const float C = kCityC;
    static const std::vector<CityCave> caves = {
        // east of the chasm, from the far end of the bare span
        { 0, { 144.5f, C + 1.5f, -78 }, { 158, C + 1.2f, -74 }, 2.4f, 2.6f },
        { 0, { 158, C + 1.2f, -74 }, { 166, C + 0.2f, -64 }, 2.6f, 2.4f },
        { 1, { 168, C + 1.0f, -55 }, { 10, 6.5f, 9 }, 0, 0 },                     // the mushroom cavern
        { 0, { 170, C - 0.8f, -47 }, { 174, C - 1.6f, -38 }, 2.2f, 2.0f },
        { 1, { 173, C - 0.6f, -29 }, { 8, 6, 8.5f }, 0, 0 },                      // the crystal cavern
        { 0, { 170, C - 2.6f, -22 }, { 164, C - 4.0f, -12 }, 2.0f, 2.2f },
        { 1, { 162, C - 4.0f, -4 }, { 9, 5, 8 }, 0, 0 },                          // the ember cavern, over a pool of lava
        // west of the foot of the deep stair
        { 0, { 78, C + 1.4f, -70 }, { 68, C + 1.0f, -66 }, 2.3f, 2.5f },
        { 0, { 68, C + 1.0f, -66 }, { 58, C + 0.0f, -62 }, 2.5f, 2.3f },
        { 1, { 48, C + 0.6f, -58 }, { 10, 5.5f, 8.5f }, 0, 0 },                   // the bone cavern
        { 0, { 41, C - 1.0f, -52 }, { 33, C - 2.4f, -44 }, 2.2f, 2.1f },
        { 0, { 33, C - 2.4f, -44 }, { 27, C - 3.2f, -36 }, 2.1f, 2.3f },
        { 1, { 22, C - 2.2f, -27 }, { 9, 6.5f, 9.5f }, 0, 0 },                    // the deep cavern
    };
    return caves;
}

// The caves of the city in use (Plan::useCity).
void buildCityCaves(int index) {
    if (!gPlan.city) return;
    noise::Rng rng(gPlan.seed ^ 0xC4A5Du ^ ((uint32_t)index * 0x9E3779B9u));
    // the chasm: a row of tall hollows without a floor, from far below the lava to near the surface
    for (float v = -72.f; v <= 72.01f; v += 8.f) {
        float ju = rng.range(-3.f, 3.f); float ru = rng.range(9.5f, 12.5f); float jy = rng.range(-2.f, 2.f);
        if (std::fabs(v) < 5.f || std::fabs(v - 70.f) < 5.f || std::fabs(v + 78.f) < 7.f) { ju *= 0.3f; ru = 11.5f; }      // steadier where the bridges cross
        CaveElem e{ 3, cityM(kChasmU + ju, -36.f + jy, v) * VPM, vec3(0), 0, 0 };
        vec2 r = abs(gPlan.cityU() * ru + gPlan.cityV() * 8.5f);
        e.b = vec3(r.x, 30.f, r.y) * VPM;
        e.bmin = e.a - e.b - vec3(1.0f * VPM); e.bmax = e.a + e.b + vec3(1.0f * VPM);
        gCave.push_back(e);
    }
    for (const CityCave& c : cityCaves()) {
        if (c.type == 0) addTunnel(cityM(c.a.x, c.a.y, c.a.z), cityM(c.b.x, c.b.y, c.b.z), c.ra, c.rb);
        else { vec2 r = abs(gPlan.cityU() * c.b.x + gPlan.cityV() * c.b.z); addChamber(cityM(c.a.x, c.a.y, c.a.z), vec3(r.x, c.b.y, r.y)); }
    }
}

// Builds the city in use (Plan::useCity). The land's two mines share one plan of halls; each lies under its own mountain.
void buildCity(WorldInfo& info, uint32_t seed, int index) {
    if (!gPlan.city) return;
    noise::Rng rng(seed ^ 0xD3A2F5u ^ ((uint32_t)index * 0x9E3779B9u));
    Kit k(info, rng);
    k.frame(gPlan.gate, gPlan.gateDir ^ 1, 0.f);
    const float G = kCityG, A = kCityA, B = kCityB, C = kCityC;
    const float T = 0.6f;                                   // dressed stone behind every wall, floor and ceiling
    const vec3 lavaGlow(3.4f, 1.0f, 0.2f), coolGlow(0.5f, 1.0f, 1.9f), shroomGlow(0.3f, 1.2f, 0.8f), runeGlow(0.2f, 1.4f, 0.9f);

    struct Room { float u0, v0, u1, v1, y, h; int arch; bool floor; };
    std::vector<Room> rooms;
    auto room = [&](float u0, float v0, float u1, float v1, float y, float h, int arch = 0, bool floor = true) { rooms.push_back({ u0, v0, u1, v1, y, h, arch, floor }); };

    // ---------------- the rooms ----------------
    room(3, -2.6f, 10, 2.6f, G, 7, 1);                      // gate passage
    room(10, -9, 34, 9, G, 10);                             // gate hall
    // the great stair: three flights of fifty steps
    room(34, -4, 54, 4, G - 10, 17, 0, false);
    room(54, -4, 72, 4, G - 20, 15.5f, 0, false);
    room(72, -4, 87, 4, A, 15.5f, 0, false);
    room(87, -40, 119, 40, A, 22, 2);                       // the Hall of Kings
    room(76, 14, 86.4f, 26, A, 4.6f);                       // guard rooms off the hall
    room(76, -26, 86.4f, -14, A, 4.6f);
    room(119, -3.5f, 125, 3.5f, A, 7, 1);                   // to the great bridge
    room(149, -3.5f, 155, 3.5f, A, 7, 1);
    room(155, -18, 181, 18, A, 11);                         // the forges
    // north: down to level B
    room(114.2f, 40, 117.8f, 44.5f, A, 4.6f, 2);
    room(114.2f, 44, 117.8f, 65.5f, B, 14 + 4.6f, 0, false);
    room(108, 65, 120, 75, B, 6);                           // north landing
    room(96, 68, 108, 72, B, 5, 1);
    room(64, 48, 96, 80, B, 9);                             // the hall of pillars
    room(120, 68, 126, 72, B, 5, 1);                        // to the second bridge
    room(148, 68, 154, 72, B, 5, 1);
    room(154, 60, 172, 80, B, 8);                           // the treasury
    // south: down to level B and on to level C
    room(114.2f, -44.5f, 117.8f, -40, A, 4.6f, 2);
    room(114.2f, -65.5f, 117.8f, -44, B, 14 + 4.6f, 0, false);
    room(108, -75, 120, -65, B, 6);                         // south landing
    room(87, -72, 108, -68, C, 14 + 4.6f, 0, false);
    room(77, -81, 87, -64, C, 6);                           // the foot of the deep stair
    room(87, -80, 127, -76, C, 5, 1);                       // the deep road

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
    k.air(86.5f, A, -4, 87.5f, A + 6, 4);                                                       // stair -> Hall of Kings
    k.air(86, A, 18.6f, 87.5f, A + 3.2f, 21.4f, 1); k.air(86, A, -21.4f, 87.5f, A + 3.2f, -18.6f, 1);     // guard rooms
    k.air(118.5f, A, -3.5f, 119.5f, A + 6, 3.5f, 1);                                            // hall -> bridge
    k.air(124.5f, A, -3.5f, 129, A + 7, 3.5f, 1);
    k.air(143, A, -3.5f, 149.5f, A + 7, 3.5f, 1);
    k.air(154.5f, A, -3.5f, 155.5f, A + 7, 3.5f, 1);
    k.air(114.2f, A, 39.4f, 117.8f, A + 4.6f, 40.6f, 2); k.air(114.2f, A, -40.6f, 117.8f, A + 4.6f, -39.4f, 2);   // hall -> stairs down
    k.air(114.2f, B, 64.4f, 117.8f, B + 4.6f, 66, 2); k.air(114.2f, B, -66, 117.8f, B + 4.6f, -64.4f, 2);
    k.air(107.4f, B, 68, 108.6f, B + 5, 72, 1); k.air(95.4f, B, 68, 96.6f, B + 5, 72, 1);          // north landing -> hall of pillars
    k.air(119.4f, B, 68, 120.6f, B + 5, 72, 1); k.air(125.4f, B, 68, 128, B + 5, 72, 1);           // -> second bridge
    k.air(146, B, 68, 148.6f, B + 5, 72, 1); k.air(153.4f, B, 68, 154.6f, B + 5, 72, 1);           // -> treasury
    k.air(107.4f, B, -72, 108.6f, B + 4.6f, -68);                                                // south landing -> deep stair
    k.air(86.4f, C, -72, 87.6f, C + 4.6f, -68);
    k.air(86.4f, C, -80, 87.6f, C + 5, -76, 1);                                                  // -> deep road
    k.air(126.4f, C, -80, 130, C + 5, -76, 1);
    k.air(76, C + 0.1f, -72.5f, 77.6f, C + 3.6f, -67.5f, 1);                                       // -> the western caves

    // ---------------- stairs ----------------
    k.stairs(36, G - 10, -4, 51, G, 4, 1, 2);
    k.stairs(54, G - 20, -4, 69, G - 10, 4, 1, 2);
    k.stairs(72, A, -4, 87, G - 20, 4, 1, 2);
    k.box(BS_DWFLOOR, 0, 34, G - 0.2f, -4, 36, G, 4);                         // landings
    k.box(BS_DWFLOOR, 0, 34, G - 10, -4, 36, G - 0.2f, 4);
    k.box(BS_DWFLOOR, 0, 51, G - 10.2f, -4, 54, G - 10, 4);
    k.box(BS_DWFLOOR, 0, 69, G - 20.2f, -4, 72, G - 20, 4);
    k.stairs(114.2f, B, 44, 117.8f, A, 65, 3, 2);                             // north, falling toward +v
    k.stairs(114.2f, B, -65, 117.8f, A, -44, 2, 2);                           // south, falling toward -v
    k.stairs(87, C, -72, 108, B, -68, 0, 2);                                  // the deep stair, falling toward -u

    // ---------------- gate and gate hall ----------------
    k.brazier(-5, G, -4.6f, 0.75f, 1.5f, 1.6f); k.brazier(-5, G, 4.6f, 0.75f, 1.5f, 1.6f);
    for (int i = 0; i < 4; ++i) for (int s = -1; s <= 1; s += 2) k.cyl(CS_DCOL, 0, 14 + i * 5.33f, G, s * 5.2f, 1.0f, 10);
    for (int i = 0; i < 2; ++i) for (int s = -1; s <= 1; s += 2) k.brazier(16.7f + i * 10.6f, G, s * 7.6f, 0.55f, 1.2f, 1.4f);
    k.box(BS_DWTRIM, 0, 10, G + 6, -9, 34, G + 6.8f, -8.9f); k.box(BS_DWTRIM, 0, 10, G + 6, 8.9f, 34, G + 6.8f, 9);
    k.spot(22, G, 0, 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    k.spot(29, G, 6.5f, 1, ES_CITY, ES_HIGH | ES_FIRE);
    // the great stair: fire bowls on the landings
    for (int s = -1; s <= 1; s += 2) { k.brazier(52.5f, G - 10, s * 3.2f, 0.5f, 1.2f, 1.4f); k.brazier(70.5f, G - 20, s * 3.2f, 0.5f, 1.2f, 1.4f); k.brazier(35, G, s * 3.3f, 0.45f, 1.1f); }
    k.spot(52.5f, G - 10, 0, 1, ES_CITY, ES_HIGH);

    // ---------------- the Hall of Kings ----------------
    for (int i = 0; i < 8; ++i) for (int s = -1; s <= 1; s += 2) {
        float v = -35.f + i * 10.f, u = 103.f + s * 8.5f;
        k.cyl(CS_DCOL, 0, u, A, v, 2.45f, 20.6f);
        k.brazier(u - s * 2.6f, A, v, 0.6f, 1.3f, 1.5f);
        // a lantern of blue crystal high on every second column
        if (i & 1) {
            k.box(BS_PLAIN, Mat::Brass, u - s * 1.75f, A + 9.6f, v - 0.2f, u - s * 1.45f, A + 9.7f, v + 0.2f);
            k.box(BS_PLAIN, Mat::CrystalBlue, u - s * 1.75f, A + 9.7f, v - 0.15f, u - s * 1.5f, A + 10.3f, v + 0.15f);
            k.light(u - s * 2.2f, A + 10.f, v, coolGlow);
        }
    }
    k.box(BS_DWTRIM, 0, 87, A + 5.0f, -40, 87.1f, A + 6.0f, 40); k.box(BS_DWTRIM, 0, 118.9f, A + 5.0f, -40, 119, A + 6.0f, 40);
    // the dais and the throne at the north end
    k.box(BS_DWFLOOR, 0, 96, A, 32.4f, 110, A + 1.2f, 39.4f);
    k.stairs(98, A, 30, 108, A + 1.2f, 32.4f, 2, 2);
    k.box(BS_PLAIN, Mat::DwarfStoneDark, 102, A + 1.2f, 36.4f, 104, A + 1.9f, 37.8f);                       // the seat
    k.box(BS_DWARF, 0, 101.8f, A + 1.2f, 37.8f, 104.2f, A + 5.4f, 38.4f);                                    // its back
    k.box(BS_DWTRIM, 0, 101.8f, A + 4.6f, 37.7f, 104.2f, A + 5.4f, 37.8f);
    k.box(BS_PLAIN, Mat::DwarfStoneLight, 101.6f, A + 1.2f, 36.4f, 102, A + 2.5f, 37.8f); k.box(BS_PLAIN, Mat::DwarfStoneLight, 104, A + 1.2f, 36.4f, 104.4f, A + 2.5f, 37.8f);
    k.box(BS_PLAIN, Mat::RuneGlow, 102.85f, A + 5.4f, 37.95f, 103.15f, A + 5.9f, 38.25f);
    k.light(103, A + 4.f, 36.f, runeGlow);
    k.brazier(98, A + 1.2f, 36.5f, 0.7f, 1.5f, 1.6f); k.brazier(108, A + 1.2f, 36.5f, 0.7f, 1.5f, 1.6f);
    for (int i = 0; i < 3; ++i) k.box(BS_BANNER, i == 1 ? (uint8_t)Mat::ClothRed : (uint8_t)Mat::ClothBlue, 97.2f + i * 4.4f, A + 6.5f, 39.85f, 100 + i * 4.4f, A + 15.5f, 39.92f);
    // a monument at the south end: a stepped plinth with a pillar of runes
    k.box(BS_DWFLOOR, 0, 99, A, -37, 107, A + 0.6f, -31); k.box(BS_DWARF, 0, 100.4f, A + 0.6f, -36, 105.6f, A + 1.8f, -32);
    k.cyl(CS_DCOL, 0, 103, A + 1.8f, -34, 1.6f, 9.6f);
    k.box(BS_PLAIN, Mat::RuneGlow, 102.7f, A + 11.4f, -34.3f, 103.3f, A + 12.f, -33.7f);
    k.light(103, A + 12.4f, -34, runeGlow * 1.3f);
    for (int i = 0; i < 4; ++i) { float v = -26.f + i * 17.3f; k.spot(103, A, v, 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE); }
    for (int i = 0; i < 4; ++i) { float v = -30.f + i * 20.f; k.spot(i & 1 ? 90.5f : 115.5f, A, v, 1, ES_CITY, ES_HIGH | ES_FIRE); }
    k.spot(103, A + 13.f, 0, 1, ES_CITY, ES_AIR | ES_HIGH);
    // guard rooms
    for (int s = -1; s <= 1; s += 2) {
        float v = s * 20.f;
        k.table(80, A, v, 1.3f, 0.6f); k.barrel(77, A, v - s * 5.2f); k.barrel(77.8f, A, v - s * 5.3f); k.crate(77.2f, A, v + s * 5.1f, 0.45f);
        k.box(BS_HAY, 0, 82.5f, A, v + s * 4.2f, 84.5f, A + 0.45f, v + s * 5.6f);
        k.sconce(76.15f, A + 1.7f, v);
        k.spot(81, A, v + s * 2.5f, 1, ES_CITY, 0);
    }

    // ---------------- the chasm and its bridges ----------------
    k.box(BS_LAVA, 0, 118, -64, -82, 154, kLavaY, 82);
    for (float v = -72.f; v <= 72.01f; v += 9.f) { k.light(kChasmU - 3.f, kLavaY + 3.f, v, lavaGlow * 1.15f); k.light(kChasmU + 4.f, kLavaY + 9.f, v + 4.5f, lavaGlow * 0.8f); }
    // the great bridge
    k.box(BS_ARCH, 0, 124.6f, A - 8.5f, -3.5f, 149.4f, A - 1.0f, 3.5f);
    k.box(BS_DWFLOOR, 0, 124.6f, A - 1.0f, -3.5f, 149.4f, A, 3.5f);
    for (int s = -1; s <= 1; s += 2) {
        float v0 = s > 0 ? 3.0f : -3.5f;
        k.box(BS_DWARF, 0, 124.6f, A, v0, 149.4f, A + 1.1f, v0 + 0.5f);
        k.box(BS_PLAIN, Mat::DwarfStoneLight, 124.6f, A + 1.1f, v0 - 0.05f, 149.4f, A + 1.2f, v0 + 0.55f);
        for (int i = 0; i < 4; ++i) { float u = 127.f + i * 6.67f; k.box(BS_DWARF, 0, u - 0.4f, A, v0 - 0.1f, u + 0.4f, A + 1.6f, v0 + 0.6f); k.brazier(u, A + 1.6f, v0 + 0.25f, 0.35f, 0.7f, 1.3f); }
    }
    k.spot(137, A, 0, 1, ES_CITY, ES_HIGH | ES_FIRE);
    k.spot(137, A + 6.f, 9.f, 1, ES_CITY, ES_AIR | ES_HIGH);
    k.spot(133, A - 6.f, -24.f, 2, ES_CITY, ES_AIR | ES_HIGH | ES_FIRE);
    // the second bridge (level B): narrower, low kerbs
    k.box(BS_ARCH, 0, 125.4f, B - 5.5f, 68, 148.6f, B - 0.8f, 72);
    k.box(BS_DWFLOOR, 0, 125.4f, B - 0.8f, 68, 148.6f, B, 72);
    k.box(BS_DWARF, 0, 125.4f, B, 68, 148.6f, B + 0.5f, 68.3f); k.box(BS_DWARF, 0, 125.4f, B, 71.7f, 148.6f, B + 0.5f, 72);
    k.brazier(129, B + 0.5f, 68.15f, 0.3f, 0.6f, 1.2f); k.brazier(145, B + 0.5f, 71.85f, 0.3f, 0.6f, 1.2f);
    k.spot(137, B, 70, 2, ES_CITY, ES_HIGH | ES_FIRE);
    k.spot(138, B + 5.f, 50.f, 2, ES_CITY, ES_AIR | ES_HIGH | ES_FIRE);
    // the bare span of the deep road (level C)
    k.box(BS_ARCH, 0, 126.4f, C - 4.5f, -79.2f, 148.6f, C - 0.6f, -76.8f);
    k.box(BS_PLAIN, Mat::Basalt, 126.4f, C - 0.6f, -79.2f, 148.6f, C, -76.8f);
    k.spot(137, C, -78, 3, ES_CITY, ES_HIGH | ES_FIRE);
    k.spot(136, C + 5.f, -58.f, 3, ES_CITY, ES_AIR | ES_HIGH | ES_FIRE);

    // ---------------- the forges ----------------
    for (int i = 0; i < 2; ++i) for (int s = -1; s <= 1; s += 2) k.cyl(CS_DCOL, 0, 162.f + i * 11.f, A, s * 7.5f, 1.3f, 11);
    k.box(BS_DWARF, 0, 175.4f, A, -14, 181, A + 0.6f, 14);                                       // the lava trough along the far wall
    k.box(BS_LAVA, 0, 176.0f, A + 0.2f, -13.4f, 181, A + 0.6f, 13.4f);
    for (int i = -1; i <= 1; ++i) {                                                              // lava runs down the far wall into the trough
        k.box(BS_PLAIN, Mat::DwarfStoneDark, 179.3f, A + 6.6f, i * 9.f - 1.2f, 181, A + 7.4f, i * 9.f + 1.2f);
        k.box(BS_PLAIN, Mat::Lava, 179.6f, A + 0.5f, i * 9.f - 0.8f, 179.9f, A + 7.f, i * 9.f + 0.8f);
        k.light(177, A + 2.f, i * 9.f, lavaGlow);
        k.light(178, A + 5.5f, i * 9.f, lavaGlow * 0.8f);
    }
    for (int i = 0; i < 2; ++i) for (int s = -1; s <= 1; s += 2) k.brazier(162.f + i * 11.f, A, s * 5.4f, 0.55f, 1.2f, 1.5f);
    for (int i = 0; i < 2; ++i) for (int s = -1; s <= 1; s += 2) {
        float u = 160.f + i * 8.f, w = s * 18.f;                                                  // a forge against the side wall
        float v0 = s > 0 ? w - 2.6f : w, v1 = s > 0 ? w : w + 2.6f, face = s > 0 ? v0 : v1;
        k.box(BS_DWARF, 0, u - 1.6f, A, v0, u + 1.6f, A + 3.2f, v1);
        k.cyl(CS_PLAIN, Mat::Basalt, u, A + 3.2f, (v0 + v1) * 0.5f, 0.7f, 7.8f);                  // the flue
        k.air(u - 0.8f, A + 0.7f, face - (s > 0 ? 0.1f : 1.5f), u + 0.8f, A + 2.1f, face + (s > 0 ? 1.5f : 0.1f), 2);
        k.box(BS_PLAIN, Mat::Ember, u - 0.8f, A + 0.7f, s > 0 ? face + 0.5f : face - 1.5f, u + 0.8f, A + 1.0f, s > 0 ? face + 1.5f : face - 0.5f);
        k.light(u, A + 1.5f, face - s * 0.6f, kTorchLight * 1.4f);
        k.box(BS_ANVIL, 0, u - 0.45f, A, face - s * 2.4f - 0.2f, u + 0.45f, A + 0.85f, face - s * 2.4f + 0.2f);
        k.barrel(u + 2.3f, A, w - s * 0.6f);
        k.crate(u - 2.5f, A, w - s * 0.7f, 0.45f);
    }
    for (int s = -1; s <= 1; s += 2) {
        k.table(168, A, s * 3.2f, 1.6f, 0.7f);
        addPrim(P_ROCK, k.W(171.5f, A + 0.3f, s * 12.f), vec3(34, 20, 30), 0, 0, Mat::Ore, 0, rng.next());                // heaps of ore and coal
        addPrim(P_ROCK, k.W(157.5f, A + 0.3f, s * 13.f), vec3(30, 18, 30), 0, 0, Mat::Charcoal, 0, rng.next());
    }
    k.spot(167, A, 0, 1, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    k.spot(172, A, -9, 1, ES_CITY, ES_HIGH | ES_FIRE);
    k.spot(159, A, 9, 1, ES_CITY, ES_HIGH | ES_FIRE);

    // ---------------- routes for the benchmark camera and for --bot city ----------------
    {
        const vec3 cam[] = { { -24, G + 3.5f, 3 }, { -8, G + 2.4f, 0.5f }, { 4, G + 2.2f, 0 }, { 16, G + 3.5f, -1 }, { 30, G + 3.f, 0 }, { 40, G - 1.5f, 0 },
                             { 52.5f, G - 7.5f, 0 }, { 62, G - 13.f, 0 }, { 70.5f, G - 17.5f, 0 }, { 80, A + 5.f, 0 }, { 90, A + 3.f, 0 }, { 99, A + 5.f, -8 },
                             { 103, A + 9.f, -22 }, { 107, A + 11.f, -4 }, { 103, A + 7.f, 16 }, { 108, A + 3.5f, 8 }, { 114, A + 2.6f, 1 }, { 122, A + 2.4f, 0 },
                             { 131, A + 2.8f, 0.5f }, { 140, A + 3.2f, -0.5f }, { 150, A + 2.5f, 0 }, { 159, A + 3.f, 1 }, { 167, A + 4.f, -4 }, { 172, A + 5.f, 6 } };
        if (index == 0) for (vec3 p : cam) info.benchCity.push_back(k.M(p.x, p.y, p.z));
        const vec2 walk[] = { { -14, 0 }, { -2, 0 }, { 8, 0 }, { 22, 0 }, { 35, 0 }, { 44, 0 }, { 52.5f, 0 }, { 62, 0 }, { 70.5f, 0 }, { 80, 0 }, { 88.5f, 0 },
                              { 103, 0 }, { 117, 0 }, { 124, 0 }, { 137, 0 }, { 150, 0 }, { 157, 0 }, { 167, 0 } };
        if (index == 0) for (vec2 p : walk) info.botCityRoute.push_back(k.M(p.x, G, p.y));
        else { info.siteRoads.push_back(vec3(WorldInfo::kRoadMark, 20.f + index, 0)); for (vec2 p : walk) info.siteRoads.push_back(k.M(p.x, G, p.y)); }
    }

    // ---------------- level B ----------------
    for (int s = -1; s <= 1; s += 2) {                                                             // the two landings
        float v = s * 70.f;
        k.brazier(110, B, v + 3.6f, 0.5f, 1.2f, 1.4f); k.brazier(110, B, v - 3.6f, 0.5f, 1.2f, 1.4f);
        k.spot(113, B, v, 2, ES_CITY, ES_HIGH | ES_FIRE);
        for (int i = 0; i < 3; ++i) k.sconce(s > 0 ? 114.35f : 117.65f, A - 3.f - i * 4.5f + 1.9f, s * (48.f + i * 6.75f));     // down the stairs
    }
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) {                                      // the hall of pillars
        float u = 68.f + i * 8.f, v = 52.f + j * 8.f;
        k.cyl(CS_DCOL, 0, u, B, v, 1.2f, 9);
        if ((i + j) & 1) k.brazier(u + 1.7f, B, v, 0.45f, 1.1f, 1.3f);
    }
    k.box(BS_DWTRIM, 0, 64, B + 4.2f, 48, 96, B + 5.0f, 48.1f); k.box(BS_DWTRIM, 0, 64, B + 4.2f, 79.9f, 96, B + 5.0f, 80);
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) k.spot(72.f + i * 16.f, B, 56.f + j * 16.f, 2, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    // the treasury: heaps of gold between its pillars, chests along the walls
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) k.cyl(CS_DCOL, 0, 159.f + i * 8.f, B, 65.f + j * 10.f, 1.1f, 8);
    {
        const vec3 heaps[5] = { { 163, 0.35f, 70 }, { 168.5f, 0.3f, 63.5f }, { 157.5f, 0.25f, 77 }, { 169, 0.3f, 76.5f }, { 158, 0.2f, 62.5f } };
        const float size[5] = { 2.6f, 1.6f, 1.4f, 1.7f, 1.1f };
        for (int i = 0; i < 5; ++i) {
            addPrim(P_ROCK, k.W(heaps[i].x, B + heaps[i].y, heaps[i].z), vec3(size[i], size[i] * 0.42f, size[i]) * VPM, 0, 0, i == 2 ? Mat::GoldDark : Mat::Gold, 0, rng.next());
            if (i < 3) k.box(BS_PLAIN, Mat::Gem, heaps[i].x - 0.1f, B + heaps[i].y + size[i] * 0.42f, heaps[i].z - 0.1f, heaps[i].x + 0.1f, B + heaps[i].y + size[i] * 0.42f + 0.2f, heaps[i].z + 0.1f);
        }
        for (int i = 0; i < 4; ++i) k.crate(171.3f, B, 62.f + i * 5.2f, 0.5f);
        k.brazier(156, B, 62, 0.5f, 1.2f, 1.4f); k.brazier(156, B, 78, 0.5f, 1.2f, 1.4f); k.brazier(170, B, 70, 0.5f, 1.2f, 1.4f);
        k.spot(160, B, 70, 2, ES_CITY, ES_HIGH | ES_FIRE);
        k.spot(166, B, 66, 2, ES_CITY, ES_HIGH | ES_LARGE | ES_FIRE);
    }

    // ---------------- level C ----------------
    k.brazier(79, C, -66, 0.5f, 1.2f, 1.4f); k.brazier(85, C, -79, 0.5f, 1.2f, 1.4f);
    k.spot(82, C, -74, 3, ES_CITY, ES_HIGH | ES_FIRE);
    for (int i = 0; i < 4; ++i) k.sconce(90.f + i * 10.f, C + 2.0f, -79.85f);
    for (int i = 0; i < 3; ++i) k.sconce(91.f + i * 7.f, C + (4.f + i * 7.f) / 21.f * 14.f + 1.8f, -68.15f);       // down the deep stair
    k.spot(105, C, -78, 3, ES_CITY, 0);
    // the natural caves: glowing mushrooms, crystals and a pool of lava
    const std::vector<CityCave>& caves = cityCaves();
    for (size_t i = 0; i < caves.size(); ++i) {
        const CityCave& c = caves[i];
        if (c.type == 0) {
            vec3 m = (c.a + c.b) * 0.5f;
            float fy = m.y - 0.62f * (c.ra + c.rb) * 0.5f;
            addPrim(P_GLOWSHROOM, k.W(m.x + 0.8f, fy - 0.25f, m.z + 0.6f), vec3(0), rng.range(7.f, 11.f), rng.range(22.f, 34.f), Mat::GlowShroom, 0, rng.next());
            k.light(m.x, fy + 1.2f, m.z, shroomGlow * 0.7f);
            k.spot(m.x, fy + 0.15f, m.z, 3, ES_CAVE, 0);
            continue;
        }
        float fy = c.a.y - 0.55f * c.b.y;
        int what = i == 2 ? 0 : i == 4 ? 1 : i == 6 ? 2 : i == 9 ? 3 : 1;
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
