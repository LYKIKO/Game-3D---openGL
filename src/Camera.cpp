// src/Camera.cpp
#include "Camera.h"
#include <algorithm>
#include <cmath>

namespace {
struct CameraPresetParams {
    float baseDistance;
    float sprintDistBoost;
    float shoulderRight;
    float heightRatio;   // Fraction of Remy's actual rendered height (1.78m)
    float baseFov;
    float sprintFovBoost;
    float minPitch;
    float maxPitch;
    float nearPlane;
    const char* name;
};

CameraPresetParams GetPreset(CameraMode mode) {
    switch (mode) {
        case CameraMode::ThirdPersonClose:
            return { 2.9f, 0.40f, 0.52f, 0.84f, 56.0f, 5.0f, -50.0f, 28.0f, 0.10f, "3P Close" };
        case CameraMode::ThirdPersonMedium:
            return { 4.6f, 0.60f, 0.48f, 0.80f, 58.0f, 6.0f, -55.0f, 30.0f, 0.10f, "3P Medium" };
        case CameraMode::ThirdPersonFar:
            return { 7.2f, 0.85f, 0.35f, 0.85f, 60.0f, 7.0f, -55.0f, 30.0f, 0.10f, "3P Far" };
        case CameraMode::FirstPerson:
            return { 0.0f, 0.00f, 0.00f, 0.91f, 80.0f, 7.0f, -75.0f, 80.0f, 0.05f, "1P" };
    }
    return { 4.6f, 0.60f, 0.48f, 0.80f, 58.0f, 6.0f, -55.0f, 30.0f, 0.10f, "3P Medium" };
}
} // namespace

void Camera::CycleMode() {
    switch (mode) {
        case CameraMode::ThirdPersonClose:  SetMode(CameraMode::ThirdPersonMedium, false); break;
        case CameraMode::ThirdPersonMedium: SetMode(CameraMode::ThirdPersonFar, false);    break;
        case CameraMode::ThirdPersonFar:    SetMode(CameraMode::FirstPerson, true);        break;
        case CameraMode::FirstPerson:       SetMode(CameraMode::ThirdPersonClose, true);   break;
    }
}

void Camera::SetMode(CameraMode newMode, bool snap) {
    bool crossingFP = (IsFirstPerson() != (newMode == CameraMode::FirstPerson));
    mode = newMode;

    CameraPresetParams p = GetPreset(mode);
    pitch = glm::clamp(pitch, p.minPitch, p.maxPitch);
    nearPlane = p.nearPlane;

    if (mode == CameraMode::FirstPerson) {
        m_UserZoomOffset = 0.0f;
    }
    if (snap || crossingFP) {
        m_PendingSnap = true;
    }
}

const char* Camera::GetModeName() const {
    return GetPreset(mode).name;
}

void Camera::ProcessMouse(float xoffset, float yoffset) {
    if (!std::isfinite(xoffset) || !std::isfinite(yoffset)) return;

    // Tight clamp prevents sudden OS cursor-warp snaps while running
    xoffset = glm::clamp(xoffset, -60.0f, 60.0f);
    yoffset = glm::clamp(yoffset, -60.0f, 60.0f);

    CameraPresetParams p = GetPreset(mode);
    yaw -= xoffset * sensitivity;
    pitch -= yoffset * sensitivity;

    yaw = std::fmod(yaw, 360.0f);
    if (yaw < 0.0f) yaw += 360.0f;

    pitch = glm::clamp(pitch, p.minPitch, p.maxPitch);
}

void Camera::ProcessScroll(float yoffset) {
    if (!std::isfinite(yoffset) || IsFirstPerson()) return;
    m_UserZoomOffset = glm::clamp(m_UserZoomOffset - yoffset * 0.45f, -1.1f, 3.0f);
}

