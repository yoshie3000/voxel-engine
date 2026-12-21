#include "world/Sketch.h"
#include "world/Materials.h"
#include <cstring>

namespace sketch {
namespace {
// Counts of materials for the eight octants of a box: those that show on top (nothing above them) and all.
// The octant takes the material that shows most on top (grass rather than the earth under it). Grass, flowers and
// leaves count four times there: seen at a slant, as far land always is, blades hide the earth between them.
const struct TopWeight { uint8_t v[256]; TopWeight() { for (int i = 0; i < 256; ++i) v[i] = (matSway((uint8_t)i) || matShape((uint8_t)i) >= 0) ? 4 : 1; } } gTop;
struct Tally {
    uint32_t top[8][256], all[8][256];
    uint8_t seen[8][256]; int nSeen[8];
    Tally() { memset(top, 0, sizeof(top)); memset(all, 0, sizeof(all)); memset(nSeen, 0, sizeof(nSeen)); }
    inline void add(int o, uint8_t m, uint32_t nAll, uint32_t nTop) {
        if (!all[o][m]) seen[o][nSeen[o]++] = m;
        all[o][m] += nAll; top[o][m] += nTop * gTop.v[m];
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
    // What shows on top in the cells of the third layer (the lower half of the upper octants), by the octant under
    // them: if those cells end up not drawn, a thin layer in them (paving, snow, short grass) still colours the land below.
    static thread_local Tally thin;
    uint32_t fill[64];
    uint16_t covX[64][16], covZ[64][16];     // seen from the side: rows by height, a bit for each voxel column along x / along z
    uint16_t covT[16][16];                   // the lowest layer of cells seen from above (water left out)
    memset(fill, 0, sizeof(fill)); memset(covX, 0, sizeof(covX)); memset(covZ, 0, sizeof(covZ)); memset(covT, 0, sizeof(covT));
    for (int b = 0; b < 512; ++b) {
        const int bx = b & 7, by = (b >> 3) & 7, bz = b >> 6;
        const int cell = (bx >> 1) + (by >> 1) * 4 + (bz >> 1) * 16, oct = (bx >> 2) + (by >> 2) * 2 + (bz >> 2) * 4;
        const int x0 = (bx & 1) * 8, y0 = (by & 1) * 8, z0 = (bz & 1) * 8;
        const bool third = (by >> 1) == 2, lowest = (by >> 1) == 0;
        const int under = oct - 2, tcell = (bx >> 1) + (bz >> 1) * 4;
        const uint8_t* d = s.data[b];
        const uint8_t* up = by < 7 ? s.data[b + 8] : nullptr;
        const bool upSolid = by < 7 && !up && s.uniform[b + 8] != 0;
        if (!d) {
            const uint8_t m = s.uniform[b];
            if (!m) continue;
            fill[cell] += 512;
            for (int y = 0; y < 8; ++y) { covX[cell][y0 + y] |= (uint16_t)(0xFFu << x0); covZ[cell][y0 + y] |= (uint16_t)(0xFFu << z0); }
            if (lowest && !matWater(m)) for (int z = 0; z < 8; ++z) covT[tcell][z0 + z] |= (uint16_t)(0xFFu << x0);
            uint32_t open = 0;
            if (up) { for (int z = 0; z < 8; ++z) for (int x = 0; x < 8; ++x) open += up[x + z * 64] == 0; }
            else if (!upSolid) open = 64;
            t.add(oct, m, 512, open);
            if (third && open) thin.add(under, m, 1, open);
            continue;
        }
        uint32_t n = 0;
        for (int i = 0; i < 512; ++i) {
            const uint8_t m = d[i];
            if (!m) continue;
            const int x = i & 7, y = (i >> 3) & 7, z = i >> 6;
            ++n;
            covX[cell][y0 + y] |= (uint16_t)(1u << (x0 + x)); covZ[cell][y0 + y] |= (uint16_t)(1u << (z0 + z));
            if (lowest && !matWater(m)) covT[tcell][z0 + z] |= (uint16_t)(1u << (x0 + x));
            const bool open = y < 7 ? d[i + 8] == 0 : (up ? up[x + z * 64] == 0 : !upSolid);
            t.add(oct, m, 1, open ? 1 : 0);
            if (third && open) thin.add(under, m, 1, 1);
        }
        fill[cell] += n;
    }
    // A 40 cm cell is drawn when it is a third full, or when it holds a little that hides what lies behind it
    // (a tree's crown, a paling, a thin wall): at least 3% full and half covered seen from a side. A skin of grass
    // or a hand of water in the bottom of a cell is neither, so ground and sea keep their level. One exception: a
    // layer of land in the lowest cells that covers most of them from above is drawn, because the cell under it
    // belongs to the coarse cell below, which may be one uniform block of another colour (paving on its bedding).
    uint64_t occ = 0;
    for (int c = 0; c < 64; ++c) {
        if (!fill[c]) continue;
        bool on = fill[c] * 10 >= 4096 * 3;
        if (!on && fill[c] * 100 >= 4096 * 3) {
            int cx = 0, cz = 0;
            for (int y = 0; y < 16; ++y) { cx += popcount16(covX[c][y]); cz += popcount16(covZ[c][y]); }
            on = (cx > cz ? cx : cz) >= 128;
        }
        if (!on && ((c >> 2) & 3) == 0) {
            int ct = 0;
            const int tc = (c & 3) + (c >> 4) * 4;
            for (int z = 0; z < 16; ++z) ct += popcount16(covT[tc][z]);
            on = ct >= 154;
        }
        if (on) occ |= 1ull << c;
    }
    // thin layers over the lower octants: counted there when most of the cells that hold them are not drawn
    for (int o = 0; o < 4; ++o) {
        const int ox = (o & 1) * 2, oz = (o >> 1) * 2;
        int drawn = 0;
        for (int z = 0; z < 2; ++z) for (int x = 0; x < 2; ++x) drawn += (int)((occ >> ((ox + x) + 2 * 4 + (oz + z) * 16)) & 1u);
        // (the lower octants are 0, 1, 4, 5: x + z * 4)
        const int lo = (o & 1) + (o >> 1) * 4;
        for (int i = 0; i < thin.nSeen[lo]; ++i) {
            const uint8_t m = thin.seen[lo][i];
            if (drawn < 2) t.add(lo, m, 0, thin.top[lo][m] / gTop.v[m]);
            thin.top[lo][m] = thin.all[lo][m] = 0;
        }
        thin.nSeen[lo] = 0;
    }
    out[0] = (uint32_t)occ; out[1] = (uint32_t)(occ >> 32);
    t.finish(out);
    return occ != 0;
}
}
