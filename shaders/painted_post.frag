// Sunlit air on top of the scene, then tone mapping.
in vec2 vUV;
out vec4 oColor;
uniform sampler2D uScene;
uniform sampler2D uShafts;
uniform vec2 uRes;
uniform float uExposure, uDamage;
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    vec2 px = 1.0 / uRes;
    // Nothing here may be fixed to the screen: a wobble or canvas grain that stays put while the camera
    // moves reads as a dirty window (Josh, 2026-12-10). The brushwork lives on the surfaces.
    vec2 uv = vUV;
    vec3 c = texture(uScene, uv).rgb;
    vec2 sp = px * 4.0;
    float air = texture(uShafts, uv).r * 0.36;
    air += (texture(uShafts, uv + vec2(sp.x, sp.y)).r + texture(uShafts, uv + vec2(-sp.x, sp.y)).r + texture(uShafts, uv + vec2(sp.x, -sp.y)).r + texture(uShafts, uv + vec2(-sp.x, -sp.y)).r) * 0.16;
    c += uScatter * air;
    c *= uExposure;
    c = aces(c);
    c = pow(c, vec3(1.0 / 2.2));
    vec2 q = vUV - 0.5;
    float v = dot(q, q);
    c *= 1.0 - 0.35 * v;
    c = mix(c, vec3(0.6, 0.02, 0.02), clamp(uDamage * v * 3.0, 0.0, 0.8));
    oColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
