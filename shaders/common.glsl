// Shared by the world tracer and the entity shader: world data access,
// hierarchical DDA ray traversal, material lookup and lighting.
#ifndef NO_WORLD
uniform usamplerBuffer uCoarse;
uniform usamplerBuffer uPages;
uniform usamplerBuffer uBricks0;
uniform usamplerBuffer uBricks1;
uniform usamplerBuffer uBricks2;
uniform usamplerBuffer uBricks3;
uniform usamplerBuffer uMasks;    // one RGBA texel per brick: rg = 4x4x4 mask of 2-voxel cells, ba = the cells foliage may be blown into (0: no foliage)
uniform uint uFineStart;          // bricks [uFineStart, uFineStart + uFineCount) have a fine brick, in that order
uniform uint uFineCount;
uniform usamplerBuffer uFine;     // fine bricks: 16x16x16 occupancy bits of half-size voxels, 32 texels each
// Sketches of far land (src/world/Sketch.h): a texel is a 4x4x4 mask (rg) and the materials of its eight octants (ba).
// They live in uMasks, behind the bricks' masks (no sampler of their own: the tracer is at the limit of sixteen), and
// begin with a table: the first sketch of every column of regions, then of every page.
uniform ivec4 uSk;                // texel of the table of columns, of the table of pages, of the first sketch; columns of regions along x
uniform int uSkOn;                // what is drawn from sketches: 1 coarse cells, 2 bricks
#endif
uniform int uBrickShift;         // brick index >> shift selects the buffer
uniform sampler3D uLight;
uniform sampler3D uBounce;       // rgb = sqrt(colour of the sky-lit land near the cell), see Lighting.h
uniform float uBounceGain;       // 0: the even tint of before
uniform sampler2D uMaterials;
uniform ivec3 uCoarseDim;
uniform vec3 uWorldDim;          // voxels
uniform float uMood;           // 1 = the gothic look: water loses its teal
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uSkyColor;
uniform vec3 uHorizonColor;
uniform int uNumLights;
uniform vec4 uLightPos[8];       // xyz voxels, w radius (voxels)
uniform int uShadowLights;       // the first so many of them cast shadows (a ray each): the torch or lantern in the hand, a campfire
uniform vec4 uLightCol[8];       // rgb, w = 1 / (the square of the distance, in voxels, at which it has thinned to half)
uniform int uNumOccluders;
uniform vec4 uOccluders[16];     // xyz voxels, w radius
uniform vec3 uOccluderTops[16];
uniform vec4 uOccluderMid[16];   // the capsule's middle, and (w) the square of the distance from it within which it darkens the land beside it  // the other end of the capsule (the same point: a sphere)
uniform int uNumSunOccluders;    // the first so many are asked about the sun; the rest stand in the figures' shadow map
// The figures' own shadow map: every figure near the hero, as the sun sees it (Renderer::drawFigureMap).
uniform sampler2DShadow uFigMap;
uniform mat4 uFigMat;            // voxels to the map's uv and depth
uniform float uFigOn;            // 0: no map this frame. Else: the size of one of its texels (uv)
uniform float uFigContact;
uniform float uUnder;        // 1: faces turned down are lit by the ground under them instead of the sky       // 1: figures shut out part of the sky from the land beside them
uniform int uFlags;              // 1 shadows, 2 voxel AO, 4 sun shadow map, 8 trace rays at shadow edges, 16 AO with corners, 32 soft sun shadow edges
uniform float uFarCells;         // distance in voxels beyond which primary rays stop at 2-voxel cells
uniform int uVariant;            // experimental cost switches, see --variant
uniform vec3 uCamPos;            // voxels
uniform float uTime;
uniform float uSeaY;            // voxels; rays that leave the grid downward meet the open sea at this height (0 = none)
bool gOpenSea = false;
uniform sampler2D uSunMap;       // first-hit distance along each sun ray, see SunShadow.h
uniform vec3 uSunMapU;
uniform vec3 uSunMapV;
uniform vec4 uSunMapParams;      // origin u, origin v, top plane, texels per voxel
uniform int uSunMapOn;           // 0 when the map does not match the current sun direction
uniform vec3 uSunWindow;         // the map is a window around the camera: centre texel (xy), usable radius in texels (z)
// While the light moves on to its next direction, a share uSunFade of the pixels (a fixed dither pattern) is
// already lit from uSunDirB with the second map; the rest still use the first. Outside those seconds uSunFade is 0.
uniform float uSunFade;
uniform sampler2D uSunMapB;
uniform vec3 uSunDirB;
uniform vec3 uSunMapUB;
uniform vec3 uSunMapVB;
uniform vec4 uSunMapParamsB;
uniform vec3 uSunWindowB;
uniform vec3 uOrbDir;            // where the disc of the sun or the moon stands (uSunDir never sinks to the horizon)
uniform vec3 uOrbColor;          // colour of that disc and its glow (uSunColor fades out as it sets)
uniform vec3 uCloudColor;
uniform float uStars;
uniform vec3 uLightMin;          // the light volume is a window too: first and last cell that hold data,
uniform vec3 uLightMax;
uniform vec3 uLightDim;          // its size in cells (it is addressed modulo this),
uniform float uLightDeep;        // and the height (cells) below which land outside the window is dark instead of open to the sky
// Weather (src/game/Weather.h). Clouds are one layer: the sky shows it and the ground lies in its shadow.
uniform sampler2D uCloudTex;     // tiling cloud noise
uniform vec4 uCloud;             // xy: how far the layer has drifted (cloud uv), z: noise level where cloud begins, w: share of the sun a cloud takes
uniform vec4 uWeather;           // x: rain 0-1, y: how wet the land is 0-1, z: lightning flash, w: unused
uniform vec4 uBolt;              // xz: bearing of a lightning bolt (unit), y: its shape, w: brightness (0: none)
// Wind: grass and leaves near the camera are drawn a voxel or two downwind as the gusts pass. xy: direction,
// z: strength in voxels at the height of a gust, w: phase of the gust waves. uSwayFar: how far (voxels) rays look for it.
uniform vec4 uWind;
uniform float uSwayFar;
uniform uint uSwayBits[8];       // materials the wind moves, one bit each
uniform uint uLeafBits[8];       // of those, the hanging ones (leaves); the rest are rooted (grass)
ivec3 gSwayOff = ivec3(0);       // the last primary hit was on foliage drawn this far from where it grows
// Shaped foliage (shapeHit below)
uniform float uShapeFar;         // voxels; 0: off
uniform uint uShapeBits[24];     // [0..7] materials with a shape; [8..15], [16..23] its kind: 0-2 blade (wide, mid, thin), 3 plate
vec3 gShapeN = vec3(0.0);        // the facing of the shape the last primary ray hit (zero: it hit a plain cube)
bool gBlade = false;             // and it was a blade of grass
int gShadowPath = 0;
vec3 gSunDir = vec3(0.0, 1.0, 0.0);   // the light direction this pixel is lit from, see pickSun
bool gSunB = false;
float gSky = 1.0, gVis = 1.0;    // sky visibility and sun visibility of the last shaded point
float gMatGloss = 0.0;           // and how smooth it is when dry, 0 matt .. 1 polished
int gMatFlags = 0;               // flags of the material last read by materialAt (8 = water, bits 4-6 flow direction)             // debug: 1 lit from map, 2 shadowed from map, 3 traced

const uint SOLID_BIT = 0x80000000u;
const uint EMPTY_BIT = 0x40000000u;
bool isEmpty(uint e) { return e == 0u || (e & 0xC0000000u) == EMPTY_BIT; }

bool gFineHit = false;            // the last primary hit was on a structure's half-size voxel, gFineVoxel
ivec3 gFineVoxel = ivec3(0);

struct Hit {
    float t;
    vec3 n;
    uint mat;
    ivec3 voxel;
    int steps;
};

