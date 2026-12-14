layout(location = 0) in vec3 aPos;
layout(location = 1) in uvec4 aData;   // normal index, material, ao (0..3), unused
uniform mat4 uModel;
uniform mat4 uViewProj;
uniform mat4 uViewProjNJ;     // without the sub-pixel shift of the temporal pass
uniform mat4 uPrevViewProj;
uniform mat4 uPrevModel;      // where this mesh stood in the last frame
out vec4 vClipNow;
out vec4 vClipPrev;
out vec3 vWorld;
out vec3 vLocal;
out float vAO;
flat out vec3 vNormalW;
flat out vec3 vNormalL;
flat out uint vMat;
const vec3 kN[6] = vec3[6](vec3(1,0,0), vec3(-1,0,0), vec3(0,1,0), vec3(0,-1,0), vec3(0,0,1), vec3(0,0,-1));
void main() {
    vec4 w = uModel * vec4(aPos, 1.0);
    vWorld = w.xyz;
    vLocal = aPos;
    vNormalL = kN[aData.x];
    vNormalW = normalize(mat3(uModel) * vNormalL);
    vMat = aData.y;
    vAO = float(aData.z) / 3.0;
    gl_Position = uViewProj * w;
    vClipNow = uViewProjNJ * w;
    vClipPrev = uPrevViewProj * (uPrevModel * vec4(aPos, 1.0));
}
