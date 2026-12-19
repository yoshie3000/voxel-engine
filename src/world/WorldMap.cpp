// The hand-drawn world map: its text and picture forms, the map in use, and the fields the planner reads from it.
// See WorldMap.h and docs/WORLD_MAPS.md.
#include "world/WorldMap.h"
#include "core/Noise.h"
#include "stb_image.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>

using glm::vec2;
using noise::fbm2;

namespace worldgen {

namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}
std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }
uint32_t mixu(uint32_t h) { h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16; return h; }

const char kTerrainChar[WT_COUNT] = { '~', '.', 'm', 'h', 'f', 'w', 'd', 's', '^', '=', 'l', 'r' };
const char kSiteChar[WS_COUNT] = { 'T', 'C', 'D', 'V', 'M', 'W', 'S' };
const char* kSiteName[WS_COUNT] = { "town", "castle", "dungeon", "caves", "mines", "tower", "settlement" };
const uint8_t kColour[WT_COUNT][3] = {
    { 47, 95, 158 },     // sea
    { 180, 220, 130 },   // plains
    { 180, 140, 200 },   // moor
    { 210, 180, 100 },   // hills
    { 70, 160, 70 },     // forest
    { 140, 140, 50 },    // wooded hills
    { 20, 80, 30 },      // deep forest
    { 60, 150, 144 },    // swamp
    { 140, 140, 140 },   // mountains
    { 240, 140, 20 },    // a pass over the mountains
    { 127, 200, 240 },   // lake
    { 0, 0, 255 },       // river
};
int terrainOf(char c) { for (int i = 0; i < WT_COUNT; ++i) if (kTerrainChar[i] == c) return i; return c == ' ' ? WT_SEA : -1; }
int siteOf(char c) { for (int i = 0; i < WS_COUNT; ++i) if (kSiteChar[i] == c) return i; return -1; }
int siteNamed(const std::string& s) {
    for (int i = 0; i < WS_COUNT; ++i) if (s == kSiteName[i]) return i;
    if (s == "cave" || s == "cavern" || s == "caverns") return WS_CAVES;
    if (s == "mine") return WS_MINES;
    if (s == "dungeons") return WS_DUNGEON;
    if (s == "towers") return WS_TOWER;
    if (s == "settlements" || s == "village" || s == "city") return WS_SETTLEMENT;
    return -1;
}

const char* kTerrainName[WT_COUNT] = { "sea", "plains", "moor", "hills", "forest", "wooded hills", "deep forest", "swamp", "mountains", "pass", "lake", "river" };

// A PDF's page as a picture in the temporary folder ("" if no tool on this machine can do it).
std::string pdfToPicture(const std::string& file, int page, std::string& err) {
    namespace fs = std::filesystem;
    std::error_code ec;
    auto quoted = [](const std::string& s) { std::string q = "'"; for (char c : s) { if (c == '\'') q += "'\\''"; else q += c; } return q + "'"; };
    const fs::path base = fs::temp_directory_path(ec) / ("vx_world_map_" + std::to_string((unsigned)mixu((uint32_t)std::hash<std::string>()(file) + (uint32_t)page)));
    const std::string png = base.string() + ".png";
    fs::remove(png, ec);
#ifndef _WIN32
    std::string cmd = "pdftoppm -png -r 110 -singlefile -f " + std::to_string(page) + " -l " + std::to_string(page) + " " + quoted(file) + " " + quoted(base.string()) + " >/dev/null 2>&1";
    if (std::system(cmd.c_str()) == 0 && fs::is_regular_file(png, ec)) return png;
    if (page == 1) {                                             // macOS: sips renders the first page
        cmd = "sips -s format png " + quoted(file) + " --out " + quoted(png) + " >/dev/null 2>&1";
        if (std::system(cmd.c_str()) == 0 && fs::is_regular_file(png, ec)) return png;
    }
#endif
    err = "the PDF " + file + " could not be turned into a picture here (it needs pdftoppm from poppler; a Mac's own sips reads page 1 only). Import it in tools/world_creator.html instead, which reads PDFs itself";
    return "";
}

// What lies under a river or a marked place: the kind of country most of the squares around it have.
void settle(WorldMap& m, const std::vector<uint8_t>& open) {
    std::vector<uint8_t> left = open;
    for (int round = 0; round < m.W + m.H; ++round) {
        bool any = false, changed = false;
        std::vector<uint8_t> next = left; std::vector<uint8_t> cell = m.cell;
        for (int y = 0; y < m.H; ++y) for (int x = 0; x < m.W; ++x) {
            const size_t i = (size_t)(y * m.W + x);
            if (!left[i]) continue;
            any = true;
            int n[WT_COUNT] = { 0 }, best = -1;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                int xx = x + dx, yy = y + dy;
                if ((!dx && !dy) || xx < 0 || yy < 0 || xx >= m.W || yy >= m.H || left[(size_t)(yy * m.W + xx)]) continue;
                int t = m.cell[(size_t)(yy * m.W + xx)];
                if (t == WT_SEA || t == WT_LAKE) continue;                 // a river or a place lies on land
                if (t == WT_PASS) t = WT_MOUNT;
                ++n[t];
            }
            for (int t = 0; t < WT_COUNT; ++t) if (n[t] > 0 && (best < 0 || n[t] > n[best])) best = t;
            if (best < 0) continue;
            cell[i] = (uint8_t)best; next[i] = 0; changed = true;
        }
        m.cell.swap(cell); left.swap(next);
        if (!any) return;
        if (!changed) break;
    }
    for (size_t i = 0; i < left.size(); ++i) if (left[i]) m.cell[i] = WT_PLAINS;
}

