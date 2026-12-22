#include "world/GridMap.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <sstream>

#define STBI_NO_STDIO
#include "stb_image.h"

namespace worldgen {

const char* mapKindName(int kind) { static const char* n[] = { "dungeon", "cave", "tower", "castle", "mine" }; return kind >= 0 && kind < MK_COUNT ? n[kind] : "dungeon"; }
int mapKindOf(const std::string& word) {
    std::string w; for (char c : word) if (c != ' ' && c != '\t' && c != '\r') w += (char)std::tolower((unsigned char)c);
    if (w == "dungeon" || w == "dungeons" || w == "abbey") return MK_DUNGEON;
    if (w == "cave" || w == "caves" || w == "cavern" || w == "caverns") return MK_CAVE;
    if (w == "tower" || w == "towers") return MK_TOWER;
    if (w == "castle" || w == "castles") return MK_CASTLE;
    if (w == "mine" || w == "mines") return MK_MINE;
    return -1;
}

void GridMap::resize(int w, int h) {
    W = w; H = h;
    cell.assign((size_t)(W * H), GC_STONE); feat.assign((size_t)(W * H), GF_NONE);
    ev.assign((size_t)((W + 1) * H), GE_OPEN); eh.assign((size_t)(W * (H + 1)), GE_OPEN);
    corner.assign((size_t)((W + 1) * (H + 1)), 0);
}
uint8_t GridMap::edge(int x, int y, int dir) const {
    if (!in(x, y)) return GE_OPEN;
    switch (dir) {
    case 0: return ev[(size_t)(y * (W + 1) + x + 1)];
    case 1: return ev[(size_t)(y * (W + 1) + x)];
    case 2: return eh[(size_t)((y + 1) * W + x)];
    default: return eh[(size_t)(y * W + x)];
    }
}
void GridMap::setEdge(int x, int y, int dir, uint8_t v) {
    if (!in(x, y)) return;
    switch (dir) {
    case 0: ev[(size_t)(y * (W + 1) + x + 1)] = v; break;
    case 1: ev[(size_t)(y * (W + 1) + x)] = v; break;
    case 2: eh[(size_t)((y + 1) * W + x)] = v; break;
    default: eh[(size_t)(y * W + x)] = v; break;
    }
}
int GridMap::floors() const { int n = 0; for (uint8_t c : cell) n += c != GC_STONE; return n; }

// ---------------------------------------------------------------------------
// Pictures
// ---------------------------------------------------------------------------
namespace {

struct Ink {
    const uint8_t* g; int w, h;
    bool at(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h && g[(size_t)y * (size_t)w + (size_t)x] < 128; }
};
struct EdgeStat { float thin = 0, bold = 0, heavy = 0, faint = 0; };

struct Reader {
    Ink ink; int W, H; float sx, sy, s;
    int R, w3, w9, w12;
    std::vector<EdgeStat> EV, EH;
    std::vector<float> C;

    EdgeStat& ve(int x, int y) { return EV[(size_t)(y * (W + 1) + x)]; }      // west of square (x, y)
    EdgeStat& he(int x, int y) { return EH[(size_t)(y * W + x)]; }            // north of square (x, y)
    EdgeStat& e4(int x, int y, int dir) { return dir == 0 ? ve(x + 1, y) : dir == 1 ? ve(x, y) : dir == 2 ? he(x, y + 1) : he(x, y); }

