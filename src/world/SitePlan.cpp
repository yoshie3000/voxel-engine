#include "world/SitePlan.h"
#include <algorithm>
#include <cmath>
#include <queue>

using glm::vec2;

namespace worldgen {

namespace {

// ---- the tables ----
// Three d20 name a site. (The game is for private play; the tables are the rule book's.)
const char* kName1[20] = { "MINES", "ABBEY", "TOWER", "CAVES", "BARROW", "WARRENS", "CRYPT", "MONASTERY", "RUIN", "TUNNELS",
                           "CITADEL", "TOMB", "CASTLE", "TEMPLE", "FORTRESS", "ISLE", "KEEP", "DUNGEON", "NECROPOLIS", "SHRINE" };
const char* kName2[20] = { "CURSED", "WHISPERING", "BLEEDING", "SHROUDED", "LOST", "DEAD", "DEEPWOOD", "FALLEN", "REVENANT", "FROZEN",
                           "SHIMMERING", "CHAOS", "ABANDONED", "BLIGHTED", "FORGOTTEN", "SLUMBERING", "SAVAGE", "UNHOLY", "ENCHANTED", "IMMORTAL" };
const char* kName3[20] = { "FLAME", "GHOST", "DARKNESS", "PEAK", "BORDERLANDS", "KING", "TWILIGHT", "DEPTHS", "JEWEL", "GOD",
                           "LANDS", "STORM", "SWAMP", "RAVINE", "VALLEY", "HORDE", "SKULL", "QUEEN", "WASTES", "HERO" };

// A column of a detail table: what each face of the d6 means, and the names of the distinct results.
struct Column { uint8_t face[6]; const char* name[6]; };
const Column kNone = { { 0, 0, 0, 0, 0, 0 }, { "", "", "", "", "", "" } };
const Column kDetail[RT_COUNT][2] = {
    { kNone, kNone },                                                                                                   // empty
    { { { 0, 1, 2, 2, 3, 4 }, { "CRUDE", "RANGED", "STURDY", "ANCIENT", "LARGE", "" } },
      { { 0, 1, 2, 2, 3, 4 }, { "ENSNARING", "TOXIC", "MECHANICAL", "MAGICAL", "DEADLY", "" } } },                      // trap
    { { { 0, 1, 1, 2, 3, 4 }, { "SHORT FALL", "STUCK BARRIER", "DENSE RUBBLE", "COLLAPSING WALLS", "ENFEEBLING MAGIC", "" } }, kNone },   // minor hazard
    { { { 0, 1, 1, 2, 2, 3 }, { "SNEAKY", "MIGHTY", "CLEVER", "MUTATED", "", "" } },
      { { 0, 1, 1, 2, 2, 3 }, { "AMBUSHER", "BRUTE", "SPELLCASTER", "PARIAH", "", "" } } },                             // solo monster
    { { { 0, 1, 1, 2, 2, 3 }, { "HIDING", "CAPTIVE", "WOUNDED", "RIVAL CRAWLERS", "", "" } }, kNone },                   // NPC
    { { { 0, 1, 1, 2, 3, 4 }, { "STEALTHY", "RECKLESS", "MAGICAL", "PRIMITIVE", "ORGANIZED", "" } },
      { { 0, 1, 1, 2, 3, 4 }, { "OUTCASTS", "MINIONS", "TRICKSTERS", "VERMIN", "WARRIORS", "" } } },                    // monster mob
    { { { 0, 0, 1, 2, 3, 4 }, { "LONG FALL", "TOXIC VAPORS", "ENTRAPPING TERRAIN", "ANTIMAGIC ZONE", "DROWNING HAZARD", "" } }, kNone },  // major hazard
    { { { 0, 0, 1, 1, 2, 3 }, { "HIDDEN", "GUARDED BY A MONSTER", "PROTECTED BY A TRAP", "PROTECTED BY A HAZARD", "", "" } }, kNone },     // treasure
    { { { 0, 1, 2, 2, 2, 3 }, { "PHYSICALLY STRONGEST", "RELIGIOUS LEADER", "GUARDED BY MINIONS", "SUPREME SORCERER", "", "" } }, kNone }, // boss
};

struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) { next(); next(); }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    int die(int n) { return 1 + (int)(next() % (uint32_t)n); }
    float f() { return (next() >> 8) * (1.f / 16777216.f); }
    float range(float a, float b) { return a + (b - a) * f(); }
};
uint32_t mix(uint32_t h) { h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16; return h; }

