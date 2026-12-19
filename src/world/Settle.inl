// Included in WorldGen.cpp. The settlements of the land, each rolled by the rules (Overland.h): a village, a town,
// a city or a metropolis. The dice that fell on the sheet are its districts; each took a block of a street grid,
// 22 m square with streets between, and holds its points of interest on four lots, the door of each on a street.
// Lots the dice left empty carry ordinary houses of the district's kind. The district with the highest roll holds
// the seat of government: its flag flies over its block. Villages lie open; towns and larger places stand inside
// a wall with one gate, on the side the road comes from. Everything is built of the pieces of TownKit.inl.

struct SettleKit : TownKit {
    using TownKit::TownKit;
    // A lot's own frame: a runs out through the door, b along the street. door: 0 +u, 1 -u, 2 +v, 3 -v.
    struct Lot {
        vec2 c; int door;
        vec2 A() const { return door == 0 ? vec2(1, 0) : door == 1 ? vec2(-1, 0) : door == 2 ? vec2(0, 1) : vec2(0, -1); }
        vec2 B() const { vec2 a = A(); return vec2(-a.y, a.x); }
        vec2 at(float a, float b) const { return c + A() * a + B() * b; }
    };
    void lbox(const Lot& L, int style, uint8_t mat, float a0, float y0, float b0, float a1, float y1, float b1) {
        vec2 p = L.at(a0, b0), q = L.at(a1, b1);
        k.box(style, mat, std::min(p.x, q.x), y0, std::min(p.y, q.y), std::max(p.x, q.x), y1, std::max(p.y, q.y));
    }
    void lair(const Lot& L, float a0, float y0, float b0, float a1, float y1, float b1, bool arch = false) {
        vec2 p = L.at(a0, b0), q = L.at(a1, b1);
        k.air(std::min(p.x, q.x), y0, std::min(p.y, q.y), std::max(p.x, q.x), y1, std::max(p.y, q.y), arch ? (L.door < 2 ? 3 : 4) : 0);
    }
    void lspot(const Lot& L, float a, float b, int tier) { vec2 p = L.at(a, b); k.spot(p.x, 0, p.y, tier, ES_TOWN, 0); }
    void llight(const Lot& L, float a, float y, float b, vec3 col) { vec2 p = L.at(a, b); k.light(p.x, y, p.y, col); }
    void rubble(const Lot& L, float a, float b, float r, uint8_t mat) {
        vec2 p = L.at(a, b);
        addPrim(P_ROCK, k.W(p.x, r * 0.3f, p.y), vec3(r * rng.range(0.9f, 1.4f), r * rng.range(0.5f, 0.8f), r * rng.range(0.8f, 1.3f)) * VPM, 0, 0, mat, 0, rng.next());
    }
    // A house on a lot, ha deep and hb wide (half sizes). See TownKit::house for inside and look.
    void lhouse(const Lot& L, float ha, float hb, float wh, int inside, int look) {
        vec2 p = L.at(-ha, -hb), q = L.at(ha, hb);
        house(std::min(p.x, q.x), std::min(p.y, q.y), std::max(p.x, q.x), std::max(p.y, q.y), wh, L.door, inside, look);
    }
    // the placard of a house of that size, on the wall beside its door
    void lsign(const Lot& L, float ha, float b, int icon) { wallSign(L.at(ha, b), L.A(), icon); }

