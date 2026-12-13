// Rain: streaks in a box that travels with the camera. Every drop keeps its place in the world while the
// camera moves (nothing is fixed to the screen), falls with the wind, and is left out where the sky is closed:
// under a roof, in a cave, under a thick crown.
uniform mat4 uViewProj;
uniform vec3 uCamPos;        // meters
uniform vec3 uFall;          // meters per second, the wind's push included
uniform float uTime;
uniform float uCount;        // drops falling
uniform float uPixel;        // the angle one pixel covers
uniform sampler3D uLight;    // the baked light volume: its alpha is how much sky reaches a cell
uniform vec3 uLightMin, uLightMax, uLightDim;
uniform float uLightDeep;
out float vAlpha;
out float vAcross;
const vec3 BOX = vec3(22.0, 14.0, 22.0);
float h1(float n) { return fract(sin(n) * 43758.5453); }
void main() {
    int id = gl_VertexID / 6, c = gl_VertexID - id * 6;
    float f = float(id);
    vec3 vel = uFall * (0.8 + 0.4 * h1(f * 5.1 + 1.0));
    vec3 p = vec3(h1(f * 1.17 + 0.3), h1(f * 2.31 + 7.1), h1(f * 3.73 + 2.9)) * BOX + vel * uTime;
    p = uCamPos + mod(p - uCamPos, BOX) - BOX * 0.5;
    vec3 toCam = uCamPos - p;
    float dist = length(toCam);
    vec3 side = normalize(cross(vel, toCam) + vec3(1e-6));
    float w = max(0.005, dist * uPixel * 0.75);
    vec2 q = vec2((c == 1 || c == 2 || c == 4) ? 1.0 : 0.0, (c == 2 || c == 4 || c == 5) ? 1.0 : 0.0);
    vec3 wp = p - vel * (0.032 * q.y) + side * ((q.x - 0.5) * w);
    vec3 cc = p * 2.5;
    vec4 L = texture(uLight, cc / uLightDim);
    vec3 e = min(cc - uLightMin, uLightMax - cc);
    float k = clamp((min(e.x, min(e.y, e.z)) - 0.5) / 6.0, 0.0, 1.0);
    float sky = mix(cc.y >= uLightDeep ? 1.0 : 0.0, L.a * L.a, k);
    vec3 d = abs(p - uCamPos) / (BOX * 0.5);
    vAlpha = smoothstep(0.3, 0.6, sky) * smoothstep(1.0, 0.75, max(d.x, max(d.y, d.z))) * smoothstep(1.2, 3.5, dist)
           * clamp(0.006 / w, 0.2, 1.0) * 0.42 * (f < uCount ? 1.0 : 0.0);
    vAcross = q.x * 2.0 - 1.0;
    gl_Position = uViewProj * vec4(wp, 1.0);
}
