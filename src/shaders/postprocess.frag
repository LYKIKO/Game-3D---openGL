#version 460 core
out vec4 FragColor;
in vec2 vUV;

uniform sampler2D uScreenTex;
uniform int uEnableBloom;

void main() {
    vec3 color = texture(uScreenTex, vUV).rgb;
    if (uEnableBloom == 1) {
        vec2 texel = 1.0 / vec2(textureSize(uScreenTex, 0));
        vec3 glow = vec3(0.0);
        for (int x = -1; x <= 1; ++x) {
            for (int y = -1; y <= 1; ++y) {
                vec3 s = texture(uScreenTex, vUV + vec2(x, y) * texel * 2.0).rgb;
                glow += max(s - vec3(0.85), vec3(0.0));
            }
        }
        color += (glow / 9.0) * 0.25;
    }
    FragColor = vec4(color, 1.0);
}