    // A chapel of dressed stone under a steep slate roof: its door at the front, lancets down both sides, the altar
    // at the far end. grand: a bell turret over the door. ruin: the roof is gone and stone lies where it fell.
    // priest: 0 nobody, 1 a priest before the altar.
    void chapel(const Lot& L, float ha, float hb, float wh, bool grand, bool ruin, int priest) {
        const float wt = 0.4f;
        lbox(L, BS_MASON, 0, -ha, -0.9f, -hb, ha, wh, hb);
        lair(L, -ha + wt, 0, -hb + wt, ha - wt, wh + (ruin ? 0.2f : -0.05f), hb - wt);
        lbox(L, BS_PAVED, 0, -ha + wt, -0.2f, -hb + wt, ha - wt, 0, hb - wt);
        lair(L, ha - wt - 0.1f, 0, -0.75f, ha + 0.1f, 2.7f, 0.75f, true);                       // the door
        vec2 p = L.at(-ha, -hb), q = L.at(ha, hb);
        const float u0 = std::min(p.x, q.x), u1 = std::max(p.x, q.x), v0 = std::min(p.y, q.y), v1 = std::max(p.y, q.y);
        const float ridge = wh + (hb + 0.3f) * 1.5f;
        if (!ruin) k.gable(u0 - 0.3f, wh, v0 - 0.3f, u1 + 0.3f, ridge, v1 + 0.3f, L.door < 2, Mat::Slate, 5, 0.3f, 0.06f);
        const int bays = std::max(2, (int)((2.f * ha - 1.2f) / 2.4f));
        for (int i = 0; i < bays; ++i) {                                                       // lancets, and a buttress between
            const float a = -ha + 1.3f + (2.f * ha - 2.6f) * (bays == 1 ? 0.5f : (float)i / (bays - 1));
            for (int s = -1; s <= 1; s += 2) {
                lbox(L, BS_LANCET, 0, a - 0.35f, 1.4f, s * hb - 0.06f, a + 0.35f, std::min(wh - 0.5f, 4.4f), s * hb + 0.06f);
                if (i + 1 < bays) { const float m = a + (2.f * ha - 2.6f) / (bays - 1) * 0.5f; lbox(L, BS_MASON, 0, m - 0.3f, -0.9f, s * hb, m + 0.3f, wh * 0.62f, s * (hb + 0.55f)); }
            }
        }
        lbox(L, BS_MASON, 0, -ha + 0.8f, 0, -0.8f, -ha + 1.5f, 0.95f, 0.8f);                    // the altar
        if (!ruin) {
            lbox(L, BS_PLAIN, Mat::LinenDark, -ha + 0.75f, 0.95f, -0.85f, -ha + 1.55f, 1.0f, 0.85f);
            lbox(L, BS_PLAIN, Mat::Gold, -ha + 1.05f, 1.0f, -0.06f, -ha + 1.17f, 1.5f, 0.06f);
            lbox(L, BS_PLAIN, Mat::Gold, -ha + 1.05f, 1.3f, -0.2f, -ha + 1.17f, 1.38f, 0.2f);
            llight(L, -ha + 2.0f, 2.2f, 0, vec3(2.0f, 1.7f, 1.0f));
            for (float a = -ha + 3.0f; a < ha - 1.6f; a += 1.25f) for (int s = -1; s <= 1; s += 2)
                lbox(L, BS_PLANKS_X, Mat::PlankDark, a, 0, s * (hb * 0.55f) - 0.7f, a + 0.4f, 0.45f, s * (hb * 0.55f) + 0.7f);
            if (priest) lspot(L, -ha + 2.3f, 0, 4);
        } else {
            for (int i = 0; i < 14; ++i) rubble(L, rng.range(-ha + 0.8f, ha - 0.8f), rng.range(-hb + 0.6f, hb - 0.6f), rng.range(0.2f, 0.55f), (i & 1) ? Mat::CastleStone : Mat::CastleStoneDark);
            for (int i = 0; i < 6; ++i) rubble(L, rng.range(-ha - 1.5f, ha + 1.5f), (i & 1 ? 1.f : -1.f) * (hb + rng.range(0.4f, 1.4f)), rng.range(0.25f, 0.5f), Mat::CastleStone);
        }
        if (grand && !ruin) {                                                                  // the bell turret
            vec2 t = L.at(ha - 1.0f, 0);
            k.box(BS_MASON, 0, t.x - 1.1f, wh, t.y - 1.1f, t.x + 1.1f, ridge + 2.2f, t.y + 1.1f);
            k.air(t.x - 0.7f, ridge + 0.4f, t.y - 1.2f, t.x + 0.7f, ridge + 1.7f, t.y + 1.2f);
            k.air(t.x - 1.2f, ridge + 0.4f, t.y - 0.7f, t.x + 1.2f, ridge + 1.7f, t.y + 0.7f);
            k.cyl(CS_PLAIN, Mat::Brass, t.x, ridge + 0.7f, t.y, 0.35f, 0.6f);
            roof(t.x, ridge + 2.2f, t.y, 1.5f, 5.2f, 3, Mat::Slate);
        }
    }
    // a round tower under a witch's hat (a watch post, a wizard's tower)
    void roundTower(vec2 c, float R, float top, float hat, int slits, uint8_t cap) {
        tower(c.x, c.y, R, top, 0, slits);
        roof(c.x, top, c.y, R + 0.45f, hat, 2, cap);
    }
    void well(vec2 c) {
        k.cyl(CS_WELL, 0, c.x, 0, c.y, 0.85f, 0.85f);
        for (int s = -1; s <= 1; s += 2) addPrim(P_BEAM, k.W(c.x + s * 0.8f, 0, c.y), k.W(c.x + s * 0.8f, 2.3f, c.y), 2.6f, 2.6f, Mat::Plank, 0, rng.next());
        addPrim(P_BEAM, k.W(c.x - 0.85f, 2.1f, c.y), k.W(c.x + 0.85f, 2.1f, c.y), 2.2f, 2.2f, Mat::PlankDark, 0, rng.next());
        roof(c.x, 2.25f, c.y, 1.25f, 1.5f, 1, Mat::Slate);
    }
    void pillory(vec2 c) {
        k.box(BS_MASON, 0, c.x - 0.9f, 0, c.y - 0.7f, c.x + 0.9f, 0.3f, c.y + 0.7f);
        for (int s = -1; s <= 1; s += 2) addPrim(P_BEAM, k.W(c.x + s * 0.6f, 0.3f, c.y), k.W(c.x + s * 0.6f, 1.9f, c.y), 2.6f, 2.6f, Mat::Timber, 0, rng.next());
        k.box(BS_PLANKS_X, Mat::PlankDark, c.x - 0.75f, 1.35f, c.y - 0.05f, c.x + 0.75f, 1.75f, c.y + 0.05f);
        k.air(c.x - 0.11f, 1.45f, c.y - 0.06f, c.x + 0.11f, 1.67f, c.y + 0.06f);
    }
    // an open shed: posts, a back wall of boards, a roof of thatch
    void shed(const Lot& L, float ha, float hb) {
        for (int i = 0; i < 4; ++i) { vec2 p = L.at((i & 1) ? ha : -ha, (i & 2) ? hb : -hb); addPrim(P_BEAM, k.W(p.x, 0, p.y), k.W(p.x, 2.5f, p.y), 2.8f, 2.8f, Mat::Timber, 0, rng.next()); }
        lbox(L, BS_PLANKS_Y, Mat::Plank, -ha, 0, -hb, -ha + 0.15f, 2.3f, hb);
        lbox(L, BS_THATCH, 0, -ha - 0.4f, 2.4f, -hb - 0.4f, ha + 0.4f, 2.65f, hb + 0.4f);
        lbox(L, BS_THATCH, 0, -ha + 0.5f, 2.65f, -hb - 0.2f, ha - 0.5f, 2.85f, hb + 0.2f);
    }

