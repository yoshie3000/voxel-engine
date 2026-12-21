#pragma once
// Sketches: what land looks like from further away than its voxels can be kept in memory.
//
// A sketch is 16 bytes (one RGBA32UI texel on the GPU): a 4x4x4 occupancy mask and one material for each of
// its eight octants. It stands for a box at either of two scales:
//
//   a brick   (20 cm)   cells of 5 cm, the size a ray already stops at beyond 60 m. Held for the regions in a
//                       ring around the full-detail land (WorldStream's middle tier): grass, leaves, branches
//                       and wall tops keep their shape there instead of turning into 20 cm blocks or nothing.
//   a coarse cell (1.6 m)  cells of 40 cm. Held for the whole land at all times (sketch.bin): what lies beyond
//                       the far radius is drawn from these instead of 1.6 m blocks, and trees do not vanish.
//
// A grid entry that is not a brick or a page (SOLID_BIT or EMPTY_BIT set) names its sketch in bits 13 and up:
// a number from 1, counted from the first sketch of its page (bricks) or of its column of regions (coarse
// cells); 0 means none. Everything on the CPU reads such an entry as before: a uniform block or nothing.
// Only the ray tracer on the GPU looks at the sketch.
#include <cstdint>

namespace sketch {
constexpr int SHIFT = 13;
constexpr uint32_t BRICK_BITS = 0x3FFu;      // up to 512 bricks in a page
constexpr uint32_t CELL_BITS = 0x7FFFu;      // up to 32767 coarse cells with a page in a column of regions
inline uint32_t ofBrickEntry(uint32_t e) { return (e & 0xC0000000u) ? (e >> SHIFT) & BRICK_BITS : 0u; }
inline uint32_t ofCellEntry(uint32_t e) { return (e & 0xC0000000u) ? (e >> SHIFT) & CELL_BITS : 0u; }

// The sketch of a brick (512 voxels). False when it is empty.
bool ofBrick(const uint8_t* voxels, uint32_t out[4]);

// The sketch of a coarse cell, from its 512 bricks: data[i] points at the voxels of brick i (x + y*8 + z*64),
// or is null for a brick that is all of one material, uniform[i] (0: empty). False when no 40 cm cell holds
// enough to be drawn.
struct CellSource { const uint8_t* data[512]; uint8_t uniform[512]; };
bool ofCell(const CellSource& s, uint32_t out[4]);
}
