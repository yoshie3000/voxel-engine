// Included in WorldGen.cpp. The walled town where the hero starts: a square of curtain wall with a gatehouse,
// a market square with a well and stalls, an inn, a church, a smithy, a fighting school and houses along two
// streets that cross at the square. A painted placard hangs before each place that serves the hero, and its
// keeper stands inside (ES_TOWN spots of tier 3 and up, see Services.cpp). It is built in the manner of an old German town: black timber frames filled with
// grimy plaster, upper storeys that jut out over the street, steep slate roofs with their gables to the
// street, a church with lancet windows under a needle spire, witch's hat roofs on the wall towers. Nothing hostile lives here (see Game::updateTravel). The frame has its origin at the
// centre of the square, u toward the gate and y = 0 at street level.

void buildTown(WorldInfo& info, uint32_t seed) {
    const worldgen::Plan& P = gPlan;
    if (!P.hasTown) return;
    noise::Rng rng(seed ^ 0x70A17u);
    Kit k(info, rng);
    k.frame(P.town, P.townDir, P.townY);
    const float H = worldgen::kTownHalf, WT = 1.6f, WH = 4.6f;        // half size, wall thickness, height of the wall walk
    TownKit tk(k, info, rng);
    auto side = [&](vec2 d) { return TownKit::side(d); };
    auto wall = [&](float u0, float v0, float u1, float v1, float h, int sides) { tk.wall(u0, v0, u1, v1, h, sides); };
    auto tower = [&](float u, float v, float R, float top, float parapet, int slits) { tk.tower(u, v, R, top, parapet, slits); };
    auto roof = [&](float u, float y, float v, float R, float h, int pyramid, uint8_t mat) { tk.roof(u, y, v, R, h, pyramid, mat); };
    auto flag = [&](float u, float y, float v, uint8_t cloth) { tk.flag(u, y, v, cloth); };
    auto lamp = [&](float u, float v, vec2 arm) { tk.lamp(u, v, arm); };
    auto wallSign = [&](vec2 w, vec2 face, int icon) { tk.wallSign(w, face, icon); };
    auto postSign = [&](vec2 w, vec2 al, vec2 face, int icon) { tk.postSign(w, al, face, icon); };
    auto house = [&](float u0, float v0, float u1, float v1, float wh, int door, int inside, int look) { tk.house(u0, v0, u1, v1, wh, door, inside, look); };
    auto stall = [&](float u, float v, int goods) { tk.stall(u, v, goods); };

    // ---- the curtain wall and its corner towers, each under a witch's hat of slate ----
    wall(-H, -H, H, -H + WT, WH, side(-k.V));
    wall(-H, H - WT, H, H, WH, side(k.V));
    wall(-H, -H, -H + WT, H, WH, side(-k.U));
    wall(H - WT, -H, H, H, WH, side(k.U));
    for (int i = 0; i < 4; ++i) {
        float tu = (i & 1) ? H - 0.6f : -H + 0.6f, tv = (i & 2) ? H - 0.6f : -H + 0.6f;
        float th = (i == 0 || i == 3) ? 8.6f : 7.4f;
        tower(tu, tv, 3.0f, th, 0, 6);
        roof(tu, th, tv, 3.45f, 7.4f, 2, Mat::Slate);
        if (i == 0 || i == 3) flag(tu, th + 7.2f, tv, i ? Mat::Black : Mat::ClothRedDark);
    }
    // ---- the gatehouse ----
    wall(H - 4.6f, -4.4f, H + 1.2f, 4.4f, 7.2f, 15);
    for (int s = -1; s <= 1; s += 2) {
        tower(H + 1.0f, s * 4.6f, 2.0f, 9.6f, 0, 4);
        roof(H + 1.0f, 9.6f, s * 4.6f, 2.45f, 6.0f, 2, Mat::Slate);
        flag(H + 1.0f, 15.2f, s * 4.6f, Mat::ClothRedDark);
    }
    k.air(H - 4.8f, 0, -1.6f, H + 1.4f, 4.2f, 1.6f, 3);                          // the gate passage, under a pointed arch
    k.box(BS_GRID, Mat::Iron, H + 0.2f, 2.5f, -1.6f, H + 0.3f, 3.5f, 1.6f);      // the portcullis, raised
    k.box(BS_DOOR, Mat::Plank, H - 3.9f, 0, -1.6f, H - 2.3f, 2.9f, -1.5f);       // the doors, folded back
    k.box(BS_DOOR, Mat::Plank, H - 3.9f, 0, 1.5f, H - 2.3f, 2.9f, 1.6f);
    k.box(BS_BANNER, Mat::Black, H + 1.2f, 4.2f, -1.2f, H + 1.3f, 6.8f, -0.4f);
    k.box(BS_BANNER, Mat::Black, H + 1.2f, 4.2f, 0.4f, H + 1.3f, 6.8f, 1.2f);
    k.sconce(H - 4.75f, 2.2f, -2.4f); k.sconce(H - 4.75f, 2.2f, 2.4f);
    k.sconce(H + 1.35f, 2.2f, -2.6f, 0.8f); k.sconce(H + 1.35f, 2.2f, 2.6f, 0.8f);
    k.light(H - 1.8f, 2.6f, 0, kTorchLight * 0.6f);                              // a lantern under the arch
    // steps up to the wall walk, along the inside of the gate wall
    k.stairs(H - WT - 1.1f, 0, 6.0f, H - WT, WH, 15.2f, 2, 0);
    // a gibbet outside the gate, as a word to travellers
    {
        const float gu = H + 2.6f, gv = 8.6f;
        addPrim(P_BEAM, k.W(gu, -1.0f, gv), k.W(gu, 4.4f, gv), 3.6f, 3.6f, Mat::Timber, 0, rng.next());
        addPrim(P_BEAM, k.W(gu, 4.3f, gv), k.W(gu + 1.7f, 4.3f, gv), 2.8f, 2.8f, Mat::Timber, 0, rng.next());
        addPrim(P_BEAM, k.W(gu, 3.3f, gv), k.W(gu + 1.0f, 4.3f, gv), 2.0f, 2.0f, Mat::Timber, 0, rng.next());
        addPrim(P_BEAM, k.W(gu + 1.45f, 4.25f, gv), k.W(gu + 1.45f, 3.5f, gv), 0.9f, 0.9f, Mat::Iron, 1, rng.next());
        k.box(BS_CAGE, 0, gu + 1.2f, 2.3f, gv - 0.25f, gu + 1.7f, 3.5f, gv + 0.25f);
    }

    // Two streets cross at the square (|u| < 7, |v| < 7); a lane runs inside the wall.
    // quarter toward the gate, +v: tall merchants' houses on the square and the gate street, poorer ones behind
    house(8.6f, 3.4f, 13.8f, 8.6f, 2.8f, 3, 1 | 8, 1 | 8 | 16);
    {   // ... the first of them is the fighting school: a bare hall with pells to strike at, racks of arms and a bench
        auto pell = [&](float u, float v) {                       // a post wound with straw, a crossbar for arms and a helmet's worth of sacking
            addPrim(P_BEAM, k.W(u, -0.3f, v), k.W(u, 1.75f, v), 2.2f, 2.2f, Mat::Timber, 0, rng.next());
            k.cyl(CS_HAYSTACK, 0, u, 0.75f, v, 0.2f, 0.7f);
            addPrim(P_BEAM, k.W(u - 0.42f, 1.32f, v), k.W(u + 0.42f, 1.32f, v), 1.4f, 1.4f, Mat::PlankDark, 0, rng.next());
            k.box(BS_PLAIN, Mat::LinenDark, u - 0.12f, 1.5f, v - 0.12f, u + 0.12f, 1.78f, v + 0.12f);
        };
        pell(9.7f, 7.3f); pell(12.7f, 7.3f);
        pell(9.5f, 2.6f);                                          // and one out in the street
        k.box(BS_PLANKS_Z, Mat::Plank, 8.95f, 0, 4.2f, 9.1f, 0.1f, 6.2f);                       // a rack of blades along the wall
        for (int i = 0; i < 5; ++i) addPrim(P_BEAM, k.W(9.08f, 0.1f, 4.4f + i * 0.4f), k.W(8.93f, 1.55f, 4.4f + i * 0.4f), 1.0f, 1.0f, (i & 1) ? Mat::Steel : Mat::SteelLight, 0, rng.next());
        for (int i = 0; i < 3; ++i) addPrim(P_BEAM, k.W(13.42f, 0, 4.4f + i * 0.45f), k.W(13.5f, 2.1f, 4.4f + i * 0.45f), 0.9f, 0.9f, Mat::BowWood, 0, rng.next());   // quarterstaves
        k.box(BS_PLANKS_Z, Mat::PlankDark, 13.0f, 0, 5.9f, 13.4f, 0.45f, 7.6f);                 // a bench
        k.light(11.2f, 2.2f, 5.6f, kLampLight * 0.8f);
        wallSign(vec2(12.75f, 3.2f), vec2(0, -1), 3);
    }
    house(15.0f, 3.4f, 20.0f, 8.0f, 2.7f, 3, 2, 2 | 8);
    house(9.4f, 10.4f, 14.2f, 15.6f, 2.6f, 1, 1 | 2, 4);
    house(15.6f, 10.0f, 20.2f, 14.4f, 2.6f, 3, 4, 1 | 32);
    house(8.8f, 17.0f, 14.8f, 21.2f, 2.6f, 3, 1, 3 | 8);
    // quarter toward the gate, -v
    house(8.6f, -8.8f, 14.0f, -3.4f, 2.8f, 2, 1 | 2, 3 | 8);
    house(15.2f, -8.2f, 20.0f, -3.4f, 2.7f, 2, 4, 1 | 8 | 16);
    house(9.2f, -15.4f, 14.6f, -10.6f, 2.6f, 2, 1, 2 | 32);
    house(15.8f, -20.6f, 20.4f, -15.2f, 2.6f, 1, 2 | 4, 4 | 64);
    // far quarters
    house(-14.0f, -8.8f, -8.6f, -3.4f, 2.8f, 2, 1, 2 | 8 | 16);
    house(-20.2f, -8.4f, -15.4f, -3.4f, 2.7f, 2, 2 | 4, 1 | 8);
    house(-14.4f, -15.8f, -9.0f, -10.8f, 2.6f, 0, 1 | 2, 4 | 8);
    house(-20.4f, -15.6f, -15.8f, -10.6f, 2.6f, 2, 4, 1 | 64);
    house(-14.6f, -21.2f, -8.6f, -17.2f, 2.6f, 2, 1, 3);

    // ---- the inn, on the square: one long room with a hearth, tables and casks, and the guest rooms jutting out above ----
    {
        const float u0 = -7.4f, u1 = 6.0f, v0 = 8.4f, v1 = 14.4f, wh = 3.4f, e = 0.25f, top = wh + 2.7f;
        k.boxr(BS_FACHWERK, Mat::PlasterOchre, u0, -0.5f, v0, u1, wh, v1, (wh + 0.5f) * VPM - 5, 0);
        k.air(u0 + 0.25f, 0, v0 + 0.25f, u1 - 0.25f, wh - 0.15f, v1 - 0.25f);
        k.box(BS_PLANKS_X, Mat::Plank, u0 + 0.25f, -0.1f, v0 + 0.25f, u1 - 0.25f, 0, v1 - 0.25f);
        k.air(-0.7f, 0, v0 - 0.05f, 0.7f, 2.6f, v0 + 0.3f, 3);                   // the door, on the square
        for (float wu : { -5.0f, -2.8f, 2.8f, 4.6f }) k.box(BS_WINDOW, 0, wu - 0.3f, 1.1f, v0 - 0.08f, wu + 0.3f, 2.1f, v0 + 0.02f);
        k.boxr(BS_FACHWERK, Mat::PlasterOchre, u0 - e, wh, v0 - e, u1 + e, top, v1 + e, 0, 10);
        k.air(u0 - e + 0.25f, wh + 0.15f, v0 - e + 0.25f, u1 + e - 0.25f, top - 0.15f, v1 + e - 0.25f);
        for (float wu : { -5.6f, -3.3f, -1.0f, 1.3f, 3.6f }) {
            k.box(BS_WINDOW, (rng.next() & 3) == 0 ? 1 : 0, wu - 0.3f, wh + 1.0f, v0 - e - 0.08f, wu + 0.3f, wh + 2.0f, v0 - e + 0.02f);
            k.box(BS_WINDOW, (rng.next() & 1) ? 1 : 0, wu - 0.3f, wh + 1.0f, v1 + e - 0.02f, wu + 0.3f, wh + 2.0f, v1 + e + 0.08f);
        }
        const float half = (v1 - v0) * 0.5f + e + 0.35f, ridge = top + half * 1.4f;
        k.gable(u0 - e - 0.35f, top, v0 - e - 0.35f, u1 + e + 0.35f, ridge, v1 + e + 0.35f, true, Mat::Slate, 2, 0.35f, 0.2f);
        k.box(BS_MASON, 0, u0 + 0.25f, 0, 10.6f, u0 + 1.0f, ridge + 0.9f, 12.2f);  // the chimney breast
        k.box(BS_PLAIN, Mat::CastleStoneDark, u0 + 0.18f, ridge + 0.9f, 10.5f, u0 + 1.07f, ridge + 1.0f, 12.3f);
        k.air(u0 + 0.6f, 0, 10.9f, u0 + 1.05f, 1.2f, 11.9f);
        k.box(BS_PLAIN, Mat::Ember, u0 + 0.6f, 0, 10.9f, u0 + 1.0f, 0.1f, 11.9f);
        k.box(BS_PLAIN, Mat::Flame, u0 + 0.7f, 0.1f, 11.1f, u0 + 0.95f, 0.45f, 11.7f);
        k.light(u0 + 1.6f, 0.9f, 11.4f, vec3(3.6f, 1.6f, 0.4f));
        k.light(0, wh + 1.7f, 11.4f, kLampLight * 0.4f);
        k.table(-3.2f, 0, 10.0f, 0.9f, 0.45f); k.table(-3.0f, 0, 12.8f, 0.9f, 0.45f); k.table(2.2f, 0, 10.0f, 0.9f, 0.45f);
        k.box(BS_PLANKS_X, Mat::PlankDark, 1.2f, 0, 12.6f, 5.2f, 1.05f, 13.0f);  // the counter
        k.barrel(5.2f, 0, 13.6f); k.barrel(4.3f, 0, 13.7f); k.barrel(3.4f, 0, 13.6f);
        k.box(BS_PLAIN, Mat::Brass, 2.0f, 1.05f, 12.7f, 2.15f, 1.2f, 12.85f); k.box(BS_PLAIN, Mat::Brass, 3.4f, 1.05f, 12.7f, 3.55f, 1.2f, 12.85f);
        k.sconce(4.0f, 2.2f, v0 + 0.4f, 0.8f); k.light(-2.0f, 2.8f, 11.4f, kLampLight * 0.8f);
        wallSign(vec2(1.75f, v0 - e), vec2(0, -1), 0);            // the placard beside the door: a tankard
    }
    // ---- the church: a tower over the door on the square, a needle spire, a nave with buttresses and lancet windows ----
    {
        const float n0 = -19.6f, n1 = -11.2f, v0 = 3.4f, v1 = 9.4f, wh = 5.6f, cv = 6.4f, wt = 0.4f;
        const float t0 = -11.6f, t1 = -8.0f, tv0 = cv - 1.8f, tv1 = cv + 1.8f, th = 12.6f;
        // the nave
        k.box(BS_MASON, 0, n0, -0.5f, v0, n1, wh, v1);
        k.air(n0 + wt, 0, v0 + wt, n1 + 0.2f, wh - 0.05f, v1 - wt);
        k.box(BS_PAVED, 0, n0 + wt, -0.2f, v0 + wt, n1, 0, v1 - wt);
        const float half = (v1 - v0) * 0.5f + 0.3f, ridge = wh + half * 1.55f;
        k.gable(n0 - 0.3f, wh, v0 - 0.3f, n1 + 0.3f, ridge, v1 + 0.3f, true, Mat::Slate, 5, 0.3f, 0.06f);
        for (int i = 0; i < 4; ++i) {                                            // buttresses, in two steps
            float bu = n0 + 0.2f + i * 2.55f;
            for (int s = -1; s <= 1; s += 2) {
                float f = s < 0 ? v0 : v1;
                k.box(BS_MASON, 0, bu, -0.5f, std::min(f, f + s * 0.7f), bu + 0.6f, 2.6f, std::max(f, f + s * 0.7f));
                k.box(BS_MASON, 0, bu, 2.6f, std::min(f, f + s * 0.4f), bu + 0.6f, 4.6f, std::max(f, f + s * 0.4f));
                k.box(BS_PLAIN, Mat::Slate, bu - 0.03f, 4.6f, std::min(f, f + s * 0.45f), bu + 0.63f, 4.7f, std::max(f, f + s * 0.45f));
            }
        }
        for (int i = 0; i < 3; ++i) {                                            // lancets between them
            float wu = n0 + 2.05f + i * 2.55f;
            k.box(BS_LANCET, 0, wu - 0.35f, 1.5f, v0 - 0.06f, wu + 0.35f, 4.5f, v0 + 0.04f);
            k.box(BS_LANCET, 0, wu - 0.35f, 1.5f, v1 - 0.04f, wu + 0.35f, 4.5f, v1 + 0.06f);
        }
        k.box(BS_LANCET, 0, n0 - 0.06f, 1.7f, cv - 0.6f, n0 + 0.04f, 5.4f, cv + 0.6f);        // the great window behind the altar
        k.box(BS_MASON, 0, n0 + 0.8f, 0, cv - 0.8f, n0 + 1.5f, 0.95f, cv + 0.8f);             // the altar
        k.box(BS_PLAIN, Mat::LinenDark, n0 + 0.75f, 0.95f, cv - 0.85f, n0 + 1.55f, 1.0f, cv + 0.85f);
        k.box(BS_PLAIN, Mat::Gold, n0 + 1.05f, 1.0f, cv - 0.06f, n0 + 1.17f, 1.5f, cv + 0.06f);
        k.box(BS_PLAIN, Mat::Gold, n0 + 1.05f, 1.3f, cv - 0.2f, n0 + 1.17f, 1.38f, cv + 0.2f);
        k.light(n0 + 2.0f, 2.4f, cv, vec3(2.0f, 1.7f, 1.0f));
        k.light(n0 + 5.4f, 3.6f, cv, vec3(1.0f, 0.75f, 0.5f));
        for (int s = -1; s <= 1; s += 2) { k.sconce(n0 + 1.2f, 1.7f, cv + s * 1.6f, 0.5f); }
        for (int i = 0; i < 4; ++i) for (int s = -1; s <= 1; s += 2)                           // pews
            k.box(BS_PLANKS_Z, Mat::PlankDark, n0 + 3.0f + i * 1.25f, 0, cv + s * 1.6f - 0.9f, n0 + 3.4f + i * 1.25f, 0.45f, cv + s * 1.6f + 0.9f);
        // the tower: stair-less, a belfry with open lancets, a clock of sorts, the spire
        k.box(BS_MASON, 0, t0, -0.5f, tv0, t1, th, tv1);
        k.air(t0 - 0.1f, 0, cv - 0.8f, t1 + 0.1f, 3.0f, cv + 0.8f, 3);                         // the door, toward the square, and on into the nave
        k.air(t0 + wt, 0, tv0 + wt, t1 - wt, 4.2f, tv1 - wt);
        k.box(BS_PAVED, 0, t0, -0.2f, tv0 + wt, t1, 0, tv1 - wt);
        k.box(BS_MASON, 0, t0 - 0.12f, 8.6f, tv0 - 0.12f, t1 + 0.12f, 8.9f, tv1 + 0.12f);       // string courses
        k.box(BS_MASON, 0, t0 - 0.12f, th - 0.3f, tv0 - 0.12f, t1 + 0.12f, th, tv1 + 0.12f);
        k.box(BS_LANCET, 0, t1 - 0.04f, 4.4f, cv - 0.4f, t1 + 0.06f, 7.6f, cv + 0.4f);        // over the door
        k.air(t0 + wt, 9.2f, tv0 + wt, t1 - wt, th - 0.4f, tv1 - wt);                          // the belfry
        k.air(t0 - 0.1f, 9.5f, cv - 0.45f, t1 + 0.1f, 11.8f, cv + 0.45f, 3);
        k.air((t0 + t1) * 0.5f - 0.45f, 9.5f, tv0 - 0.1f, (t0 + t1) * 0.5f + 0.45f, 11.8f, tv1 + 0.1f, 4);
        k.cyl(CS_PLAIN, Mat::Brass, (t0 + t1) * 0.5f, 10.2f, cv, 0.4f, 0.7f);                  // the bell
        addPrim(P_BEAM, k.W(t0 + wt, 11.0f, cv), k.W(t1 - wt, 11.0f, cv), 2.4f, 2.4f, Mat::Timber, 0, rng.next());
        for (int i = 0; i < 4; ++i) {                                                          // pinnacles at the corners
            float pu = (i & 1) ? t1 - 0.2f : t0 + 0.2f, pv = (i & 2) ? tv1 - 0.2f : tv0 + 0.2f;
            roof(pu, th, pv, 0.42f, 1.8f, 1, Mat::Slate);
        }
        roof((t0 + t1) * 0.5f, th, cv, 1.75f, 9.5f, 3, Mat::Slate);
        k.box(BS_PLAIN, Mat::Iron, (t0 + t1) * 0.5f - 0.04f, th + 9.4f, cv - 0.04f, (t0 + t1) * 0.5f + 0.04f, th + 10.4f, cv + 0.04f);     // the cross on the spire
        k.box(BS_PLAIN, Mat::Iron, (t0 + t1) * 0.5f - 0.04f, th + 10.0f, cv - 0.3f, (t0 + t1) * 0.5f + 0.04f, th + 10.08f, cv + 0.3f);
    }
    wallSign(vec2(-8.0f, 7.72f), vec2(1, 0), 1);                   // the temple's placard on the tower, beside the door: a sun cross
    // houses beyond the church
    house(-14.2f, 16.6f, -8.8f, 21.2f, 2.6f, 3, 2, 2);
    house(-20.6f, 11.0f, -15.6f, 15.6f, 2.6f, 0, 1, 1 | 8);
    // ---- the smithy, open to the street: forge, anvil, quench trough ----
    {
        const float u0 = 2.8f, u1 = 7.4f, v0 = -14.6f, v1 = -9.6f;
        for (int i = 0; i < 4; ++i) {
            float pu = (i & 1) ? u1 : u0, pv = (i & 2) ? v1 : v0;
            addPrim(P_BEAM, k.W(pu, 0, pv), k.W(pu, 2.7f, pv), 3.2f, 3.2f, Mat::Timber, 0, rng.next());
        }
        for (int s = 0; s < 2; ++s) addPrim(P_BEAM, k.W(u0, 2.6f, s ? v1 : v0), k.W(u1, 2.6f, s ? v1 : v0), 2.6f, 2.6f, Mat::Timber, 0, rng.next());
        k.gable(u0 - 0.5f, 2.7f, v0 - 0.5f, u1 + 0.5f, 2.7f + 3.0f * 1.2f, v1 + 0.5f, true, Mat::Slate, 6, 0.5f, 0.15f);
        k.box(BS_MASON, 0, u0 + 0.2f, 0, v0 + 0.2f, u0 + 1.8f, 1.0f, v0 + 1.6f);  // the forge
        k.box(BS_PLAIN, Mat::Ember, u0 + 0.45f, 1.0f, v0 + 0.45f, u0 + 1.55f, 1.08f, v0 + 1.35f);
        k.box(BS_PLAIN, Mat::Flame, u0 + 0.8f, 1.08f, v0 + 0.7f, u0 + 1.2f, 1.3f, v0 + 1.1f);
        k.box(BS_MASON, 0, u0 + 0.2f, 1.0f, v0 + 0.2f, u0 + 0.7f, 6.6f, v0 + 0.7f);
        k.light(u0 + 1.3f, 1.7f, v0 + 1.4f, vec3(3.6f, 1.5f, 0.35f));
        k.box(BS_ANVIL, 0, u0 + 2.3f, 0, v0 + 2.2f, u0 + 3.2f, 0.85f, v0 + 2.6f);
        k.box(BS_PLANKS_X, Mat::Plank, u1 - 1.5f, 0, v0 + 0.3f, u1 - 0.3f, 0.5f, v0 + 0.9f);
        k.box(BS_PLAIN, Mat::Water0, u1 - 1.4f, 0.2f, v0 + 0.38f, u1 - 0.4f, 0.45f, v0 + 0.82f);
        k.box(BS_PLANKS_X, Mat::Plank, u0 + 0.4f, 0, v1 - 0.9f, u0 + 2.4f, 0.1f, v1 - 0.3f);       // a rack of blades
        for (int i = 0; i < 5; ++i) addPrim(P_BEAM, k.W(u0 + 0.6f + i * 0.4f, 0.1f, v1 - 0.6f), k.W(u0 + 0.6f + i * 0.4f, 1.6f, v1 - 0.35f), 1.0f, 1.0f, (i & 1) ? Mat::Steel : Mat::SteelLight, 0, rng.next());
        k.crate(u1 - 0.6f, 0, v1 - 0.7f, 0.35f); k.barrel(u1 - 0.6f, 0, v1 - 1.7f);
    }
    postSign(vec2(2.2f, -8.8f), vec2(1, 0), vec2(0, 1), 2);       // the smith's placard on a post in the lane: hammer and anvil
    // a stable beside it
    {
        const float u0 = -7.2f, u1 = 1.2f, v0 = -14.8f, v1 = -10.4f;
        for (int i = 0; i < 3; ++i) addPrim(P_BEAM, k.W(u0 + i * 4.2f, 0, v1), k.W(u0 + i * 4.2f, 2.5f, v1), 2.8f, 2.8f, Mat::Timber, 0, rng.next());
        k.box(BS_PLANKS_Y, Mat::Plank, u0, 0, v0, u1, 2.2f, v0 + 0.15f);
        for (int i = 0; i < 5; ++i) k.box(BS_THATCH, 0, u0 - 0.4f, 2.2f + i * 0.15f, v0 - 0.3f + i * 0.95f, u1 + 0.4f, 2.4f + i * 0.15f, v0 + 0.75f + i * 0.95f);
        k.cyl(CS_HAYSTACK, 0, u0 + 1.2f, 0, v0 + 1.4f, 0.9f, 1.2f);
        k.box(BS_HAY, 0, u0 + 2.6f, 0, v0 + 0.4f, u0 + 3.5f, 0.5f, v0 + 1.2f); k.box(BS_HAY, 0, u0 + 3.7f, 0, v0 + 0.4f, u0 + 4.6f, 0.5f, v0 + 1.2f);
        k.box(BS_HAY, 0, u0 + 3.1f, 0.5f, v0 + 0.45f, u0 + 4.0f, 0.95f, v0 + 1.2f);
        k.box(BS_PLANKS_X, Mat::Plank, u1 - 2.2f, 0, v0 + 0.5f, u1 - 0.4f, 0.4f, v0 + 1.0f);
        k.box(BS_PLAIN, Mat::Water0, u1 - 2.1f, 0.15f, v0 + 0.58f, u1 - 0.5f, 0.35f, v0 + 0.92f);
        addPrim(P_BEAM, k.W(u0, 1.0f, v1), k.W(u1, 1.0f, v1), 1.8f, 1.8f, Mat::PlankDark, 0, rng.next());   // hitching rail
    }

    // ---- the market square ----
    {
        const float wu = -4.4f, wv = 4.2f;                                        // the well
        k.cyl(CS_WELL, 0, wu, 0, wv, 0.85f, 0.85f);
        for (int s = -1; s <= 1; s += 2) addPrim(P_BEAM, k.W(wu + s * 0.8f, 0, wv), k.W(wu + s * 0.8f, 2.3f, wv), 2.6f, 2.6f, Mat::Plank, 0, rng.next());
        addPrim(P_BEAM, k.W(wu - 0.85f, 2.1f, wv), k.W(wu + 0.85f, 2.1f, wv), 2.2f, 2.2f, Mat::PlankDark, 0, rng.next());
        roof(wu, 2.25f, wv, 1.25f, 1.5f, 1, Mat::Slate);
        addPrim(P_BEAM, k.W(wu, 2.1f, wv), k.W(wu, 1.1f, wv), 0.8f, 0.8f, Mat::Rope, 0, rng.next());
        k.cyl(CS_BARREL, 0, wu, 0.85f, wv, 0.15f, 0.25f);
    }
    stall(-3.6f, -4.9f, 0); stall(0.4f, -5.2f, 1); stall(4.4f, -4.9f, 2);
    k.crate(-5.9f, 0, -5.6f, 0.35f); k.crate(-5.8f, 0, -4.7f, 0.28f); k.barrel(6.2f, 0, -5.6f); k.barrel(2.4f, 0, -5.9f);
    k.box(BS_HAY, 0, 5.2f, 0, 5.4f, 6.4f, 0.5f, 6.2f);
    postSign(vec2(-6.5f, -3.5f), vec2(1, 0), vec2(0, 1), 4);      // the market's placard: a pair of scales
    {   // the pillory, on its stone step in the middle of the square
        const float pu = -2.2f, pv = 1.8f;
        k.box(BS_MASON, 0, pu - 0.9f, 0, pv - 0.7f, pu + 0.9f, 0.3f, pv + 0.7f);
        for (int s = -1; s <= 1; s += 2) addPrim(P_BEAM, k.W(pu + s * 0.6f, 0.3f, pv), k.W(pu + s * 0.6f, 1.9f, pv), 2.6f, 2.6f, Mat::Timber, 0, rng.next());
        k.box(BS_PLANKS_X, Mat::PlankDark, pu - 0.75f, 1.35f, pv - 0.05f, pu + 0.75f, 1.75f, pv + 0.05f);
        k.air(pu - 0.11f, 1.45f, pv - 0.06f, pu + 0.11f, 1.67f, pv + 0.06f);
        for (int s = -1; s <= 1; s += 2) k.air(pu + s * 0.38f - 0.05f, 1.5f, pv - 0.06f, pu + s * 0.38f + 0.05f, 1.6f, pv + 0.06f);
    }
    // lamps at the corners of the square, down the gate street and at the far ends of the lanes
    lamp(6.6f, 6.6f, vec2(-1, 0)); lamp(-6.6f, -6.6f, vec2(1, 0)); lamp(6.6f, -6.6f, vec2(-1, 0)); lamp(-6.6f, 6.9f, vec2(1, 0));
    lamp(14.4f, 2.7f, vec2(0, -1)); lamp(14.4f, -2.7f, vec2(0, 1)); lamp(-14.8f, -2.7f, vec2(0, 1));
    lamp(2.7f, 18.0f, vec2(-1, 0)); lamp(-2.7f, -18.4f, vec2(1, 0)); lamp(-19.4f, 0.4f, vec2(1, 0));

    // ---- who lives here: townsfolk, and the watch at the gate (tier 1 townsfolk, 2 the watch) ----
    k.spot(-2.0f, 0, -2.6f, 1, ES_TOWN, 0); k.spot(3.6f, 0, 3.8f, 1, ES_TOWN, 0); k.spot(-9.0f, 0, 0.6f, 1, ES_TOWN, 0);
    k.spot(0.4f, 0, -17.0f, 1, ES_TOWN, 0); k.spot(11.6f, 0, -0.8f, 1, ES_TOWN, 0); k.spot(-0.6f, 0, 17.4f, 1, ES_TOWN, 0);
    k.spot(H - 6.4f, 0, 1.9f, 2, ES_TOWN, 0); k.spot(H - 6.4f, 0, -1.9f, 2, ES_TOWN, 0);
    k.spot(H + 3.6f, 0, 2.4f, 2, ES_TOWN, 0);
    // the keepers, each at their work (tier: 3 the innkeeper, 4 the priest, 5 the smith, 6 the master-at-arms, 7 the merchant)
    k.spot(2.0f, 0, 13.55f, 3, ES_TOWN, 0);                       // behind the counter
    k.spot(-17.3f, 0, 6.4f, 4, ES_TOWN, 0);                       // before the altar
    k.spot(5.6f, 0, -11.2f, 5, ES_TOWN, 0);                       // at the anvil
    k.spot(11.2f, 0, 6.3f, 6, ES_TOWN, 0);                        // in the hall
    k.spot(0.4f, 0, -5.95f, 7, ES_TOWN, 0);                       // behind the middle stall
}
