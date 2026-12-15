layout(location = 0) in vec3 aPos;
layout(location = 2) in vec3 aSmooth;  // the way the form as a whole faces (0 = not known)
layout(location = 1) in uvec4 aData;   // normal index, material, ao (0..3), unused
uniform mat4 uModel;
uniform mat4 uViewProj;
uniform mat4 uViewProjNJ;     // without the sub-pixel shift of the temporal pass
uniform mat4 uPrevViewProj;
uniform mat4 uPrevModel;      // where this mesh stood in the last frame
uniform vec3 uFlare;          // cloth hanging below a height (m): pushed out to front and back by this much per metre below it, now and last frame
uniform vec4 uBend;           // a limb's joint: height of the joint (m, below the pivot), angle forward now, half the blend height, angle last frame
out vec4 vClipNow;
out vec4 vClipPrev;
out vec3 vWorld;
out vec3 vLocal;
out float vAO;
flat out vec3 vNormalW;
out vec3 vNormalS;             // for lighting: between the face and the form, so a sculpt shades as one rounded shape
flat out vec3 vNormalL;
flat out uint vMat;
const vec3 kN[6] = vec3[6](vec3(1,0,0), vec3(-1,0,0), vec3(0,1,0), vec3(0,-1,0), vec3(0,0,1), vec3(0,0,-1));
void main() {
    vec3 lp = aPos, lpPrev = aPos, ln = kN[aData.x];
    vec3 ls = dot(aSmooth, aSmooth) > 0.25 ? normalize(mix(ln, normalize(aSmooth), 0.7)) : ln;
    if (uFlare.y != 0.0 || uFlare.z != 0.0) {
        // a cape or the skirt of a robe makes room for the legs striding under it
        float push = clamp(aPos.z / 0.03, -1.0, 1.0) * max(uFlare.x - aPos.y, 0.0);
        lp.z += push * uFlare.y; lpPrev.z += push * uFlare.z;
    }
    if (uBend.z > 0.0) {
        // below the joint the limb turns about it; across the joint the turn grows smoothly, so knee and elbow stay closed
        float t = smoothstep(uBend.x + uBend.z, uBend.x - uBend.z, aPos.y);
        vec2 q = vec2(aPos.y - uBend.x, aPos.z);
        float a = -uBend.y * t, c = cos(a), s = sin(a);
        lp = vec3(aPos.x, uBend.x + q.x * c - q.y * s, q.x * s + q.y * c);
        ln = vec3(ln.x, ln.y * c - ln.z * s, ln.y * s + ln.z * c);
        ls = vec3(ls.x, ls.y * c - ls.z * s, ls.y * s + ls.z * c);
        a = -uBend.w * t; c = cos(a); s = sin(a);
        lpPrev = vec3(aPos.x, uBend.x + q.x * c - q.y * s, q.x * s + q.y * c);
    }
    vec4 w = uModel * vec4(lp, 1.0);
    vWorld = w.xyz;
    vLocal = aPos;
    vNormalL = kN[aData.x];
    vNormalW = normalize(mat3(uModel) * ln);
    vNormalS = mat3(uModel) * ls;
    vMat = aData.y;
    vAO = float(aData.z) / 3.0;
    gl_Position = uViewProj * w;
    vClipNow = uViewProjNJ * w;
    vClipPrev = uPrevViewProj * (uPrevModel * vec4(lpPrev, 1.0));
}
