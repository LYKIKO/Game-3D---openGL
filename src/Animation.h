// src/Animation.h
#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <assimp/scene.h>

std::string NormalizeBoneName(const std::string& raw);

struct BoneInfo {
    int id = -1;
    glm::mat4 offset = glm::mat4(1.0f);
    std::string originalName;
};

struct KeyPosition { glm::vec3 position; float timeStamp; };
struct KeyRotation { glm::quat orientation; float timeStamp; };
struct KeyScale    { glm::vec3 scale; float timeStamp; };

struct BonePose {
    glm::vec3 position = glm::vec3(0.0f);
    glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 scale    = glm::vec3(1.0f);
};

struct AssimpNodeData {
    std::string name;
    std::string normalizedName;
    glm::mat4 transformation = glm::mat4(1.0f);
    BonePose restPose;
    std::vector<AssimpNodeData> children;
};

class Bone {
public:
    std::string name;
    std::string normalizedName;
    std::vector<KeyPosition> positions;
    std::vector<KeyRotation> rotations;
    std::vector<KeyScale> scales;

    Bone() = default;
    Bone(const std::string& boneName, const std::string& normName, const aiNodeAnim* channel);
    BonePose Sample(float animationTime, const BonePose& restPose) const;

private:
    glm::vec3 InterpolatePosition(float time, const glm::vec3& fallback) const;
    glm::quat InterpolateRotation(float time, const glm::quat& fallback) const;
    glm::vec3 InterpolateScale(float time, const glm::vec3& fallback) const;
};

class AnimationClip {
public:
    std::string name;
    float duration = 0.0f;
    float ticksPerSecond = 30.0f;
    std::unordered_map<std::string, Bone> bones;

    bool LoadFromFBX(const std::string& path, const std::string& clipName,
                     const std::unordered_map<std::string, BoneInfo>& modelBoneMap,
                     float modelHipsRestLen);
    bool LoadFromSceneAnim(const aiAnimation* anim, const std::string& clipName,
                           const std::unordered_map<std::string, BoneInfo>& modelBoneMap,
                           float modelHipsRestLen);
    const Bone* FindBone(const std::string& normalizedName) const;
};

class Animator {
public:
    static constexpr int MAX_BONES = 128;
    std::vector<glm::mat4> finalBoneMatrices;

    // Strips horizontal Mixamo root motion so Run/Walk/Swim loops never teleport back
    bool lockRootMotionXZ = true;

    // Live animated Head bone position in mesh space (multiplied by m_GlobalInverse)
    glm::vec3 headModelPos = glm::vec3(0.0f);
    bool hasHeadPos = false;

    // Live animated RightHand bone matrix & two-hand palm positions in mesh space (multiplied by m_GlobalInverse)
    glm::mat4 rightHandModelMat = glm::mat4(1.0f);
    glm::vec3 rightHandModelPos = glm::vec3(0.0f);
    glm::vec3 rightPalmModelPos = glm::vec3(0.0f);
    glm::vec3 leftHandModelPos  = glm::vec3(0.0f);
    glm::vec3 leftPalmModelPos  = glm::vec3(0.0f);
    bool hasRightHandMat = false;
    bool hasRightPalm = false;
    bool hasLeftHand = false;
    bool hasLeftPalm = false;

    Animator();
    void SetSkeleton(const AssimpNodeData* rootNode,
                     const std::unordered_map<std::string, BoneInfo>* boneInfoMap,
                     const glm::mat4& globalInverse);
    void Play(AnimationClip* clip, bool loop = true, float speed = 1.0f);
    void RestartCurrent();
    void CrossFadeTo(AnimationClip* nextClip, float duration = 0.2f, bool loop = true, float speed = 1.0f);

    // Optional upper-body animation layer (e.g. hold/aim/fire rifle while legs walk/run)
    void SetUpperBodyLayer(AnimationClip* clip, float targetWeight, bool loop = true,
                           float speed = 1.0f, float aimPitchDeg = 0.0f, bool restart = false);
    void ClearUpperBodyLayer(float fadeOutSpeed = 8.0f);

    const AnimationClip* GetActiveClip() const;
    void Update(float dt);

private:
    const AssimpNodeData* m_SkeletonRoot = nullptr;
    const std::unordered_map<std::string, BoneInfo>* m_BoneInfoMap = nullptr;
    glm::mat4 m_GlobalInverse = glm::mat4(1.0f);

    AnimationClip* m_Current = nullptr;
    AnimationClip* m_Next = nullptr;
    float m_CurrentTime = 0.0f;
    float m_NextTime = 0.0f;
    float m_BlendTime = 0.0f;
    float m_BlendDuration = 0.2f;
    bool m_CurrentLoop = true;
    bool m_NextLoop = true;
    float m_CurrentSpeed = 1.0f;
    float m_NextSpeed = 1.0f;

    // Upper-body overlay state (with smooth crossfade between rifle_idle / rifle_aim / rifle_fire)
    AnimationClip* m_UpperCurrent = nullptr;
    AnimationClip* m_UpperNext = nullptr;
    float m_UpperCurTime = 0.0f;
    float m_UpperNextTime = 0.0f;
    float m_UpperBlendTime = 0.0f;
    float m_UpperBlendDur = 0.14f;
    bool m_UpperCurLoop = true;
    bool m_UpperNextLoop = true;
    float m_UpperCurSpeed = 1.0f;
    float m_UpperNextSpeed = 1.0f;
    float m_UpperWeight = 0.0f;
    float m_UpperTargetWeight = 0.0f;
    float m_AimPitchDeg = 0.0f;
    float m_SmoothedAimPitchDeg = 0.0f;
    float m_AimYawOffsetDeg = 30.0f; // Compensates Mixamo left-angled rifle stance

    void AdvanceClipTime(const AnimationClip* clip, float& time, float dt, bool loop, float speed);
    void CalculateBoneTransform(const AssimpNodeData* node, const glm::mat4& parentTransform,
                                float blendAlpha, bool inUpperBody, float upperBlendAlpha);
};