// Land: smooth meshes painted with brush strokes. Colour comes per vertex from the voxel materials and is
// never shifted in hue: strokes only make it lighter or darker. The kind of surface picks how they are laid.
in vec3 vWorld;
in vec3 vN;
in float vAO;
in vec3 vCol;
flat in int vKind;
out vec4 oColor;
void main() {
    vec3 n = normalize(vN);
    vec3 p = vWorld;
    vec4 b = strokes(p, n, 0.85);          // strokes about 10 cm wide
    vec4 B = strokes(p, n, 0.19);          // patches of a metre or so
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
    float sh = sunShadow(sp, 2.5);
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
