in vec3 vWorld;
flat in vec3 vNormal;
flat in vec4 vColor;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oVel;       // see trace.frag
in vec4 vClipNow;
in vec4 vClipPrev;
void main() {
    vec3 p = vWorld * 40.0;
    float sky;
    vec3 block = sampleLightVolume(p, sky);
    vec3 light = uSunColor * max(dot(vNormal, uSunDir), 0.0) * smoothstep(0.2, 0.7, sky)
               + mix(uHorizonColor, uSkyColor, vNormal.y * 0.5 + 0.5) * sky + block;
    for (int i = 0; i < uNumLights; ++i) {
        vec3 d = uLightPos[i].xyz - p;
        float dist = length(d), r = uLightPos[i].w;
        if (dist < r) { float att = 1.0 - dist / r; light += uLightCol[i].rgb * att * att / (1.0 + dist * dist / 1600.0); }
    }
    oColor = vec4(vColor.rgb * light + vColor.rgb * vColor.a, 1.0);
    oVel = vec4(vClipPrev.w > 1e-4 ? (vClipNow.xy / vClipNow.w - vClipPrev.xy / vClipPrev.w) * 0.5 : vec2(8.0), 60000.0, -vClipNow.w);      // sparks and flames move on their own: marked as changing every frame
}