    // How much of a grid line there is along one edge: the edge is cut into six stretches; a stretch holds a
    // thin line if some 3-pixel-wide strip along it is mostly ink, a bold one if a 9-pixel strip is. faint: the
    // darkest strip over the whole edge, which the dashes of a cave's grid still show in.
    EdgeStat edgeStat(bool vertical, int i, int j) const {
        const int N = 6;
        EdgeStat out;
        std::vector<float> tot;
        for (int k = 0; k < N; ++k) {
            const float a = (float)k / N, b = (float)(k + 1) / N;
            int c, t0, t1;
            if (vertical) { c = (int)std::lround(i * sx); t0 = (int)std::lround((j + a) * sy); t1 = (int)std::lround((j + b) * sy); }
            else { c = (int)std::lround(j * sy); t0 = (int)std::lround((i + a) * sx); t1 = (int)std::lround((i + b) * sx); }
            const int lim = vertical ? ink.w : ink.h;
            const int o0 = std::max(0, c - R), o1 = std::min(lim, c + R + 1);
            if (o1 - o0 < 4 || t1 <= t0) continue;
            std::vector<float> p((size_t)(o1 - o0), 0.f);
            for (int o = o0; o < o1; ++o) {
                int n = 0;
                for (int t = t0; t < t1; ++t) n += vertical ? ink.at(o, t) : ink.at(t, o);
                p[(size_t)(o - o0)] = (float)n / (float)(t1 - t0);
            }
            if (tot.empty()) tot = p; else if (tot.size() == p.size()) for (size_t q = 0; q < p.size(); ++q) tot[q] += p[q];
            auto best = [&](int win) { if ((int)p.size() < win) return 0.f; float sum = 0, m = 0; for (size_t q = 0; q < p.size(); ++q) { sum += p[q]; if ((int)q >= win) sum -= p[q - (size_t)win]; if ((int)q >= win - 1) m = std::max(m, sum); } return m / (float)win; };
            if (best(w3) >= 0.6f) out.thin += 1.f / N;
            if (best(w9) >= 0.8f) out.bold += 1.f / N;
            if (best(w12) >= 0.8f) out.heavy += 1.f / N;
        }
        if ((int)tot.size() >= w3) {
            float sum = 0, m = 0;
            for (size_t q = 0; q < tot.size(); ++q) { sum += tot[q]; if ((int)q >= w3) sum -= tot[q - (size_t)w3]; if ((int)q >= w3 - 1) m = std::max(m, sum); }
            out.faint = m / (float)(w3 * N);
        }
        return out;
    }
    void box(int x, int y, float a, float b, int& x0, int& y0, int& x1, int& y1) const {
        x0 = std::max(0, (int)std::lround((x + a) * sx)); x1 = std::min(ink.w, (int)std::lround((x + b) * sx));
        y0 = std::max(0, (int)std::lround((y + a) * sy)); y1 = std::min(ink.h, (int)std::lround((y + b) * sy));
    }
    float fill(int x0, int y0, int x1, int y1) const {
        x0 = std::max(0, x0); y0 = std::max(0, y0); x1 = std::min(ink.w, x1); y1 = std::min(ink.h, y1);
        if (x1 <= x0 || y1 <= y0) return 0;
        long n = 0;
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) n += ink.at(x, y);
        return (float)n / (float)((long)(x1 - x0) * (y1 - y0));
    }
    // separate blots of ink in the middle of a square: a few for a crack, a star or steps, many for hatching
    int blots(int x, int y) const {
        int x0, y0, x1, y1; box(x, y, 0.15f, 0.85f, x0, y0, x1, y1);
        const int w = x1 - x0, h = y1 - y0;
        if (w <= 0 || h <= 0) return 0;
        std::vector<uint8_t> seen((size_t)(w * h), 0);
        std::vector<int> st;
        int count = 0;
        const int least = std::max(3, (int)(s * s * 0.0004f));
        for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) {
            if (seen[(size_t)(j * w + i)] || !ink.at(x0 + i, y0 + j)) continue;
            int n = 0; st.assign(1, j * w + i); seen[(size_t)(j * w + i)] = 1;
            while (!st.empty()) {
                const int c = st.back(); st.pop_back(); ++n;
                const int ci = c % w, cj = c / w;
                for (int dj = -1; dj <= 1; ++dj) for (int di = -1; di <= 1; ++di) {
                    const int a = ci + di, b = cj + dj;
                    if (a < 0 || b < 0 || a >= w || b >= h || seen[(size_t)(b * w + a)] || !ink.at(x0 + a, y0 + b)) continue;
                    seen[(size_t)(b * w + a)] = 1; st.push_back(b * w + a);
                }
            }
            if (n >= least) ++count;
        }
        return count;
    }
    // the longest unbroken run of ink along the rows and columns of the middle of a square
    int longestRun(int x, int y) const {
        int x0, y0, x1, y1; box(x, y, 0.2f, 0.8f, x0, y0, x1, y1);
        int best = 0;
        for (int j = y0; j < y1; j += 2) { int n = 0; for (int i = x0; i < x1; ++i) { n = ink.at(i, j) ? n + 1 : 0; best = std::max(best, n); } }
        for (int i = x0; i < x1; i += 2) { int n = 0; for (int j = y0; j < y1; ++j) { n = ink.at(i, j) ? n + 1 : 0; best = std::max(best, n); } }
        return best;
    }
    // Steps: three or more separate strokes side by side, each shorter than the last. Returns the direction
    // the short end points to (0 east, 1 west, 2 south, 3 north), or -1.
    int steps(int x, int y) const {
        int x0, y0, x1, y1; box(x, y, 0.1f, 0.9f, x0, y0, x1, y1);
        const int w = x1 - x0, h = y1 - y0;
        if (w < 8 || h < 8) return -1;
        for (int axis = 0; axis < 2; ++axis) {            // 0: the strokes lie east-west, one below the other
            const int L = axis == 0 ? h : w, n = axis == 0 ? w : h;
            auto at = [&](int line, int along) { return axis == 0 ? ink.at(x0 + along, y0 + line) : ink.at(x0 + line, y0 + along); };
            std::vector<float> raw((size_t)L, 0.f);
            for (int l = 0; l < L; ++l) { int c = 0; for (int a = 0; a < n; ++a) c += at(l, a); raw[(size_t)l] = (float)c / (float)n; }
            std::vector<float> sorted = raw; std::sort(sorted.begin(), sorted.end());
            const float base = sorted[(size_t)(L / 5)];       // a wall or a grid line that crosses every stroke
            std::vector<float> f((size_t)L);
            int blank = 0;
            for (int l = 0; l < L; ++l) { f[(size_t)l] = raw[(size_t)l] - base; blank += f[(size_t)l] < 0.02f; }
            std::vector<float> runs;       // the fullest line of each stroke; -1 a band too thick for a stroke, -2 a row of dots
            for (int k = 0; k < L;) {
                if (f[(size_t)k] < 0.12f) { ++k; continue; }
                const int k0 = k; int peak = k;
                while (k < L && f[(size_t)k] >= 0.05f) { if (f[(size_t)k] > f[(size_t)peak]) peak = k; ++k; }
                const int thick = k - k0;
                if ((float)thick > 0.21f * s) { runs.push_back(-1.f); continue; }
                if ((float)thick < 0.04f * s) continue;
                int longest = 0, cur = 0, total = 0;
                for (int a = 0; a < n; ++a) { const bool v = at(peak, a); total += v; cur = v ? cur + 1 : 0; longest = std::max(longest, cur); }
                runs.push_back(total > 0 && (float)longest >= 0.6f * (float)total ? f[(size_t)peak] : -2.f);
            }
            if (!runs.empty() && runs.front() == -1.f) runs.erase(runs.begin());
            if (!runs.empty() && runs.back() == -1.f) runs.pop_back();
            if (std::count(runs.begin(), runs.end(), -1.f) > 0 || std::count(runs.begin(), runs.end(), -2.f) > 1) continue;
            std::vector<float> big;
            for (float r : runs) if (r >= 0.22f) big.push_back(r);
            if (big.size() < 3 || (float)blank < 0.15f * (float)L) continue;
            bool dec = true, inc = true;
            for (size_t q = 0; q + 1 < big.size(); ++q) { dec = dec && big[q] > big[q + 1]; inc = inc && big[q] < big[q + 1]; }
            if (dec && big.front() >= 1.6f * big.back()) return axis == 0 ? 2 : 0;       // the short stroke comes last
            if (inc && big.back() >= 1.6f * big.front()) return axis == 0 ? 3 : 1;
        }
        return -1;
    }
    // A circle drawn round (cx, cy): how much of the best ring is ink, with a white middle.
    float ring(float cx, float cy) const {
        const int off = std::max(1, (int)std::lround(0.034f * s)), rstep = std::max(1, (int)std::lround(0.017f * s));
        float best = 0;
        for (int dx = -3; dx <= 3; ++dx) for (int dy = -3; dy <= 3; ++dy) {
            const float px = cx + (float)(dx * off), py = cy + (float)(dy * off);
            for (int r = (int)(0.13f * s); r <= (int)(0.31f * s); r += rstep) {
                int hit = 0;
                for (int t = 0; t < 48; ++t) {
                    const float c = std::cos((float)t * 0.1309f), sn = std::sin((float)t * 0.1309f);
                    bool ok = false;
                    for (int q = -1; q <= 1 && !ok; ++q) { const float rr = (float)r + (float)q * 0.026f * s; ok = ink.at((int)(px + rr * c), (int)(py + rr * sn)); }
                    hit += ok;
                }
                const float v = (float)hit / 48.f;
                if (v <= best || v < 0.8f) continue;
                const int in = (int)((float)r * 0.45f);
                if (fill((int)px - in, (int)py - in, (int)px + in, (int)py + in) < 0.1f) best = v;
            }
        }
        return best;
    }
    // A door: a narrow rectangle astride the middle of an edge, clean floor on both sides of it.
    bool door(bool vertical, int i, int j) const {
        const float c = vertical ? (float)i * sx : (float)j * sy;
        const float t0 = vertical ? ((float)j + 0.25f) * sy : ((float)i + 0.25f) * sx, t1 = vertical ? ((float)j + 0.75f) * sy : ((float)i + 0.75f) * sx;
        for (int side = -1; side <= 1; side += 2) {
            float best = 0;
            for (float off = 0.10f; off < 0.24f; off += 0.01f) {
                const int o = (int)std::lround(c + (float)side * off * s);
                int n = 0, m = 0;
                for (int t = (int)t0; t < (int)t1; ++t, ++m) { bool v = false; for (int q = -1; q <= 1; ++q) v = v || (vertical ? ink.at(o + q, t) : ink.at(t, o + q)); n += v; }
                if (m > 0) best = std::max(best, (float)n / (float)m);
            }
            if (best < 0.8f) return false;
            const float a = c + (float)side * 0.28f * s, b = c + (float)side * 0.40f * s;
            const int u0 = (int)std::min(a, b), u1 = (int)std::max(a, b);
            const int v0 = (int)(vertical ? ((float)j + 0.3f) * sy : ((float)i + 0.3f) * sx), v1 = (int)(vertical ? ((float)j + 0.7f) * sy : ((float)i + 0.7f) * sx);
            if ((vertical ? fill(u0, v0, u1, v1) : fill(v0, u0, v1, u1)) > 0.10f) return false;
        }
        return true;
    }
};

}  // namespace