float snap(float v, float step) { return std::round(v / step) * step; }
float rectGap(vec2 ac, vec2 ah, vec2 bc, vec2 bh) {            // distance between two rectangles (negative: they overlap)
    vec2 d = glm::abs(ac - bc) - ah - bh;
    return std::max(d.x, d.y);
}
bool overlap(vec2 alo, vec2 ahi, vec2 blo, vec2 bhi) { return alo.x < bhi.x && blo.x < ahi.x && alo.y < bhi.y && blo.y < ahi.y; }
float segDist(vec2 p, vec2 a, vec2 b) {
    vec2 ab = b - a; float t = glm::clamp(glm::dot(p - a, ab) / std::max(glm::dot(ab, ab), 1e-6f), 0.f, 1.f);
    return glm::length(p - (a + ab * t));
}

// A stretch of passage as it takes up room on the sheet.
struct Piece { vec2 lo, hi; int level; bool stair; int link; };

struct Builder {
    const SiteSpec& spec;
    SiteLayout& out;
    Rng rng;
    int first = 0;                       // index of the first room dug into the ground (after the tower's floors)
    std::vector<Piece> pieces;
    // caves: points along the tunnels, to keep tunnels apart
    struct Sample { vec2 p; float y; int link; };
    std::vector<Sample> samples;

    Builder(const SiteSpec& s, SiteLayout& o, uint32_t seed) : spec(s), out(o), rng(seed) {}
    int n() const { return (int)out.rooms.size(); }
    float levelY(int level) const { return -(level - 1) * spec.drop; }

