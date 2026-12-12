// Motes in the air: dust and pollen that light up where a shaft of sun or a lamp catches them, and
// fireflies over open ground at night. Each has a home in a block of air 24 m across that repeats through
// the world, so they stay where they are when the camera moves.
layout(location = 0) in vec4 aSeed;      // xyz: home in the block (0..1), w: random
uniform mat4 uViewProj;
uniform vec3 uCamRight, uCamUp;
uniform float uTime;
uniform vec3 uCamPos;
out vec2 vQ;
out vec3 vWorld;
out float vRand;
out float vFade;
void main() {
    const float B = 24.0;
    int corner = gl_VertexID & 3;
    vec2 q = vec2(corner == 1 || corner == 2 ? 1.0 : -1.0, corner >= 2 ? 1.0 : -1.0);
    float r = aSeed.w;
    vec3 home = aSeed.xyz * B;
    // a slow drift on the wind with a wander of its own
    home += vec3(uTime * 0.11, sin(uTime * 0.31 + r * 40.0) * 0.25 - uTime * 0.012, uTime * 0.05)
          + vec3(sin(uTime * 0.53 + r * 91.0), 0.0, cos(uTime * 0.47 + r * 57.0)) * 0.35;
    vec3 p = uCamPos + mod(home - uCamPos + B * 0.5, B) - B * 0.5;
    float dist = length(p - uCamPos);
    vFade = smoothstep(B * 0.5, B * 0.35, dist) * smoothstep(0.4, 1.2, dist);
    float size = mix(0.006, 0.013, fract(r * 7.3));
    if (r > 0.93) size = 0.03;           // the few that can be fireflies
    p += (uCamRight * q.x + uCamUp * q.y) * size;
    vQ = q; vWorld = p; vRand = r;
    gl_Position = uViewProj * vec4(p, 1.0);
}
