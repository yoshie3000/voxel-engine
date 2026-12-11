// The light the air itself holds between the camera and what each pixel sees. By day a short march
// through the sun shadow map: trunks and crowns cut dark lanes into the sunlit haze, which is what reads
// as shafts of light. The march also asks the baked light how much sky reaches each step, so no daylight
// hangs in a cave. Every carried light (torch, lantern, spell, fire) adds its own glow in the air around it.
in vec2 vUV;
out vec4 oColor;
uniform sampler2D uDepth;
uniform mat4 uInvViewProj;
void main() {
    float d = texture(uDepth, vUV).r;
    vec4 w = uInvViewProj * vec4(vUV * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    vec3 e = w.xyz / w.w - uCamPos;
    float Lfull = length(e), L = min(Lfull, 90.0);
    vec3 rd = e / max(Lfull, 1e-4);
    const int N = 32;
    float sum = 0.0, sky = 1.0;      // no per-pixel jitter: a pattern fixed to the screen shows when the camera moves
    for (int i = 0; i < N; ++i) {
        float t = (float(i) + 0.5) / float(N) * L;
        vec3 p = uCamPos + rd * t;
        if ((i & 3) == 0) sky = sunGate(skyAt(p));
        // the mist near the ground holds more light than the air above it
        float thick = 1.0 + uMist.z * exp(-clamp((p.y - uMist.x) * uMist.y, -1.0, 30.0));
        sum += sunShadow1(p) * sky * thick * exp(-t * uHazeDensity);
    }
    // integral of density * visibility * transmittance along the ray
    float air = sum / float(N) * L * uHazeDensity;
    vec3 c = uScatter * air * sunPhase(rd);
    // lamps: light scattered toward the eye from a point source falls off as 1 / distance^2; along a
    // straight line that has a closed form
    float Lg = min(Lfull, 60.0);
    for (int i = 0; i < uNumLights; ++i) {
        vec3 q = uLightPos[i].xyz - uCamPos;
        float t0 = dot(q, rd), r = uLightPos[i].w;
        float h = sqrt(max(dot(q, q) - t0 * t0, 0.0)) + 0.12;
        if (h > r) continue;
        float g = (atan((Lg - t0) / h) - atan(-t0 / h)) / h;
        float reach = 1.0 - h / r;
        c += uLightCol[i].rgb * g * reach * reach * reach * min(uHazeDensity, 0.03) * 0.10;
    }
    oColor = vec4(c, 1.0);
}