    // ---- where the dice fall ----
    bool place() {
        const int under = n() - first;
        if (under <= 0) { out.levels = 0; return true; }
        int levels = spec.cave ? (under <= 5 ? 2 : (under <= 8 ? 3 : 4)) : (under <= 3 ? 1 : (under <= 6 ? 2 : (under <= 9 ? 3 : 4)));
        out.levels = levels;
        std::vector<int> per((size_t)levels, under / levels);
        for (int i = 0; i < under % levels; ++i) ++per[i];
        const int n1 = per[0];
        const bool have1 = spec.lo1 != spec.hi1;
        float far = 0;
        for (vec2 q : { spec.lo, spec.hi, vec2(spec.lo.x, spec.hi.y), vec2(spec.hi.x, spec.lo.y) }) far = std::max(far, glm::length(q - spec.entry));
        const float near1 = far * std::sqrt((float)n1 / (float)under) * 1.15f + 4.f;
        const float small = under >= 10 ? 0.85f : 1.f;
        for (int i = 0; i < under; ++i) {
            SiteRoom& r = out.rooms[(size_t)(first + i)];
            const bool one = i < n1;
            bool ok = false;
            for (int tries = 0; tries < 300 && !ok; ++tries) {
                if (i == 0) { r.c = spec.entry; r.half = spec.entryHalf; r.wayIn = spec.wayIn; }
                else if (spec.cave) {
                    float a = r.type == RT_BOSS || r.objective ? rng.range(6.8f, 7.8f) : (r.type == RT_MOB ? rng.range(5.8f, 6.8f) : rng.range(4.8f, 6.2f));
                    float b = a * rng.range(0.85f, 1.f);
                    if (rng.next() & 1u) std::swap(a, b);
                    r.half = vec2(a, b);
                } else {
                    float a = r.type == RT_BOSS || r.objective ? rng.range(5.f, 7.f) : (r.type == RT_MOB ? rng.range(4.f, 5.5f) : rng.range(3.f, 4.5f));
                    float b = r.type == RT_BOSS || r.objective ? rng.range(4.5f, 6.f) : (r.type == RT_MOB ? rng.range(3.5f, 5.f) : rng.range(3.f, 4.5f));
                    if (rng.next() & 1u) std::swap(a, b);
                    r.half = vec2(std::max(3.f, snap(a * small, 0.5f)), std::max(3.f, snap(b * small, 0.5f)));
                }
                if (i > 0) {
                    vec2 lo = one && have1 ? spec.lo1 : spec.lo, hi = one && have1 ? spec.hi1 : spec.hi;
                    float x = rng.range(lo.x + r.half.x, hi.x - r.half.x);
                    float z = rng.range(lo.y + r.half.y, hi.y - r.half.y);
                    r.c = vec2(std::round(x), std::round(z));
                    if (r.c.x - r.half.x < lo.x || r.c.y - r.half.y < lo.y || r.c.x + r.half.x > hi.x || r.c.y + r.half.y > hi.y) continue;
                    if (one && !have1 && glm::length(r.c - spec.entry) > near1) continue;
                }
                // built sites: the deeper rooms are sorted out below (2 is enough to test with); cave chambers know their level now
                r.level = one ? 1 : 2;
                if (spec.cave) { r.level = 1; for (int k = i, l = 0; l < levels && k >= per[(size_t)l]; ++l) { k -= per[(size_t)l]; r.level = l + 2; } }
                bool clash = false;
                for (int j = 0; j < i && !clash; ++j) clash = tooClose(r, out.rooms[(size_t)(first + j)]);
                if (i > 0) for (const SiteRect& k : spec.keepOut) clash = clash || overlap(r.c - r.half - 1.f, r.c + r.half + 1.f, k.lo, k.hi);
                if (i > 0 && spec.cave && r.level == 1) for (size_t k = 0; k + 1 < spec.keepLine.size(); ++k)
                    clash = clash || segDist(r.c, spec.keepLine[k], spec.keepLine[k + 1]) < std::max(r.half.x, r.half.y) + 4.f;
                if (!clash && spec.blocked) {
                    for (int k = 0; k < 9 && !clash; ++k) clash = spec.blocked(r.c + r.half * vec2((float)(k % 3 - 1), (float)(k / 3 - 1)), 1.5f);
                }
                if (clash) { if (i == 0) return false; continue; }
                ok = true;
            }
            if (!ok) return false;
        }
        // the dice of the first level are the first ones; the rest go down level by level as they lie farther from the way in
        std::vector<int> rest;
        for (int i = n1; i < under; ++i) rest.push_back(first + i);
        std::sort(rest.begin(), rest.end(), [&](int a, int b) {
            float da = glm::length(out.rooms[(size_t)a].c - spec.entry), db = glm::length(out.rooms[(size_t)b].c - spec.entry);
            return da != db ? da < db : a < b;
        });
        int level = 2, used = 0;
        if (!spec.cave) for (int idx : rest) {
            if (used >= per[(size_t)(level - 1)]) { ++level; used = 0; }
            out.rooms[(size_t)idx].level = level; ++used;
        }
        for (int i = 0; i < under; ++i) {
            SiteRoom& r = out.rooms[(size_t)(first + i)];
            r.y = levelY(r.level);
            if (spec.cave) r.height = r.type == RT_BOSS || r.objective ? 4.4f : (r.type == RT_MOB ? 4.f : 3.4f + 0.5f * (float)((i * 7) % 3) * 0.5f);
            else {
                r.height = r.type == RT_BOSS || r.objective ? 4.6f : (r.type == RT_MOB ? 3.4f : (i & 1 ? 3.f : 2.8f));
                if (r.level == 1) r.height = std::min(r.height, spec.topHeight);
            }
            if (i == 0 && spec.cave) r.height = 3.9f;
        }
        return true;
    }
    // Rooms keep a wall and a passage's width apart. Cave chambers two levels apart may lie over one another.
    bool tooClose(const SiteRoom& a, const SiteRoom& b) const {
        if (!spec.cave) return rectGap(a.c, a.half, b.c, b.half) < 3.f;
        if (std::abs(a.level - b.level) >= 2) return false;
        return glm::length(a.c - b.c) < std::max(a.half.x, a.half.y) + std::max(b.half.x, b.half.y) + 3.5f;
    }

