layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aNrmSway;
layout(location = 2) in vec4 aCol;
layout(location = 3) in vec2 aUV;
uniform mat4 uViewProj;
uniform mat4 uModel;        // identity for land; a falling body brings its own
uniform float uTime;
uniform vec4 uWind;         // xy: where the wind blows to, z: its strength 0 to 1.2, w: phase of the gust waves
out vec3 vWorld;
out vec3 vN;
out vec3 vCol;
out vec2 vUV;
out float vDeep;
void main() {
    vec3 p = aPos;
    float s = uWind.z < 0.0 ? 0.0 : aNrmSway.w;       // a wind below zero: swaying is switched off
    // Wind: every spray trembles on its own, and gusts cross the land as slow waves that bend whole crowns
    // and comb the grass in one direction.
    // The weather sets how hard and where to (uWind); a wind of 0.25 is the breeze of the first version.
    vec2 wd = uWind.xy, wc = vec2(-wd.y, wd.x);
    float k = uWind.z * 4.0, T = uWind.w * 0.55;
    float gust = sin(dot(aPos.xz, wd) * 0.13 - T) * 0.5 + sin(dot(aPos.xz, wd * 0.6 + wc * 0.11) * 0.13 - T * 0.61 + 1.7) * 0.5;
    gust = 0.35 + 0.65 * smoothstep(-0.6, 0.9, gust);
    float flut = 0.6 + 0.4 * k;
    p.xz += s * wd * (0.085 * gust * k + 0.02 * gust * k * sin(uTime * 1.55 * flut + aPos.x * 2.3 + aPos.y * 1.7));
    p.x += s * 0.030 * flut * sin(uTime * 0.65 * flut + aPos.x * 0.8 + aPos.z * 0.5);
    p.z += s * 0.026 * flut * cos(uTime * 0.55 * flut + aPos.z * 0.7 - aPos.x * 0.4);
    p = (uModel * vec4(p, 1.0)).xyz;
    vWorld = p;
    vN = mat3(uModel) * aNrmSway.xyz;
    vCol = pow(aCol.rgb, vec3(2.2));
    vUV = aUV;
    vDeep = aCol.a;
    gl_Position = uViewProj * vec4(p, 1.0);
}