bool readGridPixels(const uint8_t* gray, int pw, int ph, int squaresW, int squaresH, GridMap& g, std::string& err) {
    if (squaresW < 3 || squaresH < 3 || squaresW > 200 || squaresH > 200) { err = "a map is 3 to 200 squares each way"; return false; }
    Reader rd; rd.ink = { gray, pw, ph }; rd.W = squaresW; rd.H = squaresH;
    rd.sx = (float)pw / (float)squaresW; rd.sy = (float)ph / (float)squaresH; rd.s = (rd.sx + rd.sy) * 0.5f;
    if (rd.s < 24.f) { err = "the picture is too small: a square needs at least 24 pixels"; return false; }
    if (std::fabs(rd.sx - rd.sy) > 0.08f * rd.s) { char b[160]; snprintf(b, sizeof(b), "%d by %d squares do not fit a picture of %d by %d pixels: its squares would not be square", squaresW, squaresH, pw, ph); err = b; return false; }
    rd.R = (int)std::lround(0.12f * rd.s); rd.w3 = std::max(2, (int)std::lround(0.0255f * rd.s)); rd.w9 = std::max(rd.w3 + 2, (int)std::lround(0.077f * rd.s)); rd.w12 = std::max(rd.w9 + 1, (int)std::lround(0.1f * rd.s));
    const int W = squaresW, H = squaresH;
    g.resize(W, H);
    rd.EV.resize((size_t)((W + 1) * H)); rd.EH.resize((size_t)(W * (H + 1))); rd.C.resize((size_t)(W * H));
    for (int y = 0; y < H; ++y) for (int x = 0; x <= W; ++x) rd.EV[(size_t)(y * (W + 1) + x)] = rd.edgeStat(true, x, y);
    for (int y = 0; y <= H; ++y) for (int x = 0; x < W; ++x) rd.EH[(size_t)(y * W + x)] = rd.edgeStat(false, x, y);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { int x0, y0, x1, y1; rd.box(x, y, 0.2f, 0.8f, x0, y0, x1, y1); rd.C[(size_t)(y * W + x)] = rd.fill(x0, y0, x1, y1); }
    auto Cc = [&](int x, int y) { return rd.C[(size_t)(y * W + x)]; };
    // kind: 0 stone, 1 a square with a full grid, 2 reached from one over clean paper, 3 a square with something drawn in it, 4 cave
    std::vector<uint8_t> kind((size_t)(W * H), 0);
    std::vector<int8_t> stair((size_t)(W * H), -1);
    auto K = [&](int x, int y) -> uint8_t& { return kind[(size_t)(y * W + x)]; };
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        int lined = 0, strong = 0, dash = 0, evid = 0;
        for (int d = 0; d < 4; ++d) { const EdgeStat& e = rd.e4(x, y, d); lined += e.thin >= 0.4f; strong += e.thin >= 0.6f; dash += e.faint >= 0.06f && e.thin < 0.34f; evid += e.faint >= 0.06f; }
        const float c = Cc(x, y);
        if (c < 0.04f && lined == 4) K(x, y) = 1;
        else if (strong == 4) {
            const int st = rd.steps(x, y);
            if (st >= 0) { K(x, y) = 3; stair[(size_t)(y * W + x)] = (int8_t)st; }
            else if (rd.blots(x, y) <= 4) K(x, y) = 3;
        }
        else if (c < 0.03f && dash >= 3 && evid == 4) K(x, y) = 4;
        else if (c >= 0.04f && strong >= 2) { const int st = rd.steps(x, y); if (st >= 0) { K(x, y) = 3; stair[(size_t)(y * W + x)] = (int8_t)st; } }
    }
    // clean squares next to floor, not beyond a bold line, that still show some grid
    {
        std::deque<int> q;
        for (int i = 0; i < W * H; ++i) if (kind[(size_t)i] && rd.C[(size_t)i] < 0.03f) q.push_back(i);
        while (!q.empty()) {
            const int c = q.front(); q.pop_front();
            const int x = c % W, y = c / W;
            for (int d = 0; d < 4; ++d) {
                const int a = x + gridDx(d), b = y + gridDy(d);
                if (a < 0 || b < 0 || a >= W || b >= H || K(a, b) || Cc(a, b) >= 0.03f || rd.e4(x, y, d).bold >= 0.34f) continue;
                int evid = 0; for (int e = 0; e < 4; ++e) evid += rd.e4(a, b, e).faint >= 0.06f;
                if (evid < 2) continue;
                K(a, b) = 2; q.push_back(b * W + a);
            }
        }
    }
    // squares with something drawn in them, closed in by floor
    for (int y = 1; y + 1 < H; ++y) for (int x = 1; x + 1 < W; ++x) {
        if (K(x, y)) continue;
        int n = 0; for (int d = 0; d < 4; ++d) n += K(x + gridDx(d), y + gridDy(d)) && rd.e4(x, y, d).bold < 0.5f;
        if (n >= 3 && rd.blots(x, y) <= 6) K(x, y) = 3;
        else if (n >= 2 && Cc(x, y) > 0.02f && rd.ring(((float)x + 0.5f) * rd.sx, ((float)y + 0.5f) * rd.sy) >= 0.85f) K(x, y) = 3;      // a pillar in a corner
    }
    // cave: floor with hardly a drawn line round it
    std::vector<uint8_t> cave((size_t)(W * H), 0);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) if (K(x, y)) { int open = 0; for (int d = 0; d < 4; ++d) open += rd.e4(x, y, d).thin < 0.34f; cave[(size_t)(y * W + x)] = open >= 3; }
    // the rim of a cave: squares its outline cuts through
    {
        std::vector<int> add;
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
            if (K(x, y)) continue;
            bool near = false;
            for (int d = 0; d < 4 && !near; ++d) { const int a = x + gridDx(d), b = y + gridDy(d); near = a >= 0 && b >= 0 && a < W && b < H && cave[(size_t)(b * W + a)] && rd.e4(x, y, d).faint >= 0.06f && rd.e4(x, y, d).bold < 0.34f; }
            if (near && rd.blots(x, y) <= 3 && Cc(x, y) < 0.12f) add.push_back(y * W + x);
        }
        for (int c : add) { kind[(size_t)c] = 4; cave[(size_t)c] = 1; }
    }
    // scraps of "cave" at the edge of the page, where a passage runs off the paper
    {
        std::vector<int> lab((size_t)(W * H), 0);
        for (int i = 0; i < W * H; ++i) {
            if (!cave[(size_t)i] || lab[(size_t)i]) continue;
            std::vector<int> comp{ i }; lab[(size_t)i] = 1; bool rim = false;
            for (size_t k = 0; k < comp.size(); ++k) {
                const int x = comp[k] % W, y = comp[k] / W;
                rim = rim || x == 0 || y == 0 || x == W - 1 || y == H - 1 || x == 1 || y == 1 || x == W - 2 || y == H - 2;
                for (int d = 0; d < 4; ++d) { const int a = x + gridDx(d), b = y + gridDy(d); if (a >= 0 && b >= 0 && a < W && b < H && cave[(size_t)(b * W + a)] && !lab[(size_t)(b * W + a)]) { lab[(size_t)(b * W + a)] = 1; comp.push_back(b * W + a); } }
            }
            if ((rim && comp.size() <= 6) || comp.size() <= 1) for (int c : comp) { if (rim || kind[(size_t)c] == 2 || kind[(size_t)c] == 4) kind[(size_t)c] = 0; cave[(size_t)c] = 0; }
        }
    }
    for (int i = 0; i < W * H; ++i) g.cell[(size_t)i] = !kind[(size_t)i] ? GC_STONE : cave[(size_t)i] ? GC_CAVE : GC_FLOOR;
    // what stands on the floor
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        if (!K(x, y)) continue;
        const size_t i = (size_t)(y * W + x);
        if (stair[i] < 0 && Cc(x, y) > 0.03f) stair[i] = (int8_t)rd.steps(x, y);
        if (stair[i] >= 0) { g.feat[i] = (uint8_t)(GF_DOWN_E + stair[i]); g.cell[i] = GC_FLOOR; continue; }
        if (Cc(x, y) > 0.02f && rd.ring(((float)x + 0.5f) * rd.sx, ((float)y + 0.5f) * rd.sy) >= 0.85f) { g.feat[i] = GF_PILLAR; continue; }
        if ((Cc(x, y) >= 0.2f && (float)rd.longestRun(x, y) >= 0.35f * rd.s) || (Cc(x, y) >= 0.13f && rd.blots(x, y) <= 4)) g.feat[i] = GF_MARK;
    }
    for (int i = 0; i < W * H; ++i) if (g.feat[(size_t)i]) g.cell[(size_t)i] = GC_FLOOR;
    for (int y = 1; y < H; ++y) for (int x = 1; x < W; ++x) {
        if (!K(x, y) || !K(x - 1, y) || !K(x, y - 1) || !K(x - 1, y - 1)) continue;
        if (g.feat[(size_t)(y * W + x)] || g.feat[(size_t)(y * W + x - 1)] || g.feat[(size_t)((y - 1) * W + x)] || g.feat[(size_t)((y - 1) * W + x - 1)]) continue;
        if (rd.ring((float)x * rd.sx, (float)y * rd.sy) >= 0.85f) g.corner[(size_t)(y * (W + 1) + x)] = 1;
    }
    // walls and doors between two floor squares
    for (int y = 0; y < H; ++y) for (int x = 1; x < W; ++x) if (K(x, y) && K(x - 1, y))
        g.ev[(size_t)(y * (W + 1) + x)] = rd.door(true, x, y) ? GE_DOOR : rd.ve(x, y).heavy >= 0.6f ? GE_WALL : GE_OPEN;
    for (int y = 1; y < H; ++y) for (int x = 0; x < W; ++x) if (K(x, y) && K(x, y - 1))
        g.eh[(size_t)(y * W + x)] = rd.door(false, x, y) ? GE_DOOR : rd.he(x, y).heavy >= 0.6f ? GE_WALL : GE_OPEN;
    // a stroke of a drawing that was taken for a wall: a wall starts from stone or from another wall
    for (bool again = true; again;) {
        again = false;
        auto anchored = [&](int cx, int cy, bool vertical, int ex, int ey) {      // the crossing (cx, cy), seen from the edge
            for (int dy = -1; dy <= 0; ++dy) for (int dx = -1; dx <= 0; ++dx) if (!g.floor(cx + dx, cy + dy)) return true;
            // the four edges that meet at the crossing, but for the edge itself
            if (g.ev[(size_t)((cy - 1) * (W + 1) + cx)] && !(vertical && ey == cy - 1)) return true;
            if (g.ev[(size_t)(cy * (W + 1) + cx)] && !(vertical && ey == cy)) return true;
            if (g.eh[(size_t)(cy * W + cx - 1)] && !(!vertical && ex == cx - 1)) return true;
            if (g.eh[(size_t)(cy * W + cx)] && !(!vertical && ex == cx)) return true;
            return false;
        };
        for (int y = 1; y + 1 < H; ++y) for (int x = 1; x < W; ++x) if (g.ev[(size_t)(y * (W + 1) + x)] == GE_WALL && !anchored(x, y, true, x, y) && !anchored(x, y + 1, true, x, y)) { g.ev[(size_t)(y * (W + 1) + x)] = GE_OPEN; again = true; }
        for (int y = 1; y < H; ++y) for (int x = 1; x + 1 < W; ++x) if (g.eh[(size_t)(y * W + x)] == GE_WALL && !anchored(x, y, false, x, y) && !anchored(x + 1, y, false, x, y)) { g.eh[(size_t)(y * W + x)] = GE_OPEN; again = true; }
    }
    if (g.floors() < 4) { err = "no floor was found in the picture: floors are squares with a drawn grid, black on white"; return false; }
    return true;
}

