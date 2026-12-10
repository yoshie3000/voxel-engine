// Land: smooth meshes painted with brush strokes. Colour comes per vertex from the voxel materials;
// the kind of surface (forest floor, bark, rock...) picks how the strokes are used.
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
    vec3 alb = vCol;
    float gloss = 0.0;
    if (vKind == 1) {
        // forest floor: dark earth under a carpet of fallen leaves, laid in patches
        float carpet = smoothstep(0.0, 0.14, pt * 0.8 + (B.a - 0.5) * 0.5 + st * 0.25 + (n.y - 0.93) * 1.5);
        vec3 leaf = mix(lin(vec3(0.86, 0.47, 0.12)), lin(vec3(0.93, 0.70, 0.20)), smoothstep(0.40, 0.65, b.a));
        leaf = mix(leaf, lin(vec3(0.72, 0.30, 0.10)), smoothstep(0.58, 0.72, B.r));
        alb = mix(vCol * (0.75 + 0.9 * st), leaf * (0.8 + 0.7 * st), carpet);
    } else if (vKind == 2) {
        // bark: long strokes up the trunk, a few warm ones
        alb = vCol * (0.75 + 1.5 * st);
        alb = mix(alb, lin(vec3(0.55, 0.38, 0.26)), smoothstep(0.60, 0.74, b.g) * 0.55);
        alb = mix(alb, lin(vec3(0.20, 0.14, 0.20)), smoothstep(0.40, 0.26, b.a) * 0.5);
    } else if (vKind == 3) {
        alb = vCol * (0.8 + 1.0 * st);
        alb = mix(alb, alb * vec3(0.8, 0.82, 1.08), smoothstep(0.45, 0.65, B.g));
        alb = mix(alb, lin(vec3(0.50, 0.44, 0.22)), smoothstep(0.62, 0.75, B.a) * smoothstep(0.3, 0.8, n.y) * 0.6);
    } else if (vKind == 4) {
        alb = vCol * (0.9 + 0.5 * st);
        gloss = 1.0;
    } else if (vKind == 5) {
        alb = vCol * (0.8 + 0.9 * st);
        alb = mix(alb, lin(vec3(0.95, 0.72, 0.22)) * (0.8 + 0.6 * st), smoothstep(0.24, 0.34, pt + st * 0.3) * 0.35);
    } else if (vKind == 6) {
        // far crowns: dabs of the leaf colours
        alb = vCol * (0.7 + 1.3 * st);
        alb = mix(alb, lin(vec3(0.98, 0.80, 0.25)), smoothstep(0.55, 0.7, b.a) * 0.6);
        alb = mix(alb, lin(vec3(0.70, 0.28, 0.10)), smoothstep(0.42, 0.28, b.g) * 0.5);
    } else {
        alb = vCol * (0.8 + 1.0 * st);
    }
    float ndl = dot(n, uSunDir);
    if (vKind == 6) ndl = ndl * 0.5 + 0.4;
    // the shadow edge follows the strokes instead of the geometry
    vec3 sp = p + n * 0.04 + vec3(b.b - 0.5, 0.0, b.g - 0.5) * 0.10;
    float sh = sunShadow(sp, 2.5);
    float lit = smoothstep(-0.05, 0.40, ndl + (b.b - 0.5) * 0.35) * sh;
    lit = mix(lit, smoothstep(0.30, 0.62, lit), 0.65);
    float ao = 0.30 + 0.70 * vAO;
    vec3 amb = mix(uAmbGround, uAmbSky, n.y * 0.5 + 0.5) * ao;
    vec3 col = alb * (amb + uSunColor * lit * (0.75 + 0.25 * vAO) + pointLights(p, n));
    if (gloss > 0.0) {
        vec3 v = normalize(uCamPos - p);
        float fr = pow(1.0 - max(dot(v, n), 0.0), 4.0);
        col = mix(col, uHaze * 1.3, fr * 0.7);
    }
    oColor = vec4(applyHaze(col, p), 1.0);
}
