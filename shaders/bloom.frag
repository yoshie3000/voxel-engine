// Glow around what is brighter than the picture can show: lit windows, flames, spells, lightning, the sun on water.
// The first pass keeps only that excess, at a quarter of the picture's size; each further pass halves it again, and
// on the way back up every size is spread over the one above (added by blending). Four fetches a pass, five passes.
in vec2 vUV;
out vec4 oColor;
uniform sampler2D uSrc;
uniform vec2 uOff;           // one texel of uSrc
uniform float uExposure;     // first pass: the frame's exposure. Later passes: 1
uniform float uThreshold;    // first pass: where white lies. Later passes: 0
void main() {
    vec3 c = texture(uSrc, vUV + vec2(-uOff.x, -uOff.y)).rgb + texture(uSrc, vUV + vec2(uOff.x, -uOff.y)).rgb
           + texture(uSrc, vUV + vec2(-uOff.x, uOff.y)).rgb + texture(uSrc, vUV + vec2(uOff.x, uOff.y)).rgb;
    c *= 0.25 * uExposure;
    float m = max(c.r, max(c.g, c.b));
    c *= max(m - uThreshold, 0.0) / max(m, 1e-4);        // the part above white, in the light's own colour
    c = min(c, vec3(6.0));
    oColor = vec4(c, 1.0);
}