void numberSites(WorldMap& m) {
    int n[WS_COUNT] = { 0 };
    for (WorldSite& s : m.sites) s.number = ++n[s.kind];
}

// "key = value; key = value"
void siteKeys(const std::string& rest, WorldSite& s, bool& haveAt, std::string& err) {
    std::stringstream ss(rest); std::string part;
    while (std::getline(ss, part, ';')) {
        size_t eq = part.find('=');
        if (eq == std::string::npos) { if (!trim(part).empty()) err = "\"" + trim(part) + "\" is not understood (write name = ..., map = ..., at = x, y)"; continue; }
        const std::string k = lower(trim(part.substr(0, eq))), v = trim(part.substr(eq + 1));
        if (k == "name") s.name = v;
        else if (k == "map") s.map = v;
        else if (k == "at") { float x = 0, y = 0; if (sscanf(v.c_str(), "%f , %f", &x, &y) == 2 || sscanf(v.c_str(), "%f %f", &x, &y) == 2) { s.x = x + 0.5f; s.y = y + 0.5f; haveAt = true; } else err = "at = needs two numbers, the square across and down"; }
        else if (k == "kind" && s.kind == WS_SETTLEMENT) { const std::string t = lower(v); s.towerKind = t == "village" ? 0 : t == "town" ? 1 : t == "city" ? 2 : t == "metropolis" ? 3 : -1; if (s.towerKind < 0) err = "a settlement's kind is village, town, city or metropolis (leave it out and the dice decide)"; }
        else if (k == "kind") { const std::string t = lower(v); s.towerKind = t == "watchtower" ? 0 : t == "keep" ? 1 : t == "spire" ? 2 : -1; if (s.towerKind < 0) err = "a tower's kind is watchtower, keep or spire"; }
        else if (k == "floors") s.floors = std::clamp(atoi(v.c_str()), 2, 7);
        else err = "\"" + k + "\" is not understood (name, map, at, kind, floors)";
    }
}

}  // namespace

const char* worldSiteName(int kind) { return kind >= 0 && kind < WS_COUNT ? kSiteName[kind] : "?"; }
char worldTerrainChar(int t) { return t >= 0 && t < WT_COUNT ? kTerrainChar[t] : '?'; }
char worldSiteChar(int k) { return k >= 0 && k < WS_COUNT ? kSiteChar[k] : '?'; }
const uint8_t* worldTerrainColour(int t) { return kColour[t >= 0 && t < WT_COUNT ? t : 0]; }
int worldTerrainNamed(const std::string& name) {
    const std::string n = lower(trim(name));
    for (int i = 0; i < WT_COUNT; ++i) if (n == kTerrainName[i]) return i;
    return n == "mountain" ? WT_MOUNT : n == "woods" || n == "wood" ? WT_FOREST : n == "ocean" || n == "water" ? WT_SEA : n == "marsh" ? WT_SWAMP : n == "grass" || n == "grassland" || n == "plain" ? WT_PLAINS : -1;
}

bool isWorldText(const std::string& text) {
    std::stringstream ss(text); std::string line;
    while (std::getline(ss, line)) {
        const std::string t = lower(trim(line));
        if (t == "map") return false;
        if (t.rfind("world:", 0) == 0) return true;
    }
    return false;
}

