uniform sampler2D uAtlas;
in vec2 vUV;
void main() {
    if (texture(uAtlas, vUV).a < 0.4) discard;
}
