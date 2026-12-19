#version 460 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in float aGrass;

uniform mat4 uView;
uniform mat4 uProjection;
uniform mat4 uLightSpaceMatrix;

out vec3 vWorld;
out vec3 vNormal;
out float vGrass;
out vec4 vLightPos;

void main() {
    vWorld = aPos;
    vNormal = aNormal;
    vGrass = aGrass;
    vLightPos = uLightSpaceMatrix * vec4(aPos, 1.0);
    gl_Position = uProjection * uView * vec4(aPos, 1.0);
}