void Camera::SnapTo(const glm::vec3& targetPos, float characterHeight) {
    CameraPresetParams p = GetPreset(mode);
    float safeHeight = std::max(1.0f, characterHeight);

    m_SmoothedY = targetPos.y;
    m_SmoothedFpEyeOffset = safeHeight * fpEyeHeightRatio;
    m_CurrentDistance = p.baseDistance > 0.0f ? std::max(1.5f, p.baseDistance + m_UserZoomOffset) : 0.0f;
    m_CurrentShoulder = p.shoulderRight;
    m_CurrentHeight = safeHeight * p.heightRatio;
    fov = p.baseFov;
    nearPlane = p.nearPlane;
    m_CurrentBobX = 0.0f;
    m_CurrentBobY = 0.0f;
    m_Initialized = true;
    m_PendingSnap = false;

    glm::vec3 forward = GetForward();
    glm::vec3 forwardXZ = GetForwardXZ();
    glm::vec3 rightXZ = GetRightXZ();

    if (IsFirstPerson()) {
        position = glm::vec3(targetPos.x, targetPos.y + m_SmoothedFpEyeOffset, targetPos.z)
                   + forwardXZ * fpForwardOffset;
        target = position + forward;
    } else {
        glm::vec3 pivot = glm::vec3(targetPos.x, m_SmoothedY + m_CurrentHeight, targetPos.z)
                          + rightXZ * m_CurrentShoulder;
        float distToUse = m_CurrentDistance;
        if (forward.y > 0.001f) {
            float maxDistGround = (pivot.y - minGroundY) / forward.y;
            distToUse = std::min(distToUse, std::max(0.85f, maxDistGround));
        }
        position = pivot - forward * distToUse;
        position.y = std::max(position.y, minGroundY);
        target = pivot;
    }
}

