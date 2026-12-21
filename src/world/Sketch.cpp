#include "world/Sketch.h"
#include <cstring>

namespace sketch {
namespace {
// Counts of materials for the eight octants of a box: those that show on top (nothing above them) and all.
// The octant takes the material that shows most on top (grass rather than the earth under it).
struct Tally {
    uint32_t top[8][256], all[8][256];
    uint8_t seen[8][256]; int nSeen[8];
    Tally() { memset(top, 0, sizeof(top)); memset(all, 0, sizeof(all)); memset(nSeen, 0, sizeof(nSeen)); }
    inline void add(int o, uint8_t m, uint32_t nAll, uint32_t nTop) {
        if (!all[o][m]) seen[o][nSeen[o]++] = m;
        all[o][m] += nAll; top[o][m] += nTop;
    }
    // writes the eight materials into out[2], out[3] and forgets the counts
    void finish(uint32_t out[4]) {
        out[2] = out[3] = 0;
        for (int o = 0; o < 8; ++o) {
            uint8_t best = 0, bestAll = 0;
            uint32_t bt = 0, ba = 0;
            for (int i = 0; i < nSeen[o]; ++i) {
                uint8_t m = seen[o][i];
                if (top[o][m] > bt) { bt = top[o][m]; best = m; }
                if (all[o][m] > ba) { ba = all[o][m]; bestAll = m; }
                top[o][m] = all[o][m] = 0;
            }
            nSeen[o] = 0;
            out[2 + (o >> 2)] |= (uint32_t)(bt ? best : bestAll) << ((o & 3) * 8);
        }
    }
};
inline int popcount16(uint32_t v) { return __builtin_popcount(v & 0xFFFFu); }
}

bool ofBrick(const uint8_t* p, uint32_t out[4]) {
    static thread_local Tally t;
    uint64_t occ = 0;
    for (int i = 0; i < 512; ++i) {
        const uint8_t m = p[i];
        if (!m) continue;
        const int x = i & 7, y = (i >> 3) & 7, z = i >> 6;
        occ |= 1ull << ((x >> 1) + (y >> 1) * 4 + (z >> 1) * 16);
        t.add((x >> 2) + (y >> 2) * 2 + (z >> 2) * 4, m, 1, (y == 7 || !p[i + 8]) ? 1 : 0);
    }
    out[0] = (uint32_t)occ; out[1] = (uint32_t)(occ >> 32);
    t.finish(out);
    return occ != 0;
}

bool ofCell(const CellSource& s, uint32_t out[4]) {
    static thread_local Tally t;
    uint32_t fill[64];
    uint16_t covX[64][16], covZ[64][16];     // seen from the side: rows by height, a bit for each voxel column along x / along z
    memset(fill, 0, sizeof(fill)); memset(covX, 0, sizeof(covX)); memset(covZ, 0, sizeof(covZ));
    for (int b = 0; b < 512; ++b) {
        const int bx = b & 7, by = (b >> 3) & 7, bz = b >> 6;
        const int cell = (bx >> 1) + (by >> 1) * 4 + (bz >> 1) * 16, oct = (bx >> 2) + (by >> 2) * 2 + (bz >> 2) * 4;
        const int x0 = (bx & 1) * 8, y0 = (by & 1) * 8, z0 = (bz & 1) * 8;
        const uint8_t* d = s.data[b];
        const uint8_t* up = by < 7 ? s.data[b + 8] : nullptr;
        const bool upSolid = by < 7 && !up && s.uniform[b + 8] != 0;
        if (!d) {
            const uint8_t m = s.uniform[b];
            if (!m) continue;
            fill[cell] += 512;
            for (int y = 0; y < 8; ++y) { covX[cell][y0 + y] |= (uint16_t)(0xFFu << x0); covZ[cell][y0 + y] |= (uint16_t)(0xFFu << z0); }
            uint32_t open = 0;
            if (up) { for (int z = 0; z < 8; ++z) for (int x = 0; x < 8; ++x) open += up[x + z * 64] == 0; }
            else if (!upSolid) open = 64;
            t.add(oct, m, 512, open);
            continue;
        }
        uint32_t n = 0;
        for (int i = 0; i < 512; ++i) {
            const uint8_t m = d[i];
            if (!m) continue;
            const int x = i & 7, y = (i >> 3) & 7, z = i >> 6;
            ++n;
            covX[cell][y0 + y] |= (uint16_t)(1u << (x0 + x)); covZ[cell][y0 + y] |= (uint16_t)(1u << (z0 + z));
            const bool open = y < 7 ? d[i + 8] == 0 : (up ? up[x + z * 64] == 0 : !upSolid);
            t.add(oct, m, 1, open ? 1 : 0);
        }
        fill[cell] += n;
    }
    // A 40 cm cell is drawn when it is a third full, or when it holds a little that hides what lies behind it
    // (a tree's crown, a paling, a thin wall): at least 3% full and half covered seen from a side. A skin of grass
    // or a hand of water in the bottom of a cell is neither, so ground and sea keep their level.
    uint64_t occ = 0;
    for (int c = 0; c < 64; ++c) {
        if (!fill[c]) continue;
        bool on = fill[c] * 10 >= 4096 * 3;
        if (!on && fill[c] * 100 >= 4096 * 3) {
            int cx = 0, cz = 0;
            for (int y = 0; y < 16; ++y) { cx += popcount16(covX[c][y]); cz += popcount16(covZ[c][y]); }
            on = (cx > cz ? cx : cz) >= 128;
        }
        if (on) occ |= 1ull << c;
    }
    out[0] = (uint32_t)occ; out[1] = (uint32_t)(occ >> 32);
    t.finish(out);
    return occ != 0;
}
}
