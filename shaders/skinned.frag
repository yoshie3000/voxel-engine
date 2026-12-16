// Skinned characters: their own painted texture, lit by the same light volume, sun shadows and lamps as the world
// and the voxel figures (entity.frag).
in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;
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
void main() {
    vec3 albedo = texture(uSkinTex, vUV).rgb;
    albedo = pow(albedo, vec3(2.2));
    vec4 mr = uHasMR > 0.0 ? texture(uSkinMR, vUV) : vec4(0.0, 0.8, 0.0, 0.0);
    // generated maps are timid: plate comes out about a third metal and nearly matt, so both are stretched
    float metal = smoothstep(0.14, 0.34, mr.b), rough = clamp(mr.g - 0.5 * metal, 0.05, 1.0);
    vec3 p = vWorld * 40.0;
    vec3 n = normalize(vNormal);
    if (!gl_FrontFacing) n = -n;
    vec3 v = normalize(uCamPos - p);
    vec3 col = (uVariant & 32) != 0 ? albedo * 0.6 : shadeSurface(p, n, albedo, vec3(0.0), 1.0);
    if ((uVariant & 32) == 0) {
        // A lamp near a rounded body reaches a little round its sides: without this the bearer of a torch stays in the
        // night's blue while the ground at its feet is warm.
        for (int i = 0; i < uNumLights; ++i) {
            vec3 d = uLightPos[i].xyz - p;
            float dist = length(d), r = uLightPos[i].w;
            if (dist > r) continue;
            float att = 1.0 - dist / r, nl = dot(n, d / max(dist, 1e-3));
            col += albedo * uLightCol[i].rgb * (att * att * 0.55 * (clamp((nl + 0.75) / 1.75, 0.0, 1.0) - max(nl, 0.0) * 0.6));
        }
    }
    if (uFigureShade > 0.0 && (uVariant & 32) == 0) {
        float facing = max(dot(n, v), 0.0);
        // Metal shows the sky above and the ground below and keeps less of its own paint; the smoother, the more
        vec3 rr = reflect(-v, n);
        vec3 env = mix(uHorizonColor * 0.55, uSkyColor, smoothstep(-0.25, 0.5, rr.y)) * gSky;
        float fres = 0.35 + 0.65 * pow(1.0 - facing, 4.0);
        vec3 plain = col;
        // (plate is painted pale: lit like chalk it burns out to white, so it keeps little of its own lit paint and
        // mirrors for the rest; what it mirrors is taken most of the way to grey, or the night sky turns the whole suit blue)
        env = mix(env, vec3(dot(env, vec3(0.3, 0.5, 0.2))), 0.85);
        vec3 metalCol = col * 0.4 + albedo * env * fres * 0.62 * (1.0 - 0.4 * rough);
        float power = mix(90.0, 12.0, rough), gain = mix(1.6, 0.3, rough);
        vec3 glint = albedo * uSunColor * (gVis * gain * pow(max(dot(n, normalize(gSunDir + v)), 0.0), power));
        for (int i = 0; i < uNumLights; ++i) {
            vec3 d = uLightPos[i].xyz - p;
            float dist = length(d), r = uLightPos[i].w;
            if (dist > r) continue;
            float att = 1.0 - dist / r;
            glint += albedo * uLightCol[i].rgb * (att * att * gain * 0.6 * pow(max(dot(n, normalize(d / max(dist, 1e-3) + v)), 0.0), power));
        }
        metalCol += glint;
        float top = max(metalCol.r, max(metalCol.g, metalCol.b));
        float cap = 0.8;
        if (top > cap) metalCol *= cap / top;
        // Skin, hide, cloth and leather: sides turned a little from the sun are not cut off dark; smooth ones have a soft sheen
        float d = dot(n, gSunDir);
        vec3 soft = col + albedo * uSunColor * (0.22 * gSky * smoothstep(-0.6, 0.0, d) * (1.0 - smoothstep(0.0, 0.1, d)));
        soft += uSunColor * (gVis * 0.10 * (1.0 - rough) * pow(max(dot(n, normalize(gSunDir + v)), 0.0), 24.0));
        col = mix(soft, metalCol, metal);
        // (a narrow rim: on a smooth body the voxel figures' broad one washes whole limbs with sky colour)
        float rim = pow(1.0 - facing, 4.0) * 0.4;
        col += (albedo * 0.7 + 0.06) * mix(uHorizonColor, uSkyColor, 0.5) * (gSky * rim * 1.3);
    }
    col = mix(col, uTint.rgb, uTint.a);
    float fog = 1.0 - exp(-length(p - uCamPos) * uFogDensity);
    oColor = vec4(mix(col, uFogColor, fog), 1.0);
    oVel = vec4(vClipPrev.w > 1e-4 ? (vClipNow.xy / vClipNow.w - vClipPrev.xy / vClipPrev.w) * 0.5 : vec2(8.0), -vClipPrev.w, -vClipNow.w);
}