bool parseWorldText(const std::string& text, const std::string& dir, WorldMap& out, std::string& err) {
    out = WorldMap();
    std::stringstream ss(text); std::string line;
    struct Later { WorldSite s; bool haveAt; int number; int lineNo; };
    std::vector<Later> later;
    std::vector<std::string> rows;
    bool body = false; int lineNo = 0, sqW = 0, sqH = 0;
    WorldPicture how;
    while (std::getline(ss, line)) {
        ++lineNo;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (body) { if (!trim(line).empty() || !rows.empty()) rows.push_back(line); continue; }
        std::string t = trim(line);
        if (t.empty() || t[0] == ';') continue;
        if (lower(t) == "map") { body = true; continue; }
        size_t colon = t.find(':');
        if (colon == std::string::npos) { err = "line " + std::to_string(lineNo) + ": \"" + t + "\" is not understood (the drawing begins after a line \"map\")"; return false; }
        std::string key = lower(trim(t.substr(0, colon))), val = trim(t.substr(colon + 1));
        if (key == "world") out.name = val;
        else if (key == "size") out.size = (float)atof(val.c_str());
        else if (key == "picture") out.picture = val;
        else if (key == "page") how.page = std::max(1, atoi(val.c_str()));
        else if (key == "margins") {
            float m[4] = { 0, 0, 0, 0 };
            if (sscanf(val.c_str(), "%f %*[, ] %f %*[, ] %f %*[, ] %f", &m[0], &m[1], &m[2], &m[3]) != 4 && sscanf(val.c_str(), "%f %f %f %f", &m[0], &m[1], &m[2], &m[3]) != 4) { err = "margins: needs four numbers in percent: left, top, right, bottom"; return false; }
            for (int i = 0; i < 4; ++i) how.margin[i] = std::clamp(m[i], 0.f, 45.f) / 100.f;
        }
        else if (key == "colour" || key == "color") {          // "colour: 236, 222, 180 = plains"
            int r = 0, g = 0, b = 0; const size_t eq = val.find('=');
            const int t = eq == std::string::npos ? -1 : worldTerrainNamed(val.substr(eq + 1));
            if (t < 0 || (sscanf(val.c_str(), "%d , %d , %d", &r, &g, &b) != 3 && sscanf(val.c_str(), "%d %d %d", &r, &g, &b) != 3)) { err = "line " + std::to_string(lineNo) + ": write colour: red, green, blue = kind of country (sea, plains, moor, hills, forest, wooded hills, deep forest, swamp, mountains, pass, lake, river)"; return false; }
            how.colours.push_back({ (uint8_t)std::clamp(r, 0, 255), (uint8_t)std::clamp(g, 0, 255), (uint8_t)std::clamp(b, 0, 255), (uint8_t)t });
        }
        else if (key == "squares") { if (sscanf(val.c_str(), "%d %*[x, ] %d", &sqW, &sqH) != 2 && sscanf(val.c_str(), "%d %d", &sqW, &sqH) != 2) { err = "squares: needs two numbers, across and down"; return false; } }
        else {
            // "dungeon 2: name = ...; map = ..."
            char word[32] = { 0 }; int number = 0;
            int got = sscanf(key.c_str(), "%31s %d", word, &number);
            int kind = got >= 1 ? siteNamed(word) : -1;
            if (kind < 0) { err = "line " + std::to_string(lineNo) + ": \"" + key + "\" is not understood"; return false; }
            Later l; l.s.kind = kind; l.haveAt = false; l.number = got >= 2 ? number : 1; l.lineNo = lineNo;
            std::string e;
            siteKeys(val, l.s, l.haveAt, e);
            if (!e.empty()) { err = "line " + std::to_string(lineNo) + ": " + e; return false; }
            later.push_back(l);
        }
    }
    while (!rows.empty() && trim(rows.back()).empty()) rows.pop_back();
    std::vector<uint8_t> open;
    if (!out.picture.empty()) {
        if (sqW < 8 || sqH < 8) { err = "a world from a picture needs a line \"squares: across down\" (8 or more each way)"; return false; }
        WorldMap pic; const std::string keepName = out.name, keepPic = out.picture; const float keepSize = out.size;
        std::string f = out.picture;
        if (!std::filesystem::path(f).is_absolute() && !dir.empty()) f = (std::filesystem::path(dir) / f).string();
        if (!readWorldImage(f, sqW, sqH, pic, err, &how)) return false;
        out = pic; out.name = keepName; out.picture = keepPic; out.size = keepSize;
        open.assign((size_t)(out.W * out.H), 0);
    } else {
        if (rows.size() < 8) { err = "the drawing after the line \"map\" needs 8 rows or more"; return false; }
        out.H = (int)rows.size();
        for (const std::string& r : rows) out.W = std::max(out.W, (int)r.size());
        if (out.W < 8) { err = "the drawing needs 8 squares or more across"; return false; }
        if (out.W > 512 || out.H > 512) { err = "the drawing is larger than 512 squares"; return false; }
        out.cell.assign((size_t)(out.W * out.H), WT_SEA); out.river.assign((size_t)(out.W * out.H), 0);
        open.assign((size_t)(out.W * out.H), 0);
        for (int y = 0; y < out.H; ++y) for (int x = 0; x < (int)rows[(size_t)y].size(); ++x) {
            const char c = rows[(size_t)y][(size_t)x];
            const size_t i = (size_t)(y * out.W + x);
            int t = terrainOf(c), s = siteOf(c);
            if (t == WT_RIVER) { out.river[i] = 1; open[i] = 1; }
            else if (t >= 0) out.cell[i] = (uint8_t)t;
            else if (s >= 0) { WorldSite w; w.kind = s; w.x = x + 0.5f; w.y = y + 0.5f; out.sites.push_back(w); open[i] = 1; }
            else { err = "row " + std::to_string(y + 1) + ", square " + std::to_string(x + 1) + ": the sign \"" + std::string(1, c) + "\" is not known"; return false; }
        }
    }
    for (size_t i = 0; i < out.river.size(); ++i) if (out.river[i]) open[i] = 1;
    numberSites(out);
    // the head's lines: more about a place the drawing marks, or a place set by "at = x, y"
    for (const Later& l : later) {
        if (l.haveAt) {
            if (l.s.x < 0 || l.s.y < 0 || l.s.x >= out.W || l.s.y >= out.H) { err = "line " + std::to_string(l.lineNo) + ": at = lies outside the map"; return false; }
            out.sites.push_back(l.s);
            numberSites(out);
            continue;
        }
        bool found = false;
        for (WorldSite& s : out.sites) if (s.kind == l.s.kind && s.number == l.number) {
            if (!l.s.name.empty()) s.name = l.s.name;
            if (!l.s.map.empty()) s.map = l.s.map;
            if (l.s.towerKind >= 0) s.towerKind = l.s.towerKind;
            if (l.s.floors > 0) s.floors = l.s.floors;
            found = true;
        }
        if (!found) { err = "line " + std::to_string(l.lineNo) + ": the map marks no " + std::string(kSiteName[l.s.kind]) + " " + std::to_string(l.number); return false; }
    }
    settle(out, open);
    int land = 0;
    for (uint8_t c : out.cell) land += c != WT_SEA;
    if (land < 24) { err = "the map shows hardly any land"; return false; }
    if (out.count(WS_TOWN) > 1 || out.count(WS_CASTLE) > 1) { err = "a land has one town and one castle"; return false; }
    if (out.count(WS_DUNGEON) > 6 || out.count(WS_CAVES) > 6 || out.count(WS_MINES) > 3 || out.count(WS_TOWER) > 40) { err = "a land holds at most 6 dungeons, 6 cave systems, 3 mines and 40 towers"; return false; }
    if (out.count(WS_SETTLEMENT) > 6) { err = "a land holds at most 6 settlements beside the town the hero starts in"; return false; }
    if (out.size != 0 && (out.size < 600.f || out.size > 3328.f)) { err = "size: is the length of the map's longer side in meters, 600 to 3328"; return false; }
    return true;
}

