// The game's own sky (its colours by the hour, its sun or moon, its stars), painted: the gradient and the
// clouds are laid in broad strokes that belong to the sky dome and drift with the clouds, not to the screen.
in vec2 vUV;
out vec4 oColor;
uniform mat4 uInvViewProj;
float hash3(vec3 p) { p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
void main() {
    vec4 w = uInvViewProj * vec4(vUV * 2.0 - 1.0, 1.0, 1.0);
    vec3 rd = normalize(w.xyz / w.w - uCamPos);
    float h = clamp(rd.y, 0.0, 1.0);
    vec2 uv = rd.xz / (abs(rd.y) + 0.35);
    vec2 drift = uCloud.xy * 0.4;          // the wind carries them
    vec4 b = texture(uBrush, uv * 0.12 + drift);
    vec4 b2 = texture(uBrush, uv * 0.31 + drift * 1.7 + 0.43);
    vec3 c = mix(uSkyLow * 1.45, uSkyTop * vec3(0.75, 0.9, 1.15), pow(clamp(h + (b.g - 0.5) * 0.10, 0.0, 1.0), 0.5));
    float s = max(dot(rd, uOrbDir), 0.0);
    c += uOrbColor * pow(s, 24.0) * 0.06;
    if (uStars > 0.0 && rd.y > 0.0) {      // stars: one to a cell of a grid laid over the dome, most cells empty
        vec3 q = rd * 190.0;
        float r = hash3(floor(q));
        if (r > 0.985) {
            float tw = 0.75 + 0.25 * sin(uTime * (1.5 + r * 40.0) + r * 500.0);
            c += vec3(0.8, 0.85, 1.0) * uStars * tw * smoothstep(0.35, 0.05, length(fract(q) - 0.5)) * (r - 0.985) * 40.0 * smoothstep(0.0, 0.15, rd.y);
        }
    }
    // the disc: a dab of paint with a soft ragged edge by day, a small sharp moon by night
    float disc = smoothstep(0.99955 - 0.0006 * b2.r, 0.9998, s) * (uStars > 0.5 ? 9.0 : 5.0);
    // clouds: broad pale strokes, lit side toward the sun, in the colour the hour gives them
    float n = b.a + (b.r - 0.5) * 0.25 + (b2.g - 0.5) * 0.12;
    float lv = (uCloud.z - 0.4826) * 1.1;          // the weather moves the level at which cloud begins; 0 for fair weather
    float cov = smoothstep(0.56 + lv, 0.72 + lv, n) * smoothstep(0.03, 0.3, rd.y);
    vec3 cloud = mix(vec3(0.62, 0.68, 0.78), vec3(1.25, 1.2, 1.12), smoothstep(0.55, 0.80, n + s * 0.15 + (b2.r - 0.5) * 0.2) * clamp(1.0 + lv * 1.2, 0.0, 1.0)) * uCloudColor;
    c = mix(c, cloud, cov * 0.85);
    c += uOrbColor * disc * (1.0 - cov * 0.9);
    if (uBolt.w > 0.0 && rd.y > -0.02 && rd.y < 0.44) {       // lightning: a jagged stroke from the cloud base to the ground
        vec2 hd = normalize(rd.xz + vec2(1e-5));
        if (dot(hd, uBolt.xz) > 0.6) {
            float k = rd.y * 0.9 + uBolt.y * 0.13;
            float path = ((textureLod(uBrush, vec2(k, uBolt.y * 0.37), 0.0).g - 0.5) * 0.16 + (textureLod(uBrush, vec2(k * 3.7, uBolt.y * 0.61), 0.0).r - 0.5) * 0.04) * (0.25 + rd.y * 3.0);
            float d = abs(hd.x * uBolt.z - hd.y * uBolt.x - path);
            c += vec3(2.6, 2.8, 3.6) * uBolt.w * (smoothstep(0.0032, 0.0008, d) * 7.0 + 0.004 / (d + 0.012)) * smoothstep(0.44, 0.36, rd.y);
        }
    }
    c = mix(c, uHaze, exp(-max(rd.y, 0.0) * 14.0) * 0.7);
    oColor = vec4(c, 1.0);
}
