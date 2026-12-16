layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aNrmAo;
layout(location = 2) in vec4 aCol;
uniform mat4 uViewProj;
uniform mat4 uModel;        // identity for land; a falling body brings its own
out vec3 vWorld;
out vec3 vObj;      // where the brush strokes are laid: on the thing itself, so they move with it
out vec3 vNObj;
out vec3 vN;
out float vAO;
out vec3 vCol;
flat out int vKind;
void main() {
    vWorld = (uModel * vec4(aPos, 1.0)).xyz;
    vN = mat3(uModel) * aNrmAo.xyz;
    vObj = aPos; vNObj = aNrmAo.xyz;
    vAO = aNrmAo.w;
    vCol = pow(aCol.rgb, vec3(2.2));
    vKind = int(aCol.a * 255.0 + 0.5);
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