    // ---- passages ----
    // 0: the stretch p-q keeps clear of the room; 1: it runs into the room squarely; 2: it scrapes along or through a wall
    int segVsRoom(vec2 p, vec2 q, const SiteRoom& r, bool endRoom) const {
        const float infl = endRoom ? 1.4f : 2.f;
        vec2 lo = glm::min(p, q) - infl, hi = glm::max(p, q) + infl;
        if (!overlap(lo, hi, r.c - r.half, r.c + r.half)) return 0;
        if (!endRoom) return 2;
        const bool alongX = std::fabs(p.y - q.y) < 1e-3f;
        float off = alongX ? std::fabs(p.y - r.c.y) : std::fabs(p.x - r.c.x), lim = (alongX ? r.half.y : r.half.x) - 1.5f;
        return off <= lim ? 1 : 2;
    }
    // The part of the stretch p-q outside rooms a and b, as distances from p.
    void outside(vec2 p, vec2 q, const SiteRoom& a, const SiteRoom& b, float& o0, float& o1) const {
        const float len = glm::length(q - p);
        o0 = 0; o1 = len;
        if (len < 1e-3f) return;
        vec2 d = (q - p) / len;
        for (const SiteRoom* r : { &a, &b }) {
            // the interval of the stretch inside this room
            float t0 = 0, t1 = len;
            for (int ax = 0; ax < 2; ++ax) {
                float o = p[ax] - r->c[ax], dd = d[ax], h = r->half[ax];
                if (std::fabs(dd) < 1e-4f) { if (std::fabs(o) >= h) { t0 = 1; t1 = 0; } continue; }
                float ta = (-h - o) / dd, tb = (h - o) / dd;
                if (ta > tb) std::swap(ta, tb);
                t0 = std::max(t0, ta); t1 = std::min(t1, tb);
            }
            if (t0 >= t1) continue;
            if (t0 <= 1e-3f) o0 = std::max(o0, t1);              // the stretch starts in this room
            else o1 = std::min(o1, t0);                           // it ends in it
        }
    }
    bool piecesFit(const std::vector<Piece>& add) const {
        for (const Piece& a : add) {
            if (a.lo.x < spec.lo.x - 0.01f || a.lo.y < spec.lo.y - 0.01f || a.hi.x > spec.hi.x + 0.01f || a.hi.y > spec.hi.y + 0.01f) return false;
            for (const SiteRect& k : spec.keepOut) if (overlap(a.lo - 0.6f, a.hi + 0.6f, k.lo, k.hi)) return false;
            for (const Piece& o : pieces) {
                if (!overlap(a.lo, a.hi, o.lo, o.hi)) continue;
                if (a.stair || o.stair || a.level != o.level) return false;
            }
            if (spec.blocked) {
                vec2 c = (a.lo + a.hi) * 0.5f, h = (a.hi - a.lo) * 0.5f;
                const bool alongX = h.x > h.y;
                const float L = alongX ? h.x : h.y;
                for (float t = -L; t <= L + 0.01f; t += 2.f)
                    if (spec.blocked(c + (alongX ? vec2(t, 0) : vec2(0, t)), 1.5f)) return false;
            }
        }
        return true;
    }
    bool routeBuilt(int ia, int ib, SiteLink& link, std::vector<Piece>& add) {
        const SiteRoom& A = out.rooms[(size_t)ia]; const SiteRoom& B = out.rooms[(size_t)ib];      // A is the upper room
        const float run = spec.drop * 1.5f;
        std::vector<std::vector<vec2>> cands;
        if (std::fabs(A.c.x - B.c.x) < 0.01f || std::fabs(A.c.y - B.c.y) < 0.01f) cands.push_back({ A.c, B.c });
        else {
            cands.push_back({ A.c, vec2(B.c.x, A.c.y), B.c });
            cands.push_back({ A.c, vec2(A.c.x, B.c.y), B.c });
            if (rng.next() & 1u) std::swap(cands[0], cands[1]);
        }
        const int linkId = (int)out.links.size();
        for (const auto& line : cands) {
            bool ok = true;
            for (size_t s = 0; s + 1 < line.size() && ok; ++s) {
                for (int k = first; k < n() && ok; ++k) {
                    const bool end = k == ia || k == ib;
                    if (segVsRoom(line[s], line[s + 1], out.rooms[(size_t)k], end) == 2) ok = false;
                }
            }
            if (!ok) continue;
            link = SiteLink(); link.a = ia; link.b = ib; link.line = line;
            add.clear();
            auto piece = [&](vec2 p, vec2 q, int level, bool stair) { add.push_back({ glm::min(p, q) - 1.4f, glm::max(p, q) + 1.4f, level, stair, linkId }); };
            if (A.level == B.level) {
                for (size_t s = 0; s + 1 < line.size(); ++s) piece(line[s], line[s + 1], A.level, false);
            } else {
                int seg = -1; float s0 = 0;
                for (size_t s = 0; s + 1 < line.size() && seg < 0; ++s) {
                    float o0, o1; outside(line[s], line[s + 1], A, B, o0, o1);
                    if (s > 0) o0 = std::max(o0, 1.5f);                       // a level landing at the turn
                    if (s + 2 < line.size()) o1 = std::min(o1, glm::length(line[s + 1] - line[s]) - 1.5f);
                    if (o1 - o0 >= run + 1.f) { seg = (int)s; s0 = std::ceil((o0 + 0.5f) * 2.f) * 0.5f; }
                }
                if (seg < 0) continue;
                link.stairSeg = seg; link.stair0 = s0; link.stair1 = s0 + run;
                for (size_t s = 0; s + 1 < line.size(); ++s) {
                    if ((int)s < seg) piece(line[s], line[s + 1], A.level, false);
                    else if ((int)s > seg) piece(line[s], line[s + 1], B.level, false);
                    else {
                        vec2 d = glm::normalize(line[s + 1] - line[s]);
                        piece(line[s], line[s] + d * link.stair0, A.level, false);
                        piece(line[s] + d * link.stair0, line[s] + d * link.stair1, A.level, true);
                        piece(line[s] + d * link.stair1, line[s + 1], B.level, false);
                    }
                }
            }
            if (piecesFit(add)) return true;
        }
        return false;
    }
    // The height of a tunnel's axis where it leaves a chamber: the two floors meet.
    static float axisY(const SiteRoom& r) { return r.y - 0.55f * r.height + 0.62f * 2.f; }
    bool routeCave(int ia, int ib, SiteLink& link, std::vector<Sample>& add) {
        const SiteRoom& A = out.rooms[(size_t)ia]; const SiteRoom& B = out.rooms[(size_t)ib];
        const float len = glm::length(B.c - A.c);
        if (A.level != B.level && len < spec.drop / 0.36f) return false;
        const int linkId = (int)out.links.size();
        const float ra = std::max(A.half.x, A.half.y), rb = std::max(B.half.x, B.half.y);
        add.clear();
        for (float t = 0; t <= len; t += 1.f) {
            vec2 p = glm::mix(A.c, B.c, t / len);
            float y = glm::mix(axisY(A), axisY(B), t / len);
            const bool inEnd = t < ra + 2.f || len - t < rb + 2.f;
            for (int k = first; k < n(); ++k) {
                if (k == ia || k == ib) continue;
                const SiteRoom& r = out.rooms[(size_t)k];
                if (std::fabs(y - r.y) < 7.f && glm::length(p - r.c) < std::max(r.half.x, r.half.y) + 3.2f) return false;
            }
            if (!inEnd) {
                for (const Sample& s : samples) if (std::fabs(s.y - y) < 5.f && glm::length(s.p - p) < 5.5f) return false;
                if (y > -5.f) for (size_t k = 0; k + 1 < spec.keepLine.size(); ++k) if (segDist(p, spec.keepLine[k], spec.keepLine[k + 1]) < 6.f) return false;
                add.push_back({ p, y, linkId });
            }
            if (spec.blocked && spec.blocked(p, 2.5f)) return false;
        }
        link = SiteLink(); link.a = ia; link.b = ib; link.line = { A.c, B.c };
        return true;
    }
    bool tryLink(int a, int b) {
        if (out.rooms[(size_t)a].level > out.rooms[(size_t)b].level) std::swap(a, b);
        SiteLink link;
        if (spec.cave) {
            std::vector<Sample> add;
            if (!routeCave(a, b, link, add)) return false;
            samples.insert(samples.end(), add.begin(), add.end());
        } else {
            std::vector<Piece> add;
            if (!routeBuilt(a, b, link, add)) return false;
            pieces.insert(pieces.end(), add.begin(), add.end());
        }
        out.links.push_back(link);
        return true;
    }
    bool connect() {
        const int under = n() - first;
        if (under <= 0) return true;
        struct Edge { float w; int a, b; };
        std::vector<Edge> edges;
        for (int i = first; i < n(); ++i) for (int j = i + 1; j < n(); ++j) {
            const SiteRoom& a = out.rooms[(size_t)i]; const SiteRoom& b = out.rooms[(size_t)j];
            int dl = std::abs(a.level - b.level);
            if (dl > 1) continue;
            edges.push_back({ glm::length(a.c - b.c) + (dl ? (spec.cave ? 18.f : 14.f) : 0.f), i, j });
        }
        std::sort(edges.begin(), edges.end(), [](const Edge& x, const Edge& y) { return x.w != y.w ? x.w < y.w : (x.a != y.a ? x.a < y.a : x.b < y.b); });
        std::vector<char> in((size_t)n(), 0), dead(edges.size(), 0), used(edges.size(), 0);
        in[(size_t)first] = 1;
        for (int joined = 1; joined < under;) {
            bool grew = false;
            for (size_t e = 0; e < edges.size(); ++e) {
                if (dead[e] || in[(size_t)edges[e].a] == in[(size_t)edges[e].b]) continue;
                if (!tryLink(edges[e].a, edges[e].b)) { dead[e] = 1; continue; }
                in[(size_t)edges[e].a] = in[(size_t)edges[e].b] = 1; used[e] = 1;
                ++joined; grew = true;
                break;
            }
            if (!grew) return false;
        }
        // a loop or two: short passages between rooms of one level that are not joined yet
        int extra = under >= 8 ? 2 : (under >= 4 ? 1 : 0);
        for (size_t e = 0; e < edges.size() && extra > 0; ++e) {
            if (used[e] || dead[e]) continue;
            const SiteRoom& a = out.rooms[(size_t)edges[e].a]; const SiteRoom& b = out.rooms[(size_t)edges[e].b];
            if (a.level != b.level || edges[e].w > (spec.cave ? 30.f : 24.f)) continue;
            if (rng.next() & 1u) continue;
            if (tryLink(edges[e].a, edges[e].b)) --extra;
        }
        return true;
    }
};

