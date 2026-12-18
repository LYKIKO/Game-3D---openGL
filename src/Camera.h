// src/Camera.h
#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

enum class CameraMode {
    ThirdPersonClose = 0,
    ThirdPersonMedium = 1,
    ThirdPersonFar = 2,
    FirstPerson = 3
};

class Camera {
public:
    glm::vec3 position = glm::vec3(0.48f, 2.5f, 4.5f);
    glm::vec3 target = glm::vec3(0.48f, 1.42f, 0.0f);

    float yaw = 180.0f;         // 180 deg looks along -Z (behind Mixamo Remy facing -Z)
    float pitch = -12.0f;       // Slight downward angle like GTA V
    float fov = 58.0f;
    float nearPlane = 0.1f;
    float sensitivity = 0.12f;

    // First-person tuning relative to character height
    float fpEyeHeightRatio = 0.91f; // ~1.62m for a 1.78m character
    float fpForwardOffset = 0.14f;  // Centered cleanly past the neck pivot

    float minGroundY = 0.40f;
    CameraMode mode = CameraMode::ThirdPersonMedium;

    void CycleMode();
    void SetMode(CameraMode newMode, bool snap = false);
    CameraMode GetMode() const { return mode; }
    bool IsFirstPerson() const { return mode == CameraMode::FirstPerson; }
    const char* GetModeName() const;

    void ProcessMouse(float xoffset, float yoffset);
    void ProcessScroll(float yoffset);
    void SnapTo(const glm::vec3& targetPos, float characterHeight = 1.78f);
    void Update(const glm::vec3& targetPos, float characterHeight,
                float headBoneWorldY, bool hasHeadBone,
                float horizontalSpeed, bool isGrounded, float dt);

    glm::vec3 GetForward() const;
    glm::vec3 GetForwardXZ() const;
    glm::vec3 GetRightXZ() const;
    glm::mat4 GetViewMatrix() const;

private:
    float m_SmoothedY = 0.0f;
    float m_SmoothedFpEyeOffset = 1.62f;
    float m_CurrentDistance = 4.6f;
    float m_CurrentShoulder = 0.48f;
    float m_CurrentHeight = 1.42f;
    float m_UserZoomOffset = 0.0f;

    float m_BobPhase = 0.0f;
    float m_CurrentBobX = 0.0f;
    float m_CurrentBobY = 0.0f;

    bool m_Initialized = false;
    bool m_PendingSnap = true;
};