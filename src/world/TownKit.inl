// Included in WorldGen.cpp. The pieces a town is built of, shared by the walled town the hero starts in (Town.inl)
// and the settlements rolled by the rules (Settle.inl): walls and towers, roofs, flags, lamps, placards, houses,
// market stalls. Everything is placed in the frame of a Kit.
struct TownKit {
    Kit& k;
    WorldInfo& info;
    noise::Rng& rng;
    TownKit(Kit& kit, WorldInfo& i, noise::Rng& r) : k(kit), info(i), rng(r) {}
    // parapet on the side of a wall that looks along a world direction
    static int side(vec2 d) { int c = Kit::dirCode(d); return c == 0 ? 2 : c == 1 ? 1 : c == 2 ? 8 : 4; }
    void wall(float u0, float v0, float u1, float v1, float h, int sides) {
        vec3 a, b; k.span(u0, -2.5f, v0, u1, h, v1, a, b);
        addPrim(P_WALL, a, b, 36, 12, 1, (uint8_t)sides, rng.next());
    };
    void tower(float u, float v, float R, float top, float parapet, int slits) {
        addPrim(P_TOWER, k.W(u, -2.5f, v), vec3(parapet, 12, 0), R * VPM, (top + 2.5f) * VPM, 0, (uint8_t)slits, rng.next());
    };
    void roof(float u, float y, float v, float R, float h, int pyramid, uint8_t mat) {
        addPrim(P_ROOF, k.W(u, y, v), vec3(0), R * VPM, h * VPM, mat, (uint8_t)pyramid, rng.next());
    };
    void flag(float u, float y, float v, uint8_t cloth) {
        vec3 f = k.W(u, y, v);
        addPrim(P_BEAM, f, f + vec3(0, 70, 0), 1.3f, 1.3f, Mat::BowWood, 0, rng.next());
        addPrim(P_BOXM, f + vec3(1, 44, 0), f + vec3(34, 68, 2), 0, 0, cloth, BS_PLAIN, rng.next());
        addPrim(P_BOXM, f + vec3(1, 54, 0), f + vec3(34, 58, 2), 0, 0, Mat::BoneDark, BS_PLAIN, rng.next());
    };
    void lamp(float u, float v, vec2 arm) {
        vec2 wd = k.U * arm.x + k.V * arm.y;
        int dir = Kit::dirCode(wd);
        addPrim(P_LAMP, k.W(u, 0, v), vec3(0), 0, 88, 0, 0, (rng.next() & ~3u) | (uint32_t)dir);
        vec3 m = k.M(u, 1.95f, v);
        info.lights.push_back({ m + vec3(wd.x, 0, wd.y) * 0.28f, kLampLight });
    };

    // A placard: a painted board 90 cm square that hangs by two chains, its lower edge at y. c: its middle, face: the
    // way its front looks (both in the frame's u and v), icon: 0 inn, 1 temple, 2 smithy, 3 fighting school, 4 market.
    void placard(vec2 c, float y, vec2 face, int icon) {
        const vec2 al(-face.y, face.x);
        const vec2 p0 = c - al * 0.45f - face * 0.04f, p1 = c + al * 0.45f + face * 0.04f;
        k.box(BS_SIGN, (uint8_t)icon, std::min(p0.x, p1.x), y, std::min(p0.y, p1.y), std::max(p0.x, p1.x), y + 0.9f, std::max(p0.y, p1.y));
        for (int sg = -1; sg <= 1; sg += 2) { vec2 q = c + al * (0.33f * sg); addPrim(P_BEAM, k.W(q.x, y + 0.88f, q.y), k.W(q.x, y + 1.1f, q.y), 0.7f, 0.7f, Mat::Chain, 0, rng.next()); }
    };
    // hung from two iron arms that stand out from a wall at w
    void wallSign(vec2 w, vec2 face, int icon) {
        const vec2 al(-face.y, face.x), c = w + face * 0.75f;
        for (int sg = -1; sg <= 1; sg += 2) { vec2 q = w + al * (0.33f * sg), e = q + face * 0.9f; addPrim(P_BEAM, k.W(q.x, 3.36f, q.y), k.W(e.x, 3.36f, e.y), 1.1f, 1.1f, Mat::Iron, 0, rng.next()); }
        placard(c, 2.28f, face, icon);
    };
    // hung from the arm of a post that stands at w; the board hangs beside it, toward al
    void postSign(vec2 w, vec2 al, vec2 face, int icon) {
        const vec2 e = w + al * 1.4f, b = w + al * 0.55f;
        addPrim(P_BEAM, k.W(w.x, -0.4f, w.y), k.W(w.x, 3.55f, w.y), 2.4f, 2.4f, Mat::Timber, 0, rng.next());
        addPrim(P_BEAM, k.W(w.x, 3.38f, w.y), k.W(e.x, 3.38f, e.y), 1.7f, 1.7f, Mat::Timber, 0, rng.next());
        addPrim(P_BEAM, k.W(w.x, 2.85f, w.y), k.W(b.x, 3.38f, b.y), 1.3f, 1.3f, Mat::Timber, 0, rng.next());
        placard(w + al * 0.82f, 2.28f, face, icon);
    };

