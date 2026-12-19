// src/Camera.cpp
#include "Camera.h"
#include <algorithm>
#include <cmath>

namespace {
struct CameraPresetParams {
    float distScale;     // Multiplied relative to cfg.distance
    float sprintDistBoost;
    float shoulderScale; // Multiplied relative to cfg.offsetX
    float heightDelta;   // Added to cfg.height
    float fovOffset;     // Added to cfg.normalFov
    float sprintFovBoost;
    float minPitch;
    float maxPitch;
    float nearPlane;
    const char* name;
};

CameraPresetParams GetPreset(CameraMode mode) {
    switch (mode) {
        case CameraMode::ThirdPersonClose:
            return { 0.66f, 0.35f, 1.15f,  0.04f, -2.0f, 4.0f, -55.0f, 42.0f, 0.08f, "3P Close" };
        case CameraMode::ThirdPersonMedium:
            return { 1.00f, 0.55f, 1.00f,  0.00f,  0.0f, 5.5f, -60.0f, 42.0f, 0.10f, "3P Medium" };
        case CameraMode::ThirdPersonFar:
            return { 1.55f, 0.80f, 0.78f,  0.10f,  2.0f, 6.5f, -60.0f, 40.0f, 0.10f, "3P Far" };
        case CameraMode::FirstPerson:
            return { 0.00f, 0.00f, 0.00f,  0.00f, 20.0f, 6.0f, -78.0f, 82.0f, 0.05f, "1P" };
    }
    return { 1.00f, 0.55f, 1.00f, 0.00f, 0.0f, 5.5f, -60.0f, 42.0f, 0.10f, "3P Medium" };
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

void Camera::AddRecoil(float pitchKickDeg, float yawKickDeg, float shakeAmount) {
    float recScale = std::max(0.0f, cfg.recoilStrength);
    // Apply a fraction to transient kick (auto-recovers) and a small fraction to real climb
    m_RecoilPitch = glm::clamp(m_RecoilPitch + pitchKickDeg * recScale, -12.0f, 18.0f);
    m_RecoilYaw   = glm::clamp(m_RecoilYaw   + yawKickDeg * recScale,   -10.0f, 10.0f);
    m_RecoilVelPitch += pitchKickDeg * recScale * 3.5f;
    m_RecoilVelYaw   += yawKickDeg * recScale * 2.5f;

    float shkScale = std::max(0.0f, cfg.shakeIntensity);
    m_ShakeAmount = std::min(1.5f, m_ShakeAmount + shakeAmount * shkScale);
}

float Camera::GetEffectiveYaw() const {
    float y = std::fmod(yaw + m_RecoilYaw, 360.0f);
    if (y < 0.0f) y += 360.0f;
    return y;
}

float Camera::GetEffectivePitch() const {
    CameraPresetParams p = GetPreset(mode);
    return glm::clamp(pitch + m_RecoilPitch, p.minPitch - 10.0f, p.maxPitch + 15.0f);
}

void Camera::ProcessMouse(float xoffset, float yoffset) {
    if (!std::isfinite(xoffset) || !std::isfinite(yoffset)) return;

    xoffset = glm::clamp(xoffset, -60.0f, 60.0f);
    yoffset = glm::clamp(yoffset, -60.0f, 60.0f);

    CameraPresetParams p = GetPreset(mode);
    float aimSensMul = glm::mix(1.0f, 0.58f, m_AimBlend);
    yaw   -= xoffset * sensitivity * aimSensMul;
    pitch -= yoffset * sensitivity * aimSensMul;

    yaw = std::fmod(yaw, 360.0f);
    if (yaw < 0.0f) yaw += 360.0f;

    pitch = glm::clamp(pitch, p.minPitch, p.maxPitch);
}

void Camera::ProcessScroll(float yoffset) {
    if (!std::isfinite(yoffset) || IsFirstPerson()) return;
    m_UserZoomOffset = glm::clamp(m_UserZoomOffset - yoffset * 0.45f, -1.2f, 3.5f);
}

void Camera::SnapTo(const glm::vec3& targetPos, float characterHeight) {
    CameraPresetParams p = GetPreset(mode);
    float safeHeight = std::max(1.0f, characterHeight);

    m_SmoothedY = targetPos.y;
    m_SmoothedFpEyeOffset = safeHeight * fpEyeHeightRatio;
    m_ShoulderSide = cfg.rightShoulder ? 1.0f : -1.0f;
    m_AimBlend = m_Aiming ? 1.0f : 0.0f;

    float normalDist = std::max(1.2f, cfg.distance * p.distScale + m_UserZoomOffset);
    m_CurrentDistance = IsFirstPerson() ? 0.0f : glm::mix(normalDist, std::max(0.85f, cfg.aimOffsetZ), m_AimBlend);
    m_CurrentCollidedDist = m_CurrentDistance;
    m_CurrentShoulder = m_ShoulderSide * glm::mix(cfg.offsetX * p.shoulderScale, cfg.aimOffsetX, m_AimBlend);
    m_CurrentHeight = glm::mix(cfg.height + p.heightDelta + cfg.offsetY, cfg.height + cfg.aimOffsetY, m_AimBlend);
    m_CurrentOffsetZ = cfg.offsetZ;

    fov = glm::mix(cfg.normalFov + p.fovOffset, cfg.aimFov, m_AimBlend);
    nearPlane = p.nearPlane;
    m_CurrentBobX = 0.0f;
    m_CurrentBobY = 0.0f;
    m_RecoilPitch = m_RecoilYaw = 0.0f;
    m_RecoilVelPitch = m_RecoilVelYaw = 0.0f;
    m_ShakeAmount = 0.0f;
    m_ShakeOffset = glm::vec3(0.0f);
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
                          + rightXZ * m_CurrentShoulder
                          - forwardXZ * m_CurrentOffsetZ;
        position = pivot - forward * m_CurrentDistance;
        float gY = m_GroundHeightFn ? m_GroundHeightFn(position.x, position.z) + cfg.collisionPadding : minGroundY;
        position.y = std::max(position.y, std::max(minGroundY, gY));
        target = position + forward * 50.0f;
    }
}

void Camera::Update(const glm::vec3& targetPos, float characterHeight,
                    float headBoneWorldY, bool hasHeadBone,
                    float horizontalSpeed, bool isGrounded, float dt) {
    if (!m_Initialized || m_PendingSnap) {
        SnapTo(targetPos, characterHeight);
        return;
    }

    dt = std::max(dt, 0.0f);
    float safeHeight = std::max(1.0f, characterHeight);
    CameraPresetParams p = GetPreset(mode);
    float tSpeed = std::max(1.0f, cfg.transitionSpeed);

    // Smooth recoil recovery (spring-like decay back to pre-shot line)
    if (dt > 0.0f) {
        float recDecay = std::exp(-11.5f * dt);
        m_RecoilPitch *= recDecay;
        m_RecoilYaw   *= recDecay;
        m_RecoilVelPitch *= std::exp(-18.0f * dt);
        m_RecoilVelYaw   *= std::exp(-18.0f * dt);
        if (std::abs(m_RecoilPitch) < 0.005f) m_RecoilPitch = 0.0f;
        if (std::abs(m_RecoilYaw)   < 0.005f) m_RecoilYaw   = 0.0f;

        // Subtle high-frequency camera shake decay
        m_ShakePhase += dt * 52.0f;
        m_ShakeAmount *= std::exp(-14.0f * dt);
        if (m_ShakeAmount < 0.001f) m_ShakeAmount = 0.0f;
        m_ShakeOffset.x = std::sin(m_ShakePhase * 1.13f) * m_ShakeAmount;
        m_ShakeOffset.y = std::cos(m_ShakePhase * 1.71f) * m_ShakeAmount * 0.85f;
        m_ShakeOffset.z = std::sin(m_ShakePhase * 0.87f) * m_ShakeAmount * 0.35f;
    }

    // Smooth aiming transition & shoulder switch
    float aimAlpha = dt > 0.0f ? (1.0f - std::exp(-tSpeed * dt)) : 0.0f;
    m_AimBlend = glm::mix(m_AimBlend, m_Aiming ? 1.0f : 0.0f, aimAlpha);
    float desiredSide = cfg.rightShoulder ? 1.0f : -1.0f;
    m_ShoulderSide = glm::mix(m_ShoulderSide, desiredSide, aimAlpha);

    float speedRatio  = glm::clamp(horizontalSpeed / 6.5f, 0.0f, 1.0f);
    float sprintRatio = glm::clamp((horizontalSpeed - 2.9f) / 3.6f, 0.0f, 1.0f) * (1.0f - m_AimBlend);

    // FOV smoothly blends between normal (with sprint boost) and zoomed aiming FOV
    float normalFov = cfg.normalFov + p.fovOffset + p.sprintFovBoost * sprintRatio;
    float desiredFov = glm::mix(normalFov, cfg.aimFov, m_AimBlend);
    float fovAlpha = dt > 0.0f ? (1.0f - std::exp(-tSpeed * dt)) : 0.0f;
    fov = glm::mix(fov, desiredFov, fovAlpha);
    nearPlane = p.nearPlane;

    glm::vec3 forward   = GetForward();
    glm::vec3 forwardXZ = GetForwardXZ();
    glm::vec3 rightXZ   = GetRightXZ();

    if (IsFirstPerson()) {
        m_SmoothedY = targetPos.y;
        m_CurrentDistance = 0.0f;
        m_CurrentShoulder = 0.0f;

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
        float bobScale = glm::mix(1.0f, 0.25f, m_AimBlend);
        if (isGrounded && horizontalSpeed > 0.35f) {
            m_BobPhase += dt * glm::mix(7.5f, 11.5f, speedRatio);
            if (m_BobPhase > 12.5663706f) m_BobPhase -= 12.5663706f;
            targetBobX = std::cos(m_BobPhase * 0.5f) * glm::mix(0.006f, 0.015f, speedRatio) * bobScale;
            targetBobY = std::sin(m_BobPhase) * glm::mix(0.012f, 0.028f, speedRatio) * bobScale;
        }
        float bobAlpha = dt > 0.0f ? (1.0f - std::exp(-14.0f * dt)) : 0.0f;
        m_CurrentBobX = glm::mix(m_CurrentBobX, targetBobX, bobAlpha);
        m_CurrentBobY = glm::mix(m_CurrentBobY, targetBobY, bobAlpha);

        position = glm::vec3(targetPos.x, targetPos.y + m_SmoothedFpEyeOffset + m_CurrentBobY, targetPos.z)
                   + forwardXZ * fpForwardOffset
                   + rightXZ * (m_CurrentBobX + m_ShakeOffset.x)
                   + glm::vec3(0.0f, m_ShakeOffset.y, 0.0f);
        target = position + forward * 50.0f;
    } else {
        // Lock XZ tightly to character; smooth Y only for jumps/steps
        float yAlpha = dt > 0.0f ? (1.0f - std::exp(-16.0f * dt)) : 0.0f;
        m_SmoothedY = glm::mix(m_SmoothedY, targetPos.y, yAlpha);

        float normalDist = std::max(1.2f, cfg.distance * p.distScale + m_UserZoomOffset + p.sprintDistBoost * sprintRatio);
        float aimDist    = std::max(0.85f, cfg.aimOffsetZ);
        float desiredDist = glm::mix(normalDist, aimDist, m_AimBlend);

        float offsetAlpha = dt > 0.0f ? (1.0f - std::exp(-tSpeed * dt)) : 0.0f;
        m_CurrentDistance = glm::mix(m_CurrentDistance, desiredDist, offsetAlpha);

        float normalShoulder = cfg.offsetX * p.shoulderScale * m_ShoulderSide;
        float aimShoulder    = cfg.aimOffsetX * m_ShoulderSide;
        m_CurrentShoulder = glm::mix(m_CurrentShoulder, glm::mix(normalShoulder, aimShoulder, m_AimBlend), offsetAlpha);

        float normalHeight = cfg.height + p.heightDelta + cfg.offsetY;
        float aimHeight    = cfg.height + cfg.aimOffsetY;
        m_CurrentHeight = glm::mix(m_CurrentHeight, glm::mix(normalHeight, aimHeight, m_AimBlend), offsetAlpha);
        m_CurrentOffsetZ = glm::mix(m_CurrentOffsetZ, cfg.offsetZ, offsetAlpha);

        // Anchor pivot on character shoulder/spine center so collision ray starts safely inside open space
        glm::vec3 anchor = glm::vec3(targetPos.x, m_SmoothedY + m_CurrentHeight, targetPos.z);
        glm::vec3 pivot  = anchor + rightXZ * m_CurrentShoulder - forwardXZ * m_CurrentOffsetZ;

        // First prevent the shoulder pivot itself from clipping into a side wall
        if (m_RaycastFn) {
            glm::vec3 sideVec = pivot - anchor;
            float sideLen = glm::length(sideVec);
            if (sideLen > 0.01f) {
                float hitT = sideLen;
                if (m_RaycastFn(anchor, sideVec / sideLen, sideLen + cfg.collisionPadding, hitT)) {
                    float safeLen = std::max(0.0f, hitT - cfg.collisionPadding);
                    pivot = anchor + (sideVec / sideLen) * safeLen;
                }
            }
        }

        // Raycast backwards from pivot to desired camera position (walls/objects + terrain)
        glm::vec3 backDir = -forward;
        float maxSafeDist = m_CurrentDistance;
        if (m_RaycastFn) {
            float hitT = maxSafeDist;
            if (m_RaycastFn(pivot, backDir, maxSafeDist + cfg.collisionPadding, hitT)) {
                maxSafeDist = std::min(maxSafeDist, std::max(0.45f, hitT - cfg.collisionPadding));
            }
        }

        // Sample terrain along the arm so the camera never dips underground
        if (m_GroundHeightFn) {
            for (int s = 1; s <= 4; ++s) {
                float frac = static_cast<float>(s) / 4.0f;
                glm::vec3 testP = pivot + backDir * (maxSafeDist * frac);
                float groundY = m_GroundHeightFn(testP.x, testP.z) + cfg.collisionPadding;
                if (testP.y < groundY && backDir.y < -0.01f) {
                    float tGround = (groundY - pivot.y) / backDir.y;
                    if (tGround > 0.35f) maxSafeDist = std::min(maxSafeDist, tGround);
                }
            }
        } else if (forward.y > 0.001f) {
            float maxDistGround = (pivot.y - minGroundY) / forward.y;
            maxSafeDist = std::min(maxSafeDist, std::max(0.65f, maxDistGround));
        }

        // Fast pull-in when hitting a wall, smooth ease-out when clearing it
        if (maxSafeDist < m_CurrentCollidedDist) {
            m_CurrentCollidedDist = maxSafeDist;
        } else {
            float outAlpha = dt > 0.0f ? (1.0f - std::exp(-8.5f * dt)) : 0.0f;
            m_CurrentCollidedDist = glm::mix(m_CurrentCollidedDist, maxSafeDist, outAlpha);
        }

        glm::vec3 desiredPos = pivot + backDir * m_CurrentCollidedDist;
        if (m_GroundHeightFn) {
            float gY = m_GroundHeightFn(desiredPos.x, desiredPos.z) + cfg.collisionPadding;
            desiredPos.y = std::max(desiredPos.y, gY);
        } else {
            desiredPos.y = std::max(desiredPos.y, minGroundY);
        }

        // Apply subtle camera shake in camera space
        position = desiredPos + rightXZ * m_ShakeOffset.x + glm::vec3(0.0f, m_ShakeOffset.y, 0.0f) + forward * m_ShakeOffset.z;
        // Look directly along effective camera forward so center crosshair ALWAYS matches shot ray
        target = position + forward * 50.0f;
    }

    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) {
        SnapTo(targetPos, safeHeight);
    }
}

glm::vec3 Camera::GetForward() const {
    float yawRad = glm::radians(GetEffectiveYaw());
    float pitchRad = glm::radians(GetEffectivePitch());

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
