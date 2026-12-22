// Characters, weapons and projectiles: rasterized voxel meshes lit by the same
// light volume and sun shadow rays as the world.
in vec3 vWorld;
in vec3 vLocal;
in float vAO;
flat in vec3 vNormalW;
in vec3 vNormalS;
flat in vec3 vNormalL;
flat in uint vMat;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oVel;       // see trace.frag
in vec4 vClipNow;
in vec4 vClipPrev;
uniform float uVoxelsPerMeter;   // 40 for 2.5 cm models, 80 for 1.25 cm
uniform vec4 uTint;          // rgb flash colour, a = amount
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uFigureShade;  // 0: plain. 1: metal mirrors and glints, soft things take wrapped light, a rim of sky light sets figures off
void main() {
    ivec3 voxel = ivec3(floor(vLocal * uVoxelsPerMeter - vNormalL * 0.5));
    vec3 albedo, emissive;
    materialAt(vMat, voxel, albedo, emissive);
    vec3 p = vWorld * 40.0;
    vec3 nLit = uFigureShade > 0.0 ? normalize(vNormalS) : vNormalW;
    vec3 col = (uVariant & 32) != 0 ? albedo * 0.6 : shadeSurface(p, nLit, albedo, emissive, 0.5 + 0.5 * vAO);
    if (uFigureShade > 0.0 && (uVariant & 32) == 0) {
        int mf = gMatFlags;
        vec3 v = normalize(uCamPos - p);
        vec3 n = nLit;
        float facing = max(dot(n, v), 0.0);
        if ((mf & 24) == 16) {
            // Metal: every little cube is turned a touch its own way (the same on the model whatever it does), so plate
            // and mail glitter as they move; it shows the sky above and the ground below, and less of its own paint.
            // (the turn is drawn by lot per 2.5 cm of the model, also on finer figures: per finest cube it was glitter)
            ivec3 cell = ivec3(floor(vLocal * 40.0 - vNormalL * 0.5));
            vec3 nj = normalize(n + (vec3(hash31(cell), hash31(cell + ivec3(17, 5, 3)), hash31(cell + ivec3(2, 31, 11))) - 0.5) * 0.3);
            vec3 rr = reflect(-v, nj);
            vec3 env = mix(uHorizonColor * 0.55, uSkyColor, smoothstep(-0.25, 0.5, rr.y)) * gSky;
            float fres = 0.35 + 0.65 * pow(1.0 - max(dot(nj, v), 0.0), 4.0);
            vec3 plain = col;
            col = col * 0.4 + albedo * env * fres * 1.35;     // lit as a rounded form the plate took more sun and read as enamel: less of its own paint
            // only some of the little plates catch the light at once: a whole limb turning to the sun must not flash white
            float lot = hash31(cell + ivec3(7, 13, 29));
            float catchL = 0.2 + 0.8 * smoothstep(0.55, 0.8, lot);
            col += albedo * uSunColor * (gVis * 1.3 * catchL * pow(max(dot(nj, normalize(gSunDir + v)), 0.0), 28.0));
            for (int i = 0; i < uNumLights; ++i) {       // and the torch beside it
                vec3 d = uLightPos[i].xyz - p;
                float dist = length(d), r = uLightPos[i].w;
                if (dist > r) continue;
                float att = 1.0 - dist / r;
                col += albedo * uLightCol[i].rgb * (att * att * 0.9 * catchL * pow(max(dot(nj, normalize(d / max(dist, 1e-3) + v)), 0.0), 32.0));
            }
            // and it never gets brighter than just under white (or than the plain plate was), so it does not glow
            float top = max(col.r, max(col.g, col.b));
            float cap = max(max(plain.r, max(plain.g, plain.b)), 0.9);
            if (top > cap) col *= cap / top;
        } else if ((mf & 40) == 32) {
            // Skin, fur and cloth: sides turned a little from the sun are not cut off dark
            float d = dot(n, gSunDir);
            col += albedo * uSunColor * (0.22 * gSky * smoothstep(-0.6, 0.0, d) * (1.0 - smoothstep(0.0, 0.1, d)));
        }
        // a rim of sky light on faces seen at a slant
        float rim = pow(1.0 - facing, 2.0);
        col += (albedo * 0.7 + 0.06) * mix(uHorizonColor, uSkyColor, 0.5) * (gSky * rim * 0.5);     // (faint: a bright edge all round cuts a figure out of the picture)
    }
    col = mix(col, uTint.rgb, uTint.a);
    float fog = 1.0 - exp(-length(p - uCamPos) * uFogDensity);
    oColor = vec4(mix(col, uFogColor, fog), 2.0);       // alpha 2: a figure (the screen pass leaves its shading alone)
    oVel = vec4(vClipPrev.w > 1e-4 ? (vClipNow.xy / vClipNow.w - vClipPrev.xy / vClipPrev.w) * 0.5 : vec2(8.0), -vClipPrev.w, -vClipNow.w);
}
