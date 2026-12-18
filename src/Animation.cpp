// src/Animation.cpp
#include "Animation.h"
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/config.h>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>

std::string NormalizeBoneName(const std::string& raw) {
    std::string s = raw;

    size_t fbxPos = s.find("_$AssimpFbx$_");
    if (fbxPos != std::string::npos) {
        s = s.substr(0, fbxPos);
    }

    size_t sepPos = s.find_last_of(":|/");
    if (sepPos != std::string::npos) {
        s = s.substr(sepPos + 1);
    }

    const std::string mix = "mixamorig";
    if (s.rfind(mix, 0) == 0) {
        size_t p = mix.size();
        while (p < s.size() && std::isdigit(static_cast<unsigned char>(s[p]))) ++p;
        if (p < s.size() && (s[p] == '_' || s[p] == ':' || s[p] == ' ')) {
            s = s.substr(p + 1);
        }
    }
    return s;
}

Bone::Bone(const std::string& boneName, const std::string& normName, const aiNodeAnim* channel)
    : name(boneName), normalizedName(normName) {
    positions.reserve(channel->mNumPositionKeys);
    for (unsigned int i = 0; i < channel->mNumPositionKeys; ++i) {
        const auto& p = channel->mPositionKeys[i].mValue;
        positions.push_back({ glm::vec3(p.x, p.y, p.z), static_cast<float>(channel->mPositionKeys[i].mTime) });
    }
    rotations.reserve(channel->mNumRotationKeys);
    for (unsigned int i = 0; i < channel->mNumRotationKeys; ++i) {
        const auto& r = channel->mRotationKeys[i].mValue;
        rotations.push_back({ glm::normalize(glm::quat(r.w, r.x, r.y, r.z)), static_cast<float>(channel->mRotationKeys[i].mTime) });
    }
    scales.reserve(channel->mNumScalingKeys);
    for (unsigned int i = 0; i < channel->mNumScalingKeys; ++i) {
        const auto& s = channel->mScalingKeys[i].mValue;
        scales.push_back({ glm::vec3(s.x, s.y, s.z), static_cast<float>(channel->mScalingKeys[i].mTime) });
    }
}

glm::vec3 Bone::InterpolatePosition(float time, const glm::vec3& fallback) const {
    if (positions.empty()) return fallback;
    if (positions.size() == 1 || time <= positions.front().timeStamp) return positions.front().position;
    if (time >= positions.back().timeStamp) return positions.back().position;

    for (size_t i = 0; i + 1 < positions.size(); ++i) {
        if (time < positions[i + 1].timeStamp) {
            float diff = positions[i + 1].timeStamp - positions[i].timeStamp;
            float t = diff > 1e-5f ? glm::clamp((time - positions[i].timeStamp) / diff, 0.0f, 1.0f) : 0.0f;
            return glm::mix(positions[i].position, positions[i + 1].position, t);
        }
    }
    return positions.back().position;
}

glm::quat Bone::InterpolateRotation(float time, const glm::quat& fallback) const {
    if (rotations.empty()) return fallback;
    if (rotations.size() == 1 || time <= rotations.front().timeStamp) return rotations.front().orientation;
    if (time >= rotations.back().timeStamp) return rotations.back().orientation;

    for (size_t i = 0; i + 1 < rotations.size(); ++i) {
        if (time < rotations[i + 1].timeStamp) {
            float diff = rotations[i + 1].timeStamp - rotations[i].timeStamp;
            float t = diff > 1e-5f ? glm::clamp((time - rotations[i].timeStamp) / diff, 0.0f, 1.0f) : 0.0f;
            glm::quat q0 = rotations[i].orientation;
            glm::quat q1 = rotations[i + 1].orientation;
            if (glm::dot(q0, q1) < 0.0f) q1 = -q1;
            return glm::normalize(glm::slerp(q0, q1, t));
        }
    }
    return rotations.back().orientation;
}