#ifndef NO_WORLD
#ifdef ONE_BRICK_BUFFER
// four words per texel, every brick in one buffer: one fetch, no choice between buffers
uint brickWord(uint brick, int word) {
    return texelFetch(uBricks0, int(brick) * 32 + (word >> 2))[word & 3];
}
#else
uint brickWord(uint brick, int word) {
    // four words per texel; nearly every world fits the first buffer, the others exist for very large ones
    int buf = int(brick >> uint(uBrickShift));
    int idx = int(brick & ((1u << uint(uBrickShift)) - 1u)) * 32 + (word >> 2);
    uvec4 t;
    if (buf == 0) t = texelFetch(uBricks0, idx);
    else if (buf == 1) t = texelFetch(uBricks1, idx);
    else if (buf == 2) t = texelFetch(uBricks2, idx);
    else t = texelFetch(uBricks3, idx);
    return t[word & 3];
}
#endif

// The coarse grid is stored four cells to a texel: the full land has more cells than a buffer texture has texels.
uint coarseAt(ivec3 c) {
    int i = c.x + uCoarseDim.x * (c.y + uCoarseDim.y * c.z);
    return texelFetch(uCoarse, i >> 2)[i & 3];
}

// The sketch a coarse cell or a page entry names (0: none), as a texel of uMasks.
// The table entry read last: rays cross many cells of one column of regions and many bricks of one page.
int gSkCol = -1, gSkColBase = 0;
uint gSkPage = 0xFFFFFFFFu; int gSkPageBase = 0;
int cellSketch(uint cv, ivec3 c) {
    uint k = (cv >> 13) & 0x7FFFu;
    if ((cv & 0xC0000000u) == 0u || k == 0u || (uSkOn & 1) == 0) return 0;
    int col = (c.x >> 4) + uSk.w * (c.z >> 4);
    if (col != gSkCol) { gSkCol = col; gSkColBase = int(texelFetch(uMasks, uSk.x + col).r); }
    return uSk.z + gSkColBase + int(k) - 1;
}
int brickSketch(uint bv, uint page) {
    uint k = (bv >> 13) & 0x3FFu;
    if ((bv & 0xC0000000u) == 0u || k == 0u || (uSkOn & 2) == 0) return 0;
    if (page != gSkPage) { gSkPage = page; gSkPageBase = int(texelFetch(uMasks, uSk.y + int(page)).r); }
    return uSk.z + gSkPageBase + int(k) - 1;
}
uint sketchMat(uvec4 s, ivec3 cell) {
    int o = (cell.x >> 1) + (cell.y >> 1) * 2;
    return (((cell.z >> 1) == 0 ? s.z : s.w) >> uint(o * 8)) & 255u;
}
uint sketchVoxel(int si, ivec3 cell) {
    uvec4 s = texelFetch(uMasks, si);
    int bit = cell.x + cell.y * 4 + cell.z * 16;
    return (((bit < 32 ? (s.x >> uint(bit)) : (s.y >> uint(bit - 32))) & 1u) != 0u) ? sketchMat(s, cell) : 0u;
}

uint voxelAt(ivec3 v) {
    if (any(lessThan(v, ivec3(0))) || any(greaterThanEqual(v, ivec3(uWorldDim)))) return 0u;
    ivec3 c = v >> 6;
    uint cv = coarseAt(c);
    int si = cellSketch(cv, c);
    if (si != 0) return sketchVoxel(si, (v >> 4) & 3);
    if (isEmpty(cv)) return 0u;
    if ((cv & SOLID_BIT) != 0u) return cv & 255u;
    ivec3 bl = (v >> 3) & 7;
    uint bv = texelFetch(uPages, int(cv) * 512 + bl.x + bl.y * 8 + bl.z * 64).r;
    si = brickSketch(bv, cv);
    if (si != 0) return sketchVoxel(si, (v >> 1) & 3);
    if (isEmpty(bv)) return 0u;
    if ((bv & SOLID_BIT) != 0u) return bv & 255u;
    ivec3 l = v & 7;
    int i = l.x + l.y * 8 + l.z * 64;
    return (brickWord(bv, i >> 2) >> uint((i & 3) * 8)) & 255u;
}

// Occupancy at half-voxel resolution (coordinates in half voxels): reads the fine bits where a brick has them.
bool solidFine(ivec3 f) {
    ivec3 v = f >> 1;
    if (any(lessThan(v, ivec3(0))) || any(greaterThanEqual(v, ivec3(uWorldDim)))) return false;
    ivec3 c = v >> 6;
    uint cv = coarseAt(c);
    if (isEmpty(cv)) return false;
    if ((cv & SOLID_BIT) != 0u) return true;
    ivec3 bl = (v >> 3) & 7;
    uint bv = texelFetch(uPages, int(cv) * 512 + bl.x + bl.y * 8 + bl.z * 64).r;
    if (isEmpty(bv)) return false;
    if ((bv & SOLID_BIT) != 0u) return true;
    uint fi = bv - uFineStart;
    if (fi < uFineCount) {
        fi += 1u;
        ivec3 l = f & 15;
        int idx = l.x + l.y * 16 + l.z * 256;
        return ((texelFetch(uFine, int(fi) * 32 + (idx >> 7))[(idx >> 5) & 3] >> uint(idx & 31)) & 1u) != 0u;
    }
    ivec3 l = v & 7;
    int i = l.x + l.y * 8 + l.z * 64;
    return ((brickWord(bv, i >> 2) >> uint((i & 3) * 8)) & 255u) != 0u;
}

vec3 exitNormal(vec3 tm, vec3 sgn, out float te) {
    if (tm.x <= tm.y && tm.x <= tm.z) { te = tm.x; return vec3(-sgn.x, 0.0, 0.0); }
    if (tm.y <= tm.z) { te = tm.y; return vec3(0.0, -sgn.y, 0.0); }
    te = tm.z; return vec3(0.0, 0.0, -sgn.z);
}

float hash31(ivec3 p);
bool cellSet(uvec2 mask, ivec3 c) { int bit = c.x + c.y * 4 + c.z * 16; return (((bit < 32) ? (mask.x >> uint(bit)) : (mask.y >> uint(bit - 32))) & 1u) != 0u; }
bool swayMat(uint m) { return ((uSwayBits[m >> 5] >> (m & 31u)) & 1u) != 0u; }
bool leafMat(uint m) { return ((uLeafBits[m >> 5] >> (m & 31u)) & 1u) != 0u; }
// A voxel next to the one a ray is at: nearly always in the same brick, bv, whose first voxel is bmin.
uint voxelNear(ivec3 v, uint bv, ivec3 bmin) {
    ivec3 l = v - bmin;
    if (any(lessThan(l, ivec3(0))) || any(greaterThan(l, ivec3(7)))) return voxelAt(v);
    int i = l.x + l.y * 8 + l.z * 64;
    return (brickWord(bv, i >> 2) >> uint((i & 3) * 8)) & 255u;
}
// Does the foliage voxel m at v give way to the wind? Leaves do. Grass does above its lowest voxel: that one
// is the root the blade bends from (the ground it stands in is soil, which never moves).
bool blownVoxel(uint m, ivec3 v, uint bv, ivec3 bmin) {
    if (!swayMat(m)) return false;
    if (leafMat(m)) return true;
    return swayMat(voxelNear(v - ivec3(0, 1, 0), bv, bmin));
}
// How far (whole voxels) the foliage of brick b stands downwind at this moment. Gusts cross the land as waves;
// every clump of bricks answers a little out of step with its neighbours.
ivec3 windOffset(ivec3 b) {
    // no hash and no sine: a ray that skims a meadow or crosses a crown asks this for every brick it enters
    ivec3 c = b >> 1;                  // clumps of 40 cm keep step, so little is lost where a brick ends
    float ph = dot(vec2(b.xz), uWind.xy) * 0.0525 + float(b.y) * 0.033 + float((c.x * 5 + c.y * 3 + c.z * 7) & 7) * 0.036 - uWind.w * 0.15915;
    float w = abs(fract(ph) * 2.0 - 1.0);
    float g = w * w * (3.3 - 2.2 * w);
    vec2 o = uWind.xy * min(uWind.z * (0.22 + 0.78 * g), 2.0);
    return ivec3(int(floor(o.x + 0.5)), 0, int(floor(o.y + 0.5)));
}

