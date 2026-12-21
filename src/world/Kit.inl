// Included in WorldGen.cpp. A small builder for set pieces that are authored in their own frame:
// u and v are meters along two horizontal axes that may point along any of the four world directions,
// y is meters above the frame's base. Everything is snapped to whole voxels.

struct Kit {
    WorldInfo& info;
    noise::Rng& rng;
    vec2 o{0};                 // world position of the frame's origin, meters
    vec2 U{1, 0}, V{0, 1};     // world directions of u and v (unit, axis-aligned)
    float y0 = 0;              // world height of y = 0, meters

    Kit(WorldInfo& i, noise::Rng& r) : info(i), rng(r) {}
    void frame(vec2 origin, int dir, float base) { o = origin; U = worldgen::Plan::dirVec(dir); V = vec2(-U.y, U.x); y0 = base; }

    vec3 M(float u, float y, float v) const { vec2 w = o + U * u + V * v; return vec3(w.x, y0 + y, w.y); }      // meters
    vec3 W(float u, float y, float v) const { return round(M(u, y, v) * VPM); }                                 // voxels
    void span(float u0, float ya, float v0, float u1, float yb, float v1, vec3& a, vec3& b) const {
        vec3 p = W(u0, ya, v0), q = W(u1, yb, v1);
        a = min(p, q); b = max(p, q);
    }
    // a set piece the game draws as a model (PropKind) standing at (u, y, v), its front toward (fu, fv); size: its height, or its length for the long ones
    void prop(int kind, float u, float y, float v, float fu, float fv, float size) {
        const vec3 p0 = M(u, y, v), p1 = M(u + fu, y, v + fv);
        info.props.push_back(p0); info.props.push_back(vec3((float)kind, std::atan2(p1.x - p0.x, p1.z - p0.z), size));
    }
    static int dirCode(vec2 d) { return d.x > 0.5f ? 0 : d.x < -0.5f ? 1 : d.y > 0.5f ? 2 : 3; }

