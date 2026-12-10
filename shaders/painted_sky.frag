in vec2 vUV;
out vec4 oColor;
uniform mat4 uInvViewProj;
void main() {
    vec4 w = uInvViewProj * vec4(vUV * 2.0 - 1.0, 1.0, 1.0);
    vec3 rd = normalize(w.xyz / w.w - uCamPos);
    float h = clamp(rd.y, 0.0, 1.0);
    vec2 uv = rd.xz / (abs(rd.y) + 0.35);
    vec4 b = texture(uBrush, uv * 0.12);
    vec3 top = vec3(0.42, 0.50, 0.66), low = uHaze * 1.05;
    vec3 c = mix(low, top, smoothstep(0.05, 0.8, h + (b.g - 0.5) * 0.12));
    c = mix(c, vec3(0.80, 0.74, 0.70), smoothstep(0.45, 0.75, b.a) * smoothstep(0.1, 0.5, h) * 0.22);
    // far away everything is air: the same haze the land fades into, so the horizon has no seam
    float f = exp(-h * 5.0);
    c = mix(c, uHaze, f);
    oColor = vec4(c, 1.0);
}
