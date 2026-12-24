// Dungeons from maps drawn by hand: a text file with one grid per level is read into the same SiteLayout the
// dice give (SitePlan.h), so everything after it (building, residents, the area map) works as for a rolled site.
// The format is described in docs/DUNGEON_MAPS.md.
#include "world/SiteMap.h"
#include "world/WorldMap.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace worldgen {
namespace {

using glm::vec2;

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}
std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }
std::string upper(std::string s) { for (char& c : s) c = (char)std::toupper((unsigned char)c); return s; }
uint32_t mixu(uint32_t h) { h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16; return h; }

struct Cell { int l, x, y; };
bool isRoom(char c) { return std::isalpha((unsigned char)c) != 0; }
bool isWay(char c) { return c == '.' || c == '>' || c == '<'; }

struct Grid {
    std::vector<std::vector<std::string>> lv;
    int W = 0, H = 0;
    char at(int l, int x, int y) const {
        if (l < 0 || l >= (int)lv.size() || y < 0 || y >= (int)lv[(size_t)l].size()) return ' ';
        const std::string& r = lv[(size_t)l][(size_t)y];
        return x < 0 || x >= (int)r.size() ? ' ' : r[(size_t)x];
    }
};

}  // namespace

bool parseSiteMap(const std::string& text, const SiteSpec& spec, uint32_t seed, SiteLayout& out, std::string& err, UserMapInfo* info) {
    out = SiteLayout();
    Grid g;
    float S = 2.f;
    std::string name;
    int danger = -1, type = -1, dungeon = 0;
    std::map<char, std::string> legend;
    {
        std::istringstream in(text);
        std::string line; bool inLevel = false;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const std::string t = trim(line), tl = lower(t);
            if (tl.rfind("level", 0) == 0 && (tl.size() == 5 || std::isspace((unsigned char)tl[5]) || std::isdigit((unsigned char)tl[5]))) { g.lv.emplace_back(); inLevel = true; continue; }
            if (!inLevel) {
                if (t.empty() || t[0] == ';') continue;
                const size_t eq = t.find('='), colon = t.find(':');
                if (eq != std::string::npos && std::isalpha((unsigned char)t[0]) && trim(t.substr(1, eq - 1)).empty()) { legend[t[0]] = lower(trim(t.substr(eq + 1))); continue; }
                if (colon == std::string::npos) { err = "the line \"" + t + "\" is neither \"key: value\", \"A = what\" nor \"level\""; return false; }
                const std::string key = lower(trim(t.substr(0, colon))), val = trim(t.substr(colon + 1)), vl = lower(val);
                if (key == "name") name = upper(val);
                else if (key == "scale") S = (float)std::atof(val.c_str());
                else if (key == "dungeon") dungeon = std::atoi(val.c_str());
                else if (key == "danger") danger = vl == "unsafe" ? SD_UNSAFE : vl == "risky" ? SD_RISKY : vl == "deadly" ? SD_DEADLY : -2;
                else if (key == "type") type = vl == "tomb" ? ST_TOMB : vl == "ruins" ? ST_RUINS : vl == "tunnels" ? ST_TUNNELS : vl == "cave" ? ST_CAVE : -2;
                else { err = "unknown key \"" + key + "\" (known: name, dungeon, scale, danger, type)"; return false; }
                if (danger == -2) { err = "danger is unsafe, risky or deadly"; return false; }
                if (type == -2) { err = "type is tomb, ruins, tunnels or cave"; return false; }
                continue;
            }
            if (t.empty() && g.lv.back().empty()) continue;
            g.lv.back().push_back(line);
        }
    }
    if (info) { info->dungeon = dungeon; info->name = name; }
    for (auto& l : g.lv) while (!l.empty() && trim(l.back()).empty()) l.pop_back();
    if (g.lv.empty()) { err = "no \"level\" line: the map has no levels"; return false; }
    if (g.lv.size() > 6) { err = "at most 6 levels fit under the abbey"; return false; }
    if (!(S >= 1.f && S <= 4.f)) { err = "scale (meters to a square) must be between 1 and 4"; return false; }
    for (auto& l : g.lv) { g.H = std::max(g.H, (int)l.size()); for (auto& r : l) g.W = std::max(g.W, (int)r.size()); }

    // ---- the rooms: each letter is one room, the box round its squares ----
    struct R { char c; int l, x0, y0, x1, y1; };
    std::vector<R> rs;
    std::map<char, int> index;
    for (int l = 0; l < (int)g.lv.size(); ++l) for (int y = 0; y < g.H; ++y) for (int x = 0; x < g.W; ++x) {
        const char c = g.at(l, x, y);
        if (!isRoom(c)) continue;
        auto it = index.find(c);
        if (it == index.end()) { index[c] = (int)rs.size(); rs.push_back({ c, l, x, y, x, y }); continue; }
        R& r = rs[(size_t)it->second];
        if (r.l != l) { err = std::string("room ") + c + " is drawn on two levels: every room needs a letter of its own"; return false; }
        r.x0 = std::min(r.x0, x); r.y0 = std::min(r.y0, y); r.x1 = std::max(r.x1, x); r.y1 = std::max(r.y1, y);
    }
    if (rs.empty()) { err = "the map has no rooms (letters)"; return false; }
    // the way in: the room the legend calls the entrance, or the first letter of level 1
    int entry = -1;
    for (auto& kv : legend) if (kv.second == "entrance") { auto it = index.find(kv.first); if (it != index.end()) entry = it->second; }
    if (entry < 0) for (int i = 0; i < (int)rs.size(); ++i) if (rs[(size_t)i].l == 0 && (entry < 0 || rs[(size_t)i].c < rs[(size_t)entry].c)) entry = i;
    if (entry < 0 || rs[(size_t)entry].l != 0) { err = "the entrance must be a room of level 1"; return false; }
    std::swap(rs[0], rs[(size_t)entry]);
    index.clear();
    for (int i = 0; i < (int)rs.size(); ++i) index[rs[(size_t)i].c] = i;
    for (auto& kv : legend) if (!index.count(kv.first)) { err = std::string("the legend names room ") + kv.first + ", which is not on the map"; return false; }
    // The stair from the abbey floor comes down on the east side of the entrance room, at the middle of that wall.
    const vec2 off(spec.entry.x + spec.entryHalf.x - (float)(rs[0].x1 + 1) * S, spec.entry.y - (float)(rs[0].y0 + rs[0].y1 + 1) * 0.5f * S);
    auto cellC = [&](int x, int y) { return vec2(((float)x + 0.5f) * S, ((float)y + 0.5f) * S) + off; };
    auto where = [&](int l, int x, int y) { char b[64]; snprintf(b, sizeof(b), "level %d, column %d, row %d", l + 1, x + 1, y + 1); return std::string(b); };

    uint32_t h = mixu(seed ^ 0x4D41505u);
    for (char c : text) h = mixu(h ^ (uint8_t)c);
    auto die = [&](int n) { h = mixu(h + 0x9E3779B9u); return 1 + (int)(h % (uint32_t)n); };
    static const struct { const char* word; RoomType type; int roll; } kWords[] = {
        { "entrance", RT_EMPTY, 1 }, { "empty", RT_EMPTY, 1 }, { "trap", RT_TRAP, 3 }, { "hazard", RT_MINOR, 4 }, { "monster", RT_SOLO, 5 },
        { "npc", RT_NPC, 6 }, { "mob", RT_MOB, 7 }, { "danger", RT_MAJOR, 8 }, { "treasure", RT_TREASURE, 9 }, { "boss", RT_BOSS, 10 } };
    int boss = -1;
    for (int i = 0; i < (int)rs.size(); ++i) {
        const R& r = rs[(size_t)i];
        SiteRoom o;
        const vec2 lo = vec2((float)r.x0 * S, (float)r.y0 * S) + off, hi = vec2((float)(r.x1 + 1) * S, (float)(r.y1 + 1) * S) + off;
        o.c = (lo + hi) * 0.5f; o.half = (hi - lo) * 0.5f;
        if (o.half.x < 1.5f || o.half.y < 1.5f) { err = std::string("room ") + r.c + " is under 3 m across: draw it larger or raise the scale"; return false; }
        if (i == 0) o.wayIn = vec2(o.half.x, 0);
        o.level = r.l + 1; o.y = -(float)r.l * spec.drop;
        o.height = r.l == 0 ? std::min(spec.topHeight, 2.8f) : (o.half.x * o.half.y >= 20.f ? 3.4f : 2.8f);
        o.roll = i == 0 ? 1 : die(9); o.a = die(6); o.b = die(6);
        o.type = roomTypeOf(o.roll);
        auto it = legend.find(r.c);
        if (it != legend.end()) {
            bool known = false;
            for (const auto& w : kWords) if (it->second == w.word) { o.type = w.type; o.roll = w.roll; known = true; }
            if (!known) { err = std::string("room ") + r.c + " = " + it->second + ": known are entrance, empty, trap, hazard, monster, npc, mob, danger, treasure, boss"; return false; }
            if (o.type == RT_BOSS) { if (boss >= 0) { err = "only one room can hold the boss"; return false; } boss = i; }
        }
        out.rooms.push_back(o);
    }
    if (boss < 0) {                                  // none named: the room farthest down with the highest die is what the place is entered for
        for (int i = 1; i < (int)out.rooms.size(); ++i) if (boss < 0 || out.rooms[(size_t)i].roll >= out.rooms[(size_t)boss].roll) boss = i;
        if (boss < 0) boss = 0;
    }
    out.rooms[(size_t)boss].objective = true;
    out.boss = boss;

    // ---- the passages: from every room along the corridor squares to the rooms they reach ----
    auto roomAt = [&](int l, int x, int y) { const char c = g.at(l, x, y); if (!isRoom(c)) return -1; return index[c]; };
    const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
    const int L = (int)g.lv.size(), W = g.W, H = g.H;
    auto id = [&](int l, int x, int y) { return (l * H + y) * W + x; };
    const float run = spec.drop * 1.5f;
    auto inside = [&](vec2 p, const SiteRoom& r, float grow) { return std::fabs(p.x - r.c.x) < r.half.x + grow && std::fabs(p.y - r.c.y) < r.half.y + grow; };
    std::map<std::pair<int, int>, bool> linked;
    auto addLink = [&](int ia, int ib, std::vector<vec2> line, bool hasStair, vec2 stairAt, const std::string& at) -> bool {
        // drop repeated points and points in the middle of a straight stretch
        std::vector<vec2> pts;
        for (vec2 p : line) {
            if (!pts.empty() && glm::length(p - pts.back()) < 0.01f) continue;
            if (pts.size() >= 2) {
                const vec2 a = pts[pts.size() - 2], b = pts.back();
                if ((std::fabs(a.x - b.x) < 0.01f && std::fabs(b.x - p.x) < 0.01f && (b.y - a.y) * (p.y - b.y) > 0) || (std::fabs(a.y - b.y) < 0.01f && std::fabs(b.y - p.y) < 0.01f && (b.x - a.x) * (p.x - b.x) > 0)) { pts.back() = p; continue; }
            }
            pts.push_back(p);
        }
        if (pts.size() < 2) pts = { out.rooms[(size_t)ia].c, out.rooms[(size_t)ib].c };
        SiteLink lk; lk.a = ia; lk.b = ib; lk.line = pts;
        const SiteRoom& A = out.rooms[(size_t)ia]; const SiteRoom& B = out.rooms[(size_t)ib];
        if (hasStair) {
            // the steps lie on the straight stretch through the stair square, clear of both rooms and of the turns
            float best = -1; int bestSeg = -1; float bestS0 = 0;
            for (size_t s = 0; s + 1 < pts.size(); ++s) {
                const vec2 p = pts[s], q = pts[s + 1]; const float len = glm::length(q - p); const vec2 d = (q - p) / len;
                const float t = glm::dot(stairAt - p, d);
                if (t < -0.01f || t > len + 0.01f || glm::length(p + d * t - stairAt) > 0.01f) continue;
                float lo = -1, hi = -1, blo = 0, bhi = -1;        // the longest free stretch that holds the stair square
                for (float u = 0; u <= len + 0.01f; u += 0.25f) {
                    const vec2 w = p + d * u;
                    const bool free = !inside(w, A, 0.5f) && !inside(w, B, 0.5f) && (s == 0 || u >= 1.5f) && (s + 2 >= pts.size() || u <= len - 1.5f);
                    if (free) { if (lo < 0) lo = u; hi = u; }
                    if (!free || u + 0.25f > len + 0.01f) { if (lo >= 0 && lo <= t + S * 0.5f && hi >= t - S * 0.5f && hi - lo > bhi - blo) { blo = lo; bhi = hi; } lo = -1; }
                }
                if (bhi - blo >= run && bhi - blo > best) { best = bhi - blo; bestSeg = (int)s; bestS0 = std::floor(glm::clamp(t - run * 0.5f, blo, bhi - run) * 2.f + 0.5f) * 0.5f; if (bestS0 < blo) bestS0 += 0.5f; }
            }
            if (bestSeg < 0) { char b[200]; snprintf(b, sizeof(b), "the stair at %s needs %.0f m of straight corridor clear of rooms and turns (%d squares)", at.c_str(), run + 1.f, (int)std::ceil((run + 1.f) / S)); err = b; return false; }
            lk.stairSeg = bestSeg; lk.stair0 = bestS0; lk.stair1 = bestS0 + run;
        }
        out.links.push_back(lk);
        return true;
    };
    for (int ia = 0; ia < (int)rs.size(); ++ia) {
        const R& ra = rs[(size_t)ia];
        // rooms that touch: a doorway in the middle of the shared wall
        for (int ib = ia + 1; ib < (int)rs.size(); ++ib) {
            const R& rb = rs[(size_t)ib];
            if (rb.l != ra.l) continue;
            const SiteRoom& A = out.rooms[(size_t)ia]; const SiteRoom& B = out.rooms[(size_t)ib];
            const int ox0 = std::max(ra.x0, rb.x0), ox1 = std::min(ra.x1, rb.x1), oy0 = std::max(ra.y0, rb.y0), oy1 = std::min(ra.y1, rb.y1);
            if ((ra.x1 + 1 == rb.x0 || rb.x1 + 1 == ra.x0) && oy0 <= oy1) {
                const float y = ((float)(oy0 + oy1 + 1) * 0.5f) * S + off.y;
                if (!addLink(ia, ib, { A.c, vec2(A.c.x, y), vec2(B.c.x, y), B.c }, false, vec2(0), "")) return false;
                linked[{ ia, ib }] = true;
            } else if ((ra.y1 + 1 == rb.y0 || rb.y1 + 1 == ra.y0) && ox0 <= ox1) {
                const float x = ((float)(ox0 + ox1 + 1) * 0.5f) * S + off.x;
                if (!addLink(ia, ib, { A.c, vec2(x, A.c.y), vec2(x, B.c.y), B.c }, false, vec2(0), "")) return false;
                linked[{ ia, ib }] = true;
            }
        }
        // along the corridors
        std::vector<int> prev((size_t)(L * W * H), -2);
        std::deque<Cell> q;
        for (int y = ra.y0 - 1; y <= ra.y1 + 1; ++y) for (int x = ra.x0 - 1; x <= ra.x1 + 1; ++x) {
            const bool edgeX = x < ra.x0 || x > ra.x1, edgeY = y < ra.y0 || y > ra.y1;
            if (edgeX == edgeY || !isWay(g.at(ra.l, x, y))) continue;      // beside the room, not at a corner
            prev[(size_t)id(ra.l, x, y)] = -1; q.push_back({ ra.l, x, y });
        }
        while (!q.empty()) {
            const Cell c = q.front(); q.pop_front();
            int hit = -1;
            for (int k = 0; k < 4 && hit < 0; ++k) { const int r = roomAt(c.l, c.x + dx[k], c.y + dy[k]); if (r >= 0 && r != ia) hit = r; }
            if (hit >= 0) {
                const std::pair<int, int> key(std::min(ia, hit), std::max(ia, hit));
                if (hit > ia && !linked.count(key)) {
                    std::vector<Cell> path;
                    for (Cell p = c;;) { path.push_back(p); const int pv = prev[(size_t)id(p.l, p.x, p.y)]; if (pv < 0) break; p = { pv / (W * H), pv % W, (pv / W) % H }; }
                    std::reverse(path.begin(), path.end());
                    int changes = 0; vec2 stairAt(0); std::string at;
                    for (size_t i = 0; i + 1 < path.size(); ++i) if (path[i].l != path[i + 1].l) { ++changes; stairAt = cellC(path[i].x, path[i].y); at = where(std::min(path[i].l, path[i + 1].l), path[i].x, path[i].y); }
                    const R& rb = rs[(size_t)hit];
                    if (changes > 1 || std::abs(rb.l - ra.l) != changes) { err = "the corridor from room " + std::string(1, ra.c) + " to room " + std::string(1, rb.c) + " changes level more than once: put a room between two stairs"; return false; }
                    const SiteRoom& A = out.rooms[(size_t)ia]; const SiteRoom& B = out.rooms[(size_t)hit];
                    std::vector<vec2> line;
                    const Cell f = path.front(), b = path.back();
                    line.push_back(A.c);
                    line.push_back(f.x < ra.x0 || f.x > ra.x1 ? vec2(A.c.x, cellC(f.x, f.y).y) : vec2(cellC(f.x, f.y).x, A.c.y));
                    for (size_t i = 0; i < path.size(); ++i) if (i == 0 || path[i].l == path[i - 1].l) line.push_back(cellC(path[i].x, path[i].y));
                    line.push_back(b.x < rb.x0 || b.x > rb.x1 ? vec2(B.c.x, cellC(b.x, b.y).y) : vec2(cellC(b.x, b.y).x, B.c.y));
                    line.push_back(B.c);
                    int a2 = ia, b2 = hit;
                    if (rb.l < ra.l) { std::swap(a2, b2); std::reverse(line.begin(), line.end()); }     // the upper room first
                    if (!addLink(a2, b2, line, changes == 1, stairAt, at)) return false;
                    linked[key] = true;
                }
                continue;                                             // the corridor ends in that room
            }
            auto step = [&](int l, int x, int y) {
                if (!isWay(g.at(l, x, y)) || prev[(size_t)id(l, x, y)] != -2) return;
                prev[(size_t)id(l, x, y)] = id(c.l, c.x, c.y); q.push_back({ l, x, y });
            };
            for (int k = 0; k < 4; ++k) step(c.l, c.x + dx[k], c.y + dy[k]);
            const char ch = g.at(c.l, c.x, c.y);
            if (ch == '>') { if (g.at(c.l + 1, c.x, c.y) != '<') { err = "the stair down at " + where(c.l, c.x, c.y) + " needs a < on the same square of the level below"; return false; } step(c.l + 1, c.x, c.y); }
            if (ch == '<') { if (g.at(c.l - 1, c.x, c.y) != '>') { err = "the stair up at " + where(c.l, c.x, c.y) + " needs a > on the same square of the level above"; return false; } step(c.l - 1, c.x, c.y); }
        }
    }
    // every room must be reachable from the entrance
    {
        std::vector<char> seen(out.rooms.size(), 0); seen[0] = 1;
        for (size_t pass = 0; pass < out.rooms.size(); ++pass) for (const SiteLink& l : out.links) if (seen[(size_t)l.a] != seen[(size_t)l.b]) seen[(size_t)l.a] = seen[(size_t)l.b] = 1;
        for (size_t i = 0; i < seen.size(); ++i) if (!seen[i]) { err = std::string("room ") + rs[i].c + " cannot be reached from the entrance (room " + rs[0].c + ")"; return false; }
    }
    // ---- what the land allows ----
    {
        const bool lim1 = spec.lo1 != spec.hi1;
        char b[240];
        auto fits = [&](vec2 lo, vec2 hi, int level, const std::string& what) {
            const vec2 a = level == 1 && lim1 ? spec.lo1 : spec.lo, c = level == 1 && lim1 ? spec.hi1 : spec.hi;
            if (lo.x >= a.x && lo.y >= a.y && hi.x <= c.x && hi.y <= c.y) return true;
            snprintf(b, sizeof(b), "%s lies outside the ground kept for level %d: from the east wall of the entrance room it may reach %.0f m west, %.0f m east, %.0f m north and %.0f m south",
                     what.c_str(), level, spec.entry.x + spec.entryHalf.x - a.x, c.x - spec.entry.x - spec.entryHalf.x, spec.entry.y - a.y, c.y - spec.entry.y);
            err = b; return false;
        };
        for (size_t i = 0; i < out.rooms.size(); ++i) {
            const SiteRoom& r = out.rooms[i];
            if (!fits(r.c - r.half, r.c + r.half, r.level, std::string("room ") + rs[i].c)) return false;
            if (i > 0 && r.level == 1) for (const SiteRect& k : spec.keepOut)
                if (r.c.x + r.half.x > k.lo.x - 1.f && r.c.x - r.half.x < k.hi.x + 1.f && r.c.y + r.half.y > k.lo.y - 1.f && r.c.y - r.half.y < k.hi.y + 1.f) { err = std::string("room ") + rs[i].c + " lies where the stair from the abbey comes down (the 8 m east of the entrance room's middle)"; return false; }
        }
        for (const SiteLink& l : out.links) for (size_t s = 0; s + 1 < l.line.size(); ++s) {
            const int level = l.stairSeg >= 0 && (int)s >= l.stairSeg ? out.rooms[(size_t)l.b].level : out.rooms[(size_t)l.a].level;
            const int lv2 = l.stairSeg == (int)s ? out.rooms[(size_t)l.a].level : level;
            const vec2 lo = glm::min(l.line[s], l.line[s + 1]) - 1.f, hi = glm::max(l.line[s], l.line[s + 1]) + 1.f;
            const std::string what = std::string("the corridor between rooms ") + rs[(size_t)l.a].c + " and " + rs[(size_t)l.b].c;
            if (!fits(lo, hi, std::min(level, lv2), what)) return false;
            if (std::min(level, lv2) == 1) for (const SiteRect& k : spec.keepOut)
                if (hi.x > k.lo.x && lo.x < k.hi.x && hi.y > k.lo.y && lo.y < k.hi.y && !(l.a == 0 && s == 0) && !(l.b == 0 && s + 2 == l.line.size())) { err = what + " crosses the stair from the abbey (the 8 m east of the entrance room's middle)"; return false; }
        }
    }
    // how far each room lies from the way in
    {
        std::vector<float> d(out.rooms.size(), 1e9f);
        d[0] = 0;
        for (size_t pass = 0; pass < out.rooms.size(); ++pass)
            for (const SiteLink& l : out.links) {
                float len = 0; for (size_t s = 0; s + 1 < l.line.size(); ++s) len += glm::length(l.line[s + 1] - l.line[s]);
                len = std::max(len, 3.6f);
                if (d[(size_t)l.a] + len < d[(size_t)l.b]) d[(size_t)l.b] = d[(size_t)l.a] + len;
                if (d[(size_t)l.b] + len < d[(size_t)l.a]) d[(size_t)l.a] = d[(size_t)l.b] + len;
            }
        for (size_t i = 0; i < out.rooms.size(); ++i) out.rooms[i].reach = d[i];
    }
    out.levels = L;
    out.size = out.rooms.size() <= 5 ? SZ_SMALL : out.rooms.size() <= 8 ? SZ_MEDIUM : SZ_LARGE;
    out.type = type >= 0 ? type : (spec.type >= 0 ? spec.type : ST_RUINS);
    { const int d6 = die(6); out.danger = danger >= 0 ? danger : (d6 <= 3 ? SD_UNSAFE : d6 <= 5 ? SD_RISKY : SD_DEADLY); }
    out.name = name.empty() ? rollName(seed, mixu(h) % 1000u + 50u, spec.nameMask) : name;
    out.attempt = 0;
    return true;
}

