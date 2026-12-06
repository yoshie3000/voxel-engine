layout(location = 0) in vec3 aPos;      // unit cube
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 iPosSize;  // meters
layout(location = 3) in vec4 iColor;    // linear rgb, a = emissive strength
uniform mat4 uViewProj;
out vec3 vWorld;
flat out vec3 vNormal;
flat out vec4 vColor;
void main() {
    vec3 w = iPosSize.xyz + aPos * iPosSize.w;
    vWorld = w; vNormal = aNormal; vColor = iColor;
    gl_Position = uViewProj * vec4(w, 1.0);
}