std::string writeWorldText(const WorldMap& m) {
    std::string s = "world: " + (m.name.empty() ? std::string("Unnamed land") : m.name) + "\n";
    char b[160];
    if (m.size > 0) { snprintf(b, sizeof(b), "size: %g\n", m.size); s += b; }
    std::vector<char> g((size_t)(m.W * m.H));
    for (size_t i = 0; i < g.size(); ++i) g[i] = m.river[i] ? 'r' : kTerrainChar[m.cell[i]];
    for (const WorldSite& w : m.sites) {
        int x = std::clamp((int)w.x, 0, m.W - 1), y = std::clamp((int)w.y, 0, m.H - 1);
        g[(size_t)(y * m.W + x)] = kSiteChar[w.kind];
    }
    // the drawing numbers its places in reading order: write the head's lines by those numbers
    std::vector<const WorldSite*> order;
    for (const WorldSite& w : m.sites) order.push_back(&w);
    std::stable_sort(order.begin(), order.end(), [](const WorldSite* a, const WorldSite* b) { return (int)a->y != (int)b->y ? (int)a->y < (int)b->y : (int)a->x < (int)b->x; });
    int n[WS_COUNT] = { 0 };
    for (const WorldSite* w : order) {
        int num = ++n[w->kind];
        std::string keys;
        if (!w->name.empty()) keys += "name = " + w->name;
        if (!w->map.empty()) keys += std::string(keys.empty() ? "" : "; ") + "map = " + w->map;
        if (w->towerKind >= 0 && w->kind == WS_SETTLEMENT) keys += std::string(keys.empty() ? "" : "; ") + "kind = " + (w->towerKind == 0 ? "village" : w->towerKind == 1 ? "town" : w->towerKind == 2 ? "city" : "metropolis");
        else if (w->towerKind >= 0) keys += std::string(keys.empty() ? "" : "; ") + "kind = " + (w->towerKind == 0 ? "watchtower" : w->towerKind == 1 ? "keep" : "spire");
        if (w->floors > 0) keys += std::string(keys.empty() ? "" : "; ") + "floors = " + std::to_string(w->floors);
        if (keys.empty()) continue;
        s += std::string(kSiteName[w->kind]) + " " + std::to_string(num) + ": " + keys + "\n";
    }
    s += "map\n";
    for (int y = 0; y < m.H; ++y) { s.append(&g[(size_t)(y * m.W)], (size_t)m.W); s += "\n"; }
    return s;
}

bool readWorldImage(const std::string& fileIn, int sw, int sh, WorldMap& out, std::string& err, const WorldPicture* how) {
    std::string file = fileIn;
    if (lower(std::filesystem::path(file).extension().string()) == ".pdf") { file = pdfToPicture(fileIn, how ? how->page : 1, err); if (file.empty()) return false; }
    std::ifstream in(file, std::ios::binary);
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    int w = 0, h = 0, comp = 0;
    unsigned char* px = bytes.empty() ? nullptr : stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, &comp, 3);
    if (!px) { err = "the picture " + file + " cannot be read"; return false; }
    if (sw < 8 || sh < 8 || sw > 512 || sh > 512) { stbi_image_free(px); err = "a world map has 8 to 512 squares each way"; return false; }
    // the part of the picture inside the margins
    const float ml = how ? how->margin[0] : 0.f, mt = how ? how->margin[1] : 0.f, mr = how ? how->margin[2] : 0.f, mb = how ? how->margin[3] : 0.f;
    const float ox = w * ml, oy = h * mt, cw = w * (1.f - ml - mr), ch = h * (1.f - mt - mb);
    if (cw < sw * 3 || ch < sh * 3) { stbi_image_free(px); err = "the picture is too small: a square needs 3 pixels or more"; return false; }
    out = WorldMap();
    out.W = sw; out.H = sh;
    out.cell.assign((size_t)(sw * sh), WT_SEA); out.river.assign((size_t)(sw * sh), 0);
    for (int y = 0; y < sh; ++y) for (int x = 0; x < sw; ++x) {
        // the middle of the square votes: the colours run into each other at its edges
        int x0 = (int)(ox + (x + 0.2f) * cw / sw), x1 = std::max(x0 + 1, (int)(ox + (x + 0.8f) * cw / sw)), y0 = (int)(oy + (y + 0.2f) * ch / sh), y1 = std::max(y0 + 1, (int)(oy + (y + 0.8f) * ch / sh));
        int votes[WT_COUNT] = { 0 };
        for (int py = y0; py < y1 && py < h; ++py) for (int pxx = x0; pxx < x1 && pxx < w; ++pxx) {
            const unsigned char* c = &px[(size_t)(py * w + pxx) * 3];
            int best = WT_SEA; long bd = 1L << 40;
            if (how && !how->colours.empty()) {                                   // the map's own colours
                for (const WorldColour& k : how->colours) {
                    long dr = c[0] - k.r, dg = c[1] - k.g, db = c[2] - k.b;
                    long d = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
                    if (d < bd) { bd = d; best = k.terrain; }
                }
                if (c[0] > 235 && c[1] > 235 && c[2] > 235 && bd > 1500) best = WT_SEA;
            }
            else if (c[0] > 235 && c[1] > 235 && c[2] > 235) best = WT_SEA;       // blank paper is the sea
            else for (int t = 0; t < WT_COUNT; ++t) {
                long dr = c[0] - kColour[t][0], dg = c[1] - kColour[t][1], db = c[2] - kColour[t][2];
                long d = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
                if (d < bd) { bd = d; best = t; }
            }
            ++votes[best];
        }
        int best = 0;
        for (int t = 1; t < WT_COUNT; ++t) if (votes[t] > votes[best]) best = t;
        const size_t i = (size_t)(y * sw + x);
        if (best == WT_RIVER) out.river[i] = 1; else out.cell[i] = (uint8_t)best;
    }
    stbi_image_free(px);
    std::vector<uint8_t> open = out.river;
    settle(out, open);
    return true;
}

