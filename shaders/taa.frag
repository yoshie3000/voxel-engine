// Temporal pass: builds the full-size picture out of this frame's rays and the pictures before it.
// The world is traced with fewer rays than the picture has pixels, each frame through pixel positions shifted by a
// fraction of a pixel (uJitter). Every output pixel keeps a running average: its history, fetched from where the
// point it shows stood on the screen in the last frame, blended with the ray of this frame nearest to it.
//
// When is the history still true? Colour alone cannot tell: a bar thinner than a pixel is missed by most frames'
// rays, and a pass that pulls the history toward the rays around it wears such a bar away. So the history also keeps
// how far from the eye its point was (alpha; negative for meshes). The history holds if a ray near the pixel hits
// something that was at that distance in the last frame, or if what it shows is land (which never moves) and the
// camera has not moved far enough for the land in front to slide off what is behind. Only where it does not hold
// (a figure walked on, the camera moved past a corner, rain) is it pulled to the rays of this frame.
// Every texture fetch here costs: on the M4 about 0.1 ms each at 2560x1440.
in vec2 vUV;
out vec4 oColor;
uniform sampler2D uCur;      // this frame, traced size, linear light
uniform sampler2D uVel;      // rg motion (uv), b distance last frame, a distance now; see trace.frag
uniform sampler2D uHist;     // the last output, full size; a: distance
uniform vec2 uInSize;
uniform vec2 uOutSize;
uniform vec2 uJitter;        // this frame's shift, in traced pixels
uniform float uReset;        // 1: no usable history (first frame, a jump of the camera)
uniform float uBlend;        // share of a new ray that lands right on the pixel
uniform float uParallax;     // camera travel since the last frame (m) times the focal length in output pixels

// Colours are averaged in a compressed range so one very bright ray (a flame, the sun on water) cannot outweigh the rest.
vec3 squash(vec3 c) { return c / (1.0 + max(c.r, max(c.g, c.b))); }
vec3 unsquash(vec3 c) { return c / max(1.0 - max(c.r, max(c.g, c.b)), 1e-3); }

#ifdef HIST_SHARP
// Catmull-Rom from five bilinear fetches: the history keeps its sharpness through many re-samplings while the camera moves.
vec3 history(vec2 uv) {
    vec2 pos = uv * uOutSize;
    vec2 c = floor(pos - 0.5) + 0.5;
    vec2 f = pos - c;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 t0 = (c - 1.0) / uOutSize, t3 = (c + 2.0) / uOutSize, t12 = (c + w2 / w12) / uOutSize;
    vec4 s = vec4(squash(texture(uHist, vec2(t12.x, t0.y)).rgb), 1.0) * (w12.x * w0.y)
           + vec4(squash(texture(uHist, vec2(t0.x, t12.y)).rgb), 1.0) * (w0.x * w12.y)
           + vec4(squash(texture(uHist, vec2(t12.x, t12.y)).rgb), 1.0) * (w12.x * w12.y)
           + vec4(squash(texture(uHist, vec2(t3.x, t12.y)).rgb), 1.0) * (w3.x * w12.y)
           + vec4(squash(texture(uHist, vec2(t12.x, t3.y)).rgb), 1.0) * (w12.x * w3.y);
    return max(s.rgb / s.a, vec3(0.0));
}
#else
vec3 history(vec2 uv) { return squash(texture(uHist, uv).rgb); }
#endif