glm::vec3 Bone::InterpolateScale(float time, const glm::vec3& fallback) const {
    if (scales.empty()) return fallback;
    if (scales.size() == 1 || time <= scales.front().timeStamp) return scales.front().scale;
    if (time >= scales.back().timeStamp) return scales.back().scale;

    for (size_t i = 0; i + 1 < scales.size(); ++i) {
        if (time < scales[i + 1].timeStamp) {
            float diff = scales[i + 1].timeStamp - scales[i].timeStamp;
            float t = diff > 1e-5f ? glm::clamp((time - scales[i].timeStamp) / diff, 0.0f, 1.0f) : 0.0f;
            return glm::mix(scales[i].scale, scales[i + 1].scale, t);
        }
    }
    return scales.back().scale;
}

BonePose Bone::Sample(float animationTime, const BonePose& restPose) const {
    BonePose out;
    out.position = InterpolatePosition(animationTime, restPose.position);
    out.rotation = InterpolateRotation(animationTime, restPose.rotation);
    out.scale    = InterpolateScale(animationTime, restPose.scale);
    return out;
}

bool AnimationClip::LoadFromSceneAnim(const aiAnimation* anim, const std::string& clipName,
                                      const std::unordered_map<std::string, BoneInfo>& modelBoneMap,
                                      float modelHipsRestLen) {
    if (!anim || anim->mNumChannels == 0 || anim->mDuration <= 0.0) {
        return false;
    }

    name = clipName;
    duration = static_cast<float>(anim->mDuration);
    ticksPerSecond = anim->mTicksPerSecond > 0.001 ? static_cast<float>(anim->mTicksPerSecond) : 30.0f;
    bones.clear();

    for (unsigned int i = 0; i < anim->mNumChannels; ++i) {
        const aiNodeAnim* channel = anim->mChannels[i];
        std::string rawName = channel->mNodeName.C_Str();
        std::string normName = NormalizeBoneName(rawName);
        if (modelBoneMap.find(normName) == modelBoneMap.end()) {
            continue;
        }
        bones.emplace(normName, Bone(rawName, normName, channel));
    }

    if (bones.empty()) {
        std::cerr << "[ANIMATION] '" << clipName << "' had " << anim->mNumChannels
                  << " channels, but 0 matched Remy's skeleton.\n";
        return false;
    }

    float posScale = 1.0f;
    auto hipsIt = bones.find("Hips");
    if (hipsIt != bones.end() && !hipsIt->second.positions.empty() && modelHipsRestLen > 0.01f) {
        float animHipsLen = glm::length(hipsIt->second.positions.front().position);
        if (animHipsLen > 0.01f) {
            float ratio = modelHipsRestLen / animHipsLen;
            if (ratio > 10.0f || ratio < 0.1f) {
                posScale = ratio;
                for (auto& [k, b] : bones) {
                    for (auto& kp : b.positions) {
                        kp.position *= posScale;
                    }
                }
            }
        }
    }

    std::cout << "[ANIMATION] Loaded '" << clipName << "' (" << bones.size() << "/"
              << anim->mNumChannels << " bones matched, "
              << (duration / ticksPerSecond) << "s, tps=" << ticksPerSecond
              << ", posScale=" << posScale << ")\n";
    return true;
}

bool AnimationClip::LoadFromFBX(const std::string& path, const std::string& clipName,
                                const std::unordered_map<std::string, BoneInfo>& modelBoneMap,
                                float modelHipsRestLen) {
    Assimp::Importer importer;
    importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);

    const aiScene* scene = importer.ReadFile(path, aiProcess_Triangulate);
    if (!scene || scene->mNumAnimations == 0) {
        std::cerr << "[ANIMATION] Failed to load '" << path << "': " << importer.GetErrorString() << "\n";
        return false;
    }

    const aiAnimation* bestAnim = scene->mAnimations[0];
    for (unsigned int i = 1; i < scene->mNumAnimations; ++i) {
        const aiAnimation* candidate = scene->mAnimations[i];
        if (candidate->mNumChannels > bestAnim->mNumChannels ||
            (candidate->mNumChannels == bestAnim->mNumChannels && candidate->mDuration > bestAnim->mDuration)) {
            bestAnim = candidate;
        }
    }

    return LoadFromSceneAnim(bestAnim, clipName, modelBoneMap, modelHipsRestLen);
}

