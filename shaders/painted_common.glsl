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
uniform vec4 uLightCol[8];           // rgb, w = how far it carries before thinning as the square of the distance (m^2)
// The game's baked light, a window of 40 cm cells around the camera: rgb = sqrt(block light / 4) from
// torches, crystals and glowing fungi, a = sqrt(how much sky reaches the cell). The same data the ray
// tracer lights caves with, so the darkness rules see what the picture shows.
uniform sampler3D uLight;
uniform vec3 uLightMin, uLightMax, uLightDim;
uniform float uLightDeep;
uniform vec3 uOrbDir, uOrbColor, uCloudColor;
uniform float uStars;
// Weather: the cloud layer (its shadow lies on the land), rain's wetness, lightning; see shaders/common.glsl.
uniform sampler2D uCloudTex;
uniform vec4 uCloud;                 // xy: drift, z: noise level where cloud begins, w: share of the sun a cloud takes
uniform vec4 uWeather;               // x: rain, y: wetness, z: flash
uniform vec4 uBolt;                  // xz: bearing, y: shape, w: brightness
float cloudShade(vec3 p) {
    if (uCloud.w <= 0.0) return 1.0;
    vec2 q = p.xz + uSunDir.xz * (400.0 / max(uSunDir.y, 0.2));
    float n = textureLod(uCloudTex, (q * 0.0055 + uCloud.xy) * 0.125, 0.0).r;
    return 1.0 - uCloud.w * smoothstep(uCloud.z, uCloud.z + 0.26, n);
}
float wetDark(float sky) { return 1.0 - uWeather.y * 0.38 * smoothstep(0.35, 0.8, sky); }
uniform vec4 uMist;                  // x: height of the ground mist's top (m), y: 1 / its thickness, z: how much thicker than the air above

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
// Optical depth from the camera to p: thin air everywhere plus a layer of mist lying on the ground.
float airDepth(vec3 p) {
    vec3 d = p - uCamPos;
    float L = length(d);
    float a = (uCamPos.y - uMist.x) * uMist.y, s = d.y * uMist.y;
    float m = exp(-clamp(a, -4.0, 30.0)) * (abs(s) > 1e-3 ? (1.0 - exp(-clamp(s, -30.0, 30.0))) / s : 1.0);
    return L * uHazeDensity * (1.0 + uMist.z * min(m, 6.0));
}
vec3 applyHaze(vec3 col, vec3 p) {
    return mix(col, uHaze, 1.0 - exp(-airDepth(p)));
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
        att = att * att / (1.0 + dist * dist / uLightCol[i].w);
        sum += uLightCol[i].rgb * att * max(dot(n, d / max(dist, 1e-3)) * 0.8 + 0.2, 0.0);
    }
    return sum;
}
vec3 lin(vec3 c) { return pow(c, vec3(2.2)); }

// Baked light at a point (meters): block light, and how much of the sky reaches it.
vec3 lightVolume(vec3 p, out float sky) {
    vec3 c = p * 2.5;
    vec4 L = texture(uLight, c / uLightDim);
    L *= L;
    vec3 e = min(c - uLightMin, uLightMax - c);
    float k = clamp((min(e.x, min(e.y, e.z)) - 0.5) / 6.0, 0.0, 1.0);
    L = mix(vec4(0.0, 0.0, 0.0, c.y >= uLightDeep ? 1.0 : 0.0), L, k);
    sky = L.a;
    return L.rgb * 4.0;
}
float skyAt(vec3 p) { float s; lightVolume(p, s); return s; }
// The sun reaches a place only if the sky does: the shadow map covers the near land alone and knows
// nothing of a cave roof further off.
float sunGate(float sky) { return smoothstep(0.02, 0.25, sky); }
// A wet glint of the carried lights on a surface: small, in the light's own colour.
vec3 caveSheen(vec3 p, vec3 n, float rough) {
    vec3 vd = normalize(uCamPos - p), sum = vec3(0.0);
    for (int i = 0; i < uNumLights; ++i) {
        vec3 d = uLightPos[i].xyz - p;
        float dist = length(d), r = uLightPos[i].w;
        if (dist > r) continue;
        float att = 1.0 - dist / r;
        att = att * att / (1.0 + dist * dist / uLightCol[i].w);
        float s = dot(n, normalize(d / max(dist, 1e-3) + vd)) + (rough - 0.5) * 0.10;
        sum += uLightCol[i].rgb * att * smoothstep(0.90, 0.97, s) * 0.10;
    }
    return sum;
}