float lineLength(const std::vector<vec2>& l) { float s = 0; for (size_t i = 0; i + 1 < l.size(); ++i) s += glm::length(l[i + 1] - l[i]); return s; }

}  // namespace

RoomType roomTypeOf(int d) { return d <= 2 ? RT_EMPTY : (RoomType)(d - 2); }
int roomsOf(int size) { return size == SZ_SMALL ? 5 : (size == SZ_MEDIUM ? 8 : 12); }
const char* sizeName(int s) { static const char* n[3] = { "SMALL", "MEDIUM", "LARGE" }; return n[s < 0 || s > 2 ? 0 : s]; }
const char* typeName(int t) { static const char* n[4] = { "CAVE", "TOMB", "DEEP TUNNELS", "RUINS" }; return n[t < 0 || t > 3 ? 0 : t]; }
const char* dangerName(int d) { static const char* n[4] = { "SAFE", "UNSAFE", "RISKY", "DEADLY" }; return n[d & 3]; }
const char* roomTypeName(int t) {
    static const char* n[RT_COUNT] = { "EMPTY", "TRAP", "MINOR HAZARD", "SOLO MONSTER", "NPC", "MONSTER MOB", "MAJOR HAZARD", "TREASURE", "BOSS MONSTER" };
    return n[t < 0 || t >= RT_COUNT ? 0 : t];
}
int detailIndex(int type, int column, int d6) {
    if (type < 0 || type >= RT_COUNT || column < 0 || column > 1) return 0;
    return kDetail[type][column].face[glm::clamp(d6, 1, 6) - 1];
}
const char* detailName(int type, int column, int d6) {
    if (type < 0 || type >= RT_COUNT || column < 0 || column > 1) return "";
    return kDetail[type][column].name[detailIndex(type, column, d6)];
}
uint32_t nameMaskFor(SiteKind kind) {
    auto bits = [](std::initializer_list<int> d20) { uint32_t m = 0; for (int d : d20) m |= 1u << (d - 1); return m; };
    switch (kind) {
        case SK_CAVE: return bits({ 1, 4, 6, 10 });                             // mines, caves, warrens, tunnels
        case SK_TOWER: return bits({ 3, 9, 11, 13, 15, 17 });                   // tower, ruin, citadel, castle, fortress, keep
        default: return bits({ 2, 5, 7, 8, 12, 14, 18, 19, 20 });               // abbey, barrow, crypt, monastery, tomb, temple, dungeon, necropolis, shrine
    }
}

