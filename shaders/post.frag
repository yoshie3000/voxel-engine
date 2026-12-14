in vec2 vUV;
out vec4 oColor;
uniform sampler2D uScene;
uniform float uExposure;
uniform float uDamage;       // red vignette when hurt
uniform float uMood;         // 1 = the gothic grade, 0 = none
uniform vec2 uTexel;         // one pixel of uScene
uniform sampler2D uBloomTex;
uniform float uBloom;        // 0: no glow
uniform float uSharpen;      // 0: none. Restores the edge contrast the temporal pass takes
vec3 aces(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}
void main() {
    vec3 glow = uBloom > 0.0 ? texture(uBloomTex, vUV).rgb * uBloom : vec3(0.0);
    vec3 c = texture(uScene, vUV).rgb * uExposure;
    c = aces(c);
    if (uSharpen > 0.0) {       // on tone-mapped values, and never beyond the neighbours' range: no halos
        vec3 n0 = aces(texture(uScene, vUV + vec2(uTexel.x, 0.0)).rgb * uExposure), n1 = aces(texture(uScene, vUV - vec2(uTexel.x, 0.0)).rgb * uExposure);
        vec3 n2 = aces(texture(uScene, vUV + vec2(0.0, uTexel.y)).rgb * uExposure), n3 = aces(texture(uScene, vUV - vec2(0.0, uTexel.y)).rgb * uExposure);
        vec3 lo = min(c, min(min(n0, n1), min(n2, n3))), hi = max(c, max(max(n0, n1), max(n2, n3)));
        c = clamp(c + uSharpen * (4.0 * c - n0 - n1 - n2 - n3), lo, hi);
    }
    c = 1.0 - (1.0 - c) * (1.0 - aces(glow));       // the glow is laid over the picture like light over light: it cannot darken or clip
    c = pow(c, vec3(1.0 / 2.2));
    {   // the gothic grade: less colour, cold shadows under warm lights, a harder curve
        float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
        vec3 g = mix(vec3(l), c, 0.80);
        g *= mix(vec3(0.90, 0.97, 1.07), vec3(1.05, 1.0, 0.92), smoothstep(0.12, 0.7, l));
        g = mix(g, g * g * (3.0 - 2.0 * g), 0.22 * smoothstep(0.0, 0.25, l));    // the curve leaves the deepest shadows alone
        c = mix(c, g, uMood);
    }
    vec2 q = vUV - 0.5;
    float v = dot(q, q);
    c *= 1.0 - 0.35 * v;
    c = mix(c, vec3(0.6, 0.02, 0.02), clamp(uDamage * v * 3.0, 0.0, 0.8));
    oColor = vec4(c, 1.0);
}
