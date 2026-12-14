// Temporal pass: builds the full-size picture out of this frame's rays and the pictures before it.
// The world is traced with fewer rays than the picture has pixels, each frame through pixel positions shifted by a
// fraction of a pixel (uJitter). Every output pixel keeps a running average: its history, fetched from where the
// point it shows stood on the screen in the last frame, blended with this frame's rays near it. History that no
// longer fits what the rays around the pixel show (something moved away, light changed) is pulled back to them.
in vec2 vUV;
out vec4 oColor;
uniform sampler2D uCur;      // this frame, traced size, linear light
uniform sampler2D uVel;      // screen motion since the last frame (uv)
uniform sampler2D uDepth;
uniform sampler2D uHist;     // the last output, full size
uniform vec2 uInSize;
uniform vec2 uOutSize;
uniform vec2 uJitter;        // this frame's shift, in traced pixels
uniform float uReset;        // 1: no usable history (first frame, a jump of the camera)
uniform float uBlend;        // share of a new ray that lands right on the pixel

// Colours are averaged in a compressed range so one very bright ray (a flame, the sun on water) cannot outweigh the rest.
vec3 squash(vec3 c) { return c / (1.0 + max(c.r, max(c.g, c.b))); }
vec3 unsquash(vec3 c) { return c / max(1.0 - max(c.r, max(c.g, c.b)), 1e-3); }

// Catmull-Rom from five bilinear fetches: the history keeps its sharpness through many re-samplings.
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

uniform int uQuality;        // 0: five rays around the pixel and its own motion. 1: nine rays, motion of the nearest thing among them

void main() {
    // where this pixel's point lies among this frame's rays
    vec2 inPos = vUV * uInSize + uJitter;
    ivec2 ic = ivec2(floor(inPos));
    ivec2 hi = ivec2(uInSize) - 1;
    float sharp = 3.6 * (uOutSize.x / uInSize.x) * (uOutSize.x / uInSize.x);
    vec3 sum = vec3(0.0), m1 = vec3(0.0), m2 = vec3(0.0), lo = vec3(1e9), up = vec3(-1e9);
    float wsum = 0.0, wbest = 0.0, n = 0.0;
    float dNear = 2.0; ivec2 nearAt = ic;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        if (uQuality == 0 && x != 0 && y != 0) continue;
        ivec2 q = clamp(ic + ivec2(x, y), ivec2(0), hi);
        vec3 c = squash(texelFetch(uCur, q, 0).rgb);
        vec2 d = (vec2(ic + ivec2(x, y)) + 0.5) - inPos;
        float w = exp(-sharp * dot(d, d));
        sum += c * w; wsum += w; wbest = max(wbest, w);
        m1 += c; m2 += c * c; lo = min(lo, c); up = max(up, c); n += 1.0;
        if (uQuality != 0 && (x == 0 || y == 0)) {      // edges of moving things keep their history
            float z = texelFetch(uDepth, q, 0).r;
            if (z < dNear) { dNear = z; nearAt = q; }
        }
    }
    vec3 cur = sum / wsum;
    vec2 vel = texelFetch(uVel, nearAt, 0).rg;
    vec2 prevUV = vUV - vel;
    bool lost = uReset > 0.5 || any(lessThan(prevUV, vec2(0.0))) || any(greaterThan(prevUV, vec2(1.0)));
    vec3 outc = cur;
    if (!lost) {
        vec3 h = history(prevUV);
        if (uQuality != 0) {
            vec3 mean = m1 / n, dev = sqrt(max(m2 / n - mean * mean, vec3(0.0)));
            lo = max(lo, mean - 1.25 * dev); up = min(up, mean + 1.25 * dev);
        }
        h = clamp(h, lo, up);
        // a ray that fell right on this pixel counts in full, one half a traced pixel away hardly at all;
        // fast motion on the screen takes more from the new frame, since the history there is re-sampled every frame
        float speed = length(vel * uOutSize);
        float a = uBlend * mix(0.25, 1.0, wbest) + 0.10 * clamp(speed * 0.05, 0.0, 1.0);
        outc = mix(h, cur, clamp(a, 0.0, 1.0));
    }
    oColor = vec4(unsquash(outc), 1.0);
}