// Shaped foliage: near the camera a grass voxel is drawn as a piece of a tapering blade and a leaf voxel as a
// tilted plate, instead of as whole cubes. The stored voxels do not change: a primary ray that reaches such a
// voxel within uShapeFar is tested against the shape inside it and goes on if it misses. What is hit is still
// reported at the cube's face (shadows, depth and occlusion work as for a cube); only the light takes the
// shape's own facing, gShapeN.
int shapeKind(uint m) {
    uint w = m >> 5, b = m & 31u;
    if (((uShapeBits[w] >> b) & 1u) == 0u) return -1;
    return int((uShapeBits[8u + w] >> b) & 1u) | (int((uShapeBits[16u + w] >> b) & 1u) << 1);
}
void shapeClip(float a, float b, vec3 nrm, inout float s0, inout float s1, inout vec3 n) {
    if (b < 0.0) { float s = -a / b; if (s > s0) { s0 = s; n = nrm; } }
    else if (b > 0.0) s1 = min(s1, -a / b);
    else if (a > 0.0) s1 = -1.0;
}
// Does the ray, inside the voxel drawn at box from tIn to tOut, meet the shape of material kind k? id is the voxel
// it is stored at (the same, unless the wind has moved it): the shape is chosen by a hash of that.
bool shapeHit(int k, ivec3 box, ivec3 id, uint bv, ivec3 bmin, vec3 ro, vec3 rd, float tIn, float tOut) {
    float f = smoothstep(uShapeFar * 0.6, uShapeFar, tIn);       // toward the limit the shapes swell back into cubes
    vec3 o = ro + rd * tIn - vec3(box);
    float s0 = 0.0, s1 = tOut - tIn;
    vec3 n = vec3(0.0);
    if (k < 3) {
        // a blade: a flat strip turned its own way in every column, narrowing band by band and to a point at the top
        float h = hash31(ivec3(id.x, 91, id.z)), h2 = fract(h * 37.31), h3 = fract(h * 91.73);
        float wB = k == 0 ? 0.45 : (k == 1 ? 0.36 : 0.27), wT = wB;
        uint am = voxelNear(id + ivec3(0, 1, 0), bv, bmin);
        if (am == 0u) wT = 0.05;
        else { int ak = shapeKind(am); if (ak >= 0 && ak < 3) wT = ak == 0 ? 0.45 : (ak == 1 ? 0.36 : 0.27); }
        wB = mix(wB, 0.75, f); wT = mix(wT, 0.75, f);
        float thin = mix(0.55, 1.0, f), sl = wT - wB;
        float ang = h * 3.14159;
        vec2 u = vec2(cos(ang), sin(ang)), v = vec2(-u.y, u.x);
        vec2 c = vec2(0.5) + (vec2(h2, h3) - 0.5) * (0.2 * (1.0 - f));
        vec2 q = o.xz - c;
        float xo = dot(q, u), zo = dot(q, v), xd = dot(rd.xz, u), zd = dot(rd.xz, v);
        float wo = sl * o.y + wB, wd = sl * rd.y;
        shapeClip(xo - wo, xd - wd, vec3(u.x, -sl, u.y), s0, s1, n);
        shapeClip(-xo - wo, -xd - wd, vec3(-u.x, -sl, -u.y), s0, s1, n);
        shapeClip(zo - thin * wo, zd - thin * wd, vec3(v.x, -thin * sl, v.y), s0, s1, n);
        shapeClip(-zo - thin * wo, -zd - thin * wd, vec3(-v.x, -thin * sl, -v.y), s0, s1, n);
    } else {
        // a leaf: a plate through the voxel, tilted its own way, more often facing the sky than not
        float h = hash31(id), h2 = fract(h * 37.31), h3 = fract(h * 91.73);
        vec3 nl = normalize(vec3(h, h2, h3) * 2.0 - 1.0 + vec3(0.0, 0.55, 0.0));
        float th = mix(0.2, 0.9, f);
        float d0 = dot(o - (vec3(0.5) + (vec3(h3, h, h2) - 0.5) * 0.24), nl), dd = dot(rd, nl);
        shapeClip(d0 - th, dd, nl, s0, s1, n);
        shapeClip(-d0 - th, -dd, -nl, s0, s1, n);
    }
    if (s0 >= s1) return false;
    gBlade = k < 3;
    // the light goes back to the cube's own before the shape has swollen far: a fat blade lit as a blade is paler than the cubes beyond
    gShapeN = (dot(n, n) > 0.0 ? normalize(n) : vec3(0.0, k < 3 ? 1.0 : 0.0, 0.0)) * (1.0 - smoothstep(0.0, 0.45, f));
    return true;
}
bool shapePass(uint m, ivec3 box, ivec3 id, uint bv, ivec3 bmin, vec3 ro, vec3 rd, float tIn, float tOut) {
    int k = shapeKind(m);
    return k < 0 || shapeHit(k, box, id, bv, bmin, ro, rd, tIn, tOut);
}

// Which way the land faces around a cell of a coarse cell's sketch, from the 27 cells about it (the window is moved
// to lie inside the sketch). Far slopes are stairs of 40 cm cells: lit by their faces alone they show as stripes.
vec3 gSketchN = vec3(0.0);       // set by a primary ray that ends on such a sketch (zero: it ended elsewhere, or the cells say nothing)
vec3 sketchSlope(int si, ivec3 cell) {
    uvec4 s = texelFetch(uMasks, si);
    ivec3 w0 = clamp(cell - 1, ivec3(0), ivec3(1));
    vec3 g = vec3(0.0);
    for (int z = 0; z < 3; ++z) for (int y = 0; y < 3; ++y) {
        int row = w0.x + (w0.y + y) * 4 + (w0.z + z) * 16;
        uint bits = (row < 32 ? (s.x >> uint(row)) : (s.y >> uint(row - 32))) & 7u;
        float n1 = float(bits & 1u), n2 = float((bits >> 1) & 1u), n3 = float(bits >> 2);
        g -= vec3(n3 - n1, float(y - 1) * (n1 + n2 + n3), float(z - 1) * (n1 + n2 + n3));
    }
    return g;
}

// A ray inside the box of a sketch (it begins at bmin, its cells are cs voxels wide), from t on, having come in
// through the face n. True: it meets a cell, at t and n, of material mat. False: t is where it leaves the box.
bool sketchHit(int si, ivec3 bmin, int cs, vec3 ro, vec3 rd, vec3 inv, vec3 sgn, vec3 stp, inout float t, inout vec3 n, out uint mat, out ivec3 at) {
    uvec4 s = texelFetch(uMasks, si);
    mat = 0u; at = bmin;
    ivec3 istep = ivec3(sgn);
    float tv = t;
    float fcs = float(cs);
    ivec3 cell = clamp((ivec3(floor(ro + rd * t - n * 0.01)) - bmin) / cs, ivec3(0), ivec3(3));
    vec3 tNext = (vec3(bmin + cell * cs) + stp * fcs - ro) * inv;
    vec3 tDelta = abs(inv) * fcs;
    for (int k = 0; k < 10; ++k) {
        int bit = cell.x + cell.y * 4 + cell.z * 16;
        if ((((bit < 32) ? (s.x >> uint(bit)) : (s.y >> uint(bit - 32))) & 1u) != 0u) {
            mat = sketchMat(s, cell);
            at = bmin + cell * cs;
            t = tv;
            return true;
        }
        if (tNext.x < tNext.y && tNext.x < tNext.z) { cell.x += istep.x; tv = tNext.x; tNext.x += tDelta.x; n = vec3(-sgn.x, 0.0, 0.0); }
        else if (tNext.y < tNext.z) { cell.y += istep.y; tv = tNext.y; tNext.y += tDelta.y; n = vec3(0.0, -sgn.y, 0.0); }
        else { cell.z += istep.z; tv = tNext.z; tNext.z += tDelta.z; n = vec3(0.0, 0.0, -sgn.z); }
        if (any(lessThan(cell, ivec3(0))) || any(greaterThan(cell, ivec3(3)))) break;
    }
    t = max(tv, t + 1e-3);
    return false;
}

