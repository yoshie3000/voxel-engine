// World pass: exactly one primary ray per pixel through the brick grid.
in vec2 vUV;
layout(location = 0) out vec4 oColor;
// For the temporal pass. rg: how far this point moved on the screen since the last frame (uv). b: how far from the
// eye it was then, a: how far it is now (meters along the view; both negative for meshes, so land and figures never pass for each other).
layout(location = 1) out vec4 oVel;
uniform mat4 uRelNow;        // this frame without the sub-pixel shift, for points given relative to the camera (meters)
uniform mat4 uRelPrev;       // the last frame, likewise (relative to this frame's camera)
uniform mat4 uInvViewProj;
uniform mat4 uViewProj;
uniform vec3 uFogColor;
uniform float uFogDensity;   // per voxel
uniform float uReflect;      // 1: water mirrors the land, trees and walls beside it (a second, short ray from water only)
uniform float uShine;        // 0: every surface is matt. 1: rain-wet ground and worked metal mirror the sky and glint
uniform float uSheen;        // 1: dry stone, slate, wood and leaves throw back sun, sky and lamps at a slant, by their material's smoothness
uniform int uFallMat;        // falling water
uniform int uWindowMat;      // the lit window pane
uniform float uGlowDay;      // 1: night, windows glow in full. Toward 0: daylight, the pane is dark glass that mirrors the sky
uniform float uShafts;       // 0: the air is lit evenly. Else: how strongly sunlit air shows against shaded air
uniform int uDebug;
uniform int uSeaMat;
uniform sampler2DArray uSurf;   // pictures of stone, three to a set (wall, floor, overhead): dungeon masonry, dwarven masonry, cave rock
uniform ivec2 uSurfMat[3];   // per set: first and last material that takes them (set 0 x < 0: none at all)
uniform float uSurfGain[9];  // per picture: brings its mean brightness to that of the plain material
uniform vec4 uCut;           // voxels: a fight seen from above looks through whatever stands higher than y within w of (x, z); w = 0: off
uniform float uViewDist;     // voxels: no land is traced beyond this, it has faded into the haze by then

float cornerAO(bool s1, bool s2, bool c) {
    if (s1 && s2) return 0.0;
    return 3.0 - float(s1) - float(s2) - float(c);
}

// Per-voxel ambient occlusion from the eight neighbours around the hit face.
float voxelAO(ivec3 v, vec3 n, vec3 p) {
    ivec3 ni = ivec3(n);
    ivec3 o = v + ni;
    ivec3 u, w;
    if (ni.x != 0) { u = ivec3(0, 1, 0); w = ivec3(0, 0, 1); }
    else if (ni.y != 0) { u = ivec3(1, 0, 0); w = ivec3(0, 0, 1); }
    else { u = ivec3(1, 0, 0); w = ivec3(0, 1, 0); }
    vec3 f3 = p - vec3(v);
    vec2 f = clamp(vec2(dot(f3, vec3(u)), dot(f3, vec3(w))), 0.0, 1.0);
    bool up = voxelAt(o + u) != 0u, un = voxelAt(o - u) != 0u;
    bool wp = voxelAt(o + w) != 0u, wn = voxelAt(o - w) != 0u;
    bool cpp = false, cpn = false, cnp = false, cnn = false;
    if ((uFlags & 16) != 0) {    // full quality also reads the four diagonal neighbours
        cpp = voxelAt(o + u + w) != 0u; cpn = voxelAt(o + u - w) != 0u;
        cnp = voxelAt(o - u + w) != 0u; cnn = voxelAt(o - u - w) != 0u;
    }
    float a00 = cornerAO(un, wn, cnn), a10 = cornerAO(up, wn, cpn);
    float a01 = cornerAO(un, wp, cnp), a11 = cornerAO(up, wp, cpp);
    float a = mix(mix(a00, a10, f.x), mix(a01, a11, f.x), f.y) / 3.0;
    return 0.45 + 0.55 * a;
}

