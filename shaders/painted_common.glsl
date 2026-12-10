// Shared by the painted renderer's fragment shaders: the look of the air, the sun shadow map, brush strokes.
uniform sampler2D uBrush;            // r: strokes, g: broad patches, b: bristles, a: second broad layer
uniform sampler2DShadow uShadow;
uniform mat4 uShadowMat;
uniform sampler2DShadow uFigShadow;   // heroes and creatures, redrawn every frame
uniform mat4 uFigShadowMat;
uniform vec3 uSunDir, uSunColor, uAmbSky, uAmbGround, uHaze, uScatter, uCamPos, uSkyTop, uSkyLow;
uniform float uHazeDensity, uTime;
uniform int uNumLights;
uniform vec4 uLightPos[8];           // meters, w = radius
uniform vec4 uLightCol[8];

float sunShadow1(vec3 p) {
    vec4 s = uShadowMat * vec4(p, 1.0);
    if (s.x < 0.002 || s.y < 0.002 || s.x > 0.998 || s.y > 0.998 || s.z > 1.0) return 1.0;
    return texture(uShadow, vec3(s.xy, s.z - 0.0006));
}
float figShadow(vec3 p) {
    vec4 s = uFigShadowMat * vec4(p, 1.0);
    if (s.x < 0.002 || s.y < 0.002 || s.x > 0.998 || s.y > 0.998 || s.z > 1.0) return 1.0;
    float t = 1.3 / 2048.0, z = s.z - 0.0012;
    float a = texture(uFigShadow, vec3(s.xy + vec2(t, t), z)) + texture(uFigShadow, vec3(s.xy + vec2(-t, t), z))
            + texture(uFigShadow, vec3(s.xy + vec2(t, -t), z)) + texture(uFigShadow, vec3(s.xy + vec2(-t, -t), z));
    return a * 0.25;
}
float sunShadow(vec3 p, float spread) {
    vec4 s = uShadowMat * vec4(p, 1.0);
    if (s.x < 0.002 || s.y < 0.002 || s.x > 0.998 || s.y > 0.998 || s.z > 1.0) return 1.0;
    float t = spread / 4096.0, z = s.z - 0.0006;
    float a = texture(uShadow, vec3(s.xy, z));
    a += texture(uShadow, vec3(s.xy + vec2(0.94, 0.34) * t, z));
    a += texture(uShadow, vec3(s.xy + vec2(-0.34, 0.94) * t, z));
    a += texture(uShadow, vec3(s.xy + vec2(-0.94, -0.34) * t, z));
    a += texture(uShadow, vec3(s.xy + vec2(0.34, -0.94) * t, z));
    return a * 0.2;
}
// Brush texture laid on a surface from three sides. Strokes run along the texture's x: up the sides of
// things, and in one direction across the ground.
vec4 strokes(vec3 p, vec3 n, float scale) {
    vec3 w = abs(n); w = w * w * w * w; w /= (w.x + w.y + w.z);
    vec4 a = texture(uBrush, vec2(p.y, p.z) * scale);
    vec4 b = texture(uBrush, vec2(p.x + p.z * 0.35, p.z - p.x * 0.35) * scale);
    vec4 c = texture(uBrush, vec2(p.y, p.x) * scale + 0.37);
    return a * w.x + b * w.y + c * w.z;
}
// Air: dim and cool where the sun does not reach. The sunlit part is added afterwards from the shaft pass.
vec3 applyHaze(vec3 col, vec3 p) {
    float f = 1.0 - exp(-length(p - uCamPos) * uHazeDensity);
    return mix(col, uHaze, f);
}
float sunPhase(vec3 rd) {
    float s = max(dot(rd, uSunDir), 0.0);
    return 0.22 + 0.45 * s * s + 1.3 * pow(s, 10.0);
}
vec3 pointLights(vec3 p, vec3 n) {
    vec3 sum = vec3(0.0);
    for (int i = 0; i < uNumLights; ++i) {
        vec3 d = uLightPos[i].xyz - p;
        float dist = length(d), r = uLightPos[i].w;
        if (dist > r) continue;
        float att = 1.0 - dist / r;
        att = att * att / (1.0 + dist * dist);
        sum += uLightCol[i].rgb * att * max(dot(n, d / max(dist, 1e-3)) * 0.7 + 0.3, 0.0);
    }
    return sum;
}
vec3 lin(vec3 c) { return pow(c, vec3(2.2)); }