// ---- the maps folder ----
namespace {
std::vector<UserMap> gMaps;
bool gMapsLoaded = false;
}

const std::vector<UserMap>& userMaps() {
    if (gMapsLoaded) return gMaps;
    gMapsLoaded = true;
    namespace fs = std::filesystem;
    std::vector<std::string> dirs;
    if (const char* e = std::getenv("VX_MAPS")) dirs.push_back(e);
    else { dirs.push_back("maps"); dirs.push_back("../maps"); }
    std::error_code ec;
    for (const std::string& d : dirs) {
        if (!fs::is_directory(d, ec)) continue;
        // maps for dungeons lie in the folder itself (or in dungeons/); caves/, towers/, castle/ and mines/ hold
        // the maps that stand in for areas of those kinds. Other sub-folders (examples/) are not read.
        struct Found { std::string file; int kind; };
        std::vector<Found> files;
        auto scan = [&](const std::string& dir, int kind) {
            if (!fs::is_directory(dir, ec)) return;
            std::vector<std::string> names;
            for (const auto& e : fs::directory_iterator(dir, ec)) {
                const std::string ext = lower(e.path().extension().string());
                if (e.is_regular_file(ec) && (ext == ".txt" || ext == ".png" || ext == ".jpg" || ext == ".jpeg") && lower(e.path().filename().string()) != "readme.txt") names.push_back(e.path().string());
            }
            std::sort(names.begin(), names.end());
            for (const std::string& n : names) files.push_back({ n, kind });
        };
        scan(d, MK_DUNGEON);
        for (const auto& e : fs::directory_iterator(d, ec)) if (e.is_directory(ec)) { const int k = mapKindOf(e.path().filename().string()); if (k >= 0) scan(e.path().string(), k); }
        // A hand-drawn world map (WorldMap.h) names the area map of the places it marks: those files, looked for
        // beside the world map and in the maps folder, are read first, as the kind and number the world map gives.
        const WorldMap* world = userWorld();
        struct Link { std::string file; int kind, number; };
        std::vector<Link> linked;
        if (world) {
            std::vector<Found> first;
            for (const WorldSite& ws : world->sites) {
                const int kind = ws.kind == WS_DUNGEON ? MK_DUNGEON : ws.kind == WS_CAVES ? MK_CAVE : ws.kind == WS_TOWER ? MK_TOWER : ws.kind == WS_CASTLE ? MK_CASTLE : ws.kind == WS_MINES ? MK_MINE : -1;
                if (kind < 0 || ws.map.empty()) continue;
                std::string found;
                for (const fs::path& base : { fs::path(world->file).parent_path(), fs::path(d) }) { const fs::path c = base / ws.map; if (found.empty() && fs::is_regular_file(c, ec)) found = c.string(); }
                if (found.empty()) { printf("[world map] %s %d: the area map %s is not found beside the world map or in %s: the area is rolled\n", worldSiteName(ws.kind), ws.number, ws.map.c_str(), d.c_str()); continue; }
                linked.push_back({ found, kind, ws.number });
                first.push_back({ found, kind });
            }
            auto same = [&](const std::string& a, const std::string& b) { return fs::weakly_canonical(a, ec) == fs::weakly_canonical(b, ec); };
            files.erase(std::remove_if(files.begin(), files.end(), [&](const Found& f) {
                if (same(f.file, world->file)) return true;
                if (!world->picture.empty() && same(f.file, (fs::path(world->file).parent_path() / world->picture).string())) return true;
                for (const Found& l : first) if (same(f.file, l.file)) return true;
                return false; }), files.end());
            files.insert(files.begin(), first.begin(), first.end());
        }
        size_t fileNo = 0;
        auto taken = [&](int kind, int number) { for (const UserMap& u : gMaps) if (u.kind == kind && u.dungeon == number) return true; for (const Link& l : linked) if (l.kind == kind && l.number == number) return true; return false; };
        int nextOf[MK_COUNT]; for (int& n : nextOf) n = 1;
        for (const Found& fd : files) {
            const std::string& f = fd.file;
            const int link = fileNo < linked.size() ? linked[fileNo].number : 0;       // the linked files come first, in the order of `linked`
            ++fileNo;
            std::ifstream in(f, std::ios::binary);
            std::stringstream ss; ss << in.rdbuf();
            UserMap m; m.file = f; m.text = ss.str();
            if (lower(std::filesystem::path(f).extension().string()) == ".txt" && isWorldText(m.text)) continue;      // another world map
            const std::string ext = lower(std::filesystem::path(f).extension().string());
            if (ext != ".txt" || isGridText(m.text)) {            // squared paper: a picture, or the map creator's text
                std::string gerr;
                const bool read = ext != ".txt" ? readGridImage(f, m.grid, gerr) : parseGridText(m.text, m.grid, gerr);
                if (!read || !planGrid(m.grid, m.plan, gerr)) { printf("[maps] %s is not used: %s\n", f.c_str(), gerr.c_str()); continue; }
                m.isGrid = true; m.text = writeGridText(m.grid); m.name = m.grid.name;
                if (m.grid.kind == MK_DUNGEON && fd.kind != MK_DUNGEON) m.grid.kind = fd.kind;       // the folder says the kind unless the map does
                if (link) m.grid.kind = (uint8_t)fd.kind;                                              // and the world map says it before both
                m.kind = m.grid.kind; m.text = writeGridText(m.grid);
                int& next = nextOf[m.kind];
                m.dungeon = m.grid.dungeon > 0 ? m.grid.dungeon : next;
                if (link) m.dungeon = link;
                else if (world) { while (taken(m.kind, next)) ++next; if (m.grid.dungeon <= 0 || taken(m.kind, m.dungeon)) m.dungeon = next; }
                next = m.dungeon + 1;
                gMaps.push_back(std::move(m));
                continue;
            }
            if (fd.kind != MK_DUNGEON) { printf("[maps] %s is not used: a room map in text can only be a dungeon; draw other areas on squared paper\n", f.c_str()); continue; }
            int& next = nextOf[MK_DUNGEON];
            SiteLayout L; std::string err; UserMapInfo info;
            SiteSpec loose; loose.lo = vec2(-1e6f); loose.hi = vec2(1e6f);      // only the header is wanted here
            parseSiteMap(m.text, loose, 0, L, err, &info);
            m.dungeon = info.dungeon > 0 ? info.dungeon : next;
            if (link) m.dungeon = link;
            else if (world) { while (taken(MK_DUNGEON, next)) ++next; if (info.dungeon <= 0 || taken(MK_DUNGEON, m.dungeon)) m.dungeon = next; }
            m.name = info.name;
            next = m.dungeon + 1;
            gMaps.push_back(m);
        }
        break;
    }
    return gMaps;
}
const UserMap* userMapFor(int dungeon) { return userMapFor(MK_DUNGEON, dungeon); }
const UserMap* userMapFor(int kind, int number) {
    for (const UserMap& m : userMaps()) if (m.kind == kind && m.dungeon == number) return &m;
    return nullptr;
}
uint32_t userMapsHash() {
    uint32_t h = 0;
    for (const UserMap& m : userMaps()) { h = mixu(h ^ (uint32_t)m.dungeon ^ ((uint32_t)m.kind << 8)); for (char c : m.text) h = mixu(h ^ (uint8_t)c); }
    if (const uint32_t w = userWorldHash()) { h = mixu(h ^ w); if (!h) h = 1; }       // a hand-drawn world is a world of its own
    return h;
}

}  // namespace worldgen
