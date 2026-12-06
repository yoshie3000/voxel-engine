// World pass: exactly one primary ray per pixel through the brick grid.
in vec2 vUV;
out vec4 oColor;
uniform mat4 uInvViewProj;
uniform mat4 uViewProj;
uniform vec3 uCamPos;        // voxels
uniform vec3 uFogColor;
uniform float uFogDensity;   // per voxel
uniform int uDebug;
uniform float uLodDist;      // voxels

float cornerAO(bool s1, bool s2, bool c) {
    if (s1 && s2) return 0.0;
    return 3.0 - float(s1) - float(s2) - float(c);
}

// Neighbour lookup for AO: stays inside the hit brick when it can (mask test, one fetch).
uint voxelNear(ivec3 v, uint bv, ivec3 bmin, uint mlo, uint mhi) {
    ivec3 l = v - bmin;
    if (bv == 0u || any(lessThan(l, ivec3(0))) || any(greaterThan(l, ivec3(7)))) return voxelAt(v);
    ivec3 c = l >> 1;
    int bit = c.x + c.y * 4 + c.z * 16;
    uint occ = bit < 32 ? (mlo >> uint(bit)) : (mhi >> uint(bit - 32));
    if ((occ & 1u) == 0u) return 0u;
    int i = l.x + l.y * 8 + l.z * 64;
    return (brickWord(bv, i >> 2) >> uint((i & 3) * 8)) & 255u;
}

// Per-voxel ambient occlusion from the eight neighbours around the hit face.
float voxelAO(ivec3 v, vec3 n, vec3 p, uint bv) {
    ivec3 ni = ivec3(n);
    ivec3 o = v + ni;
    ivec3 u, w;
    if (ni.x != 0) { u = ivec3(0, 1, 0); w = ivec3(0, 0, 1); }
    else if (ni.y != 0) { u = ivec3(1, 0, 0); w = ivec3(0, 0, 1); }
    else { u = ivec3(1, 0, 0); w = ivec3(0, 1, 0); }
    vec3 f3 = p - vec3(v);
    vec2 f = clamp(vec2(dot(f3, vec3(u)), dot(f3, vec3(w))), 0.0, 1.0);
    ivec3 bmin = (v >> 3) << 3;
    uint mlo = 0u, mhi = 0u;
    if (bv != 0u) { mlo = texelFetch(uMasks, int(bv) * 2).r; mhi = texelFetch(uMasks, int(bv) * 2 + 1).r; }
    bool up = voxelNear(o + u, bv, bmin, mlo, mhi) != 0u, un = voxelNear(o - u, bv, bmin, mlo, mhi) != 0u;
    bool wp = voxelNear(o + w, bv, bmin, mlo, mhi) != 0u, wn = voxelNear(o - w, bv, bmin, mlo, mhi) != 0u;
    bool cpp = voxelNear(o + u + w, bv, bmin, mlo, mhi) != 0u, cpn = voxelNear(o + u - w, bv, bmin, mlo, mhi) != 0u;
    bool cnp = voxelNear(o - u + w, bv, bmin, mlo, mhi) != 0u, cnn = voxelNear(o - u - w, bv, bmin, mlo, mhi) != 0u;
    float a00 = cornerAO(un, wn, cnn), a10 = cornerAO(up, wn, cpn);
    float a01 = cornerAO(un, wp, cnp), a11 = cornerAO(up, wp, cpp);
    float a = mix(mix(a00, a10, f.x), mix(a01, a11, f.x), f.y) / 3.0;
    return 0.45 + 0.55 * a;
}

void main() {
    vec2 ndc = vUV * 2.0 - 1.0;
    vec4 a = uInvViewProj * vec4(ndc, -1.0, 1.0);
    vec4 b = uInvViewProj * vec4(ndc, 1.0, 1.0);
    vec3 rd = normalize(b.xyz / b.w - a.xyz / a.w);
    vec3 ro = uCamPos;

    Hit h;
    vec3 col;
    float depth = 1.0;
    bool hit = traceRay(ro, rd, 1e9, 220, false, uLodDist, h);
    if (hit) {
        vec3 p = ro + rd * h.t;
        vec3 n = h.n;
        if (dot(n, n) < 0.5) n = -rd;
        vec3 albedo, emissive;
        materialAt(h.mat, h.voxel, albedo, emissive);
        float ao = 1.0;
        if ((uFlags & 2) != 0 && h.t < 800.0 && dot(h.n, h.n) > 0.5) ao = mix(voxelAO(h.voxel, n, p, h.brick), 1.0, smoothstep(600.0, 800.0, h.t));
        col = shadeSurface(p, n, albedo, emissive, ao);
        float fog = 1.0 - exp(-h.t * uFogDensity);
        col = mix(col, uFogColor, fog);
        vec4 clip = uViewProj * vec4(p / 40.0, 1.0);
        depth = clamp(clip.z / clip.w * 0.5 + 0.5, 0.0, 0.999999);
        if (uDebug == 2) col = n * 0.5 + 0.5;
        if (uDebug == 3) { float sky; vec3 bl = sampleLightVolume(p + n * 9.0, sky); col = bl + vec3(sky) * 0.3; }
    } else {
        col = skyColor(rd);
    }
    if (uDebug == 1) {
        float s = float(h.steps) / 128.0;
        col = vec3(s, 1.0 - abs(s - 0.5) * 2.0, 1.0 - s) * (hit ? 1.0 : 0.5);
    }
    oColor = vec4(col, 1.0);
    gl_FragDepth = depth;
}
