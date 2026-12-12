layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aNrmSway;
layout(location = 2) in vec4 aCol;
layout(location = 3) in vec2 aUV;
uniform mat4 uViewProj;
uniform mat4 uModel;        // identity for land; a falling body brings its own
uniform float uTime;
out vec3 vWorld;
out vec3 vN;
out vec3 vCol;
out vec2 vUV;
out float vDeep;
void main() {
    vec3 p = aPos;
    float s = aNrmSway.w;
    // Wind: every spray trembles on its own, and gusts cross the land as slow waves that bend whole crowns
    // and comb the grass in one direction.
    float gust = sin(dot(aPos.xz, vec2(0.11, 0.07)) - uTime * 0.7) * 0.5 + sin(dot(aPos.xz, vec2(-0.05, 0.13)) - uTime * 0.43 + 1.7) * 0.5;
    gust = 0.35 + 0.65 * smoothstep(-0.6, 0.9, gust);
    p.x += s * (0.030 * sin(uTime * 1.3 + aPos.x * 0.8 + aPos.z * 0.5) + 0.075 * gust + 0.02 * gust * sin(uTime * 3.1 + aPos.x * 2.3 + aPos.y * 1.7));
    p.z += s * (0.026 * cos(uTime * 1.1 + aPos.z * 0.7 - aPos.x * 0.4) + 0.048 * gust + 0.02 * gust * cos(uTime * 2.7 + aPos.z * 2.1 - aPos.y * 1.3));
    p = (uModel * vec4(p, 1.0)).xyz;
    vWorld = p;
    vN = mat3(uModel) * aNrmSway.xyz;
    vCol = pow(aCol.rgb, vec3(2.2));
    vUV = aUV;
    vDeep = aCol.a;
    gl_Position = uViewProj * vec4(p, 1.0);
}
