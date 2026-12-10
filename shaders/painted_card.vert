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
void main() {
    vec3 p = aPos;
    float s = aNrmSway.w;
    p.x += s * 0.035 * sin(uTime * 1.3 + aPos.x * 0.8 + aPos.z * 0.5);
    p.z += s * 0.030 * cos(uTime * 1.1 + aPos.z * 0.7 - aPos.x * 0.4);
    p = (uModel * vec4(p, 1.0)).xyz;
    vWorld = p;
    vN = mat3(uModel) * aNrmSway.xyz;
    vCol = pow(aCol.rgb, vec3(2.2));
    vUV = aUV;
    gl_Position = uViewProj * vec4(p, 1.0);
}
