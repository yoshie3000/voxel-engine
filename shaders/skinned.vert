// A character as one skinned, textured mesh (see render/SkinnedModel.h).
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in uvec4 aJoints;
layout(location = 4) in vec4 aWeights;
layout(location = 5) in vec4 aAO;           // x: how open the surface is to the sky past the model itself
uniform mat4 uBones[15];        // model space to world, per joint
uniform mat4 uPrevBones[15];    // the same in the last frame
uniform mat4 uViewProj;
uniform mat4 uViewProjNJ;
uniform mat4 uPrevViewProj;
out vec4 vClipNow;
out vec4 vClipPrev;
out vec3 vWorld;
out vec3 vNormal;
out vec2 vUV;
out float vAO;
void main() {
    mat4 m = uBones[aJoints.x] * aWeights.x + uBones[aJoints.y] * aWeights.y + uBones[aJoints.z] * aWeights.z + uBones[aJoints.w] * aWeights.w;
    mat4 mp = uPrevBones[aJoints.x] * aWeights.x + uPrevBones[aJoints.y] * aWeights.y + uPrevBones[aJoints.z] * aWeights.z + uPrevBones[aJoints.w] * aWeights.w;
    vec4 w = m * vec4(aPos, 1.0);
    vWorld = w.xyz;
    vNormal = mat3(m) * aNormal;
    vUV = aUV;
    vAO = aAO.x;
    gl_Position = uViewProj * w;
    vClipNow = uViewProjNJ * w;
    vClipPrev = uPrevViewProj * (mp * vec4(aPos, 1.0));
}
