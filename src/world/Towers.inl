// Included in WorldGen.cpp. Towers that can be climbed: every floor is a room, joined by flights of wooden steps
// that change sides from floor to floor, so that each flight has its stairwell open above it.
// The frame of a tower has its origin at the centre, u toward the door and y = 0 at the ground floor.

void buildTowers(WorldInfo& info, uint32_t seed) {
    noise::Rng rng(seed ^ 0x70E125u);
    Kit k(info, rng);
    const float FH = 3.6f;                 // floor to floor: 18 steps of 20 cm
    const float RUN = 2.7f;                // half the length of a flight (18 treads of 30 cm)
    const vec3 arcane(1.3f, 0.6f, 2.4f);
    for (const worldgen::TowerSite& t : gPlan.towers) {
        k.frame(t.c, t.dir, t.baseY);
        int F = t.floors;
        while (F > 2 && t.baseY + F * FH + (t.kind == 2 ? 8.f : 2.f) > 45.f) --F;
        const float H = F * FH;
        std::vector<vec3> floorSpots;                          // two places on every floor where creatures have room to stand (u, y, v)
        float inner = 4.f;
        const int flights = t.kind == 2 ? F - 1 : F;          // the spire ends in a roofed room, the others on an open roof
        // where the flights go: a strip on the -v side for even floors, on the +v side for odd ones
        float s0, s1;                                          // the strip, as |v|
        if (t.kind == 1) {
            // ---- square keep ----
            const float O = 5.5f, I = 4.6f;
            vec3 a, b; k.span(-O, -2.5f, -O, O, H, O, a, b);
            addPrim(P_WALL, a, b, 48, 20, 1, 15, rng.next());
            for (int f = 0; f < F; ++f) k.air(-I, f * FH, -I, I, (f + 1) * FH - 0.3f, I);
            k.box(BS_PAVED, 0, -I, -0.2f, -I, I, 0, I);
            for (int f = 1; f < F; ++f) k.box(BS_PLANKS_X, Mat::Plank, -I, f * FH - 0.3f, -I, I, f * FH, I);
            k.air(I - 0.1f, 0, -0.8f, O + 0.2f, 2.4f, 0.8f, 1);                                  // the door
            for (int f = 0; f < F; ++f) {
                float y = f * FH;
                if (f > 0) k.air(I - 0.1f, y + 1.2f, -0.4f, O + 0.1f, y + 2.6f, 0.4f, 1);
                k.air(-O - 0.1f, y + 1.2f, -0.4f, -I + 0.1f, y + 2.6f, 0.4f, 1);
                k.air(-0.4f, y + 1.5f, I - 0.1f, 0.4f, y + 2.7f, O + 0.1f, 2);
                k.air(-0.4f, y + 1.5f, -O - 0.1f, 0.4f, y + 2.7f, -I + 0.1f, 2);
            }
            s0 = 3.5f; s1 = I;
            // what is kept there
            k.crate(-3.9f, 0, -1.7f, 0.4f); k.crate(-3.95f, 0, -0.85f, 0.3f); k.barrel(-4.0f, 0, 1.6f); k.barrel(-3.9f, 0, 2.4f);
            k.box(BS_HAY, 0, 2.6f, 0, 1.6f, 3.8f, 0.6f, 2.4f);
            for (int f = 1; f < F; ++f) {
                float y = f * FH;
                if (f & 1) { k.table(0, y, 0, 1.1f, 0.55f); k.barrel(-4.0f, y, -1.6f); }
                else { k.crate(-3.9f, y, 1.6f, 0.4f); k.crate(-3.9f, y, 0.75f, 0.3f); k.box(BS_HAY, 0, -4.4f, y, -2.6f, -3.2f, y + 0.5f, -0.9f); }
            }
            for (int f = 0; f < F; ++f) k.sconce(-I + 0.15f, f * FH + 1.6f, (f & 1) ? -2.6f : 2.6f);
            for (int f = 0; f < F; ++f) { floorSpots.push_back(vec3(1.2f, f * FH, f == 0 ? -1.6f : 0.f)); floorSpots.push_back(vec3(-2.2f, f * FH, (f & 1) ? 1.4f : -1.4f)); }
            inner = I;
            k.spot(0, H, 0, F + 1, ES_TOWER, ES_HIGH);
            k.brazier(-3.6f, H, (F & 1) ? -3.6f : 3.6f, 0.5f, 1.1f);
        } else {
            const bool mage = t.kind == 2;
            const float R = mage ? 4.4f : 5.2f, Ri = R - 0.9f;
            if (mage) {
                k.cyl(CS_MAGE, 0, 0, -2.5f, 0, R, H + 2.8f);
                k.cyl(CS_MAGE, 0, 0, (F - 1) * FH - 0.6f, 0, R + 0.7f, FH + 0.9f);              // the top room stands out over the shaft
                addPrim(P_ROOF, k.W(0, H + 0.3f, 0), vec3(0), (R + 1.5f) * VPM, 7.2f * VPM, Mat::RoofTile, 0, rng.next());
            } else {
                addPrim(P_TOWER, k.W(0, -2.5f, 0), vec3(48, 12, 0), R * VPM, (H + 2.5f) * VPM, 0, 0, rng.next());
            }
            for (int f = 0; f < F; ++f) k.cyl(CS_AIR, 0, 0, f * FH, 0, mage && f == F - 1 ? Ri + 0.7f : Ri, FH - 0.3f);
            k.cyl(CS_MASON, 0, 0, -0.3f, 0, Ri, 0.3f);
            for (int f = 1; f < F; ++f) k.cyl(CS_PLANKS, Mat::Plank, 0, f * FH - 0.3f, 0, mage && f == F - 1 ? Ri + 0.7f : Ri, 0.3f);
            k.air(Ri - 0.4f, 0, -0.8f, R + 0.5f, 2.4f, 0.8f, 1);                                // the door
            for (int f = 0; f < F; ++f) {
                float y = f * FH, w = mage ? 0.3f : 0.25f, top = mage ? 2.9f : 2.5f, e = mage && f == F - 1 ? 0.8f : 0.2f;
                if (f > 0) k.air(Ri - 0.4f, y + 1.3f, -w, R + e, y + top, w, 1);
                k.air(-R - e, y + 1.3f, -w, -Ri + 0.4f, y + top, w, 1);
                k.air(-w, y + 1.3f, Ri - 0.4f, w, y + top, R + e, 2);
                k.air(-w, y + 1.3f, -R - e, w, y + top, -Ri + 0.4f, 2);
            }
            s0 = 0.65f; s1 = 1.75f;
            const float d = Ri * 0.69f;
            for (int f = 0; f < F; ++f) k.sconce(-d, f * FH + 1.6f, (f & 1) ? -d : d);
            for (int f = 0; f < F; ++f) { floorSpots.push_back(vec3(0, f * FH, ((f & 1) ? -1.f : 1.f) * (Ri - 1.2f))); floorSpots.push_back(vec3(-(Ri - 0.9f), f * FH, 0)); }
            inner = Ri;
            if (mage) {
                for (int f = 0; f < F - 1; ++f) k.box(BS_SHELF, 0, -Ri + 0.12f, f * FH, -0.6f, -Ri + 0.5f, f * FH + 2.1f, 0.6f);
                // the top room: a crystal on a pedestal, shelves, a desk
                float y = (F - 1) * FH, side = ((F - 2) & 1) ? -1.f : 1.f;     // away from the stairwell
                k.cyl(CS_PLAIN, Mat::MageStoneDark, 0, y, side * 2.6f, 0.4f, 0.9f);
                vec3 c0 = k.W(0, y + 0.9f, side * 2.6f);
                addPrim(P_CRYSTAL, c0, c0 + vec3(0, 34, 0), 7, 0, Mat::CrystalPurple, 0, rng.next());
                addPrim(P_CRYSTAL, c0, c0 + vec3(9, 20, 4), 4, 0, Mat::CrystalPurple, 0, rng.next());
                addPrim(P_CRYSTAL, c0, c0 + vec3(-7, 17, -6), 4, 0, Mat::CrystalBlue, 0, rng.next());
                k.light(0, y + 1.5f, side * 2.6f, arcane);
                k.box(BS_SHELF, 0, -Ri - 0.5f, y, -0.9f, -Ri - 0.1f, y + 2.4f, 0.9f);
                k.table(2.6f, y, side * -0.2f, 0.5f, 0.9f);
            } else {
                k.barrel(-Ri + 0.6f, 0, 0.3f); k.crate(-Ri + 0.75f, 0, -0.5f, 0.35f);
                k.spot(Ri - 1.1f, H, 0, F + 1, ES_TOWER, ES_HIGH);
                k.brazier(0, H, ((F - 1) & 1) ? -3.0f : 3.0f, 0.7f, 1.2f, 1.6f);                 // the beacon, away from the stairwell
            }
        }
        // ---- the flights and their stairwells ----
        for (int f = 0; f < flights; ++f) {
            float y = f * FH, va = (f & 1) ? s0 : -s1, vb = (f & 1) ? s1 : -s0;
            k.air(-RUN, y + FH - 0.3f, va, RUN - 0.3f, y + FH + 0.05f, vb);
            k.stairs(-RUN, y, va, RUN, y + FH, vb, (f & 1) ? 1 : 0, 3);
        }
        // The tower is a site rolled by the rules: the dice that fell on it are its floors, the others are rooms dug under it.
        const int rolled = buildTowerSite(k, info, seed, (int)(&t - gPlan.towers.data()), t, F, FH, inner, floorSpots);
        for (int f = rolled; f < F; ++f) for (int j = 0; j < 2; ++j) { vec3 q = floorSpots[(size_t)(f * 2 + j)]; k.spot(q.x, q.y, q.z, f + 1, ES_TOWER, 0); }
    }
}