uint32_t nameMaskOf(int nameFor) {
    auto bits = [](std::initializer_list<int> d20) { uint32_t m = 0; for (int d : d20) m |= 1u << (d - 1); return m; };
    switch (nameFor) {
        case NF_CAVES: return bits({ 4, 6 });                                   // caves, warrens
        case NF_WATCHTOWER: return bits({ 3, 9 });                              // tower, ruin
        case NF_KEEP: return bits({ 17, 15 });                                  // keep, fortress
        case NF_SPIRE: return bits({ 3, 11 });                                  // tower, citadel
        case NF_CASTLE: return bits({ 13 });                                    // castle
        case NF_MINES: return bits({ 1, 10 });                                  // mines, tunnels
        default: return bits({ 2, 5, 7, 8, 12, 14, 18, 19, 20 });               // abbey, barrow, crypt, monastery, tomb, temple, dungeon, necropolis, shrine
    }
}
std::string rollName(uint32_t seed, uint32_t id, uint32_t mask, int attempt) {
    Rng dice(mix(seed * 0x9E3779B1u + id * 0xC2B2AE35u + (uint32_t)attempt * 0x27D4EB2Fu + 0x4E414D45u));
    if (!(mask & 0xFFFFFu)) mask = 0xFFFFFu;
    int a = dice.die(20);
    for (int k = 0; k < 400 && !(mask >> (a - 1) & 1u); ++k) a = dice.die(20);
    int b = dice.die(20), c = dice.die(20);
    return std::string(kName1[a - 1]) + " OF THE " + kName2[b - 1] + " " + kName3[c - 1];
}
const char* nameWord(int column, int d20) {
    if (d20 < 1 || d20 > 20) return "";
    return column == 0 ? kName1[d20 - 1] : (column == 1 ? kName2[d20 - 1] : kName3[d20 - 1]);
}