// One ray through the three-level grid: coarse cells (64 voxels), bricks (8), voxels.
// ro in voxel units. Returns true on hit.
float gCoarseFrom = -1.0;         // set by a caller that wants a rough ray: 2-voxel cells count as hit beyond this distance, and nothing sways
bool traceRay(vec3 ro, vec3 rd, float tMaxIn, int maxIter, bool anyHit, out Hit h) {
    // shadow rays stop at cell level almost at once; primary rays beyond 60 m, where a cell (5 cm) is under a pixel
    float coarseFrom = anyHit ? ((uVariant & 8) != 0 ? 2.0 : 6.0) : ((uVariant & 16) != 0 ? 1e9 : uFarCells);
    if (gCoarseFrom >= 0.0) coarseFrom = gCoarseFrom;
    h.t = tMaxIn; h.n = vec3(0.0); h.mat = 0u; h.voxel = ivec3(0); h.steps = 0;
    if (!anyHit) { gShapeN = vec3(0.0); gBlade = false; gSketchN = vec3(0.0); }
    rd += vec3(lessThan(abs(rd), vec3(1e-6))) * 2e-6;
    vec3 inv = 1.0 / rd;
    vec3 sgn = sign(rd);
    vec3 stp = step(vec3(0.0), rd);
    vec3 t0 = -ro * inv, t1 = (uWorldDim - ro) * inv;
    vec3 tmn = min(t0, t1), tmx = max(t0, t1);
    float tEnter = max(max(tmn.x, tmn.y), max(tmn.z, 0.0));
    float tExit = min(min(tmx.x, tmx.y), min(tmx.z, tMaxIn));
    if (tEnter >= tExit) return false;
    float t = tEnter;
    vec3 n = vec3(0.0);
    if (tEnter > 0.0) {
        if (tmn.x >= tmn.y && tmn.x >= tmn.z) n = vec3(-sgn.x, 0.0, 0.0);
        else if (tmn.y >= tmn.z) n = vec3(0.0, -sgn.y, 0.0);
        else n = vec3(0.0, 0.0, -sgn.z);
    }
    ivec3 istep = ivec3(sgn);
    vec3 tDelta = abs(inv);
    ivec3 wmax = ivec3(uWorldDim) - 1;
    for (int i = 0; i < maxIter; ++i) {
        if (t >= tExit) break;
        h.steps = i;
        vec3 p = ro + rd * t - n * 0.01;
        ivec3 v = clamp(ivec3(floor(p)), ivec3(0), wmax);
        ivec3 c = v >> 6;
        uint cv = coarseAt(c);
        float te;
        int si = cellSketch(cv, c);
        if (si != 0) {
            // land whose pages are not in memory: its sketch, in 40 cm cells
            if (sketchHit(si, c << 6, 16, ro, rd, inv, sgn, stp, t, n, h.mat, h.voxel)) {
                h.t = t; h.n = n;
                if (!anyHit) gSketchN = sketchSlope(si, (h.voxel - (c << 6)) >> 4);
                return true;
            }
            continue;
        }
        if (isEmpty(cv)) {
            // leap over the cube of coarse cells known to be empty
            int d = max(int(cv & 15u), 1) - 1;
            vec3 tm = (vec3((c - d) << 6) + stp * float((2 * d + 1) * 64) - ro) * inv;
            n = exitNormal(tm, sgn, te);
            // ... or over the wider square of empty cells in this layer, whichever goes further
            int w = int((cv >> 8) & 15u) - 1;
            if (w > d && (uVariant & 256) == 0) {
                float te2;
                vec3 n2 = exitNormal((vec3((c - ivec3(w, 0, w)) << 6) + stp * vec3(float((2 * w + 1) * 64), 64.0, float((2 * w + 1) * 64)) - ro) * inv, sgn, te2);
                if (te2 > te) { te = te2; n = n2; }
            }
            t = max(te, t + 1e-3);
            continue;
        }
        if ((cv & SOLID_BIT) != 0u) { h.t = t; h.n = n; h.mat = cv & 255u; h.voxel = v; return true; }
        ivec3 b = v >> 3;
        ivec3 bl = b & 7;
        uint bv = texelFetch(uPages, int(cv) * 512 + bl.x + bl.y * 8 + bl.z * 64).r;
        si = brickSketch(bv, cv);
        if (si != 0) {
            // a brick of the middle tier: its sketch, in the 5 cm cells a ray stops at out there anyway
            if (sketchHit(si, b << 3, 2, ro, rd, inv, sgn, stp, t, n, h.mat, h.voxel)) { h.t = t; h.n = n; return true; }
            continue;
        }
        if (isEmpty(bv)) {
            int d = max(int(bv & 15u), 1) - 1;
            vec3 tm = (vec3((b - d) << 3) + stp * float((2 * d + 1) * 8) - ro) * inv;
            n = exitNormal(tm, sgn, te);
            int w = int((bv >> 8) & 15u) - 1;
            if (w > d && (uVariant & 256) == 0) {
                float te2;
                vec3 n2 = exitNormal((vec3((b - ivec3(w, 0, w)) << 3) + stp * vec3(float((2 * w + 1) * 8), 8.0, float((2 * w + 1) * 8)) - ro) * inv, sgn, te2);
                if (te2 > te) { te = te2; n = n2; }
            }
            t = max(te, t + 1e-3);
            continue;
        }
        if ((bv & SOLID_BIT) != 0u) { h.t = t; h.n = n; h.mat = bv & 255u; h.voxel = v; return true; }
        // Inside the brick: DDA over the 4x4x4 mask of 2-voxel cells, descending to
        // voxels only where the mask is set. Shadow rays (anyHit) stop at the mask level.
        ivec3 bmin = b << 3;
        uvec4 mk = texelFetch(uMasks, int(bv));
        uint fineIdx = bv - uFineStart;
        uint mlo = mk.x, mhi = mk.y;
        // Foliage in the wind: the brick's grass and leaves are drawn soff voxels from where they grow, so the
        // cells they may have been blown into are walked too.
        ivec3 soff = ivec3(0);
        bool blown = false;
        bool shaped = (mk.z | mk.w) != 0u && t < uShapeFar && !anyHit;     // mk.zw is zero in bricks without foliage: rock, walls and caves pay nothing
#ifndef NO_SWAY
        if ((mk.z | mk.w) != 0u && t < uSwayFar && !anyHit && gCoarseFrom < 0.0) {
            soff = windOffset(b);
            blown = soff.x != 0 || soff.z != 0;
            if (blown) {
                // The cells its foliage can stand in now: the brick's occupied cells carried one cell downwind
                // (an offset of one or two voxels never carries further), kept to cells near foliage (mk.zw).
                uint xl = mlo, xh = mhi;
                if (soff.x > 0) { xl |= (mlo << 1) & 0xEEEEEEEEu; xh |= (mhi << 1) & 0xEEEEEEEEu; }
                else if (soff.x < 0) { xl |= (mlo >> 1) & 0x77777777u; xh |= (mhi >> 1) & 0x77777777u; }
                if (soff.z > 0) { uint nh = (xh << 16) | (xl >> 16); xl |= xl << 16; xh |= nh; }
                else if (soff.z < 0) { uint nl = (xl >> 16) | (xh << 16); xh |= xh >> 16; xl |= nl; }
                mlo |= xl & mk.z; mhi |= xh & mk.w;
            }
        }
#endif
        ivec3 cell = (v - bmin) >> 1;
        vec3 tNextC = (vec3(bmin + cell * 2) + stp * 2.0 - ro) * inv;
        vec3 tDeltaC = tDelta * 2.0;
        float tv = t;
        for (int k = 0; k < 10; ++k) {
            if (any(lessThan(cell, ivec3(0))) || any(greaterThan(cell, ivec3(3)))) break;
            int bit = cell.x + cell.y * 4 + cell.z * 16;
            uint occ = bit < 32 ? (mlo >> uint(bit)) : (mhi >> uint(bit - 32));
            if ((occ & 1u) != 0u) {
                ivec3 cmin = bmin + cell * 2;
                if (tv > coarseFrom) {
                    // Far enough that a 2-voxel cell is no larger than a pixel (or, for shadow rays, close enough
                    // to exact): the cell counts as hit. A primary ray takes the colour of a voxel in it.
                    if (anyHit) { h.t = tv; h.n = n; return true; }
                    ivec3 e = clamp(ivec3(floor(ro + rd * tv - n * 0.01)), cmin, cmin + 1) - cmin;
                    for (int q = 0; q < 8; ++q) {
                        ivec3 vq = cmin + (e ^ ivec3(q & 1, (q >> 1) & 1, q >> 2));
                        ivec3 lq = vq - bmin;
                        int iq = lq.x + lq.y * 8 + lq.z * 64;
                        uint mq = (brickWord(bv, iq >> 2) >> uint((iq & 3) * 8)) & 255u;
                        if (mq != 0u) { h.t = tv; h.n = n; h.mat = mq; h.voxel = vq; return true; }
                    }
                }
#ifndef NO_FINE
                if (fineIdx < uFineCount) {
                    // A structure brick: walk the cell's 4x4x4 half-size voxels through its occupancy bits.
                    // The material is that of the 2.5 cm voxel around the one that is hit.
                    ivec3 fmin = cmin * 2, fb = bmin * 2;
                    ivec3 fv = clamp(ivec3(floor((ro + rd * tv - n * 0.005) * 2.0)), fmin, fmin + 3);
                    vec3 tNextF = ((vec3(fv) + stp) * 0.5 - ro) * inv;
                    vec3 tDeltaF = tDelta * 0.5;
                    float tq = tv;
                    vec3 nq = n;
                    int fbase = int(fineIdx + 1u) * 32;
                    for (int j = 0; j < 10; ++j) {
                        ivec3 l = fv - fb;
                        int idx = l.x + l.y * 16 + l.z * 256;
                        uint wd = texelFetch(uFine, fbase + (idx >> 7))[(idx >> 5) & 3];
                        if (((wd >> uint(idx & 31)) & 1u) != 0u) {
                            ivec3 lv = l >> 1;
                            int iv = lv.x + lv.y * 8 + lv.z * 64;
                            h.t = tq; h.n = nq; h.voxel = bmin + lv; gFineVoxel = fv; gFineHit = true;
                            h.mat = (brickWord(bv, iv >> 2) >> uint((iv & 3) * 8)) & 255u;
                            return true;
                        }
                        if (tNextF.x < tNextF.y && tNextF.x < tNextF.z) { fv.x += istep.x; tq = tNextF.x; tNextF.x += tDeltaF.x; nq = vec3(-sgn.x, 0.0, 0.0); }
                        else if (tNextF.y < tNextF.z) { fv.y += istep.y; tq = tNextF.y; tNextF.y += tDeltaF.y; nq = vec3(0.0, -sgn.y, 0.0); }
                        else { fv.z += istep.z; tq = tNextF.z; tNextF.z += tDeltaF.z; nq = vec3(0.0, 0.0, -sgn.z); }
                        if (any(lessThan(fv, fmin)) || any(greaterThan(fv, fmin + 3))) break;
                    }
                } else
#endif
                {
                ivec3 vv = clamp(ivec3(floor(ro + rd * tv - n * 0.01)), cmin, cmin + 1);
                vec3 tNext = (vec3(vv) + stp - ro) * inv;
                float tq = tv;
                vec3 nq = n;
                for (int j = 0; j < 4; ++j) {
                    ivec3 l = vv - bmin;
                    int idx = l.x + l.y * 8 + l.z * 64;
                    uint hm = 0u; ivec3 hv = vv;
#ifndef NO_SWAY
                    if (blown) {
                        // What does not move is where it always is; what moves is seen where the wind has put it.
                        // The brick's own mask (mk.xy) says where there is anything to read at all.
                        uint m = cellSet(mk.xy, l >> 1) ? (brickWord(bv, idx >> 2) >> uint((idx & 3) * 8)) & 255u : 0u;
                        if (m != 0u && !blownVoxel(m, vv, bv, bmin)) { hm = m; hv = vv; }
                        if (hm == 0u) {
                            ivec3 sv = vv - soff, sl = sv - bmin;
                            uint ms = 0u;
                            if (any(lessThan(sl, ivec3(0))) || any(greaterThan(sl, ivec3(7)))) ms = voxelAt(sv);
                            else if (cellSet(mk.xy, sl >> 1)) { int si = sl.x + sl.y * 8 + sl.z * 64; ms = (brickWord(bv, si >> 2) >> uint((si & 3) * 8)) & 255u; }
                            if (ms != 0u && blownVoxel(ms, sv, bv, bmin)) { hm = ms; hv = sv; }
                        }
                    } else {
#endif
                    hm = (brickWord(bv, idx >> 2) >> uint((idx & 3) * 8)) & 255u; hv = vv;
#ifndef NO_SWAY
                    }
#endif
                    // one place where a voxel counts as hit: in a brick with foliage, near the camera, only if the ray meets its shape
                    if (hm != 0u && (!shaped || tq >= uShapeFar || shapePass(hm, vv, hv, bv, bmin, ro, rd, tq, min(tNext.x, min(tNext.y, tNext.z))))) {
                        h.t = tq; h.n = nq; h.mat = hm; h.voxel = hv;
                        if (hv != vv) gSwayOff = soff;
                        return true;
                    }
                    if (tNext.x < tNext.y && tNext.x < tNext.z) { vv.x += istep.x; tq = tNext.x; tNext.x += tDelta.x; nq = vec3(-sgn.x, 0.0, 0.0); }
                    else if (tNext.y < tNext.z) { vv.y += istep.y; tq = tNext.y; tNext.y += tDelta.y; nq = vec3(0.0, -sgn.y, 0.0); }
                    else { vv.z += istep.z; tq = tNext.z; tNext.z += tDelta.z; nq = vec3(0.0, 0.0, -sgn.z); }
                    if (any(lessThan(vv, cmin)) || any(greaterThan(vv, cmin + 1))) break;
                }
                }
            }
            if (tNextC.x < tNextC.y && tNextC.x < tNextC.z) { cell.x += istep.x; tv = tNextC.x; tNextC.x += tDeltaC.x; n = vec3(-sgn.x, 0.0, 0.0); }
            else if (tNextC.y < tNextC.z) { cell.y += istep.y; tv = tNextC.y; tNextC.y += tDeltaC.y; n = vec3(0.0, -sgn.y, 0.0); }
            else { cell.z += istep.z; tv = tNextC.z; tNextC.z += tDeltaC.z; n = vec3(0.0, 0.0, -sgn.z); }
        }
        t = max(tv, t + 1e-3);
    }
    return false;
}

