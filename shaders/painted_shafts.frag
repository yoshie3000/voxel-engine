// How much sunlit air lies between the camera and what each pixel sees: a short march through the sun
// shadow map. Trunks and crowns cut dark lanes into it, which is what reads as shafts of light.
in vec2 vUV;
out vec4 oColor;
uniform sampler2D uDepth;
uniform mat4 uInvViewProj;
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
void main() {
    float d = texture(uDepth, vUV).r;
    vec4 w = uInvViewProj * vec4(vUV * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    vec3 e = w.xyz / w.w - uCamPos;
    float L = min(length(e), 90.0);
    vec3 rd = normalize(e);
    const int N = 32;
    float j = 0.5, sum = 0.0;      // no per-pixel jitter: a pattern fixed to the screen shows when the camera moves
    for (int i = 0; i < N; ++i) {
        float t = (float(i) + j) / float(N) * L;
        sum += sunShadow1(uCamPos + rd * t) * exp(-t * uHazeDensity);
    }
    // integral of density * visibility * transmittance along the ray
    float air = sum / float(N) * L * uHazeDensity;
    oColor = vec4(air * sunPhase(rd), 0.0, 0.0, 1.0);
}