    // One point of interest of a district on its lot. alive: false in a settlement that lies abandoned.
    void building(const Lot& L, int kind, bool alive, int wealth) {
        using namespace worldgen;
        const int plaster = 1 + (int)(rng.next() % 4u);
        switch (kind) {
        case SB_FLOPHOUSE: case SB_TAVERN_POOR: case SB_TAVERN: case SB_TAVERN_RICH: {
            const bool rich = kind == SB_TAVERN_RICH, poor = kind == SB_TAVERN_POOR || kind == SB_FLOPHOUSE;
            const float ha = rich ? 4.4f : 3.8f, hb = rich ? 4.6f : (poor ? 3.4f : 4.2f), wh = rich ? 3.2f : 2.8f;
            lhouse(L, ha, hb, wh, 1 | 8, plaster | (poor ? 64 : 8) | (rich ? 16 : 0));
            if (kind != SB_FLOPHOUSE) {                                                        // a counter, casks, a table
                lbox(L, BS_PLANKS_X, Mat::PlankDark, -ha + 1.4f, 0, hb - 1.5f, ha - 1.6f, 1.05f, hb - 1.15f);
                vec2 c0 = L.at(-ha + 0.9f, hb - 0.8f), c1 = L.at(-ha + 1.8f, hb - 0.7f), t = L.at(0.4f, -hb * 0.45f);
                k.barrel(c0.x, 0, c0.y); k.barrel(c1.x, 0, c1.y);
                k.table(t.x, 0, t.y, 0.6f, 0.45f);
                if (alive) lspot(L, 0.2f, hb - 0.75f, 3);                                       // the keeper, behind the counter
            } else for (int i = 0; i < 3; ++i) lbox(L, BS_PLAIN, Mat::LinenDark, -ha + 0.6f + i * 1.5f, 0, hb - 2.3f, -ha + 1.4f + i * 1.5f, 0.15f, hb - 0.5f);     // pallets on the floor
            lsign(L, ha, 1.35f, 0);
            break;
        }
        case SB_SHOP_POOR: case SB_SHOP: case SB_SHOP_RICH: case SB_FORTUNE: case SB_EXOTIC: case SB_APOTHECARY: case SB_BLACKMARKET: {
            const bool rich = kind == SB_SHOP_RICH || kind == SB_EXOTIC, poor = kind == SB_SHOP_POOR || kind == SB_FORTUNE;
            const float ha = rich ? 4.2f : 3.6f, hb = rich ? 4.0f : 3.3f;
            lhouse(L, ha, hb, rich ? 3.0f : 2.7f, 8, plaster | (poor ? 64 : 8) | (rich ? 16 : 0));
            lbox(L, BS_PLANKS_X, Mat::Plank, -0.6f, 0, -hb + 0.9f, -0.2f, 0.9f, hb - 0.9f);     // the counter, across the room
            static const uint8_t wares[4][3] = { { Mat::Fruit, Mat::Linen, Mat::Leather }, { Mat::Steel, Mat::Brass, Mat::ClothBlue }, { Mat::Gem, Mat::Gold, Mat::ClothPurple }, { Mat::GlowShroom, Mat::Leaf2, Mat::Bone } };
            const int w = kind == SB_APOTHECARY || kind == SB_FORTUNE ? 3 : (kind == SB_EXOTIC || kind == SB_SHOP_RICH ? 2 : (kind == SB_SHOP ? 1 : 0));
            for (int i = 0; i < 3; ++i) lbox(L, BS_PLAIN, wares[w][i], -0.55f, 0.9f, -1.0f + i * 0.8f, -0.25f, 1.0f, -0.6f + i * 0.8f);
            { vec2 c0 = L.at(-ha + 0.8f, -hb + 0.8f); k.crate(c0.x, 0, c0.y, 0.32f); vec2 c1 = L.at(-ha + 0.8f, hb - 0.8f); k.barrel(c1.x, 0, c1.y); }
            if (alive) lspot(L, -1.3f, 0, 7);                                                   // the merchant, behind it
            if (kind != SB_BLACKMARKET) lsign(L, ha, 1.3f, 4);                                  // the black market hangs out no sign
            break;
        }
        case SB_SAFEHOUSE: lhouse(L, 3.6f, 3.2f, 2.6f, 2, 4 | 32); break;                       // shuttered and plain
        case SB_HOVEL: {
            lhouse(L, 2.6f, 2.4f, 2.2f, 1 | 4, 4 | 64);
            for (int i = 0; i < 3; ++i) { vec2 p = L.at(3.4f + rng.range(0.f, 0.8f), -1.8f + i * 1.5f); addPrim(P_SKULL, k.W(p.x, 0.12f, p.y), vec3(0), rng.range(4.0f, 5.0f), 0, Mat::Bone, 0, rng.next()); }
            if (alive) llight(L, 3.0f, 0.6f, 1.6f, vec3(0.5f, 1.6f, 0.6f));
            break;
        }
        case SB_GRAVEYARD: {
            for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) {
                vec2 p = L.at(-3.0f + i * 3.0f + rng.range(-0.4f, 0.4f), -3.0f + j * 3.0f + rng.range(-0.4f, 0.4f));
                addPrim(P_GRAVE, k.W(p.x, 0, p.y), vec3(0), rng.range(6.5f, 9.5f), rng.range(20.f, 32.f), 0, 0, rng.next() & ~1u);
            }
            for (int e = 0; e < 4; ++e) {                                                      // a fence round it, open toward the street
                vec2 a = L.at((e == 0 || e == 3) ? -4.6f : 4.6f, (e < 2) ? -4.6f : 4.6f), b = L.at((e == 0 || e == 1) ? 4.6f : -4.6f, (e == 1 || e == 2) ? 4.6f : -4.6f);
                if (e == 1) continue;
                addPrim(P_FENCE, k.W(a.x, 0, a.y), k.W(b.x, 0, b.y), 0, 0, 0, 0, rng.next());
            }
            break;
        }
        case SB_SHEDS: {
            Lot a = L, b = L; a.c = L.at(0, -2.6f); b.c = L.at(0, 2.6f);
            shed(a, 2.6f, 2.0f); shed(b, 2.6f, 2.0f);
            for (int i = 0; i < 4; ++i) { vec2 p = a.at(-1.6f + i * 0.9f, rng.range(-1.2f, 1.2f)); if (i & 1) k.barrel(p.x, 0, p.y); else k.crate(p.x, 0, p.y, 0.34f); }
            { vec2 p0 = b.at(-1.9f, -1.4f), p1 = b.at(-0.9f, -0.5f); k.box(BS_HAY, 0, std::min(p0.x, p1.x), 0, std::min(p0.y, p1.y), std::max(p0.x, p1.x), 0.5f, std::max(p0.y, p1.y)); }
            break;
        }
        case SB_STOCKS: {
            pillory(L.at(1.5f, -1.6f)); pillory(L.at(1.5f, 1.6f));
            lbox(L, BS_MASON, 0, -2.2f, 0, -2.4f, -0.4f, 0.5f, 2.4f);                           // the scaffold
            { vec2 g = L.at(-1.3f, 0); addPrim(P_BEAM, k.W(g.x, 0.5f, g.y), k.W(g.x, 4.2f, g.y), 3.2f, 3.2f, Mat::Timber, 0, rng.next()); vec2 e = L.at(-1.3f, 1.4f); addPrim(P_BEAM, k.W(g.x, 4.1f, g.y), k.W(e.x, 4.1f, e.y), 2.6f, 2.6f, Mat::Timber, 0, rng.next()); }
            break;
        }
        case SB_TEMPLE: chapel(L, 4.2f, 2.8f, 4.2f, false, false, alive); if (alive) lsign(L, 4.2f, 1.6f, 1); break;
        case SB_CHAPEL: chapel(L, 3.4f, 2.4f, 3.6f, false, false, alive); if (alive) lsign(L, 3.4f, 1.5f, 1); break;
        case SB_TEMPLE_MAJOR: chapel(L, 4.7f, 3.4f, 5.4f, true, false, alive); if (alive) lsign(L, 4.7f, 1.7f, 1); break;
        case SB_TEMPLE_RUIN: chapel(L, 4.2f, 2.9f, 4.4f, false, true, 0); break;
        case SB_HOLY: {                                                                        // a spring under a canopy of stone, lit day and night
            k.cyl(CS_WELL, 0, L.c.x, 0, L.c.y, 1.3f, 0.6f);
            for (int i = 0; i < 4; ++i) { vec2 p = L.at((i & 1) ? 1.7f : -1.7f, (i & 2) ? 1.7f : -1.7f); k.cyl(CS_MASON, 0, p.x, 0, p.y, 0.3f, 3.2f); }
            lbox(L, BS_MASON, 0, -2.1f, 3.2f, -2.1f, 2.1f, 3.6f, 2.1f);
            roof(L.c.x, 3.6f, L.c.y, 2.5f, 2.6f, 1, Mat::Slate);
            k.box(BS_PLAIN, Mat::HolyGlow, L.c.x - 0.12f, 0.6f, L.c.y - 0.12f, L.c.x + 0.12f, 0.9f, L.c.y + 0.12f);
            k.light(L.c.x, 1.6f, L.c.y, vec3(1.8f, 1.7f, 1.2f));
            if (alive) lspot(L, 3.2f, 0, 4);
            break;
        }
        case SB_SHRINE: {                                                                      // forbidden: black stone, a rune that glows, bones about it
            lbox(L, BS_PLAIN, Mat::Basalt, -1.2f, 0, -1.2f, 1.2f, 0.5f, 1.2f);
            lbox(L, BS_PLAIN, Mat::BasaltDark, -0.45f, 0.5f, -0.45f, 0.45f, 2.6f, 0.45f);
            lbox(L, BS_PLAIN, Mat::RuneGlow, 0.45f, 1.3f, -0.2f, 0.5f, 1.9f, 0.2f);
            k.light(L.at(1.4f, 0).x, 1.6f, L.at(1.4f, 0).y, vec3(0.3f, 1.5f, 0.9f));
            for (int i = 0; i < 5; ++i) { vec2 p = L.at(rng.range(1.5f, 3.2f), rng.range(-2.4f, 2.4f)); addPrim(P_SKULL, k.W(p.x, 0.12f, p.y), vec3(0), rng.range(4.0f, 5.0f), 0, Mat::Bone, 0, rng.next()); }
            for (int e = 0; e < 2; ++e) { vec2 a = L.at(-3.6f, e ? 3.6f : -3.6f), b = L.at(3.6f, e ? 3.6f : -3.6f); addPrim(P_FENCE, k.W(a.x, 0, a.y), k.W(b.x, 0, b.y), 0, 0, 0, 0, rng.next()); }
            break;
        }
        case SB_GUILD: case SB_MANOR: case SB_LIBRARY: case SB_LECTURE: case SB_BATH: case SB_THEATER: {
            const bool stone = kind == SB_BATH || kind == SB_THEATER || kind == SB_LIBRARY;
            lhouse(L, 4.5f, 4.7f, 3.3f, kind == SB_MANOR ? 1 | 2 : 1 | 8, plaster | 8 | (stone || kind == SB_MANOR ? 16 : 0));
            if (kind == SB_LIBRARY) for (int i = 0; i < 3; ++i) lbox(L, BS_PLANKS_Y, Mat::PlankDark, -3.6f + i * 2.2f, 0, -4.2f, -3.0f + i * 2.2f, 2.2f, -1.2f);       // shelves
            if (kind == SB_LECTURE || kind == SB_THEATER) for (int i = 0; i < 4; ++i) lbox(L, BS_PLANKS_X, Mat::PlankDark, -2.6f + i * 1.3f, 0, -3.0f, -2.2f + i * 1.3f, 0.45f, 3.0f);   // benches
            if (kind == SB_BATH) { lbox(L, BS_MASON, 0, -3.2f, 0, -3.0f, 1.2f, 0.5f, 3.0f); lbox(L, BS_PLAIN, Mat::Water0, -2.9f, 0.2f, -2.7f, 0.9f, 0.45f, 2.7f); }
            if (kind == SB_GUILD) { vec2 f = L.at(4.7f, -3.6f); flag(f.x, 3.0f, f.y, Mat::ClothBlueDark); }
            if (alive && wealth > 0) lspot(L, 6.2f, 1.5f, 1);
            break;
        }
        case SB_WATCH: case SB_GARRISON: {
            const bool big = kind == SB_GARRISON;
            roundTower(L.c, big ? 3.4f : 2.6f, big ? 9.4f : 7.6f, big ? 7.0f : 6.0f, big ? 6 : 4, Mat::Slate);
            { vec2 f = L.at(0, 0); flag(f.x, (big ? 9.4f : 7.6f) + (big ? 6.8f : 5.8f), f.y, Mat::ClothRedDark); }
            if (big) for (int i = 0; i < 2; ++i) { vec2 p = L.at(4.6f, i ? 2.2f : -2.2f); addPrim(P_BEAM, k.W(p.x, -0.3f, p.y), k.W(p.x, 1.75f, p.y), 2.2f, 2.2f, Mat::Timber, 0, rng.next()); k.cyl(CS_HAYSTACK, 0, p.x, 0.75f, p.y, 0.2f, 0.7f); }
            if (alive) { lspot(L, big ? 5.0f : 4.0f, 0.8f, 2); if (big) { lspot(L, 5.0f, -1.6f, 2); lspot(L, 3.6f, 3.6f, 2); } }
            { vec2 p = L.at(big ? 3.6f : 2.8f, 0); k.sconce(p.x, 2.2f, p.y, 0.8f); }
            break;
        }
        case SB_WIZARD: {
            roundTower(L.c, 2.3f, 12.5f, 7.5f, 3, Mat::SlateDark);
            k.box(BS_PLAIN, Mat::ArcaneGlow, L.c.x - 0.15f, 19.6f, L.c.y - 0.15f, L.c.x + 0.15f, 19.9f, L.c.y + 0.15f);
            k.light(L.c.x, 20.4f, L.c.y, vec3(0.9f, 0.5f, 2.2f));
            { vec2 p = L.at(2.5f, 0); k.box(BS_DOOR, Mat::Plank, p.x - 0.5f, 0, p.y - 0.5f, p.x + 0.5f, 2.1f, p.y + 0.5f); }
            break;
        }
        case SB_CASTLE: {                                                                      // a keep: a square of masonry with a turret at every corner
            lbox(L, BS_MASON, 0, -4.0f, -0.9f, -4.0f, 4.0f, 9.0f, 4.0f);
            lair(L, -3.2f, 0, -3.2f, 3.2f, 4.2f, 3.2f);
            lbox(L, BS_PAVED, 0, -3.2f, -0.2f, -3.2f, 3.2f, 0, 3.2f);
            lair(L, 3.1f, 0, -0.9f, 4.1f, 3.0f, 0.9f, true);
            for (int i = 0; i < 4; ++i) { vec2 p = L.at((i & 1) ? 4.0f : -4.0f, (i & 2) ? 4.0f : -4.0f); roundTower(p, 1.5f, 10.6f, 4.6f, 3, Mat::Slate); }
            for (int e = 0; e < 4; ++e) {                                                      // merlons
                for (float t = -3.2f; t <= 3.21f; t += 1.6f) { vec2 p = e < 2 ? L.at(e ? 3.8f : -3.8f, t) : L.at(t, e == 2 ? 3.8f : -3.8f); k.box(BS_MASON, 0, p.x - 0.35f, 9.0f, p.y - 0.35f, p.x + 0.35f, 9.7f, p.y + 0.35f); }
            }
            { vec2 f = L.at(0, 0); flag(f.x, 9.0f, f.y, Mat::ClothPurpleDark); }
            llight(L, 0, 2.6f, 0, kLampLight * 0.8f);
            { vec2 p = L.at(4.15f, 1.6f), q = L.at(4.15f, -1.6f); k.sconce(p.x, 2.3f, p.y, 0.8f); k.sconce(q.x, 2.3f, q.y, 0.8f); }
            if (alive) { lspot(L, 5.2f, 1.4f, 2); lspot(L, 5.2f, -1.4f, 2); }
            break;
        }
        default: {                                                                             // an ordinary house of the district
            static const int looks[3][4] = { { 4 | 64, 1 | 64, 4 | 32, 2 | 64 }, { 1, 2 | 8, 3, 4 | 8 }, { 1 | 8 | 16, 3 | 8, 2 | 8 | 16, 1 | 8 } };
            const float ha = wealth == 0 ? rng.range(2.5f, 3.1f) : rng.range(3.0f, 3.9f), hb = wealth == 0 ? rng.range(2.3f, 2.9f) : rng.range(2.7f, 3.6f);
            lhouse(L, ha, hb, wealth == 2 ? 2.8f : 2.6f, (int)(rng.next() & 7u), looks[wealth][rng.next() & 3u]);
            break;
        }
        }
    }
};