#endif

float hash31(ivec3 p) {
    uint h = uint(p.x) * 0x8da6b343u ^ uint(p.y) * 0xd8163841u ^ uint(p.z) * 0xcb1ab31fu;
    h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
    return float(h & 0xFFFFu) / 65535.0;
}

void materialAt(uint m, ivec3 voxel, out vec3 albedo, out vec3 emissive) {
    vec4 a = texelFetch(uMaterials, ivec2(int(m), 0), 0);
    vec4 e = texelFetch(uMaterials, ivec2(int(m), 1), 0);
    float r = hash31(voxel);
    float r2 = fract(r * 37.31);
    albedo = a.rgb * (1.0 + a.w * (r * 2.0 - 1.0)) * vec3(1.0 + a.w * 0.5 * (r2 - 0.5), 1.0, 1.0 - a.w * 0.5 * (r2 - 0.5));
    emissive = e.rgb * (0.75 + 0.5 * r);
    gMatFlags = int(e.w);
    gMatGloss = fract(e.w) * 2.0;
}

// The great caverns under the mountains: their air is seen, not only what stands in it.
uniform vec4 uVast;       // x: 1 while the eye is in one, y: how thick its air is (per voxel), z: below this height mist lies, w: how much thicker it is there
uniform vec3 uVastA, uVastB;      // the box they fill, voxels
uniform vec2 uVastCold;           // the way (x, z) toward the end the cold light comes from
// The light that hangs in their air where the light volume does not reach: firelight at one end, blue at the other.
vec3 vastAmbient(vec3 p) {
    vec3 mid = (uVastA + uVastB) * 0.5, hf = (uVastB - uVastA) * 0.5;
    float t = dot(p.xz - mid.xz, uVastCold) / max(dot(hf.xz, abs(uVastCold)), 1.0);
    return mix(vec3(0.085, 0.046, 0.021), vec3(0.026, 0.047, 0.052), smoothstep(-0.55, 0.05, t)) + vec3(0.040, 0.095, 0.125) * smoothstep(0.15, 0.95, t);
}
// Many fires add up in one hall: the brightest is held back and burns a deeper orange, and the cold light leans to teal.
vec3 vastTone(vec3 L) {
    L.rg += max(L.b - L.r, 0.0) * vec2(0.12, 0.22);
    float m = max(L.r, max(L.g, L.b)), w = clamp((L.r - L.b) / max(m, 1e-3) * 1.4, 0.0, 1.0);
    return L * vec3(1.0, mix(1.0, 0.66, w), mix(1.0, 0.42, w)) * (0.85 / (1.0 + 2.2 * m));
}
// The light that hangs in that air at p: one look at the light volume, fading into the fallback at its window's edge.
vec3 vastAir(vec3 p, float in01) {
    vec3 c = p / 16.0, amb = vastAmbient(p), L = textureLod(uLight, c / uLightDim, 0.0).rgb, e = min(c - uLightMin, uLightMax - c);
    float k = clamp((min(e.x, min(e.y, e.z)) - 0.5) / 6.0, 0.0, 1.0);
    return vastTone(max(L * L * k, amb * (0.42 * (1.0 - 0.6 * k)))) * 1.36 + amb * (0.55 * in01);
}
vec3 gBounce = vec3(0.0);        // set by sampleLightVolume
vec3 sampleLightVolume(vec3 pVox, out float sky) {
    vec3 c = pVox / 16.0;
    vec4 L = texture(uLight, c / uLightDim);
    L *= L;
    // fade to the far-land assumption over the last cells of the window
    vec3 e = min(c - uLightMin, uLightMax - c);
    float k = clamp((min(e.x, min(e.y, e.z)) - 0.5) / 6.0, 0.0, 1.0);
    L = mix(vec4(0.0, 0.0, 0.0, c.y >= uLightDeep && uVast.x <= 0.0 ? 1.0 : 0.0), L, k);
    if (uVast.x > 0.0) L.rgb = max(L.rgb, vastAmbient(pVox) * (0.42 * (1.0 - 0.6 * k)));
    if (uVast.x > 0.0) L.rgb = vastTone(L.rgb);
    sky = L.a;
    gBounce = vec3(0.0);
    if (uBounceGain > 0.0) { vec3 B = texture(uBounce, c / uLightDim).rgb; gBounce = B * B * k; }
    return L.rgb * 4.0;
}