bool readGridImage(const std::string& file, GridMap& out, std::string& err) {
    // the name: "The Lost Citadel 68 wide x 44 high.jpg" -> The Lost Citadel, 68 by 44
    std::string stem = file;
    { size_t p = stem.find_last_of("/\\"); if (p != std::string::npos) stem = stem.substr(p + 1); p = stem.find_last_of('.'); if (p != std::string::npos) stem = stem.substr(0, p); }
    int nums[2] = { 0, 0 }, found = 0; size_t firstDigit = std::string::npos;
    for (size_t i = 0; i < stem.size() && found < 2;) {
        if (stem[i] < '0' || stem[i] > '9') { ++i; continue; }
        if (firstDigit == std::string::npos) firstDigit = i;
        int v = 0; while (i < stem.size() && stem[i] >= '0' && stem[i] <= '9') v = v * 10 + (stem[i++] - '0');
        nums[found++] = v;
    }
    if (found < 2) { err = "the file's name must give the squares across and down, as in \"My Map 68x44.png\""; return false; }
    std::string name = stem.substr(0, firstDigit);
    for (char& c : name) if (c == '_') c = ' ';
    while (!name.empty() && (name.back() == ' ' || name.back() == '-')) name.pop_back();
    int w = 0, h = 0, comp = 0;
    std::vector<unsigned char> bytes;
    if (FILE* f = fopen(file.c_str(), "rb")) { unsigned char buf[65536]; size_t n; while ((n = fread(buf, 1, sizeof(buf), f)) > 0) bytes.insert(bytes.end(), buf, buf + n); fclose(f); }
    unsigned char* px = bytes.empty() ? nullptr : stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, &comp, 1);
    if (!px) { err = "the picture cannot be read (a .png or .jpg is wanted)"; return false; }
    const bool ok = readGridPixels(px, w, h, nums[0], nums[1], out, err);
    stbi_image_free(px);
    out.name = name;
    return ok;
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------
bool isGridText(const std::string& text) {
    std::istringstream in(text); std::string line;
    for (int i = 0; i < 40 && std::getline(in, line); ++i) if (line.compare(0, 8, "squares:") == 0) return true;
    return false;
}
std::string writeGridText(const GridMap& g) {
    std::string o;
    o += "; A map on squared paper. One character for every square, with the edges and crossings between them:\n";
    o += ";   squares   # stone   . floor   ~ cave floor   o pillar   * marked spot   L lava   W water   E the way in\n";
    o += ";             > < v ^  steps leading DOWN toward that side   X the stair down to the next level (mega dungeons)\n";
    o += ";   edges     | or - wall   D door   blank: open\n";
    o += ";   crossings o pillar\n";
    char b[128];
    if (!g.name.empty()) o += "name: " + g.name + "\n";
    snprintf(b, sizeof(b), "squares: %d %d\nfeet: %g\n", g.W, g.H, g.feet); o += b;
    if (g.kind != MK_DUNGEON) { o += "area: "; o += mapKindName(g.kind); o += "\n"; }
    if (g.dungeon > 0) { snprintf(b, sizeof(b), "number: %d\n", g.dungeon); o += b; }
    o += "map\n";
    for (int r = 0; r <= 2 * g.H; ++r) {
        std::string line((size_t)(2 * g.W + 1), ' ');
        const int y = r / 2;
        for (int c = 0; c <= 2 * g.W; ++c) {
            const int x = c / 2; char ch = ' ';
            if ((r & 1) && (c & 1)) {
                const uint8_t f = g.featAt(x, y);
                static const char fc[] = { 0, 'o', '>', '<', 'v', '^', '*', 'L', 'W' };
                ch = g.at(x, y) == GC_STONE ? '#' : (x == g.entX && y == g.entY) ? 'E' : (x == g.exitX && y == g.exitY) ? 'X' : f ? fc[f] : g.at(x, y) == GC_CAVE ? '~' : '.';
            } else if ((r & 1) && !(c & 1)) { const uint8_t e = g.ev[(size_t)(y * (g.W + 1) + x)]; ch = e == GE_WALL ? '|' : e == GE_DOOR ? 'D' : e == GE_SECRET ? 'S' : ' '; }
            else if (!(r & 1) && (c & 1)) { const uint8_t e = g.eh[(size_t)(y * g.W + x)]; ch = e == GE_WALL ? '-' : e == GE_DOOR ? 'D' : e == GE_SECRET ? 'S' : ' '; }
            else ch = g.corner[(size_t)(y * (g.W + 1) + x)] ? 'o' : ' ';
            line[(size_t)c] = ch;
        }
        while (!line.empty() && line.back() == ' ') line.pop_back();
        o += line; o += '\n';
    }
    return o;
}
bool parseGridText(const std::string& text, GridMap& g, std::string& err) {
    std::istringstream in(text); std::string line;
    int W = 0, H = 0; bool drawing = false;
    g = GridMap();
    auto trim = [](std::string s) { while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\t')) s.pop_back(); size_t a = 0; while (a < s.size() && (s[a] == ' ' || s[a] == '\t')) ++a; return s.substr(a); };
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trim(line);
        if (t.empty() || t[0] == ';') continue;
        if (t == "map") { drawing = true; break; }
        const size_t c = t.find(':');
        if (c == std::string::npos) { err = "a line of the head is not understood: " + t; return false; }
        const std::string key = t.substr(0, c), val = trim(t.substr(c + 1));
        if (key == "name") g.name = val;
        else if (key == "squares") { if (sscanf(val.c_str(), "%d %d", &W, &H) != 2) { err = "squares: wants two numbers, across and down"; return false; } }
        else if (key == "feet") g.feet = (float)atof(val.c_str());
        else if (key == "dungeon") { g.dungeon = atoi(val.c_str()); g.kind = MK_DUNGEON; }
        else if (key == "number") g.dungeon = atoi(val.c_str());
        else if (key == "area") { const int k = mapKindOf(val); if (k < 0) { err = "area: is one of dungeon, cave, tower, castle, mine"; return false; } g.kind = k; }
        else if (key == "entrance") { if (sscanf(val.c_str(), "%d %d", &g.entX, &g.entY) != 2) { err = "entrance: wants two numbers, the square across and down (from 0)"; return false; } }
        else { err = "the head has a line this game does not know: " + key; return false; }
    }
    if (W < 3 || H < 3 || W > 200 || H > 200) { err = "squares: a map is 3 to 200 squares each way"; return false; }
    if (!drawing) { err = "the drawing is missing: a line \"map\" and the rows after it"; return false; }
    if (g.feet < 3.f || g.feet > 10.f) { err = "feet: a square is 3 to 10 feet"; return false; }
    const std::string name = g.name; const float feet = g.feet; const int dungeon = g.dungeon, kind = g.kind, ex = g.entX, ey = g.entY;
    g.resize(W, H); g.name = name; g.feet = feet; g.dungeon = dungeon; g.kind = kind; g.entX = ex; g.entY = ey;
    for (int r = 0; r <= 2 * H; ++r) {
        if (!std::getline(in, line)) line.clear();
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const int y = r / 2;
        for (int c = 0; c <= 2 * W; ++c) {
            const char ch = c < (int)line.size() ? line[(size_t)c] : ' ';
            const int x = c / 2;
            if ((r & 1) && (c & 1)) {
                const size_t i = (size_t)(y * W + x);
                switch (ch) {
                case '#': case ' ': break;
                case '.': g.cell[i] = GC_FLOOR; break;
                case '~': g.cell[i] = GC_CAVE; break;
                case 'o': g.cell[i] = GC_FLOOR; g.feat[i] = GF_PILLAR; break;
                case '*': g.cell[i] = GC_FLOOR; g.feat[i] = GF_MARK; break;
                case 'L': g.cell[i] = GC_FLOOR; g.feat[i] = GF_LAVA; break;
                case 'W': g.cell[i] = GC_CAVE; g.feat[i] = GF_WATER; break;
                case '>': g.cell[i] = GC_FLOOR; g.feat[i] = GF_DOWN_E; break;
                case '<': g.cell[i] = GC_FLOOR; g.feat[i] = GF_DOWN_W; break;
                case 'v': g.cell[i] = GC_FLOOR; g.feat[i] = GF_DOWN_S; break;
                case '^': g.cell[i] = GC_FLOOR; g.feat[i] = GF_DOWN_N; break;
                case 'E': g.cell[i] = GC_FLOOR; g.entX = x; g.entY = y; break;
                case 'X': g.cell[i] = GC_FLOOR; g.exitX = x; g.exitY = y; break;
                default: { char b[96]; snprintf(b, sizeof(b), "row %d, square %d: '%c' is not a kind of square", y, x, ch); err = b; return false; }
                }
            } else if ((r & 1) && !(c & 1)) g.ev[(size_t)(y * (W + 1) + x)] = ch == '|' ? GE_WALL : ch == 'D' ? GE_DOOR : ch == 'S' ? GE_SECRET : GE_OPEN;
            else if (!(r & 1) && (c & 1)) g.eh[(size_t)(y * W + x)] = ch == '-' ? GE_WALL : ch == 'D' ? GE_DOOR : ch == 'S' ? GE_SECRET : GE_OPEN;
            else g.corner[(size_t)(y * (W + 1) + x)] = ch == 'o';
        }
    }
    if (g.floors() < 4) { err = "the drawing has no floor"; return false; }
    if (g.entX >= 0 && !g.floor(g.entX, g.entY)) { err = "the way in is not on a floor square"; return false; }
    return true;
}