// The same on a structure's half-size voxels.
float fineAO(ivec3 v, vec3 n, vec3 p2) {
    ivec3 ni = ivec3(n);
    ivec3 o = v + ni;
    ivec3 u, w;
    if (ni.x != 0) { u = ivec3(0, 1, 0); w = ivec3(0, 0, 1); }
    else if (ni.y != 0) { u = ivec3(1, 0, 0); w = ivec3(0, 0, 1); }
    else { u = ivec3(1, 0, 0); w = ivec3(0, 1, 0); }
    vec3 f3 = p2 - vec3(v);
    vec2 f = clamp(vec2(dot(f3, vec3(u)), dot(f3, vec3(w))), 0.0, 1.0);
    bool up = solidFine(o + u), un = solidFine(o - u), wp = solidFine(o + w), wn = solidFine(o - w);
    float a00 = cornerAO(un, wn, false), a10 = cornerAO(up, wn, false);
    float a01 = cornerAO(un, wp, false), a11 = cornerAO(up, wp, false);
    float a = mix(mix(a00, a10, f.x), mix(a01, a11, f.x), f.y) / 3.0;
    return 0.45 + 0.55 * a;
}

void main() {
    vec2 ndc = vUV * 2.0 - 1.0;
    vec4 a = uInvViewProj * vec4(ndc, -1.0, 1.0);
    vec4 b = uInvViewProj * vec4(ndc, 1.0, 1.0);
    vec3 rd = normalize(b.xyz / b.w - a.xyz / a.w);
    vec3 ro = uCamPos;
    bool cutIn = false;
    float tBase = 0.0;
    if (uCut.w > 0.0 && ro.y > uCut.y && rd.y < -1e-3) {
        float tc = (uCut.y - ro.y) / rd.y;
        vec3 q = ro + rd * tc;
        if (distance(q.xz, uCut.xz) < uCut.w) { ro = q; cutIn = true; tBase = tc; }
    }

    Hit h;
    vec3 col;
    float gMirror = 0.0;
    float depth = 1.0;
    bool hit = traceRay(ro, rd, uViewDist, (uVariant & 128) != 0 ? 110 : 220, false, h);
    if (!hit && uSeaY > 0.0 && rd.y < -1e-4 && ro.y > uSeaY) {       // past the edge of the grid the sea goes on
        h.t = (uSeaY - ro.y) / rd.y;
        vec3 sp = ro + rd * h.t;
        h.n = vec3(0.0, 1.0, 0.0); h.mat = uint(uSeaMat); h.voxel = ivec3(floor(sp - vec3(0.0, 0.5, 0.0)));
        gOpenSea = true; gFineHit = false; hit = true;
    }
    if (hit && (uVariant & 512) != 0) {          // cost experiment: traversal only, no shading
        col = h.n * 0.25 + 0.5;
        depth = 0.5;
    } else if (hit) {
        vec3 p = ro + rd * h.t;
        vec3 n = h.n;
        if (dot(n, n) < 0.5) n = -rd;
        if (dot(gSketchN, gSketchN) > 0.5) {       // far land: lit by the lie of the slope more than by the face of the 40 cm cell
            vec3 ns = normalize(n * 0.6 + normalize(gSketchN));
            if (dot(ns, rd) < -0.03) n = ns;
        }
        vec3 albedo, emissive;
        materialAt(h.mat, h.voxel, albedo, emissive);
        int mflags = gMatFlags;
        if (int(h.mat) == uFallMat) {        // falling water: streaks that run down it
            float across = p.x + p.z, run = p.y * 0.05 + uTime * 9.0;
            float st = vnoise(vec2(across * 0.55, run * 0.35)) * 0.6 + vnoise(vec2(across * 0.16, run * 0.12 + 9.0)) * 0.6;
            albedo *= 0.35 + 1.1 * st * st; emissive *= 0.3 + 1.6 * st * st;
        }
        float mgloss = gMatGloss;
        float mirror = 0.0;          // how much of this point's colour is a mirror image (kept in alpha for the screen pass)
        bool pane = int(h.mat) == uWindowMat && uGlowDay < 0.999;
        if (pane) {     // by day a window is dark glass: the candle behind it is lost against the daylight
            emissive *= uGlowDay;
            albedo = mix(vec3(0.028, 0.036, 0.048), albedo, uGlowDay);
        }
        int sset = -1;
        if (uSurfMat[0].x >= 0 && dot(h.n, h.n) > 0.5) { int hm = int(h.mat); for (int si = 0; si < 3; ++si) if (hm >= uSurfMat[si].x && hm <= uSurfMat[si].y) sset = si; }
        if (sset >= 0) {
            // dungeon masonry: a picture of the stonework by the way the face looks. A wall course is 3 m of picture,
            // floor flags likewise, the small vault stones 2 m.
            vec3 pm = p / 40.0;
            float layer = h.n.y > 0.5 ? 1.0 : (h.n.y < -0.5 ? 2.0 : 0.0);
            vec2 uv = layer > 0.5 ? pm.xz / (layer > 1.5 ? 2.0 : 3.0) : vec2(abs(h.n.x) > 0.5 ? pm.z : pm.x, -pm.y) / 3.0;
            float span = h.t * length(fwidth(rd)) / max(dot(-rd, h.n), 0.2);      // voxels under one pixel
            float lod = log2(max(span * (1024.0 / (40.0 * (layer > 1.5 ? 2.0 : 3.0))), 1.0));
            vec3 tx = textureLod(uSurf, vec3(uv, layer + float(sset * 3)), lod).rgb;
            float keep = dot(albedo, vec3(0.3333)) / max(dot(texelFetch(uMaterials, ivec2(int(h.mat), 0), 0).rgb, vec3(0.3333)), 1e-3);
            albedo = tx * tx * uSurfGain[int(layer) + sset * 3] * mix(1.0, keep, 0.5);
        }
        float ao = 1.0;
        if ((mflags & 8) == 0 && (uFlags & 2) != 0 && h.t < 640.0 && dot(h.n, h.n) > 0.5) ao = mix(gFineHit ? fineAO(gFineVoxel, n, p * 2.0) : voxelAO(h.voxel, n, p - vec3(gSwayOff)), 1.0, smoothstep(480.0, 640.0, h.t));
        ao = mix(ao, 1.0, 0.5 * length(gShapeN));      // between shaped blades and leaves more of the sky is seen than between cubes
        bool water = (mflags & 8) != 0 && (uVariant & 1) == 0;
        vec3 sn = n;
        float shallow = 0.0;
        if (water) waterSurface(p, n, h.voxel, mflags, sn, albedo, shallow);
        col = shadeSurface(p, sn, albedo, emissive, ao);
        if (pane) {
            vec3 rr = reflect(rd, n);
            float f = 0.14 + 0.86 * pow(1.0 - clamp(dot(-rd, n), 0.0, 1.0), 5.0);
            vec3 env = mix(uHorizonColor * 0.7, uSkyColor, smoothstep(-0.2, 0.5, rr.y)) * (0.35 + 0.65 * gSky);
            mirror = f * (1.0 - uGlowDay);
            col = mix(col, env, mirror);
            col += uSunColor * (gVis * (1.0 - uGlowDay) * 1.5 * pow(max(dot(rr, gSunDir), 0.0), 220.0));
        }
        if (water) {
            vec3 rr = reflect(rd, sn);
            rr.y = abs(rr.y);
            float fres = 0.03 + 0.62 * pow(1.0 - clamp(dot(-rd, sn), 0.0, 1.0), 4.0);
            vec3 skyRefl = mix(uHorizonColor * 1.45, uSkyColor * vec3(0.75, 0.9, 1.15), sqrt(clamp(rr.y, 0.0, 1.0)));
            float landFres = 0.0;
            // how much a flat sheet of water would mirror here: the land's image is weighed by this, not by the ripples,
            // so a tower's outline is not cut into stripes
            float fresFlat = 0.03 + 0.62 * pow(1.0 - clamp(dot(-rd, n), 0.0, 1.0), 4.0);
            if (uReflect > 0.0 && h.t < 3200.0 && fresFlat > 0.07) {
                // What stands beside the water shows in it: one more ray from the water, up to 80 m, lit simply
                // (sky and sun by the way the surface faces, no shadows). Where it finds nothing the sky stays.
                bool wasSea = gOpenSea;
                Hit rh;
                // (only where the water is seen at a slant, where it mirrors at all; and by a calmer surface than the
                // ripples drawn, or towers and trees break up into streaks)
                vec3 rq = reflect(rd, normalize(mix(n, sn, 0.1)));
                rq.y = abs(rq.y);
                gCoarseFrom = 40.0;          // a rough ray: beyond a metre it stops at 5 cm cells
                bool found = traceRay(p + vec3(0.0, 1.5, 0.0), rq, 1800.0, 32, false, rh);
                gCoarseFrom = -1.0;
                if (found && rh.mat != 0u) {
                    vec3 ra, re;
                    materialAt(rh.mat, rh.voxel, ra, re);
                    if ((gMatFlags & 8) == 0) {
                        vec3 rn = dot(rh.n, rh.n) < 0.5 ? -rq : rh.n;
                        // lit as the land itself is (sun, shadow and sky), so a sunlit wall shows pale in the water
                        float wSky = gSky, wVis = gVis;
                        // (the rough ray stops at the face of a 5 cm cell, which can lie inside the wall: lifted off it, or the sun's
                        // shadow test lays wavy bands over the image)
                        vec3 lit = shadeSurface(p + vec3(0.0, 1.5, 0.0) + rq * rh.t + rn * 2.5, rn, ra, re, 1.0);
                        gSky = wSky; gVis = wVis;
                        landFres = 1.0 - smoothstep(1200.0, 1800.0, rh.t);
                        float rfog = 1.0 - exp(-rh.t / 40.0 * uFogDensity);
                        lit = mix(lit, uFogColor, rfog);
                        skyRefl = mix(lit * vec3(1.6, 1.3, 1.2), skyRefl, 1.0 - landFres);   // the water's own tint follows below
                    }
                }
                gOpenSea = wasSea;
            }
            mirror = max(fres, 0.5 * landFres * smoothstep(0.07, 0.2, fresFlat)) * (1.0 - 0.5 * shallow);
            col = mix(col, skyRefl * mix(vec3(0.62, 0.78, 0.85), vec3(0.6, 0.66, 0.7), uMood) * (0.25 + 0.75 * gSky), mirror);
            col += uSunColor * pow(max(dot(rr, gSunDir), 0.0), 180.0) * gVis * 1.6;
        } else if (uShine > 0.0 && h.t < 2400.0) {
            // Wet land and worked metal answer the light by where you stand: they mirror the sky at a slant and glint
            // toward the sun and toward carried lights. Dry stone, wood and earth stay matt.
            bool metal = (mflags & 24) == 16;
            float gloss = metal ? 1.0 : uWeather.y * smoothstep(0.35, 0.8, gSky) * (0.25 + 0.75 * max(n.y, 0.0)) * ((mflags & 2) != 0 ? 0.4 : 1.0);
            gloss *= 1.0 - smoothstep(1800.0, 2400.0, h.t);
            if (gloss > 0.02) {
                vec3 nj = normalize(n + (vec3(hash31(h.voxel), hash31(h.voxel + ivec3(17, 5, 3)), hash31(h.voxel + ivec3(2, 31, 11))) - 0.5) * (metal ? 0.25 : 0.12));
                vec3 rr = reflect(rd, nj);
                float facing = clamp(dot(-rd, nj), 0.0, 1.0);
                float fres = (metal ? 0.35 : 0.04) + (metal ? 0.65 : 0.5) * pow(1.0 - facing, 4.0);
                vec3 env = mix(uHorizonColor * 0.55, uSkyColor, smoothstep(-0.25, 0.5, rr.y)) * gSky;
                vec3 tintS = metal ? albedo : vec3(1.0);
                vec3 plain = col;
                col = metal ? col * 0.55 + albedo * env * fres * 1.4 : mix(col, env, fres * gloss);
                if (!metal) mirror = fres * gloss;
                // glints by the half-way direction: at a slant they draw out into streaks toward the light, as on a wet street
                col += tintS * uSunColor * (gVis * gloss * (metal ? 2.0 : 0.8) * pow(max(dot(nj, normalize(gSunDir - rd)), 0.0), metal ? 48.0 : 90.0));
                for (int i = 0; i < uNumLights; ++i) {
                    vec3 d = uLightPos[i].xyz - p;
                    float dist = length(d), r = uLightPos[i].w;
                    if (dist > r) continue;
                    float att = 1.0 - dist / r;
                    col += tintS * uLightCol[i].rgb * (att * gloss * (metal ? 1.6 : 0.6 * max(n.y, 0.0)) * pow(max(dot(nj, normalize(d / max(dist, 1e-3) - rd)), 0.0), metal ? 40.0 : 70.0));
                }
                float top = max(col.r, max(col.g, col.b)), pm = max(plain.r, max(plain.g, plain.b)), cap = metal ? max(pm, 0.9) : max(pm * 1.5, min(pm + 0.2, 0.9));   // wet stone gleams, it does not turn white
                if (top > cap) col *= cap / top;
            } else if (uSheen > 0.0 && mgloss > 0.03) {
                // Dry land is not chalk either. Seen at a slant, worn paving, slate and waxy leaves throw back the sky;
                // toward the sun a road or a roof shows a broad, soft highlight, and a torch lays one on flagstones.
                // Each little cube is turned a touch its own way, so the highlight is broken up as on real stone.
                float fade = 1.0 - smoothstep(1800.0, 2400.0, h.t);
                // Wear is patchy on the scale of a stride, not of a cube: here a flagstone is polished by feet, there it is
                // dull. (Turning each little cube its own way, as before, showed as speckle on dark glass and as a wash on roofs.)
                float wear = vnoise(p.xz / 22.0 + p.y / 13.0) * 0.6 + vnoise(p.xz / 7.0 - p.y / 5.0) * 0.4;
                bool glass = mgloss > 0.7;
                if (!glass) mgloss *= 0.35 + 1.3 * wear * wear;
                vec3 nj = n;
                vec3 v = -rd;
                float rgh = mix(0.78, 0.3, mgloss), a = rgh * rgh;
                float nv = max(dot(nj, v), 0.0), f5 = pow(1.0 - nv, 5.0);
                float open = ao * fade;
                vec3 rr = reflect(rd, nj);
                vec3 env = mix(uHorizonColor * 1.2, uSkyColor, clamp(rr.y, 0.0, 1.0)) * gSky + gBlock * 0.5;
                vec3 add = env * ((0.04 + (max(1.0 - rgh, 0.04) - 0.04) * f5) * (glass ? 1.0 : 0.5 * mgloss));        // (faint on stone: more of it lays a haze over every shaded street)
                if (gVis > 0.0) add += uSunColor * (gVis * highlight(nj, v, gSunDir, vec3(0.04), a));
                for (int i = 0; i < uNumLights; ++i) {
                    vec3 d = uLightPos[i].xyz - p;
                    float dist = length(d), r = uLightPos[i].w;
                    if (dist > r) continue;
                    float att = 1.0 - dist / r;
                    att = att * att / (1.0 + dist * dist * uLightCol[i].w);
                    add += uLightCol[i].rgb * (att * highlight(nj, v, d / max(dist, 1e-3), vec3(0.04), a));
                }
                add *= open;
                if (glass) mirror = (0.04 + 0.96 * f5) * fade;
                col += add / (1.0 + 0.6 * max(add.r, max(add.g, add.b)));
            }
        }
        if (cutIn && h.t < 0.75 && dot(h.n, h.n) < 0.5) col = albedo * 0.16 * (0.4 + 0.6 * max(max(uSkyColor.r, uSkyColor.g), uSkyColor.b));     // rock, masonry or a tree top sliced by the cut: its own colour, dark and flat
        float fog = 1.0 - exp(-(h.t + tBase) * uFogDensity);
        if (!gOpenSea) fog = max(fog, smoothstep(0.8, 1.0, (h.t + tBase) / uViewDist));
        if (uVast.x > 0.0) fog = 0.0;                // the air of a great cavern is laid over it below
        col = mix(col, uFogColor, fog);
        gMirror = mirror * (1.0 - fog);
        vec4 clip = uViewProj * vec4(p / 40.0, 1.0);
        depth = clamp(clip.z / clip.w * 0.5 + 0.5, 0.0, 0.999999);
        if (uDebug == 2) col = n * 0.5 + 0.5;
        if (uDebug == 4) col = gShadowPath == 3 ? vec3(1.0, 0.1, 0.1) : gShadowPath == 2 ? vec3(0.1, 0.1, 0.6) : gShadowPath == 1 ? vec3(0.2, 0.8, 0.2) : vec3(0.3);
        if (uDebug == 3) { float sky; vec3 bl = sampleLightVolume(p + n * 9.0, sky); col = bl + vec3(sky) * 0.3; }
    } else {
        col = skyColor(rd);
    }
    if (uVast.x > 0.0) {
        // Ten looks along the ray at the light that hangs in the air: fires glow into it, the far end lies in blue haze,
        // and mist gathers over the water. Where the looks fall changes every frame; the temporal pass evens that out.
        float tEnd = min(hit ? h.t + tBase : 9000.0, 9000.0);
        float j = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) + uTime * 37.0);
        float trans = 1.0, t0 = 0.0;
        vec3 air = vec3(0.0);
        for (int i = 0; i < 10; ++i) {
            float f = float(i + 1) / 10.0, t1 = tEnd * f * (0.4 + 0.6 * f), dt = t1 - t0;       // closer together near the eye
            vec3 q = (ro - rd * tBase) + rd * (t0 + dt * j);
            vec3 o = max(uVastA - q, q - uVastB);
            float in01 = 1.0 - smoothstep(-40.0, 40.0, max(o.x, max(o.y, o.z)));
            float swirl = 0.75 + 0.5 * vnoise(vec2(q.x * 0.0022 + q.y * 0.003 + uTime * 0.012, q.z * 0.0022 - q.y * 0.002 - uTime * 0.008));
            float dens = uVast.y * mix(1.6, swirl * (1.0 + uVast.w * smoothstep(uVast.z, uVast.z - 640.0, q.y)), in01);
            float s2, a = exp(-dens * dt);
            air += trans * (1.0 - a) * (sampleLightVolume(q, s2) * 0.34 + vastAmbient(q) * 0.55 * in01);
            trans *= a;
            t0 = t1;
        }
        col = col * trans + air;
        gMirror *= trans;
    }
    if (uShafts > 0.0 && uSunMapOn != 0 && (uVariant & 512) == 0) {
        // Light in the air: six looks at the sun map along the first 60 m of the view ray tell how much of that air
        // the sun reaches. Where they fall along the ray changes every frame; the temporal pass evens that out.
        float tEnd = min(hit ? h.t : 2400.0, 2400.0);
        float j = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) + uTime * 37.0);
        vec2 isz = 1.0 / vec2(textureSize(uSunMap, 0));
        float acc = 0.0;
        for (int i = 0; i < 6; ++i) {
            vec3 q = ro + rd * (tEnd * (float(i) + j) / 6.0);
            vec2 tc = (vec2(dot(q, uSunMapU), dot(q, uSunMapV)) - uSunMapParams.xy) * uSunMapParams.w;
            vec2 off = abs(tc - uSunWindow.xy);
            if (max(off.x, off.y) < uSunWindow.z) acc += step(uSunMapParams.z - dot(q, uSunDir) - 1.5, texture(uSunMap, tc * isz).r);
        }
        gSunDir = uSunDir;
        float toSun = max(dot(rd, uSunDir), 0.0);
        float air = min(1.0 - exp(-tEnd * uFogDensity * 2.5), 0.25);
        acc /= 6.0;
        // Open air and full shade stay as they are: the light shows only where lit and shaded air lie along the same line of sight.
        col += uSunColor * (uShafts * air * (acc * (1.0 - acc) * 2.0) * (0.05 + 0.95 * toSun * toSun * toSun * toSun) * (uCloud.w > 0.0 ? cloudShade(ro) : 1.0));
    }
    if (uDebug == 1) {
        float s = float(h.steps) / 128.0;
        col = vec3(s, 1.0 - abs(s - 0.5) * 2.0, 1.0 - s) * (hit ? 1.0 : 0.5);
    }
    oColor = vec4(col, 1.0 - gMirror);       // alpha: 1 less the share that is a mirror image
    gl_FragDepth = depth;
    {   // the land stands still: its motion on the screen is the camera's. The sky is taken as very far away.
        vec3 wp = hit ? ((ro - uCamPos) + rd * h.t) / 40.0 : rd * 4000.0;
        vec4 c0 = uRelNow * vec4(wp, 1.0), c1 = uRelPrev * vec4(wp, 1.0);
        oVel = vec4(c1.w > 1e-4 ? (c0.xy / c0.w - c1.xy / c1.w) * 0.5 : vec2(8.0), c1.w, c0.w);
    }
}