// Soft shadows from characters: analytic sphere occlusion along the sun direction.
// Figures are not in the sun map: each throws its shadow as a capsule (shin to head), soft and fading with distance.
// dir: toward the light. reach: how far away the light is (voxels).
float occluderShadowToward(vec3 pVox, vec3 dir, float reach, int count) {
    float s = 1.0;
    for (int i = 0; i < count; ++i) {
        vec3 a = uOccluders[i].xyz, ab = uOccluderTops[i] - a, ap = pVox - a;
        float e = dot(ab, ab), f = dot(ab, ap), c = dot(dir, ap), bb = dot(dir, ab);
        float den = e - bb * bb;
        float t = den > 1e-4 ? max((bb * f - c * e) / den, 0.0) : max(-c, 0.0);       // along the ray to the light
        float u = e > 1e-4 ? clamp((bb * t + f) / e, 0.0, 1.0) : 0.0;                 // along the capsule
        vec3 q = a + ab * u - pVox;
        float along = dot(q, dir);
        if (along <= 0.0 || along > reach) continue;
        float perp = length(q - dir * along);
        float r = uOccluders[i].w;
        s *= mix(1.0, smoothstep(r * 0.55, r * 1.15, perp), clamp(1.6 - along / (r * 10.0), 0.0, 1.0));
    }
    return s;
}
float occluderShadow(vec3 pVox) { return occluderShadowToward(pVox, gSunDir, 1e9, uNumSunOccluders); }

// The shadow of the figures' true shapes: on the land, on one another and on themselves. One look at the map (the
// sampler compares and blends four texels), set off by lot from pixel to pixel and frame to frame, so the edge is
// soft once the temporal pass has evened it out. (Four looks cost the Mac 0.3 ms.)
float figureShadow(vec3 pVox, vec3 n) {
    if (uFigOn <= 0.0) return 1.0;
#ifdef NO_WORLD
    const float lift = 0.9;        // a figure also shades itself: the point is asked a little off its own skin
#else
    const float lift = 0.35;
#endif
    vec3 q = (uFigMat * vec4(pVox + n * lift + gSunDir * (lift * 0.6), 1.0)).xyz;
    vec2 e = abs(q.xy - 0.5);
    float edge = max(e.x, e.y);
    if (edge >= 0.5 || q.z >= 1.0 || q.z <= 0.0) return 1.0;
    float a = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) + uTime * 7.31);
    float s = texture(uFigMap, vec3(q.xy + vec2(cos(a), sin(a)) * (uFigOn * 0.9), q.z));
    return mix(s, 1.0, smoothstep(0.42, 0.5, edge));
}

// Out of the sun a figure still darkens the land it stands on and the wall it leans against: its capsule shuts out
// a part of the sky, most of it straight under and beside the figure.
float figureContact(vec3 pVox, vec3 n) {
    float a = 1.0;
    for (int i = 0; i < uNumOccluders; ++i) {
        vec3 m = pVox - uOccluderMid[i].xyz;
        if (dot(m, m) > uOccluderMid[i].w) continue;        // nearly every pixel is far from every figure
        vec3 A = uOccluders[i].xyz, ab = uOccluderTops[i] - A;
        float r = uOccluders[i].w;
        float u = clamp(dot(pVox - A, ab) / max(dot(ab, ab), 1e-4), 0.0, 1.0);
        vec3 d = A + ab * u - pVox;
        float d2 = dot(d, d);
        if (d2 > r * r * 12.0) continue;
        float c = max(dot(n, d) * inversesqrt(max(d2, 1e-4)), 0.0);
        a *= 1.0 - 0.85 * min(r * r / max(d2, 1e-4), 1.0) * c * (1.0 - d2 / (r * r * 12.0));
    }
    return a;
}

void pickSun() {
    gSunDir = uSunDir; gSunB = false;
    if (uSunFade > 0.0 && fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) < uSunFade) { gSunDir = uSunDirB; gSunB = true; }
}

