// A picture on the HUD (the maps): one rectangle in pixels, origin top-left.
uniform vec2 uScreen;
uniform vec4 uRect;     // x, y, w, h
uniform vec4 uUv;       // u0, v0, u1, v1
out vec2 vUv;
void main() {
    vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    vec2 p = uRect.xy + c * uRect.zw;
    vUv = mix(uUv.xy, uUv.zw, c);
    gl_Position = vec4(p.x / uScreen.x * 2.0 - 1.0, 1.0 - p.y / uScreen.y * 2.0, 0.0, 1.0);
}