const Bone* AnimationClip::FindBone(const std::string& normalizedName) const {
    auto it = bones.find(normalizedName);
    return it != bones.end() ? &it->second : nullptr;
}

Animator::Animator() : finalBoneMatrices(MAX_BONES, glm::mat4(1.0f)) {}

void Animator::SetSkeleton(const AssimpNodeData* rootNode,
                           const std::unordered_map<std::string, BoneInfo>* boneInfoMap,
                           const glm::mat4& globalInverse) {
    m_SkeletonRoot = rootNode;
    m_BoneInfoMap = boneInfoMap;
    m_GlobalInverse = globalInverse;
}

const AnimationClip* Animator::GetActiveClip() const {
    return m_Next ? m_Next : m_Current;
}

void Animator::Play(AnimationClip* clip, bool loop, float speed) {
    if (!clip || clip->duration <= 0.0001f) return;
    m_Current = clip;
    m_Next = nullptr;
    m_CurrentTime = 0.0f;
    m_BlendTime = 0.0f;
    m_CurrentLoop = loop;
    m_CurrentSpeed = speed;
}

void Animator::CrossFadeTo(AnimationClip* nextClip, float duration, bool loop, float speed) {
    if (!nextClip || nextClip->duration <= 0.0001f) return;
    if (!m_Current) {
        Play(nextClip, loop, speed);
        return;
    }

    // Already transitioning toward this clip
    if (nextClip == m_Next) {
        m_NextLoop = loop;
        m_NextSpeed = speed;
        return;
    }

    // Requested clip is the base clip (for example, quick tap of W released before blend ends)
    if (nextClip == m_Current) {
        if (!m_Next) {
            m_CurrentLoop = loop;
            m_CurrentSpeed = speed;
            return;
        }

        // Blend hasn't visibly started yet: cancel cleanly
        if (m_BlendTime <= 0.0001f) {
            m_Next = nullptr;
            m_BlendTime = 0.0f;
            m_CurrentLoop = loop;
            m_CurrentSpeed = speed;
            return;
        }

        // Swap base and target so we reverse smoothly from the exact current pose
        float currentAlpha = m_BlendDuration > 0.0001f
            ? glm::clamp(m_BlendTime / m_BlendDuration, 0.0f, 1.0f)
            : 1.0f;

        std::swap(m_Current, m_Next);
        std::swap(m_CurrentTime, m_NextTime);
        std::swap(m_CurrentLoop, m_NextLoop);
        std::swap(m_CurrentSpeed, m_NextSpeed);

        m_NextLoop = loop;
        m_NextSpeed = speed;
        m_BlendDuration = std::max(0.01f, duration);
        m_BlendTime = (1.0f - currentAlpha) * m_BlendDuration;
        return;
    }

    // Switching to a third clip mid-transition: keep whichever clip currently dominates as base
    if (m_Next) {
        float currentAlpha = m_BlendDuration > 0.0001f
            ? glm::clamp(m_BlendTime / m_BlendDuration, 0.0f, 1.0f)
            : 1.0f;
        if (currentAlpha >= 0.5f) {
            m_Current = m_Next;
            m_CurrentTime = m_NextTime;
            m_CurrentLoop = m_NextLoop;
            m_CurrentSpeed = m_NextSpeed;
        }
    }

    m_Next = nextClip;
    m_NextTime = 0.0f;
    m_BlendTime = 0.0f;
    m_BlendDuration = std::max(0.01f, duration);
    m_NextLoop = loop;
    m_NextSpeed = speed;
}

