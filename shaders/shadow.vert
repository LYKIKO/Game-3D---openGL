#version 460 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aTexCoords;
layout (location = 3) in ivec4 aBoneIDs;
layout (location = 4) in vec4 aWeights;

const int MAX_BONES = 128;
uniform mat4 uBoneMatrices[MAX_BONES];
uniform int uUseSkinning;
uniform mat4 uModel;
uniform mat4 uLightSpaceMatrix;

out vec2 vTexCoords;

void main() {
    vec4 totalPos = vec4(aPos, 1.0);
    if (uUseSkinning == 1) {
        vec4 skinned = vec4(0.0);
        float wSum = 0.0;
        for (int i = 0; i < 4; ++i) {
            if (aBoneIDs[i] >= 0 && aBoneIDs[i] < MAX_BONES && aWeights[i] > 0.0) {
                skinned += (uBoneMatrices[aBoneIDs[i]] * vec4(aPos, 1.0)) * aWeights[i];
                wSum += aWeights[i];
            }
        }
        if (wSum > 0.001) totalPos = skinned;
    }
    vTexCoords = aTexCoords;
    gl_Position = uLightSpaceMatrix * uModel * totalPos;
}