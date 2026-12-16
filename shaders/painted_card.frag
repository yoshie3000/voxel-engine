// Leaf sprays, grass tufts and fallen leaves: cards cut out by the atlas, tinted per card.
uniform sampler2D uAtlas;
in vec3 vWorld;
in vec3 vN;
in vec3 vCol;
in vec2 vUV;
in float vDeep;
out vec4 oColor;
void main() {
    vec4 t = texture(uAtlas, vUV);
    if (t.a < 0.4) discard;
    vec3 n = normalize(vN);
    vec3 p = vWorld;
    vec4 b = texture(uBrush, p.xz * 0.9 + p.y * 0.6);
    vec3 alb = vCol * lin(t.rgb) * (0.85 + 0.5 * (b.r - 0.5));
    float sky;
    vec3 block = lightVolume(p, sky);
    float sh = sunShadow(p + n * 0.05, 2.5) * sunGate(sky) * cloudShade(p);
    alb *= wetDark(sky);
    float lit = smoothstep(-0.6, 0.5, dot(n, uSunDir)) * sh;
    // paint the light in two tones, the edge between them broken by the strokes
    lit = mix(lit, smoothstep(0.30, 0.60, lit + (b.g - 0.5) * 0.30), 0.5);
    vec3 rd = normalize(p - uCamPos);
    // leaves seen against the sun glow
    float through = pow(max(dot(rd, uSunDir), 0.0), 3.0) * sh;
    // vDeep: how far inside its crown a spray sits; the inner ones stay in the crown's own shade
    vec3 amb = (mix(uAmbGround, uAmbSky, n.y * 0.5 + 0.5) * sky + block) * vDeep;
    vec3 col = alb * (amb + uSunColor * (lit * 0.85 + through * 0.35) * (0.45 + 0.55 * vDeep) + pointLights(p, n));
    oColor = vec4(applyHaze(col, p), 1.0);
}