// What paves a place inside a town or a settlement: 0 nothing (a village's greens), 1 cobbles, 2 the trodden earth of
// a village street. Only asked where townBox says the place lies within the edge.
static int pavingAt(float x, float z) {
    for (const worldgen::Settlement& s : gPlan.settlements) {
        if (s.box(x, z) >= 0.5f) continue;
        if (s.plan.type != worldgen::SE_VILLAGE) return 1;
        const vec2 d = vec2(x, z) - s.c, uv(dot(d, s.U()), dot(d, s.V()));
        const float P = worldgen::SettlePlan::kPitch, B = worldgen::SettlePlan::kBlock * 0.5f;
        auto off = [&](float t, int n) { float f = t / P + (n - 1) * 0.5f; return std::fabs(f - std::floor(f + 0.5f)) * P; };     // distance to the middle of the nearest block along one side
        const bool street = off(uv.x, s.plan.cols) > B || off(uv.y, s.plan.rows) > B;
        return street ? 2 : 0;
    }
    return 1;
}

static SettlementInfo settlementInfo(const worldgen::Settlement& s, bool ruined) {
    SettlementInfo si{};
    snprintf(si.name, sizeof(si.name), "%s", s.plan.name.c_str());
    si.pos = vec3(s.c.x, s.y, s.c.y);
    si.half = s.worldHalf();
    const vec2 g = s.gate();
    si.gate = vec3(g.x, s.y, g.y);
    si.type = (uint8_t)s.plan.type; si.alignment = (uint8_t)s.plan.alignment; si.dir = (uint8_t)s.dir;
    si.districts = (uint8_t)std::min<size_t>(s.plan.districts.size(), 8); si.seat = (uint8_t)s.plan.seat; si.walled = s.plan.walled(); si.ruined = ruined;
    for (int i = 0; i < si.districts; ++i) {
        const worldgen::SettleDistrict& d = s.plan.districts[(size_t)i];
        const vec2 c = s.toWorld(s.plan.blockCentre(d.cell));
        si.d[i].pos = vec3(c.x, s.y, c.y);
        si.d[i].type = (uint8_t)d.roll; si.d[i].roll = (uint8_t)d.roll; si.d[i].pois = (uint8_t)d.pois;
        for (int k = 0; k < 4; ++k) si.d[i].poi[k] = (uint8_t)(k < d.pois ? worldgen::districtBuilding(d.roll, d.poi[k]) : 0);
    }
    return si;
}

