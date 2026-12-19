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

enum class AnimState { Idle, Walk, Run, Jump, SwimIdle, Swimming, RifleIdle, RifleAim, RifleFire };

// Vertical capsule fitted to the loaded mesh (see Character::ComputeHitbox).
struct CharacterHitbox {
    float radius = 0.30f;                    // world units (already includes autoScale)
    float height = 1.78f;                    // feet to top of head
    glm::vec2 centerOffset = glm::vec2(0.0f); // XZ offset of the capsule axis from the model origin, before yaw
};

struct HandGripWorld {
    bool hasRight = false;
    bool hasLeft = false;
    glm::vec3 rightGrip = glm::vec3(0.0f);     // exact right palm/fingers center (pistol grip)
    glm::vec3 leftHandguard = glm::vec3(0.0f); // exact left palm cradle center (wooden handguard)
    glm::mat4 rightHandMat = glm::mat4(1.0f);
};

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

    // Collision capsule, fitted to the mesh in LoadModel(). `position` is the feet.
    CharacterHitbox hitbox;
    glm::vec3 GetHitboxBase() const;                         // feet centre of the capsule axis (world)
    void SetPositionFromHitboxBase(const glm::vec3& base);   // inverse of GetHitboxBase

    std::unordered_map<std::string, BoneInfo> boneInfoMap;
    Animator animator;
    AnimState currentState = AnimState::Idle;

    bool LoadModel(const std::string& path);
    bool LoadAnimations();
    void SetState(AnimState state, bool restartIfSame = false);
    void Update(float dt);
    glm::vec3 GetHeadWorldPos() const;
    bool GetRightHandWorldMatrix(glm::mat4& outWorldMat) const;
    bool GetHandGripWorld(HandGripWorld& out) const;
    const AssimpNodeData* GetRootNode() const { return &m_RootNode; }
    const glm::mat4& GetGlobalInverse() const { return m_GlobalInverse; }
    AnimationClip* GetClip(AnimState state);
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
    std::vector<glm::vec3> m_BindPositions; // bind-pose vertices, only kept while loading (hitbox fitting)

    void ComputeHitbox();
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