float sunVisibility(vec3 pVox, vec3 n, float sky) {
    if (dot(n, gSunDir) <= 0.0 || sky < 0.003) return 0.0;
    float vis = occluderShadow(pVox) * figureShadow(pVox, n);
    float proxy = smoothstep(0.15, 0.6, sky);
    if ((uFlags & 1) == 0) return vis * proxy;
    // variant 2: only trace shadows near the camera, blend to the sky-visibility proxy beyond
    float far = (uVariant & 2) != 0 ? smoothstep(1000.0, 1300.0, distance(pVox, uCamPos)) : 0.0;
    if (far >= 1.0) return vis * proxy;
    if (uSunMapOn != 0 && (uFlags & 4) != 0) {
        // Four map texels around the point. If they agree the answer is known. Shadow edges are either
        // blended between the texels (about one voxel wide) or resolved exactly with a real ray.
        vec3 q = pVox + n * 0.05;
        float D; vec2 tc; vec4 d;
        if (gSunB) {
            D = uSunMapParamsB.z - dot(q, gSunDir);
            tc = (vec2(dot(q, uSunMapUB), dot(q, uSunMapVB)) - uSunMapParamsB.xy) * uSunMapParamsB.w;
            vec2 off = abs(tc - uSunWindowB.xy);
            if (max(off.x, off.y) > uSunWindowB.z) return vis * proxy;
            d = textureGather(uSunMapB, tc / vec2(textureSize(uSunMapB, 0)));
        } else {
            D = uSunMapParams.z - dot(q, gSunDir);
            tc = (vec2(dot(q, uSunMapU), dot(q, uSunMapV)) - uSunMapParams.xy) * uSunMapParams.w;
            // far land lies outside the map's window: no shadows there, only the sky-visibility proxy
            vec2 off = abs(tc - uSunWindow.xy);
            if (max(off.x, off.y) > uSunWindow.z) return vis * proxy;
            d = textureGather(uSunMap, tc / vec2(textureSize(uSunMap, 0)));
        }
        float ndl = dot(n, gSunDir);
        float m = min(0.3 + 0.75 * sqrt(max(1.0 - ndl * ndl, 0.0)) / max(ndl, 0.05), 6.0);
        vec4 l4 = step(vec4(D - m), d);
        float sum = l4.x + l4.y + l4.z + l4.w;
#ifndef NO_WORLD
        if ((uFlags & 32) != 0) {
            // Soft edges: a shadow is sharp where it touches what casts it and widens with the distance from it. A
            // second look at the map, a little to one side, is averaged with the first. To which side is drawn by lot
            // for each voxel, so the edge is made of the world's own cubes and stays put when the camera moves.
            vec4 blk = 1.0 - l4;
            float nb = blk.x + blk.y + blk.z + blk.w;
            float gap = nb > 0.5 ? dot(blk, vec4(D) - d) / nb : 60.0;
            float r = clamp(gap * 0.035 * (gSunB ? uSunMapParamsB.w : uSunMapParams.w), 0.5, 4.0);
            float hsh = hash31(ivec3(floor(pVox * (gFineHit ? 2.0 : 1.0) - n * 0.5)));
            float ang = hsh * 6.2831853;
            vec2 tc2 = tc + r * vec2(cos(ang), sin(ang)) * (0.45 + 0.55 * fract(hsh * 61.7));
            vec4 d2 = gSunB ? textureGather(uSunMapB, tc2 / vec2(textureSize(uSunMapB, 0))) : textureGather(uSunMap, tc2 / vec2(textureSize(uSunMap, 0)));
            // the second look lies up to r texels away: a surface the sun grazes changes depth that fast, so its margin grows with r
            vec4 m4 = step(vec4(D - min(m * (1.0 + r), 14.0)), d2);
            vec2 f1 = fract(tc - 0.5), f2 = fract(tc2 - 0.5);
            float s1 = mix(mix(l4.w, l4.z, f1.x), mix(l4.x, l4.y, f1.x), f1.y);
            float s2 = mix(mix(m4.w, m4.z, f2.x), mix(m4.x, m4.y, f2.x), f2.y);
            gShadowPath = 1;
            return vis * mix(0.5 * (smoothstep(0.25, 0.75, s1) + s2), proxy, far);
        }
#endif
        if (sum > 3.5) { gShadowPath = 1; return vis * mix(1.0, proxy, far); }
        if (sum < 0.5) { gShadowPath = 2; return vis * mix(0.0, proxy, far); }
        if ((uFlags & 8) == 0) {
            vec2 f = fract(tc - 0.5);
            float s = mix(mix(l4.w, l4.z, f.x), mix(l4.x, l4.y, f.x), f.y);
            gShadowPath = 1;
            return vis * mix(smoothstep(0.25, 0.75, s), proxy, far);
        }
    }
#ifdef NO_WORLD
    return vis * proxy;      // creatures never trace the world: without the map they use sky visibility
#else
    gShadowPath = 3;
    Hit s;
    float lit = traceRay(pVox + n * 0.05, gSunDir, 3200.0, (uVariant & 4) != 0 ? 40 : 96, true, s) ? 0.0 : 1.0;
    return vis * mix(lit, proxy, far);
#endif
}

// The cloud layer hangs 400 m up; a cloud uv is 2.2 / 400 m. The sky looks at it from below and the ground lies
// in its shadow, so a shadow on the land is the shadow of a cloud that can be seen.
float cloudAt(vec2 uv) {
    float n = textureLod(uCloudTex, uv * 0.125, 0.0).r;
    return smoothstep(uCloud.z, uCloud.z + 0.26, n);
}
float cloudShade(vec3 pVox) {
    vec2 q = pVox.xz * 0.025 + gSunDir.xz * (400.0 / max(gSunDir.y, 0.2));
    return 1.0 - uCloud.w * cloudAt(q * 0.0055 + uCloud.xy);
}

// The highlight of one light on a surface of roughness sqrt(a) (GGX, with Schlick's fresnel), times how the light strikes it.
vec3 highlight(vec3 n, vec3 v, vec3 l, vec3 F0, float a) {
    float nl = dot(n, l);
    if (nl <= 0.0) return vec3(0.0);
    vec3 h = normalize(l + v);
    float nh = max(dot(n, h), 0.0), nv = max(dot(n, v), 1e-3), vh = clamp(dot(v, h), 0.0, 1.0);
    float a2 = a * a, dd = nh * nh * (a2 - 1.0) + 1.0;
    float D = a2 / (3.14159265 * dd * dd);
    float k = a * 0.5;
    float G = 0.25 / ((nl * (1.0 - k) + k) * (nv * (1.0 - k) + k));
    return (F0 + (1.0 - F0) * pow(1.0 - vh, 5.0)) * (D * G * nl);
}
vec3 gBlock = vec3(0.0), gGround = vec3(0.0);     // at the last shaded point: the lamps' baked light, and the sunlight the land around throws back
vec3 shadeSurface(vec3 pVox, vec3 n, vec3 albedo, vec3 emissive, float ao) {
    float sky;
    pickSun();
    vec3 block = sampleLightVolume(pVox + n * 9.0, sky);
#ifndef NO_WORLD
    // In the great caverns everything is lit by fires and windows far off, and it is the difference between a stone's
    // lit side and its dark one that shows its shape: ask again a stride out from the face.
    if (uVast.x > 0.0) { float s2; vec3 b2 = sampleLightVolume(pVox + n * 60.0, s2); block = max(b2 * 1.5 - block * 0.35, block * 0.3); }
#endif
    // Sun shadows are cast by the stored cubes. Between blades the eye sees deep into the grass, where the cubes
    // around shade everything: a blade takes the sunlight that reaches the top of the grass above it instead.
    float lift = gBlade ? 6.0 * length(gShapeN) : 0.0;
    float vis = lift > 0.0 ? sunVisibility(pVox + vec3(0.0, lift, 0.0), vec3(0.0, 1.0, 0.0), sky) : sunVisibility(pVox, n, sky);
    // a shaped blade or leaf is lit by its own facing, softened toward the cube's face and toward the sky (a meadow
    // seen as blades shows mostly their sides, and would turn dark)
    if (dot(gShapeN, gShapeN) > 0.0) n = normalize(n * 0.5 + gShapeN * 0.8 + vec3(0.0, 0.7 * length(gShapeN), 0.0));
    float ndl = max(dot(n, gSunDir), 0.0);
    if (vis > 0.0 && uCloud.w > 0.0) vis *= cloudShade(pVox);
    albedo *= 1.0 - uWeather.y * 0.38 * smoothstep(0.35, 0.8, sky);       // rain darkens what it reaches
    vec3 amb = mix(uHorizonColor, uSkyColor, n.y * 0.5 + 0.5) * sky;
#ifndef NO_WORLD
    // What faces down sees the ground, not the sky: the underside of eaves, jetties, boughs and arches takes the dim,
    // earth-coloured light the land throws up (the sunlit share of it comes with the bounce below).
    if (uUnder > 0.0) amb = mix((uHorizonColor + uSkyColor) * (0.5 * sky) * vec3(0.36, 0.31, 0.22), amb, smoothstep(-0.9, 0.15, n.y));
#endif
    // Sunlight thrown back by the land around: its colour comes from the bake, its strength from how high the sun
    // stands and how much cloud covers it. Surfaces facing down and sideways take the most.
    vec3 bounce = uBounceGain > 0.0
        ? uSunColor * gBounce * (2.2 * (0.25 + 0.75 * max(gSunDir.y, 0.0)) * (1.0 - 0.7 * uCloud.w) * (0.65 - 0.35 * n.y))
        : uSunColor * vec3(0.05, 0.06, 0.03) * sky * (0.6 - 0.4 * n.y);
    float open = ao;
#ifndef NO_WORLD
    if (uFigContact > 0.0 && uNumOccluders > 0) open *= figureContact(pVox, n);
#endif
    vec3 light = uSunColor * ndl * vis + (amb + bounce + block) * open;
    gSky = sky; gVis = vis; gBlock = block;
    gGround = uBounceGain > 0.0 ? uSunColor * gBounce * (2.2 * (0.25 + 0.75 * max(gSunDir.y, 0.0)) * (1.0 - 0.7 * uCloud.w)) : uSunColor * vec3(0.05, 0.06, 0.03) * sky;
    for (int i = 0; i < uNumLights; ++i) {
        vec3 d = uLightPos[i].xyz - pVox;
        float dist = length(d);
        float r = uLightPos[i].w;
        if (dist > r) continue;
        float att = 1.0 - dist / r;
        att = att * att / (1.0 + dist * dist * uLightCol[i].w);
        float nl = max(dot(n, d / max(dist, 1e-3)) * 0.8 + 0.2, 0.0);
#ifndef NO_WORLD
        // A torch throws shadows: one ray toward it, only where its light is worth more than a trace of the
        // surface's brightness. The ray stops a hand's breadth short of the flame, which is carried close to walls.
        if (i < uShadowLights && dist > 14.0 && att * nl * max(uLightCol[i].r, uLightCol[i].g) > 0.004) {
            bool fineHit = gFineHit, openSea = gOpenSea; ivec3 swayOff = gSwayOff, fineVoxel = gFineVoxel;
            Hit sh;
            if (traceRay(pVox + n * 0.06, d / dist, dist - 10.0, 40, true, sh)) nl *= 0.06;      // a little is left: light scattered by the room
            gFineHit = fineHit; gOpenSea = openSea; gSwayOff = swayOff; gFineVoxel = fineVoxel;
        }
        if (i < uShadowLights && dist > 14.0) nl *= 0.1 + 0.9 * occluderShadowToward(pVox, d / dist, dist - 10.0, uNumOccluders);       // and so do figures standing in its light
#endif
        light += uLightCol[i].rgb * att * nl * ao;
    }
    return albedo * light + emissive;
}

