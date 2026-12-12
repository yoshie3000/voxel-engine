in vec2 vQ;
in vec3 vWorld;
in float vRand;
in float vFade;
out vec4 oColor;
void main() {
    float d = dot(vQ, vQ);
    if (d > 1.0) discard;
    float sky;
    vec3 block = lightVolume(vWorld, sky);
    vec3 lightIn = uSunColor * sunShadow1(vWorld) * sunGate(sky) * sunPhase(normalize(vWorld - uCamPos)) * 0.5 + block * 0.5 + pointLights(vWorld, normalize(uCamPos - vWorld)) * 1.5;
    vec3 c = lightIn * 0.10 * (1.0 - d);
    if (vRand > 0.93) {
        // fireflies: only under the night sky, each blinking in its own time
        float on = uStars * smoothstep(0.5, 0.9, sky) * smoothstep(0.55, 0.95, sin(uTime * (0.8 + vRand * 9.0) + vRand * 700.0));
        c = c * 0.15 + vec3(0.85, 1.0, 0.35) * on * exp(-d * 3.0) * 1.6;
    }
    oColor = vec4(c * vFade, 1.0);       // added to the picture
}
