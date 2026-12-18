#version 460 core
in vec2 vTexCoords;

uniform sampler2D uAlbedoMap;
uniform sampler2D uOpacityMap;
uniform int uUseAlbedoMap;
uniform int uUseOpacityMap;
uniform float uAlphaCutoff;

void main() {
    if (uAlphaCutoff > 0.0 && (uUseAlbedoMap == 1 || uUseOpacityMap == 1)) {
        float a = 1.0;
        if (uUseAlbedoMap == 1) a *= texture(uAlbedoMap, vTexCoords).a;
        if (uUseOpacityMap == 1) a *= texture(uOpacityMap, vTexCoords).r;
        if (a < uAlphaCutoff) discard;
    }
}