// ---- the map in use ----
namespace {
std::string gWorldFile;
bool gWorldLoaded = false, gHaveWorld = false;
WorldMap gWorld;
uint32_t gWorldHash = 0;
}

void setWorldFile(const std::string& file) { gWorldFile = file; gWorldLoaded = false; }

const WorldMap* userWorld() {
    if (gWorldLoaded) return gHaveWorld ? &gWorld : nullptr;
    gWorldLoaded = true; gHaveWorld = false; gWorldHash = 0;
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<std::string> files;
    bool named = true;
    if (!gWorldFile.empty()) files.push_back(gWorldFile);
    else if (const char* e = std::getenv("VX_WORLD")) { if (*e) files.push_back(e); }
    if (files.empty()) {
        named = false;
        std::vector<std::string> dirs;
        if (const char* e = std::getenv("VX_MAPS")) dirs.push_back(e);
        else { dirs.push_back("maps"); dirs.push_back("../maps"); }
        for (const std::string& d : dirs) {
            if (!fs::is_directory(d, ec)) continue;
            for (const auto& e : fs::directory_iterator(d, ec)) if (e.is_regular_file(ec) && lower(e.path().extension().string()) == ".txt") files.push_back(e.path().string());
            std::sort(files.begin(), files.end());
            break;
        }
    }
    for (const std::string& f : files) {
        std::ifstream in(f, std::ios::binary);
        if (!in) { if (named) printf("[world map] %s cannot be opened: the land is laid out by the seed\n", f.c_str()); continue; }
        std::stringstream ss; ss << in.rdbuf();
        const std::string text = ss.str();
        if (!isWorldText(text)) { if (named) printf("[world map] %s is no world map (its head has no \"world:\" line): the land is laid out by the seed\n", f.c_str()); continue; }
        if (gHaveWorld) { printf("[world map] %s is not used: the land is drawn from %s\n", f.c_str(), gWorld.file.c_str()); continue; }
        std::string err;
        WorldMap m;
        if (!parseWorldText(text, fs::path(f).parent_path().string(), m, err)) { printf("[world map] %s is not used: %s\n", f.c_str(), err.c_str()); continue; }
        m.file = f;
        gWorld = m; gHaveWorld = true;
        uint32_t h = 0x57a7u;
        for (char c : writeWorldText(m)) h = mixu(h ^ (uint8_t)c);
        gWorldHash = h ? h : 1u;
    }
    return gHaveWorld ? &gWorld : nullptr;
}
uint32_t userWorldHash() { userWorld(); return gHaveWorld ? gWorldHash : 0u; }
int userWorldRegions(int full) {
    const WorldMap* m = userWorld();
    if (!m || m->size <= 0) return 0;
    return std::clamp((int)std::ceil(m->size / 25.6f) + 4, 24, full);       // with a strip of open sea round the map
}

