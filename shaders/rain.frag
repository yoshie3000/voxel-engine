in float vAlpha;
in float vAcross;
out vec4 oColor;
uniform vec3 uRainColor;
void main() {
    float a = vAlpha * (1.0 - vAcross * vAcross);
    if (a < 0.004) discard;
    oColor = vec4(uRainColor, a);
}