void Camera::Update(const glm::vec3& targetPos, float characterHeight,
                    float headBoneWorldY, bool hasHeadBone,
                    float horizontalSpeed, bool isGrounded, float dt) {
    if (!m_Initialized || m_PendingSnap) {
        SnapTo(targetPos, characterHeight);
        return;
    }

    // Never call SnapTo() on zero-delta frames (prevents sprint distance/FOV teleport)
    dt = std::max(dt, 0.0f);
    float safeHeight = std::max(1.0f, characterHeight);
    CameraPresetParams p = GetPreset(mode);

    float speedRatio = glm::clamp(horizontalSpeed / 6.5f, 0.0f, 1.0f);
    float sprintRatio = glm::clamp((horizontalSpeed - 2.9f) / 3.6f, 0.0f, 1.0f);

    float desiredFov = p.baseFov + p.sprintFovBoost * sprintRatio;
    float fovAlpha = dt > 0.0f ? (1.0f - std::exp(-7.5f * dt)) : 0.0f;
    fov = glm::mix(fov, desiredFov, fovAlpha);
    nearPlane = p.nearPlane;

    glm::vec3 forward = GetForward();
    glm::vec3 forwardXZ = GetForwardXZ();
    glm::vec3 rightXZ = GetRightXZ();

    if (IsFirstPerson()) {
        m_SmoothedY = targetPos.y;
        m_CurrentDistance = 0.0f;
        m_CurrentShoulder = 0.0f;

        // Track actual head bone height safely clamped so camera never drops toward waist/feet
        float baseEyeOffset = safeHeight * fpEyeHeightRatio;
        float desiredEyeOffset = baseEyeOffset;
        if (hasHeadBone && std::isfinite(headBoneWorldY)) {
            float boneOffset = (headBoneWorldY - targetPos.y) + 0.06f;
            desiredEyeOffset = glm::clamp(boneOffset, safeHeight * 0.80f, safeHeight * 1.02f);
        }
        float eyeAlpha = dt > 0.0f ? (1.0f - std::exp(-14.0f * dt)) : 0.0f;
        m_SmoothedFpEyeOffset = glm::mix(m_SmoothedFpEyeOffset, desiredEyeOffset, eyeAlpha);
        m_CurrentHeight = m_SmoothedFpEyeOffset;

        float targetBobX = 0.0f;
        float targetBobY = 0.0f;
        if (isGrounded && horizontalSpeed > 0.35f) {
            m_BobPhase += dt * glm::mix(7.5f, 11.5f, speedRatio);
            if (m_BobPhase > 12.5663706f) m_BobPhase -= 12.5663706f;
            targetBobX = std::cos(m_BobPhase * 0.5f) * glm::mix(0.006f, 0.015f, speedRatio);
            targetBobY = std::sin(m_BobPhase) * glm::mix(0.012f, 0.028f, speedRatio);
        }
        float bobAlpha = dt > 0.0f ? (1.0f - std::exp(-14.0f * dt)) : 0.0f;
        m_CurrentBobX = glm::mix(m_CurrentBobX, targetBobX, bobAlpha);
        m_CurrentBobY = glm::mix(m_CurrentBobY, targetBobY, bobAlpha);

        position = glm::vec3(targetPos.x, targetPos.y + m_SmoothedFpEyeOffset + m_CurrentBobY, targetPos.z)
                   + forwardXZ * fpForwardOffset
                   + rightXZ * m_CurrentBobX;
        target = position + forward;
    } else {
        // Lock XZ tightly to character position (no running lag/snap); smooth Y only for jumps
        float yAlpha = dt > 0.0f ? (1.0f - std::exp(-16.0f * dt)) : 0.0f;
        m_SmoothedY = glm::mix(m_SmoothedY, targetPos.y, yAlpha);

        float distAlpha = dt > 0.0f ? (1.0f - std::exp(-7.0f * dt)) : 0.0f;
        float desiredDist = std::max(1.5f, p.baseDistance + m_UserZoomOffset + p.sprintDistBoost * sprintRatio);
        m_CurrentDistance = glm::mix(m_CurrentDistance, desiredDist, distAlpha);

        float offsetAlpha = dt > 0.0f ? (1.0f - std::exp(-10.0f * dt)) : 0.0f;
        m_CurrentShoulder = glm::mix(m_CurrentShoulder, p.shoulderRight, offsetAlpha);
        m_CurrentHeight = glm::mix(m_CurrentHeight, safeHeight * p.heightRatio, offsetAlpha);

        glm::vec3 pivot = glm::vec3(targetPos.x, m_SmoothedY + m_CurrentHeight, targetPos.z)
                          + rightXZ * m_CurrentShoulder;

        // Pull camera arm smoothly closer when pitching upward instead of flattening beneath character
        float distToUse = m_CurrentDistance;
        if (forward.y > 0.001f) {
            float maxDistGround = (pivot.y - minGroundY) / forward.y;
            distToUse = std::min(distToUse, std::max(0.85f, maxDistGround));
        }

        glm::vec3 desiredPos = pivot - forward * distToUse;
        desiredPos.y = std::max(desiredPos.y, minGroundY);
        position = desiredPos;
        target = pivot;
    }

    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) {
        SnapTo(targetPos, safeHeight);
    }
}

glm::vec3 Camera::GetForward() const {
    float yawRad = glm::radians(yaw);
    float pitchRad = glm::radians(pitch);

    glm::vec3 f;
    f.x = std::cos(pitchRad) * std::sin(yawRad);
    f.y = std::sin(pitchRad);
    f.z = std::cos(pitchRad) * std::cos(yawRad);
    return glm::normalize(f);
}

glm::vec3 Camera::GetForwardXZ() const {
    float yawRad = glm::radians(yaw);
    return glm::vec3(std::sin(yawRad), 0.0f, std::cos(yawRad));
}

glm::vec3 Camera::GetRightXZ() const {
    return glm::cross(GetForwardXZ(), glm::vec3(0.0f, 1.0f, 0.0f));
}

glm::mat4 Camera::GetViewMatrix() const {
    glm::vec3 lookTarget = target;
    if (glm::length(lookTarget - position) < 0.001f) {
        lookTarget = position + GetForward();
    }
    return glm::lookAt(position, lookTarget, glm::vec3(0.0f, 1.0f, 0.0f));
}