std::vector<int> SiteLayout::path(int from, int to) const {
    std::vector<int> prev(rooms.size(), -1), order;
    std::vector<char> seen(rooms.size(), 0);
    std::queue<int> q;
    if (from < 0 || to < 0 || from >= (int)rooms.size() || to >= (int)rooms.size()) return order;
    q.push(from); seen[(size_t)from] = 1;
    while (!q.empty()) {
        int r = q.front(); q.pop();
        if (r == to) break;
        for (const SiteLink& l : links) {
            int o = l.a == r ? l.b : (l.b == r ? l.a : -1);
            if (o < 0 || seen[(size_t)o]) continue;
            seen[(size_t)o] = 1; prev[(size_t)o] = r; q.push(o);
        }
    }
    if (!seen[(size_t)to]) return order;
    for (int r = to; r >= 0; r = prev[(size_t)r]) order.push_back(r);
    std::reverse(order.begin(), order.end());
    return order;
}

AreaDice rollAreaDice(uint32_t seed, uint32_t id, int size) {
    AreaDice out;
    Rng dice(mix(seed * 0x9E3779B1u + id * 0x85EBCA77u + 0xA4EAD1CEu));
    { int d = dice.die(6); out.size = size >= 0 ? size : (d <= 2 ? SZ_SMALL : (d <= 5 ? SZ_MEDIUM : SZ_LARGE)); }
    { int d = dice.die(6); out.danger = d <= 3 ? SD_UNSAFE : (d <= 5 ? SD_RISKY : SD_DEADLY); }
    const int N = roomsOf(out.size);
    out.dice.resize((size_t)N);
    for (SiteRoom& r : out.dice) { r.roll = dice.die(10); r.a = dice.die(6); r.b = dice.die(6); }
    int best = 0;
    for (int i = 1; i < N; ++i) if (out.dice[(size_t)i].roll > out.dice[(size_t)best].roll) best = i;
    if (best == 0 && N > 1) std::swap(out.dice[0], out.dice[(size_t)(N - 1)]);
    best = 0;
    for (int i = 1; i < N; ++i) if (out.dice[(size_t)i].roll >= out.dice[(size_t)best].roll) best = i;
    for (int i = 0; i < N; ++i) { out.dice[(size_t)i].type = roomTypeOf(out.dice[(size_t)i].roll); out.dice[(size_t)i].objective = i == best; }
    out.boss = best;
    return out;
}

