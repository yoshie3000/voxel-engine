// Characters, weapons and projectiles: rasterized voxel meshes lit by the same
// light volume and sun shadow rays as the world.
in vec3 vWorld;
in vec3 vLocal;
in float vAO;
flat in vec3 vNormalW;
flat in vec3 vNormalL;
flat in uint vMat;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oVel;       // see trace.frag
in vec4 vClipNow;
in vec4 vClipPrev;
uniform float uVoxelsPerMeter;   // 40 for 2.5 cm models, 80 for 1.25 cm
uniform vec4 uTint;          // rgb flash colour, a = amount
uniform vec3 uFogColor;
uniform float uFogDensity;
void main() {
    ivec3 voxel = ivec3(floor(vLocal * uVoxelsPerMeter - vNormalL * 0.5));
    vec3 albedo, emissive;
    materialAt(vMat, voxel, albedo, emissive);
    vec3 p = vWorld * 40.0;
    vec3 col = (uVariant & 32) != 0 ? albedo * 0.6 : shadeSurface(p, vNormalW, albedo, emissive, 0.5 + 0.5 * vAO);
    col = mix(col, uTint.rgb, uTint.a);
    float fog = 1.0 - exp(-length(p - uCamPos) * uFogDensity);
    oColor = vec4(mix(col, uFogColor, fog), 1.0);
    oVel = vec4(vClipPrev.w > 1e-4 ? (vClipNow.xy / vClipNow.w - vClipPrev.xy / vClipPrev.w) * 0.5 : vec2(8.0), -vClipPrev.w, -vClipNow.w);
}
