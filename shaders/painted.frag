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
// Heroes, creatures and what they carry: smooth forms in flat tones with a soft painted edge between light
// and shade, a second lighter tone toward the sun, a rim of sky light, and a hard glint on metal.
vec3 figure(vec3 n, vec3 p) {
    vec3 no = normalize(vNObj);
    vec4 b = strokes(vObj, no, 7.0);       // strokes a centimetre or two wide, fixed to the figure
    vec4 B = strokes(vObj, no, 1.6);
    float v = 0.97 + 0.20 * (b.r - 0.5) + 0.14 * (B.g - 0.5);
    vec3 alb = vCol * v;
    float ndl = dot(n, uSunDir);
    float sh = sunShadow(p + n * 0.05, 2.0);
    float edge = ndl + (b.b - 0.5) * 0.10 + (vAO - 0.7) * 0.25;
    float lit = smoothstep(0.02, 0.12, edge) * sh;
    float hi = smoothstep(0.62, 0.70, edge) * sh;
    float ao = 0.45 + 0.55 * vAO;
    vec3 amb = mix(uAmbGround, uAmbSky, n.y * 0.5 + 0.5) * ao;
    if (vKind == 9) alb *= 0.8;
    vec3 col = alb * (amb + uSunColor * (lit * 0.66 + hi * 0.14) + pointLights(p, n));
    vec3 vd = normalize(uCamPos - p);
    float rim = pow(1.0 - max(dot(vd, n), 0.0), 3.0) * smoothstep(-0.3, 0.5, n.y + ndl * 0.5);
    col += alb * uAmbSky * smoothstep(0.45, 0.6, rim) * 0.6 * ao;
    if (vKind == 9) {
        vec3 h = normalize(vd + uSunDir);
        float sp = smoothstep(0.90, 0.94, dot(n, h) + (b.g - 0.5) * 0.04);
        col += uSunColor * sp * sh * 0.30 * (0.3 + vCol);
    }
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
    float sh = sunShadow(sp, 2.5) * figShadow(p + n * 0.03);
    float lit = smoothstep(-0.05, 0.40, ndl + (b.b - 0.5) * 0.35) * sh;
    lit = mix(lit, smoothstep(0.30, 0.62, lit), 0.65);
    float ao = 0.35 + 0.65 * vAO;
    vec3 amb = mix(uAmbGround, uAmbSky, n.y * 0.5 + 0.5) * ao;
    vec3 col = alb * (amb + uSunColor * lit * (0.75 + 0.25 * vAO) + pointLights(p, n));
    if (gloss > 0.0) {
        vec3 vd = normalize(uCamPos - p);
        float fr = pow(1.0 - max(dot(vd, n), 0.0), 4.0);
        col = mix(col, uSkyLow * 1.2, fr * 0.7);
    }
    oColor = vec4(applyHaze(col, p), 1.0);
}
