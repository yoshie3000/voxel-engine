// Land: smooth meshes painted with brush strokes. Colour comes per vertex from the voxel materials and is
// never shifted in hue: strokes only make it lighter or darker. The kind of surface picks how they are laid.
in vec3 vWorld;
in vec3 vObj;
in vec3 vNObj;
uniform vec4 uTint;          // rgb flash colour, a = amount (a creature that was hit)
in vec3 vN;
in float vAO;
in vec3 vCol;
flat in int vKind;
out vec4 oColor;
// Heroes, creatures and what they carry. Each kind of surface takes the light its own way, so a figure does
// not read as one flat material: steel mirrors the sky and the ground and glints, skin is lit softly with a
// broad mottle, cloth shows its weave and a sheen at the edges, leather, wood and bone sit in between.
// All of it only makes the model's own colours lighter or darker.
vec3 figure(vec3 n, vec3 p) {
    vec3 no = normalize(vNObj);
    vec4 b = strokes(vObj, no, 7.0);       // strokes a centimetre or two wide, fixed to the figure
    vec4 B = strokes(vObj, no, 1.6);       // broad patches
    vec3 vd = normalize(uCamPos - p);
    float ndv = max(dot(vd, n), 0.0);
    float ndl = dot(n, uSunDir);
    float sh = sunShadow(p + n * 0.14 + uSunDir * 0.06, 2.5);   // pushed off the surface: the land's shadow map is too coarse for a figure to shade itself
    float ao = 0.30 + 0.70 * vAO * vAO;
    float st = b.r - 0.5, pt = B.g - 0.5;
    // form: light, a half tone next to the edge of the shade, and a core shade turned away from the sun
    float edge = ndl + (b.b - 0.5) * 0.05;
    float wrap = vKind == 10 ? 0.14 : (vKind == 11 ? 0.08 : 0.0);
    float lit = smoothstep(0.02 - wrap, 0.12 + wrap * 0.5, edge) * sh;
    float half_ = smoothstep(0.30, 0.42, edge) * sh;
    float core = smoothstep(-0.75, -0.30, ndl);
    vec3 sun = uSunColor * (lit * 0.52 + half_ * 0.20);
    vec3 amb = mix(uAmbGround * 1.15, uAmbSky, n.y * 0.5 + 0.5) * ao * (0.50 + 0.50 * core);
    float v = 1.0; vec3 extra = vec3(0.0); vec3 alb = vCol;
    if (vKind == 9) {                      // metal: a dark body with the world mirrored in it and hard glints
        v = 0.95 + 0.20 * st;
        vec3 r = reflect(-vd, n);
        float up = r.y + (b.g - 0.5) * 0.22;
        float lum = dot(uSkyTop, vec3(0.3, 0.5, 0.2));
        vec3 env = mix(vec3(lum) * 0.06, uSkyTop * 0.55, smoothstep(-0.05, 0.30, up));     // dark ground below, sky above
        env += uSkyLow * 0.55 * (1.0 - smoothstep(0.0, 0.12, abs(up - 0.05)));             // the bright line of the horizon
        env *= 0.55 + 0.45 * sh;
        float fres = 0.6 + 0.4 * pow(1.0 - ndv, 3.0);
        extra = vCol * env * fres * (0.4 + 0.6 * vAO);
        vec3 h = normalize(vd + uSunDir);
        float sp = smoothstep(0.955, 0.97, dot(n, h) + (b.g - 0.5) * 0.02);
        extra += uSunColor * sp * sh * 0.45 * (0.2 + vCol);
        alb *= 0.30; amb *= 0.6;
    } else if (vKind == 10) {              // skin and hide: soft, mottled, a moist sheen
        v = 0.93 + 0.12 * st + 0.42 * pt + 0.22 * (B.a - 0.5);
        extra = vCol * uAmbSky * pow(1.0 - ndv, 3.0) * 0.55 * ao;
        vec3 h = normalize(vd + uSunDir);
        extra += (0.35 + vCol) * uSunColor * smoothstep(0.86, 0.97, dot(n, h)) * sh * 0.10;
    } else if (vKind == 11) {              // cloth, hair and fur: matte, the weave in strokes, light caught along the edges
        v = 0.84 + 0.62 * st + 0.22 * pt;
        sun *= 0.9;
        extra = vCol * (uAmbSky + uSunColor * 0.3 * sh) * pow(1.0 - ndv, 1.6) * 0.42 * ao;
    } else {                               // leather, wood, bone: waxed, a broad soft shine
        v = 0.90 + 0.34 * st + 0.26 * pt;
        vec3 h = normalize(vd + uSunDir);
        extra = (0.25 + vCol) * uSunColor * smoothstep(0.80, 0.95, dot(n, h) + (b.g - 0.5) * 0.06) * sh * 0.16;
        extra += vCol * uAmbSky * smoothstep(0.5, 0.7, pow(1.0 - ndv, 3.0)) * 0.3 * ao;
    }
    alb *= max(v, 0.3);
    vec3 col = alb * (amb + sun + pointLights(p, n)) + extra;
    // a darker turn at the outline in the shade, as a painter rounds a form
    if (vKind != 9) col *= 1.0 - 0.30 * pow(1.0 - ndv, 2.0) * (1.0 - lit);
    return mix(col, uTint.rgb, uTint.a);
}
void main() {
    vec3 n = normalize(vN);
    vec3 p = vWorld;
    if (vKind >= 8) { oColor = vec4(applyHaze(figure(n, p), p), 1.0); return; }
    vec3 no = normalize(vNObj);
    vec4 b = strokes(vObj, no, 0.85);          // strokes about 10 cm wide
    vec4 B = strokes(vObj, no, 0.19);          // patches of a metre or so
    float st = b.r - 0.5, pt = B.g - 0.5;
    float v = 1.0;                         // how much paint value varies on this kind of surface
    float gloss = 0.0;
    if (vKind == 2) v = 0.72 + 1.6 * st + 0.5 * (b.g - 0.5);                   // bark: long strong strokes up the trunk
    else if (vKind == 7) v = 0.92 + 1.1 * st + 0.7 * pt + 0.4 * (b.a - 0.5);   // meadow: dabs over broad lighter and darker patches
    else if (vKind == 6) v = 0.85 + 1.5 * st + 0.6 * (b.a - 0.5);              // far crowns: dabs
    else if (vKind == 3) v = 0.85 + 1.1 * st + 0.5 * pt;                       // rock
    else if (vKind == 4) { v = 0.95 + 0.5 * st; gloss = 1.0; }
    else v = 0.85 + 1.0 * st + 0.4 * pt;
    vec3 alb = vCol * max(v, 0.2);
    float ndl = dot(n, uSunDir);
    if (vKind == 6 || vKind == 7) ndl = ndl * 0.5 + 0.45;      // leaves and grass let light through
    // the shadow edge follows the strokes instead of the geometry
    vec3 sp = p + n * 0.04 + vec3(b.b - 0.5, 0.0, b.g - 0.5) * 0.10;
    float sh = sunShadow(sp, 2.5) * cloudShade(p) * figShadow(p + n * 0.03);
    float lit = smoothstep(-0.05, 0.40, ndl + (b.b - 0.5) * 0.35) * sh;
    lit = mix(lit, smoothstep(0.30, 0.62, lit), 0.65);
    // the vertex's fourth byte: 0 to 63 is how open the place is, above that how strongly the material glows
    float open_ = min(vAO * 2.016, 1.0), glow = max(vAO * 2.016 - 1.016, 0.0);
    float ao = 0.35 + 0.65 * open_;
    // Under a roof the sky and the sun are gone: what is left is the baked light of sconces, crystals and
    // fungi and whatever the party carries. Nothing is added, so a cave without a light is black.
    float sky;
    vec3 block = lightVolume(p + n * 0.22, sky);
    vec3 amb = (mix(uAmbGround, uAmbSky, n.y * 0.5 + 0.5) * sky + block) * ao;
    // lamplight reaches as far as the strokes carry it: its edge is broken like the sun's shadow edge
    vec3 lamp = pointLights(sp, n) * ao;
    alb *= wetDark(sky);
    vec3 col = alb * (amb + uSunColor * lit * sunGate(sky) * (0.75 + 0.25 * open_) + lamp) + vCol * glow * 5.0;
    if (vKind == 3 && sky < 0.6) col += caveSheen(p, n, b.g) * (1.0 - sky / 0.6);      // cave rock is damp: it catches the lamp
    if (gloss > 0.0) {
        vec3 vd = normalize(uCamPos - p);
        float fr = pow(1.0 - max(dot(vd, n), 0.0), 4.0);
        col = mix(col, uSkyLow * 1.2 * sky + caveSheen(p, n, b.g) * 4.0, fr * 0.7);
    }
    oColor = vec4(applyHaze(col, p), 1.0);
}
