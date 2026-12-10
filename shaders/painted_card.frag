// Leaf sprays, grass tufts and fallen leaves: cards cut out by the atlas, tinted per card.
uniform sampler2D uAtlas;
in vec3 vWorld;
in vec3 vN;
in vec3 vCol;
in vec2 vUV;
out vec4 oColor;
void main() {
    vec4 t = texture(uAtlas, vUV);
    if (t.a < 0.4) discard;
    vec3 n = normalize(vN);
    vec3 p = vWorld;
    vec4 b = texture(uBrush, p.xz * 0.9 + p.y * 0.6);
    vec3 alb = vCol * lin(t.rgb) * (0.85 + 0.5 * (b.r - 0.5));
    float sh = sunShadow(p + n * 0.05, 2.5);
    float lit = smoothstep(-0.45, 0.55, dot(n, uSunDir)) * sh;
    vec3 rd = normalize(p - uCamPos);
    // leaves seen against the sun glow
    float through = pow(max(dot(rd, uSunDir), 0.0), 3.0) * sh;
    vec3 amb = mix(uAmbGround, uAmbSky, n.y * 0.5 + 0.5) * 0.85;
    vec3 col = alb * (amb + uSunColor * (lit * 0.85 + through * 0.9) + pointLights(p, n));
    oColor = vec4(applyHaze(col, p), 1.0);
}