// ---------------------------------------------------------------------------
// Heights, rooms, ways
// ---------------------------------------------------------------------------
namespace {
// the height at the side `dir` of a square of height h: kBlocked at the flank of a flight of steps
const int kBlocked = -100000;
int sideHeight(const GridMap& g, int x, int y, int h, int dir) {
    const int sd = gridStairDir(g.featAt(x, y));
    if (sd < 0) return h;
    if (dir == sd) return h - 1;
    if (dir == (sd ^ 1)) return h;
    return kBlocked;
}
}  // namespace

bool planGrid(const GridMap& g, GridPlan& P, std::string& err, const std::vector<GridRoom>* keyed, int autoRooms) {
    const int W = g.W, H = g.H;
    P = GridPlan();
    auto open = [&](int x, int y, int d) { const int a = x + gridDx(d), b = y + gridDy(d); return g.floor(x, y) && g.floor(a, b) && g.edge(x, y, d) != GE_WALL; };
    // the way in
    if (g.entX >= 0) { P.entX = g.entX; P.entY = g.entY; }
    else {
        int best = -1; float bestScore = 1e9f;
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
            if (!g.floor(x, y)) continue;
            int n = 0, dir = 0; for (int d = 0; d < 4; ++d) if (open(x, y, d)) { ++n; dir = d; }
            if (n != 1) continue;
            const int rim = std::min(std::min(x, y), std::min(W - 1 - x, H - 1 - y));
            float score = (float)rim * 2.f + (float)y * 0.01f + (float)x * 0.0001f;
            // steps a little way in: a stair from above is the likeliest way into a dungeon
            int cx = x, cy = y; bool steps = gridStairDir(g.featAt(x, y)) >= 0;
            for (int k = 0; k < 4 && !steps && open(cx, cy, dir); ++k) { cx += gridDx(dir); cy += gridDy(dir); steps = gridStairDir(g.featAt(cx, cy)) >= 0; }
            if (steps) score -= 12.f;
            if (score < bestScore) { bestScore = score; best = y * W + x; }
        }
        if (best < 0) {         // no dead end: the floor nearest the edge of the page
            for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                if (!g.floor(x, y) || g.featAt(x, y)) continue;
                const float score = (float)std::min(std::min(x, y), std::min(W - 1 - x, H - 1 - y)) + (float)y * 0.01f + (float)x * 0.0001f;
                if (score < bestScore) { bestScore = score; best = y * W + x; }
            }
        }
        if (best < 0) { err = "the map has no floor to enter by"; return false; }
        P.entX = best % W; P.entY = best / W;
    }
    { int n = 0; P.entDir = 2; for (int d = 0; d < 4; ++d) if (open(P.entX, P.entY, d)) { if (!n) P.entDir = d; ++n; }
      if (!n) { err = "the way in leads nowhere"; return false; } }
    // heights: every flight of steps is one step of height
    P.h.assign((size_t)(W * H), GridPlan::kNoH);
    std::vector<int> parent((size_t)(W * H), -1), dist((size_t)(W * H), -1);
    std::deque<int> q;
    const int e0 = P.entY * W + P.entX;
    P.h[(size_t)e0] = 0; dist[(size_t)e0] = 0; q.push_back(e0);
    // Ways go round pillars and lava: such a square is reached, but nothing is reached through it until every
    // square that can be reached without it has been.
    std::deque<int> later;
    auto inTheWay = [&](int n) { const uint8_t f = g.feat[(size_t)n]; return f == GF_PILLAR || f == GF_LAVA || f == GF_WATER; };
    while (!q.empty() || !later.empty()) {
        if (q.empty()) { q.push_back(later.front()); later.pop_front(); }
        const int c = q.front(); q.pop_front();
        const int x = c % W, y = c / W, h = P.h[(size_t)c];
        ++P.reached; P.hMin = std::min(P.hMin, h - (gridStairDir(g.featAt(x, y)) >= 0 ? 1 : 0)); P.hMax = std::max(P.hMax, h);
        for (int d = 0; d < 4; ++d) {
            if (!open(x, y, d)) continue;
            const int a = x + gridDx(d), b = y + gridDy(d), n = b * W + a;
            if (P.h[(size_t)n] != GridPlan::kNoH) continue;
            const int lvl = sideHeight(g, x, y, h, d);
            if (lvl == kBlocked) continue;
            const int sd = gridStairDir(g.featAt(a, b));
            int nh;
            if (sd < 0) nh = lvl; else if (d == sd) nh = lvl; else if (d == (sd ^ 1)) nh = lvl + 1; else continue;
            P.h[(size_t)n] = (int16_t)nh; parent[(size_t)n] = c; dist[(size_t)n] = dist[(size_t)c] + 1; (inTheWay(n) ? later : q).push_back(n);
        }
    }
    // where two floors of different height meet without steps: a wall
    auto reachedAt = [&](int x, int y) { return g.in(x, y) && P.h[(size_t)(y * W + x)] != GridPlan::kNoH; };
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) for (int d = 0; d < 4; d += 2) {
        const int a = x + gridDx(d), b = y + gridDy(d);
        if (!reachedAt(x, y) || !reachedAt(a, b) || !open(x, y, d)) continue;
        const int h0 = sideHeight(g, x, y, P.h[(size_t)(y * W + x)], d), h1 = sideHeight(g, a, b, P.h[(size_t)(b * W + a)], d ^ 1);
        if (h0 == kBlocked || h1 == kBlocked || h0 != h1) P.seams.push_back({ x, y, d });
    }
    std::vector<uint8_t> seamAt((size_t)(W * H), 0);          // bit 1: the edge east of the square is a seam, bit 2: the edge south
    for (const glm::ivec3& s : P.seams) seamAt[(size_t)(s.y * W + s.x)] |= s.z == 0 ? 1 : 2;
    auto seam = [&](int x, int y, int d) {
        int a = x, b = y, dd = d;
        if (d == 1 || d == 3) { a = x + gridDx(d); b = y + gridDy(d); dd = d ^ 1; }
        return g.in(a, b) && (seamAt[(size_t)(b * W + a)] & (dd == 0 ? 1 : 2)) != 0;
    };
    // the stair down to the next level: it leaves the exit square through stone, by preference straight on from the way to it
    if (g.exitX >= 0) {
        if (!reachedAt(g.exitX, g.exitY)) { err = "the stair down to the next level cannot be reached from the way in"; return false; }
        if (gridStairDir(g.featAt(g.exitX, g.exitY)) >= 0) { err = "the stair down to the next level stands on a flight of steps: put it on level floor"; return false; }
        int best = -1, bestScore = -1;
        for (int d = 0; d < 4; ++d) {
            if (g.floor(g.exitX + gridDx(d), g.exitY + gridDy(d))) continue;
            const int score = 1 + (open(g.exitX, g.exitY, d ^ 1) ? 2 : 0);
            if (score > bestScore) { bestScore = score; best = d; }
        }
        if (best < 0) { err = "the stair down to the next level needs solid stone on one side of its square: put it at the end of a passage"; return false; }
        P.exitDir = best;
    }
    // rooms: the largest clear rectangles of level floor
    std::vector<uint8_t> used((size_t)(W * H), 0);
    auto okCell = [&](int x, int y) { return reachedAt(x, y) && !used[(size_t)(y * W + x)] && gridStairDir(g.featAt(x, y)) < 0; };
    // a square of a room to walk to: its middle, or the nearest square to it that can be stood on (-1: none)
    auto mid = [&](const GridRoom& r) {
        const int bx = (r.x0 + r.x1 - 1) / 2, by = (r.y0 + r.y1 - 1) / 2;
        int best = -1, bestD = 1 << 30;
        for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) {
            if (!reachedAt(x, y) || gridStairDir(g.featAt(x, y)) >= 0 || g.featAt(x, y) == GF_PILLAR || g.featAt(x, y) == GF_LAVA || g.featAt(x, y) == GF_WATER) continue;
            const int d = (std::abs(x - bx) + std::abs(y - by)) * 4 + (g.featAt(x, y) ? 1 : 0);
            if (d < bestD) { bestD = d; best = y * W + x; }
        }
        return best;
    };
    if (keyed) for (const GridRoom& kr : *keyed) {
        GridRoom r = kr;
        r.x0 = std::max(r.x0, 0); r.y0 = std::max(r.y0, 0); r.x1 = std::min(r.x1, W); r.y1 = std::min(r.y1, H);
        const int m = r.x0 < r.x1 && r.y0 < r.y1 ? mid(r) : -1;
        if (m < 0) { char b[120]; snprintf(b, sizeof(b), "encounter area %d has no floor that can be reached from the way in", kr.key); err = b; return false; }
        r.h = P.h[(size_t)m]; r.mark = false;
        for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) { used[(size_t)(y * W + x)] = 1; r.mark = r.mark || g.featAt(x, y) == GF_MARK; }
        P.rooms.push_back(r);
    }
    for (int round = 0; round < autoRooms; ++round) {
        GridRoom best{ 0, 0, 0, 0, 0, false }; int bestArea = 0;
        for (int y0 = 0; y0 < H; ++y0) for (int x0 = 0; x0 < W; ++x0) {
            if (!okCell(x0, y0)) continue;
            const int h = P.h[(size_t)(y0 * W + x0)];
            int maxW = W - x0;
            for (int y1 = y0; y1 < H && maxW >= 3; ++y1) {
                int w = 0;
                while (w < maxW) {
                    const int x = x0 + w;
                    if (!okCell(x, y1) || P.h[(size_t)(y1 * W + x)] != h) break;
                    if (w > 0 && (g.edge(x, y1, 1) != GE_OPEN || seam(x, y1, 1))) break;
                    if (y1 > y0 && (g.edge(x, y1, 3) != GE_OPEN || seam(x, y1, 3))) break;
                    ++w;
                }
                maxW = w;
                const int hh = y1 - y0 + 1;
                if (maxW >= 3 && hh >= 3 && maxW * hh > bestArea) { bestArea = maxW * hh; best = { x0, y0, x0 + maxW, y1 + 1, h, false }; }
            }
        }
        if (bestArea < 9) break;
        for (int y = best.y0; y < best.y1; ++y) for (int x = best.x0; x < best.x1; ++x) { used[(size_t)(y * W + x)] = 1; best.mark = best.mark || g.featAt(x, y) == GF_MARK; }
        P.rooms.push_back(best);
    }
    if (P.rooms.empty() && !keyed) { err = "the map has no room of at least 3 by 3 squares that can be reached from the way in"; return false; }
    // nearest first, and the way to each
    std::sort(P.rooms.begin(), P.rooms.end(), [&](const GridRoom& a, const GridRoom& b) { return dist[(size_t)mid(a)] < dist[(size_t)mid(b)]; });
    if (g.exitX >= 0) { for (int c = g.exitY * W + g.exitX; c >= 0; c = parent[(size_t)c]) P.exitWay.push_back({ c % W, c / W }); std::reverse(P.exitWay.begin(), P.exitWay.end()); }
    for (const GridRoom& r : P.rooms) {
        std::vector<glm::ivec2> way;
        for (int c = mid(r); c >= 0; c = parent[(size_t)c]) way.push_back({ c % W, c / W });
        std::reverse(way.begin(), way.end());
        P.ways.push_back(way);
    }
    return true;
}

}  // namespace worldgen
