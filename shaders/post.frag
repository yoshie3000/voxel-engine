in vec2 vUV;
out vec4 oColor;
uniform sampler2D uScene;
uniform float uExposure;
uniform float uDamage;       // red vignette when hurt
vec3 aces(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}
void main() {
    vec3 c = texture(uScene, vUV).rgb * uExposure;
    c = aces(c);
    c = pow(c, vec3(1.0 / 2.2));
    vec2 q = vUV - 0.5;
    float v = dot(q, q);
    c *= 1.0 - 0.35 * v;
    c = mix(c, vec3(0.6, 0.02, 0.02), clamp(uDamage * v * 3.0, 0.0, 0.8));
    oColor = vec4(c, 1.0);
}