// ---- the fields ----
namespace {

// Squared distance from every point to the nearest point where `in` is set (Felzenszwalb and Huttenlocher), in points.
std::vector<float> distTo(const std::vector<uint8_t>& in, int nx, int nz) {
    const float INF = 1e12f;
    std::vector<float> d((size_t)nx * nz);
    for (size_t i = 0; i < d.size(); ++i) d[i] = in[i] ? 0.f : INF;
    const int n = std::max(nx, nz);
    std::vector<float> f((size_t)n), z((size_t)n + 1), o((size_t)n);
    std::vector<int> v((size_t)n);
    auto pass = [&](int len, int stride, size_t base) {
        for (int i = 0; i < len; ++i) f[(size_t)i] = d[base + (size_t)i * stride];
        int k = 0; v[0] = 0; z[0] = -INF; z[1] = INF;
        for (int q = 1; q < len; ++q) {
            float s;
            for (;;) {
                const int p = v[(size_t)k];
                s = ((f[(size_t)q] + (float)q * q) - (f[(size_t)p] + (float)p * p)) / (2.f * q - 2.f * p);
                if (s <= z[(size_t)k] && k > 0) --k; else break;
            }
            ++k; v[(size_t)k] = q; z[(size_t)k] = s; z[(size_t)k + 1] = INF;
        }
        k = 0;
        for (int q = 0; q < len; ++q) {
            while (z[(size_t)k + 1] < (float)q) ++k;
            const int p = v[(size_t)k];
            o[(size_t)q] = (float)(q - p) * (q - p) + f[(size_t)p];
        }
        for (int i = 0; i < len; ++i) d[base + (size_t)i * stride] = o[(size_t)i];
    };
    for (int x = 0; x < nx; ++x) pass(nz, nx, (size_t)x);
    for (int zz = 0; zz < nz; ++zz) pass(nx, 1, (size_t)zz * nx);
    for (float& x : d) x = std::sqrt(std::min(x, 1e10f));
    return d;
}
// Meters inside (positive) or outside (negative) the set.
std::vector<float> signedIn(const std::vector<uint8_t>& in, int nx, int nz, float g) {
    std::vector<uint8_t> out(in.size());
    bool any = false, all = true;
    for (size_t i = 0; i < in.size(); ++i) { out[i] = !in[i]; any = any || in[i]; all = all && in[i]; }
    std::vector<float> r(in.size(), -1e6f);
    if (!any) return r;
    std::vector<float> toIn = distTo(in, nx, nz), toOut = all ? std::vector<float>(in.size(), 1e4f) : distTo(out, nx, nz);
    for (size_t i = 0; i < in.size(); ++i) r[i] = in[i] ? (toOut[i] - 0.5f) * g : -(toIn[i] - 0.5f) * g;
    return r;
}
// The connected pieces of a set.
std::vector<UserLand::Blob> blobs(const std::vector<uint8_t>& in, const std::vector<float>& sd, int nx, int nz, float g, std::vector<int>* labelOut = nullptr) {
    std::vector<int> label(in.size(), -1);
    std::vector<UserLand::Blob> out;
    std::vector<int> stack;
    for (size_t s = 0; s < in.size(); ++s) {
        if (!in[s] || label[s] >= 0) continue;
        const int id = (int)out.size();
        double sx = 0, sz = 0; int n = 0; float deep = 0; size_t deepAt = s;
        label[s] = id; stack.push_back((int)s);
        while (!stack.empty()) {
            const int i = stack.back(); stack.pop_back();
            const int x = i % nx, z = i / nx;
            sx += x; sz += z; ++n;
            if (sd[(size_t)i] > deep) { deep = sd[(size_t)i]; deepAt = (size_t)i; }
            const int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
            for (int k = 0; k < 4; ++k) {
                const int xx = x + dx[k], zz = z + dz[k];
                if (xx < 0 || zz < 0 || xx >= nx || zz >= nz) continue;
                const size_t j = (size_t)zz * nx + xx;
                if (in[j] && label[j] < 0) { label[j] = id; stack.push_back((int)j); }
            }
        }
        UserLand::Blob b;
        b.c = vec2((float)(sx / n) * g, (float)(sz / n) * g);
        // a crescent's middle may lie outside it: then the point deepest inside stands for it
        { const int cx = std::clamp((int)std::lround(sx / n), 0, nx - 1), cz = std::clamp((int)std::lround(sz / n), 0, nz - 1); if (label[(size_t)cz * nx + cx] != id) b.c = vec2((float)(deepAt % (size_t)nx) * g, (float)(deepAt / (size_t)nx) * g); }
        b.r = std::sqrt((float)n * g * g / 3.14159265f); b.in = deep;
        out.push_back(b);
    }
    if (labelOut) labelOut->swap(label);
    return out;
}

std::vector<vec2> chaikin2(const std::vector<vec2>& l) {
    if (l.size() < 3) return l;
    std::vector<vec2> o; o.push_back(l.front());
    for (size_t i = 0; i + 1 < l.size(); ++i) { o.push_back(glm::mix(l[i], l[i + 1], 0.25f)); o.push_back(glm::mix(l[i], l[i + 1], 0.75f)); }
    o.push_back(l.back());
    return o;
}

// The rivers of the drawing as lines through the middles of their squares: the longest run of every stretch of
// river squares, then the arms that branch off it.
std::vector<std::vector<glm::ivec2>> traceRivers(const WorldMap& m) {
    const int W = m.W, H = m.H;
    std::vector<std::vector<glm::ivec2>> lines;
    std::vector<int> comp((size_t)(W * H), -1);
    // steps along the squares' sides come before steps across their corners, so a line does not cut a corner it need not
    const int dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    auto bfs = [&](const std::vector<int>& from, int id, std::vector<int>& dist, std::vector<int>& par) {
        dist.assign((size_t)(W * H), -1); par.assign((size_t)(W * H), -1);
        std::deque<int> q;
        for (int s : from) { dist[(size_t)s] = 0; q.push_back(s); }
        int last = from.empty() ? -1 : from[0];
        while (!q.empty()) {
            const int i = q.front(); q.pop_front(); last = i;
            for (int k = 0; k < 8; ++k) {
                const int x = i % W + dx[k], y = i / W + dy[k];
                if (x < 0 || y < 0 || x >= W || y >= H) continue;
                const int j = y * W + x;
                if (comp[(size_t)j] != id || dist[(size_t)j] >= 0) continue;
                dist[(size_t)j] = dist[(size_t)i] + 1; par[(size_t)j] = i; q.push_back(j);
            }
        }
        return last;
    };
    int ids = 0;
    for (int s = 0; s < W * H; ++s) {
        if (!m.river[(size_t)s] || comp[(size_t)s] >= 0) continue;
        const int id = ids++;
        std::vector<int> stack = { s }; comp[(size_t)s] = id;
        std::vector<int> cells;
        while (!stack.empty()) {
            const int i = stack.back(); stack.pop_back(); cells.push_back(i);
            for (int k = 0; k < 8; ++k) {
                const int x = i % W + dx[k], y = i / W + dy[k];
                if (x < 0 || y < 0 || x >= W || y >= H) continue;
                const int j = y * W + x;
                if (m.river[(size_t)j] && comp[(size_t)j] < 0) { comp[(size_t)j] = id; stack.push_back(j); }
            }
        }
        std::vector<int> dist, par;
        const int a = bfs({ s }, id, dist, par);
        const int b = bfs({ a }, id, dist, par);
        std::vector<uint8_t> covered((size_t)(W * H), 0);
        auto cover = [&](const std::vector<glm::ivec2>& l) { for (glm::ivec2 c : l) for (int k = -1; k < 8; ++k) { const int x = c.x + (k < 0 ? 0 : dx[k]), y = c.y + (k < 0 ? 0 : dy[k]); if (x >= 0 && y >= 0 && x < W && y < H) covered[(size_t)(y * W + x)] = 1; } };
        std::vector<glm::ivec2> line;
        for (int i = b; i >= 0; i = par[(size_t)i]) line.push_back(glm::ivec2(i % W, i / W));
        lines.push_back(line); cover(line);
        for (int arm = 0; arm < 12; ++arm) {
            std::vector<int> from;
            for (int i : cells) if (covered[(size_t)i]) from.push_back(i);
            bfs(from, id, dist, par);
            int far = -1;
            for (int i : cells) if (!covered[(size_t)i] && (far < 0 || dist[(size_t)i] > dist[(size_t)far])) far = i;
            if (far < 0) break;
            std::vector<glm::ivec2> l2;
            for (int i = far; i >= 0; i = par[(size_t)i]) l2.push_back(glm::ivec2(i % W, i / W));
            lines.push_back(l2); cover(l2);
        }
    }
    return lines;
}

}  // namespace

