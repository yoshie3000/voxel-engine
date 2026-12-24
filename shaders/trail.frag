in float vAlpha;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oVel;       // only b is written: it tells the temporal pass that this pixel changes every frame
uniform vec3 uTrailColor;
void main() {
    oColor = vec4(uTrailColor, vAlpha);
    oVel = vec4(0.0, 0.0, 60000.0, 0.0);
}
