// Screen pass, between the drawn frame and the temporal pass. Two things the one-ray-per-pixel world pass cannot
// know are read off the finished picture and its depths:
//  - soft shading where large shapes meet (a cart against a wall, a figure in a doorway, the foot of a tower):
//    how much of the half-space in front of each point is taken up by what stands within half a metre of it;
//  - mirror images in wet streets, water and window panes: a march along the mirrored line of sight through the
//    picture itself, so lamps, lit windows, walls and figures show where the world pass could only put the sky.
// The world pass leaves in alpha how much of a pixel is mirror (1 less that share).
in vec2 vUV;
out vec4 oColor;
uniform sampler2D uColor;
uniform sampler2D uDepth;
uniform mat4 uInvViewProj;   // to metres from the camera (the camera's position is left out: see Renderer::drawScene)
uniform mat4 uViewProj;      // and back
uniform vec2 uTexel;
uniform float uFocal;        // projection scale (y)
uniform float uAspect;
uniform float uTime;
uniform float uAO;           // 0: no soft shading. Else its strength
uniform float uMirror;       // 0: no mirror images

vec3 posAt(vec2 uv, float d) {
    vec4 q = uInvViewProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    return q.xyz / q.w;
}
vec3 posAt(vec2 uv) { return posAt(uv, textureLod(uDepth, uv, 0.0).r); }

void main() {
    vec4 c = texelFetch(uColor, ivec2(gl_FragCoord.xy), 0);
    float d = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
    bool figure = c.a > 1.5;        // figures mark themselves: they carry their own crease shading, and their plates are no flat walls
    float k = uMirror > 0.0 ? clamp(1.0 - c.a, 0.0, 1.0) : 0.0;
    if (d >= 0.9999985) { oColor = vec4(c.rgb, 1.0); return; }      // sky
    vec3 p = posAt(vUV, d);
    float dist = length(p);
    float aoFade = figure ? 0.0 : uAO * (1.0 - smoothstep(20.0, 30.0, dist));
    if (aoFade <= 0.0 && k < 0.03) { oColor = vec4(c.rgb, 1.0); return; }

    // the way the surface faces, from the depths beside it (on each axis the neighbour that lies on the same surface)
    // (taken a hand's breadth apart, so the sides of single cobbles and cubes do not count as walls)
    vec2 o = uTexel * clamp(0.07 * uFocal * 0.5 / (dist * uTexel.y), 1.0, 10.0);
    vec3 pl = posAt(vUV - vec2(o.x, 0.0)), pr = posAt(vUV + vec2(o.x, 0.0));
    vec3 pd = posAt(vUV - vec2(0.0, o.y)), pu = posAt(vUV + vec2(0.0, o.y));
    vec3 dx = abs(dot(pl - p, p)) < abs(dot(pr - p, p)) ? p - pl : pr - p;
    vec3 dy = abs(dot(pd - p, p)) < abs(dot(pu - p, p)) ? p - pd : pu - p;
    vec3 n = normalize(cross(dx, dy));
    if (dot(n, p) > 0.0) n = -n;
    float j = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) + uTime * 7.0);

    vec3 col = c.rgb;
    if (aoFade > 0.0) {
        const float R = 0.9;           // metres
        float rad = min(R * uFocal * 0.5 / dist, 0.09);       // on the screen (uv, by height)
        float occ = 0.0;
        if (rad > 2.0 * uTexel.y) {
            for (int i = 0; i < 5; ++i) {
                float ang = (j + float(i) * 0.381966) * 6.2831853;
                float r = rad * sqrt((float(i) + 0.5 + 0.5 * j) / 5.0);
                vec2 uv = vUV + vec2(cos(ang) / uAspect, sin(ang)) * r;
                vec3 v = posAt(uv) - p;
                float l = length(v);
                // what rises in front of the surface, weighed by how near it is; the surface's own roughness
                // (2.5 cm cubes, cobbles, grass) is too near to count: the world pass shades that already
                occ += max(dot(n, v) / max(l, 1e-3) - 0.3, 0.0) * smoothstep(0.15, 0.45, l) * (1.0 - smoothstep(R * 0.7, R * 1.6, l));
            }
            occ = clamp(occ / 5.0 * 4.6, 0.0, 1.0);
        }
        col *= 1.0 - aoFade * 0.55 * occ;
    }
    if (k >= 0.03) {
        vec3 v = p / dist;
        vec3 r = reflect(v, n);
        vec3 hitCol = vec3(0.0);
        float w = 0.0;
        float t = 0.10 + 0.08 * j, st = 0.10;
        vec2 huv = vec2(0.0);
        for (int i = 0; i < 16; ++i) {
            t += st; st *= 1.34;
            vec3 q = p + r * t;
            vec4 cl = uViewProj * vec4(q, 1.0);
            if (cl.w <= 0.05) break;
            vec2 uv = cl.xy / cl.w * 0.5 + 0.5;
            if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) break;
            float sd = textureLod(uDepth, uv, 0.0).r;
            if (sd >= 0.9999985) continue;
            float sl = length(posAt(uv, sd)), ql = length(q);
            if (ql > sl + 0.03 && ql < sl + 0.25 + 0.35 * st) {
                vec2 e = min(uv, 1.0 - uv);
                w = smoothstep(0.0, 0.06, min(e.x, e.y)) * (1.0 - smoothstep(14.0, 24.0, t));
                huv = uv;
                break;
            }
        }
        if (w > 0.0) col = mix(col, textureLod(uColor, huv, 0.0).rgb, k * w);
    }
    oColor = vec4(col, 1.0);
}