float vnoise(vec2 p) {
    ivec2 i = ivec2(floor(p));
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash31(ivec3(i, 7)), b = hash31(ivec3(i + ivec2(1, 0), 7));
    float c = hash31(ivec3(i + ivec2(0, 1), 7)), d = hash31(ivec3(i + ivec2(1, 1), 7));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

vec3 skyColor(vec3 rd) {
    float h = clamp(rd.y, 0.0, 1.0);
    vec3 c = mix(uHorizonColor * 1.45, uSkyColor * vec3(0.75, 0.9, 1.15), pow(h, 0.5));
    float s = max(dot(rd, uOrbDir), 0.0);
    c += uOrbColor * pow(s, 24.0) * 0.06;
    if (uStars > 0.0 && rd.y > 0.0) {       // stars: one to a cell of a grid laid over the dome, most cells empty
        vec3 q = rd * 190.0;
        ivec3 cell = ivec3(floor(q));
        float r = hash31(cell);
        if (r > 0.985) {
            vec3 f = fract(q) - 0.5;
            float tw = 0.75 + 0.25 * sin(uTime * (1.5 + r * 40.0) + r * 500.0);
            c += vec3(0.8, 0.85, 1.0) * uStars * tw * smoothstep(0.35, 0.05, length(f)) * (r - 0.985) * 40.0 * smoothstep(0.0, 0.15, rd.y);
        }
    }
    float disc = pow(s, 700.0) * 5.0;
    if (uStars > 0.5) disc = smoothstep(0.99955, 0.9997, s) * 9.0;      // the moon: a sharp small disc
    if (rd.y > 0.02) {
        vec2 uv = rd.xz / (rd.y + 0.12) * 2.2 + uCamPos.xz * (0.025 * 0.0055) + uCloud.xy;
        float n = textureLod(uCloudTex, uv * 0.125, 0.0).r;
        float cov = smoothstep(uCloud.z, uCloud.z + 0.26, n) * smoothstep(0.02, 0.2, rd.y);
        // thick cloud is dark underneath; the thin edges stay bright, more so toward the sun
        float body = smoothstep(uCloud.z + 0.10, uCloud.z + 0.75, n);
        vec3 cloud = mix(vec3(1.25, 1.2, 1.12), vec3(0.62, 0.68, 0.78), body * (1.0 - 0.5 * pow(s, 6.0))) * uCloudColor;
        c = mix(c, cloud, cov * 0.9);
        disc *= 1.0 - cov * 0.9;
    }
    if (uBolt.w > 0.0 && rd.y > -0.02 && rd.y < 0.44) {       // lightning: a jagged line from the cloud base to the ground
        vec2 hd = normalize(rd.xz + vec2(1e-5));
        if (dot(hd, uBolt.xz) > 0.6) {
            float k = rd.y * 30.0 + uBolt.y;
            float path = ((vnoise(vec2(k, uBolt.y)) - 0.5) * 0.11 + (vnoise(vec2(k * 3.7, uBolt.y + 3.0)) - 0.5) * 0.035) * (0.25 + rd.y * 3.0);
            float d = abs(hd.x * uBolt.z - hd.y * uBolt.x - path);
            c += vec3(2.6, 2.8, 3.6) * uBolt.w * (smoothstep(0.0032, 0.0008, d) * 7.0 + 0.004 / (d + 0.012)) * smoothstep(0.44, 0.36, rd.y);
        }
    }
    c += uOrbColor * disc;
    return c;
}

#ifndef NO_WORLD
// Water surface: ripples carried along by the current and paler water where the bed is close under
// the surface. It only prepares a normal and a colour; the lighting is the same code as for any
// other voxel, and the caller adds the sky reflection and the sun glint. Still one ray per pixel.
void waterSurface(vec3 p, vec3 n, ivec3 voxel, int flags, out vec3 wn, out vec3 albedo, out float shallow) {
    float ang = float((flags >> 4) & 7) * 0.7853982;
    vec2 fd = vec2(cos(ang), sin(ang)), sd = vec2(-fd.y, fd.x);
    vec2 a1 = p.xz - fd * uTime * 13.0, a2 = p.xz - fd * uTime * 22.0 + vec2(37.0, 11.0);
    vec2 q1 = vec2(dot(a1, fd) * 0.05, dot(a1, sd) * 0.15), q2 = vec2(dot(a2, fd) * 0.10, dot(a2, sd) * 0.31);
    float h1 = vnoise(q1), h2 = vnoise(q2);
    const float e = 0.35;
    float du = (vnoise(q1 + vec2(e, 0.0)) - h1) + 0.5 * (vnoise(q2 + vec2(e, 0.0)) - h2);
    float dv = (vnoise(q1 + vec2(0.0, e)) - h1) + 0.5 * (vnoise(q2 + vec2(0.0, e)) - h2);
    wn = n;
    shallow = 0.0;
    if (n.y > 0.5) {
        wn = normalize(vec3(-(fd.x * du + sd.x * dv) * 3.2, 1.0, -(fd.y * du + sd.y * dv) * 3.2));
        if (!gOpenSea) {
            uint b1 = voxelAt(voxel - ivec3(0, 4, 0)), b2 = voxelAt(voxel - ivec3(0, 12, 0));
            bool w1 = (int(texelFetch(uMaterials, ivec2(int(b1), 1), 0).w) & 8) != 0;
            bool w2 = (int(texelFetch(uMaterials, ivec2(int(b2), 1), 0).w) & 8) != 0;
            shallow = w1 ? (w2 ? 0.0 : 0.45) : 1.0;
        }
    }
    float foam = smoothstep(0.74, 0.92, vnoise(q2 * 1.9 + 5.0) * 0.6 + h1 * 0.4 + shallow * 0.22);
    albedo = mix(vec3(0.022, 0.085, 0.10), vec3(0.13, 0.24, 0.18), shallow) * (0.75 + 0.5 * (h1 * 0.6 + h2 * 0.4)) + foam * 0.09;
    albedo = mix(albedo, vec3(dot(albedo, vec3(0.2126, 0.7152, 0.0722))) * vec3(0.72, 0.8, 0.86), 0.7 * uMood);      // steel, not teal
}
#endif
