// src/Character.h
#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <glm/glm.hpp>
#include <glad/glad.h>
#include "Animation.h"

struct SkinnedVertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 texCoords;
    int boneIDs[4] = { -1, -1, -1, -1 };
    float weights[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
};

struct SkinnedMesh {
    GLuint VAO = 0, VBO = 0, EBO = 0;
    GLsizei indexCount = 0;
    GLuint albedoTexture = 0;
    bool hasTexture = false;
    glm::vec3 albedoColor = glm::vec3(0.8f, 0.78f, 0.75f);
    float roughness = 0.65f;
    float metallic = 0.0f;
};

enum class AnimState { Idle, Walk, Run, Jump, SwimIdle, Swimming };

class Character {
public:
    glm::vec3 position = glm::vec3(0.0f, 0.0f, 0.0f);
    glm::vec3 velocity = glm::vec3(0.0f);
    float yaw = 0.0f;
    bool isGrounded = true;
    bool inWater = false;

    float autoScale = 0.01f;
    float characterHeight = 1.78f;
    float groundOffsetY = 0.0f;

    // 1 for head/face/eye/hair/jaw bones (hidden in First-Person main pass so camera never clips inside skull)
    int headBoneMask[Animator::MAX_BONES] = {};

    std::unordered_map<std::string, BoneInfo> boneInfoMap;
    Animator animator;
    AnimState currentState = AnimState::Idle;

    bool LoadModel(const std::string& path);
    bool LoadAnimations();
    void SetState(AnimState state);
    void Update(float dt);
    glm::vec3 GetHeadWorldPos() const;
    void Draw(GLuint shaderProgram) const;
    void DrawDepth() const;
    void Destroy();

private:
    std::string m_ModelDir;
    std::vector<SkinnedMesh> m_Meshes;
    std::vector<GLuint> m_OwnedTextures;
    std::unordered_map<std::string, GLuint> m_TextureCache;
    std::unordered_map<AnimState, AnimationClip> m_Clips;
    AssimpNodeData m_RootNode;
    glm::mat4 m_GlobalInverse = glm::mat4(1.0f);
    float m_HipsRestLen = 0.0f;
    int m_BoneCounter = 0;

    glm::vec3 m_BoundsMin = glm::vec3(1e9f);
    glm::vec3 m_BoundsMax = glm::vec3(-1e9f);
    bool m_HasBounds = false;

    void ReadNodeHierarchy(AssimpNodeData& dest, const aiNode* src);
    void ProcessNode(const aiNode* node, const aiScene* scene);
    SkinnedMesh ProcessMesh(const aiMesh* mesh, const aiScene* scene);
    void ExtractBoneWeights(std::vector<SkinnedVertex>& vertices, const aiMesh* mesh);

    GLuint LoadMaterialTexture(const aiMaterial* mat, const aiScene* scene, bool& outLoaded);
    GLuint CreateTextureFromMemory(const unsigned char* data, int sizeBytes, const std::string& cacheKey);
    GLuint CreateTextureFromTexels(const aiTexel* texels, int width, int height, const std::string& cacheKey);
    GLuint CreateTextureFromFile(const std::string& filePath);
    GLuint UploadRGBA(const unsigned char* rgba, int w, int h);
};