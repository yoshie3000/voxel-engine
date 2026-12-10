// Sunlit air on top of the scene, a slight wobble so edges look laid down by a brush, tone and canvas.
in vec2 vUV;
out vec4 oColor;
uniform sampler2D uScene;
uniform sampler2D uShafts;
uniform vec2 uRes;
uniform float uExposure, uDamage;
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    vec2 px = 1.0 / uRes;
    vec4 bn = texture(uBrush, vUV * uRes / 512.0 * 0.55);
    vec2 uv = vUV + (bn.rb - 0.5) * px * (uRes.y / 360.0) * 1.6;
    vec3 c = texture(uScene, uv).rgb;
    vec2 sp = px * 4.0;
    float air = texture(uShafts, uv).r * 0.36;
    air += (texture(uShafts, uv + vec2(sp.x, sp.y)).r + texture(uShafts, uv + vec2(-sp.x, sp.y)).r + texture(uShafts, uv + vec2(sp.x, -sp.y)).r + texture(uShafts, uv + vec2(-sp.x, -sp.y)).r) * 0.16;
    c += uScatter * air;
    c *= uExposure;
    c = aces(c);
    c = pow(c, vec3(1.0 / 2.2));
    float l = dot(c, vec3(0.3, 0.6, 0.1));
    c = mix(vec3(l), c, 1.10);
    c += vec3(0.020, 0.004, 0.030) * (1.0 - l);          // shadows lean violet
    c *= 0.965 + 0.07 * bn.g;                              // canvas
    vec2 q = vUV - 0.5;
    float v = dot(q, q);
    c *= 1.0 - 0.30 * v;
    c = mix(c, vec3(0.6, 0.02, 0.02), clamp(uDamage * v * 3.0, 0.0, 0.8));
    oColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