// ruined: the development of its hex left it abandoned (nobody lives there, no lamp burns).
void buildSettlement(WorldInfo& info, uint32_t seed, const worldgen::Settlement& s, bool ruined) {
    using worldgen::SettlePlan;
    const SettlePlan& sp = s.plan;
    noise::Rng rng(seed ^ (0x5E771Eu + s.id * 0x9E3779B1u));
    Kit k(info, rng);
    k.frame(s.c, s.dir, s.y);
    SettleKit tk(k, info, rng);
    const vec2 H = sp.half();
    const float P = SettlePlan::kPitch, gv = sp.gateV();
    const bool alive = !ruined;

    // ---- the wall of a town or a city: a curtain with a tower at every corner and a gatehouse on the gate street ----
    if (sp.walled()) {
        const float WT = 1.5f, WH = sp.type == worldgen::SE_TOWN ? 4.0f : 4.8f;
        tk.wall(-H.x, -H.y, H.x, -H.y + WT, WH, TownKit::side(-k.V));
        tk.wall(-H.x, H.y - WT, H.x, H.y, WH, TownKit::side(k.V));
        tk.wall(-H.x, -H.y, -H.x + WT, H.y, WH, TownKit::side(-k.U));
        tk.wall(H.x - WT, -H.y, H.x, H.y, WH, TownKit::side(k.U));
        for (int i = 0; i < 4; ++i) {
            const float tu = (i & 1) ? H.x - 0.6f : -H.x + 0.6f, tv = (i & 2) ? H.y - 0.6f : -H.y + 0.6f;
            tk.tower(tu, tv, 2.8f, WH + 3.2f, 0, 6);
            tk.roof(tu, WH + 3.2f, tv, 3.25f, 6.6f, 2, Mat::Slate);
        }
        tk.wall(H.x - 4.2f, gv - 4.2f, H.x + 1.0f, gv + 4.2f, WH + 2.4f, 15);
        for (int sg = -1; sg <= 1; sg += 2) {
            tk.tower(H.x + 0.8f, gv + sg * 4.4f, 1.9f, WH + 4.6f, 0, 4);
            tk.roof(H.x + 0.8f, WH + 4.6f, gv + sg * 4.4f, 2.35f, 5.4f, 2, Mat::Slate);
        }
        tk.flag(H.x + 0.8f, WH + 9.8f, gv + 4.4f, sp.alignment == worldgen::AL_CHAOTIC ? Mat::Black : Mat::ClothRedDark);
        k.air(H.x - 4.4f, 0, gv - 1.7f, H.x + 1.2f, 4.0f, gv + 1.7f, 3);
        k.box(BS_GRID, Mat::Iron, H.x + 0.1f, 2.6f, gv - 1.7f, H.x + 0.2f, 3.6f, gv + 1.7f);
        if (alive) { k.sconce(H.x + 1.15f, 2.2f, gv - 2.5f, 0.8f); k.sconce(H.x + 1.15f, 2.2f, gv + 2.5f, 0.8f); k.light(H.x - 1.6f, 2.6f, gv, kTorchLight * 0.5f); }
        if (alive) { k.spot(H.x - 5.6f, 0, gv + 1.9f, 2, ES_TOWN, 0); k.spot(H.x + 3.4f, 0, gv - 2.2f, 2, ES_TOWN, 0); }
    } else {
        // a village: a post with its name board where the road comes in
        tk.postSign(vec2(H.x - 0.6f, gv + 2.6f), vec2(0, 1), vec2(1, 0), 4);
    }

    // ---- the districts ----
    std::vector<int> districtOf((size_t)(sp.cols * sp.rows), -1);
    for (size_t i = 0; i < sp.districts.size(); ++i) districtOf[(size_t)sp.districts[i].cell] = (int)i;
    for (int cell = 0; cell < sp.cols * sp.rows; ++cell) {
        const vec2 bc = sp.blockCentre(cell);
        const int di = districtOf[(size_t)cell];
        if (di < 0) {
            // a block no die fell on: a green with a pond's worth of reeds, a haystack, a fenced paddock
            k.cyl(CS_HAYSTACK, 0, bc.x - 4.f, 0, bc.y + 3.f, 1.1f, 1.5f);
            const vec2 corner[4] = { bc + vec2(-7.f, -7.f), bc + vec2(7.f, -7.f), bc + vec2(7.f, 7.f), bc + vec2(-7.f, 7.f) };
            for (int e = 0; e < 3; ++e) addPrim(P_FENCE, k.W(corner[e].x, 0, corner[e].y), k.W(corner[e + 1].x, 0, corner[e + 1].y), 0, 0, 0, 0, rng.next());
            if (alive) k.spot(bc.x + 2.f, 0, bc.y - 2.f, 1, ES_TOWN, 0);
            continue;
        }
        const worldgen::SettleDistrict& d = sp.districts[(size_t)di];
        const int wealth = d.roll <= worldgen::DS_LOW ? 0 : (d.roll == worldgen::DS_ARTISAN || d.roll == worldgen::DS_MARKET || d.roll == worldgen::DS_UNIVERSITY ? 1 : 2);
        // four lots; the points of interest take them in the order the dice gave, the doors on the streets about the block
        int order[4] = { 0, 1, 2, 3 };
        for (int i = 3; i > 0; --i) std::swap(order[i], order[rng.next() % (uint32_t)(i + 1)]);
        for (int li = 0; li < 4; ++li) {
            const int lot = order[li];
            const float su = (lot & 1) ? 1.f : -1.f, sv = (lot & 2) ? 1.f : -1.f;
            SettleKit::Lot L;
            L.c = bc + vec2(su * 5.6f, sv * 5.6f);
            const bool faceU = ((lot ^ (lot >> 1) ^ cell) & 1) != 0;
            L.door = faceU ? (su > 0 ? 0 : 1) : (sv > 0 ? 2 : 3);
            if (li < d.pois) tk.building(L, worldgen::districtBuilding(d.roll, d.poi[li]), alive, wealth);
            else if (rng.f() < (sp.type == worldgen::SE_VILLAGE ? 0.5f : 0.8f)) tk.building(L, worldgen::SB_HOUSE, alive, wealth);
        }
        // the middle of the block: the market's stalls, a well, and over the seat of government its flag
        if (d.roll == worldgen::DS_MARKET) { tk.stall(bc.x - 0.2f, bc.y - 0.1f, (int)(rng.next() % 3u)); if (alive) k.spot(bc.x - 0.2f, 0, bc.y - 1.0f, 7, ES_TOWN, 0); }
        else if (d.seat || (rng.next() & 1u)) tk.well(bc);
        if (d.seat) {
            const vec2 f = bc + vec2(1.9f, 1.9f);
            k.box(BS_MASON, 0, f.x - 0.5f, 0, f.y - 0.5f, f.x + 0.5f, 0.6f, f.y + 0.5f);
            tk.flag(f.x, 0.6f, f.y, Mat::Gold);
            addPrim(P_BEAM, k.W(f.x, 0.6f, f.y), k.W(f.x, 7.6f, f.y), 1.6f, 1.6f, Mat::BowWood, 0, rng.next());
            k.box(BS_BANNER, sp.alignment == worldgen::AL_CHAOTIC ? Mat::Black : (sp.alignment == worldgen::AL_NEUTRAL ? Mat::ClothBlueDark : Mat::ClothRedDark), f.x + 0.05f, 5.0f, f.y - 0.05f, f.x + 1.5f, 7.4f, f.y + 0.05f);
        }
        if (alive) k.spot(bc.x + (cell & 1 ? 12.6f : -12.6f), 0, bc.y + 3.f, 1, ES_TOWN, 0);    // someone in the street beside it
    }
    // ---- lamps where the streets cross, and one inside the gate ----
    if (alive) {
        for (int j = 0; j <= sp.rows; ++j) for (int i = 0; i <= sp.cols; ++i) {
            if ((i == 0 || i == sp.cols) && (j == 0 || j == sp.rows)) continue;
            if (sp.type == worldgen::SE_VILLAGE && !((i + j) & 1)) continue;
            const float u = (i - sp.cols * 0.5f) * P, v = (j - sp.rows * 0.5f) * P;
            tk.lamp(clamp(u, -H.x + 2.6f, H.x - 2.6f) + 1.4f * (i == sp.cols ? -1.f : 1.f), clamp(v, -H.y + 2.6f, H.y - 2.6f) + 1.4f * (j == sp.rows ? -1.f : 1.f), vec2(i == sp.cols ? 1 : -1, 0));
        }
    }
    info.settlements.push_back(settlementInfo(s, ruined));
}