float UserLand::at(const std::vector<float>& f, float x, float z) const {
    float fx = glm::clamp(x / g, 0.f, (float)nx - 1.001f), fz = glm::clamp(z / g, 0.f, (float)nz - 1.001f);
    int ix = (int)fx, iz = (int)fz;
    const float* a = &f[(size_t)iz * nx + ix];
    float tx = fx - ix, tz = fz - iz;
    return glm::mix(glm::mix(a[0], a[1], tx), glm::mix(a[nx], a[nx + 1], tx), tz);
}
int UserLand::lakeAt(float x, float z) const {
    int ix = glm::clamp((int)std::lround(x / g), 0, nx - 1), iz = glm::clamp((int)std::lround(z / g), 0, nz - 1);
    return lakeId[(size_t)iz * nx + ix];
}

std::shared_ptr<const UserLand> buildUserLand(const WorldMap& m, float sizeX, float sizeZ) {
    auto L = std::make_shared<UserLand>();
    const float g = UserLand::g;
    L->nx = (int)std::ceil(sizeX / g) + 1; L->nz = (int)std::ceil(sizeZ / g) + 1;
    const int nx = L->nx, nz = L->nz; const size_t N = (size_t)nx * nz;
    // the map lies in the middle of the grid with open sea round it
    const float room = std::min(sizeX, sizeZ) - 96.f;
    L->cell = room / (float)std::max(m.W, m.H);
    L->origin = vec2(sizeX - L->cell * m.W, sizeZ - L->cell * m.H) * 0.5f;
    const float cs = L->cell;
    // A point takes the kind of country that weighs most among the squares round it (each square spreads over its
    // neighbours as a quadratic spline), so a staircase of squares becomes a slanting or rounded border; and the
    // point asks from a place moved by noise, so the border swings in and out on the way.
    const float amp = std::min(0.62f * cs, 46.f), f1 = 1.f / (4.2f * cs), f2 = 1.f / (1.3f * cs);
    std::vector<uint8_t> kind(N);
    for (int z = 0; z < nz; ++z) for (int x = 0; x < nx; ++x) {
        const float mx = x * g, mz = z * g;
        float wx = mx + amp * (0.8f * fbm2(mx * f1 + 17.f, mz * f1 + 91.f, 2) + 0.4f * fbm2(mx * f2 + 5.f, mz * f2 + 33.f, 2)) + 5.f * fbm2(mx * 0.03f + 3.f, mz * 0.03f + 77.f, 2);
        float wz = mz + amp * (0.8f * fbm2(mx * f1 + 63.f, mz * f1 + 7.f, 2) + 0.4f * fbm2(mx * f2 + 71.f, mz * f2 + 13.f, 2)) + 5.f * fbm2(mx * 0.03f + 41.f, mz * 0.03f + 19.f, 2);
        const float u = (wx - L->origin.x) / cs - 0.5f, v = (wz - L->origin.y) / cs - 0.5f;      // in squares, from the middle of square 0, 0
        const int iu = (int)std::floor(u + 0.5f), iv = (int)std::floor(v + 0.5f);
        const float du = u - iu, dv = v - iv;                                                  // -0.5 .. 0.5
        const float wu[3] = { 0.5f * (0.5f - du) * (0.5f - du), 0.75f - du * du, 0.5f * (0.5f + du) * (0.5f + du) };
        const float wv[3] = { 0.5f * (0.5f - dv) * (0.5f - dv), 0.75f - dv * dv, 0.5f * (0.5f + dv) * (0.5f + dv) };
        float weight[WT_COUNT] = { 0 };
        for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) weight[m.at(iu + i - 1, iv + j - 1)] += wu[i] * wv[j];
        weight[WT_MOUNT] += weight[WT_PASS];                                // a pass is part of its range
        int t = WT_SEA;
        for (int k = 1; k < WT_COUNT; ++k) if (k != WT_PASS && weight[k] > weight[t]) t = k;
        if (t == WT_MOUNT && m.at(iu, iv) == WT_PASS) t = WT_PASS;
        const float edge = std::min(std::min(mx, mz), std::min(sizeX - mx, sizeZ - mz));
        if (edge < 44.f) t = WT_SEA;
        kind[(size_t)z * nx + x] = (uint8_t)t;
    }
    auto maskOf = [&](std::initializer_list<int> ts) { std::vector<uint8_t> k(N, 0); for (size_t i = 0; i < N; ++i) for (int t : ts) if (kind[i] == t) k[i] = 1; return k; };
    {
        std::vector<uint8_t> land(N);
        int n = 0;
        for (size_t i = 0; i < N; ++i) { land[i] = kind[i] != WT_SEA; n += land[i]; }
        L->coast = signedIn(land, nx, nz, g);
        L->landKm2 = (float)n * g * g * 1e-6f;
    }
    {
        std::vector<uint8_t> k = maskOf({ WT_LAKE });
        L->lake = signedIn(k, nx, nz, g);
        std::vector<int> label;
        L->lakes = blobs(k, L->lake, nx, nz, g, &label);
        L->lakeId.assign(N, 0);
        // every point knows the nearest lake: asked about from the shore as well
        std::vector<int> near(label);
        for (int pass = 0; pass < 6; ++pass) {
            std::vector<int> nxt = near;
            for (int z = 1; z < nz - 1; ++z) for (int x = 1; x < nx - 1; ++x) { size_t i = (size_t)z * nx + x; if (near[i] < 0) for (int d : { 1, -1, nx, -nx }) if (near[i + d] >= 0) { nxt[i] = near[i + d]; break; } }
            near.swap(nxt);
        }
        for (size_t i = 0; i < N; ++i) L->lakeId[i] = (uint8_t)std::clamp(near[i], 0, 255);
    }
    {
        std::vector<uint8_t> k = maskOf({ WT_MOUNT, WT_PASS });
        L->mount = signedIn(k, nx, nz, g);
        std::vector<int> label;
        L->mounts = blobs(k, L->mount, nx, nz, g, &label);
        L->mountW.assign(N, 0.f); L->mountH.assign(N, 0.f);
        for (size_t i = 0; i < N; ++i) if (label[i] >= 0) {
            // The crest lies as far in as the range is deep, up to a limit: a broader range is a high massif. A narrow
            // strip of mountain squares makes foothills: it never reaches the height where the crags begin.
            const float in = L->mounts[(size_t)label[i]].in;
            const float w = glm::clamp(in, 30.f, 95.f);
            L->mountW[i] = w; L->mountH[i] = 17.f + 0.34f * w;
        }
        // the marks of the passes: the middle of each stretch of pass squares
        std::vector<uint8_t> pk = maskOf({ WT_PASS });
        std::vector<float> psd = signedIn(pk, nx, nz, g);
        for (const UserLand::Blob& b : blobs(pk, psd, nx, nz, g)) L->passes.push_back(b.c);
    }
    { std::vector<uint8_t> k = maskOf({ WT_SWAMP }); L->swamp = signedIn(k, nx, nz, g); L->swamps = blobs(k, L->swamp, nx, nz, g); }
    { std::vector<uint8_t> k = maskOf({ WT_DEEP }); L->deep = signedIn(k, nx, nz, g); L->deeps = blobs(k, L->deep, nx, nz, g); }
    L->forest = signedIn(maskOf({ WT_FOREST, WT_WOODHILLS, WT_DEEP }), nx, nz, g);
    L->moor = signedIn(maskOf({ WT_MOOR }), nx, nz, g);
    {
        std::vector<uint8_t> k = maskOf({ WT_HILLS, WT_WOODHILLS, WT_MOUNT, WT_PASS });
        std::vector<float> h(N), t(N);
        for (size_t i = 0; i < N; ++i) h[i] = k[i] ? 1.f : 0.f;
        const int R = 5;
        for (int round = 0; round < 2; ++round) {
            for (int z = 0; z < nz; ++z) for (int x = 0; x < nx; ++x) { float s = 0; int n = 0; for (int d = -R; d <= R; ++d) { int xx = x + d; if (xx >= 0 && xx < nx) { s += h[(size_t)z * nx + xx]; ++n; } } t[(size_t)z * nx + x] = s / n; }
            for (int z = 0; z < nz; ++z) for (int x = 0; x < nx; ++x) { float s = 0; int n = 0; for (int d = -R; d <= R; ++d) { int zz = z + d; if (zz >= 0 && zz < nz) { s += t[(size_t)zz * nx + x]; ++n; } } h[(size_t)z * nx + x] = s / n; }
        }
        L->hills.swap(h);
    }
    auto world = [&](glm::vec2 sq) { return L->origin + sq * cs; };
    for (const std::vector<glm::ivec2>& line : traceRivers(m)) {
        std::vector<vec2> l;
        for (glm::ivec2 c : line) l.push_back(world(vec2(c) + 0.5f));
        // a river runs on into the water its last square touches
        auto extend = [&](glm::ivec2 end, bool front) {
            const int dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
            for (int k = 0; k < 8; ++k) {
                const int t = m.at(end.x + dx[k], end.y + dy[k]);
                if (t != WT_SEA && t != WT_LAKE) continue;
                vec2 q = world(vec2(end) + 0.5f + vec2(dx[k], dy[k]) * (t == WT_SEA ? 1.6f : 0.9f));
                if (front) l.insert(l.begin(), q); else l.push_back(q);
                return true;
            }
            return false;
        };
        const bool endWet = extend(line.back(), false);
        const bool startWet = extend(line.front(), true);
        if (startWet && !endWet) std::reverse(l.begin(), l.end());          // it flows toward the water
        if (l.size() < 2) l.push_back(l[0] + vec2(cs * 0.5f, 0));
        for (vec2& q : l) q = glm::clamp(q, vec2(8.f), vec2(sizeX - 8.f, sizeZ - 8.f));
        L->rivers.push_back(chaikin2(chaikin2(l)));
    }
    for (const WorldSite& s : m.sites) {
        UserLand::Mark k; k.kind = s.kind; k.number = s.number; k.p = world(vec2(s.x, s.y)); k.name = s.name; k.map = s.map; k.towerKind = s.towerKind; k.floors = s.floors;
        L->sites.push_back(k);
    }
    std::stable_sort(L->sites.begin(), L->sites.end(), [](const UserLand::Mark& a, const UserLand::Mark& b) { return a.kind != b.kind ? a.kind < b.kind : a.number < b.number; });
    return L;
}

}  // namespace worldgen
