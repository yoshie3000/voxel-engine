// Included in WorldGen.cpp. The walled town where the hero starts: a square of curtain wall with a gatehouse,
// a market square with a well and stalls, an inn, a chapel, a smithy and cottages along two streets that
// cross at the square. Nothing hostile lives here (see Game::updateTravel). The frame has its origin at the
// centre of the square, u toward the gate and y = 0 at street level.

void buildTown(WorldInfo& info, uint32_t seed) {
    const worldgen::Plan& P = gPlan;
    if (!P.hasTown) return;
    noise::Rng rng(seed ^ 0x70A17u);
    Kit k(info, rng);
    k.frame(P.town, P.townDir, P.townY);
    const float H = worldgen::kTownHalf, WT = 1.6f, WH = 4.6f;        // half size, wall thickness, height of the wall walk
    // parapet on the side of a wall that looks along a world direction
    auto side = [&](vec2 d) { int c = Kit::dirCode(d); return c == 0 ? 2 : c == 1 ? 1 : c == 2 ? 8 : 4; };
    auto wall = [&](float u0, float v0, float u1, float v1, float h, int sides) {
        vec3 a, b; k.span(u0, -2.5f, v0, u1, h, v1, a, b);
        addPrim(P_WALL, a, b, 36, 12, 1, (uint8_t)sides, rng.next());
    };
    auto tower = [&](float u, float v, float R, float top, float parapet, int slits) {
        addPrim(P_TOWER, k.W(u, -2.5f, v), vec3(parapet, 12, 0), R * VPM, (top + 2.5f) * VPM, 0, (uint8_t)slits, rng.next());
    };
    auto roof = [&](float u, float y, float v, float R, float h, int pyramid, uint8_t mat) {
        addPrim(P_ROOF, k.W(u, y, v), vec3(0), R * VPM, h * VPM, mat, (uint8_t)pyramid, rng.next());
    };
    auto flag = [&](float u, float y, float v, uint8_t cloth) {
        vec3 f = k.W(u, y, v);
        addPrim(P_BEAM, f, f + vec3(0, 70, 0), 1.3f, 1.3f, Mat::BowWood, 0, rng.next());
        addPrim(P_BOXM, f + vec3(1, 44, 0), f + vec3(34, 68, 2), 0, 0, cloth, BS_PLAIN, rng.next());
        addPrim(P_BOXM, f + vec3(1, 54, 0), f + vec3(34, 58, 2), 0, 0, Mat::Gold, BS_PLAIN, rng.next());
    };
    auto lamp = [&](float u, float v, vec2 arm) {
        vec2 wd = k.U * arm.x + k.V * arm.y;
        int dir = Kit::dirCode(wd);
        addPrim(P_LAMP, k.W(u, 0, v), vec3(0), 0, 88, 0, 0, (rng.next() & ~3u) | (uint32_t)dir);
        vec3 m = k.M(u, 1.95f, v);
        info.lights.push_back({ m + vec3(wd.x, 0, wd.y) * 0.28f, kLampLight });
    };

    // ---- the curtain wall and its corner towers ----
    wall(-H, -H, H, -H + WT, WH, side(-k.V));
    wall(-H, H - WT, H, H, WH, side(k.V));
    wall(-H, -H, -H + WT, H, WH, side(-k.U));
    wall(H - WT, -H, H, H, WH, side(k.U));
    for (int i = 0; i < 4; ++i) {
        float tu = (i & 1) ? H - 0.6f : -H + 0.6f, tv = (i & 2) ? H - 0.6f : -H + 0.6f;
        bool roofed = i == 0 || i == 3;
        tower(tu, tv, 3.0f, 7.4f, roofed ? 0 : 36, 6);
        if (roofed) { roof(tu, 7.4f, tv, 3.4f, 4.6f, 0, Mat::RoofTile); flag(tu, 11.6f, tv, i ? Mat::ClothBlue : Mat::ClothGreen); }
    }
    // ---- the gatehouse ----
    wall(H - 4.6f, -4.4f, H + 1.2f, 4.4f, 7.2f, 15);
    for (int s = -1; s <= 1; s += 2) {
        tower(H + 1.0f, s * 4.6f, 2.0f, 9.2f, 0, 4);
        roof(H + 1.0f, 9.2f, s * 4.6f, 2.4f, 3.4f, 0, Mat::RoofTile);
        flag(H + 1.0f, 12.4f, s * 4.6f, Mat::ClothBlue);
    }
    k.air(H - 4.8f, 0, -1.6f, H + 1.4f, 3.5f, 1.6f, 1);                          // the gate passage
    k.box(BS_GRID, Mat::Iron, H + 0.2f, 2.5f, -1.6f, H + 0.3f, 3.5f, 1.6f);      // the portcullis, raised
    k.box(BS_DOOR, Mat::Plank, H - 3.9f, 0, -1.6f, H - 2.3f, 2.9f, -1.5f);       // the doors, folded back
    k.box(BS_DOOR, Mat::Plank, H - 3.9f, 0, 1.5f, H - 2.3f, 2.9f, 1.6f);
    k.box(BS_BANNER, Mat::ClothBlue, H + 1.2f, 4.0f, -1.2f, H + 1.3f, 6.6f, -0.4f);
    k.box(BS_BANNER, Mat::ClothBlue, H + 1.2f, 4.0f, 0.4f, H + 1.3f, 6.6f, 1.2f);
    k.sconce(H - 4.75f, 2.2f, -2.4f); k.sconce(H - 4.75f, 2.2f, 2.4f);
    k.sconce(H + 1.35f, 2.2f, -2.6f, 0.8f); k.sconce(H + 1.35f, 2.2f, 2.6f, 0.8f);
    k.light(H - 1.8f, 2.6f, 0, kTorchLight * 0.6f);                              // a lantern under the arch
    // steps up to the wall walk, along the inside of the gate wall
    k.stairs(H - WT - 1.1f, 0, 6.0f, H - WT, WH, 15.2f, 2, 0);

    // ---- cottages: wattle and daub in a timber frame on a stone footing, under thatch ----
    // door: the side the door is on (0 +u, 1 -u, 2 +v, 3 -v)
    auto house = [&](float u0, float v0, float u1, float v1, float wh, int door, int inside) {
        const float t = 0.25f;
        k.box(BS_TIMBER, 0, u0, -0.5f, v0, u1, wh, v1);
        k.air(u0 + t, 0, v0 + t, u1 - t, wh - 0.15f, v1 - t);
        k.box(BS_PLANKS_X, Mat::Plank, u0 + t, -0.1f, v0 + t, u1 - t, 0, v1 - t);
        float cu = (u0 + u1) * 0.5f, cv = (v0 + v1) * 0.5f;
        // the door, and its leaf standing open
        if (door == 0) { k.air(u1 - t - 0.05f, 0, cv - 0.5f, u1 + 0.05f, 2.1f, cv + 0.5f); k.box(BS_DOOR, Mat::Plank, u1, 0, cv + 0.5f, u1 + 0.95f, 2.05f, cv + 0.58f); }
        if (door == 1) { k.air(u0 - 0.05f, 0, cv - 0.5f, u0 + t + 0.05f, 2.1f, cv + 0.5f); k.box(BS_DOOR, Mat::Plank, u0 - 0.95f, 0, cv + 0.5f, u0, 2.05f, cv + 0.58f); }
        if (door == 2) { k.air(cu - 0.5f, 0, v1 - t - 0.05f, cu + 0.5f, 2.1f, v1 + 0.05f); k.box(BS_DOOR, Mat::Plank, cu + 0.5f, 0, v1, cu + 0.58f, 2.05f, v1 + 0.95f); }
        if (door == 3) { k.air(cu - 0.5f, 0, v0 - 0.05f, cu + 0.5f, 2.1f, v0 + t + 0.05f); k.box(BS_DOOR, Mat::Plank, cu + 0.5f, 0, v0 - 0.95f, cu + 0.58f, 2.05f, v0); }
        // lit windows on the walls without the door
        for (int w = 0; w < 4; ++w) {
            if (w == door) continue;
            float e = 0.08f;
            if (w == 0) k.box(BS_WINDOW, 0, u1 - 0.02f, 1.1f, cv - 0.3f, u1 + e, 2.0f, cv + 0.3f);
            if (w == 1) k.box(BS_WINDOW, 0, u0 - e, 1.1f, cv - 0.3f, u0 + 0.02f, 2.0f, cv + 0.3f);
            if (w == 2) k.box(BS_WINDOW, 0, cu - 0.3f, 1.1f, v1 - 0.02f, cu + 0.3f, 2.0f, v1 + e);
            if (w == 3) k.box(BS_WINDOW, 0, cu - 0.3f, 1.1f, v0 - e, cu + 0.3f, 2.0f, v0 + 0.02f);
        }
        // the roof: thatch in steps up to a ridge along the longer side
        bool alongU = (u1 - u0) >= (v1 - v0);
        float half = (alongU ? v1 - v0 : u1 - u0) * 0.5f + 0.45f;
        int n = (int)std::ceil(half / 0.3f);
        for (int i = 0; i < n; ++i) {
            float in = i * 0.3f, y = wh + i * 0.25f;
            if (alongU) k.box(BS_THATCH, 0, u0 - 0.45f, y, v0 - 0.45f + in, u1 + 0.45f, y + 0.25f, v1 + 0.45f - in);
            else k.box(BS_THATCH, 0, u0 - 0.45f + in, y, v0 - 0.45f, u1 + 0.45f - in, y + 0.25f, v1 + 0.45f);
        }
        if (inside & 1) {                                                        // a chimney at one end, with a hearth under it
            float hu = alongU ? u0 + 0.6f : cu, hv = alongU ? cv : v0 + 0.6f;
            k.box(BS_MASON, 0, hu - 0.35f, wh - 0.2f, hv - 0.35f, hu + 0.35f, wh + n * 0.25f + 0.7f, hv + 0.35f);
            k.box(BS_MASON, 0, hu - 0.4f, 0, hv - 0.4f, hu + 0.4f, 0.3f, hv + 0.4f);
            k.box(BS_PLAIN, Mat::Ember, hu - 0.25f, 0.3f, hv - 0.25f, hu + 0.25f, 0.38f, hv + 0.25f);
            k.light(hu + (alongU ? 0.7f : 0), 0.8f, hv + (alongU ? 0 : 0.7f), vec3(2.6f, 1.2f, 0.35f));
        } else k.light(cu, wh - 0.6f, cv, kLampLight * 0.7f);
        // what the house holds: a bed in the corner away from the door, a table, a barrel or a crate
        bool bedLowU = door != 1, bedLowV = door == 2;
        float bu = bedLowU ? u0 + t : u1 - t - 1.9f, bv = bedLowV ? v0 + t : v1 - t - 0.9f;
        k.box(BS_PLANKS_X, Mat::PlankDark, bu, 0, bv, bu + 1.9f, 0.35f, bv + 0.9f);
        k.box(BS_PLAIN, (inside & 2) ? Mat::ClothBlue : Mat::ClothRedDark, bu, 0.35f, bv, bu + 1.5f, 0.45f, bv + 0.9f);
        k.box(BS_PLAIN, Mat::Linen, bu + 1.5f, 0.35f, bv + 0.1f, bu + 1.9f, 0.5f, bv + 0.8f);
        if ((u1 - u0) > 4.4f && (v1 - v0) > 4.4f) k.table(cu + (bedLowU ? 0.7f : -0.7f), 0, cv + (bedLowV ? 0.5f : -0.5f), 0.55f, 0.4f);
        float ku = bedLowU ? u0 + t + 0.5f : u1 - t - 0.5f, kv = bedLowV ? v1 - t - 0.5f : v0 + t + 0.5f;
        if (inside & 4) k.barrel(ku, 0, kv); else k.crate(ku, 0, kv, 0.3f);
    };
    // Two streets cross at the square (|u| < 7, |v| < 7); a lane runs inside the wall.
    // quarter toward the gate, +v: the inn stands on the square, cottages beyond it
    house(8.6f, 3.4f, 13.8f, 8.6f, 2.8f, 3, 1 | 4);
    house(15.0f, 3.4f, 20.0f, 8.0f, 2.6f, 3, 2);
    house(9.4f, 10.4f, 14.2f, 15.6f, 2.6f, 1, 1 | 2);
    house(15.6f, 10.0f, 20.2f, 14.4f, 2.6f, 3, 4);
    house(8.8f, 17.0f, 14.8f, 21.2f, 2.6f, 3, 1);
    // quarter toward the gate, -v
    house(8.6f, -8.8f, 14.0f, -3.4f, 2.8f, 2, 1 | 2);
    house(15.2f, -8.2f, 20.0f, -3.4f, 2.6f, 2, 4);
    house(9.2f, -15.4f, 14.6f, -10.6f, 2.6f, 2, 1);
    house(15.8f, -20.6f, 20.4f, -15.2f, 2.6f, 1, 2 | 4);
    // far quarters
    house(-14.0f, -8.8f, -8.6f, -3.4f, 2.8f, 2, 1);
    house(-20.2f, -8.4f, -15.4f, -3.4f, 2.6f, 2, 2 | 4);
    house(-14.4f, -15.8f, -9.0f, -10.8f, 2.6f, 0, 1 | 2);
    house(-20.4f, -15.6f, -15.8f, -10.6f, 2.6f, 2, 4);
    house(-14.6f, -21.2f, -8.6f, -17.2f, 2.6f, 2, 1);

    // ---- the inn, on the square: one long room with a hearth, tables and casks ----
    {
        const float u0 = -7.4f, u1 = 6.0f, v0 = 8.4f, v1 = 14.4f, wh = 3.6f;
        k.box(BS_TIMBER, 0, u0, -0.5f, v0, u1, wh, v1);
        k.air(u0 + 0.25f, 0, v0 + 0.25f, u1 - 0.25f, wh - 0.15f, v1 - 0.25f);
        k.box(BS_PLANKS_X, Mat::Plank, u0 + 0.25f, -0.1f, v0 + 0.25f, u1 - 0.25f, 0, v1 - 0.25f);
        k.air(-0.7f, 0, v0 - 0.05f, 0.7f, 2.3f, v0 + 0.3f, 1);                   // the door, on the square
        for (float wu : { -5.0f, -2.8f, 2.8f, 4.6f }) k.box(BS_WINDOW, 0, wu - 0.3f, 1.1f, v0 - 0.08f, wu + 0.3f, 2.1f, v0 + 0.02f);
        for (int i = 0; i < 13; ++i) k.box(BS_THATCH, 0, u0 - 0.5f, wh + i * 0.25f, v0 - 0.5f + i * 0.28f, u1 + 0.5f, wh + (i + 1) * 0.25f, v1 + 0.5f - i * 0.28f);
        k.box(BS_MASON, 0, u0 + 0.25f, 0, 10.6f, u0 + 1.0f, wh + 4.2f, 12.2f);    // the chimney breast
        k.air(u0 + 0.6f, 0, 10.9f, u0 + 1.05f, 1.2f, 11.9f);
        k.box(BS_PLAIN, Mat::Ember, u0 + 0.6f, 0, 10.9f, u0 + 1.0f, 0.1f, 11.9f);
        k.box(BS_PLAIN, Mat::Flame, u0 + 0.7f, 0.1f, 11.1f, u0 + 0.95f, 0.45f, 11.7f);
        k.light(u0 + 1.6f, 0.9f, 11.4f, vec3(3.6f, 1.6f, 0.4f));
        k.table(-3.2f, 0, 10.0f, 0.9f, 0.45f); k.table(-3.0f, 0, 12.8f, 0.9f, 0.45f); k.table(2.2f, 0, 10.0f, 0.9f, 0.45f);
        k.box(BS_PLANKS_X, Mat::PlankDark, 1.2f, 0, 12.6f, 5.2f, 1.05f, 13.0f);  // the counter
        k.barrel(5.2f, 0, 13.6f); k.barrel(4.3f, 0, 13.7f); k.barrel(3.4f, 0, 13.6f);
        k.box(BS_PLAIN, Mat::Brass, 2.0f, 1.05f, 12.7f, 2.15f, 1.2f, 12.85f); k.box(BS_PLAIN, Mat::Brass, 3.4f, 1.05f, 12.7f, 3.55f, 1.2f, 12.85f);
        k.sconce(4.0f, 2.2f, v0 + 0.4f, 0.8f); k.light(-2.0f, 2.8f, 11.4f, kLampLight * 0.8f);
        // the sign over the door
        vec3 s0 = k.W(1.1f, 2.9f, v0 - 0.9f);
        addPrim(P_BEAM, k.W(1.1f, 2.95f, v0), k.W(1.1f, 2.95f, v0 - 1.0f), 1.2f, 1.2f, Mat::Iron, 0, rng.next());
        k.box(BS_PLAIN, Mat::PlankDark, 0.75f, 2.2f, v0 - 0.86f, 1.45f, 2.8f, v0 - 0.78f);
        k.box(BS_PLAIN, Mat::Gold, 0.95f, 2.38f, v0 - 0.88f, 1.25f, 2.62f, v0 - 0.76f);
        (void)s0;
    }
    // ---- the chapel: dressed stone under a tiled spire, a lit window behind the altar ----
    {
        const float u0 = -14.4f, u1 = -8.4f, v0 = 3.4f, v1 = 9.4f, wh = 4.6f, cu = -11.4f, cv = 6.4f;
        k.box(BS_MASON, 0, u0, -0.5f, v0, u1, wh, v1);
        k.air(u0 + 0.4f, 0, v0 + 0.4f, u1 - 0.4f, wh - 0.3f, v1 - 0.4f);
        k.box(BS_PAVED, 0, u0 + 0.4f, -0.2f, v0 + 0.4f, u1 - 0.4f, 0, v1 - 0.4f);
        k.air(u1 - 0.45f, 0, cv - 0.7f, u1 + 0.05f, 2.6f, cv + 0.7f, 1);         // the door, toward the square
        roof(cu, wh, cv, 3.5f, 5.2f, 1, Mat::RoofTile);
        k.box(BS_PLAIN, Mat::HolyGlow, u0 - 0.05f, 1.6f, cv - 0.35f, u0 + 0.1f, 3.4f, cv + 0.35f);
        k.box(BS_WINDOW, 0, cu - 0.3f, 1.4f, v0 - 0.08f, cu + 0.3f, 2.8f, v0 + 0.02f);
        k.box(BS_WINDOW, 0, cu - 0.3f, 1.4f, v1 - 0.02f, cu + 0.3f, 2.8f, v1 + 0.08f);
        k.box(BS_MASON, 0, u0 + 0.6f, 0, cv - 0.7f, u0 + 1.3f, 0.9f, cv + 0.7f);  // the altar
        k.box(BS_PLAIN, Mat::Linen, u0 + 0.55f, 0.9f, cv - 0.75f, u0 + 1.35f, 0.95f, cv + 0.75f);
        k.box(BS_PLAIN, Mat::Gold, u0 + 0.85f, 0.95f, cv - 0.06f, u0 + 0.97f, 1.4f, cv + 0.06f);
        k.light(u0 + 1.6f, 2.2f, cv, vec3(2.2f, 2.0f, 1.3f));
        for (int i = 0; i < 2; ++i) for (int s = -1; s <= 1; s += 2)
            k.box(BS_PLANKS_Z, Mat::PlankDark, u0 + 2.4f + i * 1.3f, 0, cv + s * 1.9f - 0.9f, u0 + 2.8f + i * 1.3f, 0.45f, cv + s * 1.9f + 0.9f);
    }
    // a cottage and a walled garden behind the chapel
    house(-20.4f, 3.4f, -15.8f, 8.4f, 2.6f, 0, 1 | 4);
    house(-14.2f, 16.6f, -8.8f, 21.2f, 2.6f, 3, 2);
    house(-20.6f, 11.0f, -15.6f, 15.6f, 2.6f, 0, 1);
    // ---- the smithy, open to the street: forge, anvil, quench trough ----
    {
        const float u0 = 2.8f, u1 = 7.4f, v0 = -14.6f, v1 = -9.6f;
        for (int i = 0; i < 4; ++i) {
            float pu = (i & 1) ? u1 : u0, pv = (i & 2) ? v1 : v0;
            addPrim(P_BEAM, k.W(pu, 0, pv), k.W(pu, 2.7f, pv), 3.2f, 3.2f, Mat::PlankDark, 0, rng.next());
        }
        for (int i = 0; i < 6; ++i) k.box(BS_THATCH, 0, u0 - 0.5f, 2.7f + i * 0.2f, v0 - 0.5f + i * 0.45f, u1 + 0.5f, 2.9f + i * 0.2f, v1 + 0.5f - i * 0.45f);
        k.box(BS_MASON, 0, u0 + 0.2f, 0, v0 + 0.2f, u0 + 1.8f, 1.0f, v0 + 1.6f);  // the forge
        k.box(BS_PLAIN, Mat::Ember, u0 + 0.45f, 1.0f, v0 + 0.45f, u0 + 1.55f, 1.08f, v0 + 1.35f);
        k.box(BS_PLAIN, Mat::Flame, u0 + 0.8f, 1.08f, v0 + 0.7f, u0 + 1.2f, 1.3f, v0 + 1.1f);
        k.box(BS_MASON, 0, u0 + 0.2f, 1.0f, v0 + 0.2f, u0 + 0.6f, 4.4f, v0 + 0.6f);
        k.light(u0 + 1.3f, 1.7f, v0 + 1.4f, vec3(3.6f, 1.5f, 0.35f));
        k.box(BS_ANVIL, 0, u0 + 2.3f, 0, v0 + 2.2f, u0 + 3.2f, 0.85f, v0 + 2.6f);
        k.box(BS_PLANKS_X, Mat::Plank, u1 - 1.5f, 0, v0 + 0.3f, u1 - 0.3f, 0.5f, v0 + 0.9f);
        k.box(BS_PLAIN, Mat::Water0, u1 - 1.4f, 0.2f, v0 + 0.38f, u1 - 0.4f, 0.45f, v0 + 0.82f);
        k.box(BS_PLANKS_X, Mat::Plank, u0 + 0.4f, 0, v1 - 0.9f, u0 + 2.4f, 0.1f, v1 - 0.3f);       // a rack of blades
        for (int i = 0; i < 5; ++i) addPrim(P_BEAM, k.W(u0 + 0.6f + i * 0.4f, 0.1f, v1 - 0.6f), k.W(u0 + 0.6f + i * 0.4f, 1.6f, v1 - 0.35f), 1.0f, 1.0f, (i & 1) ? Mat::Steel : Mat::SteelLight, 0, rng.next());
        k.crate(u1 - 0.6f, 0, v1 - 0.7f, 0.35f); k.barrel(u1 - 0.6f, 0, v1 - 1.7f);
    }
    // a stable beside it
    {
        const float u0 = -7.2f, u1 = 1.2f, v0 = -14.8f, v1 = -10.4f;
        for (int i = 0; i < 3; ++i) addPrim(P_BEAM, k.W(u0 + i * 4.2f, 0, v1), k.W(u0 + i * 4.2f, 2.5f, v1), 2.8f, 2.8f, Mat::Plank, 0, rng.next());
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
        roof(wu, 2.25f, wv, 1.25f, 0.9f, 1, Mat::Thatch);
        addPrim(P_BEAM, k.W(wu, 2.1f, wv), k.W(wu, 1.1f, wv), 0.8f, 0.8f, Mat::Rope, 0, rng.next());
        k.cyl(CS_BARREL, 0, wu, 0.85f, wv, 0.15f, 0.25f);
    }
    auto stall = [&](float u, float v, int goods) {                               // a counter under a striped awning
        for (int i = 0; i < 4; ++i) {
            float pu = u + ((i & 1) ? 1.25f : -1.25f), pv = v + ((i & 2) ? 0.95f : -0.95f);
            addPrim(P_BEAM, k.W(pu, 0, pv), k.W(pu, 2.1f, pv), 2.2f, 2.2f, Mat::Plank, 0, rng.next());
        }
        k.box(BS_AWNING, 0, u - 1.45f, 2.0f, v - 1.15f, u + 1.45f, 2.1f, v + 1.15f);
        k.box(BS_PLANKS_X, Mat::Plank, u - 1.15f, 0, v - 0.3f, u + 1.15f, 0.85f, v + 0.3f);
        static const uint8_t wares[3][3] = { { Mat::Fruit, Mat::FlowerYellow, Mat::Leaf2 }, { Mat::Linen, Mat::ClothRed, Mat::ClothBlue }, { Mat::Steel, Mat::Brass, Mat::Leather } };
        for (int i = 0; i < 3; ++i) k.box(BS_PLAIN, wares[goods][i], u - 1.0f + i * 0.72f, 0.85f, v - 0.2f, u - 0.5f + i * 0.72f, 0.95f + 0.03f * i, v + 0.2f);
    };
    stall(-3.6f, -4.9f, 0); stall(0.4f, -5.2f, 1); stall(4.4f, -4.9f, 2);
    k.crate(-5.9f, 0, -5.6f, 0.35f); k.crate(-5.8f, 0, -4.7f, 0.28f); k.barrel(6.2f, 0, -5.6f); k.barrel(2.4f, 0, -5.9f);
    k.box(BS_HAY, 0, 5.2f, 0, 5.4f, 6.4f, 0.5f, 6.2f);
    // lamps at the corners of the square, down the gate street and at the far ends of the lanes
    lamp(6.6f, 6.6f, vec2(-1, 0)); lamp(-6.6f, -6.6f, vec2(1, 0)); lamp(6.6f, -6.6f, vec2(-1, 0)); lamp(-6.6f, 6.9f, vec2(1, 0));
    lamp(14.4f, 2.7f, vec2(0, -1)); lamp(14.4f, -2.7f, vec2(0, 1)); lamp(-14.8f, -2.7f, vec2(0, 1));
    lamp(2.7f, 18.0f, vec2(-1, 0)); lamp(-2.7f, -18.4f, vec2(1, 0)); lamp(-19.4f, 0.4f, vec2(1, 0));

    // ---- who lives here: townsfolk, and the watch at the gate (tier 1 townsfolk, 2 the watch) ----
    k.spot(-2.0f, 0, -2.6f, 1, ES_TOWN, 0); k.spot(3.6f, 0, 3.8f, 1, ES_TOWN, 0); k.spot(-9.0f, 0, 0.6f, 1, ES_TOWN, 0);
    k.spot(0.4f, 0, -17.0f, 1, ES_TOWN, 0); k.spot(11.6f, 0, -0.8f, 1, ES_TOWN, 0); k.spot(-0.6f, 0, 17.4f, 1, ES_TOWN, 0);
    k.spot(H - 6.4f, 0, 1.9f, 2, ES_TOWN, 0); k.spot(H - 6.4f, 0, -1.9f, 2, ES_TOWN, 0);
    k.spot(H + 3.6f, 0, 2.4f, 2, ES_TOWN, 0);
}
