// src/Camera.h
#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <functional>

enum class CameraMode {
    ThirdPersonClose = 0,
    ThirdPersonMedium = 1,
    ThirdPersonFar = 2,
    FirstPerson = 3
};

// All configurable third-person shooter camera settings
struct CameraSettings {
    // Normal (hip/exploration) offset relative to pivot (Right, Up, Back)
    float offsetX = 0.42f;
    float offsetY = 0.00f;
    float offsetZ = 0.00f;

    // Over-the-shoulder aiming offset (Right/Left by shoulderSign, Up, Distance delta/close)
    float aimOffsetX = 0.68f;
    float aimOffsetY = 0.14f;
    float aimOffsetZ = 1.95f;   // Pulls camera closer to over-the-shoulder position when aiming

    float distance = 4.4f;      // Base third-person distance (Medium preset baseline)
    float height   = 1.46f;     // Base pivot height above character feet

    float normalFov       = 58.0f;
    float aimFov          = 40.0f;
    float transitionSpeed = 12.0f;

    float recoilStrength  = 1.0f;
    float shakeIntensity  = 1.0f;

    bool rightShoulder    = true;   // true = right shoulder (character left), false = left shoulder
    float collisionPadding = 0.24f; // Keeps camera surface away from walls/terrain
};

class Camera {
public:
    glm::vec3 position = glm::vec3(0.48f, 2.5f, 4.5f);
    glm::vec3 target = glm::vec3(0.48f, 1.42f, 0.0f);

    float yaw = 180.0f;         // 180 deg looks along -Z (behind Mixamo Remy facing -Z)
    float pitch = -10.0f;       // Slight downward angle like GTA V / TPS games
    float fov = 58.0f;
    float nearPlane = 0.1f;
    float farPlane = 500.0f;    // Updated from settings.renderDistance
    float sensitivity = 0.12f;

    CameraSettings cfg;

    // First-person tuning relative to character height
    float fpEyeHeightRatio = 0.91f; // ~1.62m for a 1.78m character
    float fpForwardOffset = 0.14f;  // Centered cleanly past the neck pivot

    float minGroundY = 0.40f;
    CameraMode mode = CameraMode::ThirdPersonMedium;

    // Optional collision callbacks so Camera stays decoupled from World/DeveloperMode
    using RaycastFn = std::function<bool(const glm::vec3& origin, const glm::vec3& dir, float maxDist, float& outT)>;
    using GroundHeightFn = std::function<float(float x, float z)>;

    void SetCollisionCallbacks(RaycastFn rayFn, GroundHeightFn groundFn) {
        m_RaycastFn = std::move(rayFn);
        m_GroundHeightFn = std::move(groundFn);
    }

    void CycleMode();
    void SetMode(CameraMode newMode, bool snap = false);
    CameraMode GetMode() const { return mode; }
    bool IsFirstPerson() const { return mode == CameraMode::FirstPerson; }
    const char* GetModeName() const;

    void ToggleShoulder() { cfg.rightShoulder = !cfg.rightShoulder; }
    void SetAiming(bool aiming) { m_Aiming = aiming; }
    bool IsAiming() const { return m_Aiming; }
    float GetAimBlend() const { return m_AimBlend; }

    // Weapon-specific vertical/horizontal recoil kick (degrees) + subtle shake impulse
    void AddRecoil(float pitchKickDeg, float yawKickDeg, float shakeAmount);

    void ProcessMouse(float xoffset, float yoffset);
    void ProcessScroll(float yoffset);
    void SnapTo(const glm::vec3& targetPos, float characterHeight = 1.78f);
    void Update(const glm::vec3& targetPos, float characterHeight,
                float headBoneWorldY, bool hasHeadBone,
                float horizontalSpeed, bool isGrounded, float dt);

    // Direction WITH live recoil & shake (used for rendering + shooting raycast so crosshair matches shot)
    glm::vec3 GetForward() const;
    glm::vec3 GetForwardXZ() const;
    glm::vec3 GetRightXZ() const;
    glm::mat4 GetViewMatrix() const;

    glm::vec3 GetAimRayOrigin() const { return position; }
    glm::vec3 GetAimRayDir() const { return GetForward(); }

    // Effective yaw/pitch including transient recoil offset
    float GetEffectiveYaw() const;
    float GetEffectivePitch() const;

private:
    float m_SmoothedY = 0.0f;
    float m_SmoothedFpEyeOffset = 1.62f;
    float m_CurrentDistance = 4.4f;
    float m_CurrentShoulder = 0.42f;
    float m_CurrentHeight = 1.46f;
    float m_CurrentOffsetZ = 0.0f;
    float m_CurrentCollidedDist = 4.4f;
    float m_ShoulderSide = 1.0f; // smoothly blends -1 (left) <-> +1 (right)
    float m_AimBlend = 0.0f;
    float m_UserZoomOffset = 0.0f;
    bool m_Aiming = false;

    // Recoil (smoothly recovers toward 0 after firing)
    float m_RecoilPitch = 0.0f;
    float m_RecoilYaw = 0.0f;
    float m_RecoilVelPitch = 0.0f;
    float m_RecoilVelYaw = 0.0f;

    // Camera shake state
    float m_ShakeAmount = 0.0f;
    float m_ShakePhase = 0.0f;
    glm::vec3 m_ShakeOffset = glm::vec3(0.0f);

    // First-person head bob
    float m_BobPhase = 0.0f;
    float m_CurrentBobX = 0.0f;
    float m_CurrentBobY = 0.0f;

    bool m_Initialized = false;
    bool m_PendingSnap = true;

    RaycastFn m_RaycastFn;
    GroundHeightFn m_GroundHeightFn;
};