SiteLayout rollSite(uint32_t seed, uint32_t id, const SiteSpec& spec) {
    SiteLayout out;
    Rng dice(mix(seed * 0x9E3779B1u + id * 0x85EBCA77u + 0x51735u));
    // size, type, danger
    if (spec.size >= 0) out.size = spec.size;
    else { int d = dice.die(6); out.size = d <= 2 ? SZ_SMALL : (d <= 5 ? SZ_MEDIUM : SZ_LARGE); }
    if (spec.type >= 0) out.type = spec.type;
    else { int d = dice.die(6); out.type = d <= 2 ? ST_CAVE : (d == 3 ? ST_TOMB : (d == 4 ? ST_TUNNELS : ST_RUINS)); }
    { int d = dice.die(6); out.danger = d <= 3 ? SD_UNSAFE : (d <= 5 ? SD_RISKY : SD_DEADLY); }
    // the name: the first word is rolled until it suits what stands there
    {
        int a = dice.die(20);
        for (int k = 0; k < 200 && !(spec.nameMask >> (a - 1) & 1u); ++k) a = dice.die(20);
        int b = dice.die(20), c = dice.die(20);
        out.name = std::string(kName1[a - 1]) + " OF THE " + kName2[b - 1] + " " + kName3[c - 1];
    }
    // the dice
    const int N = roomsOf(out.size);
    std::vector<SiteRoom> rolled((size_t)N);
    for (SiteRoom& r : rolled) { r.roll = dice.die(10); r.a = dice.die(6); r.b = dice.die(6); }
    // The way in is not where the site's master sits: if the first die shows the highest roll it changes places with the last.
    {
        int best = 0;
        for (int i = 1; i < N; ++i) if (rolled[(size_t)i].roll > rolled[(size_t)best].roll) best = i;
        if (best == 0 && N > 1) std::swap(rolled[0], rolled[(size_t)(N - 1)]);
        best = 0;
        for (int i = 1; i < N; ++i) if (rolled[(size_t)i].roll >= rolled[(size_t)best].roll) best = i;     // of equal rolls the later die
        for (int i = 0; i < N; ++i) { rolled[(size_t)i].type = roomTypeOf(rolled[(size_t)i].roll); rolled[(size_t)i].objective = i == best; }
        out.boss = best;
    }
    const int floors = std::min(spec.towerFloors, N);
    for (uint32_t attempt = 0; attempt < 800; ++attempt) {
        out.rooms = rolled; out.links.clear(); out.levels = 1;
        Builder b(spec, out, mix(seed ^ mix(id * 0x27D4EB2Fu + attempt * 0x165667B1u + 77u)));
        b.first = floors;
        for (int f = 0; f < floors; ++f) {
            SiteRoom& r = out.rooms[(size_t)f];
            r.c = vec2(0); r.half = spec.towerHalf; r.level = f + 1; r.floor = f + 1; r.y = 0; r.height = 3.3f;
        }
        if (!b.place() || !b.connect()) continue;
        // the tower's floors are joined by their flights, and the ground floor by a stair to the first room below
        std::vector<SiteLink> links;
        for (int f = 0; f + 1 < floors; ++f) { SiteLink l; l.a = f; l.b = f + 1; l.line = { vec2(0), vec2(0) }; links.push_back(l); }
        if (floors > 0 && floors < N) { SiteLink l; l.a = 0; l.b = floors; l.line = { vec2(0), out.rooms[(size_t)floors].c }; links.push_back(l); }
        links.insert(links.end(), out.links.begin(), out.links.end());
        out.links = links;
        out.attempt = (int)attempt;
        break;
    }
    if (out.attempt < 0) { out.rooms.clear(); out.links.clear(); return out; }
    // how far each room lies from the way in, along the passages
    {
        std::vector<float> d(out.rooms.size(), 1e9f);
        d[0] = 0;
        for (size_t pass = 0; pass < out.rooms.size(); ++pass)
            for (const SiteLink& l : out.links) {
                float len = std::max(lineLength(l.line), 3.6f);
                if (d[(size_t)l.a] + len < d[(size_t)l.b]) d[(size_t)l.b] = d[(size_t)l.a] + len;
                if (d[(size_t)l.b] + len < d[(size_t)l.a]) d[(size_t)l.a] = d[(size_t)l.b] + len;
            }
        for (size_t i = 0; i < out.rooms.size(); ++i) out.rooms[i].reach = d[i];
    }
    // a tower's floor has no room for a pit or a pool: such a roll becomes the next thing on its table
    for (SiteRoom& r : out.rooms) {
        if (!r.floor) continue;
        const int d = detailIndex(r.type, 0, r.a);
        if (r.type == RT_MINOR && d == 0) r.a = 4;
        if (r.type == RT_MAJOR && (d == 0 || d == 4)) r.a = 3;
    }
    return out;
}

}  // namespace worldgen