    void box(int style, uint8_t mat, float u0, float ya, float v0, float u1, float yb, float v1, float ra = 0) {
        vec3 a, b; span(u0, ya, v0, u1, yb, v1, a, b);
        addPrim(P_BOXM, a, b, ra, 0, mat, (uint8_t)style, rng.next());
    }
    // a box with both of its style's numbers (see the style in evalStructure)
    void boxr(int style, uint8_t mat, float u0, float ya, float v0, float u1, float yb, float v1, float ra, float rb) {
        vec3 a, b; span(u0, ya, v0, u1, yb, v1, a, b);
        addPrim(P_BOXM, a, b, ra, rb, mat, (uint8_t)style, rng.next());
    }
    // A steep saddle roof over the box, ridge at yTop along u or along v. cover: Mat::Slate, RoofTile or Thatch.
    // gable: the walls under its ends (0 none, 1-4 timber frame in white, ochre, red, grey plaster, 5 masonry, 6 boards);
    // over: the overhang in meters (the box includes it); sag in meters.
    void gable(float u0, float y, float v0, float u1, float yTop, float v1, bool alongU, uint8_t cover, int gableKind, float over, float sag = 0.1f) {
        vec3 a, b; span(u0, y, v0, u1, yTop, v1, a, b);
        bool alongX = std::fabs((alongU ? U : V).x) > 0.5f;
        addPrim(P_GABLE, a, b, std::round(over * VPM), sag * VPM, cover, (uint8_t)((alongX ? 1 : 0) | (gableKind << 1)), rng.next());
    }
    // arch: 0 a plain box, 1 a passage along u under a round arch, 2 a passage along v, 3 and 4 the same under pointed arches
    void air(float u0, float ya, float v0, float u1, float yb, float v1, int arch = 0) {
        vec3 a, b; span(u0, ya, v0, u1, yb, v1, a, b);
        int code = 0;
        if (arch) {
            bool alongX = std::fabs((arch == 1 || arch == 3 ? U : V).x) > 0.5f;
            code = (alongX ? 1 : 2) + (arch >= 3 ? 2 : 0);
            // the part below the spring of the arch is a plain box (plain boxes are cheap to generate)
            float hw = (alongX ? b.z - a.z : b.x - a.x) * (arch >= 3 ? 0.866f : 0.5f), sy = std::floor(b.y - hw);
            if (sy > a.y + 8.f) { addPrim(P_AIR, a, vec3(b.x, sy, b.z), 0, 0, 0, 0, rng.next()); a.y = sy; }
        }
        addPrim(P_AIR, a, b, 0, 0, 0, (uint8_t)code, rng.next());
    }
    void cyl(int style, uint8_t mat, float u, float y, float v, float R, float H) {
        addPrim(P_CYLM, W(u, y, v), vec3(0), std::round(R * VPM), std::round(H * VPM), mat, (uint8_t)style, rng.next());
    }
    // a flight of steps filling the box, rising toward dir (0 +u, 1 -u, 2 +v, 3 -v); look: 0 castle, 1 dungeon, 2 dwarven, 3 wooden
    void stairs(float u0, float ylo, float v0, float u1, float yhi, float v1, int dir, int look) {
        vec3 a, b; span(u0, ylo, v0, u1, yhi, v1, a, b);
        vec2 d = dir == 0 ? U : dir == 1 ? -U : dir == 2 ? V : -V;
        addPrim(P_STAIRS, a, b, 0, 0, (uint8_t)look, (uint8_t)dirCode(d), rng.next());
    }
    void beam(uint8_t mat, vec3 a, vec3 b, float r, int style = 0) { addPrim(P_BEAM, a, b, r * VPM, r * VPM, mat, (uint8_t)style, rng.next()); }
    void light(float u, float y, float v, vec3 color) { info.lights.push_back({ M(u, y, v), color }); }
    void torch(float u, float y, float v, float k = 1.f) {
        addPrim(P_TORCH, W(u, y, v), vec3(0), 0, 0, Mat::TorchWood, 0, rng.next());
        info.lights.push_back({ M(u, y + 0.48f, v), kTorchLight * k });
    }
    void sconce(float u, float y, float v, float k = 1.f) {                 // a torch in an iron bracket on a wall
        box(BS_PLAIN, Mat::Iron, u - 0.075f, y - 0.075f, v - 0.075f, u + 0.075f, y, v + 0.075f);
        torch(u, y, v, k);
    }
    void brazier(float u, float y, float v, float R = 0.45f, float H = 1.1f, float k = 1.25f) {
        cyl(CS_BOWL, Mat::Iron, u, y, v, R, H);
        info.lights.push_back({ M(u, y + H + 0.35f, v), kTorchLight * k });
    }
    void spot(float u, float y, float v, int tier, int site, int flags) {
        info.encounters.push_back({ M(u, y + 0.05f, v), (int16_t)tier, (uint8_t)site, (uint8_t)flags });
    }
    void crate(float u, float y, float v, float s) { box(BS_CRATE, 0, u - s, y, v - s, u + s, y + 2.f * s, v + s); }
    void barrel(float u, float y, float v) { cyl(CS_BARREL, 0, u, y, v, 0.35f, 0.9f); }
    void table(float u, float y, float v, float hu, float hv) {
        box(BS_PLANKS_X, Mat::Plank, u - hu, y + 0.7f, v - hv, u + hu, y + 0.8f, v + hv);
        for (int i = 0; i < 4; ++i) {
            float lu = u + (i & 1 ? hu - 0.1f : -hu + 0.1f), lv = v + (i & 2 ? hv - 0.1f : -hv + 0.1f);
            box(BS_PLAIN, Mat::PlankDark, lu - 0.05f, y, lv - 0.05f, lu + 0.05f, y + 0.7f, lv + 0.05f);
        }
    }
};