    // ---- houses: a black timber frame filled with plaster on a stone foot, the gable to the street ----
    // door: the side the door is on (0 +u, 1 -u, 2 +v, 3 -v). look: bits 0-2 the plaster (1 white, 2 ochre, 3 red,
    // 4 grey), 8 a second storey that juts out, 16 a ground floor of stone, 32 old tiles, 64 thatch instead of slate.
    // inside: 1 a hearth, 2 blue bedding, 4 a barrel instead of a crate, 8 no furniture at all.
    void house(float u0, float v0, float u1, float v1, float wh, int door, int inside, int look) {
        const float t = 0.25f;
        static const uint8_t plasters[5] = { Mat::Plaster, Mat::Plaster, Mat::PlasterOchre, Mat::PlasterRed, Mat::PlasterGrey };
        const int pk = std::max(1, look & 7);
        const uint8_t plaster = plasters[pk], cover = (look & 64) ? Mat::Thatch : ((look & 32) ? Mat::RoofTile : Mat::Slate);
        const bool two = (look & 8) != 0;
        k.boxr(BS_FACHWERK, plaster, u0, -0.5f, v0, u1, wh, v1, (look & 16) ? (wh + 0.5f) * VPM - 5 : 36, 0);
        k.air(u0 + t, 0, v0 + t, u1 - t, wh - 0.15f, v1 - t);
        k.box(BS_PLANKS_X, Mat::Plank, u0 + t, -0.1f, v0 + t, u1 - t, 0, v1 - t);
        float cu = (u0 + u1) * 0.5f, cv = (v0 + v1) * 0.5f;
        // the door, and its leaf standing open
        if (door == 0) { k.air(u1 - t - 0.05f, 0, cv - 0.5f, u1 + 0.05f, 2.1f, cv + 0.5f); k.box(BS_DOOR, Mat::Plank, u1, 0, cv + 0.5f, u1 + 0.95f, 2.05f, cv + 0.58f); }
        if (door == 1) { k.air(u0 - 0.05f, 0, cv - 0.5f, u0 + t + 0.05f, 2.1f, cv + 0.5f); k.box(BS_DOOR, Mat::Plank, u0 - 0.95f, 0, cv + 0.5f, u0, 2.05f, cv + 0.58f); }
        if (door == 2) { k.air(cu - 0.5f, 0, v1 - t - 0.05f, cu + 0.5f, 2.1f, v1 + 0.05f); k.box(BS_DOOR, Mat::Plank, cu + 0.5f, 0, v1, cu + 0.58f, 2.05f, v1 + 0.95f); }
        if (door == 3) { k.air(cu - 0.5f, 0, v0 - 0.05f, cu + 0.5f, 2.1f, v0 + t + 0.05f); k.box(BS_DOOR, Mat::Plank, cu + 0.5f, 0, v0 - 0.95f, cu + 0.58f, 2.05f, v0); }
        // a window with shutters on the face w of a storey: c = where along the face, ya..yb, e = how far the face stands out
        auto window = [&](int w, float c, float ya, float yb, float e, bool dark) {
            const float hw = 0.3f, o = 0.08f, sw = 0.2f;
            for (int part = 0; part < 3; ++part) {
                float lo = part == 0 ? c - hw : (part == 1 ? c - hw - sw : c + hw), hi = part == 0 ? c + hw : (part == 1 ? c - hw : c + hw + sw);
                int style = part == 0 ? BS_WINDOW : BS_PLANKS_Y; uint8_t mat = part == 0 ? (dark ? 1 : 0) : (uint8_t)Mat::PlankDark;
                float out = part == 0 ? o : o * 0.6f;
                if (w == 0) k.box(style, mat, u1 + e - 0.02f, ya, lo, u1 + e + out, yb, hi);
                if (w == 1) k.box(style, mat, u0 - e - out, ya, lo, u0 - e + 0.02f, yb, hi);
                if (w == 2) k.box(style, mat, lo, ya, v1 + e - 0.02f, hi, yb, v1 + e + out);
                if (w == 3) k.box(style, mat, lo, ya, v0 - e - out, hi, yb, v0 - e + 0.02f);
            }
        };
        for (int w = 0; w < 4; ++w) if (w != door) window(w, w < 2 ? cv : cu, 1.1f, 2.0f, 0, false);
        // the storey above juts out on its joists
        float top = wh, e = 0;
        if (two) {
            e = 0.2f; top = wh + 2.5f;
            k.boxr(BS_FACHWERK, plaster, u0 - e, wh, v0 - e, u1 + e, top, v1 + e, 0, 8);
            k.air(u0 - e + t, wh + 0.15f, v0 - e + t, u1 + e - t, top - 0.15f, v1 + e - t);
            for (int w = 0; w < 4; ++w) {
                float c = w < 2 ? cv : cu, span = (w < 2 ? v1 - v0 : u1 - u0);
                if (span > 5.f) { window(w, c - 0.95f, wh + 1.0f, wh + 1.9f, e, (rng.next() & 3) == 0); window(w, c + 0.95f, wh + 1.0f, wh + 1.9f, e, (rng.next() & 3) == 0); }
                else window(w, c, wh + 1.0f, wh + 1.9f, e, (rng.next() & 3) == 0);
            }
            k.light(cu, wh + 1.6f, cv, kLampLight * 0.35f);
        }
        // the roof: steep, its gables over the door and the wall across from it
        const bool alongU = door < 2;
        const float ov = 0.3f, half = (alongU ? v1 - v0 : u1 - u0) * 0.5f + e + ov;
        const float ridge = top + half * ((look & 64) ? 1.15f : 1.45f);
        k.gable(u0 - e - ov, top, v0 - e - ov, u1 + e + ov, ridge, v1 + e + ov, alongU, cover, pk, ov, 0.12f);
        // the hearth stands against the gable wall across from the door, its stack comes out beside the ridge
        float hu = door == 0 ? u0 + 0.6f : (door == 1 ? u1 - 0.6f : cu), hv = door == 2 ? v0 + 0.6f : (door == 3 ? v1 - 0.6f : cv);
        if (inside & 1) {
            k.box(BS_MASON, 0, hu - 0.35f, 0.3f, hv - 0.35f, hu + 0.35f, ridge + 0.7f, hv + 0.35f);
            k.box(BS_PLAIN, Mat::CastleStoneDark, hu - 0.42f, ridge + 0.7f, hv - 0.42f, hu + 0.42f, ridge + 0.8f, hv + 0.42f);
            k.box(BS_MASON, 0, hu - 0.4f, 0, hv - 0.4f, hu + 0.4f, 0.3f, hv + 0.4f);
            float fu = door == 0 ? 0.45f : (door == 1 ? -0.45f : 0), fv = door == 2 ? 0.45f : (door == 3 ? -0.45f : 0);
            k.air(hu + fu - 0.3f, 0.3f, hv + fv - 0.3f, hu + fu + 0.3f, 1.0f, hv + fv + 0.3f);              // the fire's mouth
            k.box(BS_PLAIN, Mat::Ember, hu + fu * 0.6f - 0.25f, 0.3f, hv + fv * 0.6f - 0.25f, hu + fu * 0.6f + 0.25f, 0.38f, hv + fv * 0.6f + 0.25f);
            k.light(hu + fu * 2.f, 0.8f, hv + fv * 2.f, vec3(2.6f, 1.2f, 0.35f));
        } else k.light(cu, wh - 0.6f, cv, kLampLight * 0.7f);
        // what the house holds: a bed along a side wall at the far end, a table, a barrel or a crate
        if (inside & 8) return;                                  // a hall: whoever builds it furnishes it
        const uint8_t cover2 = (inside & 2) ? Mat::ClothBlueDark : Mat::ClothRedDark;
        if (door < 2) {
            float bu = door == 0 ? u0 + t : u1 - t - 1.9f, bv = v1 - t - 0.9f;
            k.box(BS_PLANKS_X, Mat::PlankDark, bu, 0, bv, bu + 1.9f, 0.35f, bv + 0.9f);
            k.box(BS_PLAIN, cover2, bu + (door == 0 ? 0.4f : 0), 0.35f, bv, bu + (door == 0 ? 1.9f : 1.5f), 0.45f, bv + 0.9f);
            k.box(BS_PLAIN, Mat::LinenDark, bu + (door == 0 ? 0 : 1.5f), 0.35f, bv + 0.1f, bu + (door == 0 ? 0.4f : 1.9f), 0.5f, bv + 0.8f);
        } else {
            float bu = u0 + t, bv = door == 2 ? v0 + t : v1 - t - 1.9f;
            k.box(BS_PLANKS_Z, Mat::PlankDark, bu, 0, bv, bu + 0.9f, 0.35f, bv + 1.9f);
            k.box(BS_PLAIN, cover2, bu, 0.35f, bv + (door == 2 ? 0.4f : 0), bu + 0.9f, 0.45f, bv + (door == 2 ? 1.9f : 1.5f));
            k.box(BS_PLAIN, Mat::LinenDark, bu + 0.1f, 0.35f, bv + (door == 2 ? 0 : 1.5f), bu + 0.8f, 0.5f, bv + (door == 2 ? 0.4f : 1.9f));
        }
        if ((u1 - u0) > 4.4f && (v1 - v0) > 4.4f) k.table(cu + (door == 1 ? -0.5f : 0.5f), 0, cv + (door < 2 ? -0.9f : (door == 2 ? 0.6f : -0.6f)), 0.5f, 0.4f);
        float ku = door == 1 ? u0 + t + 0.5f : u1 - t - 0.5f, kv = door == 3 ? v1 - t - 0.5f : v0 + t + 0.5f;
        if (door == 0) ku = u0 + t + 0.5f;
        if (inside & 4) k.barrel(ku, 0, kv); else k.crate(ku, 0, kv, 0.3f);
    };
    void stall(float u, float v, int goods) {                               // a counter under a striped awning
        for (int i = 0; i < 4; ++i) {
            float pu = u + ((i & 1) ? 1.25f : -1.25f), pv = v + ((i & 2) ? 0.95f : -0.95f);
            addPrim(P_BEAM, k.W(pu, 0, pv), k.W(pu, 2.1f, pv), 2.2f, 2.2f, Mat::Plank, 0, rng.next());
        }
        k.box(BS_AWNING, 0, u - 1.45f, 2.0f, v - 1.15f, u + 1.45f, 2.1f, v + 1.15f);
        k.box(BS_PLANKS_X, Mat::Plank, u - 1.15f, 0, v - 0.3f, u + 1.15f, 0.85f, v + 0.3f);
        static const uint8_t wares[3][3] = { { Mat::Fruit, Mat::FlowerYellow, Mat::Leaf2 }, { Mat::Linen, Mat::ClothRed, Mat::ClothBlue }, { Mat::Steel, Mat::Brass, Mat::Leather } };
        for (int i = 0; i < 3; ++i) k.box(BS_PLAIN, wares[goods][i], u - 1.0f + i * 0.72f, 0.85f, v - 0.2f, u - 0.5f + i * 0.72f, 0.95f + 0.03f * i, v + 0.2f);
    };
};
