in float vAlpha;
in float vAcross;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oVel;       // only b is written: it tells the temporal pass that this pixel changes every frame
uniform vec3 uRainColor;
void main() {
    float a = vAlpha * (1.0 - vAcross * vAcross);
    if (a < 0.004) discard;
    oColor = vec4(uRainColor, a);
    oVel = vec4(0.0, 0.0, 60000.0, 0.0);
}