void main() {
    // the ray of this frame nearest to this pixel's point
    vec2 inPos = vUV * uInSize + uJitter;
    ivec2 top = ivec2(uInSize) - 1;
    ivec2 ic = clamp(ivec2(floor(inPos)), ivec2(0), top);
    vec2 d = (vec2(ic) + 0.5) - inPos;
    float ratio = uOutSize.x / uInSize.x;
    float near = exp(-3.6 * ratio * ratio * dot(d, d));        // 1: the ray fell right on the pixel
    vec3 cur = squash(texelFetch(uCur, ic, 0).rgb);
    vec4 mv = texelFetch(uVel, ic, 0);
    bool changing = mv.b > 50000.0;                            // rain, sparks, flames: new every frame
    vec2 prevUV = vUV - mv.rg;
    if (uReset > 0.5 || any(lessThan(prevUV, vec2(0.0))) || any(greaterThan(prevUV, vec2(1.0)))) {
        oColor = vec4(unsquash(cur), mv.a);
        return;
    }
    vec3 h = history(prevUV);
    float hw = texelFetch(uHist, ivec2(prevUV * uOutSize), 0).a;
    // The four rays around the point: was any of them, in the last frame, where the history's point was? On a surface
    // seen at a slant the four differ a good deal and the history's point lies somewhere between them, so it holds
    // if it is within the range of those of its own kind (land or mesh).
    vec4 pw = textureGather(uVel, inPos / uInSize, 2);
    float tol = 0.02 * abs(hw) + 0.02;
    vec4 same = step(0.0, pw * hw) * step(abs(pw), vec4(50000.0));
    float ah = abs(hw);
    vec4 aw = abs(pw);
    float wmin = min(min(mix(1e9, aw.x, same.x), mix(1e9, aw.y, same.y)), min(mix(1e9, aw.z, same.z), mix(1e9, aw.w, same.w)));
    float wmax = max(max(aw.x * same.x, aw.y * same.y), max(aw.z * same.z, aw.w * same.w));
    bool holds = ah > wmin - tol && ah < wmax + tol;
    if (!holds && hw > 0.0 && mv.a > 0.0) {
        // land that no ray hit this frame, with land behind it: it is still there unless the camera's travel made
        // it slide by half a pixel or more against what is behind
        vec4 gap = abs(vec4(1.0 / hw) - 1.0 / max(aw, vec4(0.05)));
        holds = uParallax * min(min(gap.x, gap.y), min(gap.z, gap.w)) < 0.5;
    }
    // While the point moves across the screen its history is re-sampled every frame, which softens it a little each
    // time and lets colour creep sideways along edges. It then takes at least a fair share of every new ray and is
    // kept within the colours of the rays around it. At rest neither is needed, and thin things stay.
    // (Any motion counts, however slow: a camera drifting a hundredth of a pixel a frame re-samples just the same.)
    float moving = step(0.002, length(mv.rg * uOutSize));
    float a = uBlend * mix(mix(0.1, 1.0, near), max(mix(0.1, 1.0, near), 0.75), moving);
    float depth = mv.a;
    if (!holds) {                // what the history shows is gone from here: start again from this frame's rays,
        a = 1.0;                 // blended between the four around the point so no blocks or teeth show at the traced size
        cur = squash(texture(uCur, inPos / uInSize).rgb);
    }
    else {
        if (moving > 0.0 || changing) {
            vec3 lo = cur, up = cur;
            vec3 c;
            c = squash(texelFetch(uCur, clamp(ic + ivec2(1, 0), ivec2(0), top), 0).rgb); lo = min(lo, c); up = max(up, c);
            c = squash(texelFetch(uCur, clamp(ic - ivec2(1, 0), ivec2(0), top), 0).rgb); lo = min(lo, c); up = max(up, c);
            c = squash(texelFetch(uCur, clamp(ic + ivec2(0, 1), ivec2(0), top), 0).rgb); lo = min(lo, c); up = max(up, c);
            c = squash(texelFetch(uCur, clamp(ic - ivec2(0, 1), ivec2(0), top), 0).rgb); lo = min(lo, c); up = max(up, c);
            h = clamp(h, lo, up);
        }
        if (changing) a = max(a, 0.5);
        // a pixel that holds any of a mesh's colour counts as mesh: when the mesh has gone, so has that colour
        if (hw < 0.0 && mv.a > 0.0) depth = hw;
    }
    oColor = vec4(unsquash(mix(h, cur, a)), depth);
}