void Animator::AdvanceClipTime(const AnimationClip* clip, float& time, float dt, bool loop, float speed) {
    if (!clip || clip->duration <= 0.0001f) return;
    time += clip->ticksPerSecond * dt * speed;
    if (loop) {
        time = std::fmod(time, clip->duration);
        if (time < 0.0f) time += clip->duration;
    } else {
        time = std::clamp(time, 0.0f, clip->duration);
    }
}

void Animator::Update(float dt) {
    if (!m_SkeletonRoot || !m_BoneInfoMap || !m_Current || m_Current->duration <= 0.0001f) return;

    AdvanceClipTime(m_Current, m_CurrentTime, dt, m_CurrentLoop, m_CurrentSpeed);

    float alpha = 0.0f;
    if (m_Next && m_Next->duration > 0.0001f) {
        AdvanceClipTime(m_Next, m_NextTime, dt, m_NextLoop, m_NextSpeed);
        m_BlendTime += dt;
        alpha = m_BlendDuration > 0.0001f ? glm::clamp(m_BlendTime / m_BlendDuration, 0.0f, 1.0f) : 1.0f;
    }

    hasHeadPos = false;
    CalculateBoneTransform(m_SkeletonRoot, glm::mat4(1.0f), alpha);

    if (m_Next && alpha >= 1.0f) {
        m_Current = m_Next;
        m_CurrentTime = m_NextTime;
        m_CurrentLoop = m_NextLoop;
        m_CurrentSpeed = m_NextSpeed;
        m_Next = nullptr;
        m_BlendTime = 0.0f;
    }
}

void Animator::CalculateBoneTransform(const AssimpNodeData* node, const glm::mat4& parentTransform, float blendAlpha) {
    BonePose pose = node->restPose;

    if (const Bone* boneA = m_Current->FindBone(node->normalizedName)) {
        pose = boneA->Sample(m_CurrentTime, node->restPose);
    }

    if (m_Next && blendAlpha > 0.0f) {
        BonePose poseB = node->restPose;
        if (const Bone* boneB = m_Next->FindBone(node->normalizedName)) {
            poseB = boneB->Sample(m_NextTime, node->restPose);
        }
        glm::quat qA = pose.rotation;
        glm::quat qB = poseB.rotation;
        if (glm::dot(qA, qB) < 0.0f) qB = -qB;

        pose.position = glm::mix(pose.position, poseB.position, blendAlpha);
        pose.rotation = glm::normalize(glm::slerp(qA, qB, blendAlpha));
        pose.scale    = glm::mix(pose.scale, poseB.scale, blendAlpha);
    }

    if (lockRootMotionXZ && node->normalizedName == "Hips") {
        glm::vec3 deltaLocal = pose.position - node->restPose.position;
        glm::mat3 pRot = glm::mat3(m_GlobalInverse * parentTransform);
        if (std::abs(glm::determinant(pRot)) > 1e-6f) {
            glm::vec3 deltaChar = pRot * deltaLocal;
            deltaChar.x = 0.0f;
            deltaChar.z = 0.0f;
            pose.position = node->restPose.position + glm::inverse(pRot) * deltaChar;
        }
    }

    glm::mat4 localTransform =
        glm::translate(glm::mat4(1.0f), pose.position) *
        glm::mat4_cast(pose.rotation) *
        glm::scale(glm::mat4(1.0f), pose.scale);

    glm::mat4 globalTransform = parentTransform * localTransform;

    if (node->normalizedName == "Head") {
        headModelPos = glm::vec3((m_GlobalInverse * globalTransform)[3]);
        hasHeadPos = true;
    }

    auto it = m_BoneInfoMap->find(node->normalizedName);
    if (it != m_BoneInfoMap->end() && it->second.id >= 0 && it->second.id < MAX_BONES) {
        finalBoneMatrices[it->second.id] = m_GlobalInverse * globalTransform * it->second.offset;
    }

    for (const auto& child : node->children) {
        CalculateBoneTransform(&child, globalTransform, blendAlpha);
    }
}