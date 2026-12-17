uniform sampler2D uTex;
uniform vec4 uTint;
in vec2 vUv;
out vec4 oColor;
void main() { oColor = texture(uTex, vUv) * uTint; }
