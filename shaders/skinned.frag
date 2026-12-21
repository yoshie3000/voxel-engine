// Skinned characters: their own painted texture, lit by the same light volume, sun shadows and lamps as the world.
in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;
in float vAO;
in vec4 vClipNow;
in vec4 vClipPrev;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oVel;
uniform sampler2D uSkinTex;
uniform sampler2D uSkinMR;     // g roughness, b metal
uniform float uHasMR;
uniform vec4 uTint;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uFigureShade;
// A lamp near a rounded body reaches a little round its sides: without this the bearer of a torch stays in the
// night's blue while the ground at its feet is warm.
vec3 lampWrap(vec3 p, vec3 n) {
    vec3 sum = vec3(0.0);
    for (int i = 0; i < uNumLights; ++i) {
        vec3 d = uLightPos[i].xyz - p;
        float dist = length(d), r = uLightPos[i].w;
        if (dist > r) continue;
        float att = 1.0 - dist / r, nl = dot(n, d / max(dist, 1e-3));
        sum += uLightCol[i].rgb * (att * att * 0.55 * (clamp((nl + 0.75) / 1.75, 0.0, 1.0) - max(nl, 0.0) * 0.6));
    }
    return sum;
}
// The highlight of one light on a surface of roughness sqrt(a) (GGX, with Schlick's fresnel), times how the light strikes it.
vec3 highlight(vec3 n, vec3 v, vec3 l, vec3 F0, float a) {
    float nl = dot(n, l);
    if (nl <= 0.0) return vec3(0.0);
    vec3 h = normalize(l + v);
    float nh = max(dot(n, h), 0.0), nv = max(dot(n, v), 1e-3), vh = max(dot(v, h), 0.0);
    float a2 = a * a, dd = nh * nh * (a2 - 1.0) + 1.0;
    float D = a2 / (3.14159265 * dd * dd);
    float k = a * 0.5;
    float G = 0.25 / ((nl * (1.0 - k) + k) * (nv * (1.0 - k) + k));
    return (F0 + (1.0 - F0) * pow(1.0 - vh, 5.0)) * (D * G * nl);
}
void main() {
    vec3 albedo = texture(uSkinTex, vUV).rgb;
    albedo = pow(albedo, vec3(2.2));
    vec4 mr = uHasMR > 0.0 ? texture(uSkinMR, vUV) : vec4(0.0, 0.8, 0.0, 0.0);
    // generated maps are timid: plate comes out about a third metal and nearly matt, so both are stretched
    float metal = smoothstep(0.14, 0.34, mr.b), rough = clamp(mr.g - 0.5 * metal, 0.32, 1.0);
    vec3 p = vWorld * 40.0;
    vec3 n = normalize(vNormal);
    if (!gl_FrontFacing) n = -n;
    vec3 v = normalize(uCamPos - p);
    vec3 col;
    if ((uVariant & 32) != 0) col = albedo * 0.6;
    else if (uFigureShade <= 0.0) {
        col = shadeSurface(p, n, albedo, vec3(0.0), 1.0);
        col += albedo * lampWrap(p, n);
    } else {
        // A figure is lit as a thing standing in the land: by the sun where no part of itself or of another figure is in
        // the way (shadeSurface asks the figures' shadow map), by the sky above, and from below by what the ground
        // throws back instead of by more sky. Where the model folds in on itself (vAO) less of all that arrives.
        float ao = vAO * vAO;
        vec3 light = shadeSurface(p, n, vec3(1.0), vec3(0.0), ao);        // all the light that falls here, before any paint
        float sky = gSky, vis = gVis;
        vec3 ground = gGround * 1.4 + uHorizonColor * (0.35 * sky), block = gBlock;
        float down = max(-n.y, 0.0);
        light = max(light + (ground * 0.5 - uHorizonColor * sky) * (ao * down), vec3(0.0));
        light += lampWrap(p, n) * ao;
        float nv = max(dot(n, v), 1e-3);
        vec3 F0 = mix(vec3(0.04), albedo, metal);
        float a = rough * rough;
        // what a surface mirrors: the sun and the lamps as highlights whose size goes by its roughness...
        vec3 spec = uSunColor * (vis * highlight(n, v, gSunDir, F0, a));
        vec3 lampGlow = vec3(0.0);
        for (int i = 0; i < uNumLights; ++i) {
            vec3 d = uLightPos[i].xyz - p;
            float dist = length(d), r = uLightPos[i].w;
            if (dist > r) continue;
            float att = 1.0 - dist / r;
            att = att * att / (1.0 + dist * dist * uLightCol[i].w);
            spec += uLightCol[i].rgb * (att * highlight(n, v, d / max(dist, 1e-3), F0, a));
            float tw = dot(n, d / max(dist, 1e-3)) * 0.5 + 0.5;
            lampGlow += uLightCol[i].rgb * (att * tw * tw);
        }
        spec *= ao / (1.0 + 0.4 * max(spec.r, max(spec.g, spec.b)));       // a highlight is bright, not a white hole in the picture
        // ... and everything else around it: sky above, the lit ground below, lamp light where there is no sky. The
        // rougher, the more the two halves run together.
        vec3 rr = reflect(-v, n);
        vec3 up = mix(uHorizonColor * 1.45, uSkyColor * vec3(0.75, 0.9, 1.15), sqrt(clamp(rr.y, 0.0, 1.0)));      // the sky as it is drawn (skyColor), without clouds
        vec3 env = mix(ground, up, smoothstep(-0.15 - 0.6 * rough, 0.15 + 0.6 * rough, rr.y)) * sky;
        env = mix(env, vec3(dot(env, vec3(0.3, 0.5, 0.2))), 0.85 * metal);
        // (and whatever a torch or a lamp lights up around the figure shows in it too: the ground and walls it makes warm)
        env += block * 0.55 + lampGlow * 0.12;      // (plate is painted pale and steel is grey: fully tinted by a night sky the whole suit turns blue)
        // (how much of it a surface throws back at this angle: Karis' fit of the split sum)
        vec4 rq = rough * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
        vec2 ab = vec2(-1.04, 1.04) * (min(rq.x * rq.x, exp2(-9.28 * nv)) * rq.x + rq.y) + rq.zw;
        float specOpen = clamp(ao * ao + 0.25 * nv, 0.0, 1.0) * ao;
        col = albedo * (1.0 - metal) * light + spec + env * (F0 * ab.x + ab.y) * specOpen;
    }
    col = mix(col, uTint.rgb, uTint.a);
    float fog = 1.0 - exp(-length(p - uCamPos) * uFogDensity);
    oColor = vec4(mix(col, uFogColor, fog), 1.0);
    oVel = vec4(vClipPrev.w > 1e-4 ? (vClipNow.xy / vClipNow.w - vClipPrev.xy / vClipPrev.w) * 0.5 : vec2(8.0), -vClipPrev.w, -vClipNow.w);
}
