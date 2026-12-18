#version 460 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aTexCoords;
layout (location = 3) in ivec4 aBoneIDs;
layout (location = 4) in vec4 aWeights;

const int MAX_BONES = 128;
uniform mat4 uBoneMatrices[MAX_BONES];
uniform int uHeadBoneMask[MAX_BONES];
uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform mat4 uLightSpaceMatrix;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vTexCoords;
out vec4 vLightSpacePos;
out float vHeadFactor;

void main() {
    vec4 totalPos = vec4(0.0);
    vec3 totalNormal = vec3(0.0);
    float weightSum = 0.0;
    float headWeight = 0.0;

    for (int i = 0; i < 4; ++i) {
        if (aBoneIDs[i] >= 0 && aBoneIDs[i] < MAX_BONES && aWeights[i] > 0.0) {
            vec4 localPos = uBoneMatrices[aBoneIDs[i]] * vec4(aPos, 1.0);
            totalPos += localPos * aWeights[i];
            vec3 localNormal = mat3(uBoneMatrices[aBoneIDs[i]]) * aNormal;
            totalNormal += localNormal * aWeights[i];
            weightSum += aWeights[i];
            if (uHeadBoneMask[aBoneIDs[i]] == 1) {
                headWeight += aWeights[i];
            }
        }
    }

    if (weightSum < 0.001) {
        totalPos = vec4(aPos, 1.0);
        totalNormal = aNormal;
        vHeadFactor = 0.0;
    } else {
        vHeadFactor = headWeight / weightSum;
    }

    vec4 worldPos = uModel * totalPos;
    vWorldPos = worldPos.xyz;

    vec3 nWorld = mat3(transpose(inverse(uModel))) * totalNormal;
    vNormal = length(nWorld) > 0.0001 ? normalize(nWorld) : vec3(0.0, 1.0, 0.0);

    vTexCoords = aTexCoords;
    vLightSpacePos = uLightSpaceMatrix * worldPos;
    gl_Position = uProjection * uView * worldPos;
}