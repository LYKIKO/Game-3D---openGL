// src/Weapon.h
#pragma once
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <string>
#include <vector>
#include "Character.h"
#include "DeveloperMode.h" // For DevDebugVertex

struct WeaponMesh {
    GLuint VAO = 0, VBO = 0, EBO = 0;
    GLsizei indexCount = 0;
    glm::vec3 albedo = glm::vec3(0.16f, 0.17f, 0.19f);
    float roughness = 0.42f;
    float metallic = 0.85f;
};

struct WeaponSpec {
    std::string name = "AK-74";
    bool automatic = true;         // true = full-auto, false = semi-auto (single-shot)
    float fireRateRpm = 600.0f;    // rounds per minute
    float damage = 34.0f;          // 3 body shots or 1 headshot to eliminate 100 HP NPC
    float headshotMult = 3.0f;
    float recoilPitchDeg = 1.45f;  // vertical recoil kick per shot
    float recoilYawDeg = 0.65f;    // max horizontal recoil kick per shot
    float shakeAmount = 0.024f;    // camera shake impulse per shot
    float spreadHipDeg = 1.6f;     // hipfire spread (degrees)
    float spreadAimDeg = 0.22f;    // aiming spread (degrees)
    float maxRange = 220.0f;
    int magSize = 30;
    float reloadTime = 1.65f;
};

struct BulletTracer {
    glm::vec3 start;
    glm::vec3 end;
    float life = 0.0f;
    float maxLife = 0.10f;
    bool hitNpc = false;
};

struct ImpactSpark {
    glm::vec3 pos;
    glm::vec3 normal;
    float life = 0.0f;
    float maxLife = 0.22f;
    bool isBlood = false;
};

class Weapon {
public:
    WeaponSpec spec;
    bool equipped = false;
    bool reloading = false;
    int ammoInMag = 30;
    float reloadTimer = 0.0f;
    float fireCooldown = 0.0f;
    float muzzleFlashTimer = 0.0f;
    float kickBack = 0.0f;         // Visual weapon recoil kick along +Z (meters)
    float hitMarkerTimer = 0.0f;
    bool hitMarkerHeadshot = false;
    int kills = 0;

    // Auto-fitted scale computed from character hand span vs AK-74 grip-to-handguard span
    float modelScale = 0.0103f;

    bool Load(const std::string& fbxPath = "model/weapon/AK-74_pack.fbx");
    void Destroy();

    // Auto-scales the AK-74 so its grip-to-handguard distance matches the character's animated palm span
    void AutoFitToHandSpan(float handSpanMeters);

    void ToggleEquip();
    void ToggleFireMode();
    void StartReload();
    void Update(float dt);

    // Smoothly fits the AK-74 into BOTH animated hands (RightHand grip -> LeftHand handguard)
    // and aligns barrel direction with aimTarget when aiming/firing.
    glm::mat4 ComputeWorldMatrix(float dt, const glm::vec3& charPos, float charYawDeg, float charHeight,
                                 const HandGripWorld& hands, bool isAiming,
                                 const glm::vec3& aimTarget, float aimBlend);
    glm::vec3 GetMuzzleWorldPos(const glm::mat4& weaponWorldMat) const;

    bool CanFire(bool triggerHeld, bool triggerJustPressed) const;
    void OnFired(const glm::vec3& muzzlePos, const glm::vec3& hitPos,
                 const glm::vec3& hitNormal, bool hitNpc, bool isHeadshot, bool killedNpc);

    void Draw(GLuint staticShader, const glm::mat4& worldMat) const;
    void DrawDepth(GLuint shadowShader, const glm::mat4& worldMat) const;
    void BuildFxLines(std::vector<DevDebugVertex>& outLines, const glm::mat4& weaponWorldMat) const;

    void PlayGunshotSound() const;

private:
    std::vector<WeaponMesh> m_Meshes;
    std::vector<BulletTracer> m_Tracers;
    std::vector<ImpactSpark> m_Sparks;
    std::vector<unsigned char> m_GunshotWav;
    bool m_Loaded = false;

    // Exact anchor points measured automatically from AK-74_pack.fbx geometry (raw model units = cm)
    glm::vec3 m_RawGripPos      = glm::vec3(0.0f, 0.0f, -0.5f);
    glm::vec3 m_RawHandguardPos = glm::vec3(0.0f, 5.8f, -30.67f);
    glm::vec3 m_RawMuzzlePos    = glm::vec3(0.0f, 9.2f, -66.77f);
    float m_RawGripSpan         = 30.7f;

    // Smooth transform damping so transitions between idle/aim/fire/walk/run never pop
    glm::vec3 m_SmoothedPos = glm::vec3(0.0f);
    glm::quat m_SmoothedRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    bool m_HasSmoothedXform = false;

    void BuildProceduralGunshotWav();
};
