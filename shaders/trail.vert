// The streak a blade leaves behind it (Game::drawTrails): a ribbon with its strength given at every corner.
layout(location = 0) in vec4 aPosAlpha;      // meters, strength
uniform mat4 uViewProj;
out float vAlpha;
void main() { vAlpha = aPosAlpha.w; gl_Position = uViewProj * vec4(aPosAlpha.xyz, 1.0); }
