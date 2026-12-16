// Sunlit air on top of the scene, then tone mapping.
in vec2 vUV;
out vec4 oColor;
uniform sampler2D uScene;
uniform sampler2D uShafts;
uniform vec2 uRes;
uniform float uExposure, uDamage, uMood;
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    vec2 px = 1.0 / uRes;
    // Nothing here may be fixed to the screen: a wobble or canvas grain that stays put while the camera
    // moves reads as a dirty window (Josh, 2026-12-10). The brushwork lives on the surfaces.
    vec2 uv = vUV;
    vec3 c = texture(uScene, uv).rgb;
    vec2 sp = px * 4.0;
    vec3 air = texture(uShafts, uv).rgb * 0.36;
    air += (texture(uShafts, uv + vec2(sp.x, sp.y)).rgb + texture(uShafts, uv + vec2(-sp.x, sp.y)).rgb + texture(uShafts, uv + vec2(sp.x, -sp.y)).rgb + texture(uShafts, uv + vec2(-sp.x, -sp.y)).rgb) * 0.16;
    c += air;
    c *= uExposure;
    c = aces(c);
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
    oColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
