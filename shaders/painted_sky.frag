in vec2 vUV;
out vec4 oColor;
uniform mat4 uInvViewProj;
void main() {
    vec4 w = uInvViewProj * vec4(vUV * 2.0 - 1.0, 1.0, 1.0);
    vec3 rd = normalize(w.xyz / w.w - uCamPos);
    float h = clamp(rd.y, 0.0, 1.0);
    vec2 uv = rd.xz / (abs(rd.y) + 0.35);
    vec4 b = texture(uBrush, uv * 0.12);
    vec3 c = mix(uSkyLow * 1.45, uSkyTop * vec3(0.75, 0.9, 1.15), pow(clamp(h + (b.g - 0.5) * 0.10, 0.0, 1.0), 0.5));
    // clouds as broad pale strokes
    c = mix(c, vec3(1.2, 1.17, 1.12), smoothstep(0.50, 0.70, b.a + (b.r - 0.5) * 0.25) * smoothstep(0.03, 0.3, rd.y) * 0.75);
    c += uSunColor * pow(max(dot(rd, uSunDir), 0.0), 24.0) * 0.06;
    c = mix(c, uHaze, exp(-max(rd.y, 0.0) * 9.0) * 0.8);
    oColor = vec4(c, 1.